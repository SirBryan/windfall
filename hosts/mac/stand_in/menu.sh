#!/bin/bash
# SPDX-License-Identifier: MIT
# The icon in the menu bar, with the real windfall-mac, keeper and driver service, and a stand-in for the card and for windfall-amdgpu. It clicks
# through the menu. Only for GitHub's Mac, a virtual machine that is thrown away. Needs no package.
set -euo pipefail
[ "${GITHUB_ACTIONS:-}" = true ] || { echo "only for GitHub's Mac" >&2; exit 1; }
HERE="$(cd "$(dirname "$0")" && pwd)"
PROJECT="$(cd "$HERE/../../.." && pwd)"
OUT="$PROJECT/build/stand-in-menu"
ID=org.windfall.mac
source "$HERE/activate.sh"
mkdir -p "$OUT"
WINDFALL_STAND_IN=1 "$HERE/../build.sh" >"$OUT/build.log" 2>&1 || { cat "$OUT/build.log"; exit 1; }
cd "$OUT"
"$HERE/../build_keeper.sh" windfall-keeper
xcrun clang -fobjc-arc -Wall -Wextra -Werror -Wno-deprecated-declarations -I"$PROJECT/include" "$HERE/program.m" -framework Foundation -framework IOKit -framework Metal -o program
cat >hold.c <<'END'
#include <IOKit/IOKitLib.h>
#include <unistd.h>
#include "windfall_connect.h"
#include "windfall_service.h"
int main(void) { io_connect_t c; return IOServiceOpen(wf_find_accelerator(), mach_task_self(), 0, &c) ? 1 : (int)sleep(600); }
END
xcrun clang -I"$PROJECT/include" hold.c -framework IOKit -o some-program
# A real click, or Escape: System Events only asks the menu for its items, which doesn't open it
cat >press.c <<'END'
#include <ApplicationServices/ApplicationServices.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc == 3) {
        const CGPoint at = {atof(argv[1]), atof(argv[2])};
        for (CGEventType t = kCGEventLeftMouseDown; t <= kCGEventLeftMouseUp; t++, usleep(50000)) CGEventPost(kCGHIDEventTap, CGEventCreateMouseEvent(NULL, t, at, kCGMouseButtonLeft));
    } else for (int down = 1; down >= 0; down--) CGEventPost(kCGHIDEventTap, CGEventCreateKeyboardEvent(NULL, 53, down));
    usleep(200000);
}
END
xcrun clang press.c -framework ApplicationServices -o press
cp "$HERE/../windfall-mac" "$HERE/../card.sh" .
: >firmware.sha256
cat >windfall-amdgpu <<'END'
#!/bin/bash
here=$(dirname "$0")
case $1 in
gfx-ready) "$here/program" state ;;
gfx-init) echo "init ${WINDFALL_ROM:-}" >>"$here/calls"
    [ ! -e "$here/unreadable" ] || [ -n "${WINDFALL_ROM:-}" ] || { echo "could not read the VBIOS from the card: set WINDFALL_ROM to a file with it"; exit 1; }
    [ ! -e "$here/fails" ] || { echo "a made-up failure"; exit 1; }; "$here/program" start ;;
load) "$here/program" state || exit 1; echo load >>"$here/loads"; echo "some other line"; echo "load $(cat "$here/load" 2>/dev/null || echo 37)%, 52 C" ;;
gfx-stop) echo stop >>"$here/calls"; "$here/program" stop ;;
esac
END
chmod +x windfall-amdgpu

failures=0
fail() { echo "FAILED: $*"; failures=$((failures + 1)); }
pass() { echo "PASS: $*"; }
calls() { [ "$(cat calls 2>/dev/null | wc -l | tr -d ' ')" -ge "$1" ]; }
running() { pgrep -qf "^$OUT/windfall-keeper " && grep -q 'the card is running' /tmp/windfall-keeper.log; }
wait_for() { for _ in $(seq "$1"); do ! "${@:2}" || return 0; sleep 1; done; return 1; }
said() { osascript -e 'tell application "System Events" to tell process "Windfall" to get value of static texts of windows' || true; }
picture() { screencapture -x "$OUT/$1.png" || true; }
open_icon() { open /Applications/Windfall.app; wait_for 20 pgrep -qf '^/Applications/Windfall.app/Contents/MacOS/Windfall$'; sleep 3; }
quit_icon() { pkill -f '^/Applications/Windfall.app/Contents/MacOS/Windfall$'; sleep 1; }
items() { # opens the menu, prints it, and leaves it open
    osascript -e 'tell application "System Events" to tell process "Windfall"
        ignoring application responses
            click menu bar item 1 of menu bar (count menu bars)
        end ignoring
    end tell' >/dev/null 2>&1 || true # it has no answer to wait for
    sleep 2
    osascript -e 'tell application "System Events" to tell process "Windfall" to get name of menu items of menu 1 of menu bar item 1 of menu bar (count menu bars)'
}
click() { osascript -e "tell application \"System Events\" to tell process \"Windfall\" to click menu item \"$1\" of menu 1 of menu bar item 1 of menu bar (count menu bars)" >/dev/null; }

sudo cp -R "$PROJECT/build/mac/Windfall.app" /Applications/
activate
trap 'picture end; cat /tmp/windfall-keeper.log "$TMPDIR/windfall-menu.log" calls 2>/dev/null || true; log show --last 5m --style compact --predicate "process == \"Windfall\" && messageType >= 16" | tail -30' ERR
defaults write $ID Tools "$OUT"
defaults write $ID Automatic -bool true
ioreg -rn WindfallAccelerator -l -w0 | head -40
roms="$HOME/Library/Application Support/Windfall/VBIOS"
mkdir -p "$roms"

echo "== a card whose VBIOS cannot be read: the icon asks for a file"
touch unreadable
open_icon; wait_for 30 calls 1 || fail "did not try without a file"; sleep 5; picture asks
said | tee /dev/stderr | grep -q "needs its VBIOS file" || fail "didn't ask"
! running || fail "started without the VBIOS"
quit_icon; rm -f calls
rom="$roms/$(ioreg -a -rc IOPCIDevice -d 1 | python3 -c '
import plistlib, sys
for d in plistlib.loads(sys.stdin.buffer.read()):
    ids = [int.from_bytes(d.get(k, b"")[:2], "little") for k in ("vendor-id", "device-id", "subsystem-vendor-id", "subsystem-id")]
    if ids[:2] == [0x1af4, 0x1059]: print("%04x-%04x-%04x-%04x.rom" % tuple(ids)); break
')"
echo "$rom"
echo made-up >"$rom"
open_icon
if wait_for 30 running && [ "$(tail -n 1 calls)" = "init $rom" ]; then pass "connected with the file"; else fail "called: $(cat calls 2>/dev/null)"; fi
quit_icon; ./windfall-mac stop >/dev/null; rm -f unreadable calls

echo "== the card is there when the icon starts"
open_icon
if wait_for 30 running; then pass "connected by itself"; else fail "didn't connect"; said; fi
[ "$(cat calls 2>/dev/null)" = "init " ] || { fail "called: $(cat calls 2>/dev/null)"; }
wait_for 10 ./program state || fail "the driver doesn't run"
sleep 6
./some-program & holder=$!
sleep 1
items >/dev/null; menu=$(items); echo "$menu" # the first time it asks for the load
for text in ": connected" "In use by some-program" "37% · 52 °C" "Mac will not sleep until Disconnected" "Disconnect" "Connect Automatically"; do grep -q "$text" <<<"$menu" || fail "the menu lacks $text"; done
pmset -g assertions | grep Windfall || fail "the Mac may sleep"
place=$(osascript -e 'tell application "System Events" to tell process "Windfall" to get {position, size} of menu bar item 1 of menu bar (count menu bars)')
echo "the icon is at $place"
rm -f loads
# shellcheck disable=SC2046 # two words
./press $(awk -F', *' '{ print $1 + $3 / 2, $2 + $4 / 2 }' <<<"$place"); sleep 7; picture connected
open=$(wc -l <loads || echo 0)
./press; sleep 1; : >loads; sleep 5
if [ "$open" -ge 3 ] && [ ! -s loads ]; then pass "an open menu asks for the load ($open times), a closed one doesn't"
else fail "asked for the load $open times while open, $(wc -l <loads) after that"; fi

echo "== Disconnect, with a program on the card"
click Disconnect; sleep 2; picture warns
said | tee /dev/stderr | grep -q "some-program will get errors" || fail "didn't warn"
calls 2 && fail "stopped without asking"
kill $holder
osascript -e 'tell application "System Events" to tell process "Windfall" to click button "Disconnect" of window 1' >/dev/null
if wait_for 30 calls 2 && [ "$(tail -n 1 calls)" = stop ]; then pass "disconnected"; else fail "didn't disconnect"; fi
sleep 8
! running && [ "$(wc -l <calls)" -eq 2 ] || fail "connected it again after Disconnect"
! pmset -g assertions | grep Windfall || fail "the Mac still can't sleep"
quit_icon; open_icon; sleep 8
[ "$(wc -l <calls)" -eq 2 ] || fail "a new start of the icon connected it again"

echo "== unplugged and plugged in again"
rm calls
sudo pkill -9 -f 'org.windfall.mac.driver' # macOS starts the driver again, with a new service
if wait_for 40 running; then pass "connected again"; else fail "didn't connect again"; fi
quit_icon; sleep 3
if running; then pass "the card goes on without the icon"; else fail "quitting the icon stopped the card"; fi

echo "== Connect by hand, and one that fails"
./windfall-mac stop >/dev/null; rm -f calls
defaults write $ID Automatic -bool false
open_icon; sleep 3
! calls 1 || fail "connected although it shouldn't"
touch fails
items; click Connect
if wait_for 30 calls 2; then pass "tried twice"; else fail "didn't try twice"; fi
sleep 2; picture failed
said | tee /dev/stderr | grep -q "a made-up failure" || fail "didn't say why"
osascript -e 'tell application "System Events" to tell process "Windfall" to click button 1 of window 1' >/dev/null
rm fails calls; sleep 1
menu=$(items); echo "$menu"; grep -q "What Went Wrong" <<<"$menu" || fail "the menu doesn't say that it failed"
click Connect
if wait_for 30 running; then pass "connected by hand"; else fail "Connect did nothing"; fi
quit_icon; ./windfall-mac stop >/dev/null; rm -f calls

echo "== an update that isn't finished"
mkdir -p bin
printf '#!/bin/sh\necho "org.windfall.mac.driver (0.1/1)\tWindfall\t[terminating for upgrade via delegate]"\n' >bin/systemextensionsctl
chmod +x bin/systemextensionsctl
sed -i '' "2i\\
PATH=$OUT/bin:\$PATH
" windfall-mac
open_icon; items >/dev/null; click Connect; sleep 4
osascript -e 'tell application "System Events" to tell process "Windfall" to click button 1 of window 1' >/dev/null
sleep 1; items | tee /dev/stderr | grep -q "Restart the Mac to finish" || fail "the menu doesn't ask for a restart"
! calls 1 || fail "started with the old driver"
quit_icon; cp "$HERE/../windfall-mac" .

echo "== the Mac went down during a start"
defaults write $ID Automatic -bool true
defaults write $ID Starting another-boot
open_icon; sleep 6
! calls 1 || fail "started the card again"
[ "$(defaults read $ID Automatic)" = 0 ] || fail "still automatic"
picture went-down

echo "== Connect Automatically"
items >/dev/null; click "Connect Automatically"
if wait_for 30 running; then pass "turned on"; else fail "turning it on did nothing"; fi
sudo sfltool dumpbtm </dev/null >logins.txt # without sudo it asks for a password in a window
grep -A8 'Name: *Windfall' logins.txt | tee /dev/stderr | grep -q 'Disposition: \[enabled' || { fail "doesn't open at login"; grep -i -B3 -A12 windfall logins.txt | head -60; }
quit_icon; ./windfall-mac stop >/dev/null

echo "== the one for a Raspberry Pi 5 or an Ampere Altra, which only shows the card"
./windfall-mac start "$rom" >/dev/null; rm -f calls loads
"$HERE/../app/build.sh" pi/Windfall.app 1.2.3-4-gabc 1 -DWINDFALL_KERNEL >/dev/null
codesign --force --sign - pi/Windfall.app
# the job that reads the card's load, with the stand-in tool
plutil -lint "$PROJECT"/package/org.windfall.*.plist
sed "s|/usr/local/windfall/|$OUT/|" "$PROJECT/package/org.windfall.load.plist" | sudo tee /Library/LaunchDaemons/org.windfall.load.plist >/dev/null
sudo launchctl bootstrap system /Library/LaunchDaemons/org.windfall.load.plist
defaults delete $ID
pi/Windfall.app/Contents/MacOS/Windfall & icon=$!
sleep 5
items >/dev/null; menu=$(items); echo "$menu"
for text in "Windfall 1.2.3-4-gabc" ": running" "37% · 52 °C" "Quit"; do grep -q "$text" <<<"$menu" || fail "the Pi's menu lacks $text"; done
! grep -qE "onnect|In use" <<<"$menu" || fail "the Pi's menu has the dock's commands"
[ -z "$(said)" ] || fail "the Pi's icon asks something: $(said)"
./press; sleep 1
place=$(osascript -e 'tell application "System Events" to tell process "Windfall" to get {position, size} of menu bar item 1 of menu bar (count menu bars)')
# shellcheck disable=SC2046 # two words
./press $(awk -F', *' '{ print $1 + $3 / 2, $2 + $4 / 2 }' <<<"$place"); sleep 3; picture pi
# the lines to read are as dark (or, in dark mode, as light) as Quit, which can be clicked
osascript -e 'tell application "System Events" to tell process "Windfall" to get {position, size} of menu items of menu 1 of menu bar item 1 of menu bar (count menu bars)' >rows
sips -s format bmp pi.png --out pi.bmp >/dev/null
python3 "$HERE/contrast.py" pi.bmp rows || fail "the card's lines are pale"
./press
./windfall-mac stop >/dev/null; sleep 8
menu=$(items); echo "$menu"; grep -q ": not running" <<<"$menu" || fail "the Pi's icon doesn't see that the card stopped"
! calls 2 || fail "the Pi's icon started or stopped the card: $(cat calls)"
kill $icon; sudo launchctl bootout system/org.windfall.load

[ $failures = 0 ] || { echo "$failures failed"; exit 1; }
