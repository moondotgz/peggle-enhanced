#!/usr/bin/env bash
# Copies a Switch build to the console over MTP (haze running in hbmenu) and reads back its log, so testing
# needs no trip through Hekate's USB mass storage. Uses KDE's kioclient (kio-extras' MTP support).
#
#   Switch/mtp.sh push [hello|peggle] [HD|iPhone]   # the .nro and managed .dll files (not Content), then clears the log
#   Switch/mtp.sh push-all [hello|peggle] [HD|iPhone] # everything in the build's sdcard folder (slow over MTP)
#   Switch/mtp.sh log [file]                         # sd:/mono/log.txt to Switch/out/logs (or the given file)
#
# MTP can't overwrite a file, so each one is removed first. Every pushed file is read back and compared.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SD="${SWITCH_MTP_SD:-mtp:/Nintendo Switch/SD Card}"
KIO=(kioclient --noninteractive)

name_for() {
    case "${1:-peggle}" in
        hello) echo HelloSwitch ;;
        peggle)
            case "${2:-HD}" in
                HD) echo PeggleHD ;;
                iPhone) echo Peggle ;;
                *) echo "edition must be HD or iPhone" >&2; exit 1 ;;
            esac
            ;;
        *) echo "unknown build $1 (hello or peggle)" >&2; exit 1 ;;
    esac
}

put() { # $1 = local file, $2 = path on the SD card
    "${KIO[@]}" remove "$SD/$2" 2>/dev/null || true
    "${KIO[@]}" cp "$1" "$SD/$2"
    local check
    check="$(mktemp)"
    "${KIO[@]}" --overwrite cp "$SD/$2" "$check"
    if cmp -s "$1" "$check"; then
        echo "ok    $2"
    else
        echo "DIFFERS $2" >&2
        rm -f "$check"
        exit 1
    fi
    rm -f "$check"
}

clear_log() {
    "${KIO[@]}" remove "$SD/mono/log.txt" 2>/dev/null && echo "cleared sd:/mono/log.txt" || true
}

case "${1:-}" in
    push)
        NAME="$(name_for "${2:-peggle}" "${3:-HD}")"
        SRC="$HERE/out/$NAME/sdcard/switch/$NAME"
        [ -d "$SRC" ] || { echo "no build in $SRC (run Switch/build.sh first)" >&2; exit 1; }
        for f in "$SRC"/*.nro "$SRC"/*.dll; do
            put "$f" "switch/$NAME/$(basename "$f")"
        done
        clear_log
        ;;
    push-all)
        NAME="$(name_for "${2:-peggle}" "${3:-HD}")"
        ROOT="$HERE/out/$NAME/sdcard"
        [ -d "$ROOT" ] || { echo "no build in $ROOT (run Switch/build.sh first)" >&2; exit 1; }
        (cd "$ROOT" && find . -type d | sed 's|^\./||' | grep -v '^\.$') | while read -r d; do
            "${KIO[@]}" mkdir "$SD/$d" 2>/dev/null || true
        done
        (cd "$ROOT" && find . -type f | sed 's|^\./||') | while read -r f; do
            put "$ROOT/$f" "$f"
        done
        clear_log
        ;;
    log)
        mkdir -p "$HERE/out/logs"
        OUT="${2:-$HERE/out/logs/log-$(date +%Y%m%d-%H%M%S).txt}"
        OUT="$(realpath -m "$OUT")" # kioclient would read a relative path as a URL
        "${KIO[@]}" --overwrite cp "$SD/mono/log.txt" "$OUT"
        echo "$OUT"
        ;;
    *)
        sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
        exit 1
        ;;
esac
