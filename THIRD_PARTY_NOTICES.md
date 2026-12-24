# Authors, licences and third-party material

This repository is an unofficial, non-commercial fan project. It is not affiliated with, endorsed by or sponsored by
the developers, publishers or rights holders of the original game. Game titles, names and trademarks belong to their
respective owners and are used only to say which game the project works with.

There is no single licence for the whole repository. Each part keeps the terms listed here.

## Origin of this fork

This is a modified version of [Corsairs Remaster](https://github.com/iddictive/Corsairs-Remaster),
Copyright 2026 Mikhail Drozdov (iddictive), taken at commit `16d7c0e`. Most of the code, tools and documentation is that
author's work, and the full commit history is kept. The original project states no licence for its own tools,
documentation and prepared assets, so this fork grants no additional rights to them.

Changes made in this fork by veloxico since December 2026 include combat, boarding and trade fixes, lighting and
rendering changes, a land mini-map, map flags, optional HD asset generators, a separate signed update channel and a new
menu logo. The exact list is in the commit history: `git log 16d7c0e..`.

## Code

| Part | Author | Licence |
| --- | --- | --- |
| `experiments/native-metal/engine`: Storm engine, modified by iddictive and, since December 2026, by veloxico | Storm engine authors and contributors | GPL-3.0, [text](experiments/native-metal/engine/LICENSE.txt) |
| `third_party/apogee`: missile flight and trajectory module, unmodified | Mikhail Drozdov (iddictive) | Apache-2.0, see its `LICENSE` and `NOTICE` |
| `third_party/shockwave`: explosion and blast wave module, unmodified | Mikhail Drozdov (iddictive) | Apache-2.0, see its `LICENSE` and `NOTICE` |
| `experiments/native-metal/inputs/native/sky` | Juan Linietsky, Ariel Manzur, Godot Engine contributors and others | [Notices](experiments/native-metal/inputs/native/sky/LICENSE) |
| `experiments/native-metal/third_party/mapbox-earcut` | Mapbox | ISC, [text](experiments/native-metal/third_party/mapbox-earcut/LICENSE) |
| Clipper2, in the engine's `geometry/third_party` | Angus Johnson | BSL-1.0, [text](experiments/native-metal/engine/src/libs/geometry/third_party/clipper2/LICENSE) |
| proctree, in the engine's `location/src/forest_vendor` | Paul Brunt, Jari Komppa | [Text](experiments/native-metal/engine/src/libs/location/src/forest_vendor/LICENSE) |
| miniaudio and stb_vorbis, in `experiments/native-storm/audio/third_party` | David Reid; Sean Barrett | Licence text at the end of each file |

Changes made by veloxico to the GPL-licensed engine are offered under the same GPL-3.0 licence.

The notices of Apogee and Shockwave ask for these credits:

- Missile flight & trajectory module by iddictive (Corsairs Remaster), https://github.com/iddictive/Apogee
- Explosion VFX & blast wave module by iddictive (Corsairs Remaster), https://github.com/iddictive/Shockwave

## Models, motion and effects

| Material | Author and source | Licence and changes |
| --- | --- | --- |
| Boxing motion, `src/assets/unarmed/mocap` | [Open Motion Project, ACCAD, The Ohio State University](https://accad.osu.edu/research/motion-lab/mocap-system-and-data) | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/); retargeted, trimmed, one move mirrored |
| Kick motion, `src/assets/roundhouse/mocap` | [CMU Graphics Lab Motion Capture Database](http://mocap.cs.cmu.edu/) | The data used in this project was obtained from mocap.cs.cmu.edu. The database was created with funding from NSF EIA-0196217. |
| Explosion volumes, `src/assets/cluster-vfx/*-vdb` | [JangaFX](https://jangafx.com/software/embergen/download/free-vdb-animations/) | CC0 1.0 |
| Smoke and explosion flipbooks, `src/assets/cluster-vfx` | [Unity Labs Paris](https://unity.com/blog/engine-platform/free-vfx-image-sequences-flipbooks) | CC0 1.0 |
| Some ground, rock and wood textures | [Poly Haven](https://polyhaven.com/license) | CC0 1.0; exact pages are in the material manifests |

A character model resembling a real public figure was removed from the game in December 2026. Its development files remain
only in `docs/evidence/putin-model-20261113`. They use
[Putin Bust by cgmodelsnet](https://sketchfab.com/3d-models/aa3241a2f12443c483eb1b6eabb1e7fe) (reduced, cut, fitted to a
game body and retextured) and a
[Kremlin.ru portrait](https://commons.wikimedia.org/wiki/File:Vladimir_Putin_portrait_%282024-02-23%29.png) as a texture
reference, both under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

## Sounds

The music track is unmodified. Every other recording was cut, filtered and converted. Exact files and edits are in `src/assets/audio/manifest.json`.

| Recording | Author and source | Licence |
| --- | --- | --- |
| Music: Conceited, © 2024 | [JMHBM (Johnathon M. Horner, Beat Mekanik)](https://freemusicarchive.org/music/beat-mekanik/single/conceited/) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Fabric Swish | [harrietniamh](https://freesound.org/people/harrietniamh/sounds/400351/) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Disposal of explosive objects in Mykolaiv Oblast | [State Emergency Service of Ukraine](https://commons.wikimedia.org/wiki/File:Disposal_of_explosive_objects_in_Mykolaiv_Oblast_%282024-04-11%29.webm) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| USS Barry Tomahawk launch | [U.S. Navy / Jonathan Sunderman](https://commons.wikimedia.org/wiki/File:USS_Barry_fires_Tomahawk_for_Operation_Odyssey_Dawn.ogv) | [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/); public domain in the U.S. |
| Sharp Explosion Weird_Natural_reverb | [Rudmer Rotteveel](https://freesound.org/people/Rudmer_Rotteveel/sounds/336009/) | CC0 1.0 |
| Howling Massive Explosion | [qubodup](https://freesound.org/people/qubodup/sounds/840512/) | CC0 1.0 |
| Water splash | [nilbul](https://freesound.org/people/nilbul/sounds/404829/) | CC0 1.0 |
| watersplash02 | [nknverpacker](https://freesound.org/people/nknverpacker/sounds/563860/) | CC0 1.0 |
| Explosion-LS100155 | [Fg2](https://commons.wikimedia.org/wiki/File:Explosion-LS100155.ogg) | Public domain |
| Launch and cannon recordings | U.S. Navy, White Sands Missile Range Public Affairs, National Park Service, NASA | Public domain in the U.S.; links are in the manifest |

Use of U.S. government, NASA or other official recordings does not imply their endorsement.

Versions before December 2026 played "Faster" by RAIZHELL ([NCS](https://ncs.io/Faster)). It was removed and was never
stored in this repository.

## Original game material

Scripts, interface files and some models and textures here are derived from the original game and its community
modifications. They are included only so that the changes can be studied and applied to a copy of the game that the user
already has. This project claims no rights to them and grants none. The complete game is not distributed here.

## Reporting a problem

If you hold rights to something in this repository and want it credited differently or removed, please
[open an issue](https://github.com/veloxico/Corsairs-Remaster/issues) and name the file. It will be corrected or removed.
