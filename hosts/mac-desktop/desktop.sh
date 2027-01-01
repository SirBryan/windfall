#!/bin/bash
# SPDX-License-Identifier: MIT
# The card draws this Mac's whole desktop until the window server's next start (issue 319). A trial: it works on an RTX 3060 and an RTX PRO 6000, with
# apps, Screen Sharing and the card's own monitor. AMD cards have NOT RUN YET.
# Needs SIP off and a card that is started (windfall-mac start). A monitor on the Mac's own ports works, but each frame goes back
# through the dock for it. It must have another size than the card's.
# Run it over SSH from another computer: `on` and `off` log the user out, and unsaved work in open apps is lost.
#   ./desktop.sh try PACKAGE   first: Core Animation draws a small desktop off screen, in an ordinary program, with the same renderer
#                              and device, and compares it with the Mac's own GPU's. No sudo, no setting, no restart.
#                              PACKAGE: the folder with windfall-mac and the renderers (package.sh --3d)
#   sudo --preserve-env=SSH_CONNECTION ./desktop.sh on PACKAGE
#                              With --record after PACKAGE, what the window server draws is kept in a file, up to 8 GB, to find
#                              a fault later. It shows everything on the screen, the login included: `off` gives it to you alone
#   sudo --preserve-env=SSH_CONNECTION ./desktop.sh off          the Mac's own GPU draws again, and every setting is put back
#   ./desktop.sh status
#   ./desktop.sh log
# The way back without `off`: the library is there for one start. If the window server ends for any reason, the next one draws on the
# Mac's own GPU. Run `off` then, too, before `windfall-mac stop`.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=common.sh
source "$HERE/common.sh"
if [ -f "$HERE/card.sh" ]; then CARD_SH=$HERE/card.sh; else CARD_SH=$HERE/../mac/card.sh; fi
# shellcheck source=../mac/card.sh
source "$CARD_SH"
ROOT=/usr/local/windfall-desktop
LABEL=org.windfall.desktop-trial
LIB=$ROOT/windfall-desktop.dylib
BUNDLE=/Library/GPUBundles/AddonDesktop.bundle # these two: include/addon_slot.h, renderer/metal/windfall_desktop.h
FLAG=/Library/GPUBundles/windfall-desktop.on
GLOBAL=/Library/Preferences/.GlobalPreferences
LOG=/var/log/windfall-desktop-trial.log
RECORD=/usr/local/windfall-desktop-record

stop_renderer() {
    launchctl bootout "system/$LABEL" 2>/dev/null || true
    for _ in $(seq 10); do launchctl print "system/$LABEL" >/dev/null 2>&1 || break; sleep 1; done
    rm -f /private/tmp/malum-gpu.* /private/tmp/windfall_direct
}

readable() { chmod 644 "$GLOBAL.plist"; } # `defaults` leaves it to root alone, and every program reads it

clean() { # the window server doesn't use any of it now
    stop_renderer
    rm -f "$FLAG" /private/tmp/windfall-ws-starts
    defaults delete "$GLOBAL" CAEnableIOSurfaceCompression 2>/dev/null || true
    readable
    rm -rf "${BUNDLE:?}" "${ROOT:?}"
    forbid
}

QUARTZ=/System/Library/Frameworks/QuartzCore.framework/Versions/A/Resources/default.metallib
SKYLIGHT=/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/SkyLightShaders.air64.metallib
IMAGE=/System/Library/Frameworks/MetalPerformanceShaders.framework/Versions/A/Frameworks/MPSImage.framework/Versions/A/Resources/default.metallib

ready() { # LOG
    for _ in $(seq 60); do
        if [ -e /private/tmp/malum-gpu.ready ]; then return; fi
        sleep 1
    done
    tail -n 20 "$1" >&2
    return 1
}

needs() { # PACKAGE FILES...
    local f
    for f in "$QUARTZ" "$SKYLIGHT" "$IMAGE"; do [ -f "$f" ] || die "$f isn't there: this macOS keeps its shaders elsewhere"; done
    for f in "${@:2}"; do [ -x "$1/$f" ] || die "$1/$f is missing"; done
    for f in windfall-desktop.dylib AddonDesktop.bundle; do [ -e "$HERE/$f" ] || die "$HERE/$f is missing"; done
}

the_card() { # PACKAGE: which renderer draws on it, and is it running?
    the_renderer "$1/gpu.card"
    needs "$1" "$renderer_name"
    if nvidia_card; then
        pgrep -f 'windfall-nvidia serve' >/dev/null || die "the card isn't running: $1/windfall-mac start"
    else
        needs "$1" windfall-amdgpu
        "$1/windfall-amdgpu" gfx-ready >/dev/null || die "the card isn't running: $1/windfall-mac start"
        [ -f "$1/gpu.card" ] || die "$1/gpu.card is missing: $1/windfall-mac start writes it"
    fi
}

start_renderer() { # as the window server's own account: it needs no root, and both write the shared files
    rm -f /private/tmp/malum-gpu.* /private/tmp/windfall_direct
    : >"$LOG"
    chown _windowserver "$LOG"
    local s variables=
    for s in "${settings[@]}" HOME="$ROOT/cache" MESA_SHADER_CACHE_DIR="$ROOT/cache"; do
        variables+="<key>${s%%=*}</key><string>${s#*=}</string>"
    done
    cat >"$ROOT/renderer.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$LABEL</string>
<key>UserName</key><string>_windowserver</string>
<key>EnvironmentVariables</key><dict>
$variables
</dict>
<key>ProgramArguments</key><array><string>$ROOT/malum_gpud</string>
<string>$QUARTZ</string><string>$ROOT/cache/pipelines.bin</string><string>$SKYLIGHT</string><string>$IMAGE</string></array>
<key>RunAtLoad</key><true/>
<key>KeepAlive</key><dict><key>SuccessfulExit</key><false/></dict>
<key>ProcessType</key><string>Interactive</string>
<key>StandardOutPath</key><string>$LOG</string><key>StandardErrorPath</key><string>$LOG</string>
</dict></plist>
PLIST
    launchctl bootstrap system "$ROOT/renderer.plist" # from here, not from LaunchDaemons: gone after a restart of the Mac
    ready "$LOG"
}

case "${1:-}" in
try)
    package=$(cd "${2:?the folder with windfall-mac}" && pwd)
    [ ! -e "$ROOT" ] || die "the desktop itself uses the renderer: '$0 off' first"
    the_card "$package"
    out=$(mktemp -d)
    mkdir -p "$HERE/cache" # compiled shaders, which `on` starts with
    env "${settings[@]}" MESA_SHADER_CACHE_DIR="$HERE/cache" "$package/$renderer_name" "$QUARTZ" "$HERE/cache/pipelines.bin" "$SKYLIGHT" "$IMAGE" >"$out/renderer.log" 2>&1 &
    renderer=$!
    trap 'kill "$renderer" 2>/dev/null; rm -f /private/tmp/malum-gpu.*; echo "pictures and log: $out"' EXIT
    sleep 1 # it removes an older renderer's files first
    ready "$out/renderer.log"
    # `env`, not a function: bash 3.2 would keep the library for the trap's own programs if the script ends here
    layers_differ=0
    for movie in "" --movie; do # the second: a 4K video behind it, with a new picture in every frame
        "$HERE/windfall-3d-layers" --screen $movie --out "$out/mac$movie.ppm"
        for _ in 1 2; do # the first time includes compiling shaders
            env WINDFALL_DESKTOP_TEST="$HERE/AddonDesktop.bundle/Contents/MacOS/AddonDesktop" DYLD_INSERT_LIBRARIES="$HERE/windfall-desktop.dylib" \
                "$HERE/windfall-3d-layers" --screen $movie --out "$out/card$movie.ppm"
        done
        "$HERE/windfall-3d-layers" --compare "$out/mac$movie.ppm" "$out/card$movie.ppm" || layers_differ=$?
    done
    grep -E 'present times|gaps over|requests a frame|slow' "$out/renderer.log" || true
    grep -iE 'refus|fail|error|unknown' "$out/renderer.log" | sort | uniq -c | head -20 || true
    exit "$layers_differ"
    ;;
on)
    may_restart
    package=$(cd "${2:?the folder with windfall-mac}" && pwd)
    [ ! -e "$ROOT" ] || die "$ROOT is there already: '$0 off' first"
    recording= # this start's own: an earlier one stays if it fails
    case "${3:-}" in
    "") ;;
    --record) [ ! -e "$RECORD" ] || die "$RECORD has an earlier recording: move it away first" ;;
    *) die "unknown option $3" ;;
    esac
    ! defaults read "$GLOBAL" CAEnableIOSurfaceCompression >/dev/null 2>&1 || die "CAEnableIOSurfaceCompression is set already, and not by this script"
    [ ! -e "$BUNDLE" ] || die "$BUNDLE is there already, and not from this script"
    the_card "$package"
    the_renderer "$ROOT/gpu.card" # the window server's account may not read the package
    trap 'echo "failed: putting everything back" >&2; clean; [ -z "$recording" ] || rm -rf "${RECORD:?}"' EXIT
    mkdir -p "$ROOT/cache" /Library/GPUBundles
    install -p -o root -g wheel -m 755 "$package/$renderer_name" "$ROOT/malum_gpud"
    [ ! -f "$package/gpu.card" ] || install -o root -g wheel -m 644 "$package/gpu.card" "$ROOT/gpu.card"
    install -o root -g wheel -m 755 "$HERE/windfall-desktop.dylib" "$LIB"
    [ ! -d "$HERE/cache" ] || cp -R "$HERE/cache/." "$ROOT/cache/"
    chown -R _windowserver "$ROOT/cache"
    cp -R "$HERE/AddonDesktop.bundle" "$BUNDLE"
    chown -R root:wheel "$BUNDLE"
    if [ "${3:-}" = --record ]; then
        recording=1
        install -d -o _windowserver -g wheel -m 700 "$RECORD"
        settings+=(MALUM_GPU_RECORD="$RECORD/requests" MALUM_GPU_RECORD_SMALL=1)
    fi
    start_renderer
    allow
    defaults write "$GLOBAL" CAEnableIOSurfaceCompression -bool false # apps' windows; the window server's own are the library's
    readable
    touch "$FLAG"
    chmod 644 "$FLAG"
    launchctl debug "$SERVICE" --environment "DYLD_INSERT_LIBRARIES=$LIB"
    trap - EXIT # from here on `off` is the way back
    restart
    server >"$ROOT/server"
    sleep 5
    "$0" status
    ;;
off)
    may_restart
    [ -e "$ROOT" ] || die "it isn't on"
    rm -f "$FLAG"
    # another one than `on` started: the Mac's own GPU draws already
    back=0
    if [ ! -s "$ROOT/server" ] || [ "$(cat "$ROOT/server")" = "$(server)" ]; then (restart) || back=$?; fi
    clean
    if [ -d "$RECORD" ]; then
        chown -R "${SUDO_USER:-root}" "$RECORD"
        echo "The recording is in $RECORD"
    fi
    [ "$back" = 0 ] || die "every setting is put back, but the window server doesn't run: sudo shutdown -r now"
    echo "The Mac's own GPU draws the desktop (window server: process $(server)), and library validation is on again"
    ;;
status)
    echo "window server: process $(server)"
    [ -e "$ROOT" ] && echo "renderer: $(pgrep -f "$ROOT/malum_gpud" | tr '\n' ' ')" || echo "off"
    log show --last 10m --info --style compact --predicate 'subsystem == "org.windfall.desktop"' | grep "WindowServer\[$(server):" | tail -5 || true
    ;;
log)
    tail -n 60 "$LOG" 2>/dev/null || true
    log show --last "${2:-10m}" --info --style compact \
        --predicate 'subsystem == "org.windfall.desktop" OR (process == "WindowServer" AND (eventMessage CONTAINS "RAVYN-MTL" OR eventMessage CONTAINS "windfall"))' | tail -n 100
    ;;
*) sed -n '3,18s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
