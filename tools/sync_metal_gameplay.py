#!/usr/bin/env python3
"""Deliver complete Git-owned gameplay files and prepared assets."""
import argparse
import hashlib
import json
import subprocess
from contextlib import nullcontext
from pathlib import Path

import changelog_content
import gameplay_sources
import metal_engine_source
import prepare_native_movies
import prepare_puerto_rico_city
import prepare_legacy_sea_geometry
import prepare_roundhouse
import prepare_unarmed
import prepare_vant_mips
from delivery_state import DeliveryState, RECEIPT, player_guard, require_idle, transact

PROJECT = Path(__file__).resolve().parents[1]
UI_ASSETS = PROJECT / "src/assets/ui"
CHARACTER_ASSETS = PROJECT / "src/assets/characters/red-beard"
RECIPE_ASSETS = PROJECT / "src/assets/quests/great-recipe"
MUSIC_ASSETS = PROJECT / "src/assets/audio"
CLUSTER_VFX_ASSETS = PROJECT / "src/assets/cluster-vfx"
PHONK_FLAG_ASSETS = PROJECT / "src/assets/phonk-flags"
METAL = PROJECT / "experiments/native-metal"
TARGET = METAL / ".cache/runtime"
INSTALLED_APP = Path("/Applications/Corsairs Remaster.app")
ENGINE = METAL / ".cache/CorsairsMetal.app/Contents/MacOS/metal-engine"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def installed_app_accessible():
    try:
        return INSTALLED_APP.is_dir() and (INSTALLED_APP / "Contents/Resources").is_dir()
    except PermissionError:
        return False


def compiler_ready():
    built = METAL / ".cache/build/bin/engine-1"
    return metal_engine_source.ready(built, ENGINE)


def source_paths(paths, assets):
    return [] if paths is None and assets is not None else paths


def source_changes(target_root, source_set, state=None, managed=None):
    delivery = gameplay_sources.prepare_delivery(target_root, source_set, state)
    if managed is not None:
        managed.update({name: delivery[target_root / name] for name in source_set[0]})
    return {path.relative_to(target_root).as_posix(): (before, after)
            for path, (before, after) in delivery.items()
            if path.is_relative_to(target_root) and path.name != RECEIPT and before != after}


def content_sources(source_set, paths=None):
    sources, inputs = source_set
    if paths is not None:
        return source_set
    # Authored documentation is projected to native text; no script is rewritten.
    generated, snapshots = changelog_content.read()
    if sources.keys() & generated.keys():
        raise RuntimeError("Conflicting generated content source; no files changed")
    return {**sources, **generated}, {**inputs, **snapshots}


def asset_changes(asset_root, state, managed=None, inputs=None, claimed=None, selected=None):
    manifest = asset_root / "manifest.json"
    raw = manifest.read_bytes()
    record = json.loads(raw)
    if set(record) != {"version", "files"} or record["version"] != 1 or not isinstance(record["files"], dict):
        raise RuntimeError(f"Invalid asset manifest: {manifest}")
    if inputs is not None:
        if manifest in inputs and inputs[manifest] != (raw, raw):
            raise RuntimeError("Concurrent asset manifest; no files changed")
        inputs[manifest] = (raw, raw)
    changes = {}
    for name, spec in record["files"].items():
        if claimed is not None:
            if name in claimed:
                raise RuntimeError("Asset manifests overlap; no files changed")
            claimed.add(name)
        if selected is not None and name not in selected:
            continue
        data = None
        for key, checksum in (("source", "source_sha256"), ("prepared", "sha256")):
            path = gameplay_sources.safe_path(asset_root, Path(spec[key]))
            data = path.read_bytes()
            if digest(data) != spec[checksum]:
                raise RuntimeError(f"Unreviewed asset: {name}")
            if inputs is not None:
                if path in inputs and inputs[path] != (data, data):
                    raise RuntimeError("Concurrent asset input; no files changed")
                inputs[path] = (data, data)
        target = state.path(name)
        original = target.read_bytes() if target.exists() else None
        legacy = (spec["original_sha256"],) if "original_sha256" in spec else ()
        state.admit(name, original, data, legacy=legacy, create=True)
        state.track(name, data)
        if managed is not None:
            managed[name] = (original, data)
        if original != data:
            changes[name] = (original, data)
    return changes


def vant_mip_changes(state, selected, managed, inputs, expected=None):
    if not selected:
        return {}
    manifest = prepare_vant_mips.MANIFEST
    raw = manifest.read_bytes()
    specs = prepare_vant_mips.specs(raw)
    owner = manifest.relative_to(PROJECT).as_posix()
    if inputs is not None:
        recipe = Path(prepare_vant_mips.__file__)
        for path, data in ((manifest, raw), (recipe, recipe.read_bytes())):
            snapshot = (data, data)
            if path in inputs and inputs[path] != snapshot:
                raise RuntimeError("Concurrent rigging mip input; no files changed")
            inputs[path] = snapshot
    changes = {}
    for name in sorted(selected):
        spec = specs[name]
        if expected is not None and spec != expected[name]:
            raise RuntimeError(f"Verified asset changed: {name}; no files changed.")
        target = state.path(name)
        before = target.read_bytes() if target.is_file() else None
        incoming = prepare_vant_mips.repair(name, before, spec)
        state.admit(name, before, incoming, legacy=(spec["source_sha256"],))
        state.track(name, incoming, source=owner)
        if managed is not None:
            managed[name] = (before, incoming)
        if before != incoming:
            changes[name] = (before, incoming)
    return changes


def verified_asset_changes(state, expected, managed, inputs):
    claimed = set()
    for asset_root in (MUSIC_ASSETS, CLUSTER_VFX_ASSETS, PHONK_FLAG_ASSETS):
        manifest = asset_root / "manifest.json"
        raw = manifest.read_bytes()
        record = json.loads(raw)
        inputs[manifest] = (raw, raw)
        for name, row in record["files"].items():
            if name in expected and any(row.get(key) != value for key, value in expected[name].items()):
                raise RuntimeError(f"Verified asset changed: {name}; no files changed.")
        asset_changes(asset_root, state, managed, inputs, claimed, selected=set(expected))
    rigging = set(prepare_vant_mips.PATHS)
    if rigging & claimed:
        raise RuntimeError("Asset manifests overlap; no files changed")
    vant_mip_changes(state, rigging & expected.keys(), managed, inputs, expected)
    claimed.update(rigging)
    if set(expected) - claimed:
        raise RuntimeError("Unknown verified asset; no files changed.")


def plan(target_root=None, paths=None, source_set=None, state=None, managed=None, inputs=None, assets=None):
    target_root = TARGET if target_root is None else target_root
    assets = None if assets is None else set(assets)
    paths = source_paths(paths, assets)
    source_set = content_sources(gameplay_sources.read(paths) if source_set is None else source_set, paths)
    app = target_root.parent.parent if target_root.name == "Resources" and target_root.parent.name == "Contents" else None
    state = DeliveryState(target_root, app) if state is None else state
    if state.resources != target_root or state.app != app:
        raise RuntimeError("Gameplay receipt belongs to another runtime")
    changes = source_changes(target_root, source_set, state, managed)
    if inputs is not None:
        inputs.update(source_set[1])
    if paths is not None and assets is None:
        return changes
    variants = gameplay_sources.read_variants() if paths is None else ({}, {})
    for name in variants[0]:
        target = state.path(name)
        if not target.is_file():
            raise RuntimeError(f"Missing gameplay variant: {name}")
        before = target.read_bytes()
        after, identity, snapshots = gameplay_sources.variant_source(name, before, state, variants)
        legacy = variants[0][name]["sources"][identity]
        encoding = variants[0][name]["encoding"]
        admitted = before
        if name not in state.files:
            normalized = gameplay_sources.runtime_bytes(name, gameplay_sources.source_bytes(name, before, encoding), encoding)
            if digest(normalized) in legacy:
                admitted = normalized
        equivalent = gameplay_sources.source_bytes(name, before, encoding) == gameplay_sources.source_bytes(name, after, encoding)
        state.admit(name, admitted, after, legacy, development=equivalent)
        state.track(name, after, owner=state.files.get(name, {}).get("owner", "stage"), source=identity)
        if managed is not None:
            managed[name] = (before, after)
        if inputs is not None:
            inputs.update(snapshots)
        if before != after:
            changes[name] = (before, after)
    asset_targets = set()
    for asset_root in (UI_ASSETS, CHARACTER_ASSETS, RECIPE_ASSETS, MUSIC_ASSETS, CLUSTER_VFX_ASSETS, PHONK_FLAG_ASSETS):
        changes.update(asset_changes(asset_root, state, managed, inputs, asset_targets, assets))
    rigging = set(prepare_vant_mips.PATHS)
    if rigging & asset_targets:
        raise RuntimeError("Asset manifests overlap; no files changed")
    changes.update(vant_mip_changes(state, rigging if assets is None else rigging & assets, managed, inputs))
    asset_targets.update(rigging)
    city = prepare_puerto_rico_city
    kick = prepare_roundhouse
    for module, recipe_paths in (
        (prepare_native_movies, (prepare_native_movies.MANIFEST,)),
        (city, (city.LAYOUT, city.MANIFEST, Path(city.__file__),
                Path(city.__file__).with_name("puerto_rico_city_blocks.py"))),
        (prepare_legacy_sea_geometry, (prepare_legacy_sea_geometry.MANIFEST,
            Path(prepare_legacy_sea_geometry.__file__),
            PROJECT/"tools/prepare_seamless_sea_assets.py",
            PROJECT/"src/assets/islands/seamless-sea/recipe.json",
            PROJECT/"src/assets/islands/seamless-sea/manifest.json")),
        (kick, (kick.RECIPE, kick.SOURCES, kick.MANIFEST, Path(kick.__file__),
                Path(kick.__file__).with_name("prepare_port_rowboat.py"))),
        (prepare_unarmed, (prepare_unarmed.SOURCES, prepare_unarmed.MANIFEST,
                           Path(prepare_unarmed.__file__), Path(prepare_roundhouse.__file__),
                           Path(prepare_roundhouse.__file__).with_name("prepare_port_rowboat.py"))),
    ):
        raw = module.MANIFEST.read_bytes()
        specs = json.loads(raw)["files"]
        names = set(prepare_native_movies.movie_paths() if module is prepare_native_movies else specs)
        if names & asset_targets:
            raise RuntimeError("Asset manifests overlap; no files changed")
        asset_targets.update(names)
        selected = names if assets is None else names & assets
        if not selected:
            continue
        owner = module.MANIFEST.relative_to(PROJECT).as_posix()
        if inputs is not None:
            for path in recipe_paths:
                data = raw if path == module.MANIFEST else path.read_bytes()
                if path in inputs and inputs[path] != (data, data):
                    raise RuntimeError("Concurrent prepared asset input; no files changed")
                inputs[path] = (data, data)
        for relative, source in module.prepared().items():
            if relative not in selected:
                continue
            target = state.path(relative)
            previous = target.read_bytes() if target.is_file() else None
            incoming = source.read_bytes()
            spec = specs.get(relative, {})
            if spec and digest(incoming) != spec["sha256"]:
                raise RuntimeError(f"Concurrent prepared asset change: {relative}")
            legacy = (spec["original_sha256"],) if "original_sha256" in spec else ()
            state.admit(relative, previous, incoming, legacy=legacy, create=True,
                        repair_missing=module is prepare_legacy_sea_geometry)
            state.track(relative, incoming, source=owner)
            if managed is not None:
                managed[relative] = (previous, incoming)
            if inputs is not None:
                inputs[source] = (incoming, incoming)
            if previous != incoming:
                changes[relative] = (previous, incoming)
    if assets is not None and assets - asset_targets:
        raise RuntimeError(f"Not a canonical asset: {', '.join(sorted(assets - asset_targets))}")
    if paths is None and assets is None:
        for name, current in state.retire().items():
            changes[name] = (current, None)
            if managed is not None:
                managed[name] = (current, None)
    if paths is None:
        gameplay_sources.verify_layout_assets(target_root, inputs)
    return changes


def delivery_content(target_root, sources=None):
    source_set = gameplay_sources.read()
    managed = {}
    app = target_root.parent.parent if target_root.name == "Resources" and target_root.parent.name == "Contents" else None
    state = DeliveryState(target_root, app)
    if plan(target_root, source_set=source_set, managed=managed, state=state):
        raise RuntimeError("Gameplay is not staged; run sync_metal_gameplay.py apply")
    if sources is not None:
        sources.update({name: row["source"] for name, row in state.files.items()
                        if "source" in row and name in managed})
    return {name: after for name, (_, after) in managed.items()} | {
        name: row[0] for name, row in source_set[0].items()}


def apply(changes, paths=None, source_set=None, assets=None, *, wait_seconds=0):
    guard = nullcontext()
    if installed_app_accessible():
        guard = player_guard(INSTALLED_APP, wait_seconds=wait_seconds)
    elif wait_seconds:
        require_idle(wait_seconds)
    with guard:
        apply_locked(changes, paths, source_set, assets)


def apply_locked(changes, paths=None, source_set=None, assets=None):
    if not compiler_ready():
        raise RuntimeError("build and stage Metal with the current engine sources before applying gameplay")
    app_resources = INSTALLED_APP / "Contents/Resources"
    source_set = gameplay_sources.read(source_paths(paths, assets)) if source_set is None else source_set
    runtime_state = DeliveryState(TARGET)
    app_state = DeliveryState(app_resources, INSTALLED_APP) if installed_app_accessible() else None
    runtime_managed, app_managed, variant_inputs = {}, {}, {}
    if plan(paths=paths, source_set=source_set, state=runtime_state, managed=runtime_managed, inputs=variant_inputs, assets=assets) != changes:
        raise RuntimeError("Concurrent gameplay plan change; no files changed")
    if app_state is not None:
        plan(app_resources, paths, source_set, app_state, app_managed, variant_inputs, assets=assets)
    engines = [ENGINE]
    if installed_app_accessible():
        engines.append(INSTALLED_APP / "Contents/MacOS/metal-engine")
    holders = subprocess.run(["/usr/sbin/lsof", "-t", "--", *map(str, engines)],
                             capture_output=True, text=True, check=False)
    if holders.returncode != 1 or holders.stdout or holders.stderr:
        raise RuntimeError("close the Metal game before applying gameplay")
    batch = {**source_set[1], **variant_inputs}
    for relative, (previous, incoming) in runtime_managed.items():
        path = TARGET / relative
        batch.update(gameplay_sources.backup_change(previous, incoming))
        batch[path] = (previous, incoming)
    for relative, (previous, incoming) in app_managed.items():
        batch.update(gameplay_sources.backup_change(previous, incoming))
        batch[app_resources / relative] = (previous, incoming)
    from build_info import FILENAME as BUILD_INFO_NAME, build_info_bytes
    info_bytes = build_info_bytes(PROJECT)
    rt_info_path = runtime_state.path(BUILD_INFO_NAME)
    rt_info_before = rt_info_path.read_bytes() if rt_info_path.is_file() else None
    runtime_state.admit(BUILD_INFO_NAME, rt_info_before, info_bytes, create=True)
    runtime_state.track(BUILD_INFO_NAME, info_bytes)
    batch[rt_info_path] = (rt_info_before, info_bytes)
    if app_state is not None:
        app_info_path = app_state.path(BUILD_INFO_NAME)
        app_info_before = app_info_path.read_bytes() if app_info_path.is_file() else None
        app_state.admit(BUILD_INFO_NAME, app_info_before, info_bytes, create=True)
        app_state.track(BUILD_INFO_NAME, info_bytes)
        batch[app_info_path] = (app_info_before, info_bytes)
    # plan already admitted canonical files against the loaded receipt. Reuse
    # that proposal instead of re-admitting old bytes against future hashes.
    batch[runtime_state.receipt] = runtime_state.change()
    if app_state is not None:
        batch[app_state.receipt] = app_state.change()

    def verify():
        if plan(paths=paths, source_set=source_set, assets=assets):
            raise RuntimeError("post-apply gameplay comparison failed")
        if app_state is not None and plan(app_resources, paths, source_set, assets=assets):
            raise RuntimeError("post-apply installed gameplay comparison failed")

    transact(batch, INSTALLED_APP if app_state is not None else None, verify)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "apply"), default="check", nargs="?")
    parser.add_argument("--path", action="append", help="Deliver only this registered canonical gameplay source (repeatable).")
    parser.add_argument("--asset", action="append", help="Deliver only this manifest-owned asset, optionally with --path (repeatable).")
    parser.add_argument("--wait", type=int, metavar="SECONDS",
                        help="With apply, wait for the game to close (default: 60, 0 to fail immediately).")
    args = parser.parse_args()
    if args.wait is not None and (args.action != "apply" or args.wait < 0):
        parser.error("--wait requires apply and non-negative seconds")
    try:
        source_set = gameplay_sources.read(source_paths(args.path, args.asset))
        changes = plan(paths=args.path, source_set=source_set, assets=args.asset)
        ready = compiler_ready()
        print(f"Metal gameplay: {len(changes)} files pending; compiler {'ready' if ready else 'build/stage pending'}")
        for path in sorted(changes):
            print(path)
        if installed_app_accessible():
            installed_changes = plan(INSTALLED_APP / "Contents/Resources", args.path, source_set, assets=args.asset)
            print(f"Installed Metal gameplay: {len(installed_changes)} files pending")
            for path in sorted(installed_changes):
                print(path)
        if args.action == "apply":
            apply(changes, args.path, source_set, assets=args.asset, wait_seconds=60 if args.wait is None else args.wait)
            print("Applied to native-metal. Verified zero pending for all selected delivery targets. SAVE and player config unchanged.")
        return 0
    except (RuntimeError, OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"error: {error}")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
