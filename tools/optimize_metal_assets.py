#!/usr/bin/env python3
"""Optimize exported RESOURCE/ tree: strip dead junk/WMVs, compress raw textures to DXT1/DXT5, deduplicate."""
from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "experiments/native-metal/.cache"
COMPRESS_SRC = ROOT / "tools/compress_tx.cpp"
COMPRESS_BIN = CACHE / "compress-tx"
TEX_CACHE = CACHE / "optimized-textures-v1"
STB_INCLUDE = ROOT / "experiments/native-metal/inputs/native"

UNCOMPRESSED_TX_FORMATS = {21, 22, 23, 25, 26}  # A8R8G8B8, X8R8G8B8, R5G6B5, A1R5G5B5, A4R4G4B4
UI_SKIP_PREFIXES = (
    "resource/textures/fonts/",
    "resource/textures/interfaces/",
    "resource/textures/battle_interface/",
    "resource/textures/hud/",
    "resource/textures/mainmenu/",
)
DITHER_PREFIXES = (
    "resource/textures/weather/",
    "resource/textures/lighting/",
)
PROTECTED_PREFIXES = (
    "resource/models/seamlesssea/",
    "resource/models/seamlessseachart/",
    "resource/foam/seamlesssea/",
)
JUNK_EXTENSIONS = {".rar", ".exe", ".old", ".wrl", ".txx", ".bak", ".psd", ".max", ".pdb"}
JUNK_FILENAMES = {"thumbs.db", ".ds_store", "desktop.ini"}
DEDUP_MIN_BYTES = 64 * 1024


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def collect_protected_paths() -> set[str]:
    """Collect every RESOURCE/ relative path (lowercased) owned by delivery receipts or staging recipes."""
    protected: set[str] = set()

    def add(rel: str) -> None:
        norm = rel.replace("\\", "/").lstrip("/").lower()
        if norm.startswith("resource/"):
            protected.add(norm)

    import delivery_state

    for name in delivery_state.NATIVE_RESOURCES:
        add(name)

    gm_manifest = ROOT / "src/gameplay/manifest.json"
    if gm_manifest.is_file():
        for name in json.loads(gm_manifest.read_text()).get("files", {}):
            add(name)

    gm_layout = ROOT / "src/gameplay/layout-assets.json"
    if gm_layout.is_file():
        for name in json.loads(gm_layout.read_text()).get("files", {}):
            add(name)

    gm_variants = ROOT / "src/gameplay/variants.json"
    if gm_variants.is_file():
        for name in json.loads(gm_variants.read_text()).get("files", {}):
            add(name)

    ss_inventory = ROOT / "src/assets/islands/seamless-sea/manifest.json"
    if ss_inventory.is_file():
        ss = json.loads(ss_inventory.read_text())
        map_geom = ss.get("map_geometry", {}).get("path")
        if map_geom:
            add(map_geom)
        for reg_row in ss.get("regions", {}).values():
            for f_row in reg_row.get("files", {}).values():
                if isinstance(f_row, dict) and f_row.get("path"):
                    add(f_row["path"])
        for tex_name in ss.get("texture_inputs", {}):
            add(tex_name)

    ss_cached = CACHE / "seamless-sea/manifest.json"
    if ss_cached.is_file():
        sc = json.loads(ss_cached.read_text())
        for tex_name in sc.get("texture_inputs", {}):
            add(tex_name)
        for f_name in sc.get("files", {}):
            add(f_name)

    mat_staging = ROOT / "experiments/native-metal/materials/staging.json"
    if mat_staging.is_file():
        data = json.loads(mat_staging.read_text())
        for key in ("assets", "preserve_original"):
            for row in data.get(key, []):
                add("RESOURCE/Textures/" + row["target"])

    rk_staging = ROOT / "experiments/native-metal/materials/rockk2-candidates/staging.json"
    if rk_staging.is_file():
        for row in json.loads(rk_staging.read_text()).get("aliases", []):
            add("RESOURCE/Textures/" + row["target"])

    branding = ROOT / "experiments/native-metal/branding/manifest.json"
    if branding.is_file():
        add(json.loads(branding.read_text())["target"])

    pr_layout = ROOT / "src/assets/islands/puerto-rico/layout.json"
    if pr_layout.is_file():
        pr = json.loads(pr_layout.read_text())
        if pr.get("shadow_texture"):
            add("RESOURCE/Textures/" + pr["shadow_texture"].replace("\\", "/") + ".tx")
            add("RESOURCE/Textures/" + pr["shadow_texture"].replace("\\", "/"))
        for name in pr.get("inputs", {}):
            add(name)
        for name in pr.get("protected", {}):
            add(name)

    pr_manifest = ROOT / "src/assets/islands/puerto-rico/manifest.json"
    if pr_manifest.is_file():
        prm = json.loads(pr_manifest.read_text())
        for name in prm.get("lighting_inputs", {}):
            add(name)
        for name in prm.get("files", {}):
            add(name)

    boat = ROOT / "src/assets/port-rowboat/manifest.json"
    if boat.is_file():
        for row in json.loads(boat.read_text()).get("inputs", {}).values():
            p = row.get("path", "")
            idx = p.find("RESOURCE/")
            if idx != -1:
                add(p[idx:])

    # Porto Bello patched models, worldmap patch, and texture-compat probe fixtures
    for fixed in (
        "RESOURCE/MODELS/Locations/Town_PortoBello/PortoBello.gm",
        "RESOURCE/MODELS/Locations/Town_PortoBello/PortoBello_sb.gm",
        "RESOURCE/MODELS/Locations/Town_PortoBello/Town/PortoBello.gm",
        "RESOURCE/MODELS/Locations/Town_PortoBello/Town/PortoBello_sb.gm",
        "RESOURCE/MODELS/WorldMap/islands/islands_patch.ptc",
        "RESOURCE/INI/seamless_sea.ini",
        "RESOURCE/Textures/leafPalms.tga.tx",
        "RESOURCE/Textures/sailLSCU1.tga.tx",
        "RESOURCE/Textures/back_plants.tga.tx",
        "RESOURCE/Textures/Back_G.tga.tx",
        "RESOURCE/Textures/deckPlanksU1.tga.tx",
        "RESOURCE/Textures/treePalms.tga.tx",
        "RESOURCE/Textures/trees.tga.tx",
        "RESOURCE/Textures/back4.tga.tx",
        "RESOURCE/Textures/Text_sel.tga.tx",
    ):
        add(fixed)

    return protected


def ensure_compressor() -> Path:
    if not STB_INCLUDE.is_dir() or not (STB_INCLUDE / "stb_image.h").is_file():
        raise RuntimeError(f"Missing stb_image.h under {STB_INCLUDE}")
    rebuild = not COMPRESS_BIN.is_file() or COMPRESS_BIN.stat().st_mtime < COMPRESS_SRC.stat().st_mtime
    if rebuild:
        CACHE.mkdir(parents=True, exist_ok=True)
        tmp = COMPRESS_BIN.with_suffix(".tmp")
        subprocess.run(
            [
                "clang++", "-O3", "-std=c++20", "-pthread",
                f"-I{STB_INCLUDE}", str(COMPRESS_SRC), "-o", str(tmp),
            ],
            check=True,
        )
        os.replace(tmp, COMPRESS_BIN)
    return COMPRESS_BIN


REDUNDANT_LIGHTING_PREFIXES = (
    "resource/textures/lighting/morning/",
    "resource/textures/lighting/day1/",
    "resource/textures/lighting/day2/",
    "resource/textures/lighting/day3/",
    "resource/textures/lighting/day4/",
    "resource/textures/lighting/evening/",
)


def is_junk_file(path: Path, rel_lower: str, resources_dir: Path) -> bool:
    name = path.name.lower()
    if name in JUNK_FILENAMES:
        return True
    if path.suffix.lower() in JUNK_EXTENSIONS:
        return True
    # Pure dynamic Metal lighting replaces all legacy 3dsMax baked .col files (~2.24 GiB)
    if path.suffix.lower() == ".col" and rel_lower.startswith("resource/models/"):
        return True
    # Pure dynamic 2-cascade PCSS city shadows use the clean overcast lighting/storm/ atlas
    # instead of 6 duplicate time-of-day baked-shadow atlases (~1.45 GiB)
    for prefix in REDUNDANT_LIGHTING_PREFIXES:
        if rel_lower.startswith(prefix):
            subpath = rel_lower[len(prefix):]
            storm_dir = resources_dir / "RESOURCE/Textures/lighting/storm"
            if (storm_dir / subpath).is_file():
                return True
    if " copy.tga.tx" in name or name.endswith("copy.tga.tx") or "— копия" in name:
        return True
    if rel_lower.startswith("resource/videos/_original_wmv/"):
        return True
    if rel_lower.startswith("resource/videos/") and name.endswith(".wmv"):
        mp4 = Path(str(path) + ".mp4")
        if mp4.is_file():
            return True
    return False


def inspect_compressible_texture(path: Path, rel_lower: str) -> tuple[str, Path, bool] | None:
    """Return (kind, dst_path, dither) if texture is eligible for DXT1/DXT5 compression."""
    if any(rel_lower.startswith(prefix) for prefix in UI_SKIP_PREFIXES):
        return None
    dither = any(rel_lower.startswith(prefix) for prefix in DITHER_PREFIXES)
    low = path.name.lower()

    if low.endswith(".tga.tx"):
        try:
            with path.open("rb") as f:
                hdr = f.read(24)
        except OSError:
            return None
        if len(hdr) != 24:
            return None
        flags, w, h, nmips, fmt, mip_size = struct.unpack("<4iIi", hdr)
        if flags != 0 or fmt not in UNCOMPRESSED_TX_FORMATS:
            return None
        if w <= 0 or h <= 0 or nmips <= 0 or (w % 4) != 0 or (h % 4) != 0:
            return None
        if max(w, h) < 256:
            return None
        return ("tx", path, dither)

    if low.endswith(".tga"):
        sibling_tx = Path(str(path) + ".tx")
        if sibling_tx.exists():
            return None
        try:
            with path.open("rb") as f:
                hdr = f.read(18)
        except OSError:
            return None
        if len(hdr) != 18 or hdr[:4] == b"DDS ":
            return None
        w, h = struct.unpack_from("<HH", hdr, 12)
        if w <= 0 or h <= 0 or (w % 4) != 0 or (h % 4) != 0:
            return None
        if max(w, h) < 256:
            return None
        return ("tga", sibling_tx, dither)

    return None


def clone_or_copy(src: Path, dst: Path) -> None:
    res = subprocess.run(["/bin/cp", "-c", str(src), str(dst)], capture_output=True)
    if res.returncode != 0:
        shutil.copy2(src, dst)


def tree_regular_bytes(root: Path) -> int:
    total = 0
    for dirpath, _, filenames in os.walk(root, followlinks=False):
        for name in filenames:
            p = Path(dirpath) / name
            if not p.is_symlink():
                total += p.lstat().st_size
    return total


def optimize_resources(
    resources_dir: Path,
    *,
    dry_run: bool = False,
    jobs: int | None = None,
    verbose: bool = False,
) -> dict:
    """Optimize Contents/Resources (containing RESOURCE/) in place. Returns summary stats."""
    from cli_progress import ProgressReporter, format_bytes
    resource_root = resources_dir / "RESOURCE"
    if not resource_root.is_dir():
        raise RuntimeError(f"Missing RESOURCE directory under {resources_dir}")

    protected = collect_protected_paths()
    before_bytes = tree_regular_bytes(resource_root)

    def is_protected(rel_lower: str) -> bool:
        return rel_lower in protected or rel_lower.startswith(PROTECTED_PREFIXES)

    # Phase 1: Remove confirmed junk and redundant WMV originals
    scan_rep = ProgressReporter("Scan junk & textures", step=(1, 3))
    junk_files = 0
    junk_bytes = 0
    for dirpath, _, filenames in os.walk(resource_root, followlinks=False):
        for name in filenames:
            p = Path(dirpath) / name
            if p.is_symlink():
                continue
            rel = p.relative_to(resources_dir).as_posix()
            rel_lower = rel.lower()
            if is_protected(rel_lower):
                continue
            if is_junk_file(p, rel_lower, resources_dir):
                sz = p.lstat().st_size
                junk_files += 1
                junk_bytes += sz
                if not dry_run:
                    p.unlink()

    if not dry_run:
        orig_wmv_dir = resource_root / "VIDEOS/_original_wmv"
        if orig_wmv_dir.is_dir() and not any(orig_wmv_dir.iterdir()):
            orig_wmv_dir.rmdir()

    # Phase 2: Compress uncompressed .tga.tx and raw .tga textures using cached multi-threaded C++ encoder
    tex_root = resource_root / "Textures"
    candidates: list[tuple[Path, Path, str, bool]] = []
    if tex_root.is_dir():
        for dirpath, _, filenames in os.walk(tex_root, followlinks=False):
            for name in filenames:
                p = Path(dirpath) / name
                if p.is_symlink():
                    continue
                rel = p.relative_to(resources_dir).as_posix()
                rel_lower = rel.lower()
                if is_protected(rel_lower):
                    continue
                info = inspect_compressible_texture(p, rel_lower)
                if info is not None:
                    kind, dst, dither = info
                    if is_protected(dst.relative_to(resources_dir).as_posix().lower()):
                        continue
                    candidates.append((p, dst, kind, dither))

    scan_rep.finish(f"{junk_files} junk removed, {len(candidates)} texture candidates")

    tex_in_bytes = 0
    tex_out_bytes = 0
    tex_compressed = 0
    tex_cache_hits = 0

    if dry_run:
        tex_in_bytes = sum(p.lstat().st_size for p, _, _, _ in candidates)
        tex_compressed = len(candidates)
    elif candidates:
        compressor = ensure_compressor()
        TEX_CACHE.mkdir(parents=True, exist_ok=True)
        # Map unique (source_sha, dither) -> cache_path so duplicate inputs are only compressed once!
        unique_jobs: dict[tuple[str, bool], tuple[Path, Path]] = {}
        file_plan: list[tuple[Path, Path, str, Path, int]] = []

        hash_rep = ProgressReporter("Prepare textures", total=float(len(candidates)), step=(2, 3))
        for idx, (src, dst, kind, dither) in enumerate(candidates, start=1):
            orig_sz = src.lstat().st_size
            key_sha = sha256_file(src)
            cache_path = TEX_CACHE / key_sha[:2] / f"{key_sha}_d{1 if dither else 0}.tx"
            file_plan.append((src, dst, kind, cache_path, orig_sz))
            if not cache_path.is_file():
                unique_jobs.setdefault((key_sha, dither), (src, cache_path))
            else:
                tex_cache_hits += 1
            hash_rep.update(float(idx), detail=f"{idx}/{len(candidates)} hashed")

        if unique_jobs:
            worker_jobs = jobs or max(1, (os.cpu_count() or 4) * 4 // 5)
            hash_rep.update(detail=f"encoding {len(unique_jobs)} unique on {worker_jobs} threads", force=True)
            with tempfile.NamedTemporaryFile("w", suffix=".tsv", delete=False, encoding="utf-8") as tf:
                batch_file = Path(tf.name)
                for (_, dither), (src, cache_path) in unique_jobs.items():
                    cache_path.parent.mkdir(parents=True, exist_ok=True)
                    tf.write(f"{src}\t{cache_path}\t{1 if dither else 0}\n")
            try:
                res = subprocess.run(
                    [str(compressor), "--jobs", str(worker_jobs), "--batch", str(batch_file)],
                    check=True,
                    capture_output=True,
                    text=True,
                )
                if verbose and res.stdout.strip():
                    print("Texture encoder:", res.stdout.strip())
            finally:
                batch_file.unlink(missing_ok=True)

        for src, dst, kind, cache_path, orig_sz in file_plan:
            if not cache_path.is_file():
                continue
            new_sz = cache_path.stat().st_size
            if new_sz >= orig_sz:
                continue
            if kind == "tx":
                tmp_dst = dst.with_name(dst.name + ".opt.tmp")
                clone_or_copy(cache_path, tmp_dst)
                os.replace(tmp_dst, dst)
            else:
                clone_or_copy(cache_path, dst)
                src.unlink()
            tex_compressed += 1
            tex_in_bytes += orig_sz
            tex_out_bytes += new_sz
        hash_rep.finish(f"{tex_compressed} compressed ({tex_cache_hits} cached)")

    # Phase 3: Deduplicate byte-identical unprotected files >= 64 KiB via relative symlinks
    dedup_rep = ProgressReporter("Deduplicate identical assets", step=(3, 3))
    by_size: dict[int, list[Path]] = defaultdict(list)
    for dirpath, _, filenames in os.walk(resource_root, followlinks=False):
        for name in filenames:
            p = Path(dirpath) / name
            if p.is_symlink():
                continue
            rel_lower = p.relative_to(resources_dir).as_posix().lower()
            if is_protected(rel_lower):
                continue
            sz = p.lstat().st_size
            if sz >= DEDUP_MIN_BYTES:
                by_size[sz].append(p)

    dedup_links = 0
    dedup_bytes = 0
    dup_candidates = [(sz, paths) for sz, paths in by_size.items() if len(paths) >= 2]
    dedup_rep.total = float(max(1, len(dup_candidates)))
    for idx, (sz, paths) in enumerate(dup_candidates, start=1):
        dedup_rep.update(float(idx), detail=f"{dedup_links} linked")
        by_hash: dict[str, list[Path]] = defaultdict(list)
        for p in sorted(paths):
            by_hash[sha256_file(p)].append(p)
        for group in by_hash.values():
            if len(group) < 2:
                continue
            canonical = group[0]
            for dup in group[1:]:
                rel_target = os.path.relpath(canonical, dup.parent)
                dedup_links += 1
                dedup_bytes += sz
                if not dry_run:
                    dup.unlink()
                    os.symlink(rel_target, dup)
                    resolved = dup.resolve()
                    if not resolved.is_relative_to(resource_root.resolve()) or resolved != canonical.resolve():
                        raise RuntimeError(f"Invalid dedup symlink: {dup} -> {rel_target}")
    dedup_rep.finish(f"{dedup_links} symlinks, saved {format_bytes(dedup_bytes)}")

    after_bytes = before_bytes if dry_run else tree_regular_bytes(resource_root)
    summary = {
        "dry_run": dry_run,
        "before_bytes": before_bytes,
        "after_bytes": after_bytes,
        "saved_bytes": before_bytes - after_bytes,
        "junk_files_removed": junk_files,
        "junk_bytes_removed": junk_bytes,
        "textures_compressed": tex_compressed,
        "textures_cache_hits": tex_cache_hits,
        "textures_before_bytes": tex_in_bytes,
        "textures_after_bytes": tex_out_bytes,
        "textures_saved_bytes": tex_in_bytes - tex_out_bytes,
        "dedup_symlinks_created": dedup_links,
        "dedup_bytes_saved": dedup_bytes,
    }
    return summary


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resources_dir", type=Path,
                        help="Path to Contents/Resources (or runtime root containing RESOURCE/)")
    parser.add_argument("--dry-run", action="store_true", help="Report savings without modifying files")
    parser.add_argument("--jobs", type=int, default=None, help="Compressor worker thread count")
    parser.add_argument("--json", action="store_true", help="Emit JSON summary on stdout")
    parser.add_argument("--verbose", action="store_true", help="Show detailed compressor output")
    args = parser.parse_args()
    summary = optimize_resources(
        args.resources_dir.resolve(),
        dry_run=args.dry_run,
        jobs=args.jobs,
        verbose=args.verbose,
    )
    gb = lambda b: b / (1024 ** 3)
    mb = lambda b: b / (1024 ** 2)
    if args.json or args.verbose:
        print(json.dumps(summary, indent=2))
    if not args.dry_run and not args.json:
        print(f"RESOURCE optimized: {gb(summary['before_bytes']):.2f} GiB -> {gb(summary['after_bytes']):.2f} GiB "
              f"(saved {gb(summary['saved_bytes']):.2f} GiB: junk {mb(summary['junk_bytes_removed']):.1f} MiB, "
              f"textures {gb(summary['textures_saved_bytes']):.2f} GiB, "
              f"dedup {gb(summary['dedup_bytes_saved']):.2f} GiB)")


if __name__ == "__main__":
    main()
