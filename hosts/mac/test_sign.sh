#!/bin/bash
# SPDX-License-Identifier: MIT
# sign.sh with a made-up certificate and made-up profiles, on the Windfall.app that build.sh built. Whether macOS loads the result needs real ones.
set -euo pipefail
[ "${GITHUB_ACTIONS:-}" = true ] || { echo "only for GitHub's Mac: this adds a certificate" >&2; exit 1; }
HERE="$(cd "$(dirname "$0")" && pwd)"
TMP=$(mktemp -d); cd "$TMP"
KEYCHAIN=$TMP/test.keychain-db
cat >cert.cnf <<END
[req]
distinguished_name=dn
x509_extensions=ext
prompt=no
[dn]
CN=Apple Development: Windfall test
[ext]
basicConstraints=critical,CA:false
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning,emailProtection
END
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 2 -config cert.cnf -keyout key.pem -out cert.pem 2>/dev/null
/usr/bin/openssl pkcs12 -export -inkey key.pem -in cert.pem -out cert.p12 -passout pass:test
security create-keychain -p test "$KEYCHAIN"
security unlock-keychain -p test "$KEYCHAIN"
security import cert.p12 -P test -k "$KEYCHAIN" -T /usr/bin/codesign
security set-key-partition-list -S apple-tool:,apple: -k test "$KEYCHAIN" >/dev/null
security list-keychains -d user -s "$KEYCHAIN" login.keychain-db
sudo security add-trusted-cert -d -r trustRoot -p codeSign -k /Library/Keychains/System.keychain cert.pem

profile() { # NAME ID ENTITLEMENTS
    cat >"$1.plist" <<END
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>ProvisionedDevices</key><array><string>another Mac</string></array>
<key>Entitlements</key><dict><key>com.apple.application-identifier</key><string>TEAM123456.$2</string>$3</dict></dict></plist>
END
    /usr/bin/openssl smime -sign -nodetach -binary -outform der -signer cert.pem -inkey key.pem -in "$1.plist" -out "$1.provisionprofile"
}
DK='<key>com.apple.developer.driverkit</key><true/><key>com.apple.developer.driverkit.transport.pci</key><array><dict><key>IOPCIPrimaryMatch</key><string>0xFFFFFFFF&amp;0x00000000</string></dict></array>'
ANY='<key>com.apple.developer.driverkit.allow-any-userclient-access</key><true/>'
profile driver org.windfall.mac.driver "$DK$ANY"
profile half org.windfall.mac.driver "$DK"
INSTALL='<key>com.apple.developer.system-extension.install</key><true/>'
profile app org.windfall.mac "$INSTALL"
profile opener org.windfall.mac "$INSTALL<key>com.apple.developer.driverkit.userclient-access</key><array><string>org.windfall.mac.driver</string></array>"

cp -R "$HERE/../../build/mac/Windfall.app" .
export WINDFALL_APP=$TMP/Windfall.app
refuses() { local why=$1 out; shift; if out=$("$HERE/sign.sh" "$@" 2>&1) || ! grep -q "$why" <<<"$out"; then echo "FAILED: should say $why: $out"; exit 1; fi; }
refuses 'one of them is needed' "Apple Development: Windfall test" half.provisionprofile app.provisionprofile
refuses 'not for org.windfall.mac.driver' "Apple Development: Windfall test" app.provisionprofile driver.provisionprofile
refuses 'not a provisioning profile' "Apple Development: Windfall test" driver.plist app.provisionprofile
# Only the app may open the driver
"$HERE/sign.sh" "Apple Development: Windfall test" half.provisionprofile opener.provisionprofile
codesign -d --entitlements - --xml "$WINDFALL_APP" 2>/dev/null | grep -q 'userclient-access</key><array><string>org.windfall.mac.driver<'
! codesign -d --entitlements - --xml "$WINDFALL_APP/Contents/Library/SystemExtensions/org.windfall.mac.driver.dext" 2>/dev/null | grep allow-any || exit 1
# Every program may
"$HERE/sign.sh" "Apple Development: Windfall test" driver.provisionprofile app.provisionprofile 2>&1 | tee sign.log
grep -q "isn't in driver.provisionprofile" sign.log
DEXT=$WINDFALL_APP/Contents/Library/SystemExtensions/org.windfall.mac.driver.dext
codesign -d --entitlements - --xml "$DEXT" 2>/dev/null | plutil -convert json -o - - | tee signed.json
python3 - <<'END'
import json
p = "com.apple.developer.driverkit"
assert json.load(open("signed.json")) == {"com.apple.application-identifier": "TEAM123456.org.windfall.mac.driver", p: True,
    p + ".allow-any-userclient-access": True, p + ".transport.pci": [{"IOPCIPrimaryMatch": "0xFFFFFFFF&0x00000000"}]}
END
cmp driver.provisionprofile "$DEXT/embedded.provisionprofile"
codesign -dv "$DEXT" 2>&1 | grep 'flags=.*runtime'

# The same from secrets, as for the package
mkdir -p package/windfall-mac
cp -R "$HERE/../../build/mac/Windfall.app" "$HERE/sign.sh" package/windfall-mac/
unset WINDFALL_APP
security delete-keychain "$KEYCHAIN" # two with the same certificate would be ambiguous
"$HERE/sign_ci.sh" package/windfall-mac none.enc | grep -q "MAC_DEV_P12 isn't set"
MAC_DEV_P12=$(base64 -i cert.p12) MAC_DEV_P12_PASSWORD=test MAC_DEV_DRIVER_PROFILE=$(base64 -i driver.provisionprofile) \
    MAC_DEV_APP_PROFILE=$(base64 -i app.provisionprofile) "$HERE/sign_ci.sh" package/windfall-mac signed.enc | tee ci.log
! grep -qi 'windfall test\|another Mac' ci.log || { echo "FAILED: the log names the owner"; exit 1; }
mkdir opened
PASSWORD=test /usr/bin/openssl enc -d -aes-256-cbc -pbkdf2 -iter 600000 -pass env:PASSWORD -in signed.enc | tar -C opened -xz
codesign --verify --deep --strict opened/windfall-mac/Windfall.app
cmp driver.provisionprofile "opened/windfall-mac/Windfall.app/${DEXT#*Windfall.app/}/embedded.provisionprofile"
[ -z "$(find opened/windfall-mac ! -perm -044)" ] || { echo "FAILED: other users can't read all of it"; exit 1; }
[ -z "$(find "opened/windfall-mac/Windfall.app/${DEXT#*Windfall.app/}" -type d ! -perm -055)" ] && [ -x "opened/windfall-mac/Windfall.app/${DEXT#*Windfall.app/}/org.windfall.mac.driver" ] &&
    [ -n "$(find "opened/windfall-mac/Windfall.app/${DEXT#*Windfall.app/}/org.windfall.mac.driver" -perm -055)" ] || { echo "FAILED: other users can't run the driver"; exit 1; }
echo "sign.sh and sign_ci.sh work"
