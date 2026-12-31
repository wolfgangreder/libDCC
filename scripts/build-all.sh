#!/bin/sh
# Builds every device (or those given) in parallel and checks the size of the
# bootloader libraries. Logs: build/<device>.log
#   scripts/build-all.sh [-DOPTION=... ...] [device ...]
cd "$(dirname "$0")/.." || exit 1

BOOT_FLASH_MAX=1024     # library part in the bootloader example
BOOT_RAM_MAX=64

options=
devices=
for arg; do
    case $arg in
    -D*) options="$options $arg" ;;
    *)   devices="$devices $arg" ;;
    esac
done
[ -n "$devices" ] || devices=$(sed -n 's/.*"AVR_MCU": "\(.*\)",/\1/p' CMakePresets.json)

mkdir -p build
for d in $devices; do
    rm -f "build/$d/CMakeCache.txt"     # forget the options of the last run
    # shellcheck disable=SC2086
    { cmake --preset "$d" $options && cmake --build --preset "$d" --clean-first -j 2 &&
      touch "build/$d.ok"; } > "build/$d.log" 2>&1 &
done
wait

failed=0
for d in $devices; do
    if [ ! -f "build/$d.ok" ]; then
        echo "$d: BUILD FAILED"
        grep -m 5 -E "error|undefined" "build/$d.log"
        failed=1
        continue
    fi
    rm "build/$d.ok"
    if grep -q "warning:" "build/$d.log"; then
        echo "$d: warnings"
        grep -m 5 "warning:" "build/$d.log"
        failed=1
    fi
    python3 scripts/size-report.py "$d" "$BOOT_FLASH_MAX" "$BOOT_RAM_MAX" || failed=1
done
exit $failed
