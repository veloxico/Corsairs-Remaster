#!/usr/bin/env python3
"""Silent Metal fly-through from a fresh game. Select a control scenario for copied-save profiling."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import os
import re
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path

from delivery_state import engine_process_running
from metal_storage import diagnostic_run, ensure_space, maintain
import metal_graphics_settings as settings
import metal_tour as tour

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "experiments/native-metal"
APP = Path("/Applications/Corsairs Remaster.app")
STAGED_APP = NATIVE / ".cache/CorsairsMetal.app"
STAGED_RUNTIME = NATIVE / ".cache/runtime"
DEFAULT_PLAYER_DIR = Path.home() / "Library/Application Support/Iddictive Corsairs"
DEFAULT_SAVE_REL = Path("SAVE/Кампот/Пуэрто-Рико - море")
DEFAULT_PROFILE_OPTIONS_REL = Path("SAVE/Кампот/options/options")

TARGET_WIDTH = 2056
TARGET_HEIGHT = 1329

HOTSPOT_PATTERNS = {
    "CoreImpl::Run": re.compile(r"\bCoreImpl::Run\("),
    "CoreImpl::ProcessExecute": re.compile(r"\bCoreImpl::ProcessExecute\("),
    "CoreImpl::ProcessRealize": re.compile(r"\bCoreImpl::ProcessRealize\("),
    "SEA::EnvMap_Render": re.compile(r"\bSEA::EnvMap_Render\("),
    "SEA::Realize": re.compile(r"\bSEA::Realize\("),
    "SEA::Execute": re.compile(r"\bSEA::Execute\("),
    "RAIN::Realize": re.compile(r"\bRAIN::Realize\("),
    "RAIN::Execute": re.compile(r"\bRAIN::Execute\("),
    "SKY::Realize": re.compile(r"\bSKY::Realize\("),
    "LIGHTNING::Realize": re.compile(r"\bLIGHTNING::Realize\("),
    "PARTICLES::Execute": re.compile(r"\bPARTICLES::Execute\("),
    "PARTICLES::Realize": re.compile(r"\bPARTICLES::Realize\("),
    "TOUCH::TouchIsland": re.compile(r"\bTOUCH::TouchIsland\("),
    "ISLAND::IsIntersectIsland": re.compile(r"\b(?:ISLAND|TOUCH)::[A-Za-z0-9_]*IsIntersectIsland"),
    "Sailors::Realize": re.compile(r"\bSailors::Realize\("),
    "Sailors::Execute": re.compile(r"\bSailors::Execute\("),
    "SHIP::Realize": re.compile(r"\bSHIP::Realize\("),
    "SHIP::Execute": re.compile(r"\bSHIP::Execute\("),
    "SHIP::DrawPhonkLaser": re.compile(r"\bSHIP::DrawPhonkLaser\("),
    "SHIP_CUT_FRAGMENTS": re.compile(r"\bSHIP_CUT_FRAGMENTS::"),
    "PhonkOrdnance": re.compile(r"UpdatePhonkOrdnance|DrawPhonkOrdnance"),
    "SAIL::Realize": re.compile(r"\bSAIL::Realize\("),
    "SAIL::Execute": re.compile(r"\bSAIL::Execute\("),
    "ISLAND::Realize": re.compile(r"\bISLAND::Realize\("),
    "ROPE::Realize": re.compile(r"\bROPE::Realize\("),
    "ShipTrack::Execute": re.compile(r"\bShipTracks::ShipTrack::Execute\("),
    "ShipTracks::Realize": re.compile(r"\bShipTracks::Realize\("),
    "storm_metal::Draw": re.compile(r"\(anonymous namespace\)::Device::Draw"),
    "storm_metal::Present": re.compile(r"\(anonymous namespace\)::Device::Present\("),
    "storm_metal::flushOrdnanceVfx": re.compile(r"flushOrdnanceVfx"),
    "AIBalls::Execute": re.compile(r"\bAIBalls::Execute\("),
    "SHIP::ApplyHullProjectileImpact": re.compile(r"\bSHIP::ApplyHullProjectileImpact\("),
    "SHIP::PollPhonkLaserWork": re.compile(r"\bSHIP::PollPhonkLaserWork\("),
    "GEOM::Draw": re.compile(r"\bGEOM::Draw\("),
}

WORKER_PATTERNS = {
    "GEOM::PollHullRebuild": re.compile(r"GEOM::PollHullRebuild"),
    "GEOM::CutByLaser": re.compile(r"GEOM::CutByLaser"),
    "SHIP::StartPhonkLaserWork": re.compile(r"SHIP::StartPhonkLaserWork"),
    "storm_geom_hull::prepare": re.compile(r"storm_geom_hull::prepare"),
    "storm_ship_laser::timberSectionCaps": re.compile(r"timberSectionCaps"),
    "convex::prepare": re.compile(r"storm::ship::material::convex::prepare"),
    "convex::reconnect": re.compile(r"storm::ship::material::convex::reconnect"),
    "convex::touching": re.compile(r"storm::ship::material::convex::touching"),
    "convex::clip": re.compile(r"storm::ship::material::convex::clip"),
    "linearSplit": re.compile(r"storm_ship_laser::linearSplit"),
    "mi_new": re.compile(r"\bmi_new\b"),
    "_platform_memmove": re.compile(r"\b_platform_memmove\b"),
}


def sha256_file(path: Path) -> str | None:
    if not path.is_file():
        return None
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def snapshot_player_hashes(player_dir: Path, save_path: Path) -> dict[str, str | None]:
    targets = {
        "save": save_path,
        "profile_options": player_dir / DEFAULT_PROFILE_OPTIONS_REL,
        "root_options": player_dir / "options",
        "metal_graphics": player_dir / "metal_graphics",
        "engine_ini": player_dir / "engine.ini",
    }
    return {name: sha256_file(path) for name, path in targets.items()}


def nearest_rank(sorted_vals: list[float], q: float) -> float:
    if not sorted_vals:
        return 0.0
    rank = math.ceil(q * len(sorted_vals))
    idx = max(0, min(len(sorted_vals) - 1, rank - 1))
    return sorted_vals[idx]


def summarize_distribution(values: list[float]) -> dict[str, float]:
    if not values or not all(math.isfinite(x) for x in values):
        raise ValueError("missing or invalid timing population")
    ordered = sorted(values)
    mean_val = statistics.mean(ordered)
    return {
        "count": len(ordered),
        "mean": mean_val,
        "p50": nearest_rank(ordered, 0.50),
        "median": statistics.median(ordered),
        "p95": nearest_rank(ordered, 0.95),
        "p99": nearest_rank(ordered, 0.99),
        "max": ordered[-1],
    }


def resolve_binary(installed: bool) -> tuple[Path, Path | None]:
    if installed:
        binary = APP / "Contents/MacOS/metal-engine"
        if not binary.is_file():
            raise RuntimeError(f"installed engine missing: {binary}")
        return binary, None
    binary = STAGED_APP / "Contents/MacOS/metal-engine"
    if not binary.is_file():
        raise RuntimeError(f"staged engine missing (run experiments/native-metal/run.sh --stage-only): {binary}")
    inputs_manifest = NATIVE / "inputs/manifest.json"
    if inputs_manifest.is_file():
        sdl_lib = NATIVE / "inputs/native/d3d9/sdl2-fixed/lib"
    else:
        sdl_lib = ROOT / "experiments/native-storm/.cache/d3d9/sdl2-fixed/lib"
    return binary, sdl_lib if sdl_lib.is_dir() else None


def write_metal_graphics_config(run_dir: Path, args: argparse.Namespace) -> None:
    if getattr(args, "match_player_graphics", False):
        player_cfg = Path(args.player_dir) / "metal_graphics"
        if not player_cfg.is_file():
            raise FileNotFoundError(f"--match-player-graphics requested, but {player_cfg} does not exist")
        raw_lines = player_cfg.read_text(encoding="utf-8", errors="replace").splitlines()
        overrides = {
            "resolution": str(settings.CURRENT_RESOLUTION),
            "resolution_width": str(TARGET_WIDTH),
            "resolution_height": str(TARGET_HEIGHT),
            "display_width": str(TARGET_WIDTH),
            "display_height": str(TARGET_HEIGHT),
        }
        out_lines = []
        seen = set()
        for line in raw_lines:
            if "=" in line:
                k, _ = line.split("=", 1)
                k = k.strip()
                if k in overrides:
                    out_lines.append(f"{k}={overrides[k]}")
                    seen.add(k)
                    continue
            out_lines.append(line)
        for k, v in overrides.items():
            if k not in seen:
                out_lines.append(f"{k}={v}")
        if getattr(args, "tour_stage", None):
            out_lines.append("particle_budget=3")
        (run_dir / "metal_graphics").write_text("\n".join(out_lines) + "\n", encoding="utf-8")
        return
    lines = [
        f"dynamic_lighting={int(args.dynamic_lighting)}",
        f"shadow_quality={args.shadow_quality}",
        f"modern_water={int(args.modern_water)}",
        f"modern_lighting={int(args.modern_lighting)}",
        f"cinematic={int(args.cinematic)}",
        f"light_shafts={int(args.light_shafts)}",
        f"dynamic_sky={int(args.dynamic_sky)}",
        f"antialiasing={1 if args.aa_mode else 0}",
        f"upscaling={args.upscaling}",
        f"vsync={args.vsync}",
        f"full_screen={args.fullscreen}",
        f"resolution={settings.CURRENT_RESOLUTION}",
        f"resolution_width={TARGET_WIDTH}",
        f"resolution_height={TARGET_HEIGHT}",
        f"display_width={TARGET_WIDTH}",
        f"display_height={TARGET_HEIGHT}",
        f"antialiasing_mode={args.aa_mode}",
    ]
    if getattr(args, "tour_stage", None):
        lines.append("particle_budget=3")
    (run_dir / "metal_graphics").write_text("\n".join(lines) + "\n", encoding="utf-8")


def patch_engine_ini(run_dir: Path, runtime_root: Path, args: argparse.Namespace) -> None:
    source_ini = runtime_root / "engine.ini"
    if not source_ini.is_file():
        raise RuntimeError(f"runtime engine.ini missing: {source_ini}")
    raw = source_ini.read_text(encoding="utf-8-sig").replace("\r\n", "\n")
    section_match = re.search(r"(?m)^\s*\[", raw)
    global_part = raw[:section_match.start()] if section_match else raw
    rest_part = raw[section_match.start():] if section_match else ""

    passage = args.scenario == "tour"
    updates = {
        "program_directory": "PROGRAM" if passage else ".",
        "run": "seadogs.c" if passage else "bench_boot.c",
        "max_fps": str(args.max_fps),
        "run_in_background": "1",
        "sound_in_background": "1" if not args.show else "0",
        "logs": "0",
        "full_screen": str(args.fullscreen),
        "screen_x": str(TARGET_WIDTH),
        "screen_y": str(TARGET_HEIGHT),
        "vsync": str(args.vsync),
        "msaa": "0",
    }
    for key, val in updates.items():
        global_part, count = re.subn(
            rf"(?m)^{re.escape(key)}\s*=.*$", f"{key} = {val}", global_part
        )
        if count == 0:
            if global_part and not global_part.endswith("\n"):
                global_part += "\n"
            global_part += f"{key} = {val}\n"
    (run_dir / "engine.ini").write_text(global_part + rest_part, encoding="utf-8")
    settings.initialize_record(run_dir)
    settings.apply_engine(run_dir)


def overlay_program(run_dir: Path, runtime_program: Path) -> tuple[Path, bytes]:
    overlay_prog = run_dir / "PROGRAM"
    overlay_prog.mkdir(parents=True, exist_ok=True)
    for entry in runtime_program.iterdir():
        if entry.name == "seadogs.c":
            continue
        (overlay_prog / entry.name).symlink_to(entry, target_is_directory=entry.is_dir())

    seadogs_bytes = (runtime_program / "seadogs.c").read_bytes()
    return overlay_prog, seadogs_bytes


def create_salvo_program_overlay(
    run_dir: Path,
    runtime_program: Path,
    enable_phonk: bool = False,
    enable_storm_mayhem: bool = False,
    hour: int | None = None,
    time_only: bool = False,
    flight: str = "",
    passage: bool = False,
) -> None:
    overlay_prog, seadogs_bytes = overlay_program(run_dir, runtime_program)
    if passage:
        patched = tour.passage_program(seadogs_bytes)
        groups = ("PassageFleet",)
    else:
        marker = b"SaveStartGameParam();"
        if seadogs_bytes.count(marker) != 1:
            raise RuntimeError("expected unique SaveStartGameParam(); marker in runtime PROGRAM/seadogs.c")
        patched = seadogs_bytes.replace(marker, marker + b"\r\n\tSalvoBench_OnLoad();", 1)
        groups = ("egroup__wdm_enc_36", "egroup__wdm_enc_1")
    relocate = "\n".join(f'\t\tSalvoBench_RelocateEnemyGroup("{name}", px, pz, pay, {i});'
                         for i, name in enumerate(groups))

    phonk_setup = """
\t\tif (!SeaPhonk_IsActive())
\t\t{
\t\t\tSeaPhonk_Toggle();
\t\t}
\t\tSeaPhonk_SetActive(true);
\t\tpchar.SeaPhonk.Active = true;
""" if (enable_phonk or enable_storm_mayhem) else """
\t\tif (SeaPhonk_IsActive())
\t\t{
\t\t\tSeaPhonk_Toggle();
\t\t}
\t\tif (CheckAttribute(&Sea, "Phonk.Active") && sti(Sea.Phonk.Active) != 0)
\t\t{
\t\t\tSeaPhonk_SetActive(false);
\t\t}
\t\tif (IsEntity(pchar))
\t\t{
\t\t\tpchar.SeaPhonk.Active = false;
\t\t}
"""
    storm_init = """
\t\tWhr_RequestWeather(1.0, 1.0, 30.0, -1.0, true, true);
\t\tSetNextWeather("Storm02");
\t\tWeatherParams.Storm = true;
\t\tWeatherParams.Tornado = true;
\t\tWeatherParams.Rain = true;
\t\tWhr_UpdateWeather();
\t\tWhr_RequestWeather(1.0, 1.0, 30.0, -1.0, true, true);
\t\tSea.MaxSeaHeight = 200.0;
\t\tSea.isDone = "";
\t\tSea.Phonk.Weapon = 7;
\t\tSea.Phonk.PerfBenchFire = 1;
\t\tSea.Phonk.MissileType = 3;
\t\tSea.Phonk.MissileWarhead = 0;
\t\tSea.Phonk.MissileHoming = 1;
\t\tSea.Phonk.NuclearWarheads = 4;
\t\tSea.Phonk.NuclearPowerLimit = 5;
\t\tSea.Phonk.NuclearInterval = 0.25;
""" if enable_storm_mayhem else ""

    enemy_phonk_reg = """
\t\t\tif (IsCompanion(ch))
\t\t\t{
\t\t\t\tch.PhonkTestOwner = 1;
\t\t\t\tch.PhonkTest.Custom = 1;
\t\t\t\tch.PhonkTest.Volley = 3;
\t\t\t\tch.PhonkTest.CooldownMin = 1.5;
\t\t\t\tch.PhonkTest.CooldownMax = 2.8;
\t\t\t\tch.PhonkTest.MissileType = 3;
\t\t\t\tch.PhonkTest.Warhead = 5;
\t\t\t\tch.PhonkTest.DefenseEnabled = 1;
\t\t\t\tch.PhonkTest.AirDefenseType = 2;
\t\t\t\tch.PhonkTest.DefenseMax = 6;
\t\t\t\tch.PhonkTest.DefensePerTarget = 3;
\t\t\t\tsBenchKey = "c" + cIdx;
\t\t\t\tSea.Phonk.TestAllies.(sBenchKey) = 1;
\t\t\t}
\t\t\telse
\t\t\t{
\t\t\t\tch.PhonkTestOwner = 1;
\t\t\t\tch.PhonkTest.Custom = 1;
\t\t\t\tch.PhonkTest.Volley = 5;
\t\t\t\tch.PhonkTest.CooldownMin = 1.0;
\t\t\t\tch.PhonkTest.CooldownMax = 2.0;
\t\t\t\tch.PhonkTest.MissileType = 3;
\t\t\t\tch.PhonkTest.Warhead = 5;
\t\t\t\tch.PhonkTest.DefenseEnabled = 1;
\t\t\t\tch.PhonkTest.AirDefenseType = 2;
\t\t\t\tch.PhonkTest.DefenseMax = 6;
\t\t\t\tch.PhonkTest.DefensePerTarget = 3;
\t\t\t\tsBenchKey = "c" + cIdx;
\t\t\t\tSea.Phonk.TestEnemies.(sBenchKey) = 1;
\t\t\t}
""" if enable_storm_mayhem or passage else ""

    hp_min_ratio = "0.12" if enable_storm_mayhem else "0.60"
    hp_restore_ratio = "0.42" if enable_storm_mayhem else "1.00"
    cannon_cadence = "10" if enable_storm_mayhem else "12"
    warhead_cycle = """
\tif (iSalvoBenchFrame == 180)
\t{
\t\tif (!SeaPhonk_IsSubmarine()) SeaPhonk_ToggleSubmarine();
\t}
\tif (iSalvoBenchFrame == 280)
\t{
\t\tWhr_LoadNextWeather(1);
\t}
\tif (iSalvoBenchFrame == 360)
\t{
\t\tif (SeaPhonk_IsSubmarine()) SeaPhonk_ToggleSubmarine();
\t\tWhr_RequestWeather(1.0, 1.0, 30.0, -1.0, true, true);
\t\tSetNextWeather("Storm02");
\t\tWeatherParams.Storm = true;
\t\tWeatherParams.Tornado = true;
\t\tWeatherParams.Rain = true;
\t\tWhr_UpdateWeather();
\t\tWhr_RequestWeather(1.0, 1.0, 30.0, -1.0, true, true);
\t\tSea.MaxSeaHeight = 200.0;
\t\tSea.isDone = "";
\t}
\tif (iSalvoBenchFrame % 90 == 0)
\t{
\t\tint whPhase = (iSalvoBenchFrame / 90) % 4;
\t\tif (whPhase == 0) Sea.Phonk.MissileWarhead = 0;
\t\telse if (whPhase == 1) Sea.Phonk.MissileWarhead = 2;
\t\telse if (whPhase == 2) Sea.Phonk.MissileWarhead = 4;
\t\telse Sea.Phonk.MissileWarhead = 5;
\t}
\tif (!bWeatherIsStorm && (iSalvoBenchFrame < 280 || iSalvoBenchFrame > 360))
\t{
\t\tWhr_RequestWeather(1.0, 1.0, 30.0, -1.0, true, true);
\t}
""" if enable_storm_mayhem else ""

    skip_companion_in_reg = "" if enable_storm_mayhem else "\t\t\tif (IsCompanion(ch) || LAi_IsDead(ch)) continue;"
    if_companion_guard = "\t\t\tif (LAi_IsDead(ch)) continue;\n\t\t\tif (!IsCompanion(ch)) {\n" if enable_storm_mayhem else ""
    close_companion_guard = "\n\t\t\t}" if enable_storm_mayhem else ""

    hour_setup = "" if hour is None else f"\tSetCurrentTime({hour}, 0);\n\tWhr_UpdateWeather();\n"
    if flight:
        time_only_guard = "\tiSalvoBenchFrame++;\n" + tour.commands() + "\n\treturn;\n"
    elif time_only:
        time_only_guard = (
            "\tif (iSalvoBenchInit == 0)\n\t{\n\t\tiSalvoBenchInit = 1;\n"
            + hour_setup + "\t}\n\treturn;\n"
        )
    else:
        time_only_guard = ""

    salvo_code = """
int iSalvoBenchInit = 0;
int iSalvoBenchFrame = 0;
int iSalvoBenchSalvos = 0;

void SalvoBench_OnLoad()
{
\tiSalvoBenchInit = 0;
\tiSalvoBenchFrame = 0;
\tiSalvoBenchSalvos = 0;
__HOUR_SETUP__\tSetEventHandler("frame", "SalvoBench_Frame", 0);
}

void SalvoBench_RelocateEnemyGroup(string groupName, float px, float pz, float pay, int slot)
{
\tfloat cosA = cos(pay);
\tfloat sinA = sin(pay);
\tfloat tx = px;
\tfloat tz = pz;
\tfloat dx[8];
\tfloat dz[8];
\tdx[0] = -220.0 * cosA; dz[0] = 220.0 * sinA;
\tdx[1] = 220.0 * cosA; dz[1] = -220.0 * sinA;
\tdx[2] = -240.0 * cosA - 160.0 * sinA; dz[2] = 240.0 * sinA - 160.0 * cosA;
\tdx[3] = 240.0 * cosA - 160.0 * sinA; dz[3] = -240.0 * sinA - 160.0 * cosA;
\tdx[4] = -250.0 * sinA; dz[4] = -250.0 * cosA;
\tdx[5] = 250.0 * sinA; dz[5] = 250.0 * cosA;
\tdx[6] = -300.0 * cosA; dz[6] = 300.0 * sinA;
\tdx[7] = 300.0 * cosA; dz[7] = -300.0 * sinA;

\tbool placed = false;
\tint startIdx = (slot * 2) % 8;
\tfor (int k = 0; k < 8; k++)
\t{
\t\tint idx = (startIdx + k) % 8;
\t\tfloat candX = px + dx[idx];
\t\tfloat candZ = pz + dz[idx];
\t\tif (SendMessage(&AISea, "lff", AI_MESSAGE_TEST_SPAWN_POSITION, candX, candZ))
\t\t{
\t\t\ttx = candX;
\t\t\ttz = candZ;
\t\t\tplaced = true;
\t\t\tbreak;
\t\t}
\t}
\tif (!placed)
\t{
\t\ttx = px + dx[startIdx];
\t\ttz = pz + dz[startIdx];
\t}
\tSendMessage(&AISea, "lsfff", AI_MESSAGE_RELOCATE_GROUP, groupName, tx, tz, pay);
}

void SalvoBench_Frame()
{
\tif (!bSeaActive || !bSeaLoaded || bSeaReloadStarted || !IsEntity(&Sea) || !IsEntity(&AISea)) return;
__TIME_ONLY_GUARD__\tint pIdx = GetMainCharacterIndex();
\tint i, cIdx;
\tref ch;
\tfloat maxHp;
\tstring sBenchKey;

\tif (iSalvoBenchInit == 0)
\t{
\t\tiSalvoBenchInit = 1;
__HOUR_FRAME_SETUP____PHONK_SETUP__
__STORM_INIT__
\t\tpchar.DebugCheats.InstantCannonReload = 1;
\t\tpchar.DebugCheats.UnlimitedAmmo = 1;
\t\tLAi_SetImmortal(pchar, false);

\t\tfloat px = stf(pchar.Ship.Pos.x);
\t\tfloat pz = stf(pchar.Ship.Pos.z);
\t\tfloat pay = stf(pchar.Ship.Ang.y);
__RELOCATE__

\t\tfor (i = 0; i < iNumShips; i++)
\t\t{
\t\t\tcIdx = Ships[i];
\t\t\tif (cIdx < 0 || cIdx == pIdx) continue;
\t\t\tch = GetCharacter(cIdx);
__SKIP_COMPANION__
__ENEMY_PHONK_REG__
__IF_COMPANION_GUARD__
\t\t\tDeleteAttribute(ch, "AlwaysFriend");
\t\t\tDeleteAttribute(ch, "Coastal_Captain");
\t\t\tDeleteAttribute(ch, "ShipEnemyDisable");
\t\t\tch.NoSurrender = true;
\t\t\tch.DebugCheats.InstantCannonReload = 1;
\t\t\tch.DebugCheats.UnlimitedAmmo = 1;
\t\t\tLAi_SetImmortal(ch, false);
\t\t\tmaxHp = GetCharacterShipHP(ch);
\t\t\tif (maxHp > 0.0) ch.Ship.HP = maxHp * __HP_RESTORE__;
\t\t\tSetCharacterRelationBoth(cIdx, pIdx, RELATION_ENEMY);
\t\t\tif (CheckAttribute(ch, "SeaAI.Group.Name"))
\t\t\t{
\t\t\t\tGroup_SetEnemyToCharacter(ch.SeaAI.Group.Name, pIdx);
\t\t\t}
\t\t\tShip_SetTaskAttack(PRIMARY_TASK, cIdx, pIdx);
\t\t\tShip_SetTaskAttack(SECONDARY_TASK, cIdx, pIdx);
\t\t\tShip_SetSailState(cIdx, 0.5);
__CLOSE_COMPANION_GUARD__
\t\t}
\t\tif (iFortCommander >= 0)
\t\t{
\t\t\tSetCharacterRelationBoth(iFortCommander, pIdx, RELATION_ENEMY);
\t\t}
\t\tUpdateRelations();
\t}

\tmaxHp = GetCharacterShipHP(pchar);
\tif (maxHp > 0.0 && stf(pchar.Ship.HP) < maxHp * 0.7) pchar.Ship.HP = maxHp;
\tfor (i = 0; i < iNumShips; i++)
\t{
\t\tcIdx = Ships[i];
\t\tif (cIdx < 0 || cIdx == pIdx) continue;
\t\tch = GetCharacter(cIdx);
\t\tif (IsCompanion(ch) || LAi_IsDead(ch)) continue;
\t\tmaxHp = GetCharacterShipHP(ch);
\t\tif (maxHp > 0.0 && stf(ch.Ship.HP) < maxHp * __HP_MIN__) ch.Ship.HP = maxHp * __HP_RESTORE__;
\t}

\tiSalvoBenchFrame++;
__WARHEAD_CYCLE__
\tif (iSalvoBenchFrame % __CANNON_CADENCE__ == 0)
\t{
\t\tpchar.DebugCheats.InstantCannonReload = 1;
\t\tpchar.DebugCheats.UnlimitedAmmo = 1;
\t\tSendMessage(&AISea, "lal", AI_MESSAGE_CANNON_FIRE, pchar, 1);
\t\tint enemySalvos = 0;
\t\tfor (i = 0; i < iNumShips; i++)
\t\t{
\t\t\tcIdx = Ships[i];
\t\t\tif (cIdx < 0 || cIdx == pIdx) continue;
\t\t\tch = GetCharacter(cIdx);
\t\t\tif (IsCompanion(ch) || LAi_IsDead(ch)) continue;
\t\t\tfloat dxShip = stf(ch.Ship.Pos.x) - stf(pchar.Ship.Pos.x);
\t\t\tfloat dzShip = stf(ch.Ship.Pos.z) - stf(pchar.Ship.Pos.z);
\t\t\tif ((dxShip * dxShip + dzShip * dzShip) <= 422500.0)
\t\t\t{
\t\t\t\tch.DebugCheats.InstantCannonReload = 1;
\t\t\t\tch.DebugCheats.UnlimitedAmmo = 1;
\t\t\t\tSendMessage(&AISea, "lal", AI_MESSAGE_CANNON_FIRE, ch, 1);
\t\t\t\tenemySalvos++;
\t\t\t\tif (enemySalvos >= 4) break;
\t\t\t}
\t\t}
\t\tiSalvoBenchSalvos++;
\t}
}
"""
    salvo_code = (
        salvo_code.replace("__HOUR_SETUP__", hour_setup)
        .replace("__HOUR_FRAME_SETUP__", "\t" + hour_setup if hour_setup else "")
        .replace("__RELOCATE__", relocate)
        .replace("__TIME_ONLY_GUARD__", time_only_guard)
        .replace("__PHONK_SETUP__", phonk_setup)
        .replace("__STORM_INIT__", storm_init)
        .replace("__SKIP_COMPANION__", skip_companion_in_reg)
        .replace("__ENEMY_PHONK_REG__", enemy_phonk_reg)
        .replace("__IF_COMPANION_GUARD__", if_companion_guard)
        .replace("__CLOSE_COMPANION_GUARD__", close_companion_guard)
        .replace("__HP_MIN__", hp_min_ratio)
        .replace("__HP_RESTORE__", hp_restore_ratio)
        .replace("__CANNON_CADENCE__", cannon_cadence)
        .replace("__WARHEAD_CYCLE__", warhead_cycle)
    )
    if passage:
        salvo_code += tour.passage_script()
    salvo_bytes = salvo_code.replace("\n", "\r\n").encode("ascii")
    (overlay_prog / "seadogs.c").write_bytes(patched + salvo_bytes)


def parse_perf_frames_csv(path: Path) -> dict:
    rows = list(csv.DictReader(path.open()))
    if not rows:
        raise RuntimeError(f"empty perf-frames.csv: {path}")
    cols = ("frame_ms", "script_ms", "execute_ms", "realize_ms", "controls_ms", "lifecycle_ms")
    metrics = {}
    for col in cols:
        vals = [float(r[col]) for r in rows]
        metrics[col] = summarize_distribution(vals)
    if "cadence_ms" not in rows[0]:
        raise RuntimeError("missing end-to-end frame intervals: rebuild and install the engine")
    metrics["cadence_ms"] = summarize_distribution([float(r["cadence_ms"]) for r in rows])
    metrics["avg_fps"] = 1000.0 / metrics["cadence_ms"]["mean"]
    return metrics


def parse_perf_capture_md(path: Path) -> dict:
    text = path.read_text(encoding="utf-8", errors="replace")
    parsed: dict = {"raw_path": str(path), "phases": {}, "execute_top": [], "realize_top": [], "gpu": {}}
    m = re.search(r"Frames:\s*\*\*(\d+)\*\*\s*over\s*\*\*([0-9.]+)\s*s\*\*", text)
    if m:
        parsed["frames"] = int(m.group(1))
        parsed["duration_s"] = float(m.group(2))
    m = re.search(
        r"Avg FPS:\s*\*\*([0-9.]+)\*\*\s*\|\s*Avg frame:\s*\*\*([0-9.]+)\s*ms\*\*\s*\|\s*"
        r"P50:\s*\*\*([0-9.]+)\s*ms\*\*\s*\|\s*P95:\s*\*\*([0-9.]+)\s*ms\*\*\s*\|\s*"
        r"P99:\s*\*\*([0-9.]+)\s*ms\*\*\s*\|\s*Max:\s*\*\*([0-9.]+)\s*ms\*\*",
        text,
    )
    if m:
        parsed["summary"] = {
            "avg_fps": float(m.group(1)),
            "avg_ms": float(m.group(2)),
            "p50_ms": float(m.group(3)),
            "p95_ms": float(m.group(4)),
            "p99_ms": float(m.group(5)),
            "max_ms": float(m.group(6)),
        }
    section = None
    for line in text.splitlines():
        if line.startswith("## Frame Phases"):
            section = "phases"
            continue
        if line.startswith("## Execute Entities"):
            section = "execute"
            continue
        if line.startswith("## Realize Entities"):
            section = "realize"
            continue
        if line.startswith("## GPU / Metal"):
            section = "gpu"
            continue
        if line.startswith("| ") and not line.startswith("| Phase") and not line.startswith("| Class") and not line.startswith("| ---"):
            parts = [p.strip() for p in line.strip("|").split("|")]
            if section == "phases" and len(parts) == 7:
                parsed["phases"][parts[0]] = {
                    "avg_ms": float(parts[1]),
                    "p50_ms": float(parts[2]),
                    "p95_ms": float(parts[3]),
                    "p99_ms": float(parts[4]),
                    "max_ms": float(parts[5]),
                    "pct_frame": parts[6],
                }
            elif section in ("execute", "realize") and len(parts) == 5:
                parsed[f"{section}_top"].append({
                    "class": parts[0],
                    "calls_per_frame": float(parts[1]),
                    "avg_ms": float(parts[2]),
                    "max_call_ms": float(parts[3]),
                    "pct_frame": parts[4],
                })
        elif section == "gpu":
            g = re.search(
                r"Avg GPU cmd time:\s*\*\*([0-9.]+)\s*ms\*\*\s*\(p50\s*([0-9.]+)\s*ms,\s*p95\s*([0-9.]+)\s*ms,\s*p99\s*([0-9.]+)\s*ms,\s*max\s*([0-9.]+)\s*ms,\s*samples=(\d+)\)",
                line,
            )
            if g:
                parsed["gpu"]["cmd_time_ms"] = {
                    "mean": float(g.group(1)),
                    "p50": float(g.group(2)),
                    "p95": float(g.group(3)),
                    "p99": float(g.group(4)),
                    "max": float(g.group(5)),
                    "samples": int(g.group(6)),
                }
    return parsed


def parse_renderer_frames_csv(path: Path, post_warmup_count: int | None = None) -> dict:
    if not path.is_file():
        return {"present": False, "flushed": False, "byte_size": 0}
    byte_size = path.stat().st_size
    if byte_size == 0:
        return {
            "present": True,
            "flushed": False,
            "byte_size": 0,
            "reason": "STORM_METAL_FRAME_TRACE file was opened (0 bytes) but metal-engine exited without ~Device() (childRefs > 0) or StormMetalFlushFrameTrace()",
        }
    rows = list(csv.DictReader(path.open()))
    all_frames = {int(r["frame"]): r for r in rows if r["record"] == "frame"}
    sea_frames = sorted(fid for fid, r in all_frames.items() if int(r["sea_draws"]) > 0)
    if not sea_frames:
        return {
            "present": True,
            "flushed": True,
            "byte_size": byte_size,
            "total_trace_frames": len(all_frames),
            "active_sea_frames_all": None,
            "active_sea_frames_capture_window": None,
            "reason": "no active sea frames (sea_draws > 0)",
        }
    if post_warmup_count and len(sea_frames) > post_warmup_count:
        window_frames = sea_frames[-post_warmup_count:]
    else:
        window_frames = sea_frames

    commands: dict[int, list[tuple[float, float]]] = {}
    for r in rows:
        if r["record"] != "command":
            continue
        if r["status"] != "4":
            continue
        start, end = float(r["gpu_start_s"]), float(r["gpu_end_s"])
        if start <= 0.0 or end < start:
            continue
        commands.setdefault(int(r["frame"]), []).append((start, end))

    def summarize_frames(frame_ids: list[int]) -> dict:
        gpu_union = []
        for fid in frame_ids:
            segs = sorted(commands.get(fid, ()))
            if not segs:
                continue
            merged: list[tuple[float, float]] = []
            for s, e in segs:
                if merged and s <= merged[-1][1]:
                    merged[-1] = (merged[-1][0], max(merged[-1][1], e))
                else:
                    merged.append((s, e))
            gpu_union.append(sum(e - s for s, e in merged) * 1000.0)
        return {
            "frame_count": len(frame_ids),
            "gpu_command_frame_count": len(gpu_union),
            "gpu_execution_union_ms": summarize_distribution(gpu_union) if gpu_union else None,
            "draws": summarize_distribution([float(all_frames[f]["draws"]) for f in frame_ids]),
            "vertices": summarize_distribution([float(all_frames[f]["vertices"]) for f in frame_ids]),
            "buffers": summarize_distribution([float(all_frames[f]["buffers"]) for f in frame_ids]),
            "upload_bytes": summarize_distribution([float(all_frames[f]["upload_bytes"]) for f in frame_ids]),
            "sails": summarize_distribution([float(all_frames[f]["sails"]) for f in frame_ids]),
            "animated": summarize_distribution([float(all_frames[f]["animated"]) for f in frame_ids]),
            "sea_draws": summarize_distribution([float(all_frames[f]["sea_draws"]) for f in frame_ids]),
            "drawable_wait_ms": summarize_distribution([float(all_frames[f]["drawable_wait_ms"]) for f in frame_ids]),
            "gpu_wait_ms": summarize_distribution([float(all_frames[f]["gpu_wait_ms"]) for f in frame_ids]),
            "max_gpu_memory_bytes": max(int(all_frames[f]["gpu_memory"]) for f in frame_ids),
        }

    return {
        "present": True,
        "flushed": True,
        "byte_size": byte_size,
        "total_trace_frames": len(all_frames),
        "active_sea_frames_all": summarize_frames(sea_frames),
        "active_sea_frames_capture_window": summarize_frames(window_frames),
    }


def parse_run_log_metal(path: Path) -> dict:
    if not path.is_file():
        return {}
    text = path.read_text(encoding="utf-8", errors="replace")
    diags = []
    for m in re.finditer(
        r"\[StormMetal\] diag:.*?draws=(\d+)\s+verts=(\d+)\s+uploadMB=([0-9.]+)",
        text,
    ):
        diags.append({
            "cum_draws": int(m.group(1)),
            "cum_verts": int(m.group(2)),
            "cum_upload_mb": float(m.group(3)),
        })
    backend_opts = []
    for m in re.finditer(
        r"\[StormMetal\] backend-opt-20260918 enabled=(\d+) frames=(\d+) bounds_hit=(\d+) bounds_miss=(\d+) bounds_bypass=(\d+) bounds_skip=(\d+).*?bounds_cpu_ms=([0-9.]+)",
        text,
    ):
        backend_opts.append({
            "frames": int(m.group(2)),
            "bounds_hit": int(m.group(3)),
            "bounds_miss": int(m.group(4)),
            "bounds_bypass": int(m.group(5)),
            "bounds_cpu_ms": float(m.group(7)),
        })
    ffp = []
    for m in re.finditer(
        r"\[StormMetal\] ffp-specialize enabled=(\d+) frames=(\d+) used=(\d+) fallback=(\d+) ready=(\d+) variants=(\d+)",
        text,
    ):
        ffp.append({
            "frames": int(m.group(2)),
            "used": int(m.group(3)),
            "fallback": int(m.group(4)),
            "ready": int(m.group(5)),
            "variants": int(m.group(6)),
        })
    result: dict = {"diag_windows": len(diags)}
    if len(diags) >= 2:
        delta_windows = len(diags) - 1
        delta_frames = delta_windows * 120
        result["avg_draws_per_frame"] = (diags[-1]["cum_draws"] - diags[0]["cum_draws"]) / delta_frames
        result["avg_verts_per_frame"] = (diags[-1]["cum_verts"] - diags[0]["cum_verts"]) / delta_frames
        result["avg_upload_mb_per_frame"] = (diags[-1]["cum_upload_mb"] - diags[0]["cum_upload_mb"]) / delta_frames
    elif len(diags) == 1:
        result["avg_draws_per_frame"] = diags[0]["cum_draws"] / 120.0
        result["avg_verts_per_frame"] = diags[0]["cum_verts"] / 120.0
        result["avg_upload_mb_per_frame"] = diags[0]["cum_upload_mb"] / 120.0
    if backend_opts:
        result["last_backend_opt"] = backend_opts[-1]
    if ffp:
        result["last_ffp"] = ffp[-1]
    return result


def parse_sample_txt(path: Path) -> dict:
    if not path.is_file():
        return {"present": False}
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    in_call_graph = False
    threads: list[tuple[str, int, list[tuple[int, int, str]]]] = []
    cur_name: str | None = None
    cur_total = 0
    cur_nodes: list[tuple[int, int, str]] = []

    thread_re = re.compile(r"^    (\d+)\s+(Thread_\S+.*)$")
    node_re = re.compile(r"^    ([+!:| ]+)(\d+)\s+(.*)$")

    for line in lines:
        if line == "Call graph:":
            in_call_graph = True
            continue
        if in_call_graph:
            if not line or line.startswith("Total number in stack"):
                break
            tm = thread_re.match(line)
            if tm:
                if cur_name is not None:
                    threads.append((cur_name, cur_total, cur_nodes))
                cur_total = int(tm.group(1))
                cur_name = tm.group(2)
                cur_nodes = []
                continue
            nm = node_re.match(line)
            if nm and cur_name is not None:
                depth = len(nm.group(1)) // 2
                count = int(nm.group(2))
                sym = nm.group(3)
                cur_nodes.append((depth, count, sym))

    if cur_name is not None:
        threads.append((cur_name, cur_total, cur_nodes))

    def count_patterns(nodes: list[tuple[int, int, str]], patterns: dict[str, re.Pattern]) -> dict[str, int]:
        counts = {name: 0 for name in patterns}
        active_depths: dict[str, int | None] = {name: None for name in patterns}
        for depth, count, sym in nodes:
            for name, pat in patterns.items():
                d = active_depths[name]
                if d is not None and depth <= d:
                    active_depths[name] = None
                if active_depths[name] is None and pat.search(sym):
                    counts[name] += count
                    active_depths[name] = depth
        return counts

    main_summary: dict = {"found": False}
    worker_threads = []
    worker_totals = {name: 0 for name in WORKER_PATTERNS}

    for tname, ttotal, nodes in threads:
        if "Main Thread" in tname or "com.apple.main-thread" in tname:
            hotspots = count_patterns(nodes, HOTSPOT_PATTERNS)
            main_summary = {
                "found": True,
                "thread": tname,
                "total_samples": ttotal,
                "hotspots": {
                    k: {"samples": v, "pct_of_main": round((v / ttotal) * 100.0, 2) if ttotal else 0.0}
                    for k, v in hotspots.items()
                },
            }
        else:
            wcounts = count_patterns(nodes, WORKER_PATTERNS)
            if any(v > 0 for v in wcounts.values()):
                worker_threads.append({"thread": tname, "total_samples": ttotal, "hotspots": wcounts})
                for k, v in wcounts.items():
                    worker_totals[k] += v

    return {
        "present": True,
        "main_thread": main_summary,
        "worker_threads_matched": len(worker_threads),
        "worker_thread_samples_total": sum(w["total_samples"] for w in worker_threads),
        "worker_hotspots": worker_totals,
        "worker_threads": worker_threads,
    }


def run_scenario(scenario: str, args: argparse.Namespace) -> dict:
    if engine_process_running():
        raise RuntimeError("metal-engine or engine-1 is already running; aborting benchmark")

    player_dir = Path(args.player_dir).expanduser().resolve()
    save_path = Path(args.save_path).expanduser().resolve() if args.save_path else (player_dir / DEFAULT_SAVE_REL)
    passage = scenario == "passage"
    if not passage and not save_path.is_file():
        raise FileNotFoundError(f"target save missing: {save_path.name}")

    pre_hashes = {} if passage else snapshot_player_hashes(player_dir, save_path)
    binary, sdl_lib = resolve_binary(args.installed)
    port = passage and getattr(args, "tour_stage", None)
    if port:
        if args.tour_engine:
            binary = args.tour_engine.expanduser().resolve(strict=True)
            # SDL and the script compiler look next to the executable before
            # main, even when PROGRAM itself is a private working overlay.
            shared = binary.parent.parent / "Resources/resource/shared"
            for name in ("layers.h", "events.h", "messages.h"):
                if (shared / name).read_bytes() != (APP / "Contents/Resources/RESOURCE/shared" / name).read_bytes():
                    raise RuntimeError(f"port candidate script header mismatch: {name}")
            # Use the signed candidate's own @executable_path/../Frameworks.
            # Never inject a loader search path into an installed bundle.
            dependency = binary.parent.parent / "Frameworks/libSDL2-2.0.0.dylib"
            pinned = APP / "Contents/Frameworks/libSDL2-2.0.0.dylib"
            if dependency.read_bytes() != pinned.read_bytes():
                raise RuntimeError("port candidate must use the pinned SDL runtime")
        if b"STORM_TOUR_PORT_LIGHTS" not in binary.read_bytes():
            raise RuntimeError("the selected renderer does not contain the port chapter")
    if (not args.show or passage) and b"STORM_BENCH_OFFSCREEN" not in binary.read_bytes():
        raise RuntimeError("build the engine with background rendering support before running the benchmark")

    if args.installed:
        runtime_root = APP / "Contents/Resources"
    else:
        runtime_root = STAGED_RUNTIME
    if not (runtime_root / "PROGRAM").is_dir() or not (runtime_root / "RESOURCE").is_dir():
        raise RuntimeError(f"staged PROGRAM/RESOURCE missing under {runtime_root}")

    stamp = time.strftime("%Y%m%d-%H%M%S")
    run_dir = NATIVE / ".cache/diagnostics/sea-frame-pacing" / f"{stamp}-{scenario}"
    ensure_space(path=NATIVE / ".cache/diagnostics")
    maintain()

    with diagnostic_run(run_dir) as (tooltemp, budget):
        (run_dir / "RESOURCE").symlink_to(runtime_root / "RESOURCE", target_is_directory=True)
        if port:
            overlay, original = overlay_program(run_dir, runtime_root / "PROGRAM")
            script = tour.port_chapter().replace("\n", "\r\n").encode("ascii")
            (overlay / "seadogs.c").write_bytes(tour.passage_program(original) + script)
        elif passage:
            create_salvo_program_overlay(run_dir, runtime_root / "PROGRAM", enable_phonk=True, passage=True)
        elif scenario == "flight":
            create_salvo_program_overlay(run_dir, runtime_root / "PROGRAM", flight=scenario)
        elif scenario == "calm" and args.hour is None:
            (run_dir / "PROGRAM").symlink_to(runtime_root / "PROGRAM", target_is_directory=True)
        elif scenario == "calm":
            create_salvo_program_overlay(
                run_dir,
                runtime_root / "PROGRAM",
                hour=args.hour,
                time_only=True,
            )
        elif scenario in ("salvo", "phonk", "storm_mayhem"):
            create_salvo_program_overlay(
                run_dir,
                runtime_root / "PROGRAM",
                enable_phonk=(scenario == "phonk"),
                enable_storm_mayhem=(scenario == "storm_mayhem"),
                hour=args.hour,
            )
        else:
            raise ValueError(f"unsupported scenario: {scenario}")

        (run_dir / "SAVE/bench").mkdir(parents=True, exist_ok=True)
        if not passage:
            shutil.copy2(save_path, run_dir / "SAVE/bench/target_save")
            prof_opts = player_dir / DEFAULT_PROFILE_OPTIONS_REL
            if prof_opts.is_file():
                (run_dir / "SAVE/Кампот/options").mkdir(parents=True, exist_ok=True)
                shutil.copy2(prof_opts, run_dir / "SAVE/Кампот/options/options")
            root_opts = player_dir / "options"
            if root_opts.is_file():
                shutil.copy2(root_opts, run_dir / "options")
            elif (runtime_root / "options").is_file():
                shutil.copy2(runtime_root / "options", run_dir / "options")

        userdata = run_dir / "userdata"
        userdata.mkdir(parents=True, exist_ok=True)

        if not passage:
            (run_dir / "bench_boot.c").write_text(
                'void Main()\n{\n    LoadEngineState("SAVE\\\\bench\\\\target_save");\n}\n',
                encoding="ascii",
            )
        write_metal_graphics_config(run_dir, args)
        patch_engine_ini(run_dir, runtime_root, args)

        env = settings.launch_environment(run_dir, dict(os.environ))
        env.pop("STORM_TOUR_PORT_LIGHTS", None)
        if port:
            env.pop("STORM_PERF_STRESS", None)
            env["STORM_TOUR_PORT_LIGHTS"] = port
            env["STORM_METAL_PARTICLE_BUDGET"] = "3"
        env["TMPDIR"] = str(tooltemp) + os.sep
        env["STORM_USERDATA"] = str(userdata)
        env["STORM_QUIET_CLIENT"] = "1"
        env["STORM_METAL_PROFILE"] = "1"
        env["STORM_METAL_MODERN_EFFECTS"] = "1"
        env["STORM_METAL_ROCKK2"] = "0"
        duration = 100 if passage else args.duration
        env["STORM_PERF_AUTOCAPTURE"] = str(duration)
        if scenario == "phonk":
            env["STORM_PERF_STRESS"] = "1"
        env["STORM_PERF_EXIT"] = "1"
        perf_md = run_dir / "perf-capture.md"
        perf_csv = run_dir / "perf-frames.csv"
        trace_csv = run_dir / "renderer-frames.csv"
        sample_txt = run_dir / "cpu.sample.txt"
        capture_png_path = (
            Path(args.capture_png).expanduser().resolve()
            if getattr(args, "capture_png", None)
            else ((Path(args.output_dir).expanduser().resolve() / f"{scenario}-frame.png") if args.output_dir else (run_dir / f"{scenario}-frame.png"))
        )
        capture_png_path.parent.mkdir(parents=True, exist_ok=True)
        poses = [frame for _, _, frame in tour.FLIGHT] if scenario == "flight" else []
        flight_captures = [capture_png_path.with_name(f"{capture_png_path.stem}-{frame}.png") for frame in poses]
        if (poses and any(capture_png_path.parent.glob(f"{capture_png_path.stem}-*.png"))) or (passage and capture_png_path.exists()):
            raise RuntimeError("capture destination already exists; use a fresh --output-dir")
        for flag in ("STORM_SEA_BENCH_FLIGHT", "STORM_METAL_CAPTURE_FRAMES",
                     "STORM_BENCH_AUDIO", "STORM_BENCH_PASSAGE", "STORM_BENCH_OFFSCREEN"):
            env.pop(flag, None)
        if not args.show:
            env["STORM_BENCH_OFFSCREEN"] = "1"
        if passage:
            env.update(STORM_BENCH_PASSAGE="1", STORM_METAL_CAPTURE_FRAMES="0")
            env["STORM_BENCH_AUDIO"] = "1"
        if poses:
            env["STORM_METAL_CAPTURE_FRAMES"] = ",".join(map(str, poses))
            env["STORM_SEA_BENCH_FLIGHT"] = "1"
        env["STORM_PERF_OUTPUT"] = str(perf_md)
        env["STORM_PERF_CSV"] = str(perf_csv)
        env["STORM_METAL_FRAME_TRACE"] = str(trace_csv)
        env["STORM_METAL_CAPTURE_PNG"] = str(capture_png_path)
        env["STORM_METAL_CAPTURE_FRAME"] = str(getattr(args, "capture_frame", 320))
        if sdl_lib is not None:
            prev_dyld = env.get("DYLD_LIBRARY_PATH", "")
            env["DYLD_LIBRARY_PATH"] = f"{sdl_lib}:{prev_dyld}" if prev_dyld else str(sdl_lib)
        env.pop("STORM_METAL_GPU_CAPTURE", None)

        timeout_sec = max(60.0, float(duration) + 50.0)
        run_log_path = run_dir / "run.log"
        with run_log_path.open("w") as log_file:
            process = budget.start(
                [str(binary)],
                cwd=str(run_dir),
                env=env,
                stdout=log_file,
                stderr=subprocess.STDOUT,
            )
            early_exit = None
            sample_code = None
            sample_sec = args.sample_sec
            if sample_sec > 0:
                ready_markers = (("[TourCue] shot=5 ",) if port else ("[TourCue] shot=10 ",) if passage else
                                 ("GPU scene color/depth snapshot", "GPU ambient occlusion active"))
                sea_ready_deadline = time.monotonic() + (75.0 if passage else 25.0)
                while time.monotonic() < sea_ready_deadline:
                    early_exit = process.poll()
                    if early_exit is not None:
                        break
                    log_text = run_log_path.read_text(encoding="utf-8", errors="replace")
                    if any(marker in log_text for marker in ready_markers):
                        break
                    time.sleep(0.2)
                if early_exit is None:
                    time.sleep(args.sample_delay)
                    early_exit = process.poll()
                if early_exit is None:
                    with (run_dir / "sample.log").open("w") as sample_log:
                        sampler = budget.start(
                            ["/usr/bin/sample", str(process.pid), str(sample_sec), "5", "-file", str(sample_txt)],
                            env=env,
                            stdout=sample_log,
                            stderr=subprocess.STDOUT,
                        )
                        sample_code = budget.wait(sampler, float(sample_sec) + 25.0)
            exit_code = early_exit if early_exit is not None else budget.wait(process, timeout_sec)

    post_hashes = {} if passage else snapshot_player_hashes(player_dir, save_path)
    if pre_hashes != post_hashes:
        raise RuntimeError(f"player state mutated during {scenario}: before={pre_hashes} after={post_hashes}")
    if engine_process_running():
        raise RuntimeError(f"engine process still running after {scenario}")
    if exit_code != 0:
        tail = "\n".join(run_log_path.read_text(errors="replace").splitlines()[-30:])
        raise RuntimeError(f"{scenario} exited with code {exit_code}:\n{tail}")
    if not perf_md.is_file() or not perf_csv.is_file() or not trace_csv.is_file():
        raise RuntimeError(f"missing capture artifacts in {run_dir}")
    missing_captures = [path.name for path in flight_captures if not path.is_file()]
    if missing_captures:
        raise RuntimeError(f"missing GPU frames {missing_captures}; check frame rate and duration (native limit: 30s)")
    trace_text = run_log_path.read_text(errors="replace")
    flight_weather = tour.validate_flight(trace_text, run_log_path) if scenario == "flight" else []
    if passage:
        # Include actual flash, trail and plume events between key poses.
        flight_captures = sorted(capture_png_path.parent.glob(f"{capture_png_path.stem}-*.png"),
                                 key=lambda path: int(path.stem.rsplit("-", 1)[1]))
    if passage and not flight_captures:
        raise RuntimeError("no passage frames captured")

    cpu_frames = parse_perf_frames_csv(perf_csv)
    # storm_mayhem dives at 180, changes weather at 280 and surfaces at 360.
    # Frame pacing alone used to pass even when that refresh killed the dive.
    if scenario == "storm_mayhem" and not args.show:
        modes = re.findall(r"\[SeaWeatherRefresh\] mode=(\d) submerged=(\d)", trace_text)
        if cpu_frames["frame_ms"]["count"] >= 280 and ("1", "1") not in modes:
            raise RuntimeError(f"weather refresh did not retain dive mode: {modes} ({run_log_path})")
        if cpu_frames["frame_ms"]["count"] >= 360 and ("1", "0") not in modes[modes.index(("1", "1")) + 1:]:
            raise RuntimeError(f"missing surface refresh after dive: {modes} ({run_log_path})")
    perf_summary = parse_perf_capture_md(perf_md)
    elapsed = perf_summary.get("duration_s", 0)
    cadence = cpu_frames["cadence_ms"]
    if abs(cadence["count"] * cadence["mean"] / 1000 - elapsed) > .02:
        raise RuntimeError(f"cadence does not match capture duration: {perf_csv}")
    renderer_summary = parse_renderer_frames_csv(
        trace_csv, post_warmup_count=cpu_frames["frame_ms"]["count"]
    )
    metal_log_summary = parse_run_log_metal(run_log_path)
    sample_summary = parse_sample_txt(sample_txt)

    if scenario in ("salvo", "storm_mayhem") and sample_summary.get("present"):
        main_hs = sample_summary.get("main_thread", {}).get("hotspots", {})
        worker_hs = sample_summary.get("worker_hotspots", {})
        if (
            main_hs.get("AIBalls::Execute", {}).get("samples", 0) == 0
            and main_hs.get("SHIP::ApplyHullProjectileImpact", {}).get("samples", 0) == 0
            and worker_hs.get("GEOM::PollHullRebuild", 0) == 0
            and worker_hs.get("SHIP::StartPhonkLaserWork", 0) == 0
            and worker_hs.get("convex::touching", 0) == 0
            and worker_hs.get("convex::clip", 0) == 0
        ):
            print(
                f"WARNING: {scenario} sample showed zero salvo/convex samples; inspect {sample_txt}",
                file=sys.stderr,
            )

    result = {
        "scenario": scenario,
        "run_dir": str(run_dir),
        "binary": str(binary),
        "binary_sha256": sha256_file(binary),
        "resolution": [TARGET_WIDTH, TARGET_HEIGHT],
        "graphics_config": settings.graphics_values(run_dir),
        "duration_requested_s": duration,
        "flight_weather": flight_weather,
        "sample_exit_code": sample_code,
        "player_hashes_unchanged": None if passage else True,
        "fixture": "new-game" if passage else "copied-save",
        "offscreen": not args.show,
        "player_hashes_sha256": post_hashes,
        "cpu_frames": cpu_frames,
        "perf_capture": perf_summary,
        "renderer_trace": renderer_summary,
        "metal_log": metal_log_summary,
        "cpu_sample": sample_summary,
        "artifacts": {
            "perf_capture_md": str(perf_md),
            "perf_frames_csv": str(perf_csv),
            "renderer_frames_csv": str(trace_csv),
            "cpu_sample_txt": str(sample_txt) if sample_txt.is_file() else None,
            "capture_png": str(capture_png_path) if not flight_captures and capture_png_path.is_file() else None,
            "flight_captures": [str(path) for path in flight_captures],
            "run_log": str(run_log_path),
        },
    }

    if args.output_dir:
        out_dir = Path(args.output_dir)
        out_dir.mkdir(parents=True, exist_ok=True)
        if passage:
            audio = tour.mix_report(run_dir / "tour-mix.f32", out_dir / f"{scenario}.wav", trace_text)
            result["tour"] = tour.evidence(trace_text, flight_captures, audio, perf_csv, not args.show, port=bool(port))
            if port:
                result["tour"]["port"] = tour.port_metrics(
                    port, trace_text, perf_csv, trace_csv, summarize_distribution, result["tour"]["findings"])
                result["tour"]["port"]["engine_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            if sample_sec > 0 and (sample_code != 0 or not sample_summary.get("main_thread", {}).get("found")):
                result["tour"]["findings"].append("CPU sample missing")
        shutil.copy2(perf_md, out_dir / f"{scenario}-perf-capture.md")
        shutil.copy2(perf_csv, out_dir / f"{scenario}-perf-frames.csv")
        shutil.copy2(run_log_path, out_dir / f"{scenario}-run.log")
        if trace_csv.stat().st_size > 0:
            shutil.copy2(trace_csv, out_dir / f"{scenario}-renderer-frames.csv")
        if sample_txt.is_file():
            shutil.copy2(sample_txt, out_dir / f"{scenario}.sample.txt")

    return result


def render_markdown_summary(report: dict, output_dir: Path | None = None) -> str:
    lines = [
        "# Sea Frame-Pacing Benchmark Baseline",
        "",
        f"- Generated: `{report['generated_at']}`",
        f"- Resolution: `{TARGET_WIDTH}x{TARGET_HEIGHT}` (native `resolution=4`)",
        "- Fixture: fresh game, no player files" if "passage" in report["scenarios"] or "passage" in report["failures"] else f"- Player save/config SHA-256 unchanged: `{report['all_player_hashes_unchanged']}`",
        "",
        "## Scenario Summary",
        "",
        "| Scenario | Frames | Avg FPS | 5% Low FPS | 1% Low FPS | CPU Mean (ms) | CPU P95 (ms) | CPU P99 (ms) | CPU Max (ms) | GPU Cmd Mean (ms) | GPU Cmd P95 (ms) | Draws/f | Upload (MB/f) |",
        "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for name, data in report["scenarios"].items():
        fm = data["cpu_frames"]["frame_ms"]
        intervals = data["cpu_frames"]["cadence_ms"]
        p95_fps = 1000.0 / intervals["p95"]
        p99_fps = 1000.0 / intervals["p99"]
        rt = data["renderer_trace"].get("active_sea_frames_capture_window")
        gpu_cmd = data["perf_capture"].get("gpu", {}).get("cmd_time_ms") or {}
        if rt and rt.get("gpu_execution_union_ms"):
            gu = rt["gpu_execution_union_ms"]
            draws_f = rt["draws"]["mean"]
            upload_mb_f = rt["upload_bytes"]["mean"] / 1048576.0
        else:
            gu = gpu_cmd
            ml = data.get("metal_log", {})
            draws_f = ml.get("avg_draws_per_frame", 0.0)
            upload_mb_f = ml.get("avg_upload_mb_per_frame", 0.0)
        lines.append(
            f"| {name} | {fm['count']} | {data['cpu_frames']['avg_fps']:.1f} | "
            f"{p95_fps:.1f} | {p99_fps:.1f} | "
            f"{fm['mean']:.2f} | {fm['p95']:.2f} | {fm['p99']:.2f} | {fm['max']:.2f} | "
            f"{gu.get('mean', 0.0):.2f} | {gu.get('p95', 0.0):.2f} | "
            f"{draws_f:.1f} | {upload_mb_f:.2f} |"
        )

    for slug, error in report.get("failures", {}).items():
        lines.extend(["", f"**Failed: {slug}** — {error.splitlines()[0]}"])
    flight = report["scenarios"].get("flight")
    if any("tour" in data for data in report["scenarios"].values()):
        lines.extend(tour.gallery(report["scenarios"]))
    elif flight and output_dir:
        lines.extend(["", "## Flight — GPU captures"])
        for pose, path in zip(flight["flight_weather"], flight["artifacts"]["flight_captures"]):
            target = os.path.relpath(path, output_dir.resolve())
            lines.extend(["", f"![{int(pose['hour']):02d}:00 — frame {pose['frame']}](<{target}>)"])

    for name, data in report["scenarios"].items():
        pc = data.get("perf_capture", {})
        if pc.get("phases"):
            lines.extend(["", f"## {name} — Frame Phases", "", "| Phase | Avg (ms) | P95 (ms) | P99 (ms) | Max (ms) | % |", "| --- | ---: | ---: | ---: | ---: | ---: |"])
            for pname, pval in pc["phases"].items():
                lines.append(f"| {pname} | {pval['avg_ms']:.2f} | {pval['p95_ms']:.2f} | {pval['p99_ms']:.2f} | {pval['max_ms']:.2f} | {pval['pct_frame']} |")
        for kind, title in (("execute_top", "Execute Entities Top"), ("realize_top", "Realize Entities Top")):
            rows = pc.get(kind, [])[:10]
            if rows:
                lines.extend(["", f"## {name} — {title}", "", "| Class | Calls/f | Avg (ms) | Max call (ms) | % |", "| --- | ---: | ---: | ---: | ---: |"])
                for r in rows:
                    lines.append(f"| `{r['class']}` | {r['calls_per_frame']:.1f} | {r['avg_ms']:.3f} | {r['max_call_ms']:.3f} | {r['pct_frame']} |")
        lines.extend(["", f"## {name} — Main Thread & Worker Hotspots", ""])
        sample = data["cpu_sample"]
        if sample.get("present") and sample["main_thread"].get("found"):
            mt = sample["main_thread"]
            lines.append(f"- Main Thread total samples: **{mt['total_samples']}** (`{mt['thread']}`)")
            lines.append("")
            lines.append("| Hotspot | Samples | % Main Thread |")
            lines.append("| --- | ---: | ---: |")
            for hname, hval in sorted(mt["hotspots"].items(), key=lambda kv: kv[1]["samples"], reverse=True):
                if hval["samples"] > 0:
                    lines.append(f"| `{hname}` | {hval['samples']} | {hval['pct_of_main']:.2f}% |")
            lines.append("")
            lines.append(
                f"- Worker threads matched: **{sample['worker_threads_matched']}** "
                f"(total samples: **{sample['worker_thread_samples_total']}**)"
            )
            nonzero_workers = {k: v for k, v in sample["worker_hotspots"].items() if v > 0}
            if nonzero_workers:
                lines.append("")
                lines.append("| Worker Hotspot | Samples |")
                lines.append("| --- | ---: |")
                for wname, wcount in sorted(nonzero_workers.items(), key=lambda kv: kv[1], reverse=True):
                    lines.append(f"| `{wname}` | {wcount} |")
        else:
            lines.append("- No `/usr/bin/sample` profile captured.")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenario", choices=("calm", "salvo", "phonk", "storm_mayhem", "max_stress", "both", "all", "flight", "tour"), default="tour")
    parser.add_argument("--show", action="store_true", help="Show and play the benchmark instead of rendering silently offscreen")
    parser.add_argument("--output-dir", type=Path, help="Optional directory to write baseline.json, README.md, and copies of artifacts")
    parser.add_argument("--player-dir", type=Path, default=DEFAULT_PLAYER_DIR)
    parser.add_argument("--save-path", type=Path)
    parser.add_argument("--installed", action="store_true", help="Benchmark /Applications/Corsairs Remaster.app instead of staged candidate")
    parser.add_argument("--duration", type=int, default=12, help="Control duration in seconds (default 12); tour follows the route clock")
    parser.add_argument("--sample-sec", type=int, help="/usr/bin/sample seconds (default: 10, port chapter: 0; 0 disables)")
    parser.add_argument("--sample-delay", type=float, default=2.5, help="Delay after sea start (tour: storm onset) before sampling")
    parser.add_argument("--capture-png", type=Path, help="Optional explicit path for STORM_METAL_CAPTURE_PNG")
    parser.add_argument("--capture-frame", type=int, default=320, help="Frame index for STORM_METAL_CAPTURE_PNG (default 320)")
    parser.add_argument("--aa-mode", type=int, default=2, choices=(0, 1, 2, 3), help="0=Off,1=FXAA,2=MSAA4,3=MSAA4FXAA")
    parser.add_argument("--match-player-graphics", action="store_true", help="Copy live player metal_graphics flags (AA, shadows, lighting, particle_budget) instead of CLI defaults")
    parser.add_argument("--upscaling", type=int, default=0, choices=(0, 1, 2, 3))
    parser.add_argument("--vsync", type=int, default=1, choices=(0, 1))
    parser.add_argument("--fullscreen", type=int, default=1, choices=(0, 1))
    parser.add_argument("--shadow-quality", type=int, default=2, choices=(0, 1, 2))
    parser.add_argument("--max-fps", type=int, default=120)
    parser.add_argument("--dynamic-lighting", type=int, default=1, choices=(0, 1))
    parser.add_argument("--modern-water", type=int, default=1, choices=(0, 1))
    parser.add_argument("--modern-lighting", type=int, default=1, choices=(0, 1))
    parser.add_argument("--cinematic", type=int, default=1, choices=(0, 1))
    parser.add_argument("--light-shafts", type=int, default=1, choices=(0, 1))
    parser.add_argument("--dynamic-sky", type=int, default=0, choices=(0, 1))
    parser.add_argument("--hour", type=int, choices=range(24), metavar="0..23", help="Optional time-of-day hour (0-23) to apply at sea load")
    parser.add_argument("--tour-stage", choices=("control", "overlap"),
                        help="Tour the four land locations and port light festival, with or without haze")
    parser.add_argument("--tour-engine", type=Path, help="Local renderer candidate for the isolated port tour")
    args = parser.parse_args()
    # The port chapter is shorter than the ordinary 10-second CPU sample.
    # Keep the synchronized per-frame timer, not a sampler over process exit.
    if args.sample_sec is None:
        args.sample_sec = 0 if args.tour_stage else 10
    if args.tour_stage and (args.scenario != "tour" or args.show):
        parser.error("--tour-stage is a silent new-game tour only")
    if args.tour_engine and not (args.tour_stage and args.installed):
        parser.error("--tour-engine requires --tour-stage and --installed resources")
    if not args.show:
        args.fullscreen = 0
    if args.dynamic_sky and args.scenario in ("flight","tour"):
        parser.error("photo-hour checks require --dynamic-sky 0")
    if args.scenario in ("flight", "tour") and args.hour is not None:
        parser.error("flight sets its own clock; use --scenario calm for a single --hour")
    if args.scenario in ("flight", "tour") and args.capture_png and args.capture_png.suffix.lower() != ".png":
        parser.error("flight capture path must have a .png extension")

    if args.scenario == "tour":
        if args.save_path:
            parser.error("tour creates a new game, use --scenario flight to inspect a saved game")
        if args.capture_png:
            parser.error("tour names its own captures; select --output-dir instead")
        if not args.output_dir:
            args.output_dir = NATIVE / ".cache/diagnostics/tours" / time.strftime("%Y%m%d-%H%M%S")
        args.output_dir = args.output_dir.expanduser().resolve()
        if args.output_dir.exists() and (not args.output_dir.is_dir() or any(args.output_dir.iterdir())):
            parser.error("select a fresh tour output directory")
        print(f"Tour: {args.output_dir}", flush=True)
        scenarios = ["passage"]
    elif args.scenario == "both":
        scenarios = ["calm", "salvo"]
    elif args.scenario == "all":
        scenarios = ["calm", "salvo", "storm_mayhem"]
    elif args.scenario == "max_stress":
        scenarios = ["storm_mayhem"]
    else:
        scenarios = [args.scenario]

    results = {}
    failures = {}
    for scenario in scenarios:
        try:
            started = time.monotonic()
            results[scenario] = run_scenario(scenario, args)
            results[scenario]["wall_seconds"] = round(time.monotonic() - started, 2)
            if args.scenario == "tour":
                for finding in results[scenario]["tour"]["findings"]:
                    print("  Review:", finding, flush=True)
        except (RuntimeError, FileNotFoundError, ValueError, subprocess.TimeoutExpired) as exc:
            if args.scenario != "tour" or engine_process_running() or "player state mutated" in str(exc):
                raise
            failures[scenario] = str(exc)
            print(f"  FAILED: {exc}", file=sys.stderr, flush=True)
        report = {
            "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "resolution": [TARGET_WIDTH, TARGET_HEIGHT],
            "all_player_hashes_unchanged": None if failures or args.scenario == "tour" else all(r["player_hashes_unchanged"] for r in results.values()),
            "scenarios": results,
            "failures": failures,
        }
        if args.output_dir:
            out_dir = Path(args.output_dir)
            out_dir.mkdir(parents=True, exist_ok=True)
            (out_dir / "baseline.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
            (out_dir / "README.md").write_text(render_markdown_summary(report, out_dir), encoding="utf-8")
            if args.scenario == "tour":
                (out_dir / "index.html").write_text(tour.html_gallery(report), encoding="utf-8")
    if args.scenario == "tour":
        if "passage" in results:
            passage = results["passage"]
            print(f"{passage['wall_seconds']:g} s · {len(passage['tour']['frames'])} captures · "
                  f"{passage['cpu_frames']['avg_fps']:.1f} FPS")
        print(args.output_dir / "index.html")
        if failures:
            return 1
        return 2 if any(s["tour"]["findings"] for s in results.values()) else 0
    print(json.dumps({
        k: {
            "avg_fps": round(v["cpu_frames"]["avg_fps"], 2),
            "p95_fps": round(1000.0 / v["cpu_frames"]["cadence_ms"]["p95"], 2) if v["cpu_frames"]["cadence_ms"]["p95"] > 0 else 0.0,
            "p99_fps": round(1000.0 / v["cpu_frames"]["cadence_ms"]["p99"], 2) if v["cpu_frames"]["cadence_ms"]["p99"] > 0 else 0.0,
            "frame_ms": v["cpu_frames"]["frame_ms"],
            "gpu_cmd_time_ms": v["perf_capture"].get("gpu", {}).get("cmd_time_ms"),
            "execute_top": v["perf_capture"].get("execute_top", [])[:6],
            "realize_top": v["perf_capture"].get("realize_top", [])[:6],
            "renderer_trace_flushed": v["renderer_trace"].get("flushed"),
            "metal_log": v.get("metal_log"),
            "worker_hotspots": v["cpu_sample"].get("worker_hotspots"),
            "capture_png": v["artifacts"].get("capture_png"),
            "flight_captures": v["artifacts"].get("flight_captures"),
        }
        for k, v in results.items()
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
