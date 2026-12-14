#!/bin/sh
# Builds a self-contained Egress.app (Qt and Sparkle inside), an Egress-<version>-arm64.dmg with
# an Applications link, the Sparkle appcast for it, and SHA256SUMS.txt, all in dist/.
#
#   tools/package-macos.sh
#
# Needs Qt 6 (macdeployqt on PATH; Homebrew's is arm64-only, macOS 14.4+) and the Sparkle key
# for account "egress" in the login keychain (generate_keys --account egress; back it up with
# generate_keys --account egress -x egress-sparkle.key). The version is CMakeLists.txt's.
set -eu

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
VERSION="$(sed -n 's/^project(Egress VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
ARCH="$(uname -m)"
BUILD="$ROOT/build-release"
DIST="$ROOT/dist"
CACHE="${EGRESS_CACHE:-$HOME/Library/Caches/egress-build}"
REPO="panelab/egress"

cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -Wno-dev >/dev/null
cmake --build "$BUILD" --parallel

APP="$BUILD/Egress.app"
# Homebrew splits Qt into formulas (qtsvg, qtquicktimeline, …) linked into one lib folder.
QT_LIBS="$(qtpaths6 --query QT_INSTALL_LIBS 2>/dev/null || qtpaths --query QT_INSTALL_LIBS)"
BREW_LIBS="$(brew --prefix 2>/dev/null)/lib"
macdeployqt "$APP" -qmldir="$ROOT/qml" -always-overwrite -libpath="$QT_LIBS" -libpath="$BREW_LIBS" 2>&1 \
    | grep -v '^Log:' || true
# QtQuick's qmldir lists Timeline, so its QML plugin comes along without its framework; unused.
rm -rf "$APP/Contents/Resources/qml/QtQuick/Timeline"
# Nothing may still load a library from outside the bundle (a dylib's own ID may say so; harmless).
leaks="$(find "$APP/Contents" -type f \( -perm -u+x -o -name '*.dylib' \) | while read -r f; do
    otool -l "$f" 2>/dev/null | awk -v f="$f" '/cmd LC_(LOAD|LOAD_WEAK|REEXPORT)_DYLIB/ { getline; getline; print f ": " $2 }'
done | grep -E ': /(opt/homebrew|usr/local)/' || true)"
[ -z "$leaks" ] || { echo "$leaks" >&2; echo "The bundle still links libraries outside it" >&2; exit 1; }

# Sparkle 2 (src/platform/Updater_mac.mm loads it from Contents/Frameworks).
SPARKLE_VERSION=2.10.1
SPARKLE_SHA256=1a856d2a9edb8e628de88121d7be04cf0e2167f8641650b78fca00b14244cf27
SPARKLE="$CACHE/sparkle-$SPARKLE_VERSION"
if [ ! -d "$SPARKLE/Sparkle.framework" ]; then
    mkdir -p "$SPARKLE"
    curl -fsSL -o "$SPARKLE.tar.xz" \
        "https://github.com/sparkle-project/Sparkle/releases/download/$SPARKLE_VERSION/Sparkle-$SPARKLE_VERSION.tar.xz"
    echo "$SPARKLE_SHA256  $SPARKLE.tar.xz" | shasum -a 256 -c - >/dev/null \
        || { echo "Sparkle-$SPARKLE_VERSION.tar.xz: checksum mismatch" >&2; exit 1; }
    tar -xJf "$SPARKLE.tar.xz" -C "$SPARKLE"
fi
rm -rf "$APP/Contents/Frameworks/Sparkle.framework"
ditto "$SPARKLE/Sparkle.framework" "$APP/Contents/Frameworks/Sparkle.framework"
mkdir -p "$APP/Contents/Resources/sparkle"
cp "$SPARKLE/LICENSE" "$APP/Contents/Resources/sparkle/LICENSE"

# Ad-hoc signature (no Developer ID yet): Sparkle's helpers first, then the app around them.
for item in "$APP/Contents/Frameworks/Sparkle.framework/Versions/B/XPCServices/"*.xpc \
            "$APP/Contents/Frameworks/Sparkle.framework/Versions/B/Autoupdate" \
            "$APP/Contents/Frameworks/Sparkle.framework/Versions/B/Updater.app"; do
    [ -e "$item" ] && codesign --force --sign - "$item"
done
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

# The disk image: the app and a link to /Applications to drag it onto.
mkdir -p "$DIST"
DMG="$DIST/Egress-$VERSION-$ARCH.dmg"
STAGE="$BUILD/dmg"
rm -rf "$STAGE" "$DMG"
mkdir -p "$STAGE"
ditto "$APP" "$STAGE/Egress.app"
ln -s /Applications "$STAGE/Applications"
for try in 1 2 3; do
    hdiutil create -volname "Egress $VERSION" -srcfolder "$STAGE" -ov -format UDZO -fs HFS+ "$DMG" >/dev/null 2>&1 && break
    [ "$try" -lt 3 ] || exit 1
    sleep $((try * 3))
done

# The appcast Sparkle reads from the latest release (Info.plist's SUFeedURL).
SIG="$("$SPARKLE/bin/sign_update" --account egress "$DMG")"
DATE="$(LC_ALL=C date -u '+%a, %d %b %Y %H:%M:%S +0000')"
cat > "$DIST/appcast.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
  <channel>
    <title>Egress</title>
    <link>https://github.com/$REPO</link>
    <item>
      <title>Egress $VERSION</title>
      <sparkle:version>$VERSION</sparkle:version>
      <sparkle:shortVersionString>$VERSION</sparkle:shortVersionString>
      <sparkle:minimumSystemVersion>14.4</sparkle:minimumSystemVersion>
      <sparkle:releaseNotesLink>https://github.com/$REPO/releases/tag/v$VERSION</sparkle:releaseNotesLink>
      <pubDate>$DATE</pubDate>
      <enclosure url="https://github.com/$REPO/releases/download/v$VERSION/$(basename "$DMG")"
                 type="application/octet-stream"
                 $SIG/>
    </item>
  </channel>
</rss>
EOF

(cd "$DIST" && shasum -a 256 "$(basename "$DMG")" > SHA256SUMS.txt)
echo "Packaged $DMG ($(du -h "$DMG" | cut -f1)), $DIST/appcast.xml"
