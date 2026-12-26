# Online Ecosystem Progress Tracker

This document tracks implementation and verification status across Phases 1–5 of the offline-first Cloudflare + C++20 online ecosystem for Tetris.

---

## Phase Overview

| Phase | Scope | Status | Verification Summary |
|---|---|---|---|
| **Phase 1** | Backend foundation, async networking, auth, OS credential storage & Account UI | **Complete (Stage 1 Verified)** | 15/15 Vitest Miniflare specs pass; 16/16 CTest targets pass (0 warnings under `tetris_strict_warnings`); live `wrangler dev` E2E `[6/6]` + 3x concurrency repeat pass; Gate 2 cold-start audit PASS |
| **Phase 2** | Versioned binary cloud `.tsav` sync, conflict resolution & winter world persistence | **Complete (Stage 1 Verified)** | `test/sync.spec.ts` + `test/auth.spec.ts` Vitest Miniflare specs pass; `online_sync` + regression CTest targets pass (0 warnings under `tetris_strict_warnings`); live `wrangler dev` E2E pass; Gate 2 cold-start audit + repair verified |
| **Phase 3** | Verified global leaderboards, Daily Challenges, downloadable replays & ghost races | **Pending** | — |
| **Phase 4** | Online room-code multiplayer, matchmaking, WSS Durable Objects & spectator mode | **Pending** | — |
| **Phase 5** | Friends, social features, security hardening, profiling & production readiness | **Pending** | — |

---

## Phase 1 Milestones (`M1.1` – `M1.4`)

### M1.1 — CMake, CI & Platform Layer (`Complete`)
- **Files**: `cmake/Dependencies.cmake`, `CMakeLists.txt`, `.github/workflows/build.yml`, `docs/DEPENDENCY_INVENTORY.md`, `src/platform/{PlatformCrypto,CredentialStore,CredentialStore_mac,CredentialStore_win,CredentialStore_linux,LoopbackHttpServer,BrowserOpen}.*`, `tests/OnlineCrypto.cpp`, `tests/CredentialStore.cpp`.
- **Capabilities**:
  - `libcurl` (`>= 8.11` with WebSocket support) & `nlohmann/json` system-first resolution with pinned `FetchContent` fallbacks and `SYSTEM` includes.
  - Native OS SHA-256, CSPRNG, base64url, browser URL validation/launch (`https://` enforced unless `TETRIS_ALLOW_LOCALHOST_OAUTH` is set), ephemeral loopback callback listener, and OS credential stores (`SecItem*` on macOS, `CredWriteW` on Windows, `libsecret` / `0600` XDG fallback on Linux).
  - Decoupling of `score_tests` from `SDL3`, `libcurl`, and `src/platform/` preserved.
- **Verification**: `online_crypto` and `credential_store` CTest targets pass.

### M1.2 — Backend Auth & Core Worker (`Complete`)
- **Files**: `backend/package.json`, `backend/tsconfig.json`, `backend/wrangler.toml`, `backend/vitest.config.ts`, `backend/migrations/0001_init.sql`, `backend/src/{index,types,crypto,rateLimit}.ts`, `backend/src/auth/{providers,routes}.ts`, `backend/test/auth.spec.ts`.
- **Capabilities**:
  - Cloudflare Worker + D1 schema (`users`, `oauth_links`, `devices`, `sessions`, `oauth_states`, `quota_metrics`) with parameterized queries and `ON DELETE CASCADE` hard account deletion (+ R2 user prefix purge).
  - Guest bootstrap, PKCE `S256` OAuth (`Google`, `GitHub`, `Discord`, plus dev/test mock OAuth), single-use 60s `exchange_code` (zero tokens in callback URLs), Device Authorization Flow (`/auth/device/start`, `/auth/device/poll`), refresh token rotation & reuse rejection, linked-device listing/revocation, sliding-window rate limiting, payload caps, strict CORS allowlist, and buffered quota circuit breaker (`503 quota_shed` at >= 80% daily ceiling).
- **Verification**: `npm --prefix backend test` (`vitest run` with `@cloudflare/vitest-pool-workers` / Miniflare) passes **15/15** tests.

### M1.3 — C++ Async HTTP & Auth Client (`Complete`)
- **Files**: `src/online/{OnlineTypes,HttpClient,OnlineClient,AuthService}.*`, `tests/OnlineAuth.cpp`.
- **Capabilities**:
  - Non-blocking `libcurl` multi executor on dedicated `std::jthread` with `< 50 ms` cancellation, bounded queue (64), GET deduplication, exponential backoff with jitter, strict TLS peer/host verification, and main-thread `DrainCallbacks()`.
  - Single-flight refresh coalescing, PKCE loopback OAuth + device-code flow polling, guest sign-in, device list/revocation, sign-out, and account deletion.
- **Verification**: `online_auth` CTest target passes.

### M1.4 — Account UI & Application Hook (`Complete`)
- **Files**: `src/Core/Application.{h,cpp}`, `src/UI/SettingsWidgets.{h,cpp}`, `src/States/{SettingsState,MainMenuState}.{h,cpp}`, `docs/ONLINE_PROGRESS.md`.
- **Capabilities**:
  - `Application` owns `std::unique_ptr<Online::OnlineClient> m_onlineClient`, initializes it cleanly without blocking, pumps `m_onlineClient->DrainCallbacks()` once per frame on the main thread inside `PumpEventsAndUpdate()`, shuts down cleanly in `Shutdown()`, and exposes `Online()`.
  - `SettingsUI::Category::Account` added cleanly (`Account = 6`, `SavesReset = 7`, `Count = 8`) with `InfoReadout` value-color styling across `DarkCosmic`, `FrostLight`, `System`, and `Winter`.
  - `SettingsState` `"Account"` tab provides live status readout (`Offline`, `Connecting`, `Authenticated (@handle · Guest/Linked)`, `Error`, `QuotaShed`), unconfigured `TETRIS_ONLINE_URL` guidance, reduced-security credential-store notice (`IsReducedSecurityCredentialStore()`), `Continue as Guest`, `Browser (PKCE)` / `Device Code` sign-in method toggle, `Google` / `GitHub` / `Discord` sign-in & linking, pending OAuth / device-code (`user_code` + `verification_uri`) banner with `Cancel Sign-In`, `Linked Devices` refresh/selector/`Revoke selected device` (`ActionConfirm`), `Sign out` (`ActionConfirm`), and `Delete account` (`ActionConfirm`), with safe async focus-preserving UI updates.
  - `MainMenuState::Home` renders a subtle, theme-compatible online status pill in the top-right corner (registered as a Winter obstacle) that opens `SettingsState` directly on `Category::Account` (`SettingsState::OpenAccount()`).
- **Verification**:
  - `cmake --build build --parallel`: **0 warnings** under `tetris_strict_warnings`.
  - `ctest --test-dir build --output-on-failure`: **16/16** targets passed (`high_scores`, `gameplay`, `audio_mix`, `saved_runs`, `gamepads`, `versus_loopback`, `seasonal_foundation`, `winter_world`, `winter_plow`, `easter_eggs`, `seasonal_qa`, `online_crypto`, `credential_store`, `online_auth`, `startup`, `bundle_startup`).

---

## Phase 2 Milestones (`M2.1` – `M2.3`)

### M2.1 — Backend Sync & R2 (`Complete`)
- **Files**: `backend/migrations/0002_sync.sql`, `backend/src/sync/routes.ts`, `backend/src/index.ts`, `backend/test/sync.spec.ts`.
- **Capabilities**:
  - D1 schema (`sync_manifests`, `sync_events` with `ON DELETE CASCADE` foreign keys) and R2 object storage under user-scoped keys with revision retention (`RETENTION_REVISIONS_PER_SLOT = 2`).
  - Authenticated `/sync/*` routes wired in `backend/src/index.ts`: `GET /sync/manifest`, `PUT /sync/upload/:slot` (with `If-Match` optimistic concurrency returning `409` + `current` slot metadata on mismatch, `ETag` / `X-Sync-Revision` / `X-Sync-Sha256` headers, `.tsav` header + CRC32 validation, per-slot size caps, and `25 MB` per-user quota), `GET /sync/download/:slot` (`ETag` / `If-None-Match` `304`), and `POST` / `GET /sync/events` (idempotent `event_id` deduplication, batched up to 50 events, and server-side cumulative stats + `unlockedBits` + `records_clear_gen` summary).
- **Verification**: `test/sync.spec.ts` + `test/auth.spec.ts` Vitest Miniflare specs pass; live `wrangler dev` E2E verified.

### M2.2 — C++ Sync Engine, Merge & Winter Persistence (`Complete`)
- **Files**: `src/Core/BinarySave.*`, `src/Seasonal/{WinterSave,WinterWorld,SnowmanSystem}.*`, `src/online/{OnlineTypes,SaveMerge,SyncEngine,OnlineClient}.*`, `CMakeLists.txt`, `tests/OnlineSync.cpp`.
- **Capabilities**:
  - `BinarySave::WriteRawPacket` writes validated `.tsav` packets verbatim atomically (preserving cloud `savedUnixMs` and `sha256` across pulls, `.bak` restoration, and `KeepBoth` cloud snapshots) while keeping `BinarySave` standalone for `score_tests`.
  - `WinterSave` / `SnowmanSystem` / `WinterWorld` add stable UUIDv4 tracking, `winter-sync.tsav` tombstone sidecar persistence, cross-year archive reconciliation, and `ApplyMergedWinter(..., persistToDisk)` to avoid rewriting `winter.tsav` on clean pulls.
  - `SaveMerge` & `SyncEngine` implement SHA-256 / revision skip, `sync-state.tsav` persistent outbox + dirty-slot tracking, pre-online baseline stats seeding (`seed_<deviceId>`), field-level LWW `Settings` merge with atomic `Settings::players` validation/recovery, `records_clear` generation-aware top-10 merge, winter snowman/accessory CRDT + tombstone merge, best-replay merge, automatic `409` retry-with-merge, `.bak` / cloud corruption recovery, and explicit run-checkpoint conflict detection + `UseCloud` / `KeepLocal` / `KeepBoth` resolution.
- **Verification**: `online_sync` (`tests/OnlineSync.cpp`) and regression CTest targets (`high_scores`, `saved_runs`, `winter_world`, `seasonal_qa`, `online_auth`) pass with 0 compiler warnings under `tetris_strict_warnings`.

### M2.3 — Sync Status, Conflict UI & Application Hook (`Complete`)
- **Files**: `src/Core/Application.{h,cpp}`, `src/States/{GameplayState,SettingsState,MainMenuState}.{h,cpp}`, `docs/ONLINE_PROGRESS.md`.
- **Capabilities**:
  - `Application` triggers startup sync when authenticated, installs `SetSlotAppliedCallback` to hot-reload `profile.tsav`, `records.tsav`, and `winter.tsav` (triggering `NotifyWinterChanged(false)` only when season archival changes state), and increments `SyncApplyEpoch()`.
  - `GameplayState` queues `stats_delta` events and notifies `SyncEngine` on settings/tag edits, high-score updates, run checkpoints, and personal-best replays.
  - `MainMenuState` displays live sync/conflict status in the home status pill, notifies `NotifyRecordsChanged` on leaderboard tag renames (`CommitRenameRecord`), and exposes inline `Keep Local` / `Use Cloud` / `Account` conflict resolution on the Saved Run screen.
  - `SettingsState` `"Account"` tab displays live sync status, last-sync timestamp, pending upload/outbox counts, `Sync now`, and per-slot conflict resolution controls (`Keep Local` / `Use Cloud` / `Keep Both`), plus triggers `NotifySettingsSaved` / `NotifyRecordsChanged` / `NotifyWinterChanged` across Saves & Reset actions.
- **Verification**: Full build (`cmake --build build --parallel`) compiles with 0 warnings under `tetris_strict_warnings`; Gate 2 cold-start audit and repair fixes verified.

---

## Stage 1 (Local) vs Stage 2/3 (Live Cloud) Blockers

- **Stage 1 (Autonomous Local Development)**: Verified locally using Miniflare (`vitest-pool-workers`), mock OAuth endpoints, loopback HTTP listeners, and native builds.
- **Stage 2 (Live Staging) & Stage 3 (Production) — Externally Blocked Pending User Action**:
  1. **Cloudflare Authentication & Resource Provisioning**: Requires interactive `wrangler login` and provisioning real D1 databases (`database_id` placeholders in `backend/wrangler.toml`) and R2 buckets within the ₹0/month free tier.
  2. **OAuth Provider Registration**: Requires creating real OAuth applications for Google, GitHub, and Discord and injecting `JWT_SIGNING_KEY` and `*_CLIENT_ID` / `*_CLIENT_SECRET` via `wrangler secret put` (or local `.dev.vars`, gitignored).
  3. **Public Deployment Authorization**: Staging/production `wrangler deploy` and `ALLOWED_ORIGINS` finalization remain gated on explicit user approval.

---

## Known Caveats & Notes

- **Offline-First Default**: When `TETRIS_ONLINE_URL` is unset or the backend is unreachable, `OnlineClient` performs zero blocking calls on startup or render/gameplay frames; all local gameplay, `.tsav` saves, LAN/TCP Versus, `--smoke-test`, and `--benchmark` operate identically.
- **Linux Credential Store Fallback**: On headless or minimal Linux environments without a D-Bus Secret Service daemon, `CredentialStore_linux` falls back to a `0600` XDG file (`IsReducedSecurityCredentialStore() == true`) and surfaces an explicit notice in the Account tab.
- **Local Loopback OAuth Builds**: Release builds enforce `https://` for browser OAuth URLs; local `http://127.0.0.1` / `http://[::1]` OAuth flows require `TETRIS_ALLOW_LOCALHOST_OAUTH=ON` at configure time or `TETRIS_ALLOW_INSECURE_LOOPBACK_HTTP=1` in the environment.
- **Sync Metadata Sidecars**: Offline outbox queues, slot revisions, and LWW field timestamps live in `sync-state.tsav`, while Winter snowman/accessory UUIDs and deletion tombstones live in `winter-sync.tsav`; both remain strictly local and are excluded from cloud slots (reconstructed from `/sync/events` on new devices).
- **Explicit Run-Checkpoint Conflicts & Recovery**: Divergent active run checkpoints (`run-*.tsav`) are never silently overwritten—users resolve them explicitly (`Keep Local`, `Use Cloud`, or `Keep Both` saving `*-cloud.tsav`) from the Saved Run screen or Account tab. Corrupted primary `.tsav` files automatically recover from `.bak` (preserving original header timestamps/SHA-256 via `WriteRawPacket`) or fall back to cloud pull when both local copies are corrupt.
