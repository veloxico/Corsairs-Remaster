# HD effects

Redraws the smoke, fire, water and spark textures of the game.

- `simulate.py` runs a Mantaflow simulation in headless Blender. Two runs are needed:
  - smoke: `Blender -b --factory-startup --python simulate.py -- smoke 144 34 SEED SIM_SMOKE`
  - fire: `Blender -b --factory-startup --python simulate.py -- fire 200 28 1 SIM_FIRE br=2.0 fu=.95 vo=.8 fv=1.2 sp=.14`
- `build_atlas.py SIM_FIRE SIM_SMOKE OUT` renders the simulations into the particle atlas
  (`Particles_list.tga.tx`, 4096x4096, 8x8 cells), its light map (`Particles_listnm.tx`) and the
  textures that are not in the atlas. Run it with Blender's Python (needs `numpy` and `openvdb`).
  `OUT/preview.png` shows the result.

Copy the `.tx` files of `OUT` into `TexturesHD` in the player profile. Deleting them there
restores the original look.

Light map: R = light from the right, G = light from the top (both centred on 128),
B = light from all sides. B = 0 marks a cell that is not smoke and stays unlit. The Metal
backend uses the map only when it is at least 2048 px wide, so the original atlas keeps working.

Every cell carries about as much light as the original one, because effects stack many sprites.
Cell (0,5) is the trail of a flying bullet, not a muzzle flame.
