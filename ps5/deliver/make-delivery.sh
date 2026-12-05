#!/usr/bin/env bash
# Bundle a built app folder with the FTP upload scripts into one zip.
# Usage: make-delivery.sh <APP_FOLDER (PPSAxxxxx)> <NAME> <OUT_DIR> [README]
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
app=$(cd "$1" && pwd); name=$2; out=$(mkdir -p "$3" && cd "$3" && pwd); readme=${4:-}
stage=$(mktemp -d); dir="$stage/$name"
mkdir -p "$dir"
cp -a "$app" "$dir/"
cp "$here/ps5_ftp_upload.py" "$here/upload-to-ps5.sh" "$dir/"
[[ -n $readme ]] && cp "$readme" "$dir/README.txt"
(cd "$dir" && find "$(basename "$app")" -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
(cd "$stage" && zip -qr "$out/$name.zip" "$name")
(cd "$out" && sha256sum "$name.zip" > "$name.zip.sha256")
rm -rf "$stage"
echo "$out/$name.zip"
