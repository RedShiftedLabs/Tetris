# Deployment Runbook — Tetris Online Ecosystem (Staging & Production)

> **Status:** Stage 1 (local development via Wrangler/Miniflare) is complete and verified.
> Stage 2 (Live Cloudflare Staging) and Stage 3 (Public Production) are **gated on explicit user approval**, Cloudflare account login, and OAuth app registration. Do **not** enable paid plans or billing upgrades without explicit approval.

---

## 1. Free-Tier Cost Architecture (₹0 / month Target)

| Service | Free-Tier Ceiling (Daily/Monthly) | App Circuit Breaker (`80%`) | Hard Limit / Retention |
|---|---|---|---|
| **Cloudflare Workers** | 100,000 req / day | Sheds non-essential routes at 80,000 req/day (`503 quota_shed` + `Retry-After`) | `/health`, `/auth/refresh`, `/auth/logout`, `DELETE /auth/account` stay exempt |
| **Cloudflare D1** | 5M rows read / day, 100K writes / day, 5 GB storage | Buffered `quota_metrics` flush every 50 req / 30 s; sheds at 80% | `ON DELETE CASCADE` deletes all child rows on account deletion |
| **Cloudflare R2 Standard** | 10 GB storage, 1M Class A / mo, 10M Class B / mo | Sheds uploads/replays at 80% daily budget | `25 MB` / user cap; 2 retained revisions per sync slot; latest 20 unreferenced replays |
| **SQLite Durable Objects** | Free-tier daily request & storage limits | WebSocket hibernation (`acceptWebSocket`); sheds `/mp/*` at 80% | Max 2 players + 4 spectators/room; 30 min max room TTL; 5 min idle alarm cleanup; 240-frame input ring buffer |

---

## 2. Pre-Deployment Checklist (User Action Required)

1. **Authenticate Wrangler** (interactive, local machine only — never commit tokens):
   ```sh
   cd backend
   npx wrangler login
   ```
2. **Create isolated Staging & Production resources** (do not share databases or buckets):
   ```sh
   npx wrangler d1 create tetris-online-staging
   npx wrangler d1 create tetris-online-production
   npx wrangler r2 bucket create tetris-saves-staging
   npx wrangler r2 bucket create tetris-saves-production
   ```
3. **Update `database_id` placeholders** in `backend/wrangler.toml` (`[env.staging]` and `[env.production]`).
4. **Update `ALLOWED_ORIGINS`** in `backend/wrangler.toml` to the exact production/staging web callback origins (never `*`).
5. **Register OAuth apps** (Google Cloud Console, GitHub Developer Settings, Discord Developer Portal) with authorization-code + PKCE redirect URIs:
   - Staging: `https://<staging-worker-domain>/auth/oauth/callback/<provider>`
   - Production: `https://<prod-worker-domain>/auth/oauth/callback/<provider>`
6. **Upload secrets via `wrangler secret put`** (never store in Git or `wrangler.toml`):
   ```sh
   for NAME in JWT_SIGNING_KEY OPS_ADMIN_TOKEN \
     GOOGLE_CLIENT_ID GOOGLE_CLIENT_SECRET \
     GITHUB_CLIENT_ID GITHUB_CLIENT_SECRET \
     DISCORD_CLIENT_ID DISCORD_CLIENT_SECRET; do
     npx wrangler secret put "$NAME" --env staging
   done
   ```
   - `JWT_SIGNING_KEY`: >= 32 random bytes (e.g., `openssl rand -base64 48`).
   - `OPS_ADMIN_TOKEN`: >= 32 random bytes for `GET /ops/quota` outside local dev.
   - Verify `MOCK_OAUTH_ENABLED = "false"` in both `[env.staging.vars]` and `[env.production.vars]`.

---

## 3. Database Migration & Backup Procedure

Always back up D1 before applying migrations in staging or production:

```sh
cd backend
# Export full SQL backup (store outside Git)
npx wrangler d1 export tetris-online-staging --env staging --output /secure-backups/staging-$(date +%F).sql
# Apply migrations 0001..0005
npx wrangler d1 migrations apply DB --env staging --remote
```

Migrations included (in order):
1. `0001_init.sql` — `users`, `oauth_links`, `devices`, `sessions`, `oauth_states`, `quota_metrics`
2. `0002_sync.sql` — `sync_manifests`, `sync_events`
3. `0003_leaderboards.sql` — `daily_challenges`, `replays`, `leaderboard_entries`
4. `0004_multiplayer.sql` — `matches`, `match_participants`
5. `0005_social.sql` — `friendships`, handle search index

---

## 4. Stage 2 — Staging Deployment & Verification

```sh
cd backend
npm run typecheck && npm test
npx wrangler deploy --env staging
```

Smoke-check staging endpoints:
1. `curl -fsS https://<staging>/health` -> `{"ok":true,"status":"healthy","environment":"staging",...}`
2. `curl -fsS -H "Authorization: Bearer $OPS_ADMIN_TOKEN" https://<staging>/ops/quota` -> `shedding_active: false`
3. Verify unauthenticated `GET /ops/quota` returns `401`.
4. Verify `Strict-Transport-Security`, `Content-Security-Policy: default-src 'none'; frame-ancestors 'none'`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, and `Referrer-Policy: no-referrer` headers are present.
5. Configure the desktop client with `TETRIS_ONLINE_URL=https://<staging>` (without `TETRIS_ALLOW_LOCALHOST_OAUTH`) and verify:
   - Real Google / GitHub / Discord OAuth PKCE loopback & device-code flows (no tokens in callback URLs)
   - Credential persistence in macOS Keychain / Windows Credential Manager / Linux Secret Service
   - Two-device `.tsav` sync (including winter snowmen tombstones & run-checkpoint conflict prompt)
   - Daily seed verification, replay submission, leaderboard query, and worldwide ghost race
   - Cross-network room-code multiplayer, matchmaking, spectator mode, disconnect/reconnect, and DO hibernation
   - Friend request/accept/remove/block + `Records -> Friends` filtering
   - Complete offline playability when `TETRIS_ONLINE_URL` points to an unreachable host

---

## 5. Stage 3 — Production Deployment & Rollback

Deploy production **only** after every Stage 2 check passes and the user explicitly approves:

```sh
cd backend
npx wrangler d1 export tetris-online-production --env production --output /secure-backups/prod-$(date +%F).sql
npx wrangler d1 migrations apply DB --env production --remote
npx wrangler deploy --env production
```

### Rollback Procedure
- **Worker code rollback:** `npx wrangler rollback --env production` (or re-deploy previous Git tag).
- **D1 restore from export:** Use the timestamped SQL export saved before migration (`npx wrangler d1 execute tetris-online-production --env production --remote --file /secure-backups/prod-YYYY-MM-DD.sql` on a fresh DB, or restore via Cloudflare D1 Time Travel).
- **Emergency traffic shedding:** Set `OPS_ADMIN_TOKEN` check + inspect `/ops/quota`; if approaching free-tier limits, non-essential routes automatically return `503 quota_shed` with `Retry-After` while local offline gameplay remains completely unaffected.

---

## 6. Client Release Build Configuration

Release builds enforce **HTTPS/WSS only** and disable localhost HTTP/WS flags:
- Keep `TETRIS_ALLOW_LOCALHOST_OAUTH=OFF` (default).
- Do **not** set `TETRIS_ALLOW_INSECURE_LOOPBACK_HTTP`.
- Distribute with **no** embedded secrets, client secrets, JWT signing keys, or admin tokens.
- Verify `build/bin/Tetris` and `Tetris.app` run with default `vsync=true`, `fpsCap=Auto` and operate 100% offline when `TETRIS_ONLINE_URL` is unset or unreachable.
