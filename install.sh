#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it.
# Nothing is written outside of the home directory. For the whole system, use cmake --install.
# usage: install.sh [--remove]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=lu.waldrich.Logs
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg
bus=$data/dbus-1/services; unit=$data/systemd/user/waldrich-logs.service

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}

if [[ ${1:-} == --remove ]]; then
    systemctl --user disable --now waldrich-logs.service 2> /dev/null || true
    rm -f "$prefix/bin/waldrich-logs" "$prefix/bin/waldrich-logsd" "$desktop" "$icon" "$bus/$id.service" "$bus/$id.Window.service" "$unit"
    systemctl --user daemon-reload 2> /dev/null || true
    refresh
    echo "Removed. The logs are those of the system: nothing of them was touched."
    exit
fi

cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
cmake --build "$build" -j"${JOBS:-$(nproc)}" --target waldrich-logs waldrich-logsd > /dev/null
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 -t "$prefix/bin" "$build/waldrich-logs" "$build/waldrich-logsd"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 -t "$bus" "$build/$id.service" "$build/$id.Window.service"
install -Dm644 "$build/waldrich-logs.service" "$unit"
install -Dm644 "$here/data/icon.svg" "$icon"
refresh
if systemctl --user daemon-reload 2> /dev/null; then
    systemctl --user enable -q waldrich-logs.service
    systemctl --user restart waldrich-logs.service
fi # without systemd it is the bus that starts it
echo "Installed. It is in the applications menu as Logs."
