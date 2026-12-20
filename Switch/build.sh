#!/usr/bin/env bash
# Builds a Switch homebrew SD card folder for one of the MonoGame projects in this repo.
#
#   Switch/build.sh hello      # Switch/HelloSwitch bring-up test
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

case "${1:-hello}" in
    hello)
        NAME=HelloSwitch
        PROJECT="$HERE/HelloSwitch/HelloSwitch.csproj"
        ;;
    *)
        echo "usage: $0 hello" >&2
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
dotnet build "$PROJECT" -c Release -o "$MANAGED" -v quiet -nologo

echo "== Building $NAME.nro"
docker run --rm -u "$(id -u):$(id -g)" \
    -v "$HERE/native:/native" -v "$MONO_NX:/mono-nx:ro" -w /native "$IMAGE" \
    make MONO_NX=/mono-nx TARGET="$NAME" LAUNCH_ASSEMBLY="$NAME.dll" APP_TITLE="$NAME"

echo "== Assembling SD card folder"
cp "$HERE/native/out/$NAME/$NAME.nro" "$SD/switch/$NAME/"
# Managed assemblies only: the native SDL/OpenAL builds under runtimes/ are for desktop.
cp "$MANAGED"/*.dll "$SD/switch/$NAME/"
unzip -q -o "$SD_FILES_ZIP" 'mono/*' -d "$SD"
rm -f "$SD"/mono/*.dll "$SD"/mono/*.exe "$SD"/mono/*.nro   # mono-nx's demo programs
cp "$HERE/config.ini" "$SD/mono/config.ini"

echo
echo "Done: copy everything inside $SD to the root of the SD card."
du -sh "$SD"
