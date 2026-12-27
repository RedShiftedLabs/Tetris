Play Marathon, Sprint, Ultra, Daily Challenge or Versus. Pick a nickname and pixel avatar, keep local saves, and challenge friends. Music and sound effects are included for offline play.

## Downloads

| System | Package | How to play |
| --- | --- | --- |
| Windows x64 | [Windows x64 ZIP](https://github.com/RedShiftedLabs/Tetris/releases/download/<TAG>/Tetris-Windows-x64.zip) | Extract the entire folder and run `Tetris.exe`. Keep `data` beside it. |
| Windows ARM64 | [Windows ARM64 ZIP](https://github.com/RedShiftedLabs/Tetris/releases/download/<TAG>/Tetris-Windows-arm64.zip) | Extract the entire folder and run `Tetris.exe`. Keep `data` beside it. |
| macOS 14+ • Apple Silicon and Intel | [Universal Mac ZIP](https://github.com/RedShiftedLabs/Tetris/releases/download/<TAG>/Tetris-macOS-universal.zip) | Extract the ZIP and drag `Tetris.app` into Applications. |
| Linux x86-64 • Ubuntu 24.04 or compatible | [Linux x86-64 tar.gz](https://github.com/RedShiftedLabs/Tetris/releases/download/<TAG>/Tetris-Linux-x86_64.tar.gz) | `tar -xzf Tetris-Linux-x86_64.tar.gz && ./Tetris/install-linux.sh` |
| Linux ARM64 • aarch64 (e.g., Apple Silicon VMs) | [Linux ARM64 tar.gz](https://github.com/RedShiftedLabs/Tetris/releases/download/<TAG>/Tetris-Linux-arm64.tar.gz) | `tar -xzf Tetris-Linux-arm64.tar.gz && ./Tetris/install-linux.sh` |

Running `./Tetris/install-linux.sh` verifies your CPU architecture, installs Tetris to `~/.local/share/Tetris` (no `sudo` required), adds a **Tetris** entry to your Application Menu (`~/.local/share/applications/tetris.desktop`), and checks for required runtime packages (`libssl3`/`libssl3t64`, `libsecret-1-0`, `libvulkan1`, `mesa-vulkan-drivers`). To uninstall later (keeping your saves), run `~/.local/share/Tetris/uninstall-linux.sh`.

Use a GPU with Direct3D 12 or Vulkan on Windows, Metal on Mac, or Vulkan on Linux. Linux requires OpenSSL 3, libsecret and a working Vulkan driver.

## Before you play

- These are community builds. The Mac app is ad hoc signed and has not been notarized. The Windows executable is unsigned. Your OS may show a warning or block launch.
- [SHA-256 checksums](https://github.com/RedShiftedLabs/Tetris/releases/download/<TAG>/SHA256SUMS.txt) are provided for all five packages.
