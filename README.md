# <img src="packaging/Tetris.png" width="44" alt=""> Tetris

A cross-platform falling-block game written in C++20 and powered natively by **SDL3** and **SDL_GPU** (Metal on macOS, Vulkan on Linux, Direct3D 12 on Windows). Features 7-bag piece generation, Super Rotation System (SRS) kicks with 180° flips, T-Spin / T-Spin Mini detection, Initial Rotation & Hold buffering (IRS/IHS), 0 ms ARR & 20G gravity curves, 6 AI skill tiers, local/LAN/IPv4 Versus with garbage attacks, CRC-protected binary `.tsav` saves and deterministic replays, 120 achievements with live toast alerts, and an interactive **Christmas & Winter Seasonal World**.

<p align="center">
  <img src="docs/screenshots/menu.png" alt="Play, Records, Settings and Quit on the main menu" width="48%">
  <img src="docs/screenshots/game.png" alt="Marathon board with the score, hold slot, five upcoming pieces and current controls" width="48%">
</p>

## Downloads

Download the latest build from [GitHub Releases](https://github.com/RedShiftedLabs/Tetris/releases/latest):

| System | Package | How to play / install |
| --- | --- | --- |
| **Windows x64** | `Tetris-Windows-x64.zip` | Extract the entire folder and run `Tetris.exe`. Keep `data` beside it. |
| **Windows ARM64** | `Tetris-Windows-arm64.zip` | Extract the entire folder and run `Tetris.exe`. Keep `data` beside it. |
| **macOS 14+** (Apple Silicon & Intel) | `Tetris-macOS-universal.zip` | Extract the ZIP and drag `Tetris.app` into Applications. |
| **Linux x86-64** (Ubuntu 24.04 / compatible) | `Tetris-Linux-x86_64.tar.gz` | `tar -xzf Tetris-Linux-x86_64.tar.gz && ./Tetris/install-linux.sh` |
| **Linux ARM64** (aarch64, e.g. Apple Silicon VMs) | `Tetris-Linux-arm64.tar.gz` | `tar -xzf Tetris-Linux-arm64.tar.gz && ./Tetris/install-linux.sh` |

On Linux, `./Tetris/install-linux.sh` checks your architecture (`uname -m`), installs the app into `~/.local/share/Tetris`, adds a **Tetris** entry to your Application Menu (`~/.local/share/applications/tetris.desktop`), and checks for required runtime libraries (`libssl3`/`libssl3t64`, `libsecret-1-0`, `libvulkan1`, `mesa-vulkan-drivers`). Run `./Tetris/uninstall-linux.sh` (or `~/.local/share/Tetris/uninstall-linux.sh`) to remove the app and menu entry without deleting your saves.

## Game Modes

| Mode | Description |
| --- | --- |
| **Marathon** | Classic escalating speed progression past Level 20 into instant 20G gravity. Customize starting level (`1–20`) and optional custom RNG seed. |
| **Sprint** | Clear `20`, `40`, or `100` lines as fast as possible with lowest elapsed time ranked first. Race alongside your saved **Personal Best Ghost**. |
| **Ultra** | Score as high as possible in two minutes. Pick your starting level (`1–20`) or custom seed; topping out ends the run early. |
| **Zen** | Gravity-free, lock-timer-free sandbox mode. Hard drop to lock pieces and practice setups cleanly. |
| **Daily Challenge** | Marathon using a shared daily seed synchronized to UTC midnight. Browse and retry past or upcoming UTC challenge dates. |
| **Versus CPU** | Battle or 40-line race an AI bot across six skill tiers: **Novice** (default), **Chill**, **Solid**, **Pro**, **Ace**, and **King** (featuring its own arena backdrop and King theme music). |
| **Local Versus** | Two-board competitive Battle or 40-line Race on one keyboard or two gamepads. Player 1's match stats count toward career totals and achievements. |
| **Online Versus** | Peer-to-peer Battle or Race over TCP (default port `47832`, configurable `host:port`) with automatic UDP LAN room discovery (`47833`). |

### Competitive Versus Rules
- **Battle (Garbage):** Tetrises, T-Spins, Doubles/Triples, Back-to-Back streaks, and Combos send scaled garbage lines to the opponent and cancel incoming pending garbage before it rises onto your board.
- **40-Line Race:** Parallel race on an identical piece sequence—first to clear 40 lines or outlast a top-out wins (ties on the same fixed simulation tick result in a draw).
- Either player may pause or request rematches cleanly with synchronized HUD parity (particles, screen shake, floating callouts, score, combos, pending garbage gauge, and match timer).

## Modern Mechanics & Scoring

- **Rotation & Buffering:** Full SRS wall kicks, **180° flip**, lock delay (`500 ms`, up to `15` ground resets with visual lock-expiry warning & top-out danger pulse), plus **IRS/IHS** so rotation or hold inputs pressed during the `300 ms` line-clear delay carry cleanly into the next spawn without wiping held DAS.
- **Precision Tuning:** Configure Move Delay / DAS (`0–400 ms`), Auto-Repeat Rate / ARR (`0 ms` instant wall snap up to `150 ms`), and Soft Drop Factor / SDF (`5x–40x` or `Instant 20G`), alongside toggles for Ghost Piece, Drop Guide Trail, Grid Lines, and Okabe-Ito Colorblind block palettes.
- **T-Spins & Streaks:** Distinguishes **T-Spin Minis** (`100` / `200` lines) from full **T-Spins** (`400` / `800` / `1,200` / `1,600` for `0–3` lines), **Line Clears** (`100` / `300` / `500` / `800`), **Back-to-Back** (`1.5x` multiplier), **Combos** (`+0.25x` per consecutive clear up to `3.0x`), **Perfect Clear** (`+2,000`), soft drop (`+1/row`), and hard drop (`+2/row`).
- **Live & Recap Telemetry:** Displays `PPS`, `LPM`/`APM`, Finesse fault counter, T-Spin / Quad / Perfect Clear counts, personal best badges, and full replay saving.

## Records, Statistics & Achievements

<p align="center">
  <img src="docs/screenshots/saved-runs.png" alt="Saved Marathon run with a board preview, elapsed time and upcoming pieces" width="48%">
  <img src="docs/screenshots/recap.png" alt="End-of-run recap with a personal best, statistics and a newly unlocked achievement" width="48%">
</p>

- **Leaderboard:** Interactive per-mode top 10 boards (`Marathon`, `Sprint` `20L`/`40L`/`100L`, `Ultra`, `Zen`, `Daily`) with Top-3 medal badges, proportional pace bars vs. PB, animated roll-in counters, recorded Level / Lines / Duration metadata, inline player-tag renaming (`Edit Name` or `E`/`F2`), one-click mode launching, and **Watch PB** replay playback.
- **Statistics:** Animated career KPI tiles (`Games`, `Playtime`, `Lines`, `VS Wins`) paired with detailed clear ratios, TSD count, Perfect Clears, longest combo, and averages per game.
- **120 Achievements:** Milestones across **Core**, **Career**, **Lines**, **Power**, **T-Spin**, **Chain**, **Score**, **Speed**, **Level**, **Modes**, **Skill**, **Versus**, and **Winter** categories with real-time animated unlock toasts during gameplay.
- **Continue & Replays:** Solo runs auto-checkpoint every `15 s`, on pause (`Saved`), and on clean exit. Left/right switches saved mode previews with live board state, timers, hold, and 5-piece queue. Replays record deterministic tick-level inputs and can be watched back or raced against as a **PB Ghost** in Sprint.

## Christmas & Winter Seasonal World

Automatically activates every year from **December 5 to January 10 (inclusive)** based on the local clock (or toggle `Always On` / `Off` in Settings, or override with `TETRIS_SEASONAL_DATE=YYYY-MM-DD`):

- **Procedural Crystal Snowfall & Accumulation:** Multi-layer 6-fold crystalline snowflakes rendered via custom SDL_GPU shaders (`snow_crystal.*`, `frost_corner.frag`) scale to Retina/HiDPI displays, react to wind gusts and cursor wake, accumulate into smooth powdery Catmull-Rom bottom drifts and UI panel ledges, and shed snow naturally when UI elements move or disappear. Changing snowfall intensity (`Low` / `Medium` / `High` / `Blizzard`) transitions smoothly without resetting UI snow.
- **Interactive Snowballs & Snowmen:** Click snow drifts to scoop a snowball, slide it across the floor or flick horizontally to roll it larger, throw hard to shatter against walls or panels, tuck into ground snow (or leave resting untouched) to smoothly crumble back into falling powder, or stack a second snowball on top of a base snowball to sculpt an accessorized pixel-art Snowman (`winter.tsav`).
- **Autonomous Miniature Snowplow & Pixel-Art Decor:** Procedural C++/SDL_GPU pixel-art snowplow drives across deep snow drifts, lifts its blade and detours around built snowmen and active base snowballs, honks/flashes headlights when clicked, leaves tire tracks, and emits exhaust puffs alongside pine trees, gifts, wreaths, mistletoe, garland fairy lights, and rope-physics hanging ornaments.
- **Easter Eggs & Seasonal Audio:** Rare golden crystal snowflakes (unlocking the Gold Crown accessory), clickable hidden presents, Christmas Day / New Year fireworks celebrations, and independent spatial seasonal wind/chime/snow SFX plus Original / Seasonal / Hybrid soundtrack switching.

## Controls

| Action | Solo, Online, or Local P1 | Local P2 | Gamepad |
| --- | --- | --- | --- |
| Move Left / Right | `A` / `D` *(arrows also work solo)* | `←` / `→` | D-Pad Left / Right |
| Soft Drop | `S` *(or `↓` solo)* | `↓` | D-Pad Down |
| Rotate Clockwise | `W` *(or `↑` solo)* | `↑` | South (`A` / Cross) |
| Rotate Counter-Clockwise | `Z` | `K` | East (`B` / Circle) |
| Flip 180° | `Q` | `L` | Right Shoulder |
| Hard Drop | `Space` | `Enter` | D-Pad Up |
| Hold / Swap | `C` | `Right Shift` | West (`X` / Square) |
| Pause / Resume | `P` | `O` | Start |
| Restart | `R` | `I` | Back / Select |

Press **F11** to toggle fullscreen anytime, and **Esc** to navigate back or pause. All Player 1 and Player 2 keyboard/gamepad bindings can be customized live inside **Settings → Controls** (assigning an occupied input cleanly swaps bindings). Narrow windows automatically adapt to a [portrait layout](docs/screenshots/portrait.png).

<p align="center">
  <img src="docs/screenshots/versus.png" alt="Two boards racing in Versus mode" width="48%">
  <img src="docs/screenshots/settings.png" alt="Settings screen with gameplay, appearance, audio, and controls" width="48%">
</p>

## Settings & Architecture Highlights

- **8 Categorized Settings Tabs:** `Gameplay`, `Appearance` (`Dark Cosmic` / `Frost Light` / `System`, `Dark Obsidian` / `Frost Slate` well, dual-stage HDR `Bloom`, `85%–125%` UI scale), `Winter` (season override, intensity, physics, drifts, snowplow, decor, crystal Tetrominoes), `Audio` (Master / Music / Gameplay SFX / Winter Ambience / Environmental SFX / Spatial Audio / Music Mode), `Controls`, `Performance` (measured FPS and frame time, display refresh, VSync, `Auto` / `30–240` / `Unlimited` FPS cap, Adaptive Quality, Reduce Motion), `Account`, and `Saves & Reset`.
- **Native SDL_GPU Shaders (`shaders/`):** Portable GLSL 450 vertex/fragment sources in [shaders/](shaders/) (sprite, solid, text, textured, UI shape, star-table backdrop, bloom extract/blur/combine, crystal snowflakes, corner frost, pixel-art atlas, and save icon artwork) are compiled by [scripts/CompileShaders.py](scripts/CompileShaders.py) (`glslangValidator` + `spirv-cross` / `dxc`) into SPIR-V, MSL, and HLSL/DXIL targets under `data/shaders/`.
- **Offline Audio Asset Generator:** Sound effects and BGM cues can be regenerated deterministically with Python stdlib via `python3 tools/RenderSounds.py`.

## Saves & File Associations (`.tsav`)

All persistence uses a compact binary container format (`TSAV` magic, `uint16` kind/version, timestamps, CRC32 integrity verification, atomic temp-file writes, and rolling `.bak` crash recovery) with dedicated system document icons (`TetrisSave.icns` / `TetrisSave.ico` / `TetrisSave.png`). Double-clicking or dropping a replay or checkpoint `.tsav` file onto the window opens and launches it directly.

| File | Contents |
| --- | --- |
| `profile.tsav` | Settings (controls, audio, appearance, seasonal, performance), career statistics, and 120 unlocked achievement flags |
| `records.tsav` | Top-10 high score/time leaderboards across all solo modes, Sprint targets, and Daily UTC dates (`+ Lines/Level/Time`) |
| `run-<mode>.tsav` | Mid-run board, pieces, streaks, and timer checkpoints (`marathon`, `sprint`, `ultra`, `zen`, `daily`) |
| `replay-best-<slug>.tsav`, `replay-last.tsav` | Tick-accurate input replays for PB playback and Sprint Ghost racing |
| `winter.tsav` | Saved snowmen, unlocked seasonal accessories, calendar/easter-egg discoveries, and floor state |

| Platform | Save Directory |
| --- | --- |
| **macOS** | `~/Library/Application Support/RedShiftedLabs/Tetris/` |
| **Windows** | `%APPDATA%\RedShiftedLabs\Tetris\` |
| **Linux** | `$XDG_DATA_HOME/RedShiftedLabs/Tetris/` (usually `~/.local/share/RedShiftedLabs/Tetris/`) |

## Frame rate and snow

**Settings → Performance** shows the measured frame rate separately from screen refresh. The FPS limit is a ceiling. With VSync on, a lower limit still applies. With VSync off, a high limit allows faster rendering when the hardware supports it. Adaptive quality budgets winter effects for the display refresh or a lower selected limit.

Snowfall starts gently and scales with window size and quality. At 960 × 800 and Ultra quality, Low targets 206 flakes, Medium 526, High 1,097 and Blizzard 1,920. The maximum across all resolutions is 4,114. Each landing deposits extra snow so ground and panel drifts build up at about 2.5 times the original rate despite the lower flake count.

## Your first game

Pick a nickname once on this device. Use the shuffle button for a suggestion. Your current nickname carries over if you already have one.

- **Play as guest** keeps progress on this device. You can go online later from **Account**.
- **Sign in or create** opens the sign-in chooser. Choose Google or GitHub to open your browser. Return to the game after approval.
- **Create guest profile** and **Create & sync** give you cloud saves, friends and online scores without a provider. Link your guest before signing out or changing devices to keep access.
- **Save & continue** keeps an existing online account and its friend ID.

Online players can copy their own ID or add a friend before entering Home. This step is optional. Choose **Friends** on Home to return to those controls. Click your player card to open **Profile**. The local completion marker stays in the save directory across app updates.

## Profile and friend ID

Open **Settings → Profile** to choose a pixel portrait and frame color. Click a tile or use the arrow keys or D-pad. Your choices save automatically and appear on Home and Account. Online players can sync these choices across devices.

Change your nickname in **Settings → Profile → Nickname**. Press Enter to save or Esc to cancel. Include at least one letter or digit. The placeholder `YOU` is reserved. Nicknames use up to 20 uppercase letters, digits, spaces, periods, hyphens and underscores.

New scores and replays use your nickname. Previously submitted runs keep their recorded names. For friend requests, use **Account → Friends → Copy friend ID**. This unique ID stays the same when your nickname changes.

## Online saves and replays

| Guest action | Cloud saves | Leaderboard |
| --- | --- | --- |
| Uninstall the game | Kept until inactivity expiry | Kept |
| Stay inactive for 90 days | Deleted | Verified scores kept under the submitted nickname |
| Delete guest account in Settings | Deleted immediately | Deleted immediately |
| Link Google | Moved to Drive after verification | Kept |

Uninstalling does not notify the server. Local saves can remain on the device.

Google users can grant access to the game's hidden Drive folder. Private save files move from D1 only after the server verifies the copy in Drive. Existing Google users can choose **Reconnect Google Drive** under sign-in options. Ranked replays stay on the server while the account is active.

If you already have a cloud guest, open **Settings → Account → Link account**. Choose **Link Google** or **Link GitHub** to keep the same player ID and saves. Choose **Another device** under **Sign-in method** to use a device code. Friends, devices and account management each have their own page.

The default desktop [Worker](https://tetris-online-backend-staging.redshiftedlabs.workers.dev/health) runs in staging. Its [provider list](https://tetris-online-backend-staging.redshiftedlabs.workers.dev/auth/providers) controls which options are available. Google is configured for testing. Discord still needs a registration. The old test profile remains separate and accessible through [PlayStaging.command](scripts/PlayStaging.command).

The desktop client uses the same `.tsav` format locally and over the network. Set `TETRIS_ONLINE_URL` to override the server on any desktop platform. To launch offline on macOS, run `TETRIS_ONLINE_URL= /Applications/Tetris.app/Contents/MacOS/Tetris`.

The [Worker](backend/src/storage.ts) stores saves and replays in D1 by default. It compares the original bytes, DEFLATE and compact encodings for supported saves and [replay inputs](backend/src/replayPacking.ts). It keeps the smallest result and verifies each download against the original file's length and SHA-256. Matching sync and leaderboard replays can share a body within one account and retain separate timestamps. No R2 subscription is needed. See the [deployment runbook](docs/DEPLOYMENT_RUNBOOK.md) for migrations through 0010 and the optional R2 adapter.

## Build & Run

Requires **CMake 3.26+** and a **C++20 compiler**. CMake looks for system **SDL3 (3.2+)** and **FreeType** on macOS/Linux (falling back cleanly to pinned `FetchContent` sources with `-DTETRIS_USE_SYSTEM_LIBS=OFF`); Windows defaults to fetching & linking both statically (`deps/` bundles `glm` and `miniaudio`).

### Smaller builds and offline audio

All music and effects ship with the game. With FFmpeg (libmp3lame and FLAC encoders) installed at configure time, CMake defaults to `TETRIS_COMPACT_AUDIO=ON`. The build converts WAV music to variable-bitrate MP3, keeps existing MP3s and encodes effects as lossless FLAC. The source WAVs stay unchanged. miniaudio decodes the assets locally without a network connection, temporary files or a runtime FFmpeg dependency.

Use `-DTETRIS_COMPACT_AUDIO=ON` to require the compact package, or `OFF` to use the original files. Without the encoders a fresh configuration defaults to the original files. `TETRIS_OPTIMIZE_SIZE=ON` enables size optimization and dead code removal in Release and MinSizeRel. Use a fresh install directory when comparing packages.

### macOS

```sh
brew install cmake ninja sdl3 freetype ffmpeg
CC=/usr/bin/clang CXX=/usr/bin/clang++ cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
open /Applications/Tetris.app
```

macOS builds bundle assets inside `Tetris.app` and verify the replacement before updating `/Applications/Tetris.app` and removing older copies in `/Applications`, `~/Applications` and the project’s `dist` directory (pass `-DTETRIS_INSTALL_MACOS_APP=OFF` to disable auto-install). The installer removes the obsolete staging app and preserves both save directories. Run this command to preview winter mode.

```sh
TETRIS_SEASONAL_DATE=2025-12-25 /Applications/Tetris.app/Contents/MacOS/Tetris
```

To build a self-contained app for the local Mac architecture, use Apple Clang, the system libcurl and the pinned static SDL3 and FreeType builds. A successful rebuild replaces the installed app.

```sh
env -u CFLAGS -u CPPFLAGS -u CXXFLAGS -u LDFLAGS CC=/usr/bin/clang CXX=/usr/bin/clang++ \
  cmake -S . -B build-ship -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DTETRIS_INSTALL_MACOS_APP=ON -DTETRIS_COMPACT_AUDIO=ON -DBUILD_TESTING=OFF \
  -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON -DCMAKE_DISABLE_FIND_PACKAGE_Freetype=ON
cmake --build build-ship --target TetrisApp --parallel
open /Applications/Tetris.app
```

For stable Keychain access, configure [desktop signing](#desktop-signing) before building. Check linked libraries with `otool -L` and include relevant third-party notices before distributing a build.

### Linux (Ubuntu / Debian)

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build pkg-config libfreetype-dev \
  libvulkan-dev mesa-vulkan-drivers libwayland-dev libxkbcommon-dev libx11-dev \
  libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev \
  libxtst-dev libasound2-dev libudev-dev libssl-dev libsecret-1-dev ffmpeg
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/bin/Tetris
```

### Windows (PowerShell)

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64   # or -A ARM64
cmake --build build --config Release --parallel
.\build\bin\Release\Tetris.exe
```

## Desktop signing

Set `TETRIS_SIGNING_IDENTITY` to a public fingerprint at configure time. Keep all private keys in the platform signing tool. For example, run the following with your own fingerprint.

```sh
cmake -S . -B build -DTETRIS_SIGNING_IDENTITY=YOUR_FULL_FINGERPRINT
cmake --build build --config Release --parallel
```

CMake caches the choice per build directory. New directories take their default from the environment variable of the same name or a local file in the repository root listed below. The file contains only the fingerprint on one line and Git ignores it. To switch an existing build to the current default, configure with `-U TETRIS_SIGNING_IDENTITY`. If a configured signer fails, the build stops before installing the replacement.

| Platform | Local file | Signing and verification |
| --- | --- | --- |
| macOS | `.tetris-Darwin-identity` | Select the 40-digit fingerprint from `security find-identity -v -p codesigning`. The CLI and Finder app share a signing identity and identifier. Both pass `codesign --verify --strict` before use. |
| Windows | `.tetris-Windows-identity` | Select the 40-digit certificate thumbprint from the current user's personal certificate store. Put Windows SDK SignTool on PATH or set `TETRIS_SIGNTOOL`. The build signs with SHA-256 and verifies with `/pa`. Set `TETRIS_TIMESTAMP_URL` for an RFC 3161 timestamp. |
| Linux | `.tetris-Linux-identity` | Select a full signing key fingerprint from `gpg --list-secret-keys --fingerprint`. The build verifies and installs `Tetris.sig` beside the executable. Check the installed pair with `gpg --verify bin/Tetris.sig bin/Tetris` against your trusted key. Avoid stripping the binary after signing. |

Without a fingerprint, macOS uses ad hoc signing. Windows and Linux skip signing. Apple Development signatures are for local development. Public macOS distribution requires a separate release process.

The three clients keep the service name `com.redshiftedlabs.Tetris.online` stable across upgrades. macOS uses Keychain, Windows uses Credential Manager and Linux uses Secret Service when available. The app indicates when it uses its local file fallback. macOS may ask once when switching from an ad hoc build. Only grant persistent access if you trust the installed build. Signing does not transfer device-bound accounts between computers.

## Tests & Tooling

```sh
ctest --test-dir build --output-on-failure
cmake --install build --config Release --prefix out
```

CTest includes the online client suites (crypto, credentials, authentication, sync, leaderboards, multiplayer and social features) alongside tests covering scoring & records persistence (`high_scores`), core mechanics / T-Spins / 20G / achievements (`gameplay`), offline audio mixing (`audio_mix`), `.tsav` checkpoint recovery (`saved_runs`), dual gamepads (`gamepads`), loopback Versus networking (`versus_loopback`), seasonal calendar & config (`seasonal_foundation`), snowball physics / drifts / UI ledge shedding / intensity glides (`winter_world`), autonomous snowplow & pendulum ropes (`winter_plow`), calendar easter eggs (`easter_eggs`), contrast / DPI / aspect matrix (`seasonal_qa`), and live SDL_GPU Metal/Vulkan/D3D12 startup (`startup`, `bundle_startup`). Pass `-LE display` on headless environments.

Optional artwork export (`render_icon`) renders multi-resolution app (`Tetris.*`) and `.tsav` save file (`TetrisSave.*`) icons directly through the game's SDL_GPU shaders:

```sh
cmake --build build --target render_icon
(cd build && ./render_icon && iconutil -c icns -o Tetris.icns Tetris.iconset && iconutil -c icns -o TetrisSave.icns TetrisSave.iconset)
cp build/Tetris.icns build/Tetris.ico build/Tetris.png build/TetrisSave.icns build/TetrisSave.ico build/TetrisSave.png packaging/
cp build/icon.bmp data/
cmake --build build
```
