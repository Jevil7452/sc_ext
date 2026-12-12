#!/usr/bin/env python3
# fix_library_art.py - restore missing library capsule/logo/header/hero art on the
# frozen July-2023 Steam client.
#
# Why: this client reads only the old appinfo "library_assets" section (no hash) and
# builds the legacy hashless CDN URL, which 404s for newer titles. The real art lives
# at the modern hashed path, and the per-asset hash is already in the client's own
# appinfo under "library_assets_full". This tool reads that, downloads each asset from
#   https://shared.steamstatic.com/store_item_assets/steam/apps/<appid>/<hash>/<file>
# and writes it into appcache/librarycache/ under the flat name this client expects.
#
# Usage:
#   python fix_library_art.py "C:\path\to\steam1"        # your Steam root
#   python fix_library_art.py "C:\path\to\steam1" --all  # every app in appinfo, not just your library
#   python fix_library_art.py "C:\path\to\steam1" --force # re-download even if the file exists
#   python fix_library_art.py "C:\path\to\steam1" --dry-run
#
import os, sys, struct, urllib.request, urllib.error

CDN = "https://shared.steamstatic.com/store_item_assets/steam/apps"

# appinfo library_assets_full asset name  ->  this client's flat cache basename
ASSET_MAP = {
    "library_capsule": "library_600x900.jpg",   # grid / sidebar portrait
    "library_hero":    "library_hero.jpg",       # detail-page background
    "library_logo":    "logo.png",               # detail-page overlaid logo
    # library_header intentionally omitted: this client's "<appid>_header.jpg"
    # cache slot is the store header (different image), not the library header.
}

# ---- binary appinfo.vdf parser (format 0x07564428, v28) ----------------------
def parse_appinfo(path):
    data = open(path, "rb").read()
    magic, _universe = struct.unpack_from("<II", data, 0)
    if magic not in (0x07564427, 0x07564428, 0x07564429):
        raise SystemExit("unexpected appinfo magic %#x" % magic)
    # header size per app: infoState,lastUpdated(4+4) token(8) sha1(20) change(4)
    hdr = 4 + 4 + 8 + 20 + 4
    if magic >= 0x07564428:
        hdr += 20          # binary-vdf sha1 added in v28
    if magic >= 0x07564429:
        raise SystemExit("v29 appinfo (string table) not supported by this build")
    off = 8
    apps = {}
    n = len(data)
    def cstr(p):
        e = data.find(b"\0", p); return data[p:e].decode("latin1", "replace"), e + 1
    def parse_kv(p, out, path):
        while True:
            t = data[p]; p += 1
            if t == 0x08:
                return p
            name, p = cstr(p)
            if t == 0x00:
                p = parse_kv(p, out, path + [name])
            elif t == 0x01:
                val, p = cstr(p); out["/".join(path + [name])] = val
            elif t == 0x02:
                p += 4
            elif t == 0x07 or t == 0x0A:
                p += 8
            else:
                raise ValueError("bad kv type %#x" % t)
    while off + 8 <= n:
        appid, size = struct.unpack_from("<II", data, off)
        if appid == 0:
            break
        body = off + 8
        kvstart = body + hdr
        try:
            flat = {}
            parse_kv(kvstart, flat, [])
            apps[appid] = flat
        except Exception:
            pass
        off = body + size
    return apps

# ---- main -------------------------------------------------------------------
def main():
    args = [a for a in sys.argv[1:]]
    do_all   = "--all"     in args; args = [a for a in args if a != "--all"]
    force    = "--force"   in args; args = [a for a in args if a != "--force"]
    dry      = "--dry-run" in args; args = [a for a in args if a != "--dry-run"]
    if not args:
        raise SystemExit("usage: python fix_library_art.py <steam_root> [--all] [--force] [--dry-run]")
    root = args[0]
    appinfo = os.path.join(root, "appcache", "appinfo.vdf")
    cache   = os.path.join(root, "appcache", "librarycache")
    if not os.path.isfile(appinfo):
        raise SystemExit("appinfo.vdf not found at " + appinfo)
    os.makedirs(cache, exist_ok=True)

    apps = parse_appinfo(appinfo)
    print("parsed %d apps from appinfo" % len(apps))

    # scope: by default only apps already in your library (an appmanifest exists, or a
    # librarycache file is already present); --all does every app in appinfo.
    manifest_dir = os.path.join(root, "steamapps")
    installed = set()
    if os.path.isdir(manifest_dir):
        for f in os.listdir(manifest_dir):
            if f.startswith("appmanifest_") and f.endswith(".acf"):
                try: installed.add(int(f[len("appmanifest_"):-4]))
                except: pass
    have_cachefile = set()
    for f in os.listdir(cache):
        p = f.split("_", 1)[0]
        if p.isdigit(): have_cachefile.add(int(p))

    def pick(flat, asset):
        # prefer english, else any language present under <asset>/image/
        pref = "appinfo/common/library_assets_full/%s/image/english" % asset
        if pref in flat:
            return flat[pref]
        prefix = "appinfo/common/library_assets_full/%s/image/" % asset
        for k, v in flat.items():
            if k.startswith(prefix):
                return v
        return None

    headers = {"User-Agent": "Steam"}
    fetched = skipped = failed = planned = 0
    for appid in sorted(apps):
        flat = apps[appid]
        if not do_all and appid not in installed and appid not in have_cachefile:
            continue
        for asset, cachebase in ASSET_MAP.items():
            rel = pick(flat, asset)
            if not rel:
                continue
            dest = os.path.join(cache, "%d_%s" % (appid, cachebase))
            if os.path.exists(dest) and not force:
                skipped += 1
                continue
            url = "%s/%d/%s" % (CDN, appid, rel)
            if dry:
                print("  WOULD GET %-10d %-16s <- %s" % (appid, cachebase, url))
                planned += 1
                continue
            try:
                req = urllib.request.Request(url, headers=headers)
                with urllib.request.urlopen(req, timeout=30) as r:
                    blob = r.read()
                with open(dest, "wb") as f:
                    f.write(blob)
                print("  got %-10d %-18s (%d KB)" % (appid, cachebase, len(blob) // 1024))
                fetched += 1
            except urllib.error.HTTPError as e:
                print("  MISS %-10d %-18s HTTP %s" % (appid, cachebase, e.code))
                failed += 1
            except Exception as e:
                print("  ERR  %-10d %-18s %s" % (appid, cachebase, e))
                failed += 1

    if dry:
        print("\ndry run: %d assets would be downloaded" % planned)
    else:
        print("\ndone: %d fetched, %d already present, %d failed/missing" % (fetched, skipped, failed))
        print("Restart Steam (or refresh the library) to see the new art.")

if __name__ == "__main__":
    main()
