# Tetris Online deployment runbook

[Local verification](ONLINE_VERIFICATION_REPORT.md) covers mock OAuth. Staging and production each require explicit approval. Keep the ₹0/month target and obtain separate approval for any billing upgrade.

**Device sign-in** uses the [verification form](../backend/src/auth/device.ts) at `/auth/device/verify` and the same provider callback as desktop browser sign-in. Keep mock OAuth disabled on deployed Workers. Verify each provider on staging before production.

**Storage** defaults to `SAVE_STORAGE = "d1"` in every environment. No R2 binding or billing activation is needed. The [storage adapter](../backend/src/storage.ts) uses migration [0006](../backend/migrations/0006_object_chunks.sql) for payloads and [0007](../backend/migrations/0007_replay_sharing.sql) for replay sharing. [Migration 0008](../backend/migrations/0008_storage_quota.sql) enforces the combined 25 MiB save and replay limit inside each publish transaction. Apply all migrations before running the new Worker.

### Current staging environment

The approved guest-sync deployment uses `tetris-online-staging` and [tetris-online-backend-staging.redshiftedlabs.workers.dev](https://tetris-online-backend-staging.redshiftedlabs.workers.dev/health). Both the signing key and the operations token are configured. Google (testing) and GitHub are configured. Discord is pending. Check `GET /auth/providers` on the deployed origin after adding credentials. It returns only the names of active providers. Leave production isolated.

The Windows, Linux and macOS desktop release defaults to the staging Worker with the regular save profile. An empty `TETRIS_ONLINE_URL` disables cloud access. For isolated tests only, [PlayStaging.command](../scripts/PlayStaging.command) uses the first staging-aware app in `build-ship`, `build-compact` or `build`. It sets `TETRIS_STAGING=1` and `TETRIS_ONLINE_URL` for that launch. This launcher uses `Tetris Staging` for saves and `session.staging.v1` for credentials. Select **Settings → Account → Create online profile** and confirm **Create & sync**.

From `backend/`, the following check creates a disposable guest, uses synthetic saves, and removes that guest at the end. The same check defaults to local port 8789 with no URL argument. It refuses production.

```sh
npm run check:d1 -- https://tetris-online-backend-staging.redshiftedlabs.workers.dev
```

## 1. Verify locally

Start at the repository root with Node.js 22 as in CI. Run all subsequent commands from `backend/`.

```sh
cd backend
npm ci
npm run typecheck && npm test
```

For a local smoke test, apply migrations to the local database and start Wrangler. In another terminal, check `curl -fsS http://127.0.0.1:8789/health` for `environment: development`.

```sh
npx wrangler d1 migrations apply DB --local
npm run dev -- --port 8789
```

## 2. Prepare one approved environment

Start with staging. Repeat sections 2–4 with `TARGET=production` only after staging passes and production is approved. Keep the same shell and check the account and target before any remote change.

```sh
TARGET=staging
npx wrangler login
npx wrangler whoami
```

For a **new** environment, create the resources once. For an existing environment, verify the bindings against [wrangler.toml](../backend/wrangler.toml).

```sh
npx wrangler d1 create "tetris-online-${TARGET}"
```

- Set the matching `database_id` in `[[env.<target>.d1_databases]]`. Keep separate D1 databases for staging and production. Leave `SAVE_STORAGE = "d1"` in the target vars.
- Under the target's vars, check `ENVIRONMENT`, keep `MOCK_OAUTH_ENABLED = "false"`, and replace example `ALLOWED_ORIGINS` with the comma-separated browser origins allowed to make cross-origin requests. Omit paths and wildcards.
- When enabling real sign-in, register separate Google, GitHub and Discord apps per environment. All three use **`https://<worker-host>/auth/oauth/callback`**. The Worker identifies the provider from stored state. The desktop loopback URL is a second redirect for the short-lived exchange code.

## 3. Back up and migrate D1

Set `BACKUP_DIR` to an existing private directory outside the checkout. Stop on any error. Verify the export contains the expected schema and data for an existing database before applying changes. A new empty database can produce an empty export.

```sh
backup="${BACKUP_DIR:?Set BACKUP_DIR}/${TARGET:?Set TARGET}-$(date -u +%Y%m%dT%H%M%SZ).sql"
(umask 077 && npx wrangler d1 export DB --env "$TARGET" --remote --output "$backup")
npx wrangler d1 migrations list DB --env "$TARGET" --remote
```

A D1 backup includes `object_chunks` after migration 0006. If this environment already contains R2 objects, retain the original bucket binding while references exist. Migration 0006 creates tables and indexes only. It does not copy legacy bucket data.

Review [pending migrations](../backend/migrations/) for compatibility with the running Worker. D1 exports exclude R2 objects and Durable Object state.

```sh
npx wrangler d1 migrations apply DB --env "$TARGET" --remote
npx wrangler d1 migrations list DB --env "$TARGET" --remote
```

## 4. Configure secrets and deploy

Guest-only staging needs the signing key and operations token. For initial setup, enter each value at the prompt. Use independent random values for `JWT_SIGNING_KEY` and `OPS_ADMIN_TOKEN` per environment (for example, generate each with `openssl rand -base64 48`). Store them outside Git. Skip unchanged secrets on subsequent deployments. Secret updates can publish a new Worker version.

```sh
(
  set -e
  for key in JWT_SIGNING_KEY OPS_ADMIN_TOKEN
  do
    npx wrangler secret put "$key" --env "${TARGET:?Set TARGET}"
  done
)
```

Before enabling real providers, add `GOOGLE_CLIENT_ID` and `GOOGLE_CLIENT_SECRET`, `GITHUB_CLIENT_ID` and `GITHUB_CLIENT_SECRET`, and `DISCORD_CLIENT_ID` and `DISCORD_CLIENT_SECRET` using the same secret command for the selected environment. Confirm both required secret names and the configured provider pairs are present. Verify section 1 before deploying.

```sh
npx wrangler secret list --env "$TARGET"
npx wrangler deploy --env "$TARGET"
```

## 5. Verify the deployment

Set `BASE_URL` to the deployed HTTPS origin without a trailing slash. Load the matching `OPS_ADMIN_TOKEN` from your secret store. Wrangler's upload prompt does not set this shell variable.

```sh
curl -fsSi "${BASE_URL:?Set BASE_URL}/health"
curl -sS -o /dev/null -w '%{http_code}\n' "$BASE_URL/ops/quota"
printf 'Authorization: Bearer %s\n' "${OPS_ADMIN_TOKEN:?Load the ops token}" |
  curl -fsS -H @- "$BASE_URL/ops/quota"
```

Expect a healthy response for the selected environment, HTTP 401 without the token, and HTTP 200 with the token. Investigate `shedding_active: true` before continuing. Check the health response for HSTS, CSP, `nosniff`, `DENY`, and `no-referrer`.

For staging on other platforms, set `TETRIS_ONLINE_URL` to the same origin in the desktop client's environment. Check the following before promotion.

- Test browser sign-in and linking with each real provider. Verify the loopback redirect contains no access or refresh token. For Device Code, copy the sign-in link, enter the displayed code and complete provider approval in the same browser with cookies enabled. Confirm the desktop signs in once, then test cancellation and expiry.
- Restart and check saved credentials on macOS, Windows and Linux.
- Sync two devices, including winter deletions and conflicting run checkpoints.
- Verify daily seeds, replay submission and download, leaderboard queries and ghost races.
- Test cross-network room codes, matchmaking, spectators, reconnects and Durable Object hibernation over WSS.
- Test friend requests, acceptance, removal, blocking and the Friends leaderboard.
- Test offline startup, gameplay and saves with the URL unset and with an unreachable endpoint.

Keep `TETRIS_ALLOW_LOCALHOST_OAUTH=OFF` in release builds and unset `TETRIS_ALLOW_INSECURE_LOOPBACK_HTTP` at runtime. Release mode alone does not disable these overrides. Distribute no secrets with the client.

## 6. Monitor usage

The [Worker counters](../backend/src/rateLimit.ts) estimate usage per UTC day. Compare them with actual account usage and plan limits. They cannot guarantee zero cost.

| Counter | Daily budget in code |
|---|---:|
| Worker requests | 100,000 |
| D1 reads / writes | 5,000,000 / 100,000 |
| Optional R2 Class A / Class B | 33,333 / 333,333 |
| Durable Object requests | 100,000 |

At 80% of any budget, the [router](../backend/src/index.ts) returns `503 quota_shed` with `Retry-After` for guest creation, OAuth and device starts, leaderboards, replays, daily challenges, multiplayer and friends. Sync remains available, as do health, quota, refresh, logout and account deletion. The `user_storage` view totals uncompressed current manifests and ranked replays for each user. D1 triggers reject growth beyond 25 MiB with `storage_quota_exceeded` even during simultaneous uploads. The Worker returns HTTP 413 and keeps the previous revision. Database usage also includes retained versions, indexes, sync events and metadata. Monitor physical D1 size independently.

### Inspect compressed storage

The Worker tries raw bytes and DEFLATE on every D1 write. It uses a compact TSAV encoding only when that saves more bytes. The object key identifies the format, while the `codec` column records any outer compression. All representations restore the original TSAV v1 file.

| Key | Stored representation |
|---|---|
| `d1:r2:…` | [Replay inputs](../backend/src/replayPacking.ts) encoded using previous actions and typical hold times. The binary header stores a six-byte timestamp, the checksum mode and compact game settings. |
| `d1:r1:…` | Earlier replay encoding with the full timestamp and CRC. Both replay encoders cap work at 16,384 spans and 24 KiB of output each. |
| `d1:t2:…` | Compact save header and raw DEFLATE. The Worker rebuilds the original frame or payload checksum and validates the complete file against its SHA-256. |
| `d1:t1:…` | Saves with predictable header fields removed before zlib-wrapped DEFLATE. Both save encoders handle up to 32 KiB of payload and group corresponding bytes of four-byte profile fields together. |
| Other `d1:` keys | Original bytes or DEFLATE, including older uploads. |

Existing objects stay readable without a rewrite. The Worker commits each manifest or replay row and its BLOB chunks of up to 128 KiB in one D1 batch. Downloads verify uncompressed length and SHA-256 before serving the original file. The two most recent revisions per slot are retained. Deleting a replay or user removes associated D1 chunks through foreign keys.

For `d1:r2:` uploads of at least 256 compressed bytes, migration 0007 compares everything after the six-byte timestamp within one account. Exact matches share one body. Each additional copy keeps its own timestamp and manifest. When retention removes the row holding the body, a trigger transfers it to a remaining copy in the same transaction. A six-byte payload in a replay group is therefore expected. Back up the entire database together, including group members, indexes and triggers.

Run this query in D1 to measure payload bytes, excluding database overhead.

```sql
SELECT CASE
         WHEN object_key GLOB 'd1:r2:*' AND length(payload) = 6 THEN 'shared timestamp'
         WHEN object_key GLOB 'd1:r2:*' THEN 'packed replay v2'
         WHEN object_key GLOB 'd1:r1:*' THEN 'packed replay v1'
         WHEN object_key GLOB 'd1:t2:*' THEN 'packed save v2'
         WHEN object_key GLOB 'd1:t1:*' THEN 'packed save v1'
         ELSE codec
       END AS representation,
       COUNT(DISTINCT object_key) AS objects, SUM(length(payload)) AS bytes
FROM object_chunks GROUP BY representation;
```

## 7. Roll back

1. Run the storage query above in the affected environment. Choose a Worker version compatible with the current schema and every stored format. Once v2 objects exist, the rollback target must support their decoders and shared replay reads. Run `npx wrangler rollback --env "$TARGET"` and repeat the HTTP checks. Worker rollback leaves stored data unchanged.
2. If data recovery is necessary, pause writes and preserve current state. Import the verified export into a **fresh, empty** database using its distinct name. Never use the active DB binding as the import target.
   ```sh
   npx wrangler d1 execute "${RESTORE_DB:?Set fresh database name}" --env "$TARGET" --remote --file "${backup:?Select verified export}"
   ```
3. Check restored records, migration history and any R2 references before changing the affected environment's D1 binding. Deploy compatible code with the restored binding, repeat smoke checks and resume writes only after verification.

## 8. Optional R2 storage later

Only after approval for R2 usage and billing, create an isolated bucket and bind it as `SAVES_BUCKET` in the appropriate Wrangler environment. For example, add this table for staging and set `SAVE_STORAGE = "r2"` in the existing `[env.staging.vars]` table.

```toml
[[env.staging.r2_buckets]]
binding = "SAVES_BUCKET"
bucket_name = "tetris-saves-staging"
```

The switch affects new writes only. D1 continues to hold metadata. The existing `r2_key` columns contain either a `d1:` key or a bucket path, so clients can download both without an update. To revert, set `SAVE_STORAGE = "d1"` and keep the bucket bound for any remaining R2 reads, pruning and account deletion. Use a separate bucket for production. Never point a test Worker at production storage.


## Guest retention and Google Drive

Apply migrations 0009 and 0010 before deploying this Worker. Staging runs maintenance every five minutes. The 90-day clock starts at guest creation and advances on device refresh. The D1-only job expires up to 20 inactive guests per run. It skips users with linked identities. Installing an update or removing the desktop app sends no deletion signal. Local files and OS credentials can survive removal.

Only inactivity expiry preserves verified guest rankings and the submitted nickname. Explicit account deletion removes leaderboard entries in the same transaction before the guest archive trigger runs. The archive has no reference to the user, friends, replay ID or replay hash. The original account and its private rows cascade away. Global rankings include the archive, friend rankings exclude it. Explicit deletion of a linked account also removes its rankings. Automatic expiry is disabled with an R2 binding until external object cleanup is supported for that job.

Enable the Drive API and add [drive.appdata](https://developers.google.com/workspace/drive/api/guides/appdata) to the project's consent screen. For first-time setup only, create a separate Worker secret with 32 random bytes encoded as unpadded base64url. Never replace it in place while grants exist. Rotation requires re-encrypting the stored grants first.

```sh
node -e 'process.stdout.write(require("node:crypto").randomBytes(32).toString("base64url"))' | npx wrangler secret put DRIVE_TOKEN_KEY --env staging
```

Players who already linked Google must choose **Settings → Account → Sign-in options → Reconnect Google Drive** with the same Google identity. The Worker requests offline access to its hidden app data folder. A granted refresh token is encrypted with AES-GCM, bound to the user ID and Google subject. If permission is declined, a new user keeps D1 storage. Reconnect after permission revocation or a test token expires. A player needs working Drive access to download or purge offloaded files.

D1 stages new saves and holds the current manifest. A maintenance run copies up to five queued slots to Drive and removes up to five superseded Drive files. The Worker downloads each upload and verifies length and SHA-256 before switching the unchanged manifest and deleting the slot's D1 chunks in a batch. A concurrent write keeps priority. Failed uploads retry after an hour. Public ranked replays, identity, scores, events and indexes stay in D1. The logical 25 MiB quota remains. Inspect queue depth with `SELECT count(*) FROM drive_pending` and `SELECT count(*) FROM drive_cleanup`. Keep Drive credentials active while any manifest references a Drive object.

Run `npm run typecheck` and `npm test` from `backend/`. The retention suite tests expiry boundaries, migration, verification failure and concurrent updates with simulated Google responses. Use a consenting tester for an end-to-end Drive round trip.
