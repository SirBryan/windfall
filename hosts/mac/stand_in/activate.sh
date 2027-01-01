# shellcheck shell=bash
# SPDX-License-Identifier: MIT
# For try.sh and helper.sh, only on GitHub's Mac: installs the driver extension of /Applications/Windfall.app and allows it by editing macOS's own list
activate() {
    local asks DB=/Library/SystemExtensions/db.plist
    /Applications/Windfall.app/Contents/MacOS/Windfall install >install.log 2>&1 & asks=$!
    for _ in $(seq 30); do sleep 1; ! grep -q Allow install.log || break; done
    cat install.log
    kill $asks
    # its daemon starts the extension when it finds this after a "restart"
    sudo plutil -convert xml1 -o db.plist $DB
    sudo sed -i '' 's/>activated_waiting_for_user</>activated_enabling</' db.plist
    sudo plutil -replace bootUUID -string "$(uuidgen)" db.plist
    sudo plutil -convert binary1 db.plist
    sudo killall -9 sysextd; sudo cp db.plist $DB
    for _ in $(seq 20); do sleep 1; systemextensionsctl list >/dev/null; [ -z "$(ioreg -rn WindfallAccelerator)" ] || break; done
    systemextensionsctl list
}
