import { applyD1Migrations, env } from "cloudflare:test";
import { afterEach, beforeEach, expect, it, vi } from "vitest";
import { buildAuthorizeUrl } from "../src/auth/providers";
import { randomBase64Url, sha256Hex } from "../src/crypto";
import { DRIVE_SCOPE, drainDrive, moveSlot, readDrive, saveGrant, purgeDrive } from "../src/drive";
import { GUEST_LIFETIME, maintainAccounts } from "../src/maintenance";
import { Env } from "../src/types";

let config: Env;
const data = new Uint8Array([8,2,4,5]);
const now = Date.now();

async function seedAccount(id: string, guest: boolean) {
  await env.DB.prepare("INSERT INTO users VALUES(?,?,?, ?,0,?)").bind(id,id,id,+guest,now).run();
  if (!guest) {
    await env.DB.prepare("INSERT INTO oauth_links VALUES('google',?,?,NULL,?)").bind(id,id,now).run();
  }
  await env.DB.prepare("INSERT INTO sync_manifests VALUES(?,'profile',1,?,4,?,?,NULL)")
    .bind(id, await sha256Hex(data), "d1:"+id, now).run();
  await env.DB.prepare("INSERT INTO object_chunks VALUES(?,0,?,'profile',1,NULL,'raw',?,NULL)")
    .bind("d1:"+id,id,data).run();
}

beforeEach(async () => {
  await applyD1Migrations(env.DB, env.TEST_MIGRATIONS);
  config = { DB:env.DB, ENVIRONMENT:"test", GOOGLE_CLIENT_ID:"test", GOOGLE_CLIENT_SECRET:"test",
    DRIVE_TOKEN_KEY:randomBase64Url(32) };
});
afterEach(() => { vi.unstubAllGlobals(); });

it("expires only inactive guests at the boundary and protects refreshed and upgraded guests", async () => {
  for (const id of ["old","active","linked"]) await seedAccount(id,true);
  await env.DB.prepare("UPDATE users SET is_guest=0 WHERE id='linked'").run();
  await env.DB.prepare("INSERT INTO devices VALUES('dev','active','Device','linux',?,NULL)").bind(now).run();
  await env.DB.prepare("UPDATE devices SET last_seen_at=? WHERE id='dev'").bind(now+1000).run();
  await maintainAccounts(config, now+GUEST_LIFETIME-1);
  expect(await env.DB.prepare("SELECT count(*) FROM users").first("count(*)")).toBe(3);
  await maintainAccounts(config, now+GUEST_LIFETIME);
  for (const table of ["sync_manifests","object_chunks"]) {
    expect((await env.DB.prepare("SELECT user_id FROM "+table+" ORDER BY user_id").all()).results)
      .toEqual([{user_id:"active"},{user_id:"linked"}]);
  }
});

async function setupGoogle() {
  await seedAccount("g",false);
  await saveGrant(config,"g","g","refresh-test");
  expect(await env.DB.prepare("SELECT sealed_token FROM drive_grants").first("sealed_token"))
    .not.toContain("refresh-test");
  const url = new URL(buildAuthorizeUrl(config,"https://example.com","google","state","https://example.com/callback"));
  expect(url.searchParams.get("scope")?.split(" ")).toEqual(["openid","email","profile",DRIVE_SCOPE]);
  expect(url.searchParams.get("access_type")).toBe("offline");
}
function mockDrive(read: () => Promise<Uint8Array>) {
  const removed: string[] = [];
  vi.stubGlobal("fetch", async (url:string, init:RequestInit) => {
    // Construct the real Worker request so mocks cannot hide unsupported options.
    expect(new Request(url, init).redirect).toBe("manual");
    if (url==="https://oauth2.googleapis.com/token") {
      expect(String(init.body)).toContain("refresh_token=refresh-test");
      return Response.json({access_token:"mock"});
    }
    expect(new Headers(init.headers).get("Authorization")).toBe("Bearer mock");
    if (init.method==="POST") {
      expect(await (init.body as Blob).text()).toContain('"parents":["appDataFolder"]');
      return Response.json({id:"file1"});
    }
    if (init.method==="DELETE") { removed.push(url); return new Response(null,{status:204}); }
    return new Response(await read());
  });
  return removed;
}
const chunks = () => env.DB.prepare("SELECT count(*) AS n FROM object_chunks").first("n");

it("offloads only after a verified round trip, restores, and removes cloud files on deletion",async()=>{
  await setupGoogle();
  const removed=mockDrive(async()=>data);
  await drainDrive(config,now);
  const row=await env.DB.prepare("SELECT r2_key,size_bytes,sha256 FROM sync_manifests")
    .first<{r2_key:string; size_bytes:number; sha256:string}>();
  expect(row!.r2_key).toBe("drive:file1");
  expect(await chunks()).toBe(0);
  expect((await readDrive(config,"g",row!)).body).toEqual(data);
  await expect(readDrive(config,"other",row!)).rejects.toThrow();
  await purgeDrive(config,"g");
  expect(removed).toEqual(["https://www.googleapis.com/drive/v3/files/file1"]);
});

it("retains D1 data on failed verification and retries later",async()=>{
  await setupGoogle();
  const removed=mockDrive(async()=>new Uint8Array(4));
  await drainDrive(config,now);
  expect(removed.length).toBe(1);
  expect(await chunks()).toBe(1);
  mockDrive(async()=>data);
  await drainDrive(config,now+3600001);
  expect(await chunks()).toBe(0);
});

it("does not publish over a racing save",async()=>{
  await setupGoogle();
  const removed=mockDrive(async()=>{
    await env.DB.prepare("UPDATE sync_manifests SET r2_key='d1:new',revision=2").run();
    return data;
  });
  await moveSlot(config,"g","profile");
  expect(await chunks()).toBe(1);
  expect(removed.length).toBe(1);
  expect(await env.DB.prepare("SELECT r2_key FROM sync_manifests").first("r2_key")).toBe("d1:new");
});
