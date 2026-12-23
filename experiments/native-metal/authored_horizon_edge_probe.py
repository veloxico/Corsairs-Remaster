"""Read-only source/asset check. No engine, GPU, generated files, or timing."""
from math import hypot, sqrt, cos, sin, tan, radians, pi
from mmap import ACCESS_READ, mmap
from pathlib import Path
import re
import struct
import sys

HERE = Path(__file__).resolve().parent
SKIES = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(
    "/Applications/Corsairs Remaster.app/Contents/Resources/RESOURCE/Textures/weather/skies")
COORD = (HERE / "authored_sky.hpp").read_text()
SHADER = (HERE / "volumetric_sky_msl.hpp").read_text()
CPU = (HERE / "engine/src/libs/weather/src/sky.cpp").read_text()
TONE = float(re.search(r"authoredSkyToneScale\(\)\{return (\d+)\.f", COORD)[1])
MIP = int(re.search(r"authoredSkyToneMip\(\)\{return (\d+)u", COORD)[1])


def smooth(t):
    t = min(1., max(0., t))
    return t*t*(3.-2.*t)


def weights(x, z, scale):
    largest = max(x, z)
    a = smooth(1. - (largest-z)*scale/largest)
    b = smooth(1. - (largest-x)*scale/largest)
    return a/(a+b), b/(a+b)


def alpha(image, uv, mip):
    _, w, h, n, fmt, _ = struct.unpack_from("<6I", image)
    assert (w, h, fmt) == (2048, 1024, 21) and mip < n
    offset = 24
    for _ in range(mip):
        offset += w*h*4
        w, h = max(1, w//2), max(1, h//2)
    i = 1./1024.
    u, v = uv
    x = min(w-1, max(0., (i+min(1., max(0., u))*(1.-2.*i))*w-.5))
    y = min(h-1, max(0., (i+min(1., max(0., v))*(1.-i))*h-.5))
    def pixel(a, b):
        return image[offset+4*(w*min(h-1, b)+min(w-1, a))+3]
    def lerp(a, b, f):
        return a + (b-a)*f
    a, b = int(x), int(y)
    return lerp(lerp(pixel(a, b), pixel(a+1, b), x-a),
                lerp(pixel(a, b+1), pixel(a+1, b+1), x-a), y-b)


def witness(hour, row):
    # Across +X/-Z, not independent face samples at the mathematical edge.
    # Keep a cloud feature at fixed elevation, straddle the join in real texels.
    faces = [SKIES/hour/("sky_"+face+".tga.tx") for face in ("FR", "LF")]
    y = 1.-((row+.5)/1024.-1./1024.)/(1.-1./1024.)
    def scan(a, b, t):
        x, z = 1.+t/2048., 1.-t/2048.
        ca, cb = (.5+.5*x/z, 1.-y/z), (.5-.5*z/x, 1.-y/x)
        wa, wb = weights(x, z, 256.)
        ua, ub = weights(x, z, TONE)
        old = wa*alpha(a, ca, 0)+wb*alpha(b, cb, 0)
        new = old+(ua-wa)*alpha(a, ca, MIP)+(ub-wb)*alpha(b, cb, MIP)
        return old, min(255., max(0., new))
    with faces[0].open("rb") as fa, faces[1].open("rb") as fb, \
         mmap(fa.fileno(), 0, access=ACCESS_READ) as a, mmap(fb.fileno(), 0, access=ACCESS_READ) as b:
        samples = [scan(a, b, t) for t in range(-80, 81)]
    for t in (-80, -72, 0, 72, 80):
        assert samples[t+80][0] == samples[t+80][1], (hour, t)
    old, new = (abs(samples[76][k]-samples[84][k]) for k in (0, 1))
    assert old > 150. and new < 20., (hour, row, old, new)
    print(f"{hour}:00 FR/LF row {row}: opacity delta across eight texels {old:.2f} -> {new:.2f}/255")


def lower_air():
    # 08:50. Compare raw, reflected photograph detail with the angular
    # bandwidth of the incident air light, before weather tint and relighting.
    # A per-ray reflection would also need a source image in this kernel.
    kernel = SHADER.split("kernel void sky_authored_air", 1)[1].split("kernel void ", 1)[0]
    assert "access::write" in kernel and ".sample(" not in kernel
    old, new, moments = [], [], []
    for face_index, face in enumerate(("FR", "LF", "BK", "RT")):
        paths = [SKIES / hour / f"sky_{face}.tga.tx" for hour in ("08", "09")]
        with paths[0].open("rb") as a, paths[1].open("rb") as b, \
             mmap(a.fileno(), 0, access=ACCESS_READ) as tex0, mmap(b.fileno(), 0, access=ACCESS_READ) as tex1:
            _, w, h, _, fmt, _ = struct.unpack_from("<6I", tex0)
            assert (w, h, fmt) == (2048, 1024, 21)
            def photo(u, v):
                offset = 24 + 4*(min(h-1, int(v*h))*w + min(w-1, int(u*w)))
                return [(tex0[offset+i] + 5*tex1[offset+i])/6 for i in (2,1,0)]
            for j in range(5, 60):
                bearing = radians(j-32)
                for depression in (10, 15, 20):
                    old.append(photo(.5+.5*tan(bearing), 1.-tan(radians(depression))/cos(bearing)))
            for j in range(12):
                bearing = (j-5.5)*pi/24
                phi = bearing+(face_index-1)*pi/2
                for row, weight in enumerate((.75, .25)):
                    y = (row+.5)/12
                    u = .5+.5*tan(bearing)*(1-2/1024)
                    v = 1.-y/(sqrt(1.-y*y)*cos(bearing))*(1-1/1024)
                    moments.append((phi, weight/48, photo(u, v)))
    for j in range(256):
        azimuth = (j+.5)*pi/128-pi
        new.append([sum(w*(1+cos(phi-azimuth))*rgb[k] for phi,w,rgb in moments) for k in range(3)])
    def spread(samples):
        return max(max(column)-min(column) for column in zip(*samples))
    before, after = spread(old), spread(new)
    assert before > 130 and after < 15, (before, after)
    print(f"08:50 mirrored photo vs incident horizon RGB spread {before:.1f} -> {after:.1f}/255; no cloud image in the lower air field")


def horizon():
    # Mirror the actual radial fade and source-over factors. The terrain must
    # change contrast, not alternately own and lose depth in a screen grid.
    backend = (HERE/"backend.mm").read_text()
    assert "islandOpacity=1.f-smoothstep(.75f,1.f,sqrt(d2))" in backend
    assert "if(islandOpacity<=0.f)discard_fragment();" in backend
    assert "if(u.depthMode.y)current.a=islandOpacity" in backend
    assert "horizonBlend?storm_render::BlendSourceAlpha" in backend
    assert "horizonBlend?storm_render::BlendInverseSourceAlpha" in backend
    assert "islandCoverageThreshold" not in backend
    assert "if(islandHorizonDraw(p)){\n  u.viewport=screenViewport();" in backend
    # Actual reflection/main coverage parity is checked by ffp_lighting_gpu-probe.
    def opacity(distance):
        return 1.-smooth((distance/40000.-.75)/.25)
    assert [opacity(d) for d in (0, 30000, 35000, 40000, 41000)] == [1., 1., .5, 0., 0.]
    assert opacity(hypot(32000., 12000.)) == opacity(32000.*sqrt(1.+(.375)**2))
    def blend(land, backdrop, distance):
        a = opacity(distance)
        return land*a+backdrop*(1.-a)
    for land, backdrop in ((5, 235), (235, 5)):
        assert blend(land, backdrop, 30000) == land
        assert blend(land, backdrop, 35000) == (land+backdrop)/2.
        assert abs(blend(land, backdrop, 39990)-backdrop)<.001
        assert blend(land, backdrop, 40000) == backdrop
    print("sailing terrain: uniform 100% / 50% / 0% contrast at 30 / 35 / 40 km; zero terminal depth")


assert "rgba+=(tone-fine)*skyPhotoLayers" in SHADER and "float mip=float(authoredSkyToneMip());" in SHADER
assert "opacity+=(broad-fine)*faceAlpha(face,storm_metal::authoredSkyToneMip());" in CPU
witness("16", 908)
witness("10", 253)
lower_air()
horizon()
