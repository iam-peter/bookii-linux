#!/bin/sh
# Builds BOOKii and installs it for the current user only, into ~/.local.
# "./install.sh --remove" undoes it. Another Qt: QT_DIR=/path/to/gcc_64
set -eu
here=$(dirname "$(readlink -f "$0")")
prefix="$HOME/.local"
menu="$prefix/share/applications/bookii.desktop"

if [ "${1:-}" = "--remove" ]; then
    rm -f "$prefix/bin/bookii" "$menu" "$prefix/share/icons/hicolor/scalable/apps/bookii.svg"
    echo "Removed. Your settings stay in ~/.config/Bookii."
    exit
fi

# The newest Qt of the Qt installer, unless one is named; else the system's
qt=${QT_DIR:-$(ls -d "$HOME"/Qt/6.*/gcc_64 2>/dev/null | sort -V | tail -n 1)}
cmake -S "$here" -B "$here/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF ${qt:+"-DCMAKE_PREFIX_PATH=$qt"}
cmake --build "$here/build"
cmake --install "$here/build" --prefix "$prefix" --strip
# The menu does not always know ~/.local/bin
sed -i "s|^Exec=.*|Exec=\"$prefix/bin/bookii\"|" "$menu"
echo "Installed. Start \"BOOKii\" from the menu, or run: bookii --help"
