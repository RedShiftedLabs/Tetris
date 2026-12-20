#!/bin/sh
set -eu

bundle=$1
applications=$2
target="$applications/Tetris.app"

# Only update this game's bundle. Never follow a link to another location.
if [ -L "$target" ]; then
    echo "Cannot install over a symlink at $target" >&2
    exit 1
fi
if [ -e "$target" ]; then
    id=$(/usr/bin/plutil -extract CFBundleIdentifier raw "$target/Contents/Info.plist")
    if [ "$id" != "com.redshiftedlabs.Tetris" ]; then
        echo "Cannot replace unrelated application at $target" >&2
        exit 1
    fi
fi

/usr/bin/codesign --verify --strict "$bundle"
mkdir -p "$applications"
/usr/bin/rsync -ac --delay-updates --delete-after "$bundle/" "$target/"
/usr/bin/codesign --verify --strict "$target"
echo "Installed $target"
