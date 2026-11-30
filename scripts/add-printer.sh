#!/bin/bash
# Adds a print queue for the G3910.
#   ./scripts/add-printer.sh <printer-ip> [queue-name]     Wi-Fi / LAN (raw port 9100)
#   ./scripts/add-printer.sh usb [queue-name]              USB cable
set -euo pipefail

PPD="/Library/Printers/PPDs/Contents/Resources/canon-g3910-mac.ppd"
TARGET="${1:-}"
QUEUE="${2:-Canon_G3910}"

[[ -n "$TARGET" ]] || { sed -n '2,4p' "$0"; exit 1; }
[[ -f "$PPD" ]] || { echo "드라이버가 설치되어 있지 않습니다. 먼저 scripts/install.sh 를 실행하세요." >&2; exit 1; }

if [[ "$TARGET" == "usb" ]]; then
    URI="$(lpinfo --include-schemes usb -v 2>/dev/null | awk '/[Cc]anon/ {print $2; exit}')"
    [[ -n "$URI" ]] || { echo "USB로 연결된 캐논 프린터를 찾지 못했습니다. 전원과 케이블을 확인하세요." >&2; exit 1; }
else
    # The printer speaks no IPP: it must be reached over raw TCP (JetDirect).
    if ! nc -z -G 3 "$TARGET" 9100 2>/dev/null; then
        echo "경고: $TARGET:9100 에 연결되지 않습니다. IP와 Wi-Fi 연결을 확인하세요 (그래도 큐는 만듭니다)." >&2
    fi
    URI="socket://$TARGET:9100"
fi

echo "==> 큐 '$QUEUE' 추가: $URI"
sudo lpadmin -p "$QUEUE" -E -v "$URI" -P "$PPD" \
     -D "Canon G3910" -L "$(scutil --get ComputerName 2>/dev/null || echo Mac)" \
     -o printer-is-shared=false -o PageSize=A4 -o MediaType=plain 2>&1 \
     | grep -v -i 'deprecated' || true
lpstat -p "$QUEUE"
echo
echo "테스트 인쇄:  lp -d $QUEUE 문서.pdf"
echo "노즐 체크:    $(dirname "$0")/maintenance.sh nozzle $QUEUE"
