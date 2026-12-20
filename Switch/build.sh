#!/usr/bin/env bash
# Builds a Switch homebrew SD card folder for one of the MonoGame projects in this repo.
#
#   Switch/build.sh hello              # Switch/HelloSwitch bring-up test
#   Switch/build.sh peggle [HD|iPhone] # the game (default edition HD)
#   Switch/build.sh peggle-aot [HD|iPhone] # the game with its hot assemblies AOT-compiled (much faster, see aot.sh)
#
# Needs: the .NET SDK, Docker, and a mono-nx toolchain folder (MONO_NX) holding
#   mono-nx/      a clone of https://github.com/exelix11/mono-nx with mono-nx-sdk-linux-x64.zip unpacked in it
#   sd_files.zip  from the same mono-nx release (the runtime that goes on the SD card)
# The output is Switch/out/<name>/sdcard: copy its contents to the root of the SD card.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
TOOLCHAIN="${PEGGLE_SWITCH_TOOLCHAIN:-$(dirname "$REPO")/peggle-switch-toolchain}"
MONO_NX="$TOOLCHAIN/mono-nx"
SD_FILES_ZIP="${SD_FILES_ZIP:-$TOOLCHAIN/sdk-dl/sd_files.zip}"
IMAGE="${DEVKITPRO_IMAGE:-devkitpro/devkita64:20260219}"

BUILD_ARGS=()
COPY_CONTENT=0
AOT=0
case "${1:-hello}" in
    hello)
        NAME=HelloSwitch
        PROJECT="$HERE/HelloSwitch/HelloSwitch.csproj"
        ;;
    peggle|peggle-aot)
        [ "$1" = peggle-aot ] && AOT=1
        EDITION="${2:-HD}"
        case "$EDITION" in
            HD) NAME=PeggleHD ;;
            iPhone) NAME=Peggle ;;
            *) echo "edition must be HD or iPhone" >&2; exit 1 ;;
        esac
        PROJECT="$HERE/PeggleSwitch/PeggleSwitch.csproj"
        BUILD_ARGS=(-p:PeggleSwitch=true "-p:PeggleEdition=$EDITION")
        COPY_CONTENT=1
        ;;
    *)
        echo "usage: $0 hello | peggle [HD|iPhone] | peggle-aot [HD|iPhone]" >&2
        exit 1
        ;;
esac

for f in "$MONO_NX/dotnet_runtime/artifacts" "$MONO_NX/icu/libnx" "$SD_FILES_ZIP"; do
    [ -e "$f" ] || { echo "missing $f (set PEGGLE_SWITCH_TOOLCHAIN, see the top of this script)" >&2; exit 1; }
done

OUT="$HERE/out/$NAME"
MANAGED="$OUT/managed"
SD="$OUT/sdcard"
rm -rf "$OUT"
mkdir -p "$MANAGED" "$SD/switch/$NAME"

echo "== Building managed code"
dotnet build "$PROJECT" -c Release -o "$MANAGED" -v quiet -nologo "${BUILD_ARGS[@]}"

AOT_ARGS=()
if [ "$AOT" = 1 ]; then
    "$HERE/aot.sh" "$MANAGED" "$OUT/aot"
    AOT_ARGS=(-v "$OUT/aot:/aot:ro")
fi

echo "== Building $NAME.nro"
docker run --rm -u "$(id -u):$(id -g)" \
    -v "$HERE/native:/native" -v "$MONO_NX:/mono-nx:ro" "${AOT_ARGS[@]}" -w /native "$IMAGE" \
    make MONO_NX=/mono-nx TARGET="$NAME" LAUNCH_ASSEMBLY="$NAME.dll" APP_TITLE="$NAME" \
        AOT_DIR="$([ "$AOT" = 1 ] && echo /aot)"

echo "== Assembling SD card folder"
cp "$HERE/native/out/$NAME/$NAME.nro" "$SD/switch/$NAME/"
# Managed assemblies only: the native SDL/OpenAL builds under runtimes/ are for desktop.
cp "$MANAGED"/*.dll "$SD/switch/$NAME/"
if [ "$COPY_CONTENT" = 1 ]; then
    cp -r "$MANAGED/Content" "$SD/switch/$NAME/"
fi
unzip -q -o "$SD_FILES_ZIP" 'mono/*' -d "$SD"
rm -f "$SD"/mono/*.dll "$SD"/mono/*.exe "$SD"/mono/*.nro   # mono-nx's demo programs
cp "$HERE/config.ini" "$SD/mono/config.ini"

echo
echo "Done: copy everything inside $SD to the root of the SD card."
du -sh "$SD"
