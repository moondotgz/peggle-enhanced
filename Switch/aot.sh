#!/usr/bin/env bash
# Compiles managed assemblies to native AArch64 code with mono-nx's AOT cross compiler, for an .nro built with
# AOT_DIR (see native/Makefile and source/main.c). Called by build.sh for the *-aot targets.
#
#   Switch/aot.sh <managed dir> <output dir>
#
# The runtime runs in MONO_AOT_MODE_INTERP: methods compiled here run natively, everything else (assemblies not
# listed, and generic instantiations the compiler couldn't foresee) falls back to the interpreter. Mono only
# uses an AOT image for the exact assembly it was compiled from, so the game's .dll files on the SD card must
# come from the same build, and the framework ones are compiled from the toolchain's copies, which are the
# same files as sd_files.zip puts in sd:/mono.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
MANAGED="$(realpath "$1")"
OUT="$(realpath -m "$2")"
TOOLCHAIN="${PEGGLE_SWITCH_TOOLCHAIN:-$(dirname "$(dirname "$HERE")")/peggle-switch-toolchain}"
MONO_NX="$(realpath "$TOOLCHAIN/mono-nx")"
IMAGE="${DEVKITPRO_IMAGE:-devkitpro/devkita64:20260219}"
JOBS="${AOT_JOBS:-$(nproc)}"

# The game's own assemblies, from the managed build.
GAME_ASSEMBLIES=(PeggleHD.dll Peggle.dll PeggleGame.dll SexyFramework.dll MonoGame.Framework.dll NVorbis.dll)
# Framework assemblies with code the game runs every frame. The others stay interpreted: networking (the update
# check), facades with only type forwards, and the ones mostly used while loading (System.Private.Xml,
# System.Text.RegularExpressions, System.Collections.Concurrent, System.Memory: 44 MB of code together).
# AArch64 branches reach +-128 MB, and mono's AOT tables branch to their methods, so all the AOT code together
# has to stay well under that: these come to about 95 MB, the rest of the .nro to about 16 MB.
FRAMEWORK_ASSEMBLIES=(
    System.Private.CoreLib.dll
    System.Collections.dll
    System.Linq.dll
)

mkdir -p "$OUT/input"
for a in "${GAME_ASSEMBLIES[@]}"; do
    [ -f "$MANAGED/$a" ] && cp "$MANAGED/$a" "$OUT/input/"
done
RT="$MONO_NX/dotnet_runtime/artifacts/bin"
for a in "${FRAMEWORK_ASSEMBLIES[@]}"; do
    if [ -f "$RT/mono/libnx.arm64.Debug/$a" ]; then
        cp "$RT/mono/libnx.arm64.Debug/$a" "$OUT/input/"
    else
        cp "$RT/runtime/net9.0-libnx-Debug-arm64/$a" "$OUT/input/"
    fi
done

# Mono hands out trampolines (small stubs for calls it resolves at run time) only from CoreLib's image, and a
# static AOT image has a fixed number of each kind. The defaults (4096 of the main kind) run out once the game
# is playing ("Ran out of trampolines of type 0"), so CoreLib gets much bigger pools. They cost a few MB.
CORELIB_TRAMPOLINES="ntrampolines=65536,nrgctx-trampolines=16384,nimt-trampolines=2048,ngsharedvt-trampolines=8192"
CORELIB_TRAMPOLINES="$CORELIB_TRAMPOLINES,nftnptr-arg-trampolines=16384,nunbox-arbitrary-trampolines=2048"
CORELIB_TRAMPOLINES="$CORELIB_TRAMPOLINES,nrgctx-fetch-trampolines=1024"

echo "== AOT compiling $(ls "$OUT/input" | wc -l) assemblies ($JOBS at a time)"
docker run --rm -u "$(id -u):$(id -g)" \
    -v "$OUT:/aot" -v "$MONO_NX:/mono-nx:ro" -w /aot/input \
    -e PATH=/opt/devkitpro/devkitA64/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    -e JOBS="$JOBS" \
    -e CORELIB_TRAMPOLINES="$CORELIB_TRAMPOLINES" \
    "$IMAGE" sh -c '
        R=/mono-nx/dotnet_runtime/artifacts/bin
        AOT=$R/mono/linux.x64.Debug/cross/linux-x64/libnx-arm64/mono-aot-cross
        ls *.dll | xargs -P "$JOBS" -I{} sh -c "
            EXTRA=; [ {} = System.Private.CoreLib.dll ] && EXTRA=,$CORELIB_TRAMPOLINES
            $AOT --path=/aot/input --path=$R/mono/libnx.arm64.Debug --path=$R/runtime/net9.0-libnx-Debug-arm64 \
                --aot=full,interp,static,direct-icalls,tool-prefix=aarch64-none-elf-,outfile=/aot/{}.o\$EXTRA {} \
                > /aot/{}.log 2>&1 || { echo \"FAILED {} (see {}.log)\"; exit 255; }
            echo \"  compiled {}\"
        "
    '

# Each compiled assembly registers its module with mono_aot_register_module (source/main.c).
grep -h "Linking symbol:" "$OUT"/*.log | sed "s/Linking symbol: '\([^']*\)'\./STATIC_MONO_SYM(\1);/" > "$OUT/mono_symbols.h"
echo "== $(wc -l < "$OUT/mono_symbols.h") AOT modules, $(du -ch "$OUT"/*.o | tail -1 | cut -f1) of objects"
