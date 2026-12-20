# Tetris

A desktop puzzle game for Windows, macOS, and Linux. Clear lines, hold a piece for later, and use the ghost piece to line up your next drop. Each set of seven pieces arrives in a shuffled order. Every ten cleared lines increases the level and drop speed.

<p align="center">
  <img src="docs/screenshots/menu.png" alt="Main menu with Play, Settings and Quit" width="48%">
  <img src="docs/screenshots/game.png" alt="Game board with score, next piece, hold and controls" width="48%">
</p>

The SDL3 version adds gamepad input, a [portrait layout](docs/screenshots/portrait.png) for narrow windows, and a local top-ten leaderboard. [Settings](docs/screenshots/settings.png) lets you adjust master volume, music, sound effects, and VSync.

## Controls

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Move left or right | ← / → or A / D | D-pad left / right |
| Rotate clockwise | ↑ or W | Bottom or right face button |
| Soft drop | ↓ or S | D-pad down |
| Hard drop | Space | D-pad up |
| Hold or swap | C | Left or top face button |
| Pause or resume | P | Start |
| Restart during play | R | Back / Select |
| Navigate menus | Arrows or WASD | D-pad |
| Select | Enter or Space | Bottom face button |

You can also click menu items, volume meters, and the in-game pause and settings buttons. Press Esc to leave settings or toggle the quit prompt.

## Build and run

Start in the project root with **CMake 3.26+** and a **C++20 compiler**. The renderer uses OpenGL 3.3 core on Windows and Linux, and OpenGL 4.1 core on macOS.

CMake looks for SDL3 3.2+ and FreeType on macOS and Linux. It downloads missing libraries on the first configure. Windows defaults to building both from source. GLAD, GLM, and miniaudio are included in `deps/`. No submodule setup is needed.

### macOS

Install the Xcode Command Line Tools, then use Homebrew for the build tools and libraries.

```sh
brew install cmake ninja sdl3 freetype
CC=/usr/bin/clang CXX=/usr/bin/clang++ cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/bin/Tetris
```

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

The tests check high-score persistence and render a frame of the menu from outside the executable directory. Use `-LE display` with CTest to skip the rendering test on a headless machine.

Installation places the executable and its `data/` directory together in `out/bin/`. Keep them together when moving the game. For a build with the pinned SDL3 and FreeType sources on any platform, add `-DTETRIS_USE_SYSTEM_LIBS=OFF` to the configure command.

## High scores

The game saves `highscores.txt` in your account's application data folder. Cleaning the build directory leaves your scores intact.

| Platform | Save directory |
| --- | --- |
| Windows | `%APPDATA%\RedShiftedLabs\Tetris\` |
| macOS | `~/Library/Application Support/RedShiftedLabs/Tetris/` |
| Linux | `$XDG_DATA_HOME/RedShiftedLabs/Tetris/`, usually `~/.local/share/RedShiftedLabs/Tetris/` |

To bring scores over from an older build, close the game and copy its `data/highscores.txt` into the save directory before deleting the old build. Keep a backup if the destination already contains scores.
