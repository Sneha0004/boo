#!/bin/zsh
# Builds Boo.app next to this script. Needs only the Xcode command line tools.
set -euo pipefail
cd "${0:A:h}"

app=build/Boo.app
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"

# Some Command Line Tools updates leave an old module.modulemap behind that clashes
# with bridging.modulemap ("redefinition of module 'SwiftBridging'"). Hide it from
# the compiler rather than touching system files.
flags=()
stale=/Library/Developer/CommandLineTools/usr/include/swift
if [[ "$(xcode-select -p)" == */CommandLineTools && -f $stale/module.modulemap && -f $stale/bridging.modulemap ]]; then
  : > build/empty.modulemap
  cat > build/overlay.yaml <<YAML
{ "version": 0, "case-sensitive": "false", "roots": [
  { "type": "directory", "name": "$stale", "contents": [
    { "type": "file", "name": "module.modulemap", "external-contents": "$PWD/build/empty.modulemap" } ] } ] }
YAML
  flags=(-vfsoverlay build/overlay.yaml -Xcc -ivfsoverlay -Xcc build/overlay.yaml)
fi

swiftc -O -whole-module-optimization $flags -target "$(uname -m)-apple-macos13.0" Sources/*.swift -o "$app/Contents/MacOS/Boo"
cp Resources/Info.plist "$app/Contents/"
cp Resources/*.png Resources/Boo.icns "$app/Contents/Resources/"
xattr -cr "$app"
codesign --force --sign - "$app"
echo "Built $app"
