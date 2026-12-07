#!/usr/bin/env python3
# Upload a PS5 native folder app (e.g. PPSA99005/) to /data/homebrew/<TITLE> over FTP.
# Standard library only. Works on Linux, WSL, macOS and Windows (python3).
# Usage: python3 ps5_ftp_upload.py --host 192.168.x.x [--port 2121] [--dest /data/homebrew] [--dry-run] APP_FOLDER
import argparse, ftplib, hashlib, json, os, sys, posixpath

def walk(root):
    for base, dirs, files in os.walk(root):
        dirs.sort()
        for name in sorted(files):
            full = os.path.join(base, name)
            yield full, os.path.relpath(full, root).replace(os.sep, "/")

def ensure_dir(ftp, path):
    parts = [p for p in path.split("/") if p]
    cur = ""
    for p in parts:
        cur += "/" + p
        try:
            ftp.mkd(cur)
        except ftplib.error_perm:
            pass  # already exists (or not creatable; the upload will then fail loudly)

def remote_size(ftp, path):
    try:
        ftp.voidcmd("TYPE I")
        return ftp.size(path)
    except ftplib.all_errors:
        return None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("app_folder")
    ap.add_argument("--host", default=os.environ.get("PS5_HOST"))
    ap.add_argument("--port", type=int, default=int(os.environ.get("FTP_PORT", "2121")))
    ap.add_argument("--user", default=os.environ.get("PS5_FTP_USER", "anonymous"))
    ap.add_argument("--password", default=os.environ.get("PS5_FTP_PASSWORD", "anonymous"))
    ap.add_argument("--dest", default="/data/homebrew")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()

    src = os.path.abspath(a.app_folder.rstrip("/\\"))
    title = os.path.basename(src)
    if not os.path.isfile(os.path.join(src, "eboot.bin")):
        sys.exit(f"{src} has no eboot.bin: pass the PPSAxxxxx app folder")
    if not a.host:
        a.host = input("PS5 IP address: ").strip()
    target = posixpath.join(a.dest, title)
    files = list(walk(src))
    total = sum(os.path.getsize(f) for f, _ in files)
    print(f"{len(files)} files, {total/1e6:.1f} MB -> ftp://{a.host}:{a.port}{target}")
    if a.dry_run:
        for _, rel in files:
            print("  " + rel)
        return

    ftp = ftplib.FTP()
    ftp.connect(a.host, a.port, timeout=30)
    ftp.login(a.user, a.password)
    ftp.set_pasv(True)
    done = 0
    for full, rel in files:
        rpath = posixpath.join(target, rel)
        ensure_dir(ftp, posixpath.dirname(rpath))
        size = os.path.getsize(full)
        with open(full, "rb") as fh:
            ftp.storbinary(f"STOR {rpath}", fh, blocksize=1 << 20)
        got = remote_size(ftp, rpath)
        # a signed executable (eboot.bin, .prx): the PS5's FTP server can report its decrypted size, which is larger
        self_file = rel.lower().endswith((".bin", ".prx", ".sprx", ".self")) and got is not None and got > size
        status = "ok" if got in (None, size) else "ok (server reports its decrypted size)" if self_file \
            else f"SIZE MISMATCH (remote {got})"
        done += size
        print(f"  [{done*100//max(total,1):3d}%] {rel} {size} bytes {status}")
        if got not in (None, size) and not self_file:
            sys.exit("Upload failed: size mismatch. Close the app on the PS5 and retry.")
    ftp.quit()
    print(f"Done. Installed to {target}. Launch it from the PS5 home screen.")

if __name__ == "__main__":
    main()
