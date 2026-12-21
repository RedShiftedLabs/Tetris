# <img src="packaging/Tetris.png" width="44" alt=""> Tetris

A desktop falling-block game for Windows, macOS, and Linux. Each bag contains all seven pieces in a shuffled order. Plan ahead with a five-piece preview, a landing ghost, and one hold per placement.

<p align="center">
  <img src="docs/screenshots/menu.png" alt="Play, Records, Settings and Quit on the main menu" width="48%">
  <img src="docs/screenshots/game.png" alt="Marathon board with the score, hold slot, five upcoming pieces and current controls" width="48%">
</p>

## Choose a mode

| Mode | Goal |
| --- | --- |
| Marathon | Keep playing as gravity speeds up every ten lines. |
| Sprint | Clear 40 lines as fast as possible. Only completed runs set a time. |
| Ultra | Score as many points as possible in two minutes. Topping out ends the run early. |
| Zen | Play without gravity or automatic locking. Use hard drop to place each piece. |
| Daily Challenge | Play Marathon with the same sequence as everyone else for the current UTC date. The sequence resets at midnight UTC. |
| Local Versus | Race on two boards using one keyboard or two controllers. |
| Online Versus | Host or join a two-player race over a direct IPv4 connection. |

**Records** shows the local top ten for each solo mode, lifetime statistics and eight achievements. Use left and right to switch leaderboards. Sprint ranks the lowest times first. Each Daily Challenge has a separate board.

## Continue a run

Each solo mode has its own save. Pause with **P** or **Esc** and wait for **Run saved** before returning to the main menu. The game also saves every 15 seconds during play and on normal exit.

1. Choose **Continue** on the main menu. The most recent save appears first.
2. Use left and right or click the arrows to preview the other runs. The save icon in **Play** opens the same preview for that mode.
3. Choose **Resume** to pick up after a short countdown. The board, active piece, hold, queue, scoring streaks and timers carry over. Time away from the game does not count against Sprint or Ultra.

**Start over** asks before replacing a saved run. During play, the restart shortcut resets the current run immediately. A saved Daily Challenge keeps its original UTC date and piece sequence. Start over to play today's sequence. Versus matches are live only.

<p align="center">
  <img src="docs/screenshots/saved-runs.png" alt="Saved Marathon run with a board preview, elapsed time and upcoming pieces" width="48%">
  <img src="docs/screenshots/recap.png" alt="End-of-run recap with a personal best, statistics and a newly unlocked achievement" width="48%">
</p>

Finishing a solo run clears its save and shows your lines, pieces, best combo, time and score. The recap highlights personal bests and achievements earned in that run.

## Controls

| Action | Solo, online or local P1 | Local P2 | Gamepad |
| --- | --- | --- | --- |
| Move left / right | A / D | ← / → | D-pad left / right |
| Soft drop | S | ↓ | D-pad down |
| Rotate clockwise | W | ↑ | South face button |
| Rotate counterclockwise | Z | K | East face button |
| Hard drop | Space | Enter | D-pad up |
| Hold or swap | C | Right Shift | West face button |
| Pause or resume | P | O | Start |
| Restart | R | I | Back / Select |

With the default solo and online bindings, the arrow keys also work for movement and clockwise rotation. The north face button also holds a piece. In local matches each player has a separate layout.

Navigate menus with the arrow keys, WASD or the D-pad. Select with Enter, Space, the south button or a click. Esc goes back, pauses or resumes a game, or opens the quit prompt on the main menu. Switching away from the game pauses play.

### Settings and accessibility

Open [Settings](docs/screenshots/settings.png) from the main menu or while paused in a solo game. Adjust audio, VSync, fullscreen, reduced motion, block colors, movement delay and repeat interval. Press **F11** to switch fullscreen at any time. Narrow windows use a [portrait layout](docs/screenshots/portrait.png).

**Sound FX** controls menu clicks, piece sounds and scoring cues separately from **Music**. Larger clears add notes and combos raise the pitch. Ultra ticks through the last five seconds. Pausing lowers the music until you resume.

Select **P1 controls** or **P2 controls**, choose an action, then press a key or a button on that player's controller. Assigning an occupied key swaps the two actions. Esc cancels capture. The first repeat defaults to 150 ms after a press, then every 50 ms.

### Placement and scoring

A grounded piece locks after 500 ms. Moving or rotating on the ground can reset this timer up to 15 times. Hard drop locks immediately. Hold becomes available again after placement. During the 300 ms line clear, the board collapses before the next piece spawns.

- Soft drop earns one point per row and hard drop earns two.
- Clearing one, two, three or four lines earns 100, 300, 500 or 800 base points.
- A T-spin requires a final rotation with at least three occupied corners around the pivot. It earns 400, 800, 1,200 or 1,600 points for zero through three lines.
- Back-to-back four-line clears and T-spin line clears multiply the base award by 1.5. Each consecutive placement that clears lines raises the combo multiplier by 0.25, up to 3×.
- A perfect clear adds 2,000 points. The current level multiplies the clear and spin awards, including bonuses. Drop points stay flat.

## Versus

Both boards start with the same sequence. Clear 40 lines first or stay alive when the other player tops out. A tie on the same simulation tick is a draw. Either player can pause. The online host controls restarts. Local matches count player one's results toward the saved profile.

<p align="center">
  <img src="docs/screenshots/versus.png" alt="Two boards in a local race to clear 40 lines" width="68%">
</p>

1. Both players open **Play → Online Versus** using the same build.
2. One player selects **Host match** and shares their reachable IPv4 address with the other player.
3. The other selects **Join by IP**, enters or pastes that address and chooses **Connect**. The default address, `127.0.0.1`, is for two instances on one computer.

The host listens for one peer on TCP port `47832`. Use a trusted LAN or private network where the host is reachable. The game exchanges inputs directly and provides no matchmaking, relay, encryption or peer authentication. A lost connection ends the match.

## Build and run

Start in the project root with **CMake 3.26+** and a **C++20 compiler**. The renderer uses OpenGL 3.3 core on Windows and Linux, and OpenGL 4.1 core on macOS.

CMake looks for SDL3 3.2+ and FreeType on macOS and Linux. It downloads missing libraries on the first configure. Windows defaults to building both from source. GLAD, GLM, and miniaudio are included in `deps/`. No submodule setup is needed.

### macOS

Install the Xcode Command Line Tools, then use Homebrew for the build tools and libraries.

```sh
brew install cmake ninja sdl3 freetype
CC=/usr/bin/clang CXX=/usr/bin/clang++ cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
open build/bin/Tetris.app
```

You can also launch `./build/bin/Tetris` from Terminal. The app bundle includes the game data and a multi-resolution Finder and Dock icon.

To install the app in `~/Applications` after each rebuild, run `touch .install-macos-app` in the project root before configuring CMake. This setting stays local to your checkout. To stop automatic installs, remove the file and reconfigure with `cmake -S . -B build`.

### Linux

On Ubuntu 24.04, install the development packages for the compiler, FreeType, OpenGL, and SDL's desktop backends.

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build pkg-config libfreetype-dev \
  libgl1-mesa-dev libegl1-mesa-dev libwayland-dev libxkbcommon-dev \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev \
  libxi-dev libxss-dev libxtst-dev libasound2-dev libudev-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/bin/Tetris
```

On distributions that ship SDL3, you can install the SDL3 and FreeType development packages alongside CMake, Ninja, and the compiler.

### Windows

Install Visual Studio 2022 with **Desktop development with C++** and CMake. Run these commands in PowerShell.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
.\build\bin\Release\Tetris.exe
```

## Tests and installation

```sh
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix out
```

The tests cover scoring, hold and lock timing, piece sequences, game modes, resuming during and after a line clear, failed saves, profile and leaderboard storage, two virtual gamepads and a loopback network match. The audio test mixes effects offline and checks volume, rapid repeats, restarts and online play. The startup test renders the main menu from outside the executable directory. Use `-LE display` with CTest to skip the rendering test on a headless machine.

The arcade cues ship as WAV files. Run `python3 tools/RenderSounds.py` to regenerate them with the Python standard library.

Installation places the executable and its `data/` directory together in `out/bin/`. Keep them together when moving the game. For a build with the pinned SDL3 and FreeType sources on any platform, add `-DTETRIS_USE_SYSTEM_LIBS=OFF` to the configure command.

macOS also installs `out/Tetris.app`. Windows embeds the icon in `Tetris.exe`. Linux installs a desktop entry and a matching icon under `out/share/`. For desktop integration on Linux, install to a prefix such as `$HOME/.local` with its `bin/` on your `PATH`.

### App icon

[RenderIcon.cpp](tools/RenderIcon.cpp) draws the icon with the game's OpenGL renderer, block textures, and menu palette. Small sizes use a larger T and fewer details. The exported icons are included in the repository. To refresh all formats on macOS with SDL 3.4+ and the Ninja build above, run

```sh
cmake --build build --target render_icon
(cd build && ./render_icon && iconutil -c icns -o Tetris.icns Tetris.iconset)
cp build/Tetris.icns build/Tetris.ico build/Tetris.png packaging/
cp build/icon.bmp data/
cmake --build build
```

## Saves

Marathon keeps the original `highscores.txt`. Sprint, Ultra, Zen and Daily Challenge store their records in `Sprint.txt`, `Ultra.txt`, `Zen.txt` and `daily-YYYYMMDD.txt`. The game saves settings, controls and statistics in `profile.txt`. Unfinished games use `run-marathon.txt`, `run-sprint.txt`, `run-ultra.txt`, `run-zen.txt` and `run-daily.txt` in the same directory. Cleaning the build directory leaves these files intact.

| Platform | Save directory |
| --- | --- |
| Windows | `%APPDATA%\RedShiftedLabs\Tetris\` |
| macOS | `~/Library/Application Support/RedShiftedLabs/Tetris/` |
| Linux | `$XDG_DATA_HOME/RedShiftedLabs/Tetris/`, usually `~/.local/share/RedShiftedLabs/Tetris/` |

To bring scores over from an older build, close the game and copy its `data/highscores.txt` into the save directory before deleting the old build. Keep a backup if the destination already contains scores.
