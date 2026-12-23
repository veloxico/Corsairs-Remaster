# Corsairs Remaster: project guide

Native macOS (Apple Silicon, Metal) version of "Corsairs: City of Abandoned Ships".
What the game is and where things live: [game.md](game.md). Full workflow: [docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md).
This is a fork of Corsairs Remaster by iddictive; licence and NOTICE files must stay in place.

## What never goes into this repository

It is public. Never commit or write into docs, commit messages or this folder:
- saves, player profiles, logs, crash reports, screenshots of the desktop;
- names, emails, machine paths (`/Users/...`), tokens, passwords, signing identities;
- original game archives, or upscaled textures and models made from them (only the generators in `tools/hd_*` are kept);
- `experiments/native-metal/.cache/` and `experiments/native-metal/inputs/` payloads.

Personal notes and settings go to `.claude/settings.local.json` or `CLAUDE.local.md`; both are ignored by Git.
Commits use a GitHub no-reply address. Push only when the owner asks.

## Update channel

Work happens on `combat-fixes`. Players receive only the `release` branch, and only when its tip is signed:
the installed updater holds the public key and stops before checkout if the signature is missing, made by another key,
or older than the installed build.

Publish a finished version from a clean `combat-fixes`:
```sh
tools/publish_release.sh          # checks, then adds a signed release commit; pushes nothing
```
then push the same commit to `combat-fixes` and `release` when the owner approves.

- The branch name is set in two places that must match: `kDefaultCheckUrl` in
  `experiments/native-metal/engine/src/libs/core/src/game_updater.cpp` and `UPDATE_BRANCH` in
  `experiments/native-metal/update-corsairs.sh`. The public key and fingerprint are next to `UPDATE_BRANCH`.
- The private key stays on the owner's Mac and is never committed or uploaded. To replace it, publish one release
  signed by the old key that carries the new public key; if the old key is lost, players must reinstall by hand.
- Make ordinary commits with `git commit --no-gpg-sign`: a personal or work signing key must not end up in public history.
- After changing the updater run `tools/test_release_signature.sh`.

The updater leaves `docs/evidence` out of the player's download, so nothing in the build or staging path may read it.

The bundle identifier and the player folder `~/Library/Application Support/Iddictive Corsairs` keep their old names on
purpose: renaming them would detach existing saves and settings.

## Gameplay source ownership

**The only place to edit gameplay scripts, headers and INI files is `src/gameplay/`.**

Never edit files directly in:
- `experiments/native-metal/.cache/runtime/` — generated runtime copy (CRLF/CP1251), gitignored
- `/Applications/Corsairs Remaster.app/Contents/Resources/` — installed app copy
- `experiments/native-metal/inputs/gameplay/` — frozen historical snapshot

After editing `src/gameplay/`, deliver changes with:
```sh
cd tools && python3 sync_metal_gameplay.py apply
```

The delivery pipeline converts encoding (UTF-8 → CP1251 where declared in
`manifest.json`) and line endings (LF → CRLF for .c/.h/.ini/.txt), validates
delivery-state hashes, updates both the dev cache and the installed app, and
re-signs the app bundle. Zero pending in both targets is the only acceptable
end state.

Do not update delivery-state JSON files by hand. If sync fails with
"Unknown delivered-file edit", it means someone edited a runtime copy directly —
find the actual change, port it to `src/gameplay/`, and re-run sync.

## Build and stage

See `docs/DEVELOPMENT.md` for the full workflow. Key commands:
```sh
python3 tools/prepare_metal_inputs.py --check
experiments/native-metal/build.sh                    # canonical arm64 engine-1 compile (do not assume cmake on PATH)
experiments/native-metal/run.sh --stage-only         # engine + full staging + install to /Applications
python3 tools/sync_metal_gameplay.py apply           # script-only delivery
python3 tools/sync_metal_gameplay.py apply --path PROGRAM/store/initGoods.c  # single file
```
Never run `run.sh --stage-only` or overwrite `/Applications/Corsairs Remaster.app` while the game is running. Use the same read-only preflight as the installer: `python3 tools/delivery_state.py --wait-for-idle 0`. A busy result means wait for the player to exit, never send signals to the game.

## Apogee submodule & ordnance verification

Pure missile flight profiles, procedural 3D geometry, warheads, mass/staging/kinetic physics, coasting drag/gravity, evasion, air-intercept, reentry heating, guidance, and trail-timing headers are owned by the `third_party/apogee` submodule (`iddictive/Apogee`).
Forwarding headers in `experiments/native-metal/engine/src/libs/ship/src/` (`phonk_missile_profiles.hpp`, `phonk_evasion_threats.hpp`, `phonk_air_intercept.hpp`, `phonk_air_intercept_batch.hpp`) and `experiments/native-metal/missile_trail_timing.hpp` must stay thin `#include <apogee/...>` shims; make missile physics, mass, warhead, and geometry changes in `third_party/apogee` (never duplicate them in `phonk_ordnance.cpp`/`.hpp`) and commit + push `third_party/apogee` (`origin/main`) before updating the parent repo.

Before compiling or installing `engine-1` after missile/ordnance edits:
1. Run `third_party/apogee/tests/test_missiles.cpp` (all 5 strike types × range matrix + negative cases).
2. Run `experiments/native-metal/phonk_ordnance_state_probe.cpp` (missile state & hull cleavage policy invariants).
3. For air-intercept solver edits, verify numerical convergence across `640–3800 m/s`.

Both submodules live in the original author's repositories. To change one, fork it first, point `.gitmodules` at the fork and push there.

## Shockwave submodule

Blast wave physics, sea impact waves, detonation phasing, focused-contact presets, and volumetric Metal explosion shaders are owned by the `third_party/shockwave` submodule (`iddictive/Shockwave`).
Forwarding headers in `experiments/native-metal/` (`phonk_ordnance_render.hpp`, `phonk_ordnance_shaders.hpp`, `phonk_nuclear_smoke_data.hpp`, `cluster_impact_render.hpp`, `cluster_impact_preload.hpp`, `cluster_impact_smoke_flow_data.hpp`), `experiments/native-metal/engine/src/libs/shared_headers/include/shared/` (`sea_nuclear_wave.hpp`, `sea_ai/phonk_warhead.hpp`, `sea_ai/focused_contact_art.hpp`), and `experiments/native-metal/engine/src/libs/sea/src/sea_impact_wave.hpp` must stay thin `#include <shockwave/...>` shims; make changes in `third_party/shockwave` and commit + push `third_party/shockwave` (`origin/main`) instead of leaving detached dirty edits or duplicating code here.

After any explosion wave or shader edit in `third_party/shockwave`:
1. Run `third_party/shockwave/tests/test_explosions.cpp` (CPU physics/wave verification).
2. Run `third_party/shockwave/tests/test_metal_shaders.mm` against Metal/AppKit before rebuilding `engine-1`.

## Evidence and cache

`experiments/native-metal/.cache/` is disposable generated output — never commit it.
`experiments/native-metal/inputs/` is frozen build input — never modify it.
`docs/evidence/` is retained investigation evidence — read-only unless extending.

## Scoped invariants

- **Native Metal engine, shaders, ordnance, and hull cleavage:** see [rules/native-metal.md](rules/native-metal.md).
- **StormScript (`src/gameplay/**/*.c`):** no ternary operator (`? :`); use explicit `if/else`.
