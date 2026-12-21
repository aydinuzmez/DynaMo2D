#!/bin/bash
# Build an unsigned DMG for macOS distribution (Blender model).
# Usage: ./scripts/build_dmg.sh [version]
set -euo pipefail

VERSION="${1:-1.0.0}"
APP="build/mac-arm64-editor-release/editor/foundation_editor.app"
DMG_NAME="DynaMo-${VERSION}.dmg"
STAGING="/tmp/dynamo-dmg-staging"

if [ ! -d "$APP" ]; then
    echo "Error: App not found at $APP. Build first."
    exit 1
fi

rm -rf "$STAGING"
mkdir -p "$STAGING"
cp -R "$APP" "$STAGING/DynaMo.app"
# Ad-hoc sign to reduce Gatekeeper severity (no Apple Developer account)
codesign --force --deep --sign - "$STAGING/DynaMo.app" 2>/dev/null || true
# Remove quarantine attributes
xattr -cr "$STAGING/DynaMo.app"
ln -s /Applications "$STAGING/Applications"

# Create DMG
hdiutil create -volname "DynaMo ${VERSION}" \
    -srcfolder "$STAGING" \
    -ov -format UDZO \
    "$DMG_NAME"
# Remove quarantine attribute from DMG
xattr -d com.apple.quarantine "$DMG_NAME" 2>/dev/null || true

# Generate checksum
shasum -a 256 "$DMG_NAME" > "${DMG_NAME}.sha256"

echo "Created: $DMG_NAME"
echo "Checksum: $(cat ${DMG_NAME}.sha256)"
