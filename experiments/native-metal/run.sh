#!/bin/bash
set -euo pipefail

root=$(cd "$(dirname "$0")" && pwd)
native=$(cd "$root/../native-storm" && pwd)
repo=$(cd "$root/../.." && pwd)
inputs="$root/inputs"
baseline="$native/.cache/runtime"
dependency_root="$native/.cache"
if [[ -f "$inputs/manifest.json" ]]; then
    baseline="$inputs/gameplay"
    dependency_root="$inputs/native"
fi
runtime="$root/.cache/runtime"
bundle="$root/.cache/CorsairsMetal.app"
logs_dir="$root/.cache/stage-logs"

usage() {
    cat <<'EOF'
Usage: run.sh [command] [options]

Commands:
  launch              Build, stage changed assets, install, and launch (default)
  stage               Build, stage changed assets, and sync played app (alias: --stage-only)
  build               Compile Metal engine binary only
  install             Install staged engine/resources into /Applications bundle
  run                 Launch already-staged game immediately (alias: --launch-installed)
  dev [args...]       Run developer mode tool (alias: --dev)
  hmr                 Run live graphics settings HMR watcher (alias: --settings-hmr)

Options:
  -v, --verbose       Stream full tool, probe, and JSON output
  --force             Re-run all asset preparation stages regardless of cache stamps
  --seamless          Activate seamless-sea atlas layout (default when prepared)
  --no-seamless       Skip seamless-sea activation even if prepared
  -h, --help          Show this help
EOF
}

cmd="launch"
verbose=0
force=0
seamless="auto"
dev_args=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        launch|stage|build|install|run|hmr)
            cmd="$1"; shift ;;
        --stage-only)
            cmd="stage"; shift ;;
        --launch-installed)
            cmd="run"; shift ;;
        --settings-hmr)
            cmd="hmr"; shift ;;
        dev|--dev)
            cmd="dev"; shift; dev_args=("$@"); break ;;
        -v|--verbose)
            verbose=1; shift ;;
        --force)
            force=1; shift ;;
        --seamless)
            seamless="1"; shift ;;
        --no-seamless)
            seamless="0"; shift ;;
        -h|--help)
            usage; exit 0 ;;
        *)
            echo "Unknown argument: $1" >&2
            usage >&2
            exit 2 ;;
    esac
done

if [[ "$cmd" == "dev" ]]; then
    exec python3 "$repo/tools/dev_mode.py" "${dev_args[@]+"${dev_args[@]}"}"
fi
if [[ "$cmd" == "hmr" ]]; then
    exec python3 "$root/settings_hmr.py" "$runtime"
fi

launch_installed() {
    [[ -x "$bundle/Contents/MacOS/metal-engine" ]] || {
        echo "Staged game missing; run 'run.sh stage' first." >&2
        exit 1
    }
    export STORM_USERDATA="$root/.cache/userdata"
    export STORM_METAL_MODERN_EFFECTS="${STORM_METAL_MODERN_EFFECTS:-1}"
    export STORM_METAL_PROFILE="${STORM_METAL_PROFILE:-1}"
    export STORM_METAL_ROCKK2="${STORM_METAL_ROCKK2:-0}"
    export STORM_TRACE_DECK_WALK="${STORM_TRACE_DECK_WALK:-1}"
    export DYLD_LIBRARY_PATH="$dependency_root/d3d9/sdl2-fixed/lib"
    unset DXVK_CONFIG_FILE DXVK_WSI_DRIVER DXVK_LOG_LEVEL MVK_CONFIG_LOG_LEVEL
    printf 'Launching Metal candidate -> %s\n' "$root/.cache/launch.log"
    cd "$runtime"
    exec python3 "$repo/tools/metal_graphics_settings.py" launch "$runtime" \
        --binary "$bundle/Contents/MacOS/metal-engine" > "$root/.cache/launch.log" 2>&1
}

python3 "$repo/tools/delivery_state.py" --wait-for-idle 0

if [[ "$cmd" == "run" ]]; then
    launch_installed
fi

mkdir -p "$logs_dir"
t_start=$(python3 -c 'import time; print(f"{time.time():.3f}")')

run_step() {
    local label="$1"
    local log_file="$logs_dir/$2.log"
    shift 2
    if [[ "$verbose" == 1 ]]; then
        printf '==> %s\n' "$label"
        "$@"
    else
        if ! "$@" > "$log_file" 2>&1; then
            printf 'FAIL %s (log: %s)\n' "$label" "$log_file" >&2
            tail -n 35 "$log_file" >&2 || true
            exit 1
        fi
    fi
}

if [[ "$cmd" == "install" ]]; then
    install_args=(--wait 60)
    if [[ "$seamless" == "1" || ( "$seamless" == "auto" && -f "$root/.cache/seamless-sea/manifest.json" ) ]]; then
        install_args+=(--seamless)
    fi
    run_step "Sync gameplay" "gameplay" python3 "$repo/tools/sync_metal_gameplay.py" apply --wait 60
    run_step "Install engine" "install" bash "$root/install-engine.sh" "${install_args[@]+"${install_args[@]}"}"
    printf 'Installed engine and gameplay cleanly.\n'
    exit 0
fi

if [[ -f "$inputs/manifest.json" && ! -d "$runtime/RESOURCE/techniques" && "$cmd" != "build" ]]; then
    run_step "Restore baseline runtime" "restore-runtime" python3 "$repo/tools/restore_metal_runtime.py"
fi

t_b0=$(python3 -c 'import time; print(f"{time.time():.3f}")')
run_step "Build Metal engine" "build" "$root/build.sh"
t_b1=$(python3 -c 'import time; print(f"{time.time():.3f}")')
build_sec=$(python3 -c "print(f'{float($t_b1)-float($t_b0):.1f}s')")

if [[ "$cmd" == "build" ]]; then
    printf 'Built Metal engine (%s) -> %s\n' "$build_sec" "$bundle/Contents/MacOS/metal-engine"
    exit 0
fi

mkdir -p "$runtime" "$bundle/Contents/MacOS" "$bundle/Contents/Resources/resource"
for directory in PROGRAM RESOURCE SAVE; do
    if [[ ! -d "$runtime/$directory" ]]; then
        /bin/cp -cR "$baseline/$directory" "$runtime/"
    fi
done
for name in engine.ini options project.df; do
    if [[ ! -f "$runtime/$name" ]]; then
        /bin/cp -c "$baseline/$name" "$runtime/$name"
    fi
done
if [[ -f "$dependency_root/Corsairs.icns" ]]; then
    /bin/cp "$dependency_root/Corsairs.icns" "$bundle/Contents/Resources/Corsairs.icns"
fi
/bin/cp "$root/launch-app.sh" "$bundle/Contents/MacOS/launch"
chmod +x "$bundle/Contents/MacOS/launch"
/bin/cp "$root/update-corsairs.sh" "$bundle/Contents/Resources/update-corsairs.sh"
chmod +x "$bundle/Contents/Resources/update-corsairs.sh"
python3 "$repo/tools/build_info.py" --repo "$repo" -o "$bundle/Contents/Resources/build-info.json"
/bin/cp -cR "$root/engine/src/libs/shared_headers/include/shared" "$bundle/Contents/Resources/resource/"

use_seamless=0
if [[ "$seamless" == "1" || ( "$seamless" == "auto" && -f "$root/.cache/seamless-sea/manifest.json" ) ]]; then
    use_seamless=1
fi

# Consolidated, fingerprinted staging pass: skips unchanged asset preparation
# while re-verifying runtime output hashes so corrupted/modified files self-heal.
stage_summary=$(python3 - "$root" "$repo" "$native" "$runtime" "$bundle" "$logs_dir" "$verbose" "$force" "$use_seamless" "${STORM_METAL_MATERIALS:-0}" "${STORM_METAL_ROCKK2:-1}" <<'STAGE_PY'
import hashlib
import json
import plistlib
import re
import subprocess
import sys
import time
from pathlib import Path

root, repo, native, runtime, bundle, logs_dir = map(Path, sys.argv[1:7])
verbose = sys.argv[7] == "1"
force = sys.argv[8] == "1"
use_seamless = sys.argv[9] == "1"
mat_mode = sys.argv[10]
rock_mode = sys.argv[11]

sys.path.insert(0, str(repo / "tools"))
from delivery_state import DeliveryState, LEGACY_TECHNIQUES, transact
import sync_metal_gameplay
import seamless_sea_delivery

t0 = time.monotonic()
stamp_path = root / ".cache/stage-stamp.json"
try:
    stamps = json.loads(stamp_path.read_text()) if stamp_path.is_file() and not force else {}
except Exception:
    stamps = {}
if not isinstance(stamps, dict):
    stamps = {}

def file_sig(p: Path) -> str:
    if not p.is_file():
        return "missing"
    h = hashlib.sha256()
    h.update(p.read_bytes())
    return h.hexdigest()

def group_sig(paths, extra="") -> str:
    h = hashlib.sha256(extra.encode())
    for p in paths:
        h.update(str(p).encode())
        h.update(b"\0")
        h.update(file_sig(p).encode())
        h.update(b"\0")
    return h.hexdigest()

def run_cached(key: str, inputs, outputs, cmd):
    in_sig = group_sig(inputs, extra=key)
    prev = stamps.get(key)
    if (not force and isinstance(prev, dict) and prev.get("in") == in_sig
            and all(p.is_file() for p in outputs)
            and prev.get("out") == group_sig(outputs)):
        return False
    log_path = logs_dir / f"{key}.log"
    if verbose:
        print(f"==> {key}: {' '.join(map(str, cmd))}", file=sys.stderr)
        res = subprocess.run(cmd)
        if res.returncode != 0:
            raise SystemExit(res.returncode)
    else:
        res = subprocess.run(cmd, capture_output=True, text=True)
        log_path.write_text((res.stdout or "") + (res.stderr or ""))
        if res.returncode != 0:
            print(f"FAIL stage '{key}' (log: {log_path})", file=sys.stderr)
            tail = "\n".join(((res.stdout or "") + (res.stderr or "")).splitlines()[-30:])
            if tail:
                print(tail, file=sys.stderr)
            raise SystemExit(res.returncode)
    stamps[key] = {"in": in_sig, "out": group_sig(outputs)}
    return True

# 1. Reviewed techniques
tech_changes = {}
state = DeliveryState(runtime)
for name, known in LEGACY_TECHNIQUES.items():
    relative = Path("techniques") / name
    source = root / "engine/src" / relative
    target = runtime / "RESOURCE" / relative
    if any(path.is_symlink() for path in (source, target)):
        raise RuntimeError(f"Linked technique: {name}")
    incoming, current = source.read_bytes(), target.read_bytes()
    key = "RESOURCE/" + relative.as_posix()
    state.admit(key, current, incoming, known)
    state.track(key, incoming)
    tech_changes[target] = (current, incoming)
tech_changes[state.receipt] = state.change()
tech_written = transact(tech_changes)

# 2. Bundle Info.plist & engine.ini msaa=0
ini = runtime / "engine.ini"
s = ini.read_text()
s_new, count = re.subn(r"^msaa\s*=.*$", "msaa = 0", s, flags=re.M)
if count != 1:
    raise RuntimeError("Expected one msaa setting in engine.ini")
if s_new != s:
    ini.write_text(s_new)
plist_src = native / "Info.plist"
plist_dst = bundle / "Contents/Info.plist"
p = plistlib.loads(plist_src.read_bytes())
p.update(CFBundleExecutable="launch", CFBundleIdentifier="com.corsairs.metal-candidate", CFBundleName="Corsairs Metal")
plist_bytes = plistlib.dumps(p)
if not plist_dst.is_file() or plist_dst.read_bytes() != plist_bytes:
    plist_dst.write_bytes(plist_bytes)

# 3. Fingerprinted asset preparation & verification probes
ran_steps = 0
skipped_steps = 0

steps = [
    (f"materials-{mat_mode}",
     [root / "materials/stage.py"],
     [runtime / "RESOURCE/Textures/Ships/parus_silk.tga.tx"],
     ["python3", str(root / "materials/stage.py"), str(runtime), str(root / ".cache/material-originals"), mat_mode]),
    (f"rockk2-{rock_mode}",
     [root / "materials/rockk2-candidates/stage.py"],
     [runtime / "RESOURCE/Textures/Islands/rockK2.tga.tx"] if (runtime / "RESOURCE/Textures/Islands/rockK2.tga.tx").is_file() else [],
     ["python3", str(root / "materials/rockk2-candidates/stage.py"), str(runtime), rock_mode]),
    ("portobello-ground",
     [repo / "tools/patch_metal_portobello_ground.py", root / ".cache/portobello-ground-original.gm"],
     [runtime / "RESOURCE/MODELS/Locations/Town_PortoBello/PortoBello.gm"],
     ["python3", str(repo / "tools/patch_metal_portobello_ground.py"), "--apply-runtime", str(runtime)]),
    ("portobello-shore",
     [repo / "tools/patch_metal_portobello_shore.py", root / ".cache/portobello-town-original.gm"],
     [runtime / "RESOURCE/MODELS/Locations/Town_PortoBello/PortoBello_sb.gm"],
     ["python3", str(repo / "tools/patch_metal_portobello_shore.py"), "--apply-runtime", str(runtime)]),
    ("town-shadow-probes",
     [root / "dynamic_town_shadow_probe.py", root / "baked_static_shadow_caster_probe.py",
      root / "backend.mm", root / "engine/src/libs/geometry/src/geom_static.cpp"],
     [],
     ["python3", "-c",
      f"import subprocess,sys; "
      f"subprocess.run([sys.executable,{str(root/'dynamic_town_shadow_probe.py')!r}],check=True); "
      f"subprocess.run([sys.executable,{str(root/'baked_static_shadow_caster_probe.py')!r}],check=True)"]),
    ("branding",
     [root / "branding/stage.py"],
     [runtime / "RESOURCE/Textures/LOADING/start_logo.tga.tx"] if (runtime / "RESOURCE/Textures/LOADING/start_logo.tga.tx").is_file() else [],
     ["python3", str(root / "branding/stage.py"), str(runtime)]),
    ("phonk-music",
     [repo / "tools/prepare_phonk_music.py", repo / "src/assets/audio/manifest.json"],
     [],
     ["python3", str(repo / "tools/prepare_phonk_music.py")]),
    ("native-movies",
     [repo / "tools/prepare_native_movies.py"],
     [],
     ["python3", str(repo / "tools/prepare_native_movies.py"), "--source-root", str(runtime)]),
    ("puerto-rico-city",
     [repo / "tools/prepare_puerto_rico_city.py", repo / "tools/puerto_rico_city_blocks.py",
      repo / "src/assets/islands/puerto-rico/layout.json", repo / "src/assets/islands/puerto-rico/manifest.json",
      repo / "src/gameplay/PROGRAM/locations/init/PuertoRico.c"],
     [root / ".cache/puerto-rico-city/metrics.json"],
     ["python3", str(repo / "tools/prepare_puerto_rico_city.py"), "--source-root", str(runtime)]),
    ("legacy-sea-geometry",
     [repo / "tools/prepare_legacy_sea_geometry.py", repo / "tools/prepare_seamless_sea_assets.py",
      repo / "src/assets/islands/seamless-sea/recipe.json", repo / "src/assets/islands/seamless-sea/manifest.json",
      repo / "src/assets/islands/seamless-sea/legacy-ownership.json",
      repo / "tools/prepare_puerto_rico_city.py", repo / "tools/patch_metal_portobello_ground.py"],
     [root / ".cache/legacy-sea-geometry/RESOURCE/INI/legacy_sea_geometry.ini"],
     ["python3", str(repo / "tools/prepare_legacy_sea_geometry.py"), "--source-root", str(runtime)]),
]

for key, ins, outs, cmd in steps:
    if run_cached(key, ins, outs, cmd):
        ran_steps += 1
    else:
        skipped_steps += 1

stamp_path.write_text(json.dumps(stamps, indent=2, sort_keys=True) + "\n")

# 4. Single consolidated gameplay sync (replaces duplicate check + apply)
pending = sync_metal_gameplay.plan()
installed_res = sync_metal_gameplay.INSTALLED_APP / "Contents/Resources"
inst_pending = sync_metal_gameplay.plan(installed_res) if sync_metal_gameplay.installed_app_accessible() else {}
gp_count = len(pending) + len(inst_pending)
if pending or inst_pending:
    sync_metal_gameplay.apply(pending)

# 5. Seamless sea runtime activation (when prepared)
seamless_written = 0
if use_seamless:
    seamless_written = seamless_sea_delivery.apply_runtime(runtime, root / ".cache/build/bin/engine-1")

# 6. Graphics settings initialize
subprocess.run(["python3", str(repo / "tools/metal_graphics_settings.py"), "initialize", str(runtime)],
               check=True, capture_output=not verbose)

dt = time.monotonic() - t0
parts = [f"gameplay: {gp_count} synced", f"prep: {ran_steps} ran / {skipped_steps} cached"]
if use_seamless:
    parts.append(f"seamless: {'updated' if seamless_written else 'active'}")
print(f"{', '.join(parts)} ({dt:.1f}s)")
STAGE_PY
)

install_args=()
if [[ "$use_seamless" == 1 ]]; then
    install_args+=(--seamless)
fi
installed_app="${CORSAIRS_INSTALLED_APP:-/Applications/Corsairs Remaster.app}"
if [[ -w "$installed_app" ]] || [[ "$cmd" != "stage" ]]; then
    run_step "Install played app" "install" bash "$root/install-engine.sh" "${install_args[@]+"${install_args[@]}"}"
fi

t_end=$(python3 -c 'import time; print(f"{time.time():.3f}")')
total_sec=$(python3 -c "print(f'{max(0.0, float($t_end)-float($t_start)):.1f}s')")
printf 'Ready in %s — build %s | %s\n' "$total_sec" "$build_sec" "$stage_summary"

if [[ "$cmd" == "stage" ]]; then
    exit 0
fi
launch_installed
