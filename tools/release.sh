#!/bin/sh
# Publishes a macOS release: packages it (tools/package-macos.sh), creates the GitHub release
# v<version> with the DMG, the Sparkle appcast and SHA256SUMS.txt, and points the Homebrew cask
# in panelab/homebrew-tap at it. Bump project(Egress VERSION …) in CMakeLists.txt and commit first.
#
#   tools/release.sh [notes.md]
set -eu

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$ROOT"
VERSION="$(sed -n 's/^project(Egress VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
REPO="panelab/egress"
TAP="panelab/homebrew-tap"
NOTES="${1:-}"

git diff --quiet HEAD -- || { echo "Commit your changes first" >&2; exit 1; }
if gh release view "v$VERSION" --repo "$REPO" >/dev/null 2>&1; then
    echo "v$VERSION is already released; bump the version in CMakeLists.txt" >&2; exit 1
fi

tools/package-macos.sh
DMG="dist/Egress-$VERSION-arm64.dmg"
SHA="$(cut -d' ' -f1 dist/SHA256SUMS.txt)"

git push origin HEAD
if [ -n "$NOTES" ]; then set -- --notes-file "$NOTES"; else set -- --generate-notes; fi
gh release create "v$VERSION" "$DMG" dist/appcast.xml dist/SHA256SUMS.txt --repo "$REPO" \
    --target "$(git rev-parse HEAD)" --title "Egress $VERSION" "$@"

# The cask. Sparkle updates the app itself, hence auto_updates.
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
gh repo clone "$TAP" "$W/tap" -- --quiet
cat > "$W/tap/Casks/egress.rb" <<EOF
cask "egress" do
  version "$VERSION"
  sha256 "$SHA"

  url "https://github.com/panelab/egress/releases/download/v#{version}/Egress-#{version}-arm64.dmg"
  name "Egress"
  desc "Network visualizer: VPNs, DNS, leaks, per-app traffic and where it goes"
  homepage "https://github.com/panelab/egress"

  livecheck do
    url "https://github.com/panelab/egress/releases/latest/download/appcast.xml"
    strategy :sparkle
  end

  # Egress updates itself (Egress > Check for Updates…).
  auto_updates true
  depends_on arch: :arm64
  depends_on macos: :sonoma

  app "Egress.app"

  # Egress isn't notarized yet, so Gatekeeper would refuse the first start.
  postflight_steps do
    run "/usr/bin/xattr", args: ["-dr", "com.apple.quarantine", "{{appdir}}/Egress.app"], must_succeed: false
  end

  zap trash: [
    "~/Library/Application Support/Egress",
    "~/Library/Caches/com.panelab.egress",
    "~/Library/HTTPStorages/com.panelab.egress",
    "~/Library/Preferences/com.egress.Egress.plist",
    "~/Library/Preferences/com.panelab.egress.plist",
    "~/Library/Saved Application State/com.panelab.egress.savedState",
  ]
end
EOF
cd "$W/tap"
if ! grep -q 'panelab/tap/egress' README.md; then
    cat >> README.md <<'EOF'

# Egress for Homebrew

```sh
brew tap panelab/tap
brew trust --cask panelab/tap/egress
brew install --cask panelab/tap/egress
```

Egress keeps itself up to date (Egress > Check for Updates…); `brew upgrade --cask --greedy egress` also works.
The cask is updated by `tools/release.sh` in [panelab/egress](https://github.com/panelab/egress).
EOF
fi
git add -A
git commit -q -m "egress $VERSION"
git push -q
echo "Released v$VERSION: https://github.com/$REPO/releases/tag/v$VERSION"
echo "brew tap panelab/tap && brew trust --cask panelab/tap/egress && brew install --cask panelab/tap/egress"
