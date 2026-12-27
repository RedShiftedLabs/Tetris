# Online Ecosystem Final Verification Report (Phases 1–5)

**Scope** — Phase 5 local results at `cb1015d`. The follow-up includes live guest sync on staging. Google and GitHub authorization starts are verified on staging. Real user consent, token exchange and production remain unverified.

**Target Infrastructure:** Cloudflare Workers (TypeScript) + D1 (optional R2 Standard) + SQLite-backed Durable Objects (WebSocket hibernation) — ₹0/month free-tier target
**Client Stack:** Native C++20 / SDL3 / SDL_GPU / `libcurl` (HTTPS + WSS) / `nlohmann/json` / OS-native credential stores
**Date:** 2026-12-26

---

## Follow-up verification after Phase 5

The follow-up build passed TypeScript checks, 79 backend tests (75 standard and 4 multiplayer) and all 20 macOS CTest targets. Local Wrangler checks followed device verification through session polling with mock Google, GitHub and Discord identities. Real provider sign-in remains a staging check.

- D1 tests covered a full incompressible 2 MiB save plus header, corrupt data, transaction rollback, concurrent writes, retention and switching between D1 and emulated R2.
- Four local replays and three other save files round-tripped byte-for-byte through a temporary D1-only Worker. They totaled 49,051 bytes before compression, 10,114 bytes with DEFLATE, 5,362 bytes with v1 packing and 4,997 bytes with v2. The latest encoding saved 6.8% over v1 and 89.8% over the original files.
- A separate check uploaded second revisions of the four replays with new timestamps and recomputed checksums. The four copies added 24 bytes, taking the total for 11 revisions to 5,021 bytes. All four downloads matched their inputs. These figures sum `length(payload)` and exclude metadata, indexes and other database overhead. Different runs need their own bodies.
- The v2 replay codec preserved all nine C++ fixtures and passed a separate local check with 3,000 randomized inputs. Tests covered both CRC conventions, legacy encodings, account isolation, sync retention and deletion of a shared replay's original row. Both existing local D1 profiles passed length and SHA-256 checks after migration 0007. The deployed staging Worker uses D1 with migrations through 0008.
- In comparable macOS arm64 Release builds with system libraries, the app shrank from 51.19 to 11.95 MiB and the executable from 3.93 to 2.06 MiB. Audio went from 44.37 to 7.00 MiB. The 46 effects matched the source PCM and the 12 music tracks retained their decoded duration. The separate MinSizeRel package with static SDL3 and FreeType was 14.41 MiB and passed a startup smoke test after ZIP extraction.

### Staging guest sync

The [staging Worker](https://tetris-online-backend-staging.redshiftedlabs.workers.dev/health) serves HTTPS with mock OAuth disabled. Wrangler applied all eight D1 migrations. Its deployment check returned HTTP 403, so the Cloudflare API published the Wrangler bundle with the two staging secrets. The API confirmed the D1 and Durable Object bindings.

The [HTTP check](../backend/scripts/check-d1.mjs) verified guest access, refresh, a stale revision conflict, profile and replay downloads after retention, and session revocation after deletion. The native sync test also sent a disposable profile and stats event. Remote D1 checks confirmed cleanup. The operations endpoint returned 401 without a token and 200 with its staging token. The [macOS launcher](../scripts/PlayStaging.command) passed a Metal startup check using a separate staging save directory.

The tables below preserve the original Phase 5 counts.

## 1. Git Checkpoints

| Phase | Commit | Summary |
|---|---|---|
| Phase 1 | `9d256e5` | Backend auth, async HTTP client, OS credential store, and Account UI |
| Phase 2 | `a0e5ed8` | Cloud `.tsav` sync, conflict resolution, and winter persistence |
| Phase 3 | `6b14b76` | Verified global leaderboards, Daily seeds, replays, and ghost races |
| Phase 4 | `d7e0436` | Online room-code multiplayer, matchmaking, WSS Durable Objects, and spectator mode |
| Phase 5 | `cb1015d` | Friends & social system, security headers, `/ops/quota`, CI backend job, runbook & final report |

See the [progress tracker](ONLINE_PROGRESS.md) for milestone details and the [dependency inventory](DEPENDENCY_INVENTORY.md) for build inputs.

---

## 2. Verification Status Matrix (Strict Classification)

| Area | Classification | Evidence |
|---|---|---|
| Backend TypeScript typecheck (`tsc --noEmit`) | **PASSED** | `0` errors across all auth, sync, leaderboard, replay verifier, multiplayer, and social modules |
| Backend Vitest — `test/auth.spec.ts` | **PASSED (Emulated Miniflare)** | `15/15` passed (`isolatedStorage: true`) |
| Backend Vitest — `test/sync.spec.ts` | **PASSED (Emulated Miniflare)** | `11/11` passed (`isolatedStorage: true`) |
| Backend Vitest — `test/leaderboards.spec.ts` | **PASSED (Emulated Miniflare)** | `10/10` passed (`isolatedStorage: true`, including real `friendships` filtering) |
| Backend Vitest — `test/replayVerifier.spec.ts` | **PASSED (Emulated Miniflare)** | `18/18` passed (`isolatedStorage: true`, incl. `< 5 ms` p95 standard & `< 8 ms` p95 ~72k-tick CPU budget benchmarks) |
| Backend Vitest — `test/social.spec.ts` | **PASSED (Emulated Miniflare)** | `3/3` passed (`isolatedStorage: true`) |
| Backend Vitest — `test/multiplayer.spec.ts` | **PASSED (Emulated Miniflare)** | `4/4` passed (`vitest.mp.config.ts`, `isolatedStorage: false` for SQLite DO `.sqlite-shm` teardown compatibility) |
| Native C++ strict build (`tetris_strict_warnings`) | **PASSED** | `cmake --build build --parallel` built with `0` warnings under `-Wall -Wextra -Wpedantic -Wimplicit-int-float-conversion -Wfloat-conversion -Wnarrowing -Werror`; `/Applications/Tetris.app` reinstalled |
| CTest suite (all 20 targets) | **PASSED** | `20/20` passed (`23.59s`): `high_scores`, `gameplay`, `audio_mix`, `saved_runs`, `gamepads`, `versus_loopback`, `seasonal_foundation`, `winter_world`, `winter_plow`, `easter_eggs`, `seasonal_qa`, `online_crypto`, `credential_store`, `online_auth`, `online_sync`, `online_leaderboards`, `online_multiplayer`, `online_social`, `startup`, `bundle_startup` |
| Live local `wrangler dev` E2E — Auth / Sync / Leaderboards | **PASSED (Local Runtime)** | Migrations `0001`–`0005` applied locally; verified Phase 1–3 endpoints incl. real C++ Sprint 40L replay submit (`201`), dup (`200`), auth/anon cache isolation, `GET /replays/:id` (`200` + `304`), and account cleanup |
| Live local `wrangler dev` E2E — Multiplayer (3-client loopback WS) | **PASSED (Local Runtime)** | `TETRIS_LIVE_MP_URL=http://127.0.0.1:8789 ./build/online_multiplayer_tests` -> `LIVE_RELAY_MULTI_CLIENT_OK` (P1, P2, Spectator real `libcurl` WebSockets -> `RoomDO`, `start` seed sync, binary `Ping`/`Pong` RTT, binary `PeerInput` relay, cleanup) |
| Live local `wrangler dev` E2E — Social & `/ops/quota` | **PASSED (Local Runtime)** | `TETRIS_LIVE_SOCIAL_URL=http://127.0.0.1:8789 ./build/online_social_tests` -> `LIVE_SOCIAL_E2E_OK`; `GET /ops/quota` returned `200` with CSP/nosniff/DENY/no-referrer headers |
| Offline backend-outage resilience | **PASSED** | `TETRIS_ONLINE_URL=https://127.0.0.1:1 /Applications/Tetris.app/Contents/MacOS/Tetris --smoke-test` -> `OFFLINE_SMOKE_OK` (zero blocking on startup) |
| `score_tests` decoupling & secret scan | **PASSED** | `otool -L build/score_tests` shows only `libc++.1.dylib` and `libSystem.B.dylib`; zero secrets in `src/`, `tests/`, `backend/src/`, or `build/bin/Tetris`; no `.dev.vars` |
| Mocked OAuth providers (`Google`, `GitHub`, `Discord`) | **MOCKED (Stage 1)** | Verified PKCE S256, state validation, single-use `exchange_code`, zero tokens in callback URLs, and device flow locally via mock provider |
| Live device-code approval | **PENDING** | The [verification form](../backend/src/auth/device.ts) passed local mock checks after Phase 5. Real provider credentials are still required. |
| Windows Credential Manager / Linux Secret Service runtime | **NOT RUN ON MAC** | Source implemented in `src/platform/CredentialStore_{win,linux}.cpp`; runtime execution requires Windows/Linux CI or host |
| Stage 2 — Cloudflare staging | **GUEST SYNC PASSED** | Live D1 guest sync passed. The Worker lists Google and GitHub, both of which return the expected authorization origin and callback. Live linking remains unverified. Discord is pending. |
| Stage 3 — Public Production deploy & cross-network NAT test | **PENDING** | Gated on Stage 2 passing and explicit user approval before production deployment |

[Leaderboard tests](../backend/test/leaderboards.spec.ts) expect HTTP 200 for successful `DELETE /auth/account` and HTTP 404 for a subsequent request for the deleted replay.

**Summary Counts:**
- **Backend Vitest:** `61 passed / 0 failed` (`57` under `vitest.config.ts` + `4` under `vitest.mp.config.ts`)
- **CTest (macOS arm64):** `20 passed / 0 failed / 0 skipped`
- **External / Cross-OS Pending:** Stage 2/3 live Cloudflare & real OAuth apps; Windows/Linux native CI run once pushed to GitHub.

---

## 3. macOS Performance Benchmark (`./build/bin/Tetris --benchmark`)

Observed on Phase 5 final build (`arm64`, SDL_GPU Metal, `samples=4`, `fb=1920x1600`, `vsync=true`, `fpsCap=Auto` defaults preserved):

| Scenario | Frames | Avg (ms) | p50 (ms) | p95 (ms) | FPS |
|---|---:|---:|---:|---:|---:|
| Startup (`init=1580.54ms`, `first_frame=133.43ms`) | — | — | — | — | Total `1713.96ms` |
| `MainMenu_BloomFull` | 180 | 8.324 | 8.064 | 9.236 | 120.1 |
| `Gameplay_BloomFull` | 240 | 8.373 | 8.191 | 9.251 | 119.4 |
| `Stress_1kQuad_100Blk_24Txt` | 120 | 8.341 | 8.219 | 9.186 | 119.9 |
| `WinterBlizzard_5Snowmen_Plow` | 180 | 8.657 | 8.603 | 9.097 | 115.5 |
| Peak RSS | — | — | — | — | `165.64 MiB` |

All four frame-time p95 values were below the 16.67 ms budget for 60 Hz on this machine. These measurements do not establish maximum frame latency.
Debug binary size (`build/bin/Tetris` & `/Applications/Tetris.app/Contents/MacOS/Tetris`, unstripped with debug symbols): `18 MiB`.

---

## 4. Security Findings & Mitigations

1. **Phase 5 scan:** `rg` across `src/`, `tests/`, `backend/src/` and `strings` on `build/bin/Tetris` found zero secrets, signing keys, or `.dev.vars`.
2. **OAuth Token Hygiene:** Authorization code + PKCE `S256` with single-use 60s `exchange_code` prevents tokens from ever appearing in loopback callback URLs.
3. **Multiplayer Ticket Isolation:** WebSocket upgrades (`/mp/rooms/:code/ws?ticket=...`) use HMAC-signed single-use 60s tickets scoped to `{roomCode, userId, role, seat}` — never long-lived JWT access tokens.
4. **Hardened Response Headers:** Responses wrapped by the [Worker header helper](../backend/src/index.ts) return `Content-Security-Policy: default-src 'none'; frame-ancestors 'none'`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, and `Referrer-Policy: no-referrer` (plus `Strict-Transport-Security: max-age=31536000; includeSubDomains` in `staging` and `production`). Successful preflights and WebSocket upgrades bypass that helper.
5. **Quota & Abuse Protection:** In-isolate sliding-window rate limits on selected HTTP routes, per-socket token-bucket limits (`120 bin/s`, `20 text/s`) and size caps (`512 B` binary, `4 KB` text) in `RoomDO`, `25 MiB`/user storage quota across sync + replays, and `80%` estimated daily threshold on [selected routes](DEPLOYMENT_RUNBOOK.md#6-monitor-usage) returning `503 quota_shed` (`Retry-After`).
6. **Ops Endpoint Protection:** `GET /ops/quota` is open only in `development`/`test` and requires constant-time-verified `Authorization: Bearer $OPS_ADMIN_TOKEN` in `staging`/`production`.
7. **Deterministic Anti-Cheat:** Leaderboards never trust client scores or CRC32 checksums; `replayVerifier.ts` re-simulates every ranked `.tsav` replay deterministically with `Math.fround()` parity.

---

## 5. Known Caveats & Deployment Readiness

- Local tests passed across all five phases. The three-client run used plain WS on loopback. Live WSS and device approval remain unverified.
- Follow [DEPLOYMENT_RUNBOOK.md](DEPLOYMENT_RUNBOOK.md) for staging OAuth setup and the separate production approval process.
- **CI Backend Job Added:** `.github/workflows/build.yml` now runs `npm ci && npm run typecheck && npm test` in `backend/` alongside desktop matrix builds (`ubuntu-24.04`, `macos-latest`, `windows-latest`).
