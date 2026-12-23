#pragma once

namespace storm_metal {
inline constexpr char particleAtlasMSL[] = R"MSL(
float4 particleAtlasPremultiply(float4 texel) {
    return float4(texel.rgb * texel.a, texel.a);
}

// A flipbook's four clamped taps are shared by both the ordinary and
// magnified paths. Compute their weights once per pixel, not once per cell.
struct ParticleFootprint { float2 lo, hi, k; };
ParticleFootprint particleFootprint(float2 texel, float2 first, float2 last, float footprintSq) {
    float2 base=floor(texel),f=fract(texel);
    float cubic=.40f*(1.f-smoothstep(.12f,.64f,footprintSq));
    return {clamp(base,first,last)+.5f,clamp(base+1.f,first,last)+.5f,
            mix(f,f*f*(3.f-2.f*f),cubic)};
}
float4 particleAtlasRebuild(texture2d<float> atlas, ParticleFootprint taps,
                            float2 origin, float2 dimensions) {
    constexpr sampler pointAtBase(coord::normalized,address::clamp_to_edge,filter::nearest);
    float2 lo=(origin+taps.lo)/dimensions, hi=(origin+taps.hi)/dimensions;
    float4 a=particleAtlasPremultiply(atlas.sample(pointAtBase,lo,level(0.f)));
    float4 b=particleAtlasPremultiply(atlas.sample(pointAtBase,float2(hi.x,lo.y),level(0.f)));
    float4 c=particleAtlasPremultiply(atlas.sample(pointAtBase,float2(lo.x,hi.y),level(0.f)));
    float4 d=particleAtlasPremultiply(atlas.sample(pointAtBase,hi,level(0.f)));
    return mix(mix(a,b,taps.k.x),mix(c,d,taps.k.x),taps.k.y);
}

// The flipbook rect is carried flat by each quad; UV derivatives describe its
// projected footprint, not the animation scale or atlas dimensions alone.
float4 particleAtlasSample(texture2d<float> atlas, sampler authored,
                           float2 uv, float4 rect, float2 uvDx, float2 uvDy) {
    const float2 dimensions = float2(atlas.get_width(), atlas.get_height());
    const float2 dx = uvDx * dimensions, dy = uvDy * dimensions;
    const float footprintSq = max(dot(dx,dx),dot(dy,dy));
    const float2 lower = min(rect.xy,rect.zw), upper = max(rect.xy,rect.zw);
    // Texture coordinates are expressed at texel boundaries in a flipbook.
    // Keep texel centers inside the half-open rect, also for flipped UVs.
    // A minified cell must not pick up its neighbour through bilinear or mip
    // filtering: stay half a texel of the sampled mip inside the rect.
    const float2 margin = min(.5f*max(1.f,sqrt(footprintSq))/dimensions,(upper-lower)*.5f);
    const float2 inside = clamp(uv,lower+margin,upper-margin);
    const float2 first = ceil(lower*dimensions-.5f);
    const float2 last = ceil(upper*dimensions-.5f)-1.f;
    if (!(footprintSq < 1.f) || !all(isfinite(rect)) || any(lower < 0.f) || any(upper > 1.f) ||
        any(first > last) || any(dimensions < 1.f)) {
        return particleAtlasPremultiply(atlas.sample(authored,inside,gradient2d(uvDx,uvDy)));
    }

    ParticleFootprint taps=particleFootprint(uv*dimensions-.5f,first,last,footprintSq);
    float4 rebuilt=particleAtlasRebuild(atlas,taps,float2(0.f),dimensions);
    const float amount = 1.f - smoothstep(.40f, 1.f, footprintSq);
    if (amount >= 1.f) return rebuilt;
    const float4 original = particleAtlasPremultiply(atlas.sample(authored,inside,gradient2d(uvDx,uvDy)));
    return mix(original, rebuilt, amount);
}

bool particleCloseCell(float4 rect) {
    return all(rect.zw-rect.xy==float2(.125f)) &&
           (all(rect.xy==float2(.5f,.125f)) || all(rect.xy==float2(.625f,.125f)) ||
            all(rect.xy==float2(.75f,0.f)));
}

// Local density is independent of the flipbook cell, but each texel's
// original alpha still controls its own modulation before the temporal mix.
float particleDensity(float2 p, float footprintSq) {
    const float2 nearestEdge=min(p,1.f-p);
    const float inside=smoothstep(.035f,.16f,min(nearestEdge.x,nearestEdge.y));
    const float amount=inside*(1.f-smoothstep(.11f,.40f,footprintSq));
    if (amount<=0.f) return 0.f;

    constexpr float tau=6.2831853f;
    const float bend=.75f*sin(tau*dot(p,float2(2.f,-3.f)))+
                     .35f*sin(tau*dot(p,float2(4.f,2.f)));
    const float billow=sin(tau*dot(p,float2(4.f,8.f))+bend)*
                       sin(tau*dot(p,float2(3.f,-4.f))-.6f*bend);
    const float fineWeight=1.f-smoothstep(.07f,.27f,footprintSq);
    const float wisps=sin(tau*dot(p,float2(-9.f,15.f))+1.4f*bend);
    const float modulator=.24f*billow+.12f*fineWeight*wisps;
    return amount*modulator;
}

void particleClosePair(texture2d<float> atlas, sampler s0, sampler s1,
                       float4 uv, float4 r0, float4 r1,
                       float2 dx0, float2 dy0, float2 dx1, float2 dy1,
                       thread float4& a, thread float4& b) {
    bool c0=particleCloseCell(r0), c1=particleCloseCell(r1);
    bool supported=atlas.get_width()==512u && atlas.get_height()==512u;
    float2 d0=dx0*512.f, d1=dy0*512.f;
    float fp=max(dot(d0,d0),dot(d1,d1));
    float2 ex=dx1*512.f,ey=dy1*512.f;
    float fp1=max(dot(ex,ex),dot(ey,ey));
    if (supported && c0 && c1 && fp<.40f && fp1<.40f) {
        // Both 64x64 cells map the same quad. Their integer offsets are
        // the only difference, and at this scale no authored mip is mixed.
        float2 local=(uv.xy-r0.xy)*512.f;
        ParticleFootprint taps=particleFootprint(local-.5f,float2(0),float2(63),fp);
        a=particleAtlasRebuild(atlas,taps,r0.xy*512.f,float2(512));
        b=particleAtlasRebuild(atlas,taps,r1.xy*512.f,float2(512));
        if (a.a<=0.f && b.a<=0.f) return;
        float density=particleDensity(local/64.f,fp);
        a*=1.f+density*(1.f-a.a);
        b*=1.f+density*(1.f-b.a);
        return;
    }
    a=particleAtlasSample(atlas,s0,uv.xy,r0,dx0,dy0);
    b=particleAtlasSample(atlas,s1,uv.zw,r1,dx1,dy1);
    if (!supported) return;
    if (c0 && fp<.40f && a.a>0.f && a.a<1.f)
        a*=1.f+particleDensity((uv.xy-r0.xy)*8.f,fp)*(1.f-a.a);
    if (c1 && fp1<.40f && b.a>0.f && b.a<1.f)
        b*=1.f+particleDensity((uv.zw-r1.xy)*8.f,fp1)*(1.f-b.a);
}
)MSL";
} // namespace storm_metal
