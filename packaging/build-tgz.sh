#!/bin/bash
#
# Build a Slackware .tgz package for cRSID.
#
# Slackware's package format is a plain tar.gz with a specific layout:
# the file tree mirrors the install prefix, plus an install/slack-desc
# metadata file. installpkg understands it directly.
#
# Usage: build-tgz.sh <version> <output-path>
set -euo pipefail

VERSION="${1:?usage: $0 <version> <output-path>}"
OUT="${2:?usage: $0 <version> <output-path>}"

# Resolve OUT to absolute before we cd into the stage dir.
mkdir -p "$(dirname "$OUT")"
OUT="$(cd "$(dirname "$OUT")" && pwd)/$(basename "$OUT")"

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

# CRITICAL: mktemp -d returns mode 0700. installpkg's tar -xpzf applies
# directory modes from the archive. A `./` entry with mode 0700 would
# lock out non-root users. Force 0755 and list explicit paths in tar.
chmod 0755 "$STAGE"

# Layout the install tree.
install -D -m 0755 crsid         "$STAGE/usr/local/bin/crsid"
install -D -m 0755 crsid_cli     "$STAGE/usr/local/bin/crsid_cli"
install -D -m 0644 resources/cRSID-icon.png "$STAGE/usr/share/pixmaps/crsid.png"

# Patch the .desktop file to use our install paths
mkdir -p "$STAGE/usr/share/applications"
sed -e 's|/usr/bin/crsid.sh|/usr/local/bin/crsid|' \
    -e 's|/usr/share/icons/cRSID-icon.png|/usr/share/pixmaps/crsid.png|' \
    resources/cRSID.desktop > "$STAGE/usr/share/applications/crsid.desktop"
chmod 0644 "$STAGE/usr/share/applications/crsid.desktop"

# Install libraries if they exist
if [ -f libcRSID/libcRSID.so ]; then
    install -D -m 0755 libcRSID/libcRSID.so "$STAGE/usr/local/lib/libcRSID.so"
fi
if [ -f libcRSID/libcRSID.a ]; then
    install -D -m 0644 libcRSID/libcRSID.a  "$STAGE/usr/local/lib/libcRSID.a"
fi
if [ -f libcRSID/libcRSID.h ]; then
    install -D -m 0644 libcRSID/libcRSID.h  "$STAGE/usr/local/include/libcRSID.h"
fi

# slack-desc
mkdir -p "$STAGE/install"
cat > "$STAGE/install/slack-desc" <<EOF
       |-----handy-ruler------------------------------------------------------|
crsid: crsid (cRSID SID music player)
crsid:
crsid: A lightweight, integer-only C64 SID chip emulator and player.
crsid: Emulates the 6510 CPU, SID (6581/8580), CIA, and VIC chips for
crsid: accurate playback of SID music files. Supports up to 4 SID chips,
crsid: stereo output, and sinc-based resampling.
crsid:
crsid: By Hermit (Mihaly Horvath). License: WTFPL.
crsid:
crsid: Version: ${VERSION}
crsid:
EOF

( cd "$STAGE" && tar --owner=root --group=root -czpf "$OUT" ./usr ./install )

echo "wrote $OUT ($(du -h "$OUT" | cut -f1))"
