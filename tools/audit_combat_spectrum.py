#!/usr/bin/env python3
"""Offline audit of actual Corsairs takes, not a claim about speaker loudness."""
from __future__ import annotations

import argparse
from array import array
from functools import lru_cache
import json
import math
from pathlib import Path
import re
import statistics
import subprocess

from check_recorded_combat_audio import APP_ALIAS, ALIAS_PATH, BASE

RATE = 12000
APP = Path("/Applications/Corsairs Remaster.app/Contents/Resources")
COUNTERPART = {
    "phonk_missile_impact": (90, 1120),
    "phonk_missile_impact_kalibr": (90, 1120),
    "phonk_missile_impact_kinzhal": (90, 1120),
    "phonk_missile_impact_shtorm": (125, 1530),
    "phonk_missile_impact_oreshnik": (175, 2250),
    "phonk_missile_cruise": (20, 370),
    "phonk_motor_light": (24, 290),
    "phonk_motor_heavy": (35, 450),
    "phonk_motor_interceptor": (24, 270),
    "phonk_motor_kalibr": (28, 625),
}


def num(db):
    return round(db, 2)


def db(value):
    return 20 * math.log10(max(1.0e-7, value))


def quantile(values, frac):
    a = sorted(values)
    return a[min(len(a) - 1, max(0, math.ceil(len(a) * frac) - 1))]


def biquad(values, freq, kind):
    w = 2 * math.pi * (min(freq, RATE * .497) / RATE)
    c = math.cos(w)
    a = math.sin(w) * math.sqrt(.5)
    if kind == "lp":
        b0, b1, b2 = (1-c)/2, 1-c, (1-c)/2
    else:
        b0, b1, b2 = (1+c)/2, -1-c, (1+c)/2
    scale = 1 / (1+a)
    b0, b1, b2, a1, a2 = b0*scale, b1*scale, b2*scale, -2*c*scale, (1-a)*scale
    z1 = z2 = 0.0
    out = []
    for v in values:
        o = v*b0 + z1
        z1 = v*b1 + z2 - a1*o
        z2 = v*b2 - a2*o
        out.append(o)
    return out


def power(values):
    return sum(x*x for x in values) / max(1, len(values))


def ratio(values, flo, fhi):
    band = biquad(biquad(values, flo, "hp"), fhi, "lp")
    return db(math.sqrt(power(band)/max(1e-9, power(values))))


def percentile_windows(values):
    p = [math.sqrt(power(values[i:i+600])) for i in range(0,len(values),600)]
    active = [n for n in p if n > max(p)*.03162]
    return db(statistics.median(active)), db(quantile(active, .95))


@lru_cache(maxsize=None)
def source(path):
    out = subprocess.check_output(["ffmpeg", "-nostdin", "-v", "error", "-i", str(path),
                                   "-t", "12", "-ar", str(RATE), "-ac", "1", "-f", "f32le", "-"])
    return array("f", out)


def smooth(t):
    t=max(0.,min(1.,t))
    return t*t*(3-2*t)


def fade(distance, near, far, spread):
    if distance >= far or far <= near: return 0
    return (1-smooth((distance-near)/(far-near))) / (1 + max(0,distance-near)/spread if spread else 1)


def spec(block):
    result = {}
    for line in block.splitlines():
        if "=" in line and not line.lstrip().startswith(";"):
            key,value=line.split("=",1)
            result.setdefault(key.strip(),[]).append(value.strip())
    return result


def measure(alias, kind, take, block, path, wet, installed):
    get=lambda k,d: float(block.get(k,[d])[0])
    values=source(path)
    if kind=="name":
        off=round(get("start_offset",0)*RATE)
        values=values[off:] if off<len(values)-600 else values
    assert values, str(path)
    peak=max(map(abs,values)); p50,p95=percentile_windows(values)
    near,far=get("minDistance",0),get("maxDistance",1)
    cap,spread=COUNTERPART.get(alias,(0,0))
    if alias == "phonk_missile_cruise" and not installed:
        spread=440
    if alias.startswith("phonk_missile_launch_"):
        cap,spread=70,1050 if alias.endswith("_kalibr") else 1880
    if alias.startswith("cannon_fire") or alias=="fort_cannon_fire":
        cap,spread=92,max(250,min(2450 if alias=="fort_cannon_fire" else 2080,far*(.37 if alias=="fort_cannon_fire" else .34)))
    near=min(near,cap) if cap else near
    strength=get("volume",1)*get("loop_mix_gain",1)
    if wet:
        heavy=alias.endswith("_oreshnik")
        near=80 if heavy else 45
        if installed or alias.endswith("_shtorm"):
            spread,scale=(750 if heavy else 380),.72
        else:
            spread,scale=(1000 if heavy else 650),.75
        strength*=scale
    metrics={"time_s":round(len(values)/RATE,3),"peak":num(db(peak)),"crest":num(db(peak)-p50),
             "p50":num(p50),"p95":num(p95),"low35_180":num(ratio(values,35,180)),
             "body180_450":num(ratio(values,180,450)),"presence2k_6k":num(ratio(values,2000,5970)),
             "tail70":num(db(math.sqrt(power(values[-840:])))-p50),"last":num(db(abs(values[-1])))}
    for dist in (30,350,900,1500,4500,20000):
        geom=fade(dist,near,far,spread)
        if "cinematic_tail_start" in block:
            start,end=get("cinematic_tail_start",0),get("cinematic_tail_end",0)
            blend=smooth((dist-start)/(far-start))
            if kind=="name": geom*=1-blend
            else:
                u=max(0,min(1,(dist-far)/(end-far)))
                tail=(1-smooth((u-.72)/.28))/(1+2.8*u)
                balance=max(0 if wet else .55,spread/(spread+max(0,start-near))) if spread else 1.
                geom=blend*tail*get("cinematic_tail_gain",0)*balance
        lowpass=0
        if block.get("perception_profile") and kind=="name":
            u=(dist-near)/max(1,far-near)
            lowpass=2500 if u>=.82 else 4800 if u>=.64 else 8600 if u>=.42 else 14000 if u>=.20 else 0
            if wet and not installed and not alias.endswith("_shtorm"): lowpass=min(lowpass or 8600,4800)
        v=(biquad(values,lowpass,"lp") if 0<lowpass<RATE*.49 else values)
        a50,a95=percentile_windows(v)
        metrics[f"at{dist}"]=[num(a50+db(strength*geom)),num(a95+db(strength*geom))]
    return metrics


def run(installed):
    manifest=json.loads((BASE/"manifest.json").read_text())["files"]
    path=APP/"RESOURCE/INI/aliases/sound_alias.ini" if installed else ALIAS_PATH
    raw=path.read_bytes()
    text=raw.decode("utf-8",errors="replace")
    sections=dict(re.findall(r"(?ms)^\[([^\n]+)\]\r?\n(.*?)(?=^\[|\Z)",text))
    # Include every active main cannon calibre, both extra muzzle/pass layers,
    # contact and water families, plus all typed missile stages.
    aliases={x for x in sections if x in APP_ALIAS or x.startswith(("phonk_missile_", "phonk_motor_", "cannon_fire", "naval_")) or x in {
        "fort_cannon_fire","fort_aa_autocannon","bomb2bort","ball2bort","ball_land_hit","ball_splash",
        "bomb_water_impact","debris_splash","fort_cann_explode","cannon_explosion","ship_explosion"}}
    recorded={p.relative_to(APP).as_posix().lower():p for p in (APP/"RESOURCE/Sounds").rglob("*") if p.is_file()}
    result={}
    missing=[]
    for alias in sorted(aliases):
        block=spec(sections[alias])
        for kind in ("name","cinematic_tail"):
            for take in block.get(kind,[]):
                rel="RESOURCE/Sounds/"+take.split(",")[0].replace("\\","/")
                row=manifest.get(rel)
                audio=BASE/row["prepared"] if not installed and row else recorded.get(rel.lower())
                if not audio or not audio.is_file():
                    missing.append([alias,take]);continue
                for wet in ([False,True] if alias.startswith("phonk_missile_impact") else [False]):
                    key=alias+(":wet" if wet else "")+":"+kind+":"+take
                    result[key]=measure(alias,kind,take,block,audio,wet,installed)
    return result,missing


def acceptance(before, after):
    def takes(data, alias):
        return [v for k,v in data.items() if k.startswith(alias+":name:")]
    def median_near(data, alias):
        return statistics.median(v["at30"][0] for v in takes(data,alias))
    def variant_spread(data, alias):
        v=[x["at30"][0] for x in takes(data,alias)]
        return max(v)-min(v)
    def cannon_peak(data):
        return max(v["peak"]+v["at30"][0]-v["p50"] for k,v in data.items()
                   if k.startswith(("cannon_fire:", "cannon_fire_", "fort_cannon_fire:")))
    for alias in ("phonk_missile_launch_shtorm", "phonk_missile_impact_shtorm", "phonk_missile_impact_shtorm:wet",
                  "phonk_motor_heavy"):
        assert {k:v for k,v in before.items() if k.startswith(alias+":")} == {
            k:v for k,v in after.items() if k.startswith(alias+":")}, alias
    for alias in ("phonk_missile_impact_oreshnik","phonk_missile_impact_oreshnik:wet"):
        improvement=median_near(after,alias)-median_near(before,alias)
        take_p95=max(v["at30"][1] for v in takes(after,alias))
        assert improvement>=8 and take_p95<=-17, (alias,improvement,take_p95)
        print(f"{alias}: near P50 {improvement:+.1f} dB; loudest P95 {take_p95:.1f} dBFS")
    for alias in ("phonk_missile_impact_kinzhal","phonk_missile_flyby"):
        old,new=variant_spread(before,alias),variant_spread(after,alias)
        assert new<=7 and new<=old*.45, (alias,old,new)
        print(f"{alias}: variant P50 spread {old:.1f} → {new:.1f} dB")
    assert cannon_peak(after)<=-1.5, cannon_peak(after)
    print(f"Single cannon peak before summing: {cannon_peak(before):+.1f} → {cannon_peak(after):+.1f} dBFS")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--installed",action="store_true")
    p.add_argument("--out",type=Path)
    p.add_argument("--against",type=Path,help="check this candidate against a measurement of the prior install")
    args=p.parse_args()
    rows, missing=run(args.installed)
    if args.out: args.out.write_text(json.dumps({"rows":rows,"missing":missing},indent=2)+"\n")
    print(f"{len(rows)} takes/phase/surface rows, {len(missing)} unresolved legacy assets.")
    for family in ("phonk_missile_launch","phonk_missile_impact","phonk_motor","cannon_fire","naval_muzzle","naval_water"):
        take=[v for k,v in rows.items() if k.startswith(family) and ":wet:" not in k and ":cinematic_tail:" not in k]
        vals=lambda key:[v[key] for v in take]
        print(f"{family:26} voices {len(take):3}  low P50 {num(statistics.median(vals('low35_180'))):+6.1f} dB  "
              f"body P50 {num(statistics.median(vals('body180_450'))):+6.1f}  attack P95 {num(quantile(vals('p95'),.95)):+6.1f} dBFS")
    if missing: print("Unresolved:", missing)
    if args.against:
        assert not missing
        acceptance(json.loads(args.against.read_text())["rows"],rows)
