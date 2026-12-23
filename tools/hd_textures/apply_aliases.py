"""Give models whose texture file was never shipped a fitting existing one.
usage: python3 apply_aliases.py HDDIR   (run after build_hd.py)"""
import json, os, shutil, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
GAME = Path("/Applications/Corsairs Iddictive Remaster.app/Contents/Resources/RESOURCE/Textures")
out = Path(sys.argv[1])
for name, source in json.loads((HERE / "aliases.json").read_text()).items():
    if (GAME / name).exists():
        raise SystemExit(f"{name} exists in the game; remove the alias")
    src = next((p for p in (out / source, GAME / source) if p.is_file()), None)
    if src is None:
        raise SystemExit(f"alias source is missing: {source}")
    part = out / (name + ".part")
    shutil.copyfile(src, part)
    os.replace(part, out / name)
    print(name, "<-", src)
