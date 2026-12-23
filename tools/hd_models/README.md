# HD models

Optional replacements for `RESOURCE/MODELS`, loaded from `ModelsHD` in the player's profile
(`~/Library/Application Support/Iddictive Corsairs/ModelsHD`, or `STORM_HD_MODELS`). The signed app
keeps the originals; delete a file, or the whole folder, to go back.

- `smooth_gm.py IN.gm OUT.gm [LEVEL]`: rounds off a skinned character with curved PN triangles.
  Original vertices, UVs, bones and labels are kept. Used for `Characters/jess5.gm`.
- `extend_seabed.py MODELS_DIR OUT_DIR`: continues beach and port seabeds down into deep water.
- `round_ship.py MODELS_DIR OUT_DIR Ships/`: rounds hull lines, masts, yards, guns and barrels of all ships.
  Planks and right angles stay; the collision block, labels and bounds are copied unchanged.

All need Python with numpy (Blender's bundled Python works).
