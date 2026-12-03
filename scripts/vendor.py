#!/usr/bin/env python3

import io
import json
import pathlib
import tarfile
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1]
COMMIT = "825866dbb810379722f173772447ac9914af2e9e"
URL = f"https://codeload.github.com/fastfetch-cli/fastfetch/tar.gz/{COMMIT}"

def refresh():
    data = urllib.request.urlopen(URL, timeout=60).read()
    dest = ROOT / "third_party/fastfetch"
    dest.mkdir(parents=True, exist_ok=True)
    files = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for member in archive.getmembers():
            path = pathlib.PurePosixPath(member.name)
            relative = pathlib.PurePosixPath(*path.parts[1:])
            name = str(relative)
            if member.isfile() and (name == "LICENSE" or
                    (name.startswith("src/logo/ascii/") and path.suffix in (".txt", ".inc"))):
                files[name] = archive.extractfile(member).read().decode()
    (dest / "LICENSE").write_text(files.pop("LICENSE"))
    (dest / "logos.json").write_text(json.dumps(files, ensure_ascii=False, indent=2) + "\n")
    (dest / "SOURCE").write_text(f"{URL}\ncommit {COMMIT}\n")
    print(f"Vendored {len(files)} logo inputs from Fastfetch {COMMIT}")

if __name__ == "__main__":
    refresh()
