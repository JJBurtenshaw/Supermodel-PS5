#!/usr/bin/env bash
# Upload this build to your PS5 over FTP.
# Usage: ./upload-to-ps5.sh <PS5_IP> [port]     (or set PS5_HOST / FTP_PORT)
# Enable the FTP server on the PS5 first (default port 2121) and close the app if it is running.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
host=${1:-${PS5_HOST:-}}
port=${2:-${FTP_PORT:-2121}}
app=$(find "$here" -mindepth 1 -maxdepth 1 -type d -name 'PPSA*' | head -1)
[[ -n $app ]] || { echo "No PPSA* app folder next to this script." >&2; exit 2; }
if [[ -f $here/SHA256SUMS ]]; then (cd "$here" && sha256sum --quiet -c SHA256SUMS) && echo "Checksums OK"; fi
exec python3 "$here/ps5_ftp_upload.py" ${host:+--host "$host"} --port "$port" "$app"
