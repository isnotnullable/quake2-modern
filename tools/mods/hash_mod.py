#!/usr/bin/env python3
"""Check a mod download for the installer's list (mods/modlist.txt).

Downloads the file (and its backup mirror, which must be the same bytes),
prints its size and SHA-256, and lists what is inside a zip, so the `root`
(the folder in the archive that is the mod's game folder) can be picked.
Prints the `file { }` block for the mod's entry; with --add <id> it is also
written into mods/modlist.txt, at the end of that mod's entry.

    py tools\\mods\\hash_mod.py <url> [<mirror-url>] [--add <mod id>]
"""
import hashlib
import io
import os
import re
import sys
import urllib.request
import zipfile

MODLIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "mods", "modlist.txt")


def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "quake2-modern"})
    return urllib.request.urlopen(req, timeout=120).read()


def add_to_modlist(mod_id, block):
    with open(MODLIST, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"^mod\s+" + re.escape(mod_id) + r"\s*\n\{", text, re.M)
    if not m:
        sys.exit(f"no mod '{mod_id}' in {MODLIST}")
    # the entry's closing brace: the first line that is just "}" after it
    end = re.compile(r"^\}\s*$", re.M).search(text, m.end())
    text = text[:end.start()] + block + "\n" + text[end.start():]
    with open(MODLIST, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(f"added to {os.path.normpath(MODLIST)} under '{mod_id}'")


def main():
    args = sys.argv[1:]
    mod_id = ""
    if "--add" in args:
        i = args.index("--add")
        if i + 1 >= len(args):
            sys.exit(__doc__)
        mod_id = args[i + 1]
        del args[i:i + 2]
    if not args:
        sys.exit(__doc__)
    url = args[0]
    mirror = args[1] if len(args) > 1 else ""

    data = fetch(url)
    sha = hashlib.sha256(data).hexdigest()
    if mirror:
        mdata = fetch(mirror)
        if hashlib.sha256(mdata).hexdigest() != sha:
            sys.exit(f"the mirror's file is different ({len(mdata)} bytes, the original "
                     f"{len(data)}): pick another mirror copy")
        print("mirror: same file")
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
    lines = ["\tfile", "\t{", f'\t\turl "{url}"']
    if mirror:
        lines.append(f'\t\tmirror "{mirror}"')
    lines += [f"\t\tsha256 {sha}", f"\t\tsize {len(data)}", f"\t\ttype {'zip' if is_zip else 'file'}"]
    if is_zip:
        lines.append(f'\t\troot "{root}"\t// check: the folder that holds the game library')
    else:
        lines.append('\t\tdest ""\t// its name in the game folder')
    lines.append("\t}")
    block = "\n".join(lines)
    print()
    print(block)
    if mod_id:
        add_to_modlist(mod_id, block)


if __name__ == "__main__":
    main()
