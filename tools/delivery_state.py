"""Ownership and atomic delivery for Corsairs resources and the installed engine.

Receipts travel with their runtime, not with a checkout's disposable cache.
Legacy hashes admit an existing unrecorded installation once; a recorded
predecessor admits later versions without extending historical hash tables.
"""
from __future__ import annotations

import fcntl
import hashlib
import json
import shutil
import subprocess
import time
from contextlib import contextmanager
from pathlib import Path

from runtime_script_patch import atomic_write
from prepare_native_movies import movie_paths
from prepare_puerto_rico_city import paths as city_paths
from prepare_legacy_sea_geometry import paths as legacy_sea_paths
from prepare_vant_mips import PATHS as VANT_MIP_PATHS
from prepare_port_rowboat import paths as rowboat_paths
from prepare_roundhouse import paths as roundhouse_paths
from prepare_unarmed import paths as unarmed_paths
from sea_chart_albedo import TEXTURE as CHART_LAND_TEXTURE

RECEIPT = ".delivery-state.json"
ENGINE = "@engine"
TECHNIQUES = ("ship/Rope.fx", "ship/Track.fx", "new_seafoam.fx", "ship/Vant.fx", "ship/Flag.fx", "_dev/ship.fx", "weather/SunGlow.fx", "worldmap/worldmap.fx", "butterfly.fx", "sink.fx", "effects/maineffects.fx", "effects/tornado.fx", "splash.fx", "ai/balls.fx")
# Frozen admission for installations created before receipts. New deliveries
# record their predecessor automatically; do not extend these lists per release.
LEGACY_TECHNIQUES = {
    "ship/Track.fx": {"32c616fd5f1b332d314c53e40f2bf9b56beb44acc5a8fc5f9d7156cc4b24a0fc", "9d9b3c52d1192a5a4df43983b14ce0d5046141d2b2b0af7f372f76849278501f"},
    "new_seafoam.fx": {"08e337ecb450e62575f286af9441ac2f4d57afe9c1e956d71eab72e8bdcde35e", "d414cb396ecfa2ed5d16e62e83181de65714e68256830aa6a6cccfc5dd7680e3"},
    "effects/tornado.fx": {"a19dfd12fd0336db7f066961416ae11575a9f11e72aab0294055c9bac09346af"},
    "ai/balls.fx": {"c2d1f0174e8182712d00f87715030d33cb7e5b59cc97811237cb350fa7f38adb"},
    "splash.fx": {"6e82008a5b9c069c06e10f9e0bf20479bb449d0329d8b2f57270e3557bdd4224"},
    "butterfly.fx": {"7eb02244a628723bf9382a9fe90cf3cd692619ff101d55b465aad49e1f4802db"},
    "sink.fx": {"1e8573e87f7e0f9819bc2774cf44e58ed7ee80640810a46aa356a8740a230ae6"},
    "effects/maineffects.fx": {"b7d7966495cfb5c883a2cdc0b0eba81b7660ebbe0fa9850aeeaa79d3ca79982a"},
    "worldmap/worldmap.fx": {"986abc93b8d967cba222104b7ef0ea8b4813de0856a71d514845313a64490bd2", "c27ec7f9a45cfec10903d9030992824a5ee483f0218d62307cd99ed1d8de0f2b"},
    "ship/Rope.fx": {"5f0f0bef056f652515f2ef2b4b99b16f936ce30b5dd1f0417a13eec17ddbb9e1", "873feea8d12addfef10b0c6dabf106b93e88fc0574c54fb2b14e544eff887e69"},
    "ship/Vant.fx": {"00a92cad48c211d0465fccc19f2481a29310d94676b0988700357eefe566d65f"},
    "ship/Flag.fx": {"57fe50a24f6172a4ceb4dabd888e6c6b005f72e0cee39951dd3589c8360af550"},
    "_dev/ship.fx": {"e868be15c45b8b2d91489b939933b0c420669f241ac6ea5cde1c9e04465fd8e9", "092a2b5a087dd44d2e3c0eb779d167819fa672398b80189e1f05a75fffaf9621", "1629e130e608483aa5ab640d8d429d3d882810889306875ad3d9e515f87b46f9"},
    "weather/SunGlow.fx": {"326efdd05bdea7fd257b23126b3ffe64f9afbeb8eca51868f78dcf960e8a0f0c", "11abcfe7065d4f652c0204f32f048da1f1e24adf1cfe4085b3a3d3d76c5662cd", "014bbf13890f74450369f8b74269f5518356457fdbcee4be890374aeeb2b527e"},
}
LEGACY_SHARED_HEADERS = {
    "messages.h": {
        "a3904843de09a05cafd0bb4bb78766953747bdcd33175fb1bdfdc3171444dc69",
        "38bab60eeeb5cb90370f3ea4c51b9be5169555ac09df74e15debd630257125a2",
    },
    "sea_ai/script_defines.h": {
        "0810dd98c17656ed1a812d35e7e16d57e35979d35e3892137296cdf37a97b4ce",
    },
}

def audio_paths():
    manifest = Path(__file__).resolve().parents[1] / "src/assets/audio/manifest.json"
    record = json.loads(manifest.read_bytes())
    if not isinstance(record, dict) or record.get("version") != 1 or not isinstance(record.get("files"), dict):
        raise RuntimeError("Invalid audio asset manifest")
    names = tuple(record["files"])
    for name in names:
        relative = Path(name)
        if (relative.as_posix() != name or ".." in relative.parts
                or relative.parts[:2] != ("RESOURCE", "Sounds")
                or relative.suffix.lower() not in (".wav", ".mp3")):
            raise RuntimeError(f"Invalid audio asset path: {name}")
    return names

def cluster_vfx_paths():
    manifest = Path(__file__).resolve().parents[1] / "src/assets/cluster-vfx/manifest.json"
    record = json.loads(manifest.read_bytes())
    if not isinstance(record, dict) or record.get("version") != 1 or not isinstance(record.get("files"), dict):
        raise RuntimeError("Invalid cluster VFX asset manifest")
    names = tuple(record["files"])
    for name in names:
        relative = Path(name)
        if (relative.as_posix() != name or len(relative.parts) != 4
                or relative.parts[:3] != ("RESOURCE", "Textures", "PhonkVFX")
                or relative.suffix not in (".png", ".rg8")):
            raise RuntimeError(f"Invalid cluster VFX asset path: {name}")
    return names

def phonk_flag_paths():
    manifest = Path(__file__).resolve().parents[1] / "src/assets/phonk-flags/manifest.json"
    record = json.loads(manifest.read_bytes())
    if not isinstance(record, dict) or record.get("version") != 1 or not isinstance(record.get("files"), dict):
        raise RuntimeError("Invalid Phonk flag asset manifest")
    names = tuple(record["files"])
    if names != ("RESOURCE/Textures/PhonkFlags/national.tga",):
        raise RuntimeError("Invalid Phonk flag asset path")
    return names

NATIVE_RESOURCES = tuple("RESOURCE/techniques/" + name for name in TECHNIQUES) + tuple(
    "resource/shared/" + name for name in LEGACY_SHARED_HEADERS
) + (
    "public_launcher.py",
    "metal_graphics_settings.py",
    "update-corsairs.sh",
    "build-info.json",
    "RESOURCE/Textures/INTERFACES/game_menu_logo.tga.tx",
    "RESOURCE/Textures/battle_interface/mast_repair.tga.tx",
    "RESOURCE/Textures/battle_interface/fire_mode.tga.tx",
    "RESOURCE/Textures/INTERFACES/PERKS/raking_fire.tga.tx",
    "RESOURCE/Textures/INTERFACES/PERKS/heated_shot.tga.tx",
    "RESOURCE/Textures/INTERFACES/PERKS/roundhouse_kick.tga.tx",
    "RESOURCE/Textures/INTERFACES/goods.tga.tx",
    "RESOURCE/Textures/BATTLE_INTERFACE/List_icons.tga.tx",
    "RESOURCE/Textures/BATTLE_INTERFACE/LIST_ICON2.tga.tx",
    "RESOURCE/Textures/BALLS/dart.tga.tx",
    "RESOURCE/Textures/INTERFACES/Maps/map_seamless.tga.tx",
    "RESOURCE/Textures/INTERFACES/Maps/missile_marker.tga.tx",
    CHART_LAND_TEXTURE + ".tx",
    "RESOURCE/MODELS/Characters/RedBeard.gm",
    "RESOURCE/Textures/Characters/RedBeard.tga.tx",
    "RESOURCE/Textures/INTERFACES/PORTRAITS/64/face_2006.tga.tx",
    "RESOURCE/Textures/INTERFACES/PORTRAITS/128/face_2006.tga.tx",
    "RESOURCE/Textures/INTERFACES/PORTRAITS/256/face_2006.tga.tx",
    "RESOURCE/MODELS/locations/decks/hold/great_recipe_items.gm",
    "RESOURCE/MODELS/locations/decks/deck2/great_recipe_items.gm",
    "RESOURCE/MODELS/locations/decks/camp_deck/great_recipe_items.gm",
) + audio_paths() + cluster_vfx_paths() + phonk_flag_paths() + movie_paths() + city_paths() + rowboat_paths() + roundhouse_paths() + unarmed_paths() + legacy_sea_paths() + VANT_MIP_PATHS

# Files earlier versions delivered and this one no longer ships. Receipts of
# existing installations still name them; the full gameplay sync deletes them.
RETIRED_RESOURCES = {
    "RESOURCE/MODELS/Characters/Putin.gm":
        "59f2d10900c0352f8f03f2d56b679208b816c10a1bdd3ddba11cfe66a6c72cd6",
    "RESOURCE/MODELS/Characters/Putin_mush.gm":
        "6a911be56a356c0dc75583162e67e46153a65a5b87661557f4f9272e5dc67d5e",
    "RESOURCE/Textures/Characters/Putin.tga.tx":
        "8bb3d9115c95011b3cef188e584c8e61cb88190a74c4cc2b1dd2315ff977a728",
}


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def safe_path(root: Path, relative: Path = Path()) -> Path:
    if relative.is_absolute() or ".." in relative.parts:
        raise RuntimeError(f"Invalid delivery path: {relative}")
    target = root / relative
    for path in (target, *target.parents):
        if path.is_symlink():
            raise RuntimeError(f"Linked delivery path: {path}")
    return target


class DeliveryState:
    def __init__(self, resources: Path, app: Path | None = None):
        self.resources, self.app = resources, app
        if app is not None and resources != app / "Contents/Resources":
            raise RuntimeError("Delivery resources do not belong to the app.")
        self.receipt = safe_path(resources, Path(RECEIPT))
        self.before = self.receipt.read_bytes() if self.receipt.exists() else None
        record = json.loads(self.before) if self.before is not None else {"version": 1, "files": {}}
        if (not isinstance(record, dict) or set(record) != {"version", "files"}
                or type(record["version"]) is not int or record["version"] != 1
                or not isinstance(record["files"], dict)):
            raise RuntimeError("Unsupported delivery receipt; no files changed.")
        self.files = record["files"]
        for name, row in self.files.items():
            self.path(name)
            if not isinstance(row, dict) or set(row) not in ({"sha256", "owner"}, {"sha256", "owner", "source"}):
                raise RuntimeError(f"Invalid delivery record: {name}")
            if "source" in row:
                self.source_name(row["source"])
            sha = row["sha256"]
            if (not isinstance(sha, str) or len(sha) != 64
                    or any(c not in "0123456789abcdef" for c in sha)
                    or row["owner"] not in ("stage", "development")):
                raise RuntimeError(f"Invalid delivery record: {name}")

    def path(self, name: str) -> Path:
        if name == ENGINE:
            if self.app is None:
                raise RuntimeError("A resource runtime cannot own an engine.")
            return safe_path(self.app, Path("Contents/MacOS/metal-engine"))
        relative = Path(name)
        parts = relative.parts
        content = (len(parts) > 1 and parts[0] == "PROGRAM"
                   and relative.suffix.lower() in (".c", ".h", ".txt")) or (
            len(parts) > 2 and parts[:2] == ("RESOURCE", "INI")) or (
            len(parts) > 2 and parts[:2] == ("RESOURCE", "techniques")
            and relative.suffix.lower() == ".fx") or (
            len(parts) == 3 and parts[:2] == ("RESOURCE", "Particles")
            and relative.suffix.lower() == ".xps") or (
            len(parts) == 4 and parts[:3] in (
                ("RESOURCE", "MODELS", "SeamlessSea"),
                ("RESOURCE", "MODELS", "SeamlessSeaChart"))
            and relative.suffix.lower() == ".gm") or (
            len(parts) == 4 and parts[:3] == ("RESOURCE", "foam", "SeamlessSea")
            and relative.suffix.lower() in (".ini", ".tga", ".zap", ".aifg")) or (
            name == "RESOURCE/MODELS/WorldMap/islands/islands_patch.ptc")
        if relative.as_posix() != name or (
                name not in NATIVE_RESOURCES and name not in RETIRED_RESOURCES and not content):
            raise RuntimeError(f"Outside managed delivery scope: {name}")
        return safe_path(self.resources, relative)

    def admit(self, name: str, current: bytes | None, incoming: bytes, legacy=(),
              development: bool = False, create: bool = False, repair_missing: bool = False) -> None:
        self.path(name)
        row = self.files.get(name)
        if current is None:
            if row is not None and create and repair_missing and row['owner'] == 'stage' and digest(incoming) == row['sha256']:
                return
            if row is not None or not create:
                raise RuntimeError(f"Missing delivered file: {name}; no files changed.")
            return
        if row is not None:
            if digest(current) != row["sha256"]:
                raise RuntimeError(f"Unknown delivered-file edit: {name}; no files changed.")
            if row["owner"] == "development" and current != incoming and not development:
                raise RuntimeError(f"Active development edit: {name}; promote or revert it first.")
        elif current != incoming and digest(current) not in legacy:
            raise RuntimeError(f"Unrecognized legacy delivery: {name}; no files changed.")

    def retire(self) -> dict[str, bytes]:
        """Drop retired files from the receipt; return the ones still to delete."""
        present = {}
        for name, known in RETIRED_RESOURCES.items():
            target = self.path(name)
            row = self.files.pop(name, None)
            if not target.is_file():
                continue
            current = target.read_bytes()
            if digest(current) not in {known, row["sha256"] if row else known}:
                raise RuntimeError(f"Unknown delivered-file edit: {name}; no files changed.")
            present[name] = current
        return present

    @staticmethod
    def source_name(source: str) -> None:
        if (not isinstance(source, str) or not source or len(source) > 512
                or "\0" in source or Path(source).is_absolute() or ".." in Path(source).parts
                or Path(source).as_posix() != source):
            raise RuntimeError("Invalid delivered source identity")

    def track(self, name: str, incoming: bytes, owner: str = "stage", source: str | None = None) -> None:
        self.path(name)
        if owner not in ("stage", "development"):
            raise RuntimeError(f"Invalid delivery owner: {owner}")
        source = self.files.get(name, {}).get("source") if source is None else source
        self.files[name] = {"sha256": digest(incoming), "owner": owner}
        if source is not None:
            self.source_name(source)
            self.files[name]["source"] = source

    def change(self) -> tuple[bytes | None, bytes]:
        record = {"version": 1, "files": self.files}
        return self.before, (json.dumps(record, indent=2, sort_keys=True) + "\n").encode()


def engine_process_running() -> bool:
    try:
        result = subprocess.run(["ps", "-axo", "comm="], capture_output=True, text=True, check=True)
    except PermissionError:
        return False
    return any(line.rstrip().endswith(("/metal-engine", "/native-engine", "/engine-1", "engine.exe"))
               for line in result.stdout.splitlines())


def wait_for_retry(deadline: float, message: str) -> None:
    remaining = deadline - time.monotonic()
    if remaining <= 0:
        raise RuntimeError(message)
    time.sleep(min(1, remaining))


def require_idle(wait_seconds: int = 0) -> None:
    deadline = time.monotonic() + wait_seconds
    while engine_process_running():
        wait_for_retry(deadline, "Close the game before changing installed content.")


@contextmanager
def player_guard(app: Path, require_initialized: bool = False, *, wait_seconds: int = 0):
    # Keep state resolution and the lock protocol owned by the played launcher.
    path = safe_path(app, Path("Contents/Resources/public_launcher.py"))
    namespace = {"__file__": str(path), "__name__": "corsairs_delivery_player_owner"}
    exec(compile(path.read_bytes(), str(path), "exec"), namespace)
    user_dir = namespace["resolve_user_dir"]()
    if not safe_path(user_dir).is_dir():
        if require_initialized:
            raise RuntimeError("Player state is not initialized; open the installed app first.")
        user_dir.mkdir(parents=True, exist_ok=True)
    deadline = time.monotonic() + wait_seconds
    while True:
        with safe_path(user_dir, Path(".launch.lock")).open("a+b") as lock:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                message = "Installed app is running or staging; no files changed."
            else:
                if not engine_process_running():
                    yield
                    return
                message = "Close the game before changing installed content."
        wait_for_retry(deadline, message)


def seal_app(app: Path) -> None:
    # These disposable bundled-Python caches are excluded by the exporter.
    frameworks = app / "Contents/Frameworks"
    if frameworks.is_dir():
        for pycache in sorted(frameworks.rglob("__pycache__")):
            shutil.rmtree(pycache)
        for stale in sorted(frameworks.rglob("*.pyc")):
            stale.unlink()
    subprocess.run(["codesign", "--force", "-s", "-", str(app)], check=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", str(app)], check=True)


def transact(changes: dict[Path, tuple[bytes | None, bytes | None]], app: Path | None = None,
             verify=None, writer=None) -> int:
    """Preflight the whole batch, then restore only still-owned bytes on failure.

    A change whose new bytes are None deletes the file.
    """
    def read(path):
        safe_path(path.parent, Path(path.name))
        return path.read_bytes() if path.exists() else None

    for path, (before, _) in changes.items():
        if read(path) != before:
            raise RuntimeError(f"Concurrent delivery change: {path}; no files changed.")
    written = []
    write = atomic_write if writer is None else writer
    try:
        for path, (before, after) in changes.items():
            if read(path) != before:
                raise RuntimeError(f"Concurrent delivery change: {path}")
            if before != after:
                if after is None:
                    path.unlink()
                else:
                    write(path, after)
                written.append(path)
        for path, (_, after) in changes.items():
            if read(path) != after:
                raise RuntimeError(f"Delivery verification failed: {path}")
        if verify is not None:
            verify()
        if app is not None and any(path.is_relative_to(app) for path in written):
            seal_app(app)
    except BaseException as error:
        failures = []
        for path in reversed(written):
            try:
                before, after = changes[path]
                if read(path) != after:
                    raise RuntimeError(f"Concurrent change prevents delivery rollback: {path}")
                if before is None:
                    path.unlink()
                else:
                    write(path, before)
            except (OSError, RuntimeError) as rollback_error:
                failures.append(str(rollback_error))
        if app is not None and any(path.is_relative_to(app) for path in written) and not failures:
            try:
                seal_app(app)
            except (OSError, subprocess.CalledProcessError) as rollback_error:
                failures.append(f"Could not restore bundle signature: {rollback_error}")
        if failures:
            raise RuntimeError(f"{error}; delivery rollback incomplete: {'; '.join(failures)}") from error
        raise
    return len(written)


def record_export(app: Path, content: dict[str, bytes] | None = None, sources=None) -> None:
    """Record fresh produced bytes after nested signing, before the outer seal."""
    resources = app / "Contents/Resources"
    state = DeliveryState(resources, app)
    if state.before is not None:
        raise RuntimeError("Export destination already has delivery state.")
    for name in (*NATIVE_RESOURCES, ENGINE):
        target = state.path(name)
        if name in (CHART_LAND_TEXTURE + ".tx", "build-info.json") and not target.exists():
            continue
        state.track(name, target.read_bytes())
    for name, incoming in (content or {}).items():
        current = state.path(name).read_bytes()
        if current != incoming:
            raise RuntimeError(f"Stale exported gameplay source: {name}")
        state.track(name, current, source=(sources or {}).get(name))
    if (resources / "RESOURCE/INI/seamless_sea.ini").is_file():
        for fixed_rel in ("RESOURCE/INI/seamless_sea.ini", "RESOURCE/MODELS/WorldMap/islands/islands_patch.ptc"):
            fp = state.path(fixed_rel)
            if fp.is_file():
                state.track(fixed_rel, fp.read_bytes())
        for folder_rel, exts in (
            ("RESOURCE/MODELS/SeamlessSea", (".gm",)),
            ("RESOURCE/MODELS/SeamlessSeaChart", (".gm",)),
            ("RESOURCE/foam/SeamlessSea", (".ini", ".tga", ".zap", ".aifg")),
        ):
            folder = resources / folder_rel
            if folder.is_dir():
                for child in sorted(folder.iterdir()):
                    if child.is_file() and not child.is_symlink() and child.suffix.lower() in exts:
                        rel = child.relative_to(resources).as_posix()
                        state.track(rel, child.read_bytes())
    atomic_write(state.receipt, state.change()[1])


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="Check whether the game engine is stopped.")
    parser.add_argument("--wait-for-idle", type=int, required=True, metavar="SECONDS")
    args = parser.parse_args()
    if args.wait_for_idle < 0:
        parser.error("--wait-for-idle requires non-negative seconds")
    try:
        require_idle(args.wait_for_idle)
    except (RuntimeError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
