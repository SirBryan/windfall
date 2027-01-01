#!/bin/bash
# SPDX-License-Identifier: MIT
# Do programs reach the card through Windfall.app's helper when macOS lets only that app open the driver? Only for GitHub's Mac, a
# virtual machine that is thrown away. Needs no package.
set -euo pipefail
[ "${GITHUB_ACTIONS:-}" = true ] || { echo "only for GitHub's Mac" >&2; exit 1; }
HERE="$(cd "$(dirname "$0")" && pwd)"
PROJECT="$(cd "$HERE/../../.." && pwd)"
OUT="$PROJECT/build/stand-in-helper"
source "$HERE/activate.sh"
mkdir -p "$OUT"
WINDFALL_STAND_IN=1 WINDFALL_HELPER_ONLY=1 "$HERE/../build.sh" >"$OUT/build.log" 2>&1 || { cat "$OUT/build.log"; exit 1; }
cd "$OUT"
cp "$HERE/../windfall-mac" "$HERE/../card.sh" .
xcrun clang -O2 -Wall -Wextra -Werror -I"$PROJECT/include" "$HERE/helper_test.c" -framework IOKit -framework CoreFoundation -o helper-test
sudo cp -R "$PROJECT/build/mac/Windfall.app" /Applications/
activate
trap 'cat /tmp/windfall-helper.log 2>/dev/null || true; log show --last 3m --style compact --predicate "eventMessage CONTAINS \"DK:\" || eventMessage CONTAINS \"org.windfall\"" | tail -30' ERR
./helper-test refused
./windfall-mac helper
launchctl print "user/$(id -u)/org.windfall.mac.connect" | head -20
./helper-test all
# A new helper comes when the old one has ended, whatever it had open
pkill -f 'Windfall helper$' || true; sleep 1
./helper-test all
[ -z "$(find ~/Library/Logs/DiagnosticReports /Library/Logs/DiagnosticReports \( -name 'Windfall-*.ips' -o -name 'org.windfall*' -o -name 'helper-test*' \) 2>/dev/null | tee /dev/stderr)" ]
