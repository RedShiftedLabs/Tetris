# <img src="packaging/Tetris.png" width="44" alt=""> Tetris

A cross-platform falling-block game written in C++20 and powered natively by **SDL3** and **SDL_GPU** (Metal on macOS, Vulkan on Linux, Direct3D 12 on Windows). Features 7-bag piece generation, Super Rotation System (SRS) kicks with 180° flips, T-Spin / T-Spin Mini detection, Initial Rotation & Hold buffering (IRS/IHS), 0 ms ARR & 20G gravity curves, 6 AI skill tiers, local/LAN/IPv4 Versus with garbage attacks, CRC-protected binary `.tsav` saves and deterministic replays, 120 achievements with live toast alerts, and an interactive **Christmas & Winter Seasonal World**.

<p align="center">
  <img src="docs/screenshots/menu.png" alt="Play, Records, Settings and Quit on the main menu" width="48%">
  <img src="docs/screenshots/game.png" alt="Marathon board with the score, hold slot, five upcoming pieces and current controls" width="48%">
</p>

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

- **7 Categorized Settings Tabs:** `Gameplay`, `Appearance` (`Dark Cosmic` / `Frost Light` / `System`, `Dark Obsidian` / `Frost Slate` well, dual-stage HDR `Bloom`, `85%–125%` UI scale), `Winter` (season override, intensity, physics, drifts, snowplow, decor, crystal Tetrominoes), `Audio` (Master / Music / Gameplay SFX / Winter Ambience / Environmental SFX / Spatial Audio / Music Mode), `Controls`, `Performance` (live refresh/frame-time telemetry, VSync, `Auto` / `30–240` / `Unlimited` FPS cap, Adaptive Quality, Reduce Motion), and `Saves & Reset`.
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

## Build & Run

Requires **CMake 3.26+** and a **C++20 compiler**. CMake looks for system **SDL3 (3.2+)** and **FreeType** on macOS/Linux (falling back cleanly to pinned `FetchContent` sources with `-DTETRIS_USE_SYSTEM_LIBS=OFF`); Windows defaults to fetching & linking both statically (`deps/` bundles `glm` and `miniaudio`).

### macOS

```sh
brew install cmake ninja sdl3 freetype
CC=/usr/bin/clang CXX=/usr/bin/clang++ cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
open /Applications/Tetris.app
```

macOS builds bundle assets inside `Tetris.app` and automatically remove older copies in `/Applications` / `~/Applications` before installing `/Applications/Tetris.app` (pass `-DTETRIS_INSTALL_MACOS_APP=OFF` to disable auto-install). Preview winter mode anytime with:

```sh
TETRIS_SEASONAL_DATE=2025-12-25 /Applications/Tetris.app/Contents/MacOS/Tetris
```

### Linux (Ubuntu / Debian)

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build pkg-config libfreetype-dev \
  libvulkan-dev mesa-vulkan-drivers libwayland-dev libxkbcommon-dev libx11-dev \
  libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev \
  libxtst-dev libasound2-dev libudev-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/bin/Tetris
```

### Windows (PowerShell)

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
.\build\bin\Release\Tetris.exe
```

## Tests & Tooling

```sh
ctest --test-dir build --output-on-failure
cmake --install build --config Release --prefix out
```

CTest runs 13 automated test suites covering scoring & records persistence (`high_scores`), core mechanics / T-Spins / 20G / achievements (`gameplay`), offline audio mixing (`audio_mix`), `.tsav` checkpoint recovery (`saved_runs`), dual gamepads (`gamepads`), loopback Versus networking (`versus_loopback`), seasonal calendar & config (`seasonal_foundation`), snowball physics / drifts / UI ledge shedding / intensity glides (`winter_world`), autonomous snowplow & pendulum ropes (`winter_plow`), calendar easter eggs (`easter_eggs`), contrast / DPI / aspect matrix (`seasonal_qa`), and live SDL_GPU Metal/Vulkan/D3D12 startup (`startup`, `bundle_startup`). Pass `-LE display` on headless environments.

Optional artwork export (`render_icon`) renders multi-resolution app (`Tetris.*`) and `.tsav` save file (`TetrisSave.*`) icons directly through the game's SDL_GPU shaders:

```sh
cmake --build build --target render_icon
(cd build && ./render_icon && iconutil -c icns -o Tetris.icns Tetris.iconset && iconutil -c icns -o TetrisSave.icns TetrisSave.iconset)
cp build/Tetris.icns build/Tetris.ico build/Tetris.png build/TetrisSave.icns build/TetrisSave.ico build/TetrisSave.png packaging/
cp build/icon.bmp data/
cmake --build build
```
