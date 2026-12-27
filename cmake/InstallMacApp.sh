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
    [ "$id" = "${2:-com.redshiftedlabs.Tetris}" ]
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
        [ "$candidate" != "$install_dir/Tetris.app" ] || continue
        [ ! "$candidate" -ef "$bundle" ] || continue
        if is_tetris_bundle "$candidate" || is_tetris_bundle "$candidate" com.redshiftedlabs.Tetris.staging; then
            unregister_app "$candidate"
            rm -rf "$candidate"
            echo "Removed older app $candidate"
        fi
    done
}

# Copy and verify on the destination volume before retiring the previous app.
install_bundle() (
    target=$1
    if [ -L "$target" ] || { [ -e "$target" ] && ! is_tetris_bundle "$target"; }; then
        echo "Cannot replace unrelated application or symlink at $target" >&2
        exit 1
    fi
    work=$(mktemp -d "${target%/*}/.tetris-install.XXXXXXXX")
    fresh="$work/${target##*/}"
    trap 'if [ ! -e "$work/previous.app" ]; then rm -rf "$work"; fi' EXIT
    /usr/bin/ditto "$bundle" "$fresh"
    is_tetris_bundle "$fresh" || exit 1
    /usr/bin/codesign --verify --strict "$fresh"
    /usr/bin/touch "$fresh"
    if [ -e "$target" ]; then
        unregister_app "$target"
        mv "$target" "$work/previous.app"
    fi
    if ! mv "$fresh" "$target"; then
        if [ -e "$work/previous.app" ]; then mv "$work/previous.app" "$target"; fi
        exit 1
    fi
    rm -rf "$work/previous.app"
    if [ -x "$lsreg" ]; then
        "$lsreg" -f "$target" >/dev/null 2>&1 || true
    fi
    echo "Installed $target"
)

/usr/bin/codesign --verify --strict "$bundle"
unregister_app "$bundle"
install_bundle "$install_dir/Tetris.app"
for location in "$install_dir" "$@"; do
    remove_old_apps_in "$location"
done
