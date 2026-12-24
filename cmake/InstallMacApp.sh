#!/bin/sh
set -eu

bundle=$1
shift

if [ "$#" -lt 1 ]; then
    echo "Usage: $0 <bundle.app> <install_dir> [cleanup_dir...]" >&2
    exit 1
fi

primary_dir=$1
shift

# Install to /Applications when writable; fall back safely in restricted envs.
install_dir=$primary_dir
if ! (mkdir -p "$install_dir" 2>/dev/null && [ -w "$install_dir" ]); then
    install_dir="${HOME}/Applications"
    mkdir -p "$install_dir"
fi

is_tetris_bundle() {
    app_path=$1
    [ -e "$app_path" ] && [ ! -L "$app_path" ] || return 1
    [ -f "$app_path/Contents/Info.plist" ] || return 1
    id=$(/usr/bin/plutil -extract CFBundleIdentifier raw "$app_path/Contents/Info.plist" 2>/dev/null || true)
    [ "$id" = "com.redshiftedlabs.Tetris" ]
}

lsreg="/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"

unregister_app() {
    if [ -x "$lsreg" ]; then
        "$lsreg" -u "$1" >/dev/null 2>&1 || true
    fi
}

remove_old_apps_in() {
    dir=$1
    [ -d "$dir" ] || return 0
    for candidate in "$dir"/*.app; do
        [ -e "$candidate" ] || [ -L "$candidate" ] || continue
        if [ -L "$candidate" ]; then
            if [ "$(basename "$candidate")" = "Tetris.app" ]; then
                echo "Cannot replace symlink at $candidate" >&2
                exit 1
            fi
            continue
        fi
        if is_tetris_bundle "$candidate"; then
            unregister_app "$candidate"
            rm -rf "$candidate"
            echo "Removed older app $candidate"
        elif [ "$candidate" = "$install_dir/Tetris.app" ]; then
            echo "Cannot replace unrelated application at $candidate" >&2
            exit 1
        fi
    done
}

/usr/bin/codesign --verify --strict "$bundle"
unregister_app "$bundle"

remove_old_apps_in "$install_dir"
for extra_dir in "$@"; do
    if [ "$extra_dir" != "$install_dir" ]; then
        remove_old_apps_in "$extra_dir"
    fi
done

target="$install_dir/Tetris.app"
/usr/bin/ditto "$bundle" "$target"
/usr/bin/touch "$target"
/usr/bin/codesign --verify --strict "$target"

if [ -x "$lsreg" ]; then
    "$lsreg" -f "$target" >/dev/null 2>&1 || true
fi

echo "Installed $target"
