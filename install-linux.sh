#!/usr/bin/env sh
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
SRC_BIN="$SCRIPT_DIR/bin/Tetris"
INSTALL_DIR="$HOME/.local/share/Tetris"
DESKTOP_DIR="$HOME/.local/share/applications"
DESKTOP_FILE="$DESKTOP_DIR/tetris.desktop"

if [ ! -f "$SRC_BIN" ]; then
  echo "Error: could not find '$SRC_BIN'." >&2
  echo "Run this script from the extracted Tetris release folder (e.g. ./Tetris/install-linux.sh)." >&2
  exit 1
fi

# 1. Detect system architecture and verify it matches the bundled binary.
SYS_ARCH="$(uname -m)"
case "$SYS_ARCH" in
  x86_64|amd64)
    EXPECTED_DESC="x86-64"
    EXPECTED_EM="62"
    EXPECTED_PKG="Tetris-Linux-x86_64.tar.gz"
    ;;
  aarch64|arm64)
    EXPECTED_DESC="ARM aarch64"
    EXPECTED_EM="183"
    EXPECTED_PKG="Tetris-Linux-arm64.tar.gz"
    ;;
  *)
    echo "Warning: unrecognized system architecture '$SYS_ARCH'; skipping strict match check." >&2
    EXPECTED_DESC=""
    EXPECTED_EM=""
    EXPECTED_PKG=""
    ;;
esac

BIN_ARCH_OK=1
ACTUAL_ARCH="unknown"
if command -v file >/dev/null 2>&1; then
  FILE_OUT="$(file -b "$SRC_BIN" 2>/dev/null || true)"
  if [ -n "$FILE_OUT" ]; then
    ACTUAL_ARCH="$FILE_OUT"
  fi
  if [ -n "$EXPECTED_DESC" ] && ! printf '%s\n' "$FILE_OUT" | grep -qi "$EXPECTED_DESC"; then
    BIN_ARCH_OK=0
  fi
elif command -v od >/dev/null 2>&1; then
  ELF_MAGIC="$(od -An -tx1 -N4 "$SRC_BIN" 2>/dev/null | tr -d ' \n' || true)"
  ELF_MACHINE="$(od -An -tu2 -j18 -N2 "$SRC_BIN" 2>/dev/null | tr -d ' \n' || true)"
  if [ "$ELF_MAGIC" = "7f454c46" ] && [ -n "$ELF_MACHINE" ]; then
    case "$ELF_MACHINE" in
      62) ACTUAL_ARCH="ELF x86-64 (e_machine=62)" ;;
      183) ACTUAL_ARCH="ELF ARM aarch64 (e_machine=183)" ;;
      *) ACTUAL_ARCH="ELF (e_machine=$ELF_MACHINE)" ;;
    esac
    if [ -n "$EXPECTED_EM" ] && [ "$ELF_MACHINE" != "$EXPECTED_EM" ]; then
      BIN_ARCH_OK=0
    fi
  fi
fi

if [ "$BIN_ARCH_OK" -ne 1 ]; then
  echo "Error: architecture mismatch!" >&2
  echo "  System architecture : $SYS_ARCH" >&2
  echo "  Included binary     : $ACTUAL_ARCH" >&2
  if [ -n "$EXPECTED_PKG" ]; then
    echo "Please download and extract $EXPECTED_PKG instead." >&2
  fi
  exit 1
fi

# 2. Copy the Tetris directory into ~/.local/share/Tetris (no sudo required).
mkdir -p "$HOME/.local/share" "$DESKTOP_DIR"

if [ "$SCRIPT_DIR" != "$INSTALL_DIR" ]; then
  STAGING_DIR="$HOME/.local/share/.Tetris.install.$$"
  BACKUP_DIR="$HOME/.local/share/.Tetris.old.$$"
  cleanup() {
    rm -rf "$STAGING_DIR"
    if [ -d "$BACKUP_DIR" ] && [ ! -e "$INSTALL_DIR" ]; then
      mv "$BACKUP_DIR" "$INSTALL_DIR"
    fi
  }
  trap cleanup EXIT INT TERM

  rm -rf "$STAGING_DIR" "$BACKUP_DIR"
  mkdir -p "$STAGING_DIR"
  cp -a "$SCRIPT_DIR/." "$STAGING_DIR/"

  if [ -e "$INSTALL_DIR" ]; then
    mv "$INSTALL_DIR" "$BACKUP_DIR"
  fi
  mv "$STAGING_DIR" "$INSTALL_DIR"
  rm -rf "$BACKUP_DIR"
  trap - EXIT INT TERM
fi

# 3. Ensure executable permissions.
chmod +x "$INSTALL_DIR/bin/Tetris"
for script in install-linux.sh uninstall-linux.sh; do
  if [ -f "$INSTALL_DIR/$script" ]; then
    chmod +x "$INSTALL_DIR/$script"
  fi
done

# 4. Write ~/.local/share/applications/tetris.desktop.
EXEC_PATH="$INSTALL_DIR/bin/Tetris"
TAB="$(printf '\t')"
case "$EXEC_PATH" in
  *' '*|*"$TAB"*)
    EXEC_LINE="Exec=\"$EXEC_PATH\""
    ;;
  *)
    EXEC_LINE="Exec=$EXEC_PATH"
    ;;
esac

ICON_PATH=""
for candidate in \
  "$INSTALL_DIR/share/icons/hicolor/512x512/apps/com.redshiftedlabs.Tetris.png" \
  "$INSTALL_DIR/Tetris.png" \
  "$INSTALL_DIR/bin/data/icon.bmp"; do
  if [ -f "$candidate" ]; then
    ICON_PATH="$candidate"
    break
  fi
done

{
  echo "[Desktop Entry]"
  echo "Type=Application"
  echo "Name=Tetris"
  echo "$EXEC_LINE"
  echo "Path=$INSTALL_DIR"
  if [ -n "$ICON_PATH" ]; then
    echo "Icon=$ICON_PATH"
  fi
  echo "Terminal=false"
  echo "Categories=Game;"
  echo "StartupWMClass=Tetris"
} > "$DESKTOP_FILE"
chmod 644 "$DESKTOP_FILE"

# 5. Refresh the desktop database if available.
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$DESKTOP_DIR" >/dev/null 2>&1 || \
    echo "Note: update-desktop-database returned a non-zero status; your menu may take a moment to refresh." >&2
fi

echo "Installed Tetris ($SYS_ARCH) to: $INSTALL_DIR"
echo "Created menu entry: $DESKTOP_FILE"

# 6. Check required runtime dependencies on Debian/Ubuntu/Kali systems.
if command -v dpkg-query >/dev/null 2>&1; then
  pkg_installed() {
    dpkg-query -W -f='${Status}' "$1" 2>/dev/null | grep -q "install ok installed"
  }

  MISSING=""
  for pkg in libssl3 libsecret-1-0 libvulkan1 mesa-vulkan-drivers; do
    if pkg_installed "$pkg"; then
      continue
    fi
    if [ "$pkg" = "libssl3" ] && pkg_installed "libssl3t64"; then
      continue
    fi
    MISSING="${MISSING:+$MISSING }$pkg"
  done

  if [ -n "$MISSING" ]; then
    echo "" >&2
    echo "Warning: missing required runtime package(s): $MISSING" >&2
    echo "Install them with:" >&2
    echo "  sudo apt update && sudo apt install -y $MISSING" >&2
  fi
else
  echo "Note: skipping apt dependency check (dpkg-query not found)."
  echo "Ensure OpenSSL 3, libsecret, Vulkan loader, and Vulkan drivers are installed."
fi

echo ""
echo "Launch Tetris from your Application Menu or run:"
echo "  $INSTALL_DIR/bin/Tetris"
