#!/usr/bin/env sh
set -eu

INSTALL_DIR="$HOME/.local/share/Tetris"
DESKTOP_DIR="$HOME/.local/share/applications"
DESKTOP_FILE="$DESKTOP_DIR/tetris.desktop"
SAVE_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/RedShiftedLabs/Tetris"

if [ -e "$INSTALL_DIR" ]; then
  rm -rf "$INSTALL_DIR"
  echo "Removed $INSTALL_DIR"
else
  echo "Not found: $INSTALL_DIR"
fi

if [ -e "$DESKTOP_FILE" ]; then
  rm -f "$DESKTOP_FILE"
  echo "Removed $DESKTOP_FILE"
else
  echo "Not found: $DESKTOP_FILE"
fi

if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$DESKTOP_DIR" >/dev/null 2>&1 || true
fi

if [ -d "$SAVE_DIR" ]; then
  echo "Preserved save data at: $SAVE_DIR"
fi

echo "Tetris has been uninstalled."
