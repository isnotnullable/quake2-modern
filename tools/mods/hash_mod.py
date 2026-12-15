#!/usr/bin/env python3
"""Check a mod download for the installer's list (mods/modlist.txt).

Downloads the file, prints its size and SHA-256, and lists what is inside a
zip, so the `root` (the folder in the archive that is the mod's game
folder) can be picked. Paste the printed `file { }` block into the mod's
entry once the archive has been looked at.

    py tools\\mods\\hash_mod.py https://example.org/mod.zip [mirror-url]
"""
import hashlib
import io
import sys
import urllib.request
import zipfile


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    url = sys.argv[1]
    mirror = sys.argv[2] if len(sys.argv) > 2 else ""
    req = urllib.request.Request(url, headers={"User-Agent": "quake2-modern"})
    data = urllib.request.urlopen(req, timeout=60).read()
    sha = hashlib.sha256(data).hexdigest()
    is_zip = zipfile.is_zipfile(io.BytesIO(data))
    root = ""
    if is_zip:
        names = zipfile.ZipFile(io.BytesIO(data)).namelist()
        print("archive contents:")
        for n in names[:200]:
            print("   ", n)
        libs = [n for n in names if n.lower().endswith(("gamex86.dll", "game.dll", "game.so", "gamei386.so"))]
        if libs:
            root = libs[0].rsplit("/", 1)[0] + "/" if "/" in libs[0] else ""
    print()
    print("\tfile")
    print("\t{")
    print(f'\t\turl "{url}"')
    if mirror:
        print(f'\t\tmirror "{mirror}"')
    print(f"\t\tsha256 {sha}")
    print(f"\t\tsize {len(data)}")
    print(f"\t\ttype {'zip' if is_zip else 'file'}")
    if is_zip:
        print(f'\t\troot "{root}"    // check: the folder that holds the game library')
    else:
        print('\t\tdest ""    // its name in the game folder')
    print("\t}")


if __name__ == "__main__":
    main()
