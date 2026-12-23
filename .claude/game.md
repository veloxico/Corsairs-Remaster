# The game

"Corsairs: City of Abandoned Ships" is a pirate RPG set in the Caribbean of the 1660s: sail between islands on a world map,
fight at sea, board ships, walk through towns, trade, take quests and choose a side among England, France, Spain, Holland
and the pirates. The base is GPK 1.3.2 AT + ReConstruction 1.4.1; the interface is Russian.

This version runs natively on Apple Silicon (macOS 15+) through Metal, without Wine or CrossOver.

## Game scenes

| Scene | What happens there | Main scripts (`src/gameplay/PROGRAM`) |
| --- | --- | --- |
| World map | travel, encounters, storms, town flags and names | `worldmap/` |
| Sea | sailing, cannons, forts, weather | `sea_ai/`, `weather/`, `battle_interface/` |
| Boarding and land | sword and pistol fights, towns, dialogs | `Loc_ai/`, `locations/`, `dialogs/` |
| Menus | character, ship, trade, relations, main menu | `interface/` |
| Quests | story and generated quests | `quests/`, `scripts/` |

## Where things live

| Path | Contents |
| --- | --- |
| `src/gameplay/` | the only editable copy of scripts, headers and INI files (StormScript, a C-like language) |
| `experiments/native-metal/engine/` | Storm engine sources in C++ |
| `experiments/native-metal/*.mm`, `*.hpp` | Metal renderer: water, sky, light, effects |
| `experiments/native-metal/branding/` | main menu logo and its prepared texture |
| `third_party/apogee`, `third_party/shockwave` | missile flight and explosion modules (Apache 2.0, separate repositories) |
| `tools/` | build, delivery, checks and asset generators |
| `tools/hd_*` | generators for sharper textures, ship models, effects, map flags and font |
| `docs/` | how individual systems work; `docs/evidence/` keeps past investigations |

## Optional HD packs

The engine looks for `TexturesHD` and `ModelsHD` in the player folder and uses a file from there instead of the original.
Deleting a pack restores the original look. Packs are generated locally and are never published.

## Added in this fork

Crash fixes (ship change after boarding, teleport, map transitions), fixes for the boarding path and ships at captured
ports, a land mini-map (B), reworked lighting, shore water and smoke, larger flags and names on the world map.

## Licences

Engine: GPLv3 (`experiments/native-metal/engine/LICENSE.txt`). Apogee and Shockwave: Apache 2.0 with NOTICE files.
Original game content belongs to its rights holders.
