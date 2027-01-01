#!/bin/sh
# Mirror the Pi's main display to every card output with a display plugged in.
#   sh desk-auto.sh [--scanout-only] [path to windfall-amdgpu, default ~/windfall-amdgpu]
# Without --scanout-only it falls back to screen capture, which needs Terminal in the GUI
# session (Screen Recording). `windfall mirror on` and desk-agent.sh run it with --scanout-only.
# Ports whose hot-plug pin reads HIGH (or that answer EDID) get their preferred mode and
# the mirror; plugging or pulling a cable restarts it with the new set. With --scanout-only the
# mirror watches the pins itself, so a monitor that answers EDID but never raises its pin is found
# only when the mirror starts.
# With --scanout-only and a kernel that has a display for each monitor, `windfall-amdgpu displays` does all of
# this instead: a macOS display on every monitor, to arrange or mirror in System Settings.
# WINDFALL_MIRROR names the folder with the settings (`windfall mirror` runs this as root, before anyone logs in).
set -u
settings=${WINDFALL_MIRROR:-$HOME/Library/Application Support/windfall}
scanout_only=0
if [ "${1:-}" = --scanout-only ]; then scanout_only=1; shift; fi
tool=${1:-$HOME/windfall-amdgpu}
dir=$(dirname "$tool")
name=./$(basename "$tool")
cd "$dir" || exit 1
fw=firmware # a Navi card sets modes through its own firmware
# `desk-agent.sh install --connector "2 1920x1080@60"`: only this connector, and the mode (default edid)
port="" mode=edid
if [ -f "$settings/connector" ]; then
    read -r port mode <"$settings/connector" || true
    : "${mode:=edid}"
fi

pick() {
    # Prints the indexes of the connectors with a display, space separated. A "!" follows a display that does not receive
    # the card's link: a DisplayPort monitor that was pulled, even for a moment, has forgotten it, and on a Navi card an
    # HDMI adapter may have taken a DisplayPort monitor's place.
    sudo "$name" ${port:+--connector "$port"} info 2>/dev/null | awk -v port="$port" '
        function put() { if (known && (port == "" || idx == port) && (mon || (high && !dp))) out = out (out ? " " : "") idx lost }
        /^Connector [0-9]+:/ {
            put()
            idx = $2; sub(":", "", idx); known = ($0 ~ /HDMI|DVI|DisplayPort/); dp = ($0 ~ /DisplayPort/)
            mon = ($0 ~ /monitor present/); high = 0; lost = ""
        }
        /HPD pin HIGH/ { high = 1 }
        /DisplayPort.*link not trained|HDMI link not sent/ { lost = "!" }
        END { put(); print out }'
}

# Sets each display's mode: the first on CRTC 0, the rest as clones on CRTCs 1, 2, ...
# (the mirror shows the same picture on every CRTC at CRTC 0's size). Turns off ports unplugged since.
modeset_all() {
    crtc=0
    for c in $2; do
        case " $1 " in *" $c "*) ;; *) sudo "$name" off --connector "$c" --crtc "$crtc" >/dev/null 2>&1 ;; esac
        crtc=$((crtc + 1))
    done
    crtc=0
    for c in $1; do
        echo "$(date '+%H:%M:%S') display on connector $c: CRTC $crtc, mode $mode"
        sudo "$name" modeset --fw "$fw" --connector "$c" --crtc "$crtc" --mode "$mode" || return 1
        crtc=$((crtc + 1))
    done
}

# gfx-init arguments written by `desk-agent.sh install --gfx-init`: start the GPU after boot.
gfxargs=$settings/gfx-init.args
gfx_init() {
    [ -f "$gfxargs" ] || return 0
    "$name" gfx-ready && return 0
    echo "$(date '+%H:%M:%S') starting the GPU: gfx-init $(cat "$gfxargs")"
    # shellcheck disable=SC2046,SC2024 # the file holds several arguments; the log is the user's
    sudo "$name" gfx-init $(cat "$gfxargs") >>"$HOME/Library/Logs/windfall-gfx-init.log" 2>&1 ||
        echo "$(date '+%H:%M:%S') gfx-init failed (see ~/Library/Logs/windfall-gfx-init.log)"
}

many=$scanout_only # 0: not with this card or kernel
drawn="" # the card draws the desktop (windfall desktop on), as it was when macOS started
[ ! -e /Library/GPUBundles/windfall-desktop.on ] || drawn=card
last=""
moded="" # connectors whose modes are set; a retry after a quick failure keeps them
while :; do
    # Something else starts the GPU (windfall start): its card is not to be read before that is done.
    if [ $scanout_only = 1 ] && [ ! -f "$gfxargs" ] && ! "$name" gfx-ready; then
        [ "$last" = starting ] || echo "$(date '+%H:%M:%S') waiting for the GPU to start"
        last=starting
        moded=""
        sleep 3
        continue
    fi
    if [ $many = 1 ]; then
        gfx_init
        echo "$(date '+%H:%M:%S') a display for each monitor"
        started=$(date +%s)
        [ "$mode" != edid ] && size=$mode || size=""
        sudo "$name" displays --fw "$fw" ${port:+--connector "$port"} ${size:+--mode "$size"} ${drawn:+--desktop "$drawn"}
        status=$?
        if [ $status = 3 ]; then many=0; continue; fi
        echo "$(date '+%H:%M:%S') displays stopped (status $status)"
        if [ $(( $(date +%s) - started )) -lt 5 ]; then sleep 20; else sleep 3; fi
        continue
    fi
    cons=$(pick)
    if [ -z "$cons" ]; then
        [ "$last" = waiting ] || echo "$(date '+%H:%M:%S') waiting for a display"
        last=waiting
        moded=""
        sleep 3
        continue
    fi
    gfx_init # first: a Navi card sets no mode before it
    if [ "$cons" != "$moded" ]; then
        cons=$(echo "$cons" | tr -d '!')
        modeset_all "$cons" "$moded" || { sleep 5; continue; }
        moded=$cons
    fi
    echo "$(date '+%H:%M:%S') mirroring the main display"
    started=$(date +%s)
    # --scanout costs WindowServer nothing; older kernels lack it, so fall back to screen capture.
    if [ $scanout_only = 1 ]; then
        sudo "$name" ${port:+--connector "$port"} desktop --fps 60 --scanout &
    else
        { sudo "$name" desktop --fps 60 --scanout || sudo "$name" desktop --fps 60 --capture-main; } &
    fi
    mirror=$!
    # A cable moved, added or pulled ends the --scanout mirror by itself, with no EDID reads (pick)
    # while it runs. Screen capture does not watch the pins, so ask here.
    while [ $scanout_only = 0 ] && kill -0 "$mirror" 2>/dev/null; do
        sleep 5
        now=$(pick)
        if [ "$now" != "$moded" ]; then
            echo "$(date '+%H:%M:%S') displays changed ($moded -> ${now:-none}): restarting the mirror"
            pkill -TERM -P "$mirror" 2>/dev/null
            kill -TERM "$mirror" 2>/dev/null
            break
        fi
    done
    wait "$mirror"
    status=$?
    echo "$(date '+%H:%M:%S') mirror stopped (status $status)"
    last=""
    # A mirror that fails at once usually means gfx-init has not run since boot: wait longer.
    if [ $(( $(date +%s) - started )) -lt 5 ]; then sleep 20; else sleep 3; fi
done
