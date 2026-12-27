# Online Ecosystem Progress Tracker

The phase totals below are cumulative snapshots at each milestone. See the [verification report](ONLINE_VERIFICATION_REPORT.md) for the final local results and the [deployment runbook](DEPLOYMENT_RUNBOOK.md) for staging and production checks.

**Storage update** — [Migration 0006](../backend/migrations/0006_object_chunks.sql) and the [storage adapter](../backend/src/storage.ts) replace the earlier R2 requirement with compressed D1 storage. [Migration 0007](../backend/migrations/0007_replay_sharing.sql) lets an account share matching replay bodies between sync and ranked copies. The Worker still reads the original raw, DEFLATE and v1 packed objects. The original milestone notes below describe the initial R2 implementation.

**After Phase 5** — [Device approval](../backend/src/auth/device.ts) now uses a browser form and the shared OAuth callback. Settings separates the code from the copyable link. Polling respects HTTP 429 retry delays. Local verification passed with mock providers. Real provider checks remain pending.

---

## Phase Overview

| Phase | Scope | Status | Verification Summary |
|---|---|---|---|
| **Phase 1** | Backend foundation, async networking, auth, OS credential storage & Account UI | **Complete (Stage 1 Verified)** | 15/15 Vitest Miniflare specs pass; 16/16 CTest targets pass (0 warnings under `tetris_strict_warnings`); live `wrangler dev` E2E `[6/6]` + 3x concurrency repeat pass; Gate 2 cold-start audit PASS |
| **Phase 2** | Versioned binary cloud `.tsav` sync, conflict resolution & winter world persistence | **Complete (Stage 1 Verified)** | `test/sync.spec.ts` + `test/auth.spec.ts` Vitest Miniflare specs pass; `online_sync` + regression CTest targets pass (0 warnings under `tetris_strict_warnings`); live `wrangler dev` E2E pass; Gate 2 cold-start audit + repair verified |
| **Phase 3** | Verified global leaderboards, Daily Challenges, downloadable replays & ghost races | **Complete (Stage 1 Verified)** | `tsc --noEmit` (0 errors); 54/54 Vitest Miniflare specs pass (incl. `leaderboards.spec.ts` 10/10 & `replayVerifier.spec.ts` 18/18); 18/18 CTest targets pass; `online_leaderboards` 3x repeat pass; live `wrangler dev` E2E pass |
| **Phase 4** | Online room-code multiplayer, matchmaking, WSS Durable Objects & spectator mode | **Complete (Stage 1 Verified)** | `tsc --noEmit` (0 errors); 58/58 Vitest specs pass (`multiplayer.spec.ts` 4/4 via SQLite DOs); 19/19 CTest targets pass (0 warnings under `tetris_strict_warnings`); `online_multiplayer` 3x repeat pass; live 3-client C++ loopback WS `wrangler dev` E2E pass |
| **Phase 5** | Friends, social features, security hardening, profiling & production readiness | **Complete (Stage 1 Verified)** | `tsc --noEmit` (0 errors); 61/61 Vitest specs pass (incl. `social.spec.ts` 3/3 & real `friendships` LB integration); 20/20 CTest targets pass (0 warnings under `tetris_strict_warnings`); live `wrangler dev` social + 3-client loopback WS E2E + `/ops/quota` pass; offline outage smoke test pass; runbook & final report complete |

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
  - Guest bootstrap, PKCE `S256` OAuth (`Google`, `GitHub`, `Discord`, plus dev/test mock OAuth), single-use 60s `exchange_code` (zero tokens in callback URLs), device-code start and polling with mock approval (`/auth/device/start`, `/auth/device/poll`), refresh token rotation & reuse rejection, linked-device listing/revocation, sliding-window rate limiting, payload caps, strict CORS allowlist, and buffered quota circuit breaker (`503 quota_shed` at >= 80% daily ceiling).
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
  - **Settings → Account** shows the cloud save status and last sync. The bundled server offers guest access with explicit upload confirmation. Friends, devices and account management expand separately. Custom servers retain browser and device sign-in options. Offline play and local saves remain available without a server.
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
  - Authenticated `/sync/*` routes wired in `backend/src/index.ts`: `GET /sync/manifest`, `PUT /sync/upload/:slot` (with `If-Match` optimistic concurrency returning `409` + `current` slot metadata on mismatch, `ETag` / `X-Sync-Revision` / `X-Sync-Sha256` headers, `.tsav` header + CRC32 validation, per-slot size caps, and `25 MiB` per-user quota), `GET /sync/download/:slot` (`ETag` / `If-None-Match` `304`), and `POST` / `GET /sync/events` (idempotent `event_id` deduplication, batched up to 50 events, and server-side cumulative stats + `unlockedBits` + `records_clear_gen` summary).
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

## Phase 3 Milestones (`M3.1` – `M3.3`)

### M3.1 — Backend Leaderboards, Daily Seeds & Replay Verifier (`Complete`)
- **Files**: `backend/migrations/0003_leaderboards.sql`, `backend/src/leaderboards/{replayVerifier,routes}.ts`, `backend/src/index.ts`, `backend/test/{replayVerifier,leaderboards}.spec.ts`.
- **Capabilities**:
  - D1 schema (`daily_challenges`, `replays`, `leaderboard_entries`) with one-best-per-user-per-bucket uniqueness (`daily`, `weekly`, `seasonal`, `all_time`), separate score-ranked and time-ranked (`Sprint`) indexes, 25 MiB user storage cap, SHA-256 deduplication, R2 rollback on D1 failure, and atomic `DELETE ... RETURNING r2_key` unreferenced-replay pruning (retaining latest 20 + PB-referenced replays).
  - Deterministic TypeScript `.tsav` replay verifier (`replayVerifier.ts`) with exact `MT19937`, `PieceGenerator` 7-bag, SRS/`SRS+` kicks, `Math.fround()` float32 `TetrisGame` + `PlayerInput` simulation, `Zen`/versus exclusion, 256 KB / 60,000-span / 72,000-tick caps, and exact score/lines/elapsedMs validation.
  - Endpoints wired in `backend/src/index.ts`: `POST /leaderboards/submit`, `GET /leaderboards` (`Global`/`Friends` with graceful `friendships`-table-absent fallback, pagination, per-user ETag isolation, 15s public cache), `GET /daily/today`, `GET /daily/seed/:date`, and `GET /replays/:id` (`X-Replay-Sha256`, `304`), plus `503 quota_shed` circuit breaker coverage.
- **Verification**: `npm --prefix backend run typecheck` (`tsc --noEmit`, **0 errors**), `npm --prefix backend test` (`vitest run`: **54/54** passed across `leaderboards.spec.ts` 10/10, `sync.spec.ts` 11/11, `auth.spec.ts` 15/15, `replayVerifier.spec.ts` 18/18 incl. Workers 10 ms CPU budget benchmarks: standard runs `< 5 ms` p95 and ~72k-tick max-budget `< 8 ms` p95), and live local `wrangler dev` E2E (`SUBMIT: 201` Sprint 40L, `DUP_SUBMIT: 200 duplicate=True`, `LB_QUERY_AUTH: private, no-store`, `LB_QUERY_ANON: public, max-age=15`, `REPLAY_DOWNLOAD: 200` + `X-Replay-Sha256` + `304`, account deletion and subsequent replay lookup (see the [test assertions](../backend/test/leaderboards.spec.ts) for HTTP 200 and 404 respectively)).

### M3.2 — C++ Leaderboard/Replay Services & Simulation Parity (`Complete`)
- **Files**: `src/Logic/GameMode.h`, `src/Core/Replay.{h,cpp}`, `src/online/{LeaderboardService,ReplayService,OnlineClient}.{h,cpp}`, `src/online/OnlineTypes.h`, `CMakeLists.txt`, `tests/OnlineLeaderboards.cpp`.
- **Capabilities**:
  - Extended `RunConfig` with `dailyDate`, `dailyServerVerified`, `ghostReplay`, and `ghostLabel` while preserving default construction and standalone `score_tests`.
  - Added `ReplayData::SerializeBytes` / `ParseBytes` reusing `.tsav` `SaveKind::Replay` framing.
  - `LeaderboardService` provides async `SubmitReplay` / `SubmitReplayBytes` (with 401 refresh retry), `Query` (30s per-user LRU cache with ETag `304` revalidation and cache invalidation on submit/auth change), and `FetchDailyToday` / `FetchDailySeed` (with offline/`503` fallback to `DailySeed()`).
  - `ReplayService` downloads `.tsav` replays with SHA-256 + `X-Replay-Sha256` verification, verbatim `BinarySave::WriteRawPacket` disk caching (`replay-cache/`, LRU cap 32), and main-thread callbacks.
- **Verification**: `cmake --build build --parallel` (exit 0, incremental sync), `ctest --test-dir build --output-on-failure` (**18/18** passed in 13.19s incl. `online_leaderboards`), `online_leaderboards --repeat until-fail:3` (**3/3** passed in 3.23s), and `otool -L build/score_tests` confirms zero `SDL3`/`libcurl` linkage.

### M3.3 — Native Leaderboard UI, Daily Seeds & Worldwide Ghost Races (`Complete`)
- **Files**: `src/States/{MainMenuState,GameplayState}.{h,cpp}`, `src/UI/UI.{h,cpp}`, `docs/ONLINE_PROGRESS.md`.
- **Capabilities**:
  - `MainMenuState::Records` adds `Local | Global | Friends` scope tabs, `All-Time | Seasonal | Weekly | Daily` period tabs, mode/Sprint-target selectors (`Zen` explicitly marked local-only), `Prev`/`Next` pagination, `Refresh`, caller `myRank`/`myBest` delta footer, and non-blocking `Watch` replay & `Race Ghost` download/launch actions across `Marathon`, `Sprint`, `Ultra`, and `Daily`.
  - `MainMenuState::SoloSetup` asynchronously fetches `/daily/today` or `/daily/seed/:date` for Daily runs, keeping `dailyDate` separate from server `seed` and displaying `"Daily seed: Server Verified"` vs `"Daily seed: Offline Fallback"` while discarding stale async responses.
  - `GameplayState` stores Daily local high scores under `dailyDate` (`YYYYMMDD`), generalizes ghost racing across `Marathon`, `Sprint`, `Ultra`, and `Daily` (with Sprint local PB ghost fallback), and auto-submits eligible completed ranked replays on `FinishRun` with non-blocking GameOver status (`"Submitting replay..."`, `"Verified..."`, `"Submission failed — saved locally"`, `"Local only"` / `"Unranked"`).
  - `UI` (`Render`, `Stats`, `GhostBoard`) renders customizable `ghostLabel`, ghost score/line progress, and live pace deltas (`+XL vs GHOST` for Sprint; `+X / -X pts vs GHOST` for Marathon, Ultra, and Daily) across all themes without blocking frames.
- **Verification**: `cmake --build build --parallel` (exit 0), `18/18` CTest targets (incl. `startup` and `bundle_startup`), and `./build/bin/Tetris --benchmark` exited `0` (`Gameplay_BloomFull avg=8.427ms / 118.7 fps`, `WinterBlizzard_5Snowmen_Plow avg=9.055ms / 110.4 fps`, `PeakRSS=143.97 MiB`).

---

## Phase 4 Milestones (`M4.1` – `M4.3`)

### M4.1 — SQLite Durable Objects (`RoomDO`, `MatchmakerDO`), Binary Protocol & D1 Schema (`Complete`)
- **Files**: `backend/migrations/0004_multiplayer.sql`, `backend/src/mp/{protocol,tickets,RoomDO,MatchmakerDO,routes}.ts`, `backend/src/index.ts`, `backend/vitest.config.ts`, `backend/vitest.mp.config.ts`, `backend/package.json`, `backend/test/multiplayer.spec.ts`.
- **Capabilities**:
  - D1 tables `matches` and `match_participants` (`ON DELETE CASCADE` on `users(id)`).
  - Shared compact big-endian binary protocol (`InputFrame` 16 B, `PeerInput` 17 B, `StateHash` 14 B, bounded `Snapshot` 32 B + <= 200 B RLE, `ResultClaim` 38 B, `Ping`/`Pong` 10 B).
  - HMAC-signed single-use 60s WS tickets scoped to `{roomCode, userId, role, seat}` (zero long-lived JWTs in WS query URLs).
  - SQLite-backed `RoomDO` with WebSocket hibernation (`acceptWebSocket`), 6-char Crockford Base32 room codes, max 2 players / 4 read-only spectators, 30 min max room lifetime & 5 min idle alarm cleanup, 30s reconnect grace + bounded input ring buffer (240 frames/seat) catchup, per-socket token-bucket rate limits (120 bin/s, 20 text/s) & size caps (512 B binary, 4 KB text), `StateHash` desync detection, D1-validated match results & forfeit handling, and mutual rematch with fresh seed.
  - SQLite-backed `MatchmakerDO` FIFO queue segmented by `rules` (`battle` | `race`), caller-only status/cancel isolation (`403`), and 60s alarm expiry.
  - Authenticated `/mp/*` routes (`POST /mp/rooms`, `GET /mp/rooms/:code`, `POST /mp/rooms/:code/join`, `GET /mp/rooms/:code/ws`, `POST /mp/matchmake/join`, `GET /mp/matchmake/status/:id`, `DELETE /mp/matchmake/:id`, `GET /mp/matches/history`) wired with `503 quota_shed` circuit breaker coverage.
- **Verification**: `npm --prefix backend run typecheck` (`0` errors) and `npm --prefix backend test` (**58/58** passed: 54/54 under `vitest.config.ts` with `isolatedStorage: true` + 4/4 `multiplayer.spec.ts` under `vitest.mp.config.ts`).

### M4.2 — C++ WSS Client, Binary Protocol, MultiplayerService & `RaceLink` Relay (`Complete`)
- **Files**: `src/online/{MpProtocol.h,WsClient.h,WsClient.cpp,MultiplayerService.h,MultiplayerService.cpp,OnlineClient.h,OnlineClient.cpp}`, `src/Core/{RaceLink.h,RaceLink.cpp}`, `CMakeLists.txt`, `tests/OnlineMultiplayer.cpp`.
- **Capabilities**:
  - Byte-for-byte matching `Online::Mp` binary encode/decode + deterministic `HashRaceState` (FNV-1a over boards & garbage).
  - Non-blocking `WsClient` backed by `libcurl` (`CURLOPT_CONNECT_ONLY=2L`, `curl_ws_send`/`curl_ws_recv`) on a dedicated `std::jthread`, strict TLS verification (`wss://` only unless loopback dev flag enabled), bounded TX/RX queues, fragment reassembly, and graceful close/shutdown.
  - `MultiplayerService` integrated into `OnlineClient::Multiplayer()` with single-flight 401 refresh retry (`AuthService::RefreshNow`).
  - `RaceLink` extended with relay mode (`ConnectRelay`, `SendRelayInput`, `ReceiveRelayInput`, `SendRelayControl`, `ReceiveRelayControl`, `SendStateHash`, `SendSnapshot`, `SendResultClaim`, `SendPing`, `RttMs`, `Seat`, `IsSpectator`, `RoomCode`) while preserving direct TCP & LAN discovery unchanged.
- **Verification**: `cmake --build build --parallel` (0 warnings under `tetris_strict_warnings`), `ctest --test-dir build --output-on-failure` (**19/19** passed in 27.67s incl. `versus_loopback` and `online_multiplayer`), `online_multiplayer --repeat until-fail:3` (**3/3** passed in 0.37s), live 3-client C++ loopback WS `wrangler dev` E2E (`LIVE_RELAY_MULTI_CLIENT_OK` with local `0004_multiplayer.sql` applied), and `otool -L build/score_tests` confirms zero `SDL3`/`libcurl` linkage.

### M4.3 — Native Online Lobby, Room-Code Entry, Matchmaking & Spectator UI (`Complete`)
- **Files**: `src/States/{VersusState.h,VersusState.cpp}`, `docs/ONLINE_PROGRESS.md`.
- **Capabilities**:
  - `VersusState::Page::Lobby` preserves Direct TCP (`Port`, `Host TCP`, `Join IP`) & LAN discovery alongside `Quick Match`, `Create Room`, and `Join by Room Code` (`Page::RoomCode` with clipboard paste + `Player`/`Spectator` toggle).
  - `Page::RelayWaiting` shows room code + `Copy Room Code`, matchmaking elapsed timer/cancel, host rules toggle, ready state sync, and spectator count.
  - In-game relay HUD shows `ROOM XXXXXX · XX ms` / `[SPEC]`, peer disconnect (30s grace) / desync alerts, periodic `StateHash` (60 ticks) & bounded metadata `Snapshot` (30 ticks), spectator dual-stream playback, server-validated `ResultClaim` / `match_end` note on finish, and mutual WSS `Rematch`.
- **Verification**: Full build (0 warnings), `19/19` CTest targets (incl. `startup` and `bundle_startup`), and `./build/bin/Tetris --benchmark` exited `0` (`Gameplay_BloomFull avg=4.683ms / 213.5 fps`, `WinterBlizzard_5Snowmen_Plow avg=13.088ms / 76.4 fps`, `PeakRSS=156.22 MiB`).

---

## Phase 5 Milestones (`M5.1` – `M5.3`)

### M5.1 — Backend Social (`friendships`), Security Hardening & `/ops/quota` (`Complete`)
- **Files**: `backend/migrations/0005_social.sql`, `backend/src/social/routes.ts`, `backend/src/types.ts`, `backend/src/index.ts`, `backend/test/social.spec.ts`, `backend/test/leaderboards.spec.ts`.
- **Capabilities**:
  - Canonical `friendships` table (`CHECK(user_id < friend_id)`, `ON DELETE CASCADE`) integrated directly with Phase 3 `GET /leaderboards?scope=friends`.
  - Authenticated `/friends/*` routes: list, handle prefix search (honoring `privacy_flags & 1` and blocks), send request (with reciprocal auto-accept, 200-friend / 50-pending caps), accept/reject, remove, block/unblock (only the blocker can unblock), and `503 quota_shed` circuit breaker.
  - Hardened API headers (`Content-Security-Policy: default-src 'none'; frame-ancestors 'none'`, `Strict-Transport-Security` in staging/production) and `GET /ops/quota` (dev/test open; staging/production gated by constant-time `OPS_ADMIN_TOKEN`).
- **Verification**: `npm --prefix backend run typecheck` (`0` errors) and `npm --prefix backend test` (**61/61** passed across 6 files).

### M5.2 — C++ `FriendsService` & Native Friends UI (`Complete`)
- **Files**: `src/online/{FriendsService.h,FriendsService.cpp,OnlineClient.h,OnlineClient.cpp}`, `src/States/{SettingsState.h,SettingsState.cpp}`, `CMakeLists.txt`, `tests/OnlineSocial.cpp`.
- **Capabilities**:
  - `FriendsService` integrated into `OnlineClient::Friends()` with single-flight `401` refresh retry (`RefreshNow`) and full offline validation.
  - `SettingsState` `Category::Account` adds `Friends` readout, inline `Add friend (@handle)` text input, `Incoming request` stepper with `Accept` / `Decline`, and `Selected friend` stepper with `Remove friend` (`ActionConfirm`) and `Block player` (`ActionConfirm`), preserving Dark Cosmic, Frost Light, System, and Winter themes.
- **Verification**: `cmake --build build --parallel` (0 warnings under `tetris_strict_warnings`), `ctest --test-dir build --output-on-failure` (**20/20** passed in 23.59s), live `wrangler dev` social E2E (`LIVE_SOCIAL_E2E_OK`), live 3-client C++ loopback WS E2E (`LIVE_RELAY_MULTI_CLIENT_OK`), and offline backend-outage smoke test (`OFFLINE_SMOKE_OK`).

### M5.3 — CI Backend Job, Deployment Runbook & Final Verification Report (`Complete`)
- **Files**: `.github/workflows/build.yml`, `docs/DEPLOYMENT_RUNBOOK.md`, `docs/ONLINE_VERIFICATION_REPORT.md`, `docs/ONLINE_PROGRESS.md`.
- **Capabilities**:
  - Added `backend` job to `.github/workflows/build.yml` (`npm ci`, `typecheck`, `npm test`).
  - Documented Stage 2/3 staging & production deployment, D1 backups/migrations, rollback procedures, OAuth setup, and ₹0/month free-tier guardrails in `docs/DEPLOYMENT_RUNBOOK.md`.
  - Generated final strict verification matrix, benchmark results (`Gameplay_BloomFull avg=8.373ms / 119.4 fps`, `WinterBlizzard_5Snowmen_Plow avg=8.657ms / 115.5 fps`, `PeakRSS=165.64 MiB`), and security audit in `docs/ONLINE_VERIFICATION_REPORT.md`.

---

## Live deployment status

- Stage 1 used local Wrangler, Miniflare, mock OAuth and native builds. Loopback WS tests leave TLS and cross-network behavior unverified.
- Stage 2 guest sync is live on the [staging Worker](https://tetris-online-backend-staging.redshiftedlabs.workers.dev/health) with isolated D1 storage and migrations through [0008](../backend/migrations/0008_storage_quota.sql). Guest sign-in, refresh, save and replay round trips, stats sync and account cleanup passed. Google and GitHub are registered on staging and return authorization URLs. Google is in testing. Discord needs a registration and credentials. Mock OAuth is disabled.
- Stage 3 requires staging verification and explicit production approval. Verify live device sign-in using the [release checklist](DEPLOYMENT_RUNBOOK.md).

## Known Caveats & Notes

- **Offline-First Default**: When `TETRIS_ONLINE_URL` is explicitly empty or the backend is unreachable, `OnlineClient` performs zero blocking calls on startup or render/gameplay frames; all local gameplay, `.tsav` saves, LAN/TCP Versus, `--smoke-test`, and `--benchmark` operate identically.
- **Linux Credential Store Fallback**: On headless or minimal Linux environments without a D-Bus Secret Service daemon, `CredentialStore_linux` falls back to a `0600` XDG file (`IsReducedSecurityCredentialStore() == true`) and surfaces an explicit notice in the Account tab.
- For local HTTP browser sign-in, configure CMake with `-DTETRIS_ALLOW_LOCALHOST_OAUTH=ON`. The runtime override `TETRIS_ALLOW_INSECURE_LOOPBACK_HTTP=1` enables loopback transport, but the [default browser launcher](../src/platform/BrowserOpen.cpp) still checks the compile-time flag.
- **Sync Metadata Sidecars**: Offline outbox queues, slot revisions, and LWW field timestamps live in `sync-state.tsav`, while Winter snowman/accessory UUIDs and deletion tombstones live in `winter-sync.tsav`; both remain strictly local and are excluded from cloud slots.
- **Explicit Run-Checkpoint Conflicts & Recovery**: Divergent active run checkpoints (`run-*.tsav`) are never silently overwritten—users resolve them explicitly (`Keep Local`, `Use Cloud`, or `Keep Both` saving `*-cloud.tsav`) from the Account tab. The Saved Run screen offers Keep Local and Use Cloud directly. Corrupted primary `.tsav` files automatically recover from `.bak` (preserving original header timestamps/SHA-256 via `WriteRawPacket`) or fall back to cloud pull when both local copies are corrupt.
