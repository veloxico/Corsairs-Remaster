---
paths:
  - "experiments/native-metal/**"
---

# Native Metal Engine & Ordnance Invariants

## Ordnance & Hull Cleavage
- Run `experiments/native-metal/phonk_ordnance_state_probe.cpp` before rebuilding `engine-1` after missile state, ricochet, Stage-2, or cleavage edits.
- Never leave `manualFlight` active when setting `coasting`; keep cold-water ricochets on `waterDentHits` (distinct from combat fire `damageHits`); anchor all Oreshnik Stage-2 camera/smoke/breach/dent offsets to `oreshnikStage2NozzleZ()..noseTip` without `!continueVelocity` gates.
- When `storm_hull_damage::EnableHullSectionRelease` is `false`, `SHIP::EnsureHullMaterial()` and `convex::reconnect()` stay bypassed at their single owner so planar cleavage runs directly via `storm_ship_laser::prepare`.
- `ship_hull_cleave_policy.hpp` (`evaluateHullCleavage`) is the single cleavage policy owner — never let `AccumulateHullZoneStress` or any second path inflate live-hull damage (`keEquiv`) or split a live ship `> 25% HP` in bypass of it.
- Never add pre-Metal/DX9 `strip(...)` fallbacks gated on `!missileVfx` (which is legitimately `false` when no puffs are visible or in reflection passes).

## Metal Rendering & Performance
- **Stressed frame-pacing & GPU capture:** after Metal shader, water, terrain, physics, ordnance, reflection, or wake edits, capture a live GPU frame via `STORM_METAL_CAPTURE_PNG=/abs/path.png` paired with `python3 tools/benchmark_sea_frame_pacing.py --scenario storm_mayhem --duration 15 --sample-sec 10 --match-player-graphics --installed`. Inspect `.sample.txt` if `frame_ms` regresses or exceeds `gpu_cmd_time_ms` by `> 5 ms`. Note: `storm_mayhem` is 3rd-person only (does not exercise 1st-person `DrawManualAimOverlay` or `Ball_IslandHit`).
- **Ocean coast & per-frame traces:** `storm_metal::updateOceanCoast` runs only on root `ISLAND::Realize` outside `bDrawReflections` (`ISLAND::~ISLAND()` owns cleanup). Never call per-entity/per-sailor `MODEL::Trace` in hot per-frame loops without an O(1) AABB/heightfield pre-check.
- **Rebased `TransformView` & smoke lighting:** `TransformView` translation is zeroed and `-worldCameraPos` lives in `landShadow.worldOrigin`; compute world camera position as `inverseViewForDraw(viewMatrix).columns[3].xyz - landShadow.worldOrigin`. Always run `ensureSceneSmokeLighting()` before effect flushes so pitching above the horizon does not snap smoke to `(1,1,1)`.
- **Rigging alpha-pass order & cut-wall materials:** `Rope`/`Vant`/`VantL`/`VantZ` must render in `SEA_REALIZE` after `Sea` (`65531 > 65530`) so `ZWrite=false` `ShipRope_alpha`/`ShipVant_alpha` passes aren't erased below the horizon. `GEOM::SetHullDrawMaterial` for `cutWall` must retain `texture[0]` with dark interior timber tint (never `TEXTURE_NONE` + bright flat tint).
- **Direct missile hits & wreck fire:** `SHIP::ApplyPhonkBlastSplash` direct hits (`id == params.directHitShip`) must use exact `params.impact` + opposing incoming normal (never the 6-axis AABB fallback that can `continue` or displace the hit). `SHIP::IgniteShipFire` gates on waterline (`world.y >= WaveXZ`), not `!isDead()`, so dry parts of sinking wrecks can still burn.
