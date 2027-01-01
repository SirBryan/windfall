#!/bin/bash
# SPDX-License-Identifier: MIT
# Signs the Windfall.app beside it with your own Apple Developer account, so that macOS loads its driver with System Integrity
# Protection on. Needs no Xcode. README.md ("With SIP on") says how to get the two provisioning profiles.
#   ./sign.sh IDENTITY DRIVER_PROFILE APP_PROFILE      IDENTITY: "Apple Development" (only for the Macs in the profiles)
#                                                      or "Developer ID Application" (for any Mac, once Apple has notarized it)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="${WINDFALL_APP:-$HERE/Windfall.app}"
DEXT="$APP/Contents/Library/SystemExtensions/org.windfall.mac.driver.dext"
PCI=com.apple.developer.driverkit.transport.pci
die() { echo "$*" >&2; exit 1; }
[ $# = 3 ] || { sed -n '3,7s/^# \{0,1\}//p' "$0"; exit 2; }
[ -d "$DEXT" ] || die "$DEXT is not there"
IDENTITY=$1
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

get() { /usr/libexec/PlistBuddy -c "Print :$2" "$TMP/$1.plist" 2>/dev/null; }
read_profile() { # NAME FILE BUNDLE_ID NEEDED_ENTITLEMENT...
    local name=$1 file=$2 id=$3 key udid; shift 3
    security cms -D -i "$file" -o "$TMP/$name.plist" 2>/dev/null || die "$file is not a provisioning profile"
    case "$(get "$name" Entitlements:com.apple.application-identifier)" in
    *."$id") ;;
    *) die "$file is for $(get "$name" Entitlements:com.apple.application-identifier), not for $id" ;;
    esac
    for key in "$@"; do
        get "$name" "Entitlements:$key" >/dev/null || die "$file lacks $key: switch it on for the App ID $id in Apple's portal, then make a new profile"
    done
    get "$name" ProvisionedDevices >"$TMP/devices" || return 0 # none: for any Mac
    udid=$(system_profiler SPHardwareDataType | sed -n 's/.*Provisioning UDID: //p')
    grep -qF "${udid:-?}" "$TMP/devices" || echo "Note: this Mac ($udid) isn't in $file. The driver loads only on the Macs that are" >&2
}
ANY=com.apple.developer.driverkit.allow-any-userclient-access
ACCESS=com.apple.developer.driverkit.userclient-access
read_profile driver "$2" org.windfall.mac.driver com.apple.developer.driverkit "$PCI"
read_profile app "$3" org.windfall.mac com.apple.developer.system-extension.install
any=$(get driver "Entitlements:$ANY") || any=false
access=$(get app "Entitlements:$ACCESS") || access=
# Either every program may open the driver, or the app may, which then does it for them (app/helper.c)
[ "$any" = true ] || [[ "$access" = *org.windfall.mac.driver* ]] ||
    die "$2 lacks $ANY, and $3 lacks $ACCESS for org.windfall.mac.driver: one of them is needed"

# The cards have to be written exactly as in the profile: "any" in one for development, the vendors in one that Apple approved
ENTITLEMENTS=$TMP/entitlements.plist
plutil -create xml1 "$ENTITLEMENTS"
/usr/libexec/PlistBuddy -x -c "Print :Entitlements:$PCI" "$TMP/driver.plist" >"$TMP/pci.plist"
/usr/libexec/PlistBuddy -c "Add :com.apple.application-identifier string $(get driver Entitlements:com.apple.application-identifier)" \
    -c "Add :com.apple.developer.driverkit bool true" \
    -c "Add :$PCI array" -c "Merge $TMP/pci.plist :$PCI" "$ENTITLEMENTS" >/dev/null
[ "$any" != true ] || /usr/libexec/PlistBuddy -c "Add :$ANY bool true" "$ENTITLEMENTS"
opens=
[[ "$access" != *org.windfall.mac.driver* ]] || opens=",\"$ACCESS\":[\"org.windfall.mac.driver\"]"
echo "{\"com.apple.developer.system-extension.install\":true$opens}" | plutil -convert xml1 -o "$TMP/app-entitlements.plist" -

case "$IDENTITY" in "Developer ID"*) STAMP=--timestamp ;; *) STAMP=--timestamp=none ;; esac
# macOS replaces an installed driver only with one of another version (build.sh)
BUILD="$(($(date +%s) / 86400 - 20000)).$(date -u +%-H.%-M)"
plutil -replace CFBundleVersion -string "$BUILD" "$DEXT/Info.plist"
plutil -replace CFBundleVersion -string "$BUILD" "$APP/Contents/Info.plist"
cp "$2" "$DEXT/embedded.provisionprofile"
cp "$3" "$APP/Contents/embedded.provisionprofile"
xattr -cr "$APP"
chmod -R go+rX "$APP" # macOS copies the driver with its permissions and runs it as another user (_driverkit)
codesign --force --sign "$IDENTITY" --options runtime $STAMP --entitlements "$ENTITLEMENTS" "$DEXT"
codesign --force --sign "$IDENTITY" --options runtime $STAMP --entitlements "$TMP/app-entitlements.plist" "$APP"
codesign --verify --deep --strict "$APP"
codesign -d --entitlements - "$DEXT"
echo "signed $APP"
