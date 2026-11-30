#!/bin/bash
# Printer maintenance for the G3910.
#   ./scripts/maintenance.sh nozzle [queue]       노즐 체크 패턴 인쇄 (A4 일반 용지 1장)
#   ./scripts/maintenance.sh clean [queue]        헤드 클리닝 (전체)
#   ./scripts/maintenance.sh clean-black [queue]  헤드 클리닝 (검정)
#   ./scripts/maintenance.sh clean-color [queue]  헤드 클리닝 (컬러)
#   ./scripts/maintenance.sh deepclean [queue]    딥 클리닝 (전체, 잉크 소모 큼)
set -euo pipefail

OP="${1:-}"
QUEUE="${2:-Canon_G3910}"

case "$OP" in
    nozzle)      CMD="PrintSelfTestPage" ;;
    clean)       CMD="Clean all" ;;
    clean-black) CMD="com.canon.clean-black" ;;
    clean-color) CMD="com.canon.clean-color" ;;
    deepclean)   CMD="com.canon.deepclean" ;;
    *) sed -n '2,7p' "$0"; exit 1 ;;
esac

TMP="$(mktemp -t g3910cmd)"
trap 'rm -f "$TMP"' EXIT
printf '#CUPS-COMMAND\n%s\n' "$CMD" > "$TMP"
# CUPS recognises the #CUPS-COMMAND header and routes the file to
# cmdtocanonijg3910 instead of the raster path.
lp -d "$QUEUE" -t "$CMD" "$TMP"
