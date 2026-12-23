# HD texture pack

Redraws the installed game's textures at 2x (4x up to 256 px) with the
super-resolution model built into macOS (VideoToolbox). Nothing is downloaded.
Original mip levels are kept bit-exact below the new level 0; textures that had
to change format are the exception.

The engine (`renderer/src/hd_texture_pack.hpp`) reads the result from
`~/Library/Application Support/Iddictive Corsairs/TexturesHD`. Rename or remove
that folder to play with the original textures. `STORM_HD_TEXTURES` overrides
the path for tests.

```sh
cd tools/hd_textures
swiftc -O upscale2x.swift -o upscale2x
clang++ -O3 -std=c++20 bc_encode.cpp -o bc_encode
python3 build_hd.py OUTDIR            # needs numpy; resumable, ~20 min, ~22 GB
python3 apply_aliases.py OUTDIR
```

Sky, water, particles, fonts, masks, normal maps and cubemaps are skipped.
Painted ground (`shadow*.tga`, one image per street, beach or jungle) is included:
its block-compression colour squares are removed first, so its lower mips are
re-encoded too. Rebuild only those with `build_hd.py OUTDIR shadow`.

Effect textures (smoke, fire, splashes, blood) are built separately: see `../hd_effects/README.md`.
