#!/bin/bash
# Removes the driver and any queue that uses it.
set -euo pipefail

PPD="/Library/Printers/PPDs/Contents/Resources/canon-g3910-mac.ppd"

for q in $(lpstat -p 2>/dev/null | awk '{print $2}'); do
    if sudo grep -q 'rastertocanonijg3910' "/etc/cups/ppd/$q.ppd" 2>/dev/null; then
        echo "큐 삭제: $q"
        sudo lpadmin -x "$q"
    fi
done
sudo rm -rf /Library/Printers/Canon/G3910
sudo rm -f "$PPD"
echo "제거 완료."
