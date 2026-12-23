#pragma once
#include "cloud_visibility_msl.hpp"
#include "sky_fog.hpp"
#include "shadow_quality.hpp"
#include "point_shadow_sampling.hpp"
#include <cstdint>
#include <cstddef>
#include <string>
#include "anti_tiling_msl.hpp"
#include "shared/sea_whirlpool.hpp"
#include "engine/src/libs/sea/src/sea_lattice.hpp"

// Exact FNV-1a fingerprints of the shipped shader token streams, including END.
// Unknown shaders stay unsupported: no heuristic substitution of unrelated effects.
enum class SeaShaderKind : uint32_t { None=0, Sea2=1, Sea3=2, Foam=3, Sun=4 };
inline uint64_t seaShaderFingerprint(const uint32_t* words) {
    if (!words) return 0;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<4096;++i) {
        uint32_t w=words[i];
        for(unsigned b=0;b<4;++b) { hash^=(w>>(8*b))&255;hash*=1099511628211ull; }
        if(i && w==0x0000ffffu) return hash;
    }
    return 0;
}
inline SeaShaderKind identifySeaVertexShader(const uint32_t* words) {
    switch(seaShaderFingerprint(words)) {
        case 0x3acf95ada782c00cull:return SeaShaderKind::Sea2;
        case 0x0d45297e604043caull:return SeaShaderKind::Sea3;
        case 0x7d7a4a582888cd4aull:return SeaShaderKind::Foam;
        case 0x3fb348e8c056a4d7ull:return SeaShaderKind::Sun;
        default:return SeaShaderKind::None;
    }
}
inline SeaShaderKind identifySeaPixelShader(const uint32_t* words) {
    switch(seaShaderFingerprint(words)) {
        case 0x3fe8cb1430afb9bfull:return SeaShaderKind::Sea2;
        case 0x337d507d3e2deb7eull:return SeaShaderKind::Sea3;
        case 0x6e856569b902869cull:return SeaShaderKind::Foam;
        case 0x98ee8718a3bdead1ull:return SeaShaderKind::Sun;
        default:return SeaShaderKind::None;
    }
}
inline const char* seaVertexFunction(SeaShaderKind k) {
    switch(k) {case SeaShaderKind::Sea2:return "sea2_vs";case SeaShaderKind::Sea3:return "sea3_vs";case SeaShaderKind::Foam:return "seafoam_vs";case SeaShaderKind::Sun:return "seasun_vs";default:return nullptr;}
}
inline const char* seaPixelFunction(SeaShaderKind k) {
    switch(k) {case SeaShaderKind::Sea2:return "sea2_fs";case SeaShaderKind::Sea3:return "sea3_fs";case SeaShaderKind::Foam:return "seafoam_fs";case SeaShaderKind::Sun:return "seasun_fs";default:return nullptr;}
}

// Direct transcription of RESOURCE/techniques/weather/sea_shaders.h.
// Positions/normals/UVs are the ORIGINAL CPU-generated animated SeaVertex mesh.
// One host layout for the renderer and the offline water probe.
struct SeaUniform {
    simd_float4 vc[256], pc[32], fogColor, bump1, bump3;
    uint32_t stride, fogEnabled, bumpIsVolume;
    float airExtinction;
    simd_float4x4 inverseProjection, projection, viewMatrix;
    simd_float4 viewport, sceneSize;
    uint32_t depthRefractionEnabled, sceneReverseZ, cameraMedium, depthPad2;
    simd_float4 waterIrradiance, weatherWater, weatherFoam, solarDirectionBlend;
    simd_float4 sunScreen, solarSpectrum, reflectionCameraOffset, logicalClipZRow;
    simd_float4 reflectionFaceOffsets[6];
    uint32_t reflectionGeometryMask, hdr, lampCount, reflectionPad2;
    simd_float4 coastSpec, seaOpticsParams;
    simd_float4x4 sunWorld[2];
    simd_float4 sunFocusSplits, seaShadowSpec;
    simd_float4 lampFromEye[8], lampColor[8], lampFalloff[8];
};
static_assert(offsetof(SeaUniform,reflectionFaceOffsets)==5040 &&
              offsetof(SeaUniform,reflectionGeometryMask)==5136 &&
              offsetof(SeaUniform,coastSpec)==5152 &&
              offsetof(SeaUniform,seaOpticsParams)==5168 &&
              offsetof(SeaUniform,sunWorld)==5184 &&
              offsetof(SeaUniform,lampFromEye)==5344 && sizeof(SeaUniform)==5728);

// Slots 0..7 retain 2D texture bindings; slot 8 is the original bump volume
// (stage 0 or stage 4 for foam), and slot 9 is the original stage-3 cube map.
inline const std::string seaShaderSourceStorage=std::string(antiTilingMSL)+storm_metal::cloudVisibilityMSL+storm_metal::skyFogMSL+storm_metal::shadow_quality::cascadeMSL+storm_metal::point_shadow::SamplingMSL+R"MSL(
#include <metal_stdlib>
using namespace metal;
struct SeaU {
    float4 vc[256]; float4 pc[32]; float4 fogColor; float4 bump1; float4 bump3;
    uint stride; uint fogEnabled; uint bumpIsVolume; float airExtinction;
    float4x4 inverseProjection; float4x4 projection; float4x4 viewMatrix;
    float4 viewport; float4 sceneSize;
    uint depthRefractionEnabled; uint sceneReverseZ; uint cameraMedium; uint depthPad2;
    float4 waterIrradiance; // RGB: actual weather ambient + enabled directional light; W: validity
    float4 weatherWater;    // RGB: display-space palette; W: broad reflection luminance ceiling/validity
    float4 weatherFoam;     // RGB: display-space palette; alpha remains texture/authored
    float4 solarDirectionBlend; // XYZ: active sun/moon direction (zero = authored sky); W: cloud cache blend
    float4 sunScreen;
    float4 solarSpectrum;   // same atmospheric spectrum as the clouds and geometry
    float4 reflectionCameraOffset; // main camera minus capture origin; W: current valid faces
    float4 logicalClipZRow; // forward WVP row 2, supplied separately for reverse-Z draws
    float4 reflectionFaceOffsets[6]; // main camera minus per-face capture origin; W: face has geometry
    uint reflectionGeometryMask; uint hdr; uint lampCount; uint reflectionPad2;
    float4 coastSpec;
    float4 seaOpticsParams;
    float4x4 sunWorld[2];
    float4 sunFocusSplits;
    float4 seaShadowSpec;
    float4 lampFromEye[8]; float4 lampColor[8]; float4 lampFalloff[8];
};
struct SeaO {
    float4 position [[position]];
    float4 diffuse; float4 specular;
    float4 t0; float4 t1; float4 t2; float4 t3; float4 t4;
    float fog;
    float3 surfaceNormal; float3 viewToEye; float3 waterBody;
    float3 fogColor;
    float2 eventMaterial; float2 nuclearMaterial; float2 worldXZ;
    float3 worldPos;
};
struct SeaInput {float4 p;float3 n;float2 uv;float2 eventMaterial;float2 nuclearMaterial;float nuclearHeight;float ordinaryHeight;float ordinaryActive;float wakeTurbulence;};
SeaInput seaInput(const device uchar* bytes,uint index,uint stride,constant SeaU& u) {
    const device float* p=(const device float*)(bytes+index*stride);
    SeaInput v;v.p=float4(p[0],p[1],p[2],1);v.n=float3(p[3],p[4],p[5]);v.uv=float2(p[6],p[7]);
    // vc240.x declares native's extended layout even with an inactive wave.
    // The native SEA evaluator owns both values, including its event envelope.
    // Existing 32-byte fixture vertices retain their ordinary material contract.
    v.eventMaterial=(u.vc[240].x>.5f&&stride>=40u)?saturate(float2(p[8],p[9])):float2(0);
    v.nuclearMaterial=(u.vc[240].x>.5f&&stride>=48u)?saturate(float2(p[10],p[11])):float2(0);
    v.nuclearHeight=(u.vc[240].x>.5f&&stride>=52u)?p[12]:0.f;
    v.ordinaryHeight=(u.vc[240].x>.5f&&stride>=60u)?p[13]:0.f;
    v.ordinaryActive=(u.vc[240].x>.5f&&stride>=60u)?p[14]:0.f;
    v.wakeTurbulence=(u.vc[240].x>.5f&&stride>=64u)?saturate(p[15]):0.f;
    return v;
}
float3 seaNormalize(float3 v) {return v*rsqrt(max(dot(v,v),1.e-20f));}
// Physical wave layers use positive, uncentered height samples. Their amplitudes
// already include the weather blend and shoreline limit. Read the native range
// instead of assuming a fixed tide, wind preset or world-height zero.
bool seaHasOrdinaryWaveFields(constant SeaU& u) {
    return u.vc[225].z==1.f&&u.stride>=60u&&u.vc[240].x>.5f;
}
float seaOrdinaryRange(constant SeaU& u) {
    if(!seaHasOrdinaryWaveFields(u))return 0.f;
    const uint count=uint(clamp(u.vc[225].x,0.f,7.f));
    float range=0.f;for(uint i=0;i<count;++i)range+=u.vc[226+i].z+u.vc[226+i].w;
    return range;
}
SeaO seaBase(SeaInput v,constant SeaU& u,thread float& logicalClipZ) {
    SeaO o;
    // m4x4 uses four constant rows; sea.cpp explicitly transposes the WVP.
    // vc[24..27] hold the physical WVP, formed from the physical projection
    // before multiplication by view/world; logicalClipZRow stays forward.
    o.position=float4(dot(v.p,u.vc[24]),dot(v.p,u.vc[25]),dot(v.p,u.vc[26]),dot(v.p,u.vc[27]));
    logicalClipZ=u.sceneReverseZ?dot(v.p,u.logicalClipZRow):o.position.z;
    o.surfaceNormal=v.n;o.viewToEye=u.vc[23].xyz-v.p.xyz;
    // Spray can shorten visibility at the surface, but never clear the air
    // between it and the eye. Retain authored sea units (base-2 density).
    if(u.airExtinction>0.f&&u.cameraMedium!=1u) {
        float aerosol=u.airExtinction-molecularExtinction.y;
        float air=molecularExtinction.y+marineColumn(aerosol,u.vc[23].y,v.p.y);
        o.fog=exp(-length(o.viewToEye)*max(air,.69314718f*u.vc[1].w));
    } else o.fog=exp2(-logicalClipZ*u.vc[1].w);
    if(u.vc[238].y>100.f&&u.cameraMedium!=1u)
        o.fog*=1.f-smoothstep(.62f*u.vc[238].y,.97f*u.vc[238].y,max(o.position.w,logicalClipZ));
    o.eventMaterial=v.eventMaterial;o.nuclearMaterial=v.nuclearMaterial;o.worldXZ=v.p.xz+u.vc[241].xy;
    o.worldPos=v.p.xyz;
    o.fogColor=u.fogColor.rgb;
    // The weather palette already combines authored pigment with the smoothed
    // visible fog/ambient state. Convert it once at vertex frequency. Preserve
    // the old illumination path as the exact fallback when the bridge is absent.
    if(u.weatherWater.w>0) o.waterBody=pow(saturate(u.weatherWater.rgb),float3(2.2f));
    else {
        float skyEnergy=clamp(dot(pow(max(u.vc[30].rgb,float3(0)),float3(2.2f)),float3(.2126f,.7152f,.0722f)),.015f,1.f);
        o.waterBody=mix(float3(.008f,.055f,.075f),pow(saturate(u.vc[29].rgb),float3(2.2f)),.24f)*skyEnergy;
        if(u.waterIrradiance.w>0) {
            float illumination=max(u.waterIrradiance.x,max(u.waterIrradiance.y,u.waterIrradiance.z));
            o.waterBody*=illumination;
        }
    }
    o.diffuse=float4(0);o.specular=float4(0);
    o.t0=float4(v.uv,u.vc[2].x,0);o.t1=o.t2=o.t3=o.t4=float4(0);
    o.t4.x=seaOrdinaryRange(u); // unused legacy interpolator: physical wave range for modern facets
    o.t4.y=saturate(v.ordinaryHeight/max(o.t4.x,.001f))*saturate(v.ordinaryActive);
    o.t4.z=v.wakeTurbulence;
    o.t4.w=saturate(v.ordinaryActive);
    return o;
}
void seaColors(thread SeaO& o,SeaInput v,constant SeaU& u) {
    float3 normal=seaNormalize(v.n),ray=seaNormalize(v.p.xyz-u.vc[23].xyz);
    float cosine=-dot(ray,normal),eta=u.vc[34].x;
    float root=sqrt(max(1.f+eta*eta*(cosine*cosine-1.f),0.f));
    float a=(cosine-eta*root)/(cosine+eta*root);
    float b=(eta*cosine-root)/(eta*cosine+root);
    float fresnel=min((a*a+b*b)*u.vc[0].z,u.vc[34].y);
    float optical=exp2(-abs(u.vc[28].x/ray.y));
    float sky=dot(u.vc[58].xyz,normal)*u.vc[28].y*fresnel;
    // Legacy oD0/oD1 color outputs clamp before raster interpolation.
    o.diffuse=saturate(float4(sky*u.vc[30].xyz,(1.f-fresnel)*optical*u.vc[28].z));
    o.specular=saturate(float4((1.f-fresnel)*(1.f-optical)*u.vc[29].xyz,1));
}
void seaBasis(thread SeaO& o,SeaInput v,constant SeaU& u) {
    float3 n=seaNormalize(v.n),eye=-seaNormalize(v.p.xyz-u.vc[23].xyz);
    float3 tangent=seaNormalize(cross(n,u.vc[33].xyz));
    float3 bitangent=seaNormalize(cross(n,tangent));
    float3 third=cross(tangent,bitangent);
    o.t1=float4(dot(tangent,u.vc[36].xyz),dot(bitangent,u.vc[36].xyz),dot(third,u.vc[36].xyz),eye.x);
    o.t2=float4(dot(tangent,u.vc[37].xyz),dot(bitangent,u.vc[37].xyz),dot(third,u.vc[37].xyz),eye.y);
    o.t3=float4(dot(tangent,u.vc[38].xyz),dot(bitangent,u.vc[38].xyz),dot(third,u.vc[38].xyz),eye.z);
}
vertex SeaO sea2_vs(uint id [[vertex_id]],const device uchar* bytes [[buffer(0)]],constant SeaU& u [[buffer(1)]]) {
    SeaInput v=seaInput(bytes,id,u.stride,u);float logicalClipZ;SeaO o=seaBase(v,u,logicalClipZ);seaColors(o,v,u);seaBasis(o,v,u);return o;
}
vertex SeaO seasun_vs(uint id [[vertex_id]],const device uchar* bytes [[buffer(0)]],constant SeaU& u [[buffer(1)]]) {
    SeaInput v=seaInput(bytes,id,u.stride,u);float logicalClipZ;SeaO o=seaBase(v,u,logicalClipZ);seaBasis(o,v,u);return o;
}
vertex SeaO seafoam_vs(uint id [[vertex_id]],const device uchar* bytes [[buffer(0)]],constant SeaU& u [[buffer(1)]]) {
    SeaInput v=seaInput(bytes,id,u.stride,u);float logicalClipZ;SeaO o=seaBase(v,u,logicalClipZ);seaBasis(o,v,u);
    o.t0=o.t1;o.t1=o.t2;o.t2=o.t3;
    // Interpolate signed coverage; clipping at each vertex makes the foam
    // edge follow the large sea triangles when viewed from above.
    o.t3=float4(v.uv*u.vc[3].z,(v.p.y-v.nuclearHeight-u.vc[3].x)*u.vc[3].y,seaOrdinaryRange(u));
    o.t4=float4(o.worldXZ+v.n.xz*(3.f*u.vc[225].y),
                v.p.y-v.nuclearHeight-v.ordinaryHeight,v.ordinaryActive);return o;
}
vertex SeaO sea3_vs(uint id [[vertex_id]],const device uchar* bytes [[buffer(0)]],constant SeaU& u [[buffer(1)]]) {
    SeaInput v=seaInput(bytes,id,u.stride,u);float logicalClipZ;SeaO o=seaBase(v,u,logicalClipZ);seaColors(o,v,u);
    float3 logicalPosition=o.position.xyz;
    logicalPosition.z=logicalClipZ;
    float3 projected=logicalPosition/o.position.w*u.vc[0].z;
    projected.y*=u.vc[1].y;projected.xy+=u.vc[0].z+u.vc[0].w;
    o.t3=float4(projected,o.position.w);projected.xy+=v.n.xz;o.t1=float4(projected,o.position.w);o.t2=o.t0;return o;
}
float4 seaBump(float3 uv,constant SeaU& u,texture2d<float> flat,texture3d<float> volume,sampler s) {
    if(u.bumpIsVolume)return volume.sample(s,uv);
    return flat.sample(s,uv.xy);
}
// The CPU field owns displacement and coarse slopes. Advect only fine texture
// detail here, using its bounded current, not a second water-height evaluator.
)MSL"+SeaWhirlpoolMetalFlow+seaLatticeMSL+R"MSL(
float2 seaWhirlpoolUV(SeaO o,constant SeaU& u,float2 uv) {
    if(u.vc[245].w<=0.f)return uv;
    float2 delta=o.worldXZ-u.vc[245].xy;
    float radius=max(u.vc[245].z,1.f),r=length(delta),q=r/radius;
    if(q>=1.f)return uv;
    if(r<=.0001f)return uv;
    float3 flow=seaWhirlpoolFlow(r,radius,u.vc[245].w);
    // Inverse local-flow transport for fine detail; the shared profile owns
    // direction/speed and its stable rim, while the CPU owns all displacement.
    float age=u.vc[246].x,angle=-flow.y*age/r,c=cos(angle),s=sin(angle);
    float backRadius=clamp(r-flow.x*age,.0001f,radius);
    float2 transported=float2(c*delta.x-s*delta.y,s*delta.x+c*delta.y)*(backRadius/r);
    return uv+(transported-delta)*.07f;
}
float3 seaReflected(SeaO o,float3 sampled) {
    float3 bump=sampled*2.f-1.f;
    float3 n=float3(dot(o.t1.xyz,bump),dot(o.t2.xyz,bump),dot(o.t3.xyz,bump));
    float3 eye=float3(o.t1.w,o.t2.w,o.t3.w);
    // texm3x3vspec: reflection of interpolated eye vector in bump normal.
    return 2.f*dot(n,eye)/max(dot(n,n),1.e-20f)*n-eye;
}
float4 seaFog(float4 color,SeaO o,constant SeaU& u) {
    color=saturate(color);if(u.fogEnabled)color.rgb=mix(o.fogColor,color.rgb,saturate(o.fog));return color;
}
// The luminous patch belongs only to water actually drawn: no floating fan,
// captured duplicate, additional depth result, or change to ship occlusion.
float4 seaWaterHalo(float4 base,SeaO o,constant SeaU& u,float localTrans=1.f) {
    if(u.stride<60u||u.vc[233].w!=1.f||u.vc[233].z<=0.f)return base;
    float2 delta=-o.viewToEye.xz-u.vc[233].xy;
    float2 local=float2(dot(delta,u.vc[234].xy),dot(delta,u.vc[234].zw));
    float2 span=fwidth(local);
    float r2=dot(local,local);
    if(r2>=1.f||r2<=.32f*.32f)return base;
    float radius=sqrt(r2),pixel=max(span.x,span.y);
    float ring=smoothstep(.32f,.56f,radius)*(1.f-smoothstep(.78f,1.f,radius));
    ring*=u.vc[233].z*(1.f-smoothstep(.16f,.55f,pixel))*localTrans;
    if(u.fogEnabled)ring*=saturate(o.fog);
    base.rgb=saturate(base.rgb+float3(206.f/255.f,128.f/255.f,1.f)*ring);
    return base;
}
struct SeaAimOutput {float4 color [[color(0)]];float depth [[color(1)]];uint2 identity [[color(2)]];};
SeaAimOutput seaAimOutput(float4 color,SeaO o,uint2 identity) {return {color,o.position.z,identity};}
// Auxiliary receiver stamping must not shade water a second time.
fragment SeaAimOutput sea_identity_fs(SeaO o [[stage_in]],constant uint2& identity [[buffer(7)]]) {
    return seaAimOutput(float4(0),o,identity);
}
float4 sea2Color(SeaO o,constant SeaU& u,array<texture2d<float>,8> t,texture3d<float> bump,texturecube<float> reflection,array<sampler,8> s) {
    float3 ray=seaReflected(o,seaBump(o.t0.xyz,u,t[0],bump,s[0]).rgb);
    float3 sky=reflection.sample(s[3],ray).rgb;
    return seaWaterHalo(seaFog(float4(o.diffuse.rgb*sky+o.specular.rgb,o.diffuse.a),o,u),o,u);
}
fragment float4 sea2_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]]) {
    return sea2Color(o,u,t,bump,reflection,s);
}
fragment SeaAimOutput sea2_fs_aim(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],constant uint2& identity [[buffer(7)]]) {
    return seaAimOutput(sea2Color(o,u,t,bump,reflection,s),o,identity);
}
fragment float4 seasun_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]]) {
    float3 ray=seaReflected(o,seaBump(o.t0.xyz,u,t[0],bump,s[0]).rgb);
    return seaFog(reflection.sample(s[3],ray),o,u);
}
float4 seaTsunamiFoam(SeaO o,constant SeaU& u,texture2d<float> texture,sampler state) {
    // Adapt Crest's world-space black-point foam coverage; reuse the existing
    // derivative-safe sampler to break periodic cells without another asset.
    // This is a material mask over native geometry, never a wave evaluator.
    // Feature size follows native physical amplitude continuously, with no
    // second grade/severity table in the renderer.
    float foamScale=max(u.vc[240].w*(18.f/28.f),1.f);
    float2 uv=o.worldXZ/foamScale+float2(.021f,-.013f)*u.vc[240].z;
    // The four-tap blend leaves a regular contrast lattice even with random
    // image transforms. Bend its coordinates continuously with the authored
    // foam image; preserve density and explicit derivatives in the sampler.
    float2 domain=float2(texture.sample(state,uv*.117f+float2(.371f,.619f)).r,
                         texture.sample(state,uv*.193f+float2(.733f,.127f)).r)-.5f;
    uv+=domain*1.15f;
    // A smooth, crossed warp disrupts the sampler's regular cell grid without
    // another texture lookup or a discontinuous change as the wave moves.
    uv+=float2(sin(uv.y*.43f+sin(uv.x*.17f)),sin(uv.x*.37f+sin(uv.y*.19f)))*.8f;
    float4 pattern=antiTilingSampleNatural(texture,state,uv,0x5453554eu);
    // Native severity modulates the material continuously; it is not inferred
    // from damage or split into renderer-owned grades.
    float severity=saturate(u.vc[243].x);
    float density=min(saturate(o.eventMaterial.y)*mix(.72f,1.f,severity),.9f);
    float feather=max(.09f,fwidth(pattern.r)*1.25f);
    float coverage=smoothstep(1.f-density,1.f-density+feather,pattern.r);
    float3 tint=u.weatherFoam.w>0?u.weatherFoam.rgb:float3(1);
    float3 normal=seaNormalize(o.surfaceNormal);
    float illumination=.72f+.28f*saturate(normal.y);
    return seaFog(float4(tint*illumination,coverage),o,u);
}
float4 seaEventFoam(float4 authored,SeaO o,constant SeaU& u,texture2d<float> texture,sampler state) {
    float4 result=authored;
    if(u.vc[240].y>0.f)
        result=mix(result,seaTsunamiFoam(o,u,texture,state),smoothstep(0.f,.05f,o.eventMaterial.x));
    if(u.vc[245].w<=0.f)return result;
    float2 delta=o.worldXZ-u.vc[245].xy;
    float q=length(delta)/max(u.vc[245].z,1.f);
    // Evaluate texture derivatives coherently; blend is compact at the edge.
    float2 uv=seaWhirlpoolUV(o,u,o.worldXZ/5.5f);
    float4 pattern=antiTilingSampleNatural(texture,state,uv,0x56525458u);
    float density=min(o.eventMaterial.y,.86f);
    float feather=max(.1f,fwidth(pattern.r)*1.3f);
    float coverage=smoothstep(1.f-density,1.f-density+feather,pattern.r);
    float3 tint=u.weatherFoam.w>0?u.weatherFoam.rgb:float3(1);
    float3 n=seaNormalize(o.surfaceNormal);
    float4 vortex=seaFog(float4(tint*(.67f+.33f*saturate(n.y)),coverage),o,u);
    return mix(result,vortex,u.vc[245].w*(1.f-smoothstep(.86f,1.f,q)));
}
float4 seaNuclearFoam(float4 base,SeaO o,constant SeaU& u,texture2d<float> texture,sampler state) {
    // Nuclear foam is a separate additive contribution; ordinary event masks
    // and their material path stay independent when the events overlap.
    float2 uv=o.worldXZ/38.f;
    float2 bend=float2(texture.sample(state,uv*.13f+float2(.31f,.67f)).r,
                       texture.sample(state,uv*.19f+float2(.73f,.21f)).r)-.5f;
    float pattern=antiTilingSampleNatural(texture,state,uv+bend,0x4e55434cu).r;
    float coverage=o.nuclearMaterial.y*.65f*smoothstep(.3f,.75f,pattern);
    if (coverage<=0.f) return base;
    float3 tint=u.weatherFoam.w>0?u.weatherFoam.rgb:float3(1);
    float4 nuclear=seaFog(float4(tint*(.72f+.28f*saturate(seaNormalize(o.surfaceNormal).y)),coverage),o,u);
    float alpha=base.a+nuclear.a;
    return float4((base.rgb*base.a+nuclear.rgb*nuclear.a)/max(alpha,1.e-6f),min(alpha,1.f));
}
float4 seaCombinedFoam(float4 authored,SeaO o,constant SeaU& u,texture2d<float> texture,sampler state) {
    bool ordinaryEvent=u.vc[240].y>0.f||u.vc[245].w>0.f;
    if(u.vc[243].z>0.f&&u.stride>=48u&&!ordinaryEvent&&u.vc[243].w<=0.f) authored.a=0.f;
    float4 result=ordinaryEvent?seaEventFoam(authored,o,u,texture,state):authored;
    return u.vc[243].z>0.f&&u.stride>=48u?seaNuclearFoam(result,o,u,texture,state):result;
}
// Apply the weather's height threshold after interpolation. The existing
// foam texture gently breaks the boundary without a screen-space noise mask.
float seaOrdinaryFoamAlpha(SeaO o,constant SeaU& u,float pattern,texture3d<float> heights,bool breakingCrests=false) {
    if(u.vc[3].y<=0.f)return 0.f;
    float coverage=o.t3.z;
    if(u.bumpIsVolume&&u.vc[225].z==1.f&&u.stride>=60u) {
        constexpr sampler heightSampler(coord::normalized,address::repeat,filter::linear);
        float2 dimensions=float2(heights.get_width(),heights.get_height());
        float2 center=.5f/dimensions;
        float phaseCenter=.5f/float(heights.get_depth());
        float2 layer1=o.t4.xy,layer2=layer1;
        if(u.vc[236].w>.5f) {
            float2 w=u.vc[236].xy;
            layer1=float2(dot(o.t4.xy,float2(w.y,-w.x)),dot(o.t4.xy,w));
            layer2=layer1*.79863551f+float2(-layer1.y,layer1.x)*.60181502f;
        }
        float height=0.f;
        uint count=uint(clamp(u.vc[225].x,0.f,7.f));
        for(uint i=0;i<count;++i) {
            float4 p=u.vc[226+i];
            float2 uv1=seaLattice((layer1+u.vc[224].xy)*p.x,p.x)/dimensions+center;
            float2 uv2=seaLattice((layer2+u.vc[224].zw)*p.y,p.y)/dimensions+center;
            if(p.z!=0.f)height+=p.z*heights.sample(heightSampler,float3(uv1,u.vc[2].y+phaseCenter),level(0.f)).a;
            if(p.w!=0.f)height+=p.w*heights.sample(heightSampler,float3(uv2,u.vc[2].z+phaseCenter),level(0.f)).a;
        }
        coverage=((height*saturate(o.t4.w)+o.t4.z)-u.vc[3].x)*u.vc[3].y;
        if(breakingCrests&&o.t3.w>.001f) {
            // Break only high ridges of *ordinary* swells; amplitude is the
            // actual permitted sea state (not unclamped offshore storm wind).
            float rough=smoothstep(2.f,10.f,o.t3.w);
            // The procedural peak used to reach .83 at only .64 of a storm
            // swell, masking the authored threshold/gain (especially at
            // night). Supplement only the upper ridge and let the actual
            // weather's gain govern how much white coverage it can add.
            float peak=smoothstep(mix(.68f,.66f,rough),mix(.78f,.84f,rough),height/o.t3.w);
            float crestDistFade=1.f-smoothstep(180.f,650.f,length(o.viewToEye));
            float gain=mix(1.f,.42f+.58f*smoothstep(.02f,.10f,u.vc[3].y),rough)*crestDistFade;
            coverage=max(coverage,peak*(.35f+.65f*pattern)*(.40f+.22f*rough)*gain*smoothstep(2.2f,6.5f,o.t3.w));
        }
    }
    float width=clamp(fwidth(coverage),.015f,.08f);
    coverage+=(pattern-.5f)*width;
    float alpha=max(coverage,0.f)*smoothstep(-width,width,coverage);
    // The CPU disables ordinary waves beyond its distance limit per vertex.
    // Fade the ordinary material across those same boundary triangles; event
    // foam is composed separately and must not inherit this fade.
    if(u.bumpIsVolume&&u.vc[225].z==1.f&&u.stride>=60u)
        alpha*=smoothstep(0.f,1.f,saturate(o.t4.w));
    return alpha;
}
// Preserve the original near/grazing texture. At distance, reuse the shared
// anti-tiling taps and their explicit gradients to break the authored stripes.
float seaFoamAntitileBlend(SeaO o) {
    float distance=length(o.viewToEye);
    float overhead=abs(o.viewToEye.y)/max(distance,.001f);
    return smoothstep(90.f,220.f,distance)*smoothstep(.25f,.6f,overhead);
}
float4 seaOrdinaryFoamTexture(texture2d<float> texture,sampler state,float2 uv,float blend) {
    // Break the repeating texture lattice continuously without another sample.
    // Derivatives below include the warp, preserving mip selection.
    uv+=.32f*sin(uv.yx*.37f);
    float2 dx=dfdx(uv),dy=dfdy(uv);
    if(blend<=0.f)return texture.sample(state,uv,gradient2d(dx,dy));
    float2 centered=uv-.5f;
    int2 cell=int2(floor(centered));
    float2 w=smoothstep(0.f,1.f,fract(centered));
    constexpr uint seed=0x464f414du;
    float4 lower=mix(antiTilingSampleTap(texture,state,uv,dx,dy,antiTilingHash(cell,seed)),
                     antiTilingSampleTap(texture,state,uv,dx,dy,antiTilingHash(cell+int2(1,0),seed)),w.x);
    float4 upper=mix(antiTilingSampleTap(texture,state,uv,dx,dy,antiTilingHash(cell+int2(0,1),seed)),
                     antiTilingSampleTap(texture,state,uv,dx,dy,antiTilingHash(cell+int2(1,1),seed)),w.x);
    float4 natural=mix(lower,upper,w.y);
    if(blend>=1.f)return natural;
    return mix(texture.sample(state,uv,gradient2d(dx,dy)),natural,blend);
}
fragment float4 seafoam_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> s [[sampler(0)]],texture3d<float> heights [[texture(8)]]) {
    // Original ps_1_4 computes a perturbed normal in r5 but never consumes it.
    // Phase two samples the foam texture using unperturbed r3.xy, alpha=r3.z.
    // Uniform admission keeps derivative evaluation coherent across quads.
    float4 foam=seaOrdinaryFoamTexture(t[0],s[0],o.t3.xy,seaFoamAntitileBlend(o));
    float alpha=seaOrdinaryFoamAlpha(o,u,foam.r,heights);
    if(u.vc[240].x>.5f&&(u.vc[240].y>0.f||u.vc[245].w>0.f||u.vc[243].z>0.f)&&u.stride>=40u) {
        float4 authored=seaFog(float4(foam.rgb,alpha),o,u);
        return seaCombinedFoam(authored,o,u,t[0],s[0]);
    }
    return seaFog(float4(foam.rgb,alpha),o,u);
}
uint modernSeaProfileCount(constant SeaU& u) {
    return u.vc[247].w==1.f?uint(clamp(u.vc[247].x,0.f,7.f)):0u;
}
float2 modernSeaProfileSubstrate(SeaO o,constant SeaU& u) {
    // The interpolated position is already on the displaced surface. Using
    // slope as a further UV offset pulls the texture along with each crest.
    return o.worldXZ;
}
bool seaUnderSurface(SeaO o,constant SeaU&u) {
    // Only use underwater optics when the camera itself is submerged (cameraMedium==1).
    // Never classify tall above-water wave walls (e.g. tsunami crests above camera.y)
    // as underwater; cameraMedium==2 preserves the legacy viewToEye.y<0 path for isolated fixtures.
    return u.cameraMedium==1u||(u.cameraMedium==2u&&o.viewToEye.y<0.f);
}
float4 seaFoamModernColor(SeaO o,constant SeaU& u,array<texture2d<float>,8> t,array<sampler,8> s,texture3d<float> heights) {
    const uint profiles=modernSeaProfileCount(u);
    float4 foam=float4(0);
    float antitileBlend=seaFoamAntitileBlend(o);
    if(profiles) {
        float2 substrate=modernSeaProfileSubstrate(o,u);
        const float waveRange=o.t3.w; // seafoam_vs packs the range here, not in t4.x
        if(waveRange>.001f) {
            // Bend the existing two reads across large, nonparallel wave
            // packets rather than laying identical normal tiles in rows.
            const float2 p=o.worldXZ;
            const float bend=mix(.42f,1.18f,smoothstep(.45f,7.5f,waveRange));
            substrate+=bend*float2(sin(dot(p,float2(.053f,.091f))),
                                   sin(dot(p,float2(.083f,-.047f))+2.06f));
        }
        for(uint i=0;i<profiles;++i) {
            float4 profile=u.vc[248+i];
            foam+=seaOrdinaryFoamTexture(t[0],s[0],substrate*(profile.x*profile.z),antitileBlend)*profile.y;
        }
    } else foam=seaOrdinaryFoamTexture(t[0],s[0],o.t3.xy,antitileBlend);
    float3 tint=u.weatherFoam.w>0?u.weatherFoam.rgb:float3(1);
    bool broken=u.bumpIsVolume&&u.vc[225].z==1.f&&u.stride>=60u;
    float alpha=seaOrdinaryFoamAlpha(o,u,foam.r,heights,broken);
    float3 pigment=foam.rgb;
    if(broken) {
        // Crest's black-point approach: image luminance controls the area of
        // aerated cells instead of tinting the whole ridge grey. Differentiated
        // threshold keeps subpixel cells stable; widen feather when viewed from altitude.
        float amount=saturate(alpha),edge=mix(.82f,.19f,amount);
        float footprint=max(length(dfdx(o.worldXZ)),length(dfdy(o.worldXZ)));
        float feather=max(.09f,max(fwidth(foam.r),smoothstep(.20f,1.60f,footprint)*.35f));
        float cells=smoothstep(edge-feather,edge+feather,foam.r);
        alpha=amount*(.13f+.87f*cells);
        pigment=mix(float3(.70f),float3(1.f),saturate(foam.r));
    }
    float4 ordinary=seaUnderSurface(o,u)?saturate(float4(pigment*tint,alpha*(u.fogEnabled?saturate(o.fog):1.f))):seaFog(float4(pigment*tint,alpha),o,u);
    if(u.vc[240].x>.5f&&(u.vc[240].y>0.f||u.vc[245].w>0.f||u.vc[243].z>0.f)&&u.stride>=40u)
        return seaCombinedFoam(ordinary,o,u,t[0],s[0]);
    return ordinary;
}
fragment float4 seafoam_modern_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> s [[sampler(0)]],texture3d<float> heights [[texture(8)]]) {
    if(u.stride>=60u&&u.vc[240].x>.5f&&u.vc[240].y<=0.f&&u.vc[245].w<=0.f&&u.vc[243].z<=0.f)discard_fragment();
    return seaFoamModernColor(o,u,t,s,heights);
}
float2 seaBumpOffset(float2 delta,float4 matrix) {return float2(dot(delta,matrix.xz),dot(delta,matrix.yw));}
float4 sea3Color(SeaO o,constant SeaU& u,array<texture2d<float>,8> t,texture3d<float> bump,array<sampler,8> s) {
    // texbem uses the sampled channels directly (no _bx2 in the source).
    float2 normal0=seaBump(o.t0.xyz,u,t[0],bump,s[0]).rg;
    float2 normal2=seaBump(o.t2.xyz,u,t[2],bump,s[2]).rg;
    float3 reflected=t[1].sample(s[1],o.t1.xy+seaBumpOffset(normal0,u.bump1)).rgb;
    float3 sun=t[3].sample(s[3],o.t3.xy+seaBumpOffset(normal2,u.bump3)).rgb;
    return seaWaterHalo(seaFog(float4(o.diffuse.rgb*reflected+o.specular.rgb+sun,o.diffuse.a),o,u),o,u);
}
fragment float4 sea3_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],array<sampler,8> s [[sampler(0)]]) {
    return sea3Color(o,u,t,bump,s);
}
fragment SeaAimOutput sea3_fs_aim(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],array<sampler,8> s [[sampler(0)]],constant uint2& identity [[buffer(7)]]) {
    return seaAimOutput(sea3Color(o,u,t,bump,s),o,identity);
}

// Optional modern material. Original entries above remain pixel-fixture compatible.
// Only resources already produced by the game are sampled: animated normal volume,
// geometric wave normals, camera, weather colors, reflection and sun-road targets.
// The scene beneath water already exists in the color target (ships/animals draw
// before sea). Transmission uses the existing ONE/SRCALPHA blend contract.
// No depth texture exists: attenuation below is angular, not a depth estimate.
// Wind-scale patches stay in world space across camera moves. In calm
// water the low part has true glassy gaps, not just quieter frog-skin detail.
struct SeaFootprint {float aniso;float maxAxis;};
SeaFootprint modernSeaFootprint(float2 worldXZ) {
    float fx=length(dfdx(worldXZ)),fz=length(dfdy(worldXZ));
    float mn=min(fx,fz),mx=max(fx,fz);
    return {sqrt(mn*clamp(mx,mn,mn*4.5f)),mx};
}
// Clamp derivative spikes at steep wave-crest silhouettes against screen-space
// pixel size in metres so a silhouette quad never erases surface ripples.
SeaFootprint modernSeaFootprint(SeaO o,constant SeaU& u) {
    float fx=length(dfdx(o.worldXZ)),fz=length(dfdy(o.worldXZ));
    if(u.viewport.y>1.f) {
        float px=max(length(o.viewToEye)/u.viewport.y,.001f);
        fx=clamp(fx,.85f*px,6.f*px);
        fz=clamp(fz,.85f*px,6.f*px);
    }
    float mn=min(fx,fz),mx=max(fx,fz);
    return {sqrt(mn*clamp(mx,mn,mn*4.5f)),mx};
}
float2 seaNoiseHash22(int2 p) {
    uint2 q=uint2(p)*uint2(1597334677u,3812015801u);
    q=(q^q.yx)*uint2(1597334677u,3812015801u);
    q^=q>>15u;
    return float2(q&0x00ffffffu)*(1.f/16777216.f)*2.f-1.f;
}
// C2 quintic gradient noise returning (value in ~[-1,1], d/dx, d/dz).
float3 seaGradNoiseD(float2 p) {
    float2 i=floor(p),f=p-i;
    int2 ip=int2(i);
    float2 u=f*f*f*(f*(f*6.f-15.f)+10.f);
    float2 du=30.f*f*f*(f*(f-2.f)+1.f);
    float2 ga=seaNoiseHash22(ip),gb=seaNoiseHash22(ip+int2(1,0));
    float2 gc=seaNoiseHash22(ip+int2(0,1)),gd=seaNoiseHash22(ip+int2(1,1));
    float va=dot(ga,f),vb=dot(gb,f-float2(1.f,0.f));
    float vc=dot(gc,f-float2(0.f,1.f)),vd=dot(gd,f-float2(1.f,1.f));
    float k0=va,k1=vb-va,k2=vc-va,k3=va-vb-vc+vd;
    float val=k0+k1*u.x+k2*u.y+k3*u.x*u.y;
    float2 grad=ga+(gb-ga)*u.x+(gc-ga)*u.y+(ga-gb-gc+gd)*(u.x*u.y)
               +du*float2(k1+k3*u.y,k2+k3*u.x);
    return float3(val*1.4f,grad*1.4f);
}
float2 modernSeaWindDir(constant SeaU& u) {
    if(u.vc[236].w>.5f&&dot(u.vc[236].xy,u.vc[236].xy)>1.e-6f)return normalize(u.vc[236].xy);
    return dot(u.vc[224].xy,u.vc[224].xy)>1.e-6f?normalize(u.vc[224].xy):float2(.82f,.57f);
}
float2 seaWindPosition(float2 world,float2 wind,constant SeaU& u) {
    float2 p=float2(dot(world,wind),dot(world,float2(-wind.y,wind.x)));
    return u.vc[223].w==1.f?p+u.vc[223].xy:p;
}
float modernSeaRippleEnvelope(SeaO o,constant SeaU& u,SeaFootprint fp) {
    // Native amplitude can legitimately be zero. Only an absent vertex ABI
    // uses the uniformly rippled compatibility material.
    if(!seaHasOrdinaryWaveFields(u))return 1.f;
    // Two-octave wind-aligned cat's-paw gusts: real calm slicks at low sea state
    // while retaining full coverage and drift speed across higher wind states.
    const float2 pw=seaWindPosition(o.worldXZ,modernSeaWindDir(u),u);
    const float t=u.seaOpticsParams.x;
    const float2 gustP0=float2(pw.x*.009f-t*.014f,pw.y*.024f);
    const float2 gustP1=float2(pw.x*.025f-t*.022f,pw.y*.058f)+float2(5.3f,-2.9f);
    const float gRaw=seaGradNoiseD(gustP0).x*.68f+seaGradNoiseD(gustP1).x*.32f;
    const float gust=smoothstep(-.38f,.42f,gRaw);
    const float wind=saturate(u.seaOpticsParams.y);
    const float storm=saturate(u.seaOpticsParams.z);
    // Keep calm mirror slicks only at genuinely light winds; windy/stormy seas
    // stay rippled across the whole surface instead of flattening into glossy puddles.
    const float windFloor=mix(.08f,.64f,smoothstep(.16f,.82f,max(wind,storm)));
    const float base=mix(windFloor,1.f,gust);
    const float resolved=1.f-smoothstep(4.5f,15.5f,fp.aniso);
    return base*resolved;
}
float modernSeaRippleEnvelope(SeaO o,constant SeaU& u) {
    return modernSeaRippleEnvelope(o,u,modernSeaFootprint(o,u));
}
float3 modernSeaNormal(SeaO o,float3 coarse,float3 detail,float envelope) {
    float3 n=seaNormalize(o.surfaceNormal);
    float2 ripples=(coarse.xz*.32f+detail.xz*.075f)*envelope;
    return seaNormalize(float3(n.x+ripples.x,max(n.y,.08f),n.z+ripples.y));
}
// Rain perturbs the existing reflecting surface, rather than adding bright
// painted circles. vc244 is published by SEA from the smoothed rain snapshot
// and its existing wrapped normal-animation phase. No extra pass or history.
float2 seaRainImpactSlope(float2 world,float phase,uint salt,float footprint) {
    const float spacing=1.1f;
    float2 cell=floor(world/spacing),local=world-cell*spacing;
    uint2 key=uint2(int2(cell));
    uint h=key.x*0x8da6b343u^key.y*0xd8163841u^salt;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    float2 center=(float2(float(h&65535u),float(h>>16))/65535.f*.34f+.33f)*spacing;
    float age=fract(phase+float((h>>8)&65535u)/65535.f);
    float2 delta=local-center;
    float radius=length(delta),q=radius-(.026f+.275f*age);
    // Filter a broader expanding meniscus rather than dropping a 1.5 cm
    // ridge before it spans a pixel at normal deck/chase distance.
    const float width=.033f,k=61.f;
    float w2=width*width+.20f*footprint*footprint;
    float envelope=exp(-q*q/w2)*(width*rsqrt(w2));
    float life=smoothstep(0.f,.11f,age)*(1.f-smoothstep(.30f,1.f,age));
    float packet=k*cos(q*k)-2.f*q/w2*sin(q*k);
    float edge=1.f-smoothstep(.305f,.35f,radius);
    return delta/max(radius,.001f)*(.00165f*life*envelope*packet*edge);
}
float3 modernSeaRainNormal(SeaO o,constant SeaU&u,float3 normal,thread float &returnLight) {
    returnLight=0.f;
    // Uniform dry/missing-state rejection preserves the exact previous normal.
    if(u.vc[244].w<.5f||u.vc[244].x<=0.f)return normal;
    float footprint=max(length(dfdx(o.worldXZ)),length(dfdy(o.worldXZ)));
    float strength=saturate(u.vc[244].x)*(1.f-smoothstep(.033f,.115f,footprint));
    strength*=1.f-smoothstep(32.f,90.f,length(o.viewToEye));
    strength*=smoothstep(.05f,.3f,normal.y);
    if(strength<=.0001f)return normal;
    // Two staggered orientations conceal the square admission lattice. Each
    // pixel evaluates two compact packets; distant/subpixel rain costs none.
    float2 slope=seaRainImpactSlope(o.worldXZ,u.vc[244].y,0x5241494eu,footprint);
    float2 rotated=float2(.8f*o.worldXZ.x-.6f*o.worldXZ.y,.6f*o.worldXZ.x+.8f*o.worldXZ.y);
    float2 second=seaRainImpactSlope(rotated,u.vc[244].y+.37f,0x44524f50u,footprint);
    slope+=float2(.8f*second.x+.6f*second.y,-.6f*second.x+.8f*second.y);
    slope=clamp(slope,float2(-.17f),float2(.17f))*strength;
    // The aerated impact lip returns a small fraction of the incident sky.
    // This still reads against a featureless overcast reflection; it isn't
    // an additive white circle or an independent nighttime light source.
    returnLight=.032f*saturate(dot(slope,slope)*95.f);
    return seaNormalize(float3(normal.x-slope.x,normal.y,normal.z-slope.y));
}
void seaRainBody(thread SeaO& o,constant SeaU&u,float returnLight) {
    if(returnLight>0.f&&u.weatherFoam.w>0.f)
        o.waterBody=mix(o.waterBody,pow(saturate(u.weatherFoam.rgb),float3(2.2f)),returnLight);
}
float3 modernSeaLinear(float3 color) {return pow(max(color,float3(0)),float3(2.2f));}
float3 modernSeaDisplay(float3 color) {return pow(max(color,float3(0)),float3(1.f/2.2f));}
float3 weatherBoundedReflection(float3 value,constant SeaU&u) {
    if(u.weatherWater.w<=0)return value;
    // Scale chroma-preservingly instead of channel clipping. This bounds every
    // horizon-facing cube term against the current visible atmosphere.
    float valueY=dot(value,float3(.2126f,.7152f,.0722f));
    float ceiling=u.weatherWater.w;
    return value*min(1.f,ceiling/max(valueY,.0001f));
}
// The native height atlas is positive (mean .46), not signed displacement.
// Colour the water column, not the reflected ship or transmitted seabed.
float3 seaSwellBody(SeaO o,constant SeaU& u,float3 n,float3 eye,float sunVis) {
    const float wave=smoothstep(.5f,5.f,o.t4.x)*o.t4.w;
    if(wave<=0.f||u.weatherFoam.w<=0.f)return o.waterBody;
    const float h=o.t4.y;
    // Broad storm swells are thick even high up the face. Do not turn a
    // fixed height contour into a strip of luminous translucent water.
    const float storm=saturate(u.seaOpticsParams.z);
    const float exposure=mix(smoothstep(.30f,.58f,h),.5f,.46f*storm);
    const float thinRidge=mix(.48f,1.f,smoothstep(.003f,.055f,1.f-n.y));
    const float crest=smoothstep(.44f,.66f,h)*smoothstep(1.3f,4.8f,h*o.t4.x)*thinRidge*(1.f-.68f*storm);
    const float3 light=seaNormalize(dot(u.solarDirectionBlend.xyz,u.solarDirectionBlend.xyz)>.25f
                                   ?u.solarDirectionBlend.xyz:u.pc[31].xyz);
    const float back=saturate(dot(-eye,light));
    const float lee=saturate(.5f-2.f*dot(n.xz,light.xz));
    const float direct=saturate(u.pc[31].w)*sunVis*(1.f-.72f*storm);
    const float3 spectrum=u.solarSpectrum.w>0.f?u.solarSpectrum.rgb:float3(1.f);
    const float3 incident=modernSeaLinear(saturate(u.weatherFoam.rgb));
    // White water gives the incident sky level. Sheltered troughs stay rich
    // oceanic blue while thin sunlit ridges pass vivid Caribbean turquoise.
    float3 deep=o.waterBody*mix(float3(.43f,.53f,.76f),float3(.96f,1.12f,1.08f),exposure);
    float3 fill=float3(.002f,.028f,.064f)*(.22f+.78f*exposure);
    float3 through=float3(.018f,.35f,.29f)*crest*(.14f+direct*spectrum*(.28f+back*back*1.15f)*(.22f+.78f*lee));
    return mix(o.waterBody,deep+incident*(fill+through),wave);
}
// Part of the sky seen by a tilted facet is masked by the next swell.
// Keep the true grazing horizon and resolved reflected geometry intact.
float seaSkyReturn(SeaO o,float3 eye,float3 normal,float fresnel,float geometry) {
    float wave=smoothstep(.5f,6.f,o.t4.x)*o.t4.w;
    float horizon=smoothstep(.025f,.16f,abs(eye.y));
    float blocked=1.f-smoothstep(-.10f,.24f,2.f*dot(normal,eye)*normal.y-eye.y);
    return fresnel*(1.f-wave*horizon*blocked*(1.f-geometry)*.68f);
}
float4 modernSeaMaterial(SeaO o,constant SeaU& u,float3 normal,float3 eye,float3 reflection,float geometry=0.f) {
    float facing=saturate(dot(normal,eye));
    float grazing=1.f-facing,g2=grazing*grazing;
    float fresnel=seaSkyReturn(o,eye,normal,.02037f+.97963f*g2*g2*grazing,geometry);
    float3 body=o.waterBody*(.72f+.28f*saturate(normal.y));
    // A bounded surface transmission lobe: no invented seabed/keel distance.
    // It vanishes at the horizon, preserving the reflecting opaque silhouette.
    float transmission=.45f*facing*facing*(1.f-fresnel);
    return float4(body*(1.f-fresnel)+modernSeaLinear(reflection)*fresnel,transmission);
}
float4 modernSeaComposite(float4 material,SeaO o,constant SeaU& u,float3 additiveSun) {
    // Existing blend is source ONE + destination SRCALPHA. Premultiply the
    // surface contribution by opacity and put TRANSMISSION in source alpha.
    // The authored sun road remains independent of underwater transmission.
    float3 color=modernSeaDisplay(material.rgb)*(1.f-material.a)+additiveSun;
    float4 output=seaFog(float4(color,material.a),o,u);
    if(u.fogEnabled)output.a*=saturate(o.fog);
    return output;
}
// Reconstruct the ACTUAL view-space position from the pre-water depth target.
float3 modernSeaViewPosition(float2 pixel,float depth,constant SeaU&u) {
    float2 screen=(pixel-u.viewport.xy)/u.viewport.zw;
    float4 view=u.inverseProjection*float4(screen.x*2.f-1.f,1.f-screen.y*2.f,depth,1);
    return view.xyz/view.w;
}
float modernSeaFresnel(float cosine) {
    float g=1.f-saturate(cosine),g2=g*g;
    return .02037f+.97963f*g2*g2*g;
}
float modernSeaWaveFresnel(float3 normal,float3 macroNormal,float3 eye,float altitude) {
    float facet=modernSeaFresnel(dot(normal,eye));
    float macroCos=saturate(dot(macroNormal,eye));
    // Only assist true shallow grazing angles near the horizon so mid-range wave
    // facets retain natural Fresnel breakup without collapsing into a plastic mirror.
    float horizonAssist=smoothstep(.16f,.015f,macroCos)*.85f;
    // From a high camera the unresolved slopes span a range of incidence
    // angles. Let their mean approach the water plane rather than turning
    // every tilted, back-facing triangle into a solid patch of mirror.
    const float resolved=max(facet,modernSeaFresnel(macroCos)*horizonAssist);
    const float aerial=smoothstep(24.f,140.f,altitude)*smoothstep(.035f,.32f,eye.y);
    return mix(resolved,modernSeaFresnel(eye.y),aerial*.70f);
}
float3 modernSeaLocalContribution(float3 water,float3 coverage,float4 transport) {
    if(transport.a==1.f&&all(transport.rgb==float3(0)))return water;
    // The snapshot already owns the transmitted scene's atmospheric transport.
    // Transport only the fraction replaced by water, in the shared fog space.
    float3 source=modernSeaDisplay(water/max(coverage,float3(1.e-6f)));
    return modernSeaLinear(source*transport.a+transport.rgb)*coverage;
}
bool seaSceneClearDepth(float depth,constant SeaU&u) {
    return u.sceneReverseZ?depth<=0.f:depth>=1.f;
}
struct SeaUnderwaterOptics {
    bool active;
    float3 refl;
    float3 trans;
    float3 tirColor;
    float3 tRayR;
    float3 tRayG;
    float3 tRayB;
};
SeaUnderwaterOptics evalSeaUnderwaterOptics(SeaO o,constant SeaU&u,float3 normal) {
    SeaUnderwaterOptics out{false,float3(0.f),float3(0.f),float3(0.f),float3(0.f),float3(0.f),float3(0.f)};
    if(!seaUnderSurface(o,u))return out;
    out.active=true;
    float3 eye=seaNormalize(o.viewToEye);
    float3 nFace=-normal;
    float3 I=-eye;
    float3 tirRay=reflect(I,nFace);
    float cosI=saturate(dot(nFace,eye));
    // Smooth angular gate: looking upward through the surface opens Snell's window;
    // looking downward onto a lower wave trough transitions smoothly to internal reflection
    // without a hard binary seam at viewToEye.y == 0.
    float underGate=smoothstep(-.02f,.06f,-eye.y);
    float tirHorizon=1.f-saturate(-tirRay.y);
    float snellRim=smoothstep(.28f,.66f,cosI)*underGate;
    float3 body=o.waterBody*(.75f+.25f*saturate(normal.y));
    // Physically-inspired underwater total internal reflection: deep marine blue when
    // reflecting straight down, luminous sunlit turquoise near horizontal, silvery-cyan
    // Fresnel rim approaching Snell's window, and wave-facet underside scatter sheen.
    float3 deepCol=body*.22f+float3(.002f,.014f,.028f);
    float3 shallowCol=body*.85f+float3(.010f,.068f,.095f);
    float3 tirBase=mix(deepCol,shallowCol,tirHorizon*tirHorizon*(3.f-2.f*tirHorizon));
    float daylight=saturate(u.pc[31].w);
    float3 sunTint=u.solarSpectrum.w>0.f?u.solarSpectrum.rgb:float3(1.f);
    float rimGlow=snellRim*mix(.12f,.32f,daylight);
    float3 tirSheen=float3(.04f,.18f,.24f)*rimGlow;
    const float lightLen2=dot(u.pc[31].xyz,u.pc[31].xyz);
    if(daylight>.02f&&lightLen2>.25f) {
        float3 lightDir=u.pc[31].xyz*rsqrt(lightLen2);
        // Sunlit underwater scatter azimuth below the surface (both eye and scatterDir point downward).
        float3 scatterDir=seaNormalize(float3(lightDir.x,-.38f,lightDir.z));
        float3 halfUnder=seaNormalize(eye+scatterDir);
        float underFacet=pow(saturate(dot(nFace,halfUnder)),42.f);
        float forwardGlow=pow(saturate(dot(tirRay,scatterDir)),6.f);
        tirSheen+=sunTint*float3(.22f,.72f,.88f)*((underFacet*.24f+forwardGlow*.055f)*daylight*(.35f+.65f*tirHorizon));
    }
    out.tirColor=tirBase+tirSheen;
    const float3 etaRGB=float3(1.320f,1.334f,1.352f);
    for(uint c=0u;c<3u;++c) {
        float eta=etaRGB[c];
        float sin2T=eta*eta*max(0.f,1.f-cosI*cosI);
        float k=1.f-sin2T;
        float R=1.f;
        float3 tRay=tirRay;
        if(k>0.f&&underGate>0.f) {
            float cosT=sqrt(k);
            tRay=seaNormalize(eta*I+(eta*cosI-cosT)*nFace);
            if(tRay.y<.002f)tRay=seaNormalize(float3(tRay.x,.002f,tRay.z));
            float rs=(eta*cosI-cosT)/max(eta*cosI+cosT,1.e-5f);
            float rp=(cosI-eta*cosT)/max(cosI+eta*cosT,1.e-5f);
            R=saturate(.5f*(rs*rs+rp*rp));
            float T=(1.f-R)*underGate;
            R=1.f-T;
        }
        out.refl[c]=R;
        out.trans[c]=1.f-R;
        if(c==0u)out.tRayR=tRay;
        else if(c==1u)out.tRayG=tRay;
        else out.tRayB=tRay;
    }
    return out;
}
struct SeaFoamResult {float3 color;float alpha;};
float3 seaFoamHash3(float2 cell) {
    float3 p3=fract(float3(cell.x,cell.y,cell.x)*float3(.1031f,.1030f,.0973f));
    p3+=dot(p3,p3.yzx+33.33f);
    return fract((p3.xxy+p3.yzz)*p3.zyx);
}
// Heitz-style variance-preserving 4-corner stochastic tile blending: random
// per-cell rotation + offset eliminates directional strips in pena.tga and
// removes visible repetition even from a 55 m chase camera.
float seaFoamAntiTile(texture2d<float> tex,sampler smp,float2 uv,float2 dux,float2 duy) {
    float2 cell=floor(uv);
    float2 f=fract(uv);
    float2 w=f*f*(3.f-2.f*f);
    float weights[4]={(1.f-w.x)*(1.f-w.y),w.x*(1.f-w.y),(1.f-w.x)*w.y,w.x*w.y};
    float2 offs[4]={float2(0,0),float2(1,0),float2(0,1),float2(1,1)};
    float sum=0.f,sumW2=0.f;
    for(uint i=0u;i<4u;++i) {
        float3 h=seaFoamHash3(cell+offs[i]);
        float ang=h.z*6.2831853f;
        float ca=cos(ang),sa=sin(ang);
        float2 local=uv-(cell+offs[i]);
        float2 ruv=float2(ca*local.x-sa*local.y,sa*local.x+ca*local.y)+h.xy;
        float2 rdx=float2(ca*dux.x-sa*dux.y,sa*dux.x+ca*dux.y);
        float2 rdy=float2(ca*duy.x-sa*duy.y,sa*duy.x+ca*duy.y);
        float sVal=tex.sample(smp,ruv,gradient2d(rdx,rdy)).r;
        sum+=sVal*weights[i];
        sumW2+=weights[i]*weights[i];
    }
    const float kMean=.36f;
    return saturate(kMean+(sum-kMean)*rsqrt(max(sumW2,.28f)));
}
SeaFoamResult modernSeaEvaluateFoam(SeaO o,constant SeaU& u,float3 macroN,float3 eye,float viewDist,
                                    bool bottom,float thickness,float coastDist,float cell,
                                    float2 foamDx,float2 foamDy,texture2d<float> foamTex,bool allowFoamTex) {
    float surfPot=0.f,contactPot=0.f,crestPot=0.f,wakePot=0.f;
    if(bottom&&u.stride>=60u&&u.vc[225].z==1.f&&u.bumpIsVolume) {
        float vertDepth=thickness*max(eye.y,.02f);
        if(vertDepth<5.5f) {
            float shoreScale=(u.coastSpec.w>.5f)?(1.f-smoothstep(12.f,60.f,coastDist)):1.f;
            if(shoreScale>.001f) {
                float waveEnergy=saturate((o.t4.x-1.2f)/6.5f);
                // Sheltered beaches cap waves below 1 m, where energy is zero. Keep a
                // lapping swash there: its reach breathes along the shore in ~7 m lobes.
                float lap=.5f+.5f*sin(u.seaOpticsParams.x*.85f+5.f*seaGradNoiseD(o.worldXZ*.14f).x);
                float swashEdge=(1.f-smoothstep(.02f,mix(.16f,.34f,lap),vertDepth))*mix(.62f+.20f*lap,.82f,waveEnergy);
                float surfPhase=vertDepth*2.15f-u.seaOpticsParams.x*1.45f;
                float surfBand=pow(saturate(.5f+.5f*sin(surfPhase)),2.2f);
                float shoreReach=(1.f-smoothstep(.20f,mix(1.5f,3.6f,waveEnergy),vertDepth))*mix(.38f,.76f,waveEnergy);
                float crestBoost=.55f+.45f*smoothstep(.30f,.72f,o.t4.y);
                surfPot=max(swashEdge,shoreReach*surfBand*crestBoost)*shoreScale;
            }
        }
        if(o.t4.x>.1f&&eye.y>.015f) {
            float seaEnergy=saturate((o.t4.x-.5f)/6.0f);
            float crestBoost=.58f+.42f*smoothstep(.15f,.82f,o.t4.y);
            float wakeAid=smoothstep(.04f,.55f,o.t4.z);
            float reach=mix(.22f,.54f,seaEnergy)+.14f*wakeAid;
            contactPot=(1.f-smoothstep(.02f,reach,thickness*eye.y))*(.44f+.46f*seaEnergy*crestBoost+.24f*wakeAid);
        }
    }
    const float wind=saturate(u.seaOpticsParams.y);
    const float storm=saturate(u.seaOpticsParams.z);
    // Broad coarse gate so flat water still exits early before noise/texture taps.
    const float waveEnergy=seaHasOrdinaryWaveFields(u)?smoothstep(1.8f,11.5f,o.t4.x):0.f;
    const float coarseCrest=(waveEnergy>.001f)?smoothstep(.34f,.58f,o.t4.y):0.f;
    if(u.stride>=64u&&u.vc[240].x>.5f) {
        wakePot=smoothstep(.03f,.52f,o.t4.z)*.92f;
    }
    float distFade=1.f-smoothstep(780.f,2450.f,viewDist);
    float coarsePotential=max(max(surfPot,contactPot),max(coarseCrest,wakePot))*distFade;
    if(coarsePotential<=.001f)return {float3(0.f),0.f};

    float2 windDir=modernSeaWindDir(u);
    float2 crossDir=float2(-windDir.y,windDir.x);
    float2 pw=seaWindPosition(o.worldXZ+float2(.28f,-.45f)*o.worldPos.y,windDir,u);
    float2 pwDx=float2(dot(foamDx,windDir),dot(foamDx,crossDir));
    float2 pwDy=float2(dot(foamDy,windDir),dot(foamDy,crossDir));
    float t=u.seaOpticsParams.x;

    // Two-scale organic eddy swirl twists foam softly without stretching texels.
    float2 swirlCoordA=float2(pw.x*.058f-t*.024f,pw.y*.078f);
    float3 swA=seaGradNoiseD(swirlCoordA);
    float3 swB=seaGradNoiseD(swirlCoordA*2.41f+float2(4.1f,-2.7f));
    float2 eddy=float2(swA.z,-swA.y)*.55f+float2(swB.z,-swB.y)*.22f;
    float2 pDrift=pw+eddy-float2(t*.38f,0.f);

    // Subtle downwind Langmuir windrow modulation + multi-scale squall packets
    // (incommensurate wavelengths ~31 m and ~89 m prevent overhead patterning).
    float2 streakUV=float2(pw.x*.046f-t*.038f,pw.y*.36f+swA.x*.75f);
    float windrow=smoothstep(.10f,.78f,.5f+.5f*seaGradNoiseD(streakUV).x);

    if(waveEnergy>.001f) {
        // Perturb the crest height with turbulent noise + leeward breaking-face
        // bias so whitecaps tear asymmetrically along ridges instead of forming
        // smooth oval snow-caps around wave domes.
        float steep=smoothstep(.0025f,.048f,1.f-macroN.y);
        float leeFace=smoothstep(-.25f,.28f,dot(macroN.xz,windDir)+.14f*swA.x);
        float raggedH=o.t4.y+swA.x*.062f+swB.x*.036f;
        float threshold=mix(.52f,.45f,waveEnergy)-.042f*steep-.038f*storm;
        float crest=smoothstep(threshold,threshold+.11f,raggedH);
        float2 pktA=float2(pw.x*.031f-t*.085f,pw.y*.064f)+float2(swA.x,-swB.x)*.38f;
        float2 pktB=float2(pw.x*.0113f-t*.031f,pw.y*.021f)+float2(-5.3f,7.1f);
        float breaking=smoothstep(-.26f,.34f,seaGradNoiseD(pktA).x*.66f+seaGradNoiseD(pktB).x*.34f);
        crestPot=crest*mix(.38f,1.f,steep)*mix(.66f,1.15f,leeFace)
                  *smoothstep(1.8f,4.5f,o.t4.x)*mix(.70f,1.02f,waveEnergy)
                  *mix(.95f,1.15f,storm)*mix(.34f,1.10f,breaking)*mix(.76f,1.20f,windrow);
        // Delicate broken wind-driven foam streaks (Langmuir spume) in gales/storms
        float spumeGate=smoothstep(.52f,.92f,max(wind,storm*.95f))*smoothstep(3.8f,10.0f,o.t4.x);
        if(spumeGate>.001f) {
            float2 spUV=float2(pw.x*.036f-t*.042f,pw.y*.30f+swA.x*.95f);
            float2 spUV2=float2(pw.x*.017f-t*.018f,pw.y*.14f-swB.x*.75f)+float2(7.3f,-4.1f);
            float ribbon=smoothstep(.42f,.82f,.5f+.5f*seaGradNoiseD(spUV).x)
                        *smoothstep(.20f,.72f,.5f+.5f*seaGradNoiseD(spUV2).x);
            float upperSwell=smoothstep(.32f,.56f,raggedH);
            crestPot=max(crestPot,spumeGate*ribbon*upperSwell*mix(.34f,.56f,storm));
        }
        crestPot=min(crestPot,.86f);
    }
    float effPotential=max(max(surfPot,contactPot),crestPot)*distFade;
    if(max(effPotential,wakePot*distFade)<=.001f)return {float3(0.f),0.f};

    float fbmFroth,microDetail;
    if(allowFoamTex) {
        constexpr sampler foamSmp(coord::normalized,address::repeat,filter::linear,mip_filter::linear,max_anisotropy(8));
        // Isotropic physical bubble scale (~3.7 m stochastic random-rotated cells
        // + ~1.4 m crisp fine bubble tap): zero stretched-texture smear!
        const float kMacroScale=.27f;
        float foamMacro=seaFoamAntiTile(foamTex,foamSmp,pDrift*kMacroScale,pwDx*kMacroScale,pwDy*kMacroScale);
        const float c38=.7880f,s38=.6157f;
        const float kFineScale=.70f;
        float2 pFineRaw=pDrift*kFineScale+float2(swB.x*.35f,-swA.x*.30f);
        float2 fineUV=float2(c38*pFineRaw.x-s38*pFineRaw.y,s38*pFineRaw.x+c38*pFineRaw.y);
        float2 fDx=float2(c38*pwDx.x-s38*pwDx.y,s38*pwDx.x+c38*pwDx.y)*kFineScale;
        float2 fDy=float2(c38*pwDy.x-s38*pwDy.y,s38*pwDy.x+c38*pwDy.y)*kFineScale;
        float foamMicro=foamTex.sample(foamSmp,fineUV,gradient2d(fDx,fDy)).r;
        // Thin procedural cellular spiderweb keeps foam lacy right up to the hull
        float2 webUV=pDrift*1.85f+float2(foamMacro,-foamMicro)*.55f;
        float web=1.f-abs(seaGradNoiseD(webUV).x);
        float lace=smoothstep(.46f,.90f,web*web);
        microDetail=foamMicro;
        fbmFroth=saturate(foamMacro*.52f+foamMicro*.32f+lace*.16f);
    } else {
        float2 fuv=float2(pw.x*.34f-t*.05f,pw.y*.78f+t*.02f);
        float f0=saturate(.5f+.5f*seaGradNoiseD(fuv).x);
        float2 fuv1=float2(fuv.x*2.45f+f0*.95f,fuv.y*2.65f-f0*.75f)+float2(3.7f,-2.3f);
        float f1=saturate(.5f+.5f*seaGradNoiseD(fuv1).x);
        float2 fuv2=float2(pw.x*1.45f-t*.12f,pw.y*2.85f)+float2(f1,-f0)*1.1f;
        float web=1.f-abs(seaGradNoiseD(fuv2).x);
        float lace=smoothstep(.42f,.88f,web*web);
        microDetail=f1;
        fbmFroth=saturate(f0*.36f+f1*.34f+lace*.30f);
    }

    float footprint=max(length(foamDx),length(foamDy));
    float pattern=mix(fbmFroth,cell,allowFoamTex?.08f:.28f);
    float feather=clamp(.052f+footprint*.14f,.052f,.32f);
    // Keep crest threshold floor >= .36 so pena.tga's dark seawater pockets
    // always cut clean lacy holes through breaking ridges (never snow-caps).
    float shoreOrContact=max(surfPot,contactPot)*distFade;
    float edgeFloor=mix(.36f,.24f,smoothstep(.08f,.40f,shoreOrContact));
    float edge=mix(.66f,edgeFloor,saturate(effPotential));
    float lacy=smoothstep(edge-feather,edge+feather,pattern);
    float coreBubble=smoothstep(edge+.07f,edge+.24f,pattern);
    float foamAlpha=saturate(effPotential*(lacy*.72f+coreBubble*.50f));
    // Subpixel breakers retain partial coverage so distant ridges don't pop out.
    float unresolved=smoothstep(.45f,2.8f,footprint);
    float breaker=smoothstep(0.f,.12f,crestPot-max(surfPot,contactPot));
    foamAlpha=mix(foamAlpha,effPotential*effPotential*.26f,unresolved*breaker);
    if(wakePot>0.f) {
        float wakeStrength=wakePot*distFade;
        float wakeEdge=mix(.64f,.24f,saturate(wakeStrength));
        float wakeFeather=clamp(.055f+footprint*.14f,.055f,.30f);
        float wakeLace=smoothstep(wakeEdge-wakeFeather,wakeEdge+wakeFeather,fbmFroth);
        float wakeCore=smoothstep(wakeEdge+.10f,wakeEdge+.28f,fbmFroth);
        float wakeBase=wakeStrength*mix(.10f,.22f,smoothstep(.2f,1.2f,footprint));
        foamAlpha=max(foamAlpha,saturate(max(wakeBase,wakeStrength*(wakeLace*.62f+wakeCore*.38f))));
    }

    float3 foamTint=(u.weatherFoam.w>0.f)?modernSeaLinear(saturate(u.weatherFoam.rgb)):float3(.45f);
    float3 specTint=(u.solarSpectrum.w>0.f)?u.solarSpectrum.rgb:float3(1.f);
    float foamLuma=dot(foamTint,float3(.2126f,.7152f,.0722f));
    float dayFactor=smoothstep(.025f,.18f,foamLuma);
    // At night keep open-sea crest fringes tighter so dark storm waves never
    // read as chalky grey patches; preserve hull contact and ship wake readability.
    float crestShare=smoothstep(0.f,.15f,crestPot-max(max(surfPot,contactPot),wakePot));
    foamAlpha*=mix(1.f,mix(.74f,1.f,dayFactor),crestShare);
    float stormDamp=mix(1.f,.76f,storm);
    float skyFill=mix(.36f,.84f,saturate(macroN.y))*stormDamp;
    float sunDot=0.f;
    const float dynLen2=dot(u.solarDirectionBlend.xyz,u.solarDirectionBlend.xyz);
    const float pcLen2=dot(u.pc[31].xyz,u.pc[31].xyz);
    if(dynLen2>.25f)sunDot=saturate(dot(macroN,u.solarDirectionBlend.xyz*rsqrt(dynLen2)));
    else if(pcLen2>.25f)sunDot=saturate(dot(macroN,u.pc[31].xyz*rsqrt(pcLen2)));
    float relief=mix(.84f,1.12f,microDetail);
    float3 crownLit=(foamTint*skyFill+foamTint*specTint*(sunDot*saturate(u.pc[31].w)*.26f))*relief;
    // Thin outer lace fringes carry aerated turquoise subsurface tint in daylight.
    float3 aeratedTint=crownLit*float3(.76f,1.02f,1.04f)+foamTint*float3(.01f,.07f,.065f)*dayFactor*(1.f-.55f*storm);
    float3 foamLit=mix(aeratedTint,crownLit,smoothstep(.08f,.44f,foamAlpha));
    // Swash lies on sunlit sand, which is brighter than the open-water palette:
    // without this lift it reads as a dirty grey line instead of white foam.
    float swash=smoothstep(.05f,.35f,surfPot)*(1.f-saturate(u.seaOpticsParams.z))*dayFactor;
    foamLit=mix(foamLit,foamLit*float3(2.85f,2.60f,2.35f),swash);
    return {foamLit,foamAlpha};
}
float seaSunShadowSample(depth2d<float> depthMap,float4 coord,float texelSize) {
    float3 q=coord.xyz/max(coord.w,.00001f);
    float2 uv=float2(q.x*.5f+.5f,.5f-q.y*.5f);
    if(any(uv<=0.f)||any(uv>=1.f)||q.z<=0.f||q.z>=1.f)return 1.f;
    constexpr sampler comparison(coord::normalized,address::clamp_to_edge,filter::linear,compare_func::less_equal);
    const float2 poisson[5]={float2(0,0),float2(-.75f,-.45f),float2(.72f,-.55f),float2(-.55f,.72f),float2(.65f,.62f)};
    float lit=0.f;
    for(uint i=0;i<5u;++i)lit+=depthMap.sample_compare(comparison,uv+poisson[i]*texelSize*1.5f,q.z-.00035f);
    float edge=smoothstep(0.f,.08f,min(min(uv.x,uv.y),min(1.f-uv.x,1.f-uv.y)));
    return mix(1.f,lit*.2f,edge);
}
float seaSampleSunShadow(SeaO o,constant SeaU& u,depth2d<float> sunNear,depth2d<float> sunFar) {
    if(u.seaShadowSpec.x<.5f)return 1.f;
    float4 nearCoord=u.sunWorld[0]*float4(o.worldPos,1.f);
    float4 farCoord=u.sunWorld[1]*float4(o.worldPos,1.f);
    float farWeight=farSunWeight(nearCoord);
    float lit=1.f;
    if(farWeight<=0.f)lit=seaSunShadowSample(sunNear,nearCoord,u.seaShadowSpec.y);
    else if(farWeight>=1.f)lit=seaSunShadowSample(sunFar,farCoord,u.seaShadowSpec.y);
    else lit=mix(seaSunShadowSample(sunNear,nearCoord,u.seaShadowSpec.y),seaSunShadowSample(sunFar,farCoord,u.seaShadowSpec.y),farWeight);
    return mix(lit,1.f,smoothstep(u.seaShadowSpec.z,u.seaShadowSpec.w,length(o.worldPos.xz-u.sunFocusSplits.xz)));
}
// Reuse the incident rays and spectral transmission computed for the
// sky lookup. The opaque branch needs neither a depth tap nor air fog.
float4 modernUnderDepthComposite(SeaO o,constant SeaU&u,SeaUnderwaterOptics optics,float3 env,float3 sun,
                                texture2d<float> scene,depth2d<float> depth) {
    constexpr sampler depthSampler(coord::normalized,address::clamp_to_edge,filter::nearest);
    constexpr sampler sceneSampler(coord::normalized,address::clamp_to_edge,filter::linear);
    float2 uv=o.position.xy*u.sceneSize.zw;
    float3 eye=o.viewToEye/max(length(o.viewToEye),1.e-10f);
    float3 refractedSky=modernSeaLinear(env)*optics.trans;
    float3 airLight=refractedSky;
    if(any(optics.trans>0.f)) {
        float3 viewDeflR=(u.viewMatrix*float4(optics.tRayR+eye,0.f)).xyz;
        float3 viewDeflG=(u.viewMatrix*float4(optics.tRayG+eye,0.f)).xyz;
        float3 viewDeflB=(u.viewMatrix*float4(optics.tRayB+eye,0.f)).xyz;
        float2 shifts[3]={
            clamp(float2(viewDeflR.x,-viewDeflR.y)*.045f,float2(-.018f),float2(.018f)),
            clamp(float2(viewDeflG.x,-viewDeflG.y)*.045f,float2(-.018f),float2(.018f)),
            clamp(float2(viewDeflB.x,-viewDeflB.y)*.045f,float2(-.018f),float2(.018f))
        };
        // Test scene depth consistently at each refracted uvC (no contradictory unshifted
        // center-pixel gate that tears overhead hulls/cliffs at silhouette edges).
        float3 sceneCol=float3(0.f);
        for(uint c=0u;c<3u;++c) {
            if(optics.trans[c]<=0.f)continue;
            float2 uvC=clamp(uv+shifts[c],float2(.001f),float2(.999f));
            float dC=depth.sample(depthSampler,uvC);
            if(!seaSceneClearDepth(dC,u)) {
                bool behindC=u.sceneReverseZ?dC<=o.position.z:dC>=o.position.z;
                sceneCol[c]=behindC?modernSeaLinear(scene.sample(sceneSampler,uvC,level(0.f)).rgb)[c]:(refractedSky[c]/max(optics.trans[c],1.e-5f));
            } else {
                sceneCol[c]=refractedSky[c]/max(optics.trans[c],1.e-5f);
            }
        }
        airLight=sceneCol*optics.trans;
    }
    float3 newWater=optics.tirColor*optics.refl+airLight+modernSeaLinear(sun);
    return float4(saturate(modernSeaDisplay(newWater)),0);
}
float4 modernSeaDepthComposite(SeaO o,constant SeaU&u,float3 normal,float3 env,float3 sun,
                               texture2d<float> scene,depth2d<float> depth,texture2d<float> coastTex,
                               texture2d<float> foamTex,bool allowFoamTex,
                               float cell,float4 localTransport=float4(0,0,0,1),float sunVis=1.f,float reflectedGeometry=0.f) {
    constexpr sampler depthSampler(coord::normalized,address::clamp_to_edge,filter::nearest);
    constexpr sampler sceneSampler(coord::normalized,address::clamp_to_edge,filter::linear);
    float2 pixel=o.position.xy,uv=pixel*u.sceneSize.zw;
    // Compute foam coordinate derivatives before any branching so mip/footprint stays uniform.
    float2 foamDx=dfdx(o.worldXZ),foamDy=dfdy(o.worldXZ);
    float depth0=depth.sample(depthSampler,uv);
    float viewDist=length(o.viewToEye);
    float3 eye=o.viewToEye/max(viewDist,1.e-10f);
    // True grazing horizon assist keeps distant silhouettes intact while letting
    // wave facets modulate Fresnel naturally on near and mid-range water.
    float3 macroN=seaNormalize(o.surfaceNormal);
    float fresnel=seaSkyReturn(o,eye,normal,modernSeaWaveFresnel(normal,macroN,eye,o.viewToEye.y),reflectedGeometry);
    float3 transmission=float3(0),transmitted=float3(0);
    float3 body=o.waterBody*(.72f+.28f*saturate(normal.y));
    float coastDist=2400.f;
    if(u.coastSpec.w>.5f) {
        float2 coastUV=(o.worldXZ-u.coastSpec.xy)*u.coastSpec.z;
        if(all(coastUV>=0.f)&&all(coastUV<=1.f)) {
            constexpr sampler coastSampler(coord::normalized,address::clamp_to_edge,filter::linear);
            coastDist=coastTex.sample(coastSampler,coastUV,level(0.f)).r;
        }
        float shelf=1.f-smoothstep(8.f,72.f,coastDist);
        if(shelf>.001f) {
            float bodyLuma=dot(body,float3(.2126f,.7152f,.0722f));
            float coastDaylight=smoothstep(.003f,.045f,bodyLuma);
            float3 irr=(u.waterIrradiance.w>0.f)?modernSeaLinear(saturate(u.waterIrradiance.rgb)):max(body*4.f,float3(.02f));
            float3 coastalTint=body*float3(.86f,1.08f,1.04f)+irr*float3(.004f,.022f,.018f)*smoothstep(.008f,.06f,bodyLuma);
            body=mix(body,coastalTint,shelf*.45f*coastDaylight);
        }
    }
    // Sky and MSAA foreground silhouettes have no submerged receiver. Formerly
    // assigned a 10,000-unit path (zero transmission), they need neither two
    // inverse projections nor a scene-colour sample. Preserve real far depths.
    float thickness=0.f;
    bool bottom=!seaSceneClearDepth(depth0,u)&&(u.sceneReverseZ?depth0<=o.position.z:depth0>=o.position.z);
    if(bottom) {
        thickness=length(modernSeaViewPosition(pixel,depth0,u)-modernSeaViewPosition(pixel,o.position.z,u));
        float3 beam=exp(-float3(.58f,.17f,.095f)*thickness);
        transmission=beam*(1.f-fresnel);
        // Keep geometry on its own image ray. A refracted offset can import
        // dry ship/shore pixels across a silhouette a snapshot cannot resolve.
        float3 background=modernSeaLinear(scene.sample(sceneSampler,uv,level(0.f)).rgb);
        // Damp direct sunlit brightness on submerged hulls/seabed as depth increases.
        float underwaterShade=mix(.54f,1.f,exp(-.28f*thickness));
        transmitted=background*transmission*underwaterShade;
        if(u.stride>=60u&&u.vc[225].z==1.f) {
            // Subtle shallow scatter capped tightly to actual shore shelf (never light open-sea keels).
            float bgLuma=dot(background,float3(.213f,.715f,.072f));
            float returned=1.10f*beam.g*(1.f-beam.g)*bgLuma;
            float3 irr=(u.waterIrradiance.w>0.f)?modernSeaLinear(saturate(u.waterIrradiance.rgb)):float3(.35f);
            float shallowLight=smoothstep(.002f,.04f,dot(o.waterBody,float3(.2126f,.7152f,.0722f)));
            float bgMask=mix(.15f,1.f,smoothstep(.02f,.22f,bgLuma));
            float shelfShallow=(u.coastSpec.w>.5f)?(1.f-smoothstep(10.f,60.f,coastDist)):.20f;
            float scatterWeight=mix(.18f,1.f,shelfShallow);
            body+=(returned*float3(.012f,.045f,.038f)+irr*(beam.g*(1.f-beam.g*.75f)*.010f*shallowLight*bgMask))*scatterWeight;
        }
    }
    SeaFoamResult foam=modernSeaEvaluateFoam(o,u,macroN,eye,viewDist,bottom,thickness,coastDist,cell,foamDx,foamDy,foamTex,allowFoamTex);
    foam.color*=mix(.72f,1.f,sunVis);
    float3 waterOnly=modernSeaLinear(env)*fresnel+body*(float3(1.f-fresnel)-transmission);
    float3 newWater=mix(waterOnly,foam.color,foam.alpha)+modernSeaLinear(sun)*(1.f-foam.alpha*.75f);
    float horizonRelax=smoothstep(600.f,2200.f,viewDist)*(1.f-smoothstep(.015f,.095f,abs(eye.y)));
    newWater=newWater/(1.f+newWater*mix(.22f,.03f,horizonRelax));
    transmission*=1.f-foam.alpha;
    transmitted*=1.f-foam.alpha;
    // Opaque scene color already contains its fog. Fog only NEW water energy,
    // weighted by its complement, so transmitted geometry is never fogged twice.
    float fog=u.fogEnabled?saturate(o.fog):1.f;
    // The reflection ceiling bounds the specular lobe, not in-scattered
    // light. At zero transmission the sea must equal the actual horizon.
    float3 fogCol=o.fogColor;
    // Captured land and ships already carry atmospheric extinction along
    // the reflected path. Do not lay a second white veil at their waterline.
    float reflectedShare=reflectedGeometry*fresnel*(1.f-foam.alpha);
    fog=mix(fog,1.f,reflectedShare);
    float3 water=newWater*fog+modernSeaLinear(fogCol)*(1.f-fog)*(1.f-transmission);
    water=modernSeaLocalContribution(water,1.f-transmission,localTransport);
    float3 result=water+transmitted;
    // Entire scene composite is explicit; do not also blend destination again.
    return float4(saturate(modernSeaDisplay(result)),0);
}

// Base water and its additive sun-road share one normal reconstruction.
float2 modernSeaBumpPhases(SeaO o,constant SeaU& u) {
    // Native publishes physical wave phases in the otherwise unused Y/Z lanes.
    // Old fixtures and the preblended 2D fallback retain their original phase.
    float2 phase=(u.bumpIsVolume&&u.vc[2].w==1.f)?u.vc[2].yz:float2(o.t0.z);
    return float2(phase.x,fract(phase.y+.231f));
}
struct SeaBumpSamples {float4 coarse;float4 fine;};
SeaBumpSamples modernSeaBumps(SeaO o,constant SeaU& u,texture2d<float> flat,
                             texture3d<float> bump,sampler sampleState) {
    float2 phase=modernSeaBumpPhases(o,u);
    const bool native=o.t4.x>.001f;
    // Cross the detail wave train against the primary train, rather than
    // doubling the same set of grooves. Undo this rotation on sampled slopes.

    const uint profiles=modernSeaProfileCount(u);
    SeaBumpSamples result{float4(0),float4(0)};
    if(profiles) {
        float2 substrate=modernSeaProfileSubstrate(o,u);
        for(uint i=0;i<profiles;++i) {
            float4 profile=u.vc[248+i];
            float2 uv=seaWhirlpoolUV(o,u,substrate*profile.x);
            result.coarse+=seaBump(float3(uv,phase.x),u,flat,bump,sampleState)*profile.y;
            float2 crossUV=native?float2(.8f*uv.x-.6f*uv.y,.6f*uv.x+.8f*uv.y):uv;
            result.fine+=seaBump(float3(crossUV*2.65f+float2(.137f,.319f),phase.y),u,flat,bump,sampleState)*profile.y;
        }
    } else {
        float2 uv=seaWhirlpoolUV(o,u,o.t0.xy);
        result.coarse=seaBump(float3(uv,phase.x),u,flat,bump,sampleState);
        float2 crossUV=native?float2(.8f*uv.x-.6f*uv.y,.6f*uv.x+.8f*uv.y):uv;
        result.fine=seaBump(float3(crossUV*2.65f+float2(.137f,.319f),phase.y),u,flat,bump,sampleState);
    }
    return result;
}
// Height-gradient superposition (GPU Gems, ch. 1). Retain world-space animated
// waves and the asset's two actual texture fetches. Cube volumes encode raw
// unit slopes; planar volumes are already amplified 100x by BuildVolumeTexture.
// Never apply the raw-cube gain to the planar path.
float2 seaDetailToWorld(float2 slope){return float2(.8f*slope.x+.6f*slope.y,-.6f*slope.x+.8f*slope.y);}
// A crossed short gravity-wave patch on the actual surface, not a tint or a
// screen overlay. Bending the primary train with a crossing train produces
// compressed crest facets and wider troughs as the sun/camera move. Work in
// world space after the native origin rebase and use its periodic wave clocks.
float2 modernSeaShortSlope(SeaO o,constant SeaU& u,texture3d<float> bump,sampler sampleState,float envelope,SeaFootprint fp,bool planar=false) {
    if(o.t4.x<=.001f||!u.bumpIsVolume||u.vc[2].w!=1.f)return float2(0.f);
    // Anchor fine short slopes strictly to world coordinates (zero surfaceNormal.xz
    // displacement) so passing swells never whip ripples across tiles. Compute
    // explicit quad derivatives uniformly before the fade early-out.
    // Weather transitions can retire the first atlas slot at any moment.
    // Never rescale an entire short-wave lattice when that happens.
    float2 baseUV=o.worldXZ*.08f;
    float2 p=seaWhirlpoolUV(o,u,baseUV);
    // Low-frequency organic domain warp breaks parallel bump-tile bands overhead.
    float2 warp=float2(seaGradNoiseD(p*.21f+float2(1.7f,-2.3f)).x,
                       seaGradNoiseD(p*.21f+float2(-3.1f,4.2f)).x)*.26f;
    float2 pw=p+warp;
    const float c1=.7986f,s1=.6018f; // ~37 deg
    float2 uv1=float2(c1*pw.x-s1*pw.y,s1*pw.x+c1*pw.y)*4.35f;
    const float c2=-.3907f,s2=.9205f; // ~113 deg
    float2 uv2=float2(c2*pw.x-s2*pw.y,s2*pw.x+c2*pw.y)*9.15f;
    float2 dx1=dfdx(uv1),dy1=dfdy(uv1),dx2=dfdx(uv2),dy2=dfdy(uv2);
    float signal=(1.f-smoothstep(.20f,1.25f,fp.aniso))*
                 (1.f-smoothstep(240.f,700.f,length(o.viewToEye)));
    if(signal<=0.f||envelope<=0.f)return float2(0.f);
    float2 phase=modernSeaBumpPhases(o,u);
    float3 n1=bump.sample(sampleState,float3(uv1,fract(phase.y+.471f)),gradient3d(float3(dx1,0.f),float3(dy1,0.f))).bgr*2.f-1.f;
    // SimpleSea duplicates Z into G and stretches XZ before normalizing.
    // Its G is not the vertical component and cannot divide the gradient.
    float2 w1=float2(c1*n1.x+s1*n1.z,-s1*n1.x+c1*n1.z)*(planar?.10f:1.f/max(n1.y,.38f));

    float3 n2=bump.sample(sampleState,float3(uv2,fract(1.f-phase.x+.613f)),gradient3d(float3(dx2,0.f),float3(dy2,0.f))).bgr*2.f-1.f;
    float2 w2=float2(c2*n2.x+s2*n2.z,-s2*n2.x+c2*n2.z)*(planar?.10f:1.f/max(n2.y,.38f));
    float w2Fade=1.f-smoothstep(.09f,.48f,fp.aniso);

    float rough=smoothstep(.4f,8.f,o.t4.x);
    float stormMix=saturate(u.seaOpticsParams.z);
    float2 slope=(w1*mix(.28f,.40f,stormMix)+w2*(mix(.16f,.24f,stormMix)*w2Fade))*mix(.90f,1.18f,rough);
    return slope*signal*envelope;
}
// Single crossing analytical capillary octave (~0.35 m wavelength) using smooth
// quintic gradient-noise derivatives + phase-warped wavelet for crisp liquid
// micro-facets with minimal ALU and slow natural drift.
float2 modernSeaCapillarySlope(SeaO o,constant SeaU& u,float envelope,SeaFootprint fp) {
    if(o.t4.x<=.001f||envelope<=.001f)return float2(0.f);
    float viewDist=length(o.viewToEye);
    float fade=(1.f-smoothstep(.055f,.24f,fp.maxAxis))*(1.f-smoothstep(48.f,185.f,viewDist));
    if(fade<=.001f)return float2(0.f);
    float wind=saturate(max(u.seaOpticsParams.y,smoothstep(.4f,8.f,o.t4.x)*.65f));
    float windScale=mix(.20f,1.f,wind)*envelope;
    float2 windDir=modernSeaWindDir(u);
    float2 crossDir=float2(-windDir.y,windDir.x);
    const float c35=.8192f,s35=.5736f;
    float2 pw=seaWindPosition(o.worldXZ+float2(.413f,-.682f)*o.worldPos.y,windDir,u);
    float2 pc=float2(c35*pw.x-s35*pw.y,s35*pw.x+c35*pw.y);
    float t=u.seaOpticsParams.x;

    float2 q=float2(pc.x*2.85f-t*.25f,pc.y*2.05f);
    float3 g=seaGradNoiseD(q);
    float phase=pc.x*(6.283185f/.35f)-t*.95f+g.x*1.45f;
    float2 gw=float2(g.y*2.85f,g.z*2.05f);
    float2 dPhase=float2(6.283185f/.35f,0.f)+gw*1.45f;
    float2 sl=(cos(phase)*dPhase*.0013f+gw*.014f)*fade;
    float2 slopeLocal=float2(c35*sl.x+s35*sl.y,-s35*sl.x+c35*sl.y);
    return (windDir*slopeLocal.x+crossDir*slopeLocal.y)*windScale;
}
// Bridge the long mesh swell and the sub-metre normal atlas with elongated
// wind waves. Differentiate the advected height field in its own basis, so
// no repeating sine fronts or camera-relative UV shifts enter reflections.
float2 modernSeaWindSlope(SeaO o,constant SeaU& u,float envelope,SeaFootprint fp) {
    float resolved=1.f-smoothstep(1.05f,4.6f,fp.maxAxis);
    float strength=envelope*o.t4.w*resolved*smoothstep(.5f,4.f,o.t4.x);
    if(strength<=.001f||seaUnderSurface(o,u))return float2(0.f);
    float2 wind=modernSeaWindDir(u),across=float2(-wind.y,wind.x);
    float2 p=seaWindPosition(o.worldXZ+float2(.413f,-.682f)*o.worldPos.y,wind,u)*float2(.38f,.16f)-float2(u.seaOpticsParams.x*.49f,0.f);
    float3 wave=seaGradNoiseD(p);
    float steepness=mix(.032f,.088f,saturate(u.seaOpticsParams.y))*(1.f+.38f*wave.x);
    return (wind*wave.y+across*(.16f/.38f)*wave.z)*(strength*steepness);
}
float3 modernSeaApplyShortSlope(float3 n,float2 slope) {
    return seaNormalize(float3(n.x+slope.x*n.y,n.y,n.z+slope.y*n.y));
}
float3 seaCubeFacetNormal(SeaO o,float3 broad,float3 fine,float envelope,SeaFootprint fp){
    if(o.t4.x<=.001f)return modernSeaNormal(o,broad,fine,envelope);
    float rough=smoothstep(1.2f,12.f,o.t4.x);
    // Anisotropic wave-octave filtering preserves crisp mid/far grazing facets
    // for reflections and sun glints while damping high-altitude mip aliasing.
    float broadFade=1.f-smoothstep(1.75f,8.20f,fp.aniso);
    float fineFade=1.f-smoothstep(.85f,4.00f,fp.aniso);
    float2 grad=broad.xz/max(broad.y,.35f)*(mix(.62f,1.38f,rough)*broadFade)
               +seaDetailToWorld(fine.xz)/max(fine.y,.35f)*(mix(.94f,1.36f,rough)*fineFade);
    float3 n=seaNormalize(o.surfaceNormal);
    grad*=envelope;
    return seaNormalize(float3(n.x+grad.x*n.y,max(n.y,.08f),n.z+grad.y*n.y));
}
float3 modernSeaCubeNormal(SeaO o,constant SeaU& u,texture2d<float> flat,texture3d<float> bump,sampler sampleState,thread float &cell,thread float &returnLight,thread float &toksvigVariance) {
    SeaBumpSamples samples=modernSeaBumps(o,u,flat,bump,sampleState);
    SeaFootprint fp=modernSeaFootprint(o,u);
    float detailFade=1.f-smoothstep(.95f,4.40f,fp.aniso);
    cell=mix(.5f,.58f*samples.coarse.a+.42f*samples.fine.a,detailFade); // avoid 4-mip subpixel shimmer from altitude
    // BuildVolumeTexture writes ARGB(blue, green, red): restore world XYZ order.
    const float envelope=modernSeaRippleEnvelope(o,u,fp);
    float3 coarseRaw=samples.coarse.bgr*2.f-1.f;
    float3 fineRaw=samples.fine.bgr*2.f-1.f;
    float3 n=seaCubeFacetNormal(o,coarseRaw,fineRaw,envelope,fp);
    float2 shortSlope=modernSeaShortSlope(o,u,bump,sampleState,envelope,fp);
    float2 capSlope=modernSeaCapillarySlope(o,u,envelope,fp);
    float2 combinedMicro=shortSlope+capSlope+modernSeaWindSlope(o,u,envelope,fp);
    if(any(combinedMicro!=float2(0.f)))n=modernSeaApplyShortSlope(n,combinedMicro);
    float3 macroN=seaNormalize(o.surfaceNormal);
    float3 avgNormal=.45f*macroN+.55f*n;
    float texLen=(o.t4.x>.001f&&u.bumpIsVolume)?clamp(length(coarseRaw),0.f,1.f):1.f;
    float roughnessGain=mix(.22f,.48f,saturate(u.seaOpticsParams.z));
    toksvigVariance=saturate(saturate(1.f-min(length(avgNormal),texLen))*1.8f+smoothstep(.25f,3.5f,fp.maxAxis)*roughnessGain);
    return modernSeaRainNormal(o,u,n,returnLight);
}
float3 modernSeaCubeNormal(SeaO o,constant SeaU& u,texture2d<float> flat,texture3d<float> bump,sampler sampleState,thread float &cell,thread float &returnLight) {
    float toksvigVariance=0.f;
    return modernSeaCubeNormal(o,u,flat,bump,sampleState,cell,returnLight,toksvigVariance);
}
// Preserve the depth of the existing same-frame cube capture, without rendering
// the scene again. The cube's 2D-array view shares its six R32F faces.
kernel void sea_reflection_depth(depth2d_array<float,access::read> source [[texture(0)]],
                                 texture2d_array<float,access::write> destination [[texture(1)]],
                                 texture2d_array<float,access::write> coarseDestination [[texture(2)]],
                                 texture2d_array<float,access::write> coarseTopDestination [[texture(3)]],
                                 constant float4x4& inverseProjection [[buffer(0)]],
                                 constant uint2& faceClear [[buffer(1)]],
                                 uint2 pixel [[thread_position_in_grid]],
                                 uint2 gid [[threadgroup_position_in_grid]],
                                 uint2 lid [[thread_position_in_threadgroup]],
                                 uint tid [[thread_index_in_threadgroup]]) {
    const uint face=faceClear.x;
    const bool clearOnly=faceClear.y!=0u;
    const uint2 dstSize=uint2(destination.get_width(),destination.get_height());
    const bool inBounds=all(pixel<dstSize);
    float distance=0.f;
    if(inBounds) {
        if(!clearOnly) {
            float z=source.read(pixel,face);
            if(z<1.f) {
                float2 uv=(float2(pixel)+.5f)/float2(dstSize);
                float4 p=inverseProjection*float4(uv.x*2.f-1.f,1.f-uv.y*2.f,z,1);
                distance=length(p.xyz/p.w);
            }
        }
        destination.write(float4(distance),pixel,face);
    }
    threadgroup float tmin[256],tmax[256];
    tmin[tid]=(inBounds&&distance>0.f)?distance:1.e30f;
    tmax[tid]=inBounds?distance:0.f;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if((lid.x&1u)==0u&&(lid.y&1u)==0u) {
        tmin[tid]=min(min(tmin[tid],tmin[tid+1u]),min(tmin[tid+16u],tmin[tid+17u]));
        tmax[tid]=max(max(tmax[tid],tmax[tid+1u]),max(tmax[tid+16u],tmax[tid+17u]));
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if((lid.x&3u)==0u&&(lid.y&3u)==0u) {
        float m0=min(min(tmin[tid],tmin[tid+2u]),min(tmin[tid+32u],tmin[tid+34u]));
        float x0=max(max(tmax[tid],tmax[tid+2u]),max(tmax[tid+32u],tmax[tid+34u]));
        tmin[tid]=m0;tmax[tid]=x0;
        uint2 c4=pixel>>2u;
        if(all(c4<uint2(coarseDestination.get_width(),coarseDestination.get_height()))) {
            coarseDestination.write(float4(x0>0.f?m0:0.f,x0,0.f,0.f),c4,face);
        }
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if((lid.x&7u)==0u&&(lid.y&7u)==0u) {
        tmin[tid]=min(min(tmin[tid],tmin[tid+4u]),min(tmin[tid+64u],tmin[tid+68u]));
        tmax[tid]=max(max(tmax[tid],tmax[tid+4u]),max(tmax[tid+64u],tmax[tid+68u]));
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if(tid==0u) {
        float m0=min(min(tmin[0u],tmin[8u]),min(tmin[128u],tmin[136u]));
        float x0=max(max(tmax[0u],tmax[8u]),max(tmax[128u],tmax[136u]));
        if(coarseTopDestination.get_width()<coarseDestination.get_width()&&
           all(gid<uint2(coarseTopDestination.get_width(),coarseTopDestination.get_height()))) {
            coarseTopDestination.write(float4(x0>0.f?m0:0.f,x0,0.f,0.f),gid,face);
        }
    }
}
uint seaCubeFace(float3 v) {
    float3 a=abs(v);
    if(a.x>=a.y&&a.x>=a.z)return v.x>=0.f?0u:1u;
    if(a.y>=a.z)return v.y>=0.f?2u:3u;
    return v.z>=0.f?4u:5u;
}
float3 seaClampMissingLowerCubeRay(float3 ray,uint mask,texturecube<float> background) {
    // A miss must reveal the captured sky/clouds, not the displaced finite
    // geometry in the old direction; that would leave a second ghost image.
    // The separate sky-only copy contains just the captured faces. Seamless
    // bilinear sampling can otherwise pull stale lower-face texels into the
    // last half-texel of an adjacent face, even if the centre ray is valid.
    if(!(mask&(1u<<3u)) && ray.y<0.f) {
        float side=max(abs(ray.x),abs(ray.z));
        ray.y=max(ray.y,-side*(1.f-1.f/float(background.get_width())));
    }
    return ray;
}
struct SeaCubeSample {
    uint face;
    bool valid;
    float3 p;
    float r;
};
inline SeaCubeSample seaEvalCubeSample(float3 origin0,float3 ray,float t,
                                       uint mask,constant SeaU&u,float3 viewToEye) {
    SeaCubeSample out;
    float3 dir0=origin0+ray*t;
    uint f=seaCubeFace(dir0);
    if(!(mask&(1u<<f))){out.face=f;out.valid=false;out.p=dir0;out.r=length(dir0);return out;}
    float3 pF=(u.reflectionFaceOffsets[f].w>0.f)?((u.reflectionFaceOffsets[f].xyz-viewToEye)+ray*t):dir0;
    uint f2=seaCubeFace(pF);
    if(f2==f){out.face=f;out.valid=true;out.p=pF;out.r=length(pF);return out;}
    if(!(mask&(1u<<f2))){out.face=f2;out.valid=false;out.p=pF;out.r=length(pF);return out;}
    float3 pF2=(u.reflectionFaceOffsets[f2].w>0.f)?((u.reflectionFaceOffsets[f2].xyz-viewToEye)+ray*t):pF;
    out.face=f2;out.valid=(seaCubeFace(pF2)==f2);out.p=pF2;out.r=length(pF2);
    return out;
}
inline float3 seaSampleFilteredCube(texturecube<float> color,float3 dir,float fineWidth,float roughness=0.f,float offshore=0.f) {
    // A rotated disk avoids repeating masts at four widely spaced corners.
    constexpr sampler linearCube(coord::normalized,address::clamp_to_edge,filter::linear);
    float3 d=seaNormalize(dir);
    float3 upRef=abs(d.y)<.92f?float3(0.f,1.f,0.f):float3(1.f,0.f,0.f);
    float3 tangentU=seaNormalize(cross(upRef,d));
    float3 tangentV=cross(d,tangentU);
    float texel=2.f*max(max(abs(d.x),abs(d.y)),abs(d.z))/max(fineWidth,1.f);
    // A magnified horizon texel represents several metres of coastline.
    // Keep a continuous angular footprint even on perfectly level water.
    float3 tu=tangentU*(mix(.72f,1.90f,offshore)*texel+roughness*.004f);
    float3 tv=tangentV*(mix(.84f,2.05f,offshore)*texel+roughness*.006f);
    float3 a=tu*.924f+tv*.383f,b=tv*.924f-tu*.383f;
    float3 ring=color.sample(linearCube,d+a).rgb+color.sample(linearCube,d-a).rgb
               +color.sample(linearCube,d+b).rgb+color.sample(linearCube,d-b).rgb;
    float3 center=color.sample(linearCube,d).rgb;
    float3 result=.32f*center+.17f*ring;
    if(roughness>.10f||offshore>0.f) {
        float3 c=(a+b)*.44f,e=(a-b)*.44f;
        float3 inner=color.sample(linearCube,d+c).rgb+color.sample(linearCube,d-c).rgb
                    +color.sample(linearCube,d+e).rgb+color.sample(linearCube,d-e).rgb;
        result=mix(result,.20f*center+.08f*ring+.12f*inner,max(offshore,smoothstep(.10f,.45f,roughness)));
    }
    return result;
}
inline float seaReflectionExtinction(constant SeaU& u) {
    return u.fogEnabled?(u.airExtinction>0.f?u.airExtinction:.69314718f*max(0.f,u.vc[1].w)):0.f;
}
// Fogged terrain still writes depth. Let it override the water's own fog
// only while the reflected path carries contrast (50% to 10% transmission).
constant float seaOpaqueOpticalDepth=2.3025851f;
inline float seaReflectionVisibility(float extinction,float distance) {
    return 1.f-smoothstep(.69314718f,seaOpaqueOpticalDepth,extinction*distance);
}
inline float seaReflectionLocality(float depth,float fineWidth) {
    // Only resolved objects should exclude the sky lobe and receive the
    // local shadow approximation. Distant captures already carry aerial light.
    return 1.f-smoothstep(2.f,6.f,2.f*depth/fineWidth);
}
// Filter visibility, not depth: interpolating a mast with zero sky depth
// would create a fictitious foreground occluder at the silhouette.
inline float2 seaReflectionCoverage(float depth,float minValidR,float range,float fineWidth,float extinction) {
    if(depth<=0.f)return float2(0.f);
    float visible=smoothstep(minValidR*.85f,minValidR,depth);
    // Match the terrain's outer-quarter horizon fade. Replacement sky
    // comes from this face, not a constant clear colour.
    if(range>0.f)visible*=1.f-smoothstep(.75f*range,range,depth);
    visible*=seaReflectionVisibility(extinction,depth);
    return float2(visible*seaReflectionLocality(depth,fineWidth),1.f-visible);
}
inline float4 seaResolveFarCubeSample(float3 infRay,float minValidR,float fineWidth,uint mask,constant SeaU& u,
                                       texturecube<float> color,texturecube<float> radialDepth,
                                       texturecube<float> background,texturecube<float> radialDepthCoarse,sampler state,sampler depthSampler,float roughness=0.f) {
    uint face=seaCubeFace(infRay);
    if(!(mask&u.reflectionGeometryMask&(1u<<face)))return float4(seaSampleFilteredCube(color,infRay,fineWidth,roughness),0.f);
    // Work in the dominant face plane. A reversed axis simply reverses
    // both tap coordinates and weights, including across a cube seam.
    uint axis=face>>1;
    float3 du=axis==0u?float3(0,0,1):float3(1,0,0);
    float3 dv=axis==1u?float3(0,0,1):float3(0,1,0);
    float3 p=infRay/abs(infRay[axis]);
    float2 f=fract((float2(dot(p,du),dot(p,dv))+1.f)*(.5f*fineWidth)-.5f);
    du*=2.f/fineWidth;dv*=2.f/fineWidth;
    p-=du*f.x+dv*f.y;
    float extinction=seaReflectionExtinction(u);
    float2 a=seaReflectionCoverage(radialDepth.sample(depthSampler,p,level(0.f)).r,minValidR,u.vc[238].x,fineWidth,extinction);
    float2 b=seaReflectionCoverage(radialDepth.sample(depthSampler,p+du,level(0.f)).r,minValidR,u.vc[238].x,fineWidth,extinction);
    float2 c=seaReflectionCoverage(radialDepth.sample(depthSampler,p+dv,level(0.f)).r,minValidR,u.vc[238].x,fineWidth,extinction);
    float2 e=seaReflectionCoverage(radialDepth.sample(depthSampler,p+du+dv,level(0.f)).r,minValidR,u.vc[238].x,fineWidth,extinction);
    float2 coverage=mix(mix(a,b,f.x),mix(c,e,f.x),f.y);
    float offshore=(1.f-coverage.x)*(1.f-smoothstep(.08f,.20f,abs(infRay.y)));
    if(offshore>0.f) {
        // The min/max hierarchy is only a footprint guard. Never use its
        // block depths as silhouette coverage or an occlusion decision.
        float4 nearby=radialDepthCoarse.gather(depthSampler,infRay,component::x);
        float4 finiteDepth=select(float4(1.e30f),nearby,nearby>0.f);
        float nearest=min(min(finiteDepth.x,finiteDepth.y),min(finiteDepth.z,finiteDepth.w));
        offshore*=any(nearby>0.f)?1.f-seaReflectionLocality(nearest,fineWidth):0.f;
    }
    float3 rgb=seaSampleFilteredCube(color,infRay,fineWidth,roughness,offshore);
    if(coverage.y>0.f)rgb=mix(rgb,background.sample(state,infRay).rgb,coverage.y);
    return float4(rgb,coverage.x);
}
float seaGGXDistribution(float ndh,float alpha) {
    float a2=alpha*alpha;
    float d=ndh*ndh*(a2-1.f)+1.f;
    return a2/max(3.14159265f*d*d,1.e-6f);
}
float seaAnisoGGXDistribution(float ndh,float hx,float hy,float ax,float ay) {
    float x=hx/max(ax,1.e-4f),y=hy/max(ay,1.e-4f);
    float d=x*x+y*y+ndh*ndh;
    return 1.f/max(3.14159265f*ax*ay*d*d,1.e-6f);
}
float4 seaSampleCubeReflection(SeaO o,constant SeaU&u,float3 ray,float fresnel,float viewDist,
                               texturecube<float> color,texturecube<float> radialDepth,
                               texturecube<float> background,texturecube<float> radialDepthCoarse,sampler state,float roughness=0.f) {
    uint mask=uint(u.reflectionCameraOffset.w);
    float3 infRay=seaClampMissingLowerCubeRay(ray,mask,color);
    if(!mask||!u.reflectionGeometryMask) {
        return float4((mask?background:color).sample(state,infRay).rgb,0.f);
    }
    constexpr sampler depthSampler(coord::normalized,address::clamp_to_edge,filter::nearest,mip_filter::none);
    float3 origin0=u.reflectionCameraOffset.xyz-o.viewToEye;
    float r0=length(origin0);
    if(r0<.05f) {
        return float4(color.sample(state,infRay).rgb,0.f);
    }
    float3 u0=origin0/r0;
    float cosA=clamp(dot(u0,ray),-1.f,1.f);
    float angle=acos(cosA);
    float fineWidth=max(float(radialDepth.get_width()),1.f);
    float contactMargin=min(r0*.5f,max(2.f,r0*.04f));
    // Near-planar reflection: ray stays collinear with origin0 for all t >= 0.
    // Smoothly reject foreground occluders strictly between C_ref and W; distant silhouettes
    // retain full hardware bilinear filtering (never 4x4 coarse-block cutouts).
    if(angle<.75f/fineWidth) {
        return seaResolveFarCubeSample(infRay,r0-contactMargin,fineWidth,mask,u,color,radialDepth,background,radialDepthCoarse,state,depthSampler,roughness);
    }
    // Great-circle angular march t(f) = r0 * f / (1 - f): sweeps continuously from r0
    // across the live reflection far plane with coarse overlap checks at both
    // step endpoints and midpoints, sub-step mast probing, and smooth hit acceptance.
    const float maxDist=max(u.vc[238].x,4000.f);
    const float limit=maxDist/(maxDist+r0);
    // Keep step count stable per angular band so wave-rocked normals never
    // shift all march sample intervals discontinuously across ship silhouettes.
    const uint steps=angle>.04f?16u:10u;
    float prevF=0.f;
    float prevR=r0;
    float prevDepth=0.f;
    for(uint step=1u;step<=steps;++step) {
        float currF=limit*float(step)/float(steps);
        float currT=r0*currF/(1.f-currF);
        SeaCubeSample s=seaEvalCubeSample(origin0,ray,currT,mask,u,o.viewToEye);
        float currR=s.r;
        float rLo=min(prevR,currR);
        float rHi=max(prevR,currR);
        // Lower bound depends strictly on rLo (and r0) so large far-step spans can never
        // admit a foreground occluder lying behind the water surface point W.
        float loBound=max(r0-contactMargin,rLo-max(2.5f,rLo*.06f));
        float hiBound=rHi+max(2.5f,rHi*.06f);
        bool candidate=false;
        float dExact=0.f;
        float stepEndDepth=0.f;
        float3 seedDir=s.p;
        float seedR=currR;
        float hitF=currF;
        bool endGeo=s.valid&&(u.reflectionGeometryMask&(1u<<s.face));
        float2 endCoarse=endGeo?radialDepthCoarse.sample(depthSampler,s.p,level(0.f)).rg:float2(0.f);
        bool endOverlap=endCoarse.y>0.f&&endCoarse.y>=loBound&&endCoarse.r<=hiBound;
        float midF=.5f*(prevF+currF);
        float midT=r0*midF/(1.f-midF);
        SeaCubeSample sm0=seaEvalCubeSample(origin0,ray,midT,mask,u,o.viewToEye);
        bool midGeo=sm0.valid&&(u.reflectionGeometryMask&(1u<<sm0.face));
        float2 midCoarse=midGeo?radialDepthCoarse.sample(depthSampler,sm0.p,level(0.f)).rg:float2(0.f);
        bool midOverlap=midCoarse.y>0.f&&midCoarse.y>=loBound&&midCoarse.r<=hiBound;
        if(endOverlap||midOverlap) {
            if(endOverlap) {
                stepEndDepth=radialDepth.sample(depthSampler,s.p,level(0.f)).r;
                if(stepEndDepth>0.f&&stepEndDepth>=loBound&&stepEndDepth<=hiBound) {
                    candidate=true;
                    dExact=stepEndDepth;
                    hitF=currF;
                }
            }
            if(!candidate&&midOverlap) {
                float dm=radialDepth.sample(depthSampler,sm0.p,level(0.f)).r;
                if(dm>0.f&&dm>=loBound&&dm<=hiBound) {
                    candidate=true;
                    dExact=dm;
                    seedDir=sm0.p;
                    seedR=sm0.r;
                    hitF=midF;
                }
            }
            if(!candidate) {
                // Probe quarter-step offsets inside active coarse blocks so 1-texel masts
                // and rigging sitting between midpoint and endpoint never pop out.
                const float qFracs[2]={.25f,.75f};
                for(uint qi=0u;qi<2u;++qi) {
                    float qf=mix(prevF,currF,qFracs[qi]);
                    float qt=r0*qf/(1.f-qf);
                    SeaCubeSample sq=seaEvalCubeSample(origin0,ray,qt,mask,u,o.viewToEye);
                    if(sq.valid&&(u.reflectionGeometryMask&(1u<<sq.face))) {
                        float dq=radialDepth.sample(depthSampler,sq.p,level(0.f)).r;
                        if(dq>0.f&&dq>=loBound&&dq<=hiBound) {
                            candidate=true;
                            dExact=dq;
                            seedDir=sq.p;
                            seedR=sq.r;
                            hitF=qf;
                            break;
                        }
                    }
                }
            }
        } else if(endGeo&&endCoarse.y>0.f&&endCoarse.r>hiBound) {
            // Track geometry currently in front of the ray for silhouette-tip crossings.
            stepEndDepth=radialDepth.sample(depthSampler,s.p,level(0.f)).r;
        }
        bool silhouetteCross=(!candidate&&prevDepth>0.f&&prevDepth>=loBound&&prevDepth<=hiBound);
        if(silhouetteCross)hitF=prevF;
        if(candidate||silhouetteCross) {
            float lo=prevF,hi=currF;
            float3 bestDir=seedDir;
            float bestR=seedR;
            float bestD=dExact;
            float bestErr=(candidate&&dExact>0.f)?abs(dExact-seedR):1.e30f;
            bool hasExact=(candidate&&dExact>0.f);
            for(uint refine=0u;refine<5u;++refine) {
                float mid=.5f*(lo+hi);
                float tMid=r0*mid/(1.f-mid);
                SeaCubeSample sm=seaEvalCubeSample(origin0,ray,tMid,mask,u,o.viewToEye);
                float dm=(sm.valid&&(u.reflectionGeometryMask&(1u<<sm.face)))
                         ?radialDepth.sample(depthSampler,sm.p,level(0.f)).r:0.f;
                if(dm>0.f) {
                    float err=abs(dm-sm.r);
                    if(dm>=loBound&&err<bestErr) {
                        bestErr=err;
                        bestDir=sm.p;
                        bestR=sm.r;
                        bestD=dm;
                        hitF=mid;
                        hasExact=true;
                    }
                    if(sm.r>=dm)hi=mid;else lo=mid;
                } else {
                    if(hasExact) {
                        if(mid<hitF)lo=mid;else hi=mid;
                    } else {
                        if(silhouetteCross)hi=mid;else lo=mid;
                    }
                }
            }
            if(hasExact&&bestD>=loBound) {
                float finalTol=max(4.5f,bestR*.11f);
                float hitWeight=1.f-smoothstep(finalTol*.45f,finalTol*1.75f,bestErr);
                // Sub-texel parallax cannot locate a better distant sample.
                // Let the same filtered silhouette span hit and miss rays.
                float local=seaReflectionLocality(bestD,fineWidth);
                float shift=angle*(r0/bestD)*(.5f*fineWidth);
                hitWeight*=mix(smoothstep(.5f,2.f,shift),1.f,local);
                if(u.vc[238].x>0.f)hitWeight*=1.f-smoothstep(.75f*maxDist,maxDist,bestD);
                hitWeight*=seaReflectionVisibility(seaReflectionExtinction(u),viewDist+r0*hitF/(1.f-hitF));
                if(hitWeight>0.f) {
                    float3 hitColor=seaSampleFilteredCube(color,seaClampMissingLowerCubeRay(bestDir,mask,color),fineWidth,roughness,1.f-local);
                    if(hitWeight>=.999f)return float4(hitColor,local);
                    float4 fallback=seaResolveFarCubeSample(infRay,r0-contactMargin,fineWidth,mask,u,color,radialDepth,background,radialDepthCoarse,state,depthSampler,roughness);
                    return mix(fallback,float4(hitColor,local),hitWeight);
                }
            }
        }
        prevF=currF;
        prevR=currR;
        prevDepth=stepEndDepth;
    }
    // Never reject legitimate ships/masts behind W with a huge angle*fineWidth threshold:
    // only reject foreground occluders strictly closer than W (r0 - contactMargin).
    return seaResolveFarCubeSample(infRay,r0-contactMargin,fineWidth,mask,u,color,radialDepth,background,radialDepthCoarse,state,depthSampler,roughness);
}
float3 modernSeaCubeReflection(SeaO o,constant SeaU&u,float3 ray,float fresnel,float viewDist,
                             texturecube<float> color,texturecube<float> radialDepth,
                             texturecube<float> background,texturecube<float> radialDepthCoarse,sampler state) {
    return seaSampleCubeReflection(o,u,ray,fresnel,viewDist,color,radialDepth,background,radialDepthCoarse,state).rgb;
}
float seaRoadVisibility(constant SeaU& u,bool dynamic) {
    return u.vc[237].w>.5f?saturate(dynamic?u.vc[237].y:u.vc[237].x):1.f;
}
// Both the authored road billboard and the analytical glints reflect the
// same light. A valid direction is not evidence of daylight radiance.
float seaRoadEnergy(constant SeaU& u) {
    if(u.seaOpticsParams.w<=0.f)return 1.f;
    float source=saturate(u.pc[31].w);
    return mix(source,1.f,smoothstep(.12f,.38f,source));
}
// Under magnification a single cube texel can cover the entire ship. Resolve
// the reflected ray against the immutable pre-water scene, not the current
// render target. A clipped or occluded ray keeps its off-screen cube capture.
float4 seaMagnifiedReflection(SeaO o,constant SeaU& u,float3 ray,float zoom,float viewDist,
                              texture2d<float> scene,depth2d<float> depth,
                              texturecube<float> color,texturecube<float> radialDepth,
                              thread float &confidence) {
    float4 end=u.projection*(u.viewMatrix*float4(ray,0.f));
    if(end.w<=.001f)return float4(0);
    float2 farPixel=u.viewport.xy+(.5f+float2(.5f,-.5f)*end.xy/end.w)*u.viewport.zw;
    float2 delta=farPixel-o.position.xy;
    float span=length(delta);
    float viewZ=(u.viewMatrix*float4(-o.viewToEye,0.f)).z;
    if(span<1.f||viewZ<=0.f)return float4(0);
    // Device depth is affine on the projected line, including reverse-Z.
    // The near/far difference comes from the matrix, not two rounded depths.
    float farZ=end.z/end.w;
    float invSpanZ=viewZ/u.projection[3].z;
    constexpr sampler linearScene(coord::normalized,address::clamp_to_edge,filter::linear);
    float2 lo=u.viewport.xy,hi=lo+u.viewport.zw;
    float extinction=seaReflectionExtinction(u);
    // Clip to the same optical limit before probing: a veiled island must
    // not win the search ahead of a nearer sail. Path = eye to water plus
    // viewZ * t / (end.w * (1 - t)) along the reflected ray.
    float remaining=max(seaOpaqueOpticalDepth-extinction*viewDist,0.f)*end.w;
    float limit=remaining/(remaining+extinction*viewZ);
    float previous=-1.f,hidden=1.f;
    bool clearEnd=false;
    for(uint i=0;i<=6u;++i) {
        float2 probe=o.position.xy+delta*(float(i)/6.f);
        if(any(probe<lo)||any(probe>=hi))break;
        float z=depth.read(uint2(probe));
        float t=1.f-(z-farZ)*invSpanZ;
        if(seaSceneClearDepth(z,u)||t>=limit){clearEnd=i==6u;continue;}
        if(z==previous)continue;
        previous=z;
        // Reproject once on a receding shore. Validate at the final sample;
        // never read a nearer sail as the terrain behind it.
        for(uint pass=0;pass<2u;++pass) {
            if(t<0.f||t>=limit)break;
            // Keep a linear colour footprint on the dry side of contact.
            float2 pixel=o.position.xy+delta*max(t,1.f/span);
            float2 border=min(pixel-lo,hi-pixel);
            if(any(border<=0.f))break;
            float zHit=depth.read(uint2(pixel));
            if(seaSceneClearDepth(zHit,u))break;
            float correction=(z-zHit)*invSpanZ;
            float error=abs(correction)*span;
            if(correction*span< -2.f)hidden=min(hidden,t);
            if(error>.5f&&pass==0u) {
                z=zHit;t+=correction;continue;
            }
            if(error>2.f)break;
            confidence=zoom*smoothstep(0.f,6.f,min(border.x,border.y))*(1.f-smoothstep(.5f,2.f,error));
            float path=viewDist+viewZ*t/(end.w*(1.f-t));
            return float4(scene.sample(linearScene,pixel*u.sceneSize.zw,level(0.f)).rgb,
                          seaReflectionVisibility(extinction,path));
        }
    }
    // An intervening ship can hide the shore in the scene but not in the
    // mirrored capture. Trust that layer only where its radial depth agrees.
    if(hidden<1.f&&!clearEnd) {
        float distance=viewZ*hidden/(end.w*(1.f-hidden));
        SeaCubeSample hit=seaEvalCubeSample(u.reflectionCameraOffset.xyz-o.viewToEye,ray,distance,
                                           u.reflectionGeometryMask,u,o.viewToEye);
        if(hit.valid&&hit.r>0.f) {
            constexpr sampler nearest(coord::normalized,address::clamp_to_edge,filter::nearest);
            float4 error=abs(radialDepth.gather(nearest,hit.p,component::x)/hit.r-1.f);
            float closest=min(min(error.x,error.y),min(error.z,error.w));
            confidence=zoom*(1.f-smoothstep(.04f,.12f,closest));
            confidence*=seaReflectionVisibility(extinction,viewDist+distance);
            return float4(color.sample(linearScene,hit.p,level(0.f)).rgb,1.f);
        }
    }
    // A verified sky miss must not leave the old magnified silhouette behind.
    float2 border=min(farPixel-lo,hi-farPixel);
    if(clearEnd&&all(border>0.f)) {
        confidence=zoom*smoothstep(0.f,6.f,min(border.x,border.y));
        return float4(scene.sample(linearScene,farPixel*u.sceneSize.zw,level(0.f)).rgb,0.f);
    }
    return float4(0);
}
// Light and surface are both relative to the eye, independent of the ocean
// grid origin. Use the hull's occlusion and attenuation, not solar visibility.
float3 seaLampRadiance(SeaO o,constant SeaU& u,float3 n,float3 eye,float variance,
                       array<depthcube<float>,8> maps) {
    float3 sum=0.f;
    for(uint i=0;i<u.lampCount;++i) {
        float3 d=u.lampFromEye[i].xyz+o.viewToEye;
        float radius=u.lampFromEye[i].w;
        float d2=dot(d,d);
        if(d2>=radius*radius||d2<.04f||d.y<=0.f)continue;
        float dist=sqrt(d2);
        float3 l=d/dist;
        float nl=saturate(dot(n,l));
        if(nl<=0.f)continue;
        float major=max(max(abs(d.x),abs(d.y)),abs(d.z));
        float vis=samplePoint(maps[i],-d,major,radius,.75f);
        float falloff=localIrradiance(d2,radius,u.lampFalloff[i].xyz);
        float3 h=seaNormalize(eye+l);
        float f=modernSeaFresnel(dot(eye,h));
        float rough=sqrt(.016f+.048f*saturate(variance)+.012f*u.seaOpticsParams.z);
        float peak=seaGGXDistribution(saturate(dot(n,h)),rough);
        float spec=f*peak*.13f*smoothstep(0.f,.18f,nl);
        sum+=u.lampColor[i].rgb*u.lampColor[i].rgb*(falloff*vis*(.008f*nl+spec));
    }
    return sum/(1.f+sum*2.f);
}
float4 sea2ModernColor(SeaO o,constant SeaU& u,array<texture2d<float>,8> t,texture3d<float> bump,texturecube<float> reflection,array<sampler,8> s,texture2d<float> scene,depth2d<float> sceneDepth,texturecube<float> reflectionDepth,texturecube<float> reflectionBackground,texturecube<float> reflectionDepthCoarse,texture2d<float> coastTex,array<depthcube<float>,8> lamps,float4 localTransport,float4 horizonFog,float sunVis) {
    float cell,returnLight,toksvigVar=0.f;
    float3 n=modernSeaCubeNormal(o,u,t[0],bump,s[0],cell,returnLight,toksvigVar);
    seaRainBody(o,u,returnLight);
    float viewDist=length(o.viewToEye);
    float3 eye=o.viewToEye/max(viewDist,1.e-10f);
    if(seaUnderSurface(o,u)) {
        SeaUnderwaterOptics optics=evalSeaUnderwaterOptics(o,u,n);
        float3 env=float3(0.f);
        if(any(optics.trans>0.f)) {
            // Underwater capture origin sits directly above the surface over the camera
            // (not mirrored), so refracted rays sample the above-water cubemap directly
            // with per-channel chromatic dispersion and zero above-water parallax artifacts.
            uint mask=uint(u.reflectionCameraOffset.w);
            if(optics.trans.r>0.f)env.r=weatherBoundedReflection(reflection.sample(s[3],seaClampMissingLowerCubeRay(optics.tRayR,mask,reflection)).rgb,u).r;
            if(optics.trans.g>0.f)env.g=weatherBoundedReflection(reflection.sample(s[3],seaClampMissingLowerCubeRay(optics.tRayG,mask,reflection)).rgb,u).g;
            if(optics.trans.b>0.f)env.b=weatherBoundedReflection(reflection.sample(s[3],seaClampMissingLowerCubeRay(optics.tRayB,mask,reflection)).rgb,u).b;
        }
        if(u.depthRefractionEnabled)return seaWaterHalo(modernUnderDepthComposite(o,u,optics,env,float3(0),scene,sceneDepth),o,u,localTransport.a);
        return seaWaterHalo(float4(saturate(modernSeaDisplay(optics.tirColor*optics.refl+modernSeaLinear(env)*optics.trans)),0.f),o,u);
    }
    float3 macroN=seaNormalize(o.surfaceNormal);
    float fresnel=modernSeaWaveFresnel(n,macroN,eye,o.viewToEye.y);
    const float dynSunLen2=dot(u.solarDirectionBlend.xyz,u.solarDirectionBlend.xyz);
    const float pcSunLen2=dot(u.pc[31].xyz,u.pc[31].xyz);
    const float daylight=saturate(u.pc[31].w);
    const float3 specTint=u.solarSpectrum.w>0.f?u.solarSpectrum.rgb:float3(1.f);
    const float storm=saturate(u.seaOpticsParams.z);
    o.waterBody=seaSwellBody(o,u,n,eye,sunVis)*mix(.62f,1.f,sunVis);
    // Preserve crisp micro-facet reflections on calm seas while keeping violent
    // storm wave reflections coherent.
    const SeaFootprint fp=modernSeaFootprint(o.worldXZ);
    float3 reflN=seaNormalize(mix(macroN,n,mix(.72f,.56f,storm)));
    float3 ray=reflect(-eye,reflN);
    const float rawRayY=ray.y;
    // No angular jump when a grazing facet turns over. Once a pixel
    // covers several wave cells, converge on the mirrored camera ray.
    ray.y=max(rawRayY,-.55f*rawRayY);
    float unresolved=smoothstep(5.f,36.f,fp.maxAxis)*(1.f-smoothstep(.04f,.23f,abs(eye.y)));
    ray=seaNormalize(mix(ray,float3(-eye.x,abs(eye.y),-eye.z),unresolved));
    const float troughOcc=mix(1.f,mix(mix(.92f,.68f,storm),1.f,smoothstep(.05f,.62f,o.t4.y)),saturate(o.t4.w));
    const float bounceAtten=mix(mix(.72f,.45f,storm),1.f,smoothstep(-.24f,.02f,rawRayY))*troughOcc;
    const float reflRoughness=saturate(max(storm*.48f,toksvigVar*.65f));
    float screenWeight=0.f;
    float4 screenSample=0.f;
    if(u.depthRefractionEnabled&&u.reflectionCameraOffset.w>0.f) {
        float magnification=abs(u.projection[0].x)*u.viewport.z/float(reflection.get_width());
        // On a high-density display even a normal lens magnifies the narrow
        // horizon strip. Resolve it from the same lit scene as the telescope.
        float horizon=(1.f-smoothstep(.018f,.045f,abs(eye.y)))*smoothstep(2.f,7.f,magnification);
        float zoom=max(horizon,smoothstep(8.f,24.f,magnification))*smoothstep(60.f,160.f,viewDist);
        if(zoom>0.f)screenSample=seaMagnifiedReflection(o,u,ray,zoom,viewDist,scene,sceneDepth,reflection,reflectionDepth,screenWeight);
    }
    float4 cubeSample=screenWeight>=1.f?screenSample:seaSampleCubeReflection(o,u,ray,fresnel,viewDist,reflection,reflectionDepth,reflectionBackground,reflectionDepthCoarse,s[3],reflRoughness);
    // Both sources already contain lit, fogged material. A luminance-based
    // shadow here darkens sunlit sails only when they leave the viewport.
    float3 reflColor=mix(cubeSample.rgb,screenSample.rgb,screenWeight);
    cubeSample.a=mix(cubeSample.a,screenSample.a,screenWeight);
    float3 boundedRefl=weatherBoundedReflection(reflColor,u);
    reflColor=mix(reflColor,boundedRefl,storm*.92f);
    // Rough, back-facing wave facets obscure the reflected image. Replace
    // the lost energy by diffuse sky, not black ribbons across the troughs.
    float3 stormSky=weatherBoundedReflection(o.fogColor,u);
    float3 env=mix(uint(u.reflectionCameraOffset.w)!=0u?reflColor:boundedRefl,
                   stormSky,storm*(1.f-bounceAtten)*.65f)*mix(bounceAtten,1.f,.55f*storm)*mix(1.f,.56f,storm);
    if(horizonFog.w>.5f) {
        float horizonMix=(1.f-cubeSample.a)*smoothstep(.16f,0.f,max(ray.y,0.f))*smoothstep(.22f,.02f,saturate(dot(macroN,eye)))*smoothstep(-.08f,.04f,rawRayY);
        float3 horCol=mix(horizonFog.rgb,weatherBoundedReflection(horizonFog.rgb,u),storm*.92f);
        env=mix(env,horCol*bounceAtten*mix(1.f,.56f,storm),horizonMix*mix(.60f,.18f,storm));
    }
    env*=mix(.72f,1.f,sunVis);
    // Subtle wet-water GGX micro-sheen for general daylight ripples; gate smoothly
    // above moonlight so high-frequency wave tips never firefly on dark night water.
    float3 sheen=float3(0.f);
    const float sheenGate=smoothstep(.10f,.32f,daylight);
    const float activeLightLen2=dynSunLen2>.25f?dynSunLen2:pcSunLen2;
    if(sheenGate>.001f&&activeLightLen2>.25f&&sunVis>.01f) {
        const float3 lightDir=(dynSunLen2>.25f?u.solarDirectionBlend.xyz:u.pc[31].xyz)*rsqrt(activeLightLen2);
        const float3 halfVec=seaNormalize(eye+lightDir);
        const float ndh=saturate(dot(n,halfVec));
        const float ndl=saturate(dot(n,lightDir));
        const float distRough=smoothstep(.35f,4.0f,fp.aniso);
        const float alpha=sqrt(pow(mix(.075f,.17f,distRough),2.f)+toksvigVar*.045f);
        const float ggx=min(seaGGXDistribution(ndh,alpha)*.00045f,.08f);
        const float shadowMask=smoothstep(0.f,.12f,ndl)*sunVis;
        const float weatherCeil=u.weatherWater.w>0.f?saturate(u.weatherWater.w):1.f;
        float3 linSheen=specTint*(ggx*shadowMask*daylight*sheenGate*seaRoadVisibility(u,dynSunLen2>.25f)*mix(.45f,1.f,weatherCeil)*mix(.28f,1.f,fresnel));
        sheen=modernSeaDisplay(linSheen/(1.f+linSheen));
    }
    if(u.lampCount) {
        float3 lamp=seaLampRadiance(o,u,n,eye,toksvigVar,lamps);
        sheen=modernSeaDisplay(modernSeaLinear(sheen)+lamp);
    }
    const bool allowFoamTex=u.vc[223].z>.5f;
    if(u.depthRefractionEnabled)return seaWaterHalo(modernSeaDepthComposite(o,u,n,env,sheen,scene,sceneDepth,coastTex,t[1],allowFoamTex,cell,localTransport,sunVis,cubeSample.a),o,u,localTransport.a);
    // SunRoad fallback when depth refraction is disabled (e.g. sea_probe).
    float2 foamDx=dfdx(o.worldXZ),foamDy=dfdy(o.worldXZ);
    float4 material=modernSeaMaterial(o,u,n,eye,env,cubeSample.a);
    SeaFoamResult foam=modernSeaEvaluateFoam(o,u,macroN,eye,viewDist,false,0.f,2400.f,cell,foamDx,foamDy,t[1],allowFoamTex);
    foam.color*=mix(.72f,1.f,sunVis);
    if(foam.alpha>0.f) {
        material.rgb=mix(material.rgb,foam.color,foam.alpha);
        material.a*=1.f-foam.alpha;
    }
    return seaWaterHalo(modernSeaComposite(material,o,u,sheen*(1.f-foam.alpha*.75f)),o,u);
}
fragment float4 sea2_modern_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],texturecube<float> reflectionDepth [[texture(14)]],texturecube<float> reflectionBackground [[texture(15)]],texturecube<float> reflectionDepthCoarse [[texture(16)]],texture2d<float> coastTex [[texture(17)]],depth2d<float> sunNear [[texture(18)]],depth2d<float> sunFar [[texture(19)]],array<depthcube<float>,8> lamps [[texture(28)]]) {
    return sea2ModernColor(o,u,t,bump,reflection,s,scene,sceneDepth,reflectionDepth,reflectionBackground,reflectionDepthCoarse,coastTex,lamps,float4(0,0,0,1),float4(0.f),seaSampleSunShadow(o,u,sunNear,sunFar));
}
fragment SeaAimOutput sea2_modern_fs_aim(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],texturecube<float> reflectionDepth [[texture(14)]],texturecube<float> reflectionBackground [[texture(15)]],texturecube<float> reflectionDepthCoarse [[texture(16)]],constant uint2& identity [[buffer(7)]],texture2d<float> coastTex [[texture(17)]],depth2d<float> sunNear [[texture(18)]],depth2d<float> sunFar [[texture(19)]],array<depthcube<float>,8> lamps [[texture(28)]]) {
    return seaAimOutput(sea2ModernColor(o,u,t,bump,reflection,s,scene,sceneDepth,reflectionDepth,reflectionBackground,reflectionDepthCoarse,coastTex,lamps,float4(0,0,0,1),float4(0.f),seaSampleSunShadow(o,u,sunNear,sunFar)),o,identity);
}
// Match the modern base-water reflection direction for the separate sun pass.
// Sun/moon radiance is a localized specular source, not the broad fog-colored
// environment. Apply water's Fresnel response without clipping it to fog energy.
float seaSceneClearVisibility(constant SeaU& u,depth2d<float> sceneDepth) {
    float visibility=1.f;
    if(u.depthRefractionEnabled&&u.sunScreen.z>.5f&&all(u.sunScreen.xy>=0.f)&&all(u.sunScreen.xy<=1.f)){
        constexpr sampler depthSampler(coord::normalized,address::clamp_to_edge,filter::nearest);
        if(!seaSceneClearDepth(sceneDepth.sample(depthSampler,u.sunScreen.xy),u))visibility=0.f;
    }
    return visibility;
}
float seaSolarVisibility(constant SeaU& u,depth2d<float> sceneDepth,texture2d<float> cloudFrom,texture2d<float> cloudTo) {
    float visibility=skySolarTransmission(u.solarDirectionBlend,cloudFrom,cloudTo);
    // SunRoad omits island geometry. Both water paths use the current scene
    // depth; offscreen sources retain the producer's collision-layer result.
    return min(visibility,seaSceneClearVisibility(u,sceneDepth));
}
float4 seaSunModernColor(SeaO o,constant SeaU& u,array<texture2d<float>,8> t,texture3d<float> bump,texturecube<float> reflection,array<sampler,8> s,texture2d<float> cloudFrom,texture2d<float> cloudTo,depth2d<float> sceneDepth) {
    float cell,returnLight,toksvigVar=0.f;
    float3 n=modernSeaCubeNormal(o,u,t[0],bump,s[0],cell,returnLight,toksvigVar);
    const SeaFootprint fp=modernSeaFootprint(o.worldXZ);
    const float dynLen2=dot(u.solarDirectionBlend.xyz,u.solarDirectionBlend.xyz);
    const float pcLen2=dot(u.pc[31].xyz,u.pc[31].xyz);
    const bool hasDynSun=dynLen2>.25f;
    const bool hasPcSun=!hasDynSun&&pcLen2>.25f&&u.pc[31].w>.001f;
    float visibility=hasDynSun?seaSolarVisibility(u,sceneDepth,cloudFrom,cloudTo):seaSceneClearVisibility(u,sceneDepth);
    float3 spec=u.solarSpectrum.w>0?u.solarSpectrum.rgb:float3(1);
    if(seaUnderSurface(o,u)) {
        SeaUnderwaterOptics optics=evalSeaUnderwaterOptics(o,u,n);
        if(!any(optics.trans>0.f))return float4(0.f);
        float3 sunRGB=float3(0.f);
        if(optics.trans.r>0.f)sunRGB.r=reflection.sample(s[3],optics.tRayR).r;
        if(optics.trans.g>0.f)sunRGB.g=reflection.sample(s[3],optics.tRayG).g;
        if(optics.trans.b>0.f)sunRGB.b=reflection.sample(s[3],optics.tRayB).b;
        float3 linearSun=modernSeaLinear(sunRGB);
        if(hasDynSun||hasPcSun) {
            const float3 sunDir=(hasDynSun?u.solarDirectionBlend.xyz:u.pc[31].xyz)*rsqrt(hasDynSun?dynLen2:pcLen2);
            const float radScale=hasDynSun?1.f:saturate(u.pc[31].w);
            const float sunElev=smoothstep(-.01f,.08f,sunDir.y)*radScale;
            float3 refrGlint=float3(
                optics.trans.r>0.f?pow(saturate(dot(optics.tRayR,sunDir)),220.f):0.f,
                optics.trans.g>0.f?pow(saturate(dot(optics.tRayG,sunDir)),220.f):0.f,
                optics.trans.b>0.f?pow(saturate(dot(optics.tRayB,sunDir)),220.f):0.f
            );
            float3 refrHalo=float3(
                optics.trans.r>0.f?pow(saturate(dot(optics.tRayR,sunDir)),28.f):0.f,
                optics.trans.g>0.f?pow(saturate(dot(optics.tRayG,sunDir)),28.f):0.f,
                optics.trans.b>0.f?pow(saturate(dot(optics.tRayB,sunDir)),28.f):0.f
            );
            linearSun=linearSun*mix(1.f,.45f,sunElev)+(refrGlint*.85f+refrHalo*.14f)*sunElev*seaRoadVisibility(u,hasDynSun);
        }
        return float4(saturate(modernSeaDisplay(linearSun*spec*optics.trans*visibility)),0.f);
    }
    float3 eye=seaNormalize(o.viewToEye),ray=reflect(-eye,n);
    float4 sunRoad=reflection.sample(s[3],ray);
    // Soften 1-texel star/moon fireflies on night water by cone-averaging
    // the sun-road cubemap when the daytime GGX sun lobe is inactive.
    const float fresnel=modernSeaFresnel(dot(n,eye));
    const float sunFresnel=mix(.24f,1.f,fresnel);
    float3 upRef=abs(ray.y)<.9f?float3(0.f,1.f,0.f):float3(1.f,0.f,0.f);
    float3 rt1=seaNormalize(cross(upRef,ray))*.010f;
    float3 rt2=cross(ray,rt1);
    float3 softRoad=.25f*(reflection.sample(s[3],ray+rt1).rgb+reflection.sample(s[3],ray-rt1).rgb+
                          reflection.sample(s[3],ray+rt2).rgb+reflection.sample(s[3],ray-rt2).rgb);
    // One sun-road face is refreshed per frame. Never leak an older
    // disc while the current reflection source is completely hidden.
    float liveRoad=u.vc[237].w>.5f?smoothstep(0.f,.04f,u.vc[237].y):1.f;
    float roadEnergy=seaRoadEnergy(u);
    float3 legacyLinear=modernSeaLinear(mix(sunRoad.rgb,softRoad,.75f)*roadEnergy)*spec*sunFresnel*visibility*liveRoad;
    legacyLinear=legacyLinear/(1.f+legacyLinear*1.25f);
    // Physically-based two-lobe wind-anisotropic GGX ocean sun/moon specular
    // (crisp glitter core + warm shimmering corridor) active in both dynamic_sky=0
    // and dynamic_sky=1, incorporating Toksvig slope-variance AA.
    float3 ggxSun=float3(0.f);
    // The legacy cube already includes producer visibility. Only the
    // analytical lobes bypass its cloud mask and island trace.
    float sunActive=0.f;
    visibility*=seaRoadVisibility(u,hasDynSun);
    if((hasDynSun||hasPcSun)&&visibility>.001f) {
        const float3 sunDir=(hasDynSun?u.solarDirectionBlend.xyz:u.pc[31].xyz)*rsqrt(hasDynSun?dynLen2:pcLen2);
        const float radianceScale=roadEnergy*(hasDynSun?1.f:saturate(u.pc[31].w));
        const float sunElev=smoothstep(-.015f,.08f,sunDir.y);
        if(sunElev>0.f) {
            sunActive=sunElev*radianceScale;
            const float3 halfVec=seaNormalize(eye+sunDir);
            const float ndh=saturate(dot(n,halfVec));
            const float ndl=saturate(dot(n,sunDir));
            const float ndv=saturate(dot(n,eye));
            const float seaRough=saturate(max(u.seaOpticsParams.z,smoothstep(.5f,10.f,o.t4.x)*.65f));
            const float distRough=smoothstep(.30f,3.80f,fp.aniso);
            const float roughMix=saturate(seaRough*.40f+distRough*.35f+toksvigVar*.55f);
            const float alphaCore0=mix(.073f,mix(.018f,.052f,roughMix),roadEnergy);
            const float alphaBroad0=mix(.082f,.21f,roughMix);
            const float2 windDir=modernSeaWindDir(u);
            const float3 T=seaNormalize(float3(windDir.x,0.f,windDir.y)-n*dot(float3(windDir.x,0.f,windDir.y),n));
            const float3 B=cross(n,T);
            const float hx=dot(halfVec,T),hy=dot(halfVec,B);
            const float anisoRatio=mix(1.10f,1.38f,saturate(u.seaOpticsParams.y));
            const float dCore=seaAnisoGGXDistribution(ndh,hx,hy,alphaCore0*anisoRatio,alphaCore0/anisoRatio);
            const float dBroad=seaAnisoGGXDistribution(ndh,hx,hy,alphaBroad0*anisoRatio,alphaBroad0/anisoRatio);
            const float shadowMask=smoothstep(0.f,.14f,ndl)*smoothstep(0.f,.08f,ndv);
            float3 rawGlint=spec*((dCore*.0028f+dBroad*.0036f)*shadowMask*sunElev*radianceScale*sunFresnel*visibility);
            ggxSun=rawGlint/(1.f+rawGlint*(u.hdr?.24f:1.65f));
        }
    }
    sunRoad.rgb=modernSeaDisplay(legacyLinear*(1.f-sunActive))+pow(max(ggxSun,float3(0.f)),float3(1.f/1.45f));
    // The water body already contributes fog scattering. This additive pass
    // only transmits solar radiance; adding the fog color creates a second veil.
    sunRoad=clamp(sunRoad,float4(0.f),float4(float3(u.hdr?4.f:1.f),1.f));
    if(u.fogEnabled)sunRoad.rgb*=saturate(o.fog);
    return sunRoad;
}
fragment float4 seasun_modern_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],texture2d<float> cloudFrom [[texture(12)]],texture2d<float> cloudTo [[texture(13)]],depth2d<float> sceneDepth [[texture(11)]]) {return seaSunModernColor(o,u,t,bump,reflection,s,cloudFrom,cloudTo,sceneDepth);}
float4 sea3ModernColor(SeaO o,constant SeaU& u,array<texture2d<float>,8> t,texture3d<float> bump,array<sampler,8> s,texture2d<float> scene,depth2d<float> sceneDepth,texture2d<float> cloudFrom,texture2d<float> cloudTo,texture2d<float> coastTex,float4 localTransport=float4(0,0,0,1)) {
    SeaBumpSamples samples=modernSeaBumps(o,u,t[0],bump,s[0]);
    SeaFootprint fp=modernSeaFootprint(o.worldXZ);
    // SimpleSea packs horizontal normal X in B and Z in R (R duplicated to G).
    float3 coarse=float3(samples.coarse.b*2.f-1.f,1,samples.coarse.r*2.f-1.f);
    float3 detail=float3(samples.fine.b*2.f-1.f,1,samples.fine.r*2.f-1.f);
    if(o.t4.x>.001f)detail.xz=seaDetailToWorld(detail.xz);
    const float envelope=modernSeaRippleEnvelope(o,u,fp);
    float3 n=modernSeaNormal(o,coarse,detail,envelope);
    float2 perturb=(coarse.xz*.25f+detail.xz*.06f)*envelope;
    float2 shortSlope=modernSeaShortSlope(o,u,bump,s[0],envelope,fp,!seaUnderSurface(o,u))
                     +modernSeaCapillarySlope(o,u,envelope,fp)+modernSeaWindSlope(o,u,envelope,fp);
    if(any(shortSlope!=float2(0.f))){
        float3 shortNormal=modernSeaApplyShortSlope(n,shortSlope);
        perturb+=shortNormal.xz-n.xz;
        n=shortNormal;
    }
    if(u.vc[244].w>=.5f&&u.vc[244].x>0.f) {
        float returnLight;
        float3 rainNormal=modernSeaRainNormal(o,u,n,returnLight);
        perturb+=rainNormal.xz-n.xz;
        n=rainNormal;
        seaRainBody(o,u,returnLight);
    }
    // Original projected coordinates/targets are retained, with centered distortion.
    float2 screenUV=(o.position.xy-u.viewport.xy)/u.viewport.zw;
    float visibility=seaSolarVisibility(u,sceneDepth,cloudFrom,cloudTo);
    float3 spec=u.solarSpectrum.w>0?u.solarSpectrum.rgb:float3(1);
    if(seaUnderSurface(o,u)) {
        SeaUnderwaterOptics optics=evalSeaUnderwaterOptics(o,u,n);
        float3 eye=seaNormalize(o.viewToEye);
        float3 env=float3(0.f),sunRGB=float3(0.f);
        if(any(optics.trans>0.f)) {
            float3 viewDeflR=(u.viewMatrix*float4(optics.tRayR+eye,0.f)).xyz;
            float3 viewDeflG=(u.viewMatrix*float4(optics.tRayG+eye,0.f)).xyz;
            float3 viewDeflB=(u.viewMatrix*float4(optics.tRayB+eye,0.f)).xyz;
            float2 shifts[3]={
                clamp(float2(viewDeflR.x,-viewDeflR.y)*.08f,float2(-.03f),float2(.03f)),
                clamp(float2(viewDeflG.x,-viewDeflG.y)*.08f,float2(-.03f),float2(.03f)),
                clamp(float2(viewDeflB.x,-viewDeflB.y)*.08f,float2(-.03f),float2(.03f))
            };
            float2 envBase=screenUV+o.surfaceNormal.xz*.25f+seaBumpOffset(perturb,u.bump1);
            float2 sunBase=screenUV+seaBumpOffset(perturb,u.bump3);
            for(uint c=0u;c<3u;++c) {
                if(optics.trans[c]<=0.f)continue;
                float2 uvEnv=clamp(envBase+shifts[c],float2(.001f),float2(.999f));
                float2 uvSun=clamp(sunBase+shifts[c],float2(.001f),float2(.999f));
                env[c]=weatherBoundedReflection(t[1].sample(s[1],uvEnv).rgb,u)[c];
                sunRGB[c]=t[3].sample(s[3],uvSun).rgb[c];
            }
        }
        float3 sun=modernSeaDisplay(modernSeaLinear(sunRGB)*spec*optics.trans*visibility);
        if(u.depthRefractionEnabled)return seaWaterHalo(modernUnderDepthComposite(o,u,optics,env,sun,scene,sceneDepth),o,u,localTransport.a);
        return seaWaterHalo(float4(saturate(modernSeaDisplay(optics.tirColor*optics.refl+modernSeaLinear(env)*optics.trans+modernSeaLinear(sun))),0.f),o,u);
    }
    float3 eye=seaNormalize(o.viewToEye);
    o.waterBody=seaSwellBody(o,u,n,eye,visibility);
    float3 rawEnv=t[1].sample(s[1],screenUV+o.surfaceNormal.xz+seaBumpOffset(perturb,u.bump1)).rgb;
    float envLuma=dot(rawEnv,float3(.2126f,.7152f,.0722f));
    float envDamp=mix(.82f,.62f,smoothstep(.16f,.62f,envLuma));
    float3 env=weatherBoundedReflection(rawEnv*envDamp,u);
    float3 sun=t[3].sample(s[3],screenUV+seaBumpOffset(perturb,u.bump3)).rgb;
    sun=modernSeaDisplay(modernSeaLinear(sun*seaRoadEnergy(u))*spec*visibility*.42f);
    if(u.depthRefractionEnabled)return seaWaterHalo(modernSeaDepthComposite(o,u,n,env,sun,scene,sceneDepth,coastTex,t[0],false,.58f*samples.coarse.a+.42f*samples.fine.a,localTransport),o,u,localTransport.a);
    float4 material=modernSeaMaterial(o,u,n,eye,env);
    // Preserve the previous linear-space sun energy without the redundant
    // display -> linear round trip, and without attenuating sun by water transmission.
    float3 withSun=modernSeaDisplay(material.rgb+modernSeaLinear(sun));
    float3 base=modernSeaDisplay(material.rgb);
    float4 output=seaFog(float4(withSun-base*material.a,material.a),o,u);
    if(u.fogEnabled)output.a*=saturate(o.fog);
    return seaWaterHalo(output,o,u);
}
fragment float4 sea3_modern_fs(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],texture2d<float> cloudFrom [[texture(12)]],texture2d<float> cloudTo [[texture(13)]],texture2d<float> coastTex [[texture(17)]]) {
    return sea3ModernColor(o,u,t,bump,s,scene,sceneDepth,cloudFrom,cloudTo,coastTex);
}
fragment SeaAimOutput sea3_modern_fs_aim(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],constant uint2& identity [[buffer(7)]],texture2d<float> cloudFrom [[texture(12)]],texture2d<float> cloudTo [[texture(13)]],texture2d<float> coastTex [[texture(17)]]) {
    return seaAimOutput(sea3ModernColor(o,u,t,bump,s,scene,sceneDepth,cloudFrom,cloudTo,coastTex),o,identity);
}


// The shared angular fog owns the distant sea/sky boundary. Finite
// terrain-weather scatter belongs to the portion of water still visible
// through it, never to the fully extinguished terminal background.
float seaVisibleSurface(SeaO o,constant SeaU&u) {
    return u.fogEnabled?smoothstep(.02f,.50f,saturate(o.fog)):1.f;
}
float3 seaAngularFog(SeaO o,constant SeaU&u,constant SkyFogDraw&fogDraw,texture2d<float>field) {
    // Visible water keeps shadowed shore air clean, while the distant horizon
    // converges smoothly onto the exact sky glow drawn above it.
    const float visible=seaVisibleSurface(o,u);
    const float3 base=skyFogColor(o.position.xy,u.fogColor.rgb,fogDraw,field,false,visible);
    const float farGlow=smoothstep(.35f,.92f,1.f-saturate(o.fog));
    if(farGlow<=0.f)return base;
    const float3 lit=skyFogColor(o.position.xy,u.fogColor.rgb,fogDraw,field,true,visible);
    return mix(base,lit,farGlow);
}
float4 seaLocalTransport(SeaO o,constant SeaU&u,constant SkyFogDraw&fogDraw,texture3d<float>localVolume) {
    const float visible=seaVisibleSurface(o,u);
    const float4 clear=float4(0,0,0,1);
    if(visible<=0.f)return clear;
    const float4 local=skyLocalMedium(o.position.xyz,fogDraw,localVolume);
    return visible>=1.f?local:mix(clear,local,visible);
}
float4 seaLocalFallback(float4 color,float4 transport,bool additive=false) {
    color.rgb=color.rgb*transport.a+(additive?float3(0):transport.rgb);
    return color;
}
fragment float4 seafoam_modern_fs_skyfog(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> s [[sampler(0)]],texture3d<float> heights [[texture(8)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]]) {
    if(u.stride>=60u&&u.vc[240].x>.5f&&u.vc[240].y<=0.f&&u.vc[245].w<=0.f&&u.vc[243].z<=0.f)discard_fragment();
    o.fogColor=skyFogColor(o.position.xy,u.fogColor.rgb,fogDraw,fogEnvironment,true);
    float4 foam=seaFoamModernColor(o,u,t,s,heights);
    return seaUnderSurface(o,u)?foam:skyLocalComposite(foam,o.position.xyz,fogDraw,localVolume,true);
}
fragment float4 sea2_modern_fs_skyfog(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],texturecube<float> reflectionDepth [[texture(14)]],texturecube<float> reflectionBackground [[texture(15)]],texturecube<float> reflectionDepthCoarse [[texture(16)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]],texture2d<float> coastTex [[texture(17)]],depth2d<float> sunNear [[texture(18)]],depth2d<float> sunFar [[texture(19)]],array<depthcube<float>,8> lamps [[texture(28)]]) {
    bool under=seaUnderSurface(o,u);
    if(!under)o.fogColor=seaAngularFog(o,u,fogDraw,fogEnvironment);
    float4 transport=under?float4(0,0,0,1):seaLocalTransport(o,u,fogDraw,localVolume);
    float4 horizonFog=float4(0.f);
    if(!under&&fogDraw.options.x>.5f) {
        float3 horRefl=reflect(-seaNormalize(o.viewToEye),seaNormalize(o.surfaceNormal));
        horRefl.y=max(horRefl.y,.008f);
        horizonFog=float4(skyFogDirectionColor(seaNormalize(horRefl),o.fogColor,fogDraw,fogEnvironment,true),1.f);
    }
    float sunVis=under?1.f:seaSampleSunShadow(o,u,sunNear,sunFar);
    float4 color=sea2ModernColor(o,u,t,bump,reflection,s,scene,sceneDepth,reflectionDepth,reflectionBackground,reflectionDepthCoarse,coastTex,lamps,transport,horizonFog,sunVis);
    return (u.depthRefractionEnabled||under)?color:seaLocalFallback(color,transport);
}
fragment SeaAimOutput sea2_modern_fs_skyfog_aim(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],texturecube<float> reflectionDepth [[texture(14)]],texturecube<float> reflectionBackground [[texture(15)]],texturecube<float> reflectionDepthCoarse [[texture(16)]],constant uint2& identity [[buffer(7)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]],texture2d<float> coastTex [[texture(17)]],depth2d<float> sunNear [[texture(18)]],depth2d<float> sunFar [[texture(19)]],array<depthcube<float>,8> lamps [[texture(28)]]) {
    bool under=seaUnderSurface(o,u);
    if(!under)o.fogColor=seaAngularFog(o,u,fogDraw,fogEnvironment);
    float4 transport=under?float4(0,0,0,1):seaLocalTransport(o,u,fogDraw,localVolume);
    float4 horizonFog=float4(0.f);
    if(!under&&fogDraw.options.x>.5f) {
        float3 horRefl=reflect(-seaNormalize(o.viewToEye),seaNormalize(o.surfaceNormal));
        horRefl.y=max(horRefl.y,.008f);
        horizonFog=float4(skyFogDirectionColor(seaNormalize(horRefl),o.fogColor,fogDraw,fogEnvironment,true),1.f);
    }
    float sunVis=under?1.f:seaSampleSunShadow(o,u,sunNear,sunFar);
    float4 color=sea2ModernColor(o,u,t,bump,reflection,s,scene,sceneDepth,reflectionDepth,reflectionBackground,reflectionDepthCoarse,coastTex,lamps,transport,horizonFog,sunVis);
    return seaAimOutput((u.depthRefractionEnabled||under)?color:seaLocalFallback(color,transport),o,identity);
}
fragment float4 seasun_modern_fs_skyfog(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],texturecube<float> reflection [[texture(9)]],array<sampler,8> s [[sampler(0)]],texture2d<float> cloudFrom [[texture(12)]],texture2d<float> cloudTo [[texture(13)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]],depth2d<float> sceneDepth [[texture(11)]]) {
    o.fogColor=skyFogColor(o.position.xy,u.fogColor.rgb,fogDraw,fogEnvironment,true);
    float4 sun=seaSunModernColor(o,u,t,bump,reflection,s,cloudFrom,cloudTo,sceneDepth);
    return seaUnderSurface(o,u)?sun:skyLocalComposite(sun,o.position.xyz,fogDraw,localVolume,true);
}
fragment float4 sea3_modern_fs_skyfog(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],texture2d<float> cloudFrom [[texture(12)]],texture2d<float> cloudTo [[texture(13)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]],texture2d<float> coastTex [[texture(17)]]) {
    bool under=seaUnderSurface(o,u);
    if(!under)o.fogColor=seaAngularFog(o,u,fogDraw,fogEnvironment);
    float4 transport=under?float4(0,0,0,1):seaLocalTransport(o,u,fogDraw,localVolume);
    float4 color=sea3ModernColor(o,u,t,bump,s,scene,sceneDepth,cloudFrom,cloudTo,coastTex,transport);
    return (u.depthRefractionEnabled||under)?color:seaLocalFallback(color,transport,true);
}
fragment SeaAimOutput sea3_modern_fs_skyfog_aim(SeaO o [[stage_in]],constant SeaU& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],texture3d<float> bump [[texture(8)]],array<sampler,8> s [[sampler(0)]],texture2d<float> scene [[texture(10)]],depth2d<float> sceneDepth [[texture(11)]],constant uint2& identity [[buffer(7)]],texture2d<float> cloudFrom [[texture(12)]],texture2d<float> cloudTo [[texture(13)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]],texture2d<float> coastTex [[texture(17)]]) {
    bool under=seaUnderSurface(o,u);
    if(!under)o.fogColor=seaAngularFog(o,u,fogDraw,fogEnvironment);
    float4 transport=under?float4(0,0,0,1):seaLocalTransport(o,u,fogDraw,localVolume);
    float4 color=sea3ModernColor(o,u,t,bump,s,scene,sceneDepth,cloudFrom,cloudTo,coastTex,transport);
    return seaAimOutput((u.depthRefractionEnabled||under)?color:seaLocalFallback(color,transport,true),o,identity);
}
)MSL";
inline const char* seaShaderSource=seaShaderSourceStorage.c_str();
