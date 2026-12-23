#!/usr/bin/env python3
"""Source and shipped-alpha controls; no game, display, GPU or file writes."""

from pathlib import Path
import struct
import sys


HERE = Path(__file__).resolve().parent
ASSETS = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(
    "/Applications/Corsairs Remaster.app/Contents/Resources/RESOURCE/Textures")
BACKEND = (HERE / "backend.mm").read_text()
RESOURCE = (HERE / "resources.hpp").read_text()
GRASS = (HERE / "engine/src/libs/location/src/grass.cpp").read_text()


def mips(name):
    data = (ASSETS / f"{name}.tga.tx").read_bytes()
    _, w, h, n, fmt, _ = struct.unpack_from("<6I", data)
    assert fmt == 25  # A1R5G5B5, validated by the native TX loader.
    offset = 24
    filtered = bytes(255 if b & 128 else 0 for b in data[offset+1:offset+w*h*2:2])
    for level in range(n):
        old = bytes(255 if b & 128 else 0 for b in data[offset+1:offset+w*h*2:2])
        assert len(old) == len(filtered) == w*h
        yield level, w, h, old, filtered
        offset += w*h*2
        ww, hh = max(1, w//2), max(1, h//2)
        # Actual installed powers-of-two: footprint matches the C++ rect scan.
        filtered = bytes((filtered[2*y*w+2*x] + filtered[2*y*w+min(2*x+1,w-1)] +
                          filtered[min(2*y+1,h-1)*w+2*x] +
                          filtered[min(2*y+1,h-1)*w+min(2*x+1,w-1)] + 2)//4
                         for y in range(hh) for x in range(ww))
        w, h = ww, hh


def foliage(name, sample_level, x, y):
    result = list(mips(name))
    assert result[0][3] == result[0][4]
    top = sum(result[0][4])/len(result[0][4])
    # No manufactured alpha energy in the minification chain.
    assert all(abs(sum(m[4])/len(m[4])-top)<1.5 for m in result)
    _, w, h, old, filtered = result[sample_level]
    assert x < w-1 and y < h-1
    i = y*w+x
    taps = (i, i+1, i+w, i+w+1)
    old_edge = sum(old[j] for j in taps)/4.
    new_edge = sum(filtered[j] for j in taps)/4.
    assert old_edge == 255. and 64 < new_edge < 127
    assert max(filtered) > 230 and min(filtered) < 24

    # Main forest is earlier than sea; the same color fragment owns depth.
    # Covered leaves still occlude and an authored hole has NO depth write
    # in either depth convention even when a detail stage returns alpha=1.
    for reverse in (False, True):
        initial, leaf, water = (0., .7, .4) if reverse else (1., .3, .6)
        def sea_visible(base, ref):
            depth = leaf if base > ref else initial
            return water >= depth if reverse else water <= depth
        assert not sea_visible(old_edge, 64)
        assert sea_visible(new_edge, 127)
        assert sea_visible(0, 127) and not sea_visible(255, 127)
    level, w, h, old, filtered = result[-1]
    assert min(filtered) < 127 < max(filtered)
    print(f"{name} mip {sample_level}: actual bilinear hole {old_edge:.0f} -> {new_edge:.1f}/255; "
          f"mean alpha mip {level} {sum(old)/len(old):.1f} -> {sum(filtered)/len(filtered):.1f}")


assert "s->desc.Format!=top->desc.Format" in RESOURCE and "rgba[at*4+3]=next[at]" in RESOURCE
assert "texture->restoreFoliageMipCoverage();" in BACKEND
assert "if(i==0)baseAlpha=tex.a;" in BACKEND
assert "u.baseCoverage?baseAlpha:current.a" in BACKEND
assert "if(!pass)discard_fragment();" in BACKEND
assert "bool islandBaseCoverage" in BACKEND and "inferred&&islandHorizon>0.f" in BACKEND
assert "u.specularEnable=0;u.baseCoverage=1;" in BACKEND
assert "RenderAlphaReference]=d->islandAlphaReference()" in BACKEND
assert "const bool useColorAlpha=!strictIslandCoverage&&raw.hasColor" in BACKEND
assert "if(presence<=threshold)continue;" in GRASS and "islandCoverageThreshold" not in BACKEND

foliage("leafPalms", 7, 0, 0)
foliage("trees", 4, 8, 8)
print("PASS native-alpha path, water behind holes, solid cores, no per-pixel forest grid")
