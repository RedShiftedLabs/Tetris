import { SELF } from "cloudflare:test";
import { expect, it } from "vitest";

it.each(["/", "/privacy"])("serves %s without sign-in or reflecting query parameters", async path => {
  const url = "https://example.com" + path + "?code=never-echo";
  const response = await SELF.fetch(url);
  expect(response.status).toBe(200);
  expect(response.headers.get("Content-Type")).toContain("text/html");
  const html = await response.text();
  expect(html).toContain('href="/privacy"');
  expect(html).toContain("Google Drive");
  expect(html).not.toContain("never-echo");
  expect(await (await SELF.fetch(url, { method: "HEAD" })).text()).toBe("");
});
