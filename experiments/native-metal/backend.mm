#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
extern "C" void StormMetalLandLocation(void*pointer,bool active);
#include <SDL.h>
#include <SDL_metal.h>
#include <simd/simd.h>
#include <array>
#include <bit>
#include <map>
#include <vector>
#include <memory>
#include <functional>
#include <string_view>
#include <cstring>
#include "resources.hpp"
#include "texture_edge_policy.hpp"
#include "anti_tiling_policy.hpp"
#include "anti_tiling_msl.hpp"
#include "fxaa.hpp"
#include "sea_lens.hpp"
#include "underwater_medium.hpp"
#include "ocean_floor.hpp"
#include "shared/sea_camera_medium.hpp"
#include "shared/perf_capture.hpp"
#include "antialiasing.hpp"
#include "scene_msaa.hpp"
#include "metalfx.hpp"
#include "sea_point_shadow.hpp"
#include "sea_shaders.hpp"
#include "sky_fog.hpp"
#include "sky_irradiance.hpp"
#include "authored_sea_fill.hpp"
#include "ship_deck_surface.hpp"
#include "terrain_relief.hpp"
#include "rain_field.hpp"
#include "rain_occlusion.hpp"
#include "particles_shaders.hpp"
#include "particle_atlas_msl.hpp"
#include "particle_presentation.hpp"
#include "caustic_shaders.hpp"
#include "land_shaders.hpp"
#include "island_forest_shaders.hpp"
#include "postprocess_shaders.hpp"
#include "cinematic_shaders.hpp"
#include "cinematic_postfx.hpp"
#include "volumetric_light_shafts.hpp"
#include "aim_volume.hpp"
#include "phonk_ordnance_render.hpp"
#include "cluster_impact_render.hpp"
#include "cluster_impact_preload.hpp"
#include "missile_trail_vfx.hpp"
#include "light_shaft_apertures.hpp"
#include "dynamic_sky.hpp"
#include "solar_shapes_msl.hpp"
#include "volumetric_sky.hpp"
#include "local_weather.hpp"
#include "weather_surface_color.hpp"
#include "frame_arena.hpp"
#include "engine/src/libs/renderer/include/metal_world_effect_bridge.h"
#include "frame_flight.hpp"
#include "ffp_frame_cache.hpp"
#include "ffp_specialization.hpp"
#include "lighting.hpp"
#include "lighting_scene.hpp"
#include "tour_visual_stage.hpp"
#include <bit>
#include "interior_ambient.hpp"
#include "menu_window_room.hpp"
#include "ambient_occlusion_composite.hpp"
#include "indexed_geometry.hpp"
#include "indexed_span_frame_cache.hpp"
#include "draw_visibility.hpp"
#include "resource_submission.hpp"
#include "land_shadow.hpp"
#include "local_light_bounds.hpp"
#include "backend_optimization_cache.hpp"
#include "dev_telemetry.hpp"
#include "texture_material_compat.hpp"
#include "gpu_skinning_bridge.hpp"
#include "world_map_lighting.hpp"
#include "dynamic_sail_native.hpp"
#include "ship_fire_render.hpp"
#include <string>
#include <cstdlib>
#include <chrono>
#include <cwchar>
using namespace sm;
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);
namespace {
const std::string shaders=std::string(storm_metal::solarShapesMSL)+storm_metal::shipDeckSurfaceMSL+storm_metal::particleAtlasMSL+storm_metal::menuWindowRoomMSL+R"MSL(
#include <metal_stdlib>
using namespace metal;
struct V { packed_float4 p; packed_float4 c; packed_float4 uv01; packed_float4 uv23; packed_float4 specular;packed_float4 cameraNormal,cameraPosition; };
struct O { float4 p [[position]]; float4 c; float4 uv01;float4 uv23;float fog; float4 specular;float3 cameraNormal,cameraPosition,cameraReflection,directSun,directPoint,localPosition,landNormal,landDiffuse; };
struct AimReceiverO {float4 color [[color(0)]];float depth [[color(1)]];uint2 identity [[color(2)]];};
struct Stage {uint4 color;uint4 alpha;uint coord;uint textured;uint result;uint transformFlags;uint stochastic;float4 constantColor;float4x4 transform;};
struct U { float4x4 m;float4 viewport;uint transformed;uint baseCoverage;uint alphaTest;float alphaRef;uint specularEnable,hdr;float4 factor;float4 fogColor;float4 fogParams;Stage stages[8];float4 surfaceLight;uint4 depthMode;
 float4 menuWindowSky,menuWindowSun,menuWindowSunColor,airEye,terrainSun;
#ifdef STORM_METAL_SHIP_FIRE_SURFACE
 ShipFireSurface shipFire;
#endif
};
struct RawLandU {float4x4 m,world;float4 materialDiffuse,materialAmbient,materialEmissive,materialSpecular,materialSkyAmbient,sceneAmbient,cameraPosition;float4 skyLight[4];float4 lightDiffuse[8],lightAmbient[8],lightSpecular[8],lightDirection[8],lightPositionRange[8],lightAttenuation[8],lightSpot[8];uint stride,normalOffset,colorOffset,specularOffset,uvOffset,uvCount,hasColor,hasSpecular,lightMask,directionalMask,spotMask,diffuseFromColor,ambientFromColor,specularFromColor,outdoorResponse,authoredAlpha,specularEnable,localViewer,unlit,worldMapLighting;float materialPower,sunCutoffZ;float4 sailEye,bodyRain;};
struct LandPointLight {float4 positionRange,color,attenuation;};
struct LandSampling {float4x4 sunWorld[2],world;float4 point,sunFocusSplits,shadowTexel;uint4 flags;LandPointLight lamps[64];float4 pointSlots[8];float4 pointWeights[2];};
struct SkinU {uint boneCount;uint unlit;uint2 padding;};
struct SkinDepthO {float4 p [[position]];float2 uv;float alpha;};
float4 rawColor(uint q){return float4(float((q>>16)&255),float((q>>8)&255),float(q&255),float((q>>24)&255))/255.;}
float4x4 skinMatrix(const device uchar*p,const device float4x4*palette,constant SkinU&s){uint packed=*(const device uint*)(p+16),a=packed&255u,b=(packed>>8)&255u;float w=*(const device float*)(p+12);float4x4 m=palette[min(a,s.boneCount-1)]*w+palette[min(b,s.boneCount-1)]*(1.-w);m[0].x=-m[0].x;m[1].x=-m[1].x;m[2].x=-m[2].x;m[3].x=-m[3].x;return m;}
O fixedVertex(uint i,const device V* v,constant U& u) {
 O o; float4 p=v[i].p; if(u.transformed) { float w=p.w==0?1:1/p.w; o.p=float4(((p.x-u.viewport.x)/u.viewport.z*2-1)*w,(1-(p.y-u.viewport.y)/u.viewport.w*2)*w,(u.depthMode.x?1-p.z:p.z)*w,w); } else o.p=u.m*float4(p.xyz,1);o.c=v[i].c;o.uv01=v[i].uv01;o.uv23=v[i].uv23;o.specular=v[i].specular;o.cameraNormal=v[i].cameraNormal.xyz;o.cameraPosition=v[i].cameraPosition.xyz;float3 normal=normalize(o.cameraNormal);float3 eye=normalize(o.cameraPosition);o.cameraReflection=2*dot(normal,eye)*normal-eye;
 o.localPosition=p.xyz;o.landNormal=0;o.fog=abs(o.p.w);return o; }
vertex O vs(uint i [[vertex_id]],const device V*v [[buffer(0)]],constant U&u [[buffer(1)]]) {return fixedVertex(i,v,u);}
O rawLitVertex(float3 local,float3 sourceNormal,float4 authored,float4 authoredSpecular,float4 uv01,float4 uv23,constant U&u,constant RawLandU&r,bool vertexSpecular=true) {
 float3 normal=normalize((r.world*float4(sourceNormal,0)).xyz);float4 diffuse=r.diffuseFromColor?authored:r.materialDiffuse,ambient=r.ambientFromColor?authored:r.materialAmbient;if(r.authoredAlpha&32u)diffuse.rgb*=.52f;float3 albedo=max(diffuse.rgb,float3(.001));float3 effAmbient=r.outdoorResponse?max(ambient.rgb,albedo*.38):ambient.rgb;float sky=clamp(normal.y*.5+.5,0.,1.);float ambientFactor=r.worldMapLighting?mix(.32,.75,smoothstep(-.15,.82,normal.y)):(r.outdoorResponse?(.28+.44*sky):((r.authoredAlpha&4u)?(.68+.32*sky):1.));float3 skyAlbedo=(r.authoredAlpha&8u)?(diffuse.rgb*r.materialSkyAmbient.rgb):skyReflectance(r.ambientFromColor?authored.rgb:r.materialSkyAmbient.rgb,diffuse.rgb,r.ambientFromColor!=0,r.skyLight);float3 lighting=r.unlit?(r.outdoorResponse?diffuse.rgb*(r.sceneAmbient.rgb+skyIrradiance(float3(0,1,0),r.skyLight)+r.lightDiffuse[0].rgb):diffuse.rgb):r.materialEmissive.rgb+effAmbient*r.sceneAmbient.rgb*ambientFactor+skyAlbedo*skyIrradiance(normal,r.skyLight),direct=0;
 float3 worldPosition=(r.world*float4(local,1)).xyz;
 const bool room=!r.unlit&&u.menuWindowSky.w>.5f;
 const float roomWeight=room?menuWindowRoomWeight(menuWindowPoint(local.x,local.y,local.z)):0.f;
 lighting*=1.f-roomWeight;
 float4 specularMaterial=r.specularFromColor?authoredSpecular:r.materialSpecular;float3 vertexToEye=r.cameraPosition.xyz-worldPosition,specularLighting=0;for(uint n=0;n<8;n++)if(!r.unlit&&(r.lightMask&(1u<<n))){float attenuation=1.;if(n==0&&(r.directionalMask&1u)){if(r.sunCutoffZ>0.f&&worldPosition.z>=r.sunCutoffZ)continue;attenuation-=roomWeight;}float3 direction;if(r.directionalMask&(1u<<n))direction=normalize(-r.lightDirection[n].xyz);else{direction=r.lightPositionRange[n].xyz-worldPosition;float distance=length(direction),range=max(r.lightPositionRange[n].w,.001f);if(distance>range)continue;float3 a=r.lightAttenuation[n].xyz;float ratio=distance/range,edge=max(0.f,1.f-ratio*ratio);attenuation=(edge*edge)/max(.0001,a.x+a.y*distance+a.z*distance*distance);direction=normalize(direction);if(r.spotMask&(1u<<n)){float rho=dot(normalize(-r.lightDirection[n].xyz),direction);float inner=cos(r.lightSpot[n].x*.5),outer=cos(r.lightSpot[n].y*.5),spot=rho>=inner?1.:rho<=outer?0.:pow(clamp((rho-outer)/max(.000001,inner-outer),0.,1.),r.lightSpot[n].z);attenuation*=spot;}}float signedCosine=dot(normal,direction);float ndotl=max(0.,signedCosine);float response=ndotl;if(r.outdoorResponse&&(r.directionalMask&(1u<<n)))response=((r.authoredAlpha&16u)?.96:.72)*max(0.,(response-.04)/.96);
 // ShipSail draws one two-sided surface. Evaluate direct diffuse for
 // the face the camera sees, blending only at the silhouette to avoid
 // a per-vertex flip on billowing canvas.
 // Retain the result in directSun so the existing shadow path applies.
 if(n==0&&r.sailEye.w>0.f&&(r.directionalMask&1u)){
  float3 eye=r.sailEye.xyz-worldPosition;
  float viewCosine=dot(normal,eye)*rsqrt(max(dot(eye,eye),1.e-8f));
  float front=smoothstep(-.025f,.025f,viewCosine);
  float reverse=max(0.f,-signedCosine);
  response=mix(reverse+r.sailEye.w*ndotl*ndotl,
               ndotl+r.sailEye.w*reverse*reverse,front);
 }
 float3 contribution=attenuation*diffuse.rgb*r.lightDiffuse[n].rgb*response;lighting+=attenuation*ambient.rgb*r.lightAmbient[n].rgb+contribution;if(vertexSpecular&&r.specularEnable&&r.materialPower>0.&&ndotl>0.){float3 eye=r.localViewer?normalize(vertexToEye):normalize(r.cameraPosition.xyz),halfway=normalize(direction+eye);specularLighting+=attenuation*specularMaterial.rgb*r.lightSpecular[n].rgb*pow(max(0.,dot(normal,halfway)),r.materialPower);}if(n==0)direct=contribution;}
 // Keep the entire cloth response upstream of ShipSail's final dye.
 // A post-texture sky lobe would bleach dark canvas at grazing angles.
 if(r.sailEye.w>0.f) {
  float3 toEye=r.sailEye.xyz-worldPosition;
  float cosine=dot(normal,toEye)*rsqrt(max(dot(toEye,toEye),1.e-8f));
  float3 visible=normal*clamp(cosine*8.f,-1.f,1.f);
  // Replace the single-sided sky term; direct light stays in the shadow path.
  lighting+=skyAlbedo*(skyIrradiance(visible,r.skyLight)-skyIrradiance(normal,r.skyLight));
  // Roll off only the lit canvas highlights, before clipping loses folds.
  float peak=max(lighting.r,max(lighting.g,lighting.b));
  float excess=max(0.f,peak-.68f);
  float gain=peak>.68f?(.68f+excess/(1.f+excess*3.15f))/peak:1.f;
  lighting*=gain;direct*=gain;
 }
 // Atlas terrain uses the existing chart skylight response even though its
 // texture pass is unlit. Preserve the upward albedo and darken steep slopes;
 // original miniatures and ship icons keep their baked appearance.
 if(r.unlit&&r.worldMapLighting==2u)lighting*=ambientFactor/.75;
 if(!r.unlit&&(r.authoredAlpha&16u)){
  float worldY=worldPosition.y-r.cameraPosition.w;
  if(worldY<-0.02f){
   float subDepth=max(0.f,-worldY);
   float3 waterAtten=exp(-float3(.34f,.17f,.12f)*subDepth);
   lighting*=waterAtten;
   direct*=waterAtten;
  }
 }
 // Catalogued local lamps are evaluated by fs_landlit at the shaded surface.
 // Doing it here interpolates a large mesh's corner colours into a rectangular
 // blown-out pool around a point lamp.
 O o;o.p=u.m*float4(local,1);o.c=float4(clamp(lighting,0.f,u.hdr?8.f:1.f),(r.authoredAlpha&1u)?authored.a:diffuse.a);o.uv01=uv01;o.uv23=uv23;o.specular=r.unlit?authoredSpecular:float4(clamp(specularLighting,0.f,u.hdr?8.f:1.f),0.);o.cameraNormal=room?sourceNormal:float3(0);o.cameraPosition=room?diffuse.rgb:float3(0);o.cameraReflection=0;o.directSun=direct;o.directPoint=(r.authoredAlpha&2u)?clamp(lighting,0.,1.):float3(0);if(r.authoredAlpha&2u){o.c=authored;o.specular=authoredSpecular;}o.localPosition=local;o.landNormal=normal;o.landDiffuse=diffuse.rgb;
 // Only the named actor model's posed main draw receives this. Soaking
 // darkens fibers over a broad area; new drops leave a softer, short-lived
 // diffuse sheen on exposed shoulders/folds, not a polished skin/cloth shell.
 if(r.bodyRain.y>0.f || r.bodyRain.x>0.f) {
  float shoulder=smoothstep(-.24f,.76f,normal.y);
  float runoff=smoothstep(.07f,1.43f,local.y);
  float uptake=saturate(r.bodyRain.y*(.39f+.29f*runoff+.32f*shoulder)+.27f*r.bodyRain.x*shoulder);
  float3 absorption=mix(float3(1.f),float3(.48f,.52f,.56f),uptake);
  o.c.rgb*=absorption; o.landDiffuse*=absorption; o.directSun*=absorption;
  float3 toEye=r.sailEye.xyz-worldPosition;
  float edge=1.f-saturate(dot(normal,toEye)*rsqrt(max(dot(toEye,toEye),1.e-7f)));
  float film=r.bodyRain.x*(.10f+.90f*shoulder);
  float3 sky=max(r.sceneAmbient.rgb+skyIrradiance(normal,r.skyLight),float3(0.f));
  o.c.rgb+=sky*film*(.045f+.23f*edge*edge);
 }
 o.fog=abs(o.p.w);return o;
}
vertex O vs_landraw(uint i [[vertex_id]],const device uchar*bytes [[buffer(0)]],constant U&u [[buffer(1)]],constant RawLandU&r [[buffer(3)]],constant LandSampling&s [[buffer(4)]]) {
 const device uchar*p=bytes+i*r.stride;float3 local=*(const device packed_float3*)(p);float3 sourceNormal=*(const device packed_float3*)(p+r.normalOffset);float4 authored=r.hasColor?rawColor(*(const device uint*)(p+r.colorOffset)):float4(1),authoredSpecular=r.hasSpecular?rawColor(*(const device uint*)(p+r.specularOffset)):float4(0);
 float4 uv01=0,uv23=0;for(uint n=0;n<min(r.uvCount,4u);n++){float2 q=*(const device packed_float2*)(p+r.uvOffset+n*8);if(n==0)uv01.xy=q;else if(n==1)uv01.zw=q;else if(n==2)uv23.xy=q;else uv23.zw=q;}
 return rawLitVertex(local,sourceNormal,authored,authoredSpecular,uv01,uv23,u,r,true);
}
vertex O vs_skinned(uint i [[vertex_id]],const device uchar*bytes [[buffer(0)]],constant U&u [[buffer(1)]],constant RawLandU&r [[buffer(3)]],const device float4x4*palette [[buffer(4)]],constant SkinU&s [[buffer(5)]],constant LandSampling&ls [[buffer(6)]]) {
 const device uchar*p=bytes+i*44;float4x4 skin=skinMatrix(p,palette,s);float3 local=(skin*float4(*(const device packed_float3*)p,1)).xyz;float3 sourceNormal=(skin*float4(*(const device packed_float3*)(p+20),0)).xyz;float4 authored=rawColor(*(const device uint*)(p+32));
 // Keep one lighting evaluator for rigid and posed geometry. In particular,
 // disabled lighting must not be added again after the authored colour.
 return rawLitVertex(local,sourceNormal,authored,float4(0),
                     float4(*(const device packed_float2*)(p+36),0,0),float4(0),u,r,false);
}
vertex SkinDepthO vs_skin_depth(uint i [[vertex_id]],const device uchar*bytes [[buffer(0)]],constant float4x4&lightWorld [[buffer(6)]],const device float4x4*palette [[buffer(4)]],constant SkinU&s [[buffer(5)]]) {const device uchar*p=bytes+i*44;float4x4 skin=skinMatrix(p,palette,s);SkinDepthO o;o.p=lightWorld*(skin*float4(*(const device packed_float3*)p,1));o.uv=*(const device packed_float2*)(p+36);o.alpha=float((*(const device uint*)(p+32))>>24)/255.;return o;}
float4 arg(uint a,float4 diffuse,float4 current,float4 tex,float4 factor,float4 specular,float4 temporary,float4 stageConstant){float4 r;switch(a&15){case 0:r=diffuse;break;case 1:r=current;break;case 2:r=tex;break;case 3:r=factor;break;case 4:r=specular;break;case 5:r=temporary;break;case 6:r=stageConstant;break;default:r=current;break;}if(a&32)r=float4(r.a);if(a&16)r=1-r;return r;}
float4 op(uint o,float4 a,float4 b,float4 c,float4 diffuse,float4 tex,float4 factor,float4 current){switch(o){case 2:return a;case 3:return b;case 4:return a*b;case 5:return 2*a*b;case 6:return 4*a*b;case 7:return a+b;case 8:return a+b-.5;case 9:return 2*(a+b-.5);case 10:return a-b;case 11:return a+b-a*b;case 12:return mix(b,a,diffuse.a);case 13:return mix(b,a,tex.a);case 14:return mix(b,a,factor.a);case 15:return a+b*(1-tex.a);case 16:return mix(b,a,current.a);case 18:return a+b*a.a;case 19:return a*b+float4(a.a);case 20:return b*(1-a.a)+a;case 21:return (1-a)*b+float4(a.a);case 24:return float4(dot(a.rgb*2-1,b.rgb*2-1));case 25:return a*b+c;case 26:return a*c+b*(1-c);default:return current;}}
#ifdef STORM_METAL_SHIP_FIRE_SURFACE
float3 shipFireMaterialAlbedo(float3 albedo,float4 burn,float3 local){
 if(burn.x==0.f&&burn.y==0.f)return albedo;
 float luminance=dot(albedo,float3(.2126f,.7152f,.0722f));
 float grain=.78f+.44f*shipFireNoise(local*float3(4.1f,1.3f,3.7f));
 float3 charred=(albedo*.055f+float3(luminance*.075f))*grain;
 float3 scorched=mix(albedo,albedo*float3(.58f,.34f,.18f),burn.y*.45f);
 return mix(scorched,charred,burn.x);
}
#endif
)MSL"+std::string(storm_metal::ffpSpecializationMSL)+R"MSL(
float4 shadeFixedFunction(O v,constant U& u,array<texture2d<float>,8> t,array<sampler,8> sam,array<texturecube<float>,8> cubes,float3 fogColor,constant ShipDeckSurface* deck=nullptr,float deckSun=1.f,constant LandSampling* land=nullptr) {
 if(u.menuWindowSky.w>.5f){
  float3 local=v.localPosition;
  const auto p=menuWindowPoint(local.x,local.y,local.z);
  const float weight=menuWindowRoomWeight(p);
  if(weight>0.f){
   // These varyings are free on this mesh (no generated UVs). The CPU
   // expanded and raw vertex routes supply the same local normal and albedo.
   float3 normal=v.cameraNormal;
   normal*=rsqrt(max(dot(normal,normal),1.e-8f));
   const auto n=menuWindowAxes(normal.x,normal.y,normal.z);
   const auto sun=menuWindowAxes(u.menuWindowSun.x,u.menuWindowSun.y,u.menuWindowSun.z);
   const float3 light=u.menuWindowSky.rgb*menuWindowSkylight(p,n)+u.menuWindowSunColor.rgb*menuWindowDirect(p,n,sun);
   v.c.rgb=saturate(v.c.rgb+weight*v.cameraPosition*light);
  }
 }
 // Blend the real shaded land against the existing scene; do not punch
 // full-contrast, screen-aligned holes or run a second atmospheric model.
 float islandOpacity=1.f;
 if(u.depthMode.y){
  float3 range=as_type<float3>(u.depthMode.yzw);
  float z=v.fog*range.x;
  // A conservative bound avoids the per-ray work on nearby terrain.
  if(z*(1.f+range.y+range.z)>.75f){
   float2 ray=((v.p.xy-u.viewport.xy)/u.viewport.zw*2.f-1.f)*range.yz;
   float d2=z*z*(1.f+dot(ray,ray));
   if(d2>.75f*.75f){
    islandOpacity=1.f-smoothstep(.75f,1.f,sqrt(d2));
    if(islandOpacity<=0.f)discard_fragment();
    if(u.baseCoverage&&islandOpacity<1.f){
     // Pre-water foliage has a depth write. A blended pixel would still
     // reject all water behind it; fade its color and depth coverage together.
     // Pixel-stable thresholds have no repeating grid or frame/random phase.
     uint2 pixel=uint2(v.p.xy);
     uint h=pixel.x*0x8da6b343u^pixel.y*0xd8163841u;
     h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
     if(islandOpacity<=(float(h>>8)+.5f)*(1.f/16777216.f))discard_fragment();
     islandOpacity=1.f;
    }
   }
  }
 }
#ifdef STORM_METAL_SHIP_FIRE_SURFACE
 ShipFireEvaluation fire=shipFireEvaluate(v.localPosition,v.landNormal,u.shipFire);float4 burn=fire.surface;float3 fireLighting=fire.irradiance;v.specular.rgb*=1.f-burn.x*.97f;
 v.c.rgb*=1.f-burn.x*.25f;
#else
 const float4 burn=0;
#endif
 const uint stageLimit=is_function_constant_defined(ffpStageCount)?ffpStageCount:8u;
 float4 current=v.c,temporary=0;float baseAlpha=1.f;float3 baseColor=1.f;float2 uv[4]={v.uv01.xy,v.uv01.zw,v.uv23.xy,v.uv23.zw};
 #pragma unroll
 for(uint i=0;i<8;i++){if(i>=stageLimit)break;Stage st=ffpStaticStage(i,u.stages[i]);if(st.color.x==1)break;uint generated=st.coord>>16;uint source=st.coord&65535;float4 coordinate=float4(source<4?uv[source]:float2(0),0,1);if(generated==1)coordinate=float4(v.cameraNormal,1);else if(generated==2)coordinate=float4(v.cameraPosition,1);else if(generated==3)coordinate=float4(v.cameraReflection,1);if(st.transformFlags)coordinate=st.transform*coordinate;uint components=st.transformFlags&15;if((st.transformFlags&256)&&components>=2&&components<=4)coordinate.xyz/=coordinate[components-1];float4 tex=st.textured==2?cubes[i].sample(sam[i],coordinate.xyz):st.textured==1?(st.stochastic?antiTilingSampleNatural(t[i],sam[i],coordinate.xy,0x4b32524fu+st.stochastic):t[i].sample(sam[i],coordinate.xy)):float4(1);if(generated==3&&u.surfaceLight.w<0.f)tex.rgb*=v.c.rgb;
 if(i==0)baseAlpha=tex.a;
#ifdef STORM_METAL_SHIP_FIRE_SURFACE
 if(i==0)tex.rgb=shipFireMaterialAlbedo(tex.rgb,burn,(u.shipFire.fromModel*float4(v.localPosition,1)).xyz);
#endif
 if(i==0&&land&&u.depthMode.y&&abs(v.uv23.x)>.5f)tex.rgb=islandTerrainAlbedo(tex.rgb,v.uv23.xy,v.localPosition,v.landNormal);
 if(i==0)baseColor=tex.rgb;
 if(i==0&&land&&u.terrainSun.w!=0.f){
  v.c.rgb=terrainRelight(v.c.rgb,v.directSun,deckSun,v.landNormal,v.localPosition,coordinate.xy,land->world,v.fog,tex.rgb,u.terrainSun,t[0],sam[0],
                         stageLimit>1u&&ffpStaticStage(1u,u.stages[1]).color.x!=1&&ffpStaticStage(1u,u.stages[1]).textured==1&&(ffpStaticStage(1u,u.stages[1]).coord>>16)==0u,t[1],sam[1],uv[min(ffpStaticStage(1u,u.stages[1]).coord&65535u,3u)]);
  current.rgb=v.c.rgb;
 }
 float4 a=arg(st.color.y,v.c,current,tex,u.factor,v.specular,temporary,st.constantColor),b=arg(st.color.z,v.c,current,tex,u.factor,v.specular,temporary,st.constantColor),c=arg(st.color.w,v.c,current,tex,u.factor,v.specular,temporary,st.constantColor);float4 result=op(st.color.x,a,b,c,v.c,tex,u.factor,current);if(st.alpha.x!=1){a=arg(st.alpha.y,v.c,current,tex,u.factor,v.specular,temporary,st.constantColor);b=arg(st.alpha.z,v.c,current,tex,u.factor,v.specular,temporary,st.constantColor);c=arg(st.alpha.w,v.c,current,tex,u.factor,v.specular,temporary,st.constantColor);result.a=op(st.alpha.x,a,b,c,v.c,tex,u.factor,current).a;}else result.a=current.a;result=clamp(result,float4(0.f),float4(float3(u.hdr&&st.color.x<=7u?8.f:1.f),1.f));if(st.result==5)temporary=result;else current=result;}
 // The alpha combiner is independent from the cutout's physical depth.
 // Legacy flora must not acquire opaque card depth from a detail/lighting
 // stage; use the already sampled base alpha from this exact fragment.
 if(u.alphaTest){const float alpha=u.baseCoverage?baseAlpha:current.a;bool pass=true;switch(u.alphaTest){case 1:pass=false;break;case 2:pass=alpha<u.alphaRef;break;case 3:pass=alpha==u.alphaRef;break;case 4:pass=alpha<=u.alphaRef;break;case 5:pass=alpha>u.alphaRef;break;case 6:pass=alpha!=u.alphaRef;break;case 7:pass=alpha>=u.alphaRef;break;}if(!pass)discard_fragment();}if(u.specularEnable)current.rgb=clamp(current.rgb+v.specular.rgb,0.f,u.hdr?8.f:1.f);if(u.surfaceLight.w>0.)current.rgb*=u.surfaceLight.rgb;
 if(deck)current.rgb=shipSurfaceShade(current.rgb,baseColor,v.localPosition,v.landNormal,v.directSun,deckSun,burn.x,*deck);
#ifdef STORM_METAL_SHIP_FIRE_SURFACE
 current.rgb+=fireLighting*baseColor*(1.f-burn.x*.25f)+float3(2.2f,.55f,.03f)*burn.w;
#endif
 const float3 transmission=airTransmission(u.fogParams,v.fog,v.p.xy,u.viewport,u.airEye);
 current.rgb=throughAir(current.rgb,fogColor,transmission,u.fogParams.w);
 if(u.depthMode.y)current.a=islandOpacity;return current;}
fragment float4 fs(O v [[stage_in]],constant U& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> sam [[sampler(0)]],array<texturecube<float>,8> cubes [[texture(8)]]) {return shadeFixedFunction(v,u,t,sam,cubes,u.fogColor.rgb);}
// Physical atlas trees also contain underwater skirts/seabed. The ordinary
// chart sea does not depth-occlude those surfaces; clip at its actual waterline.
fragment float4 fs_chart(O v [[stage_in]],constant U& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> sam [[sampler(0)]],array<texturecube<float>,8> cubes [[texture(8)]]) {if(v.localPosition.y<0.f)discard_fragment();return shadeFixedFunction(v,u,t,sam,cubes,u.fogColor.rgb);}
fragment float4 fs_solar(O v [[stage_in]],constant U& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> sam [[sampler(0)]],array<texturecube<float>,8> cubes [[texture(8)]],constant float4& directionBlend [[buffer(8)]],texture2d<float> cloudFrom [[texture(16)]],texture2d<float> cloudTo [[texture(17)]]) {
    float4 value=shadeFixedFunction(v,u,t,sam,cubes,u.fogColor.rgb);
    value.rgb*=pow(skySolarTransmission(directionBlend,cloudFrom,cloudTo),1.f/2.2f);
    return value;
}
fragment float4 fs_solar_shape(O v [[stage_in]],constant SolarShapeU&shape [[buffer(10)]],constant float4&directionBlend [[buffer(8)]],texture2d<float>cloudFrom [[texture(16)]],texture2d<float>cloudTo [[texture(17)]],texture2d<float>transmittance [[texture(18)]]){
    return solarShapeColor(v.uv01.xy,v.c.rgb,shape,directionBlend,cloudFrom,cloudTo,transmittance);
}
fragment float4 fs_solar_shape_skyfog(O v [[stage_in]],constant SolarShapeU&shape [[buffer(10)]],constant float4&directionBlend [[buffer(8)]],texture2d<float>cloudFrom [[texture(16)]],texture2d<float>cloudTo [[texture(17)]],texture2d<float>transmittance [[texture(18)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture3d<float>localVolume [[texture(27)]]){
    float4 value=solarShapeColor(v.uv01.xy,v.c.rgb,shape,directionBlend,cloudFrom,cloudTo,transmittance);return skyLocalComposite(value,v.p.xyz,fogDraw,localVolume,true);
}
fragment AimReceiverO fs_aim(O v [[stage_in]],constant U&u [[buffer(1)]],constant uint2&identity [[buffer(7)]],array<texture2d<float>,8>t [[texture(0)]],array<sampler,8>sam [[sampler(0)]],array<texturecube<float>,8>cubes [[texture(8)]]){return {shadeFixedFunction(v,u,t,sam,cubes,u.fogColor.rgb),v.p.z,identity};}
fragment float4 fs_skyfog(O v [[stage_in]],constant U& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> sam [[sampler(0)]],array<texturecube<float>,8> cubes [[texture(8)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]]) {float3 fogColor=skyFogColor(v.p.xy,u.fogColor.rgb,fogDraw,fogEnvironment);float4 value=shadeFixedFunction(v,u,t,sam,cubes,fogColor);if(fogDraw.options.y>.5f)value.rgb=fogColor;return skyLocalComposite(value,v.p.xyz,fogDraw,localVolume);}
fragment AimReceiverO fs_skyfog_aim(O v [[stage_in]],constant U&u [[buffer(1)]],constant uint2&identity [[buffer(7)]],array<texture2d<float>,8>t [[texture(0)]],array<sampler,8>sam [[sampler(0)]],array<texturecube<float>,8>cubes [[texture(8)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]]) {float3 fogColor=skyFogColor(v.p.xy,u.fogColor.rgb,fogDraw,fogEnvironment);return {skyLocalComposite(shadeFixedFunction(v,u,t,sam,cubes,fogColor),v.p.xyz,fogDraw,localVolume),v.p.z,identity};}
fragment float4 fs_solar_skyfog(O v [[stage_in]],constant U& u [[buffer(1)]],array<texture2d<float>,8> t [[texture(0)]],array<sampler,8> sam [[sampler(0)]],array<texturecube<float>,8> cubes [[texture(8)]],constant float4& directionBlend [[buffer(8)]],texture2d<float> cloudFrom [[texture(16)]],texture2d<float> cloudTo [[texture(17)]],constant SkyFogDraw&fogDraw [[buffer(9)]],texture2d<float>fogEnvironment [[texture(26)]],texture3d<float>localVolume [[texture(27)]]) {float3 fogColor=skyFogColor(v.p.xy,u.fogColor.rgb,fogDraw,fogEnvironment);
    float4 value=shadeFixedFunction(v,u,t,sam,cubes,fogColor);
    value.rgb*=pow(skySolarTransmission(directionBlend,cloudFrom,cloudTo),1.f/2.2f);
    return skyLocalComposite(value,v.p.xyz,fogDraw,localVolume,fogDraw.options.y>.5f);
}
struct BridgeU { float4x4 m,view,projection; float4 viewport; uint stride; uint fvf; uint transformed; uint mode; float4 params,smokeLight,softDepth; };
struct GrassU {float4 vc[42];};
struct BridgeGlyph { float x1,y1,x2,y2,u1,v1,u2,v2; uint color; };
// Compact bridge records come from ordinary C structs. Keep atlas vectors
// packed as well; Metal's aligned float4 would otherwise read them 8 bytes
// late and turn sprite batches into screen-sized atlas triangles.
struct BridgeSprite { packed_float3 center; float halfSize; float angle; uint color; packed_float4 uv; };
struct BridgeBillboard {packed_float3 center;float size,angle;uint color,subtexture;};
struct BridgeAdvanced { packed_float3 center; float halfWidth,halfHeight,angle; uint color; packed_float4 uv0,uv1; float frameBlend,addPower; uint closeSmokeDetail; };
struct BridgeGrass { packed_float3 center; uint data; float wx,wz,alpha; };
struct BridgeScreenRect { float x,y,w,h,angle,z,rhw; uint color; float4 uv0,uv1; float uv1Rotation; };
struct BridgeQuad { packed_float3 center,axisX,axisY; float halfWidth,halfHeight; uint color; float4 uv; };
struct BridgeDisc { packed_float3 center; float radius; uint centerColor,edgeColor,segments; };
struct BridgeWakeLine {float x,z,ay,size;};
O bridgeVertex(float4 position,float4 tint,float2 uv,constant U&u,bool transformed){O o;if(transformed){float w=position.w==0?1:1/position.w;o.p=float4(((position.x-u.viewport.x)/u.viewport.z*2-1)*w,(1-(position.y-u.viewport.y)/u.viewport.w*2)*w,(u.depthMode.x?1-position.z:position.z)*w,w);}else o.p=u.m*float4(position.xyz,1);o.c=tint;o.uv01=float4(uv,0,0);o.uv23=0;o.specular=0;o.cameraNormal=0;o.cameraPosition=0;o.cameraReflection=0;o.directSun=0;o.directPoint=0;o.localPosition=position.xyz;o.landNormal=0;o.landDiffuse=0;o.fog=abs(o.p.w);return o;}
float2 bridgeCorner(uint i){constexpr float2 q[6]={float2(-1,-1),float2(-1,1),float2(1,-1),float2(1,-1),float2(-1,1),float2(1,1)};return q[i%6];}
float2 bridgeUV(float2 q,float4 uv){return uv.xy+(q*.5+.5)*uv.zw;}
vertex O bridge_glyph_vs(uint id [[vertex_id]],const device BridgeGlyph*g [[buffer(0)]],constant U&u [[buffer(1)]],constant BridgeU&b [[buffer(2)]]){uint n=id/6;float2 q=bridgeCorner(id);float2 p=mix(float2(g[n].x1,g[n].y1),float2(g[n].x2,g[n].y2),q*.5+.5);return bridgeVertex(float4(p,b.params.x,b.params.y),rawColor(g[n].color),mix(float2(g[n].u1,g[n].v1),float2(g[n].u2,g[n].v2),q*.5+.5),u,true);}
vertex O bridge_sprite_vs(uint id [[vertex_id]],const device BridgeSprite*s [[buffer(0)]],constant U&u [[buffer(1)]],constant BridgeU&b [[buffer(2)]]){uint n=id/6;float2 q=bridgeCorner(id);float sn=sin(s[n].angle),cs=cos(s[n].angle);float2 r=float2(q.x*cs-q.y*sn,q.x*sn+q.y*cs)*s[n].halfSize;float3 p=s[n].center;if(b.mode==1){p.x+=r.x;p.z+=r.y;}else p.xy+=r;return bridgeVertex(float4(p,1),rawColor(s[n].color),bridgeUV(q,s[n].uv),u,false);}
vertex O bridge_billboard_vs(uint id [[vertex_id]],const device BridgeBillboard*s [[buffer(0)]],constant U&u [[buffer(1)]],constant BridgeU&b [[buffer(2)]]){
 uint n=id/6;float2 q=bridgeCorner(id);float sn=sin(s[n].angle),cs=cos(s[n].angle);
 float2 r=float2(q.x*cs+q.y*sn,-q.x*sn+q.y*cs)*s[n].size*float2(b.params.z,b.params.w);
 float4 viewCenter=b.view*float4(s[n].center,1);viewCenter.xy+=r;
 uint ax=max(uint(b.params.x),1u),ay=max(uint(b.params.y),1u),cell=s[n].subtexture;
 float2 uv=(float2(cell%ax,(cell/ax)%ay)+float2(q.x*.5+.5,.5-q.y*.5))/float2(ax,ay);
 O o={};o.p=b.projection*viewCenter;o.c=rawColor(s[n].color);o.uv01=float4(uv,0,0);
 o.fog=abs(o.p.w);
 return o;
}
struct AdvancedParticleOut {
 float4 p [[position]];
 float4 color,uv;
 float4 rect0 [[flat]],rect1 [[flat]];
 float4 frameAddQuality [[flat]];
 float4 smokeLight [[flat]];
 float4 softDepth [[flat]];
};
vertex AdvancedParticleOut bridge_advanced_vs(uint id [[vertex_id]],const device BridgeAdvanced*sprites [[buffer(0)]],constant BridgeU&b [[buffer(2)]]) {
 const device BridgeAdvanced&s=sprites[id/6];float2 q=bridgeCorner(id),f=q*.5f+.5f;
 float sn=sin(s.angle),cs=cos(s.angle);float2 size=q*float2(s.halfWidth,s.halfHeight);
 float4 center=b.view*float4(s.center,1);center.xy+=float2(size.x*cs-size.y*sn,size.x*sn+size.y*cs);
 AdvancedParticleOut o;o.p=b.projection*center;o.color=rawColor(s.color);o.rect0=s.uv0;o.rect1=s.uv1;
 o.uv=float4(mix(o.rect0.xw,o.rect0.zy,f),mix(o.rect1.xw,o.rect1.zy,f));
 o.frameAddQuality=float4(saturate(s.frameBlend),saturate(s.addPower),b.params.x,b.params.y*float(s.closeSmokeDetail));
 // Undo the billboard spin: the light map is painted in the sprite's own frame.
 float2 toward=b.smokeLight.xy;
 o.smokeLight=float4(toward.x*cs+toward.y*sn,toward.y*cs-toward.x*sn,b.smokeLight.z,b.smokeLight.w*step(.5f,o.frameAddQuality.y));
 o.softDepth=float4(b.softDepth.xyz,1.f/clamp(min(s.halfWidth,s.halfHeight)*.5f,.12f,2.5f));
 return o;
}
// Light map of the redrawn atlas: extra light from the right (r), from the top
// (g) and from everywhere (b, zero for anything that is not smoke).
float3 particleSmokeShade(AdvancedParticleOut o,texture2d<float>map,sampler s,float coverage){
 // Stay inside the cell: every other cell carries an empty light map.
 const float2 e=float2(1.f/512.f);
 const float3 a=map.sample(s,clamp(o.uv.xy,min(o.rect0.xy,o.rect0.zw)+e,max(o.rect0.xy,o.rect0.zw)-e)).rgb;
 const float3 b=map.sample(s,clamp(o.uv.zw,min(o.rect1.xy,o.rect1.zw)+e,max(o.rect1.xy,o.rect1.zw)-e)).rgb,m=mix(b,a,o.frameAddQuality.x);
 if(m.b<.04f)return float3(1.f);
 const float2 side=(m.rg*255.f-128.f)/127.f;
 const float around=saturate((m.b-.157f)*1.186f);
 const float through=saturate(o.smokeLight.z);
 float lit=.74f+.42f*around+.62f*dot(side,o.smokeLight.xy)-.10f*o.smokeLight.z;
 lit+=.38f*through*through*(1.f-coverage);
 lit=mix(1.f,clamp(lit,.38f,1.38f),o.smokeLight.w);
 return lit*mix(float3(.93f,.97f,1.04f),float3(1.03f,1.f,.965f),saturate(lit*1.1f-.35f));
}
// Fade where the sprite would cut through a hull, a mast or a rock.
float particleSoftEdge(AdvancedParticleOut o,texture2d<float>depth){
 if(o.softDepth.z<.5f)return 1.f;
 const float scene=o.softDepth.y/(depth.read(uint2(o.p.xy)).r-o.softDepth.x),mine=o.softDepth.y/(o.p.z-o.softDepth.x);
 return isfinite(scene)&&scene>0.f?smoothstep(0.f,1.f,(scene-mine)*o.softDepth.w):1.f;
}
float4 shadeAdvanced(AdvancedParticleOut o,array<texture2d<float>,8>t,array<sampler,8>s,texture2d<float>depth){
 float2 dx0=dfdx(o.uv.xy),dy0=dfdy(o.uv.xy),dx1=dfdx(o.uv.zw),dy1=dfdy(o.uv.zw);
 float4 a,b;
 if(o.frameAddQuality.z>.5f){
  if(o.frameAddQuality.w>.5f) {
   particleClosePair(t[0],s[0],s[1],o.uv,o.rect0,o.rect1,dx0,dy0,dx1,dy1,a,b);
  }else{
   a=particleAtlasSample(t[0],s[0],o.uv.xy,o.rect0,dx0,dy0);
   b=particleAtlasSample(t[1],s[1],o.uv.zw,o.rect1,dx1,dy1);
  }
 }else{
  a=t[0].sample(s[0],o.uv.xy);a.rgb*=a.a;
  b=t[1].sample(s[1],o.uv.zw);b.rgb*=b.a;
 }
 float4 source=mix(b,a,o.frameAddQuality.x);
 if(source.a<=0.f)return float4(0.f);
 // The original 512 px atlas ships an ordinary normal map in this slot.
 if(o.smokeLight.w>0.f&&t[3].get_width()>=2048u)source.rgb*=particleSmokeShade(o,t[3],s[0],source.a);
 source*=o.color.a*particleSoftEdge(o,depth);
 return saturate(float4(source.rgb*o.color.rgb,source.a*o.frameAddQuality.y));
}
fragment float4 bridge_advanced_fs(AdvancedParticleOut o [[stage_in]],array<texture2d<float>,8>t [[texture(0)]],array<sampler,8>s [[sampler(0)]],texture2d<float>sceneDepth [[texture(28)]]){return shadeAdvanced(o,t,s,sceneDepth);}
fragment AimReceiverO bridge_advanced_fs_aim(AdvancedParticleOut o [[stage_in]],constant uint2&identity [[buffer(7)]],array<texture2d<float>,8>t [[texture(0)]],array<sampler,8>s [[sampler(0)]],texture2d<float>sceneDepth [[texture(28)]]){return {shadeAdvanced(o,t,s,sceneDepth),o.p.z,identity};}
fragment float4 bridge_advanced_fs_skyfog(AdvancedParticleOut o [[stage_in]],array<texture2d<float>,8>t [[texture(0)]],array<sampler,8>s [[sampler(0)]],texture2d<float>sceneDepth [[texture(28)]],constant SkyFogDraw&draw [[buffer(9)]],texture3d<float>volume [[texture(27)]]){return skyLocalComposite(shadeAdvanced(o,t,s,sceneDepth),o.p.xyz,draw,volume);}
fragment AimReceiverO bridge_advanced_fs_skyfog_aim(AdvancedParticleOut o [[stage_in]],constant uint2&identity [[buffer(7)]],array<texture2d<float>,8>t [[texture(0)]],array<sampler,8>s [[sampler(0)]],texture2d<float>sceneDepth [[texture(28)]],constant SkyFogDraw&draw [[buffer(9)]],texture3d<float>volume [[texture(27)]]){return {skyLocalComposite(shadeAdvanced(o,t,s,sceneDepth),o.p.xyz,draw,volume),o.p.z,identity};}
vertex O bridge_grass_vs(uint id [[vertex_id]],const device BridgeGrass*g [[buffer(0)]],constant U&u [[buffer(1)]],constant GrassU&b [[buffer(2)]]){uint n=id/6;float2 q=bridgeCorner(id),offset=q*.5+.5;float4 params=rawColor(g[n].data);uint angle=min(uint(params.z*b.vc[40].x),15u),tile=min(uint(params.w*b.vc[40].x),15u);float3 ang=b.vc[angle].xyz,wa=float3(g[n].wx,g[n].wz,g[n].alpha);float light=clamp(-dot(wa.xy,b.vc[36].xy),b.vc[40].y,b.vc[40].z);light=(light*b.vc[39].x+ang.z*b.vc[40].w)*offset.y*b.vc[39].y;float2 size=params.xy*b.vc[41].xy+b.vc[41].zw;float2 xz=g[n].center.xz*b.vc[38].w-ang.xy*size.x*(offset.x+b.vc[40].y)+wa.xy*offset.y;float y=g[n].center.y*b.vc[38].w+sqrt(abs(size.y-dot(wa.xy,wa.xy)))*offset.y;O o={};o.p=xz.x*b.vc[32]+y*b.vc[33]+xz.y*b.vc[34]+b.vc[35];o.c=float4(saturate(b.vc[37].xyz+b.vc[38].xyz*light),g[n].alpha);o.uv01=float4(b.vc[16+tile].xy+offset*b.vc[39].zw,0,0);o.fog=abs(o.p.w);return o;}
vertex O bridge_screen_vs(uint id [[vertex_id]],const device BridgeScreenRect*r [[buffer(0)]],constant U&u [[buffer(1)]]){uint n=id/6;float2 q=bridgeCorner(id),corner=q*.5+.5,halfExtent=float2(r[n].w,r[n].h)*.5;float sn=sin(r[n].angle),cs=cos(r[n].angle);float2 d=(corner-.5f)*float2(r[n].w,r[n].h),p=float2(r[n].x,r[n].y)+halfExtent+float2(d.x*cs-d.y*sn,d.x*sn+d.y*cs);float2 uc=r[n].angle!=0.0f?float2(1.0f-corner.x,corner.y):corner;float2 uv0=r[n].uv0.xy+uc*r[n].uv0.zw,uv1=r[n].uv1.xy+uc*r[n].uv1.zw;float s1=sin(r[n].uv1Rotation),c1=cos(r[n].uv1Rotation),dx=uv1.x-.5f,dy=uv1.y;uv1=float2(dx*c1+dy*s1+.5f,-dx*s1+dy*c1);O o=bridgeVertex(float4(p,r[n].z,r[n].rhw),rawColor(r[n].color),uv0,u,true);o.uv01=float4(uv0,uv1);return o;}
vertex O bridge_quad_vs(uint id [[vertex_id]],const device BridgeQuad*qv [[buffer(0)]],constant U&u [[buffer(1)]]){uint n=id/6;float2 q=bridgeCorner(id);float3 p=qv[n].center+qv[n].axisX*q.x*qv[n].halfWidth+qv[n].axisY*q.y*qv[n].halfHeight;return bridgeVertex(float4(p,1),rawColor(qv[n].color),bridgeUV(q,qv[n].uv),u,false);}
vertex O bridge_disc_vs(uint id [[vertex_id]],const device BridgeDisc*d [[buffer(0)]],constant U&u [[buffer(1)]]){uint n=id/3,corner=id%3,segments=max(d[0].segments,3u);float angle=6.28318530718*float(n+(corner==2))/float(segments);float3 p=d[0].center;if(corner)p.xz+=float2(cos(angle),sin(angle))*d[0].radius;return bridgeVertex(float4(p,1),rawColor(corner?d[0].edgeColor:d[0].centerColor),float2(.5)+(p.xz-d[0].center.xz)/max(.0001,d[0].radius)*.5,u,false);}
vertex O bridge_wake_vs(uint id [[vertex_id]],const device BridgeWakeLine*l [[buffer(0)]],constant U&u [[buffer(1)]],constant BridgeU&b [[buffer(2)]]){uint i=id/2;bool right=id&1;float f=float(i+1)/float(max(b.mode,1u));float k=b.params.w*pow(f,.4)*l[i].size,dx=cos(l[i].ay)*k,dz=-sin(l[i].ay)*k;float3 p=float3(l[i].x+(right?dx:-dx),b.params.x,l[i].z+(right?dz:-dz));float fade=b.mode>1?1-pow(float(i)/float(b.mode-1),.3):1;return bridgeVertex(float4(p,1),float4(clamp(b.params.z*fade/255.,0.,1.)),float2(right?1.:0.,b.params.y+f),u,false);}
vertex O bridge_compact_vs(uint id [[vertex_id]],const device uchar*bytes [[buffer(0)]],constant U&u [[buffer(1)]],constant BridgeU&b [[buffer(2)]]){
 const device uchar*p=bytes+id*b.stride;uint off=0;float4 position;
 if((b.fvf&0x400e)==4){position=*(const device packed_float4*)p;off=16;}
 else{position=float4(*(const device packed_float3*)p,1);off=12;}
 float4 tint=1,specular=0;if(b.fvf&0x10)off+=12;
 if(b.fvf&0x40){tint=rawColor(*(const device uint*)(p+off));off+=4;}
 if(b.fvf&0x80){specular=rawColor(*(const device uint*)(p+off));off+=4;}
 float2 uv[4]={float2(0),float2(0),float2(0),float2(0)};
 for(uint i=0;i<min((b.fvf>>8)&15u,4u);++i){uv[i]=*(const device packed_float2*)(p+off);off+=8;}
 O o=bridgeVertex(position,tint,uv[0],u,(b.fvf&0x400e)==4);
 o.uv01=float4(uv[0],uv[1]);o.uv23=float4(uv[2],uv[3]);o.specular=specular;return o;
}
)MSL"+std::string(storm_metal::rain::shader);
struct Vertex {float p[4],c[4],uv[8],specular[4],cameraNormal[4],cameraPosition[4];};
static_assert(sizeof(Vertex)==112,"dynamic sky and fixed-function vertex layouts must remain identical");
struct BridgeGlyph {float x1,y1,x2,y2,u1,v1,u2,v2;uint32_t color;};
struct BridgeSprite {float center[3],halfSize,angle;uint32_t color;float uv[4];};
struct BridgeBillboard {float center[3],size,angle;uint32_t color,subtexture;};
struct BridgeAdvanced {float center[3],halfWidth,halfHeight,angle;uint32_t color;float uv0[4],uv1[4],frameBlend,addPower;uint32_t closeSmokeDetail;};
struct BridgeGrass {float center[3];uint32_t data;float wx,wz,alpha;};
struct GrassUniform {simd_float4 vc[42];};
struct ForestDeformUniform {simd_float4x4 world;simd_float4 wind;uint32_t vertexCount,instanceCount,padding[2]{};};
static_assert(sizeof(ForestDeformUniform)==96);
struct BridgeScreenRect {float x,y,w,h,angle,z,rhw;uint32_t color;float uv0[4],uv1[4],uv1Rotation;};
struct BridgeQuad {float center[3],axisX[3],axisY[3],halfWidth,halfHeight;uint32_t color;float uv[4];};
struct BridgeDisc {float center[3],radius;uint32_t centerColor,edgeColor,segments;};
struct BridgeWake {float origin[3];const void*centerline;uint32_t points;float y,baseV,alpha,speedScale;};
struct BridgeOceanVertex {float x,z,windX,windZ,shoal,rain,storm,overcast;};
struct BridgeOceanParams {float time,cameraX,cameraY,cameraZ,sunX,sunY,sunZ,dayFactor,baseAlpha,seaSizeX,seaSizeZ,worldSpan;uint32_t cellsX,cellsZ,passMode,flags;};
static_assert(sizeof(BridgeGlyph)==36&&sizeof(BridgeSprite)==40&&sizeof(BridgeBillboard)==28&&sizeof(BridgeAdvanced)==72&&sizeof(BridgeGrass)==28);
static_assert(sizeof(BridgeScreenRect)==68&&sizeof(BridgeQuad)==64&&sizeof(BridgeDisc)==28&&sizeof(BridgeWake)==48&&sizeof(BridgeOceanVertex)==32&&sizeof(BridgeOceanParams)==64);
struct Stage {simd_uint4 color,alpha;uint32_t coord,textured,result,transformFlags,stochastic;simd_float4 constantColor;simd_float4x4 transform;};
struct Uniform {simd_float4x4 m;simd_float4 viewport;uint32_t transformed,baseCoverage,alphaTest;float alphaRef;uint32_t specularEnable,hdr;simd_float4 factor,fogColor,fogParams;Stage stages[8];simd_float4 surfaceLight;simd_uint4 depthMode;simd_float4 menuWindowSky,menuWindowSun,menuWindowSunColor,airEye,terrainSun;};
struct ShipFireMaterialUniform {Uniform base;storm_metal::ShipFireSurfaceUniform surface;};
static_assert(sizeof(Uniform)==1424&&sizeof(ShipFireMaterialUniform)==3104);
struct RawLandUniform {simd_float4x4 m,world;simd_float4 materialDiffuse,materialAmbient,materialEmissive,materialSpecular,materialSkyAmbient,sceneAmbient,cameraPosition;simd_float4 skyLight[4];simd_float4 lightDiffuse[8],lightAmbient[8],lightSpecular[8],lightDirection[8],lightPositionRange[8],lightAttenuation[8],lightSpot[8];uint32_t stride,normalOffset,colorOffset,specularOffset,uvOffset,uvCount,hasColor,hasSpecular,lightMask,directionalMask,spotMask,diffuseFromColor,ambientFromColor,specularFromColor,outdoorResponse,authoredAlpha,specularEnable,localViewer,unlit,worldMapLighting;float materialPower,sunCutoffZ;simd_float4 sailEye,bodyRain;};
// Keep the host and embedded Metal cloth camera aligned.
static_assert(offsetof(RawLandUniform,sailEye)==1296&&offsetof(RawLandUniform,bodyRain)==1312&&sizeof(RawLandUniform)==1328);
struct SkinUniform {uint32_t boneCount,unlit,padding[2];};
simd_float4 color(uint32_t c){return {(c>>16&255)/255.f,(c>>8&255)/255.f,(c&255)/255.f,(c>>24)/255.f};}
simd_float3 stableSunDirection(simd_float3 direction){
 // One angular cell is 2*pi/32768 radians. Its maximum directional error
 // moves a caster less than half a texel across the current 160-unit shadow
 // depth at the finest cascade's 32/512-unit texel. Snap the actual sun, not
 // merely its cache key, so lighting and shadow rays consume the same state.
 const double dx=direction.x,dy=direction.y,dz=direction.z,horizontal=std::hypot(dx,dz),length=std::hypot(horizontal,dy);if(!std::isfinite(length)||length<.001)return direction;
 constexpr double step=6.2831853071795864769/32768.;
 const int rawAzimuth=int(std::round(std::atan2(dz,dx)/step)),azimuth=(rawAzimuth+32768)%32768;
 const int elevation=int(std::round(std::atan2(dy,horizontal)/step));
 if(elevation>=8192)return {0,1,0};if(elevation<=-8192)return {0,-1,0};
 const double y=elevation*step,x=azimuth*step,r=std::cos(y);
 return simd_make_float3(float(r*std::cos(x)),float(std::sin(y)),float(r*std::sin(x)));
}
struct Declaration:storm_render::VertexLayout {std::vector<storm_render::VertexElement> elements;explicit Declaration(const storm_render::VertexElement*p){for(int i=0;i<32;i++){elements.push_back(p[i]);if(p[i].Stream==255)break;}} storm_render::Result GetDeclaration(storm_render::VertexElement*p,uint32_t*n)override{if(!n)return storm_render::result::invalidCall;if(p){if(*n<elements.size())return storm_render::result::invalidCall;memcpy(p,elements.data(),elements.size()*sizeof(*p));}*n=elements.size();return storm_render::result::ok;}};
enum class ProgramKind:uint32_t {None=0,Particles=10,Caustic=11,Grass=12,Worldmap=13,Postprocess=14};
struct LandUniform {simd_float4 vc[256];uint32_t stride;};
static SeaShaderKind seaProgramKind(const storm_render::Program*p){const auto kind=p?uint32_t(p->kind):0u;return kind<=4?SeaShaderKind(kind):SeaShaderKind::None;}
static ProgramKind generalProgramKind(const storm_render::Program*p){const auto kind=p?uint32_t(p->kind):0u;return kind>=10?ProgramKind(kind):ProgramKind::None;}
// Optional diagnostic evidence, buffered until device teardown. Ordinary clients
// keep this disabled; frame IDs follow queue submission, including sync splits.
struct FrameTrace {
 FILE *output=nullptr;
 uint64_t sequence=0;
 struct Frame {uint64_t id,draws,vertices,buffers,bytes,sails,animated,sea,gpuMemory,sky,points;double drawableWait,gpuWait;};
 struct Command {uint64_t frame;double begin,end;int status;};
 std::vector<Frame> frames;
 std::vector<Command> commands;
 std::array<uint64_t,7> previous{};
 double previousDrawable=0,previousWait=0;
 FrameTrace(){const char*path=getenv("STORM_METAL_FRAME_TRACE");if(path&&path[0]=='/'){output=fopen(path,"wx");if(!output)fprintf(stderr,"[StormMetal] frame trace open failed\n");}}
 ~FrameTrace(){if(output)flush();}
 bool flush(){if(!output)return false;fprintf(output,"record,frame,draws,vertices,buffers,upload_bytes,sails,animated,gpu_memory,drawable_wait_ms,gpu_wait_ms,gpu_start_s,gpu_end_s,status,sea_draws,sky_current,shadow_cubes_complete\n");for(const auto&f:frames)fprintf(output,"frame,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%.9f,%.9f,,,,%llu,%llu,%llu\n",f.id,f.draws,f.vertices,f.buffers,f.bytes,f.sails,f.animated,f.gpuMemory,f.drawableWait,f.gpuWait,f.sea,f.sky,f.points);for(const auto&c:commands)fprintf(output,"command,%llu,,,,,,,,,,%.9f,%.9f,%d,,,\n",c.frame,c.begin,c.end,c.status);const bool okay=!ferror(output);const int closed=fclose(output);output=nullptr;return okay&&closed==0;}
 void present(std::array<uint64_t,7> current,uint64_t memory,uint64_t sky,uint64_t points,double drawable,double wait){if(!output)return;if(frames.size()>=10000){fprintf(stderr,"[StormMetal] frame trace capacity exceeded\n");return;}auto delta=current;for(size_t i=0;i<delta.size();++i)delta[i]-=previous[i];frames.push_back({sequence++,delta[0],delta[1],delta[2],delta[3],delta[4],delta[5],delta[6],memory,sky,points,drawable-previousDrawable,wait-previousWait});previous=current;previousDrawable=drawable;previousWait=wait;}
 void completed(id<MTLCommandBuffer> command,uint64_t frame){if(output&&commands.size()<30000)commands.push_back({frame,command.GPUStartTime,command.GPUEndTime,int(command.status)});}
};
struct FrameProfile {
 FrameTrace trace;uint64_t traceAnimated=0,traceMemory=0,traceSea=0,traceSky=0,tracePoints=0;
 bool enabled=false;uint64_t frames=0,inactive=0,draws=0,vertices=0,buffers=0,bytes=0,readbacks=0,syncs=0,gpuValid=0,gpuMissing=0,cacheHits=0,litCacheHits=0,dynamicCacheHits=0,cacheSavedBytes=0,rawOutdoorDraws=0,rawOutdoorVertices=0,rawSailDraws=0,rawSailVertices=0,rawWorldDraws=0,rawWorldVertices=0,rawShadowDraws=0,rawShadowVertices=0,rawUnlitDraws=0,rawUnlitVertices=0,legacyUnlitCpuDraws=0,legacyUnlitCpuVertices=0,legacyShadowDraws=0,legacyShadowVertices=0,legacy3DDraws=0,legacy3DVertices=0;double frameMs=0,drawableMs=0,waitMs=0,gpuMs=0,frameMinMs=0;uint64_t slowFrames=0;
 struct ConversionSample {uint64_t vertexRevision,indexRevision;std::array<uint64_t,8> parts;};
 std::map<FFPFrameCache::Key,ConversionSample> conversionSamples;
 uint64_t conversionMisses[3]{},conversionCold[3]{},conversionChanges[3][10]{},conversionEvicted[3]{},conversionBypass[3][8]{};
 double conversionMs[3]{},persistentAllocMs=0;
 void conversion(const FFPFrameCache::Key&key,const std::array<uint64_t,8>&parts,unsigned kind,bool hit){
  auto identity=key;identity[1]=identity[3]=0;identity[13]=kind;auto previous=conversionSamples.find(identity);
  if(!hit){++conversionMisses[kind];if(previous==conversionSamples.end())++conversionCold[kind];else{bool changed=false;const auto&old=previous->second;const bool revisions[]={old.vertexRevision!=key[1],old.indexRevision!=key[3]};for(unsigned i=0;i<2;++i)if(revisions[i]){++conversionChanges[kind][i];changed=true;}for(unsigned i=0;i<8;++i)if(old.parts[i]!=parts[i]){++conversionChanges[kind][i+2];changed=true;}if(!changed)++conversionEvicted[kind];}}
  if(previous==conversionSamples.end()&&conversionSamples.size()>=8192)conversionSamples.clear();
  conversionSamples[identity]={key[1],key[3],parts};
 }
 std::chrono::steady_clock::time_point last{};
 static double now(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
 void commandComplete(id<MTLCommandBuffer> buffer,uint64_t frame){if(!enabled)return;trace.completed(buffer,frame);double begin=buffer.GPUStartTime,end=buffer.GPUEndTime;if(begin>0&&end>=begin&&std::isfinite(begin)&&std::isfinite(end)){gpuMs+=(end-begin)*1000;++gpuValid;}else ++gpuMissing;}
 void present(bool active){if(!enabled)return;if(trace.output){trace.present({draws,vertices,buffers,bytes,rawSailDraws,traceAnimated,traceSea},traceMemory,traceSky,tracePoints,drawableMs,waitMs);return;}if(!active)++inactive;auto current=std::chrono::steady_clock::now();if(last.time_since_epoch().count()){const double deltaMs=std::chrono::duration<double,std::milli>(current-last).count();frameMs+=deltaMs;if(frameMinMs<=0||deltaMs<frameMinMs)frameMinMs=deltaMs;if(deltaMs>=20.)++slowFrames;}last=current;if(++frames<120)return;
  fprintf(stderr,"[StormMetal profile] frames=%llu inactive=%llu wall=%.2fms minWall=%.2fms slow20=%llu drawableWait=%.2fms gpuWait=%.2fms gpu=%.2fms gpuValid=%llu gpuMissing=%llu draws=%.1f vertices=%.0f buffers=%.1f uploadMB=%.2f cacheHits=%.1f litCacheHits=%.1f dynamicCacheHits=%.1f rawOutdoorDraws=%.1f rawOutdoorVertices=%.0f rawSailDraws=%.1f rawSailVertices=%.0f rawWorldDraws=%.1f rawWorldVertices=%.0f rawShadowDraws=%.1f rawShadowVertices=%.0f rawUnlitDraws=%.1f rawUnlitVertices=%.0f legacyUnlitCpuDraws=%.1f legacyUnlitCpuVertices=%.0f legacyShadowDraws=%.1f legacyShadowVertices=%.0f legacy3DDraws=%.1f legacy3DVertices=%.0f cacheSavedMB=%.2f readbacks=%llu syncs=%llu (per-frame averages; includes menu/loading/inactive time, not gameplay FPS)\n",frames,inactive,frameMs/frames,frameMinMs,slowFrames,drawableMs/frames,waitMs/frames,gpuMs/frames,gpuValid,gpuMissing,double(draws)/frames,double(vertices)/frames,double(buffers)/frames,double(bytes)/frames/1048576,double(cacheHits)/frames,double(litCacheHits)/frames,double(dynamicCacheHits)/frames,double(rawOutdoorDraws)/frames,double(rawOutdoorVertices)/frames,double(rawSailDraws)/frames,double(rawSailVertices)/frames,double(rawWorldDraws)/frames,double(rawWorldVertices)/frames,double(rawShadowDraws)/frames,double(rawShadowVertices)/frames,double(rawUnlitDraws)/frames,double(rawUnlitVertices)/frames,double(legacyUnlitCpuDraws)/frames,double(legacyUnlitCpuVertices)/frames,double(legacyShadowDraws)/frames,double(legacyShadowVertices)/frames,double(legacy3DDraws)/frames,double(legacy3DVertices)/frames,double(cacheSavedBytes)/frames/1048576,readbacks,syncs);
  const char*kinds[]={"unlit","lit","dynamic"};for(unsigned kind=0;kind<3;++kind){fprintf(stderr,"[StormMetal FFP] kind=%s cpu=%.3fms misses=%.1f cold=%.1f unresident=%.1f changes(vb,ib,mode,basis,material,ambient,sun,points,position,state)=",kinds[kind],conversionMs[kind]/frames,double(conversionMisses[kind])/frames,double(conversionCold[kind])/frames,double(conversionEvicted[kind])/frames);for(unsigned i=0;i<10;++i)fprintf(stderr,"%s%.1f",i?",":"",double(conversionChanges[kind][i])/frames);fprintf(stderr," bypass(unbound,expanded,locked,alpha,generated,special,position,dynamicVB)=");for(unsigned i=0;i<8;++i)fprintf(stderr,"%s%.1f",i?",":"",double(conversionBypass[kind][i])/frames);fprintf(stderr,"\n");}fprintf(stderr,"[StormMetal FFP] persistentAllocation=%.3fms\n",persistentAllocMs/frames);
  memset(conversionMisses,0,sizeof(conversionMisses));memset(conversionCold,0,sizeof(conversionCold));memset(conversionEvicted,0,sizeof(conversionEvicted));memset(conversionChanges,0,sizeof(conversionChanges));memset(conversionBypass,0,sizeof(conversionBypass));memset(conversionMs,0,sizeof(conversionMs));persistentAllocMs=0;
  frames=inactive=draws=vertices=buffers=bytes=readbacks=syncs=gpuValid=gpuMissing=cacheHits=litCacheHits=dynamicCacheHits=cacheSavedBytes=rawOutdoorDraws=rawOutdoorVertices=rawSailDraws=rawSailVertices=rawWorldDraws=rawWorldVertices=rawShadowDraws=rawShadowVertices=rawUnlitDraws=rawUnlitVertices=legacyUnlitCpuDraws=legacyUnlitCpuVertices=legacyShadowDraws=legacyShadowVertices=legacy3DDraws=legacy3DVertices=0;frameMs=drawableMs=waitMs=gpuMs=frameMinMs=0;slowFrames=0;
 }
};
// Process-local shadow/geometry cache keys only. Use libc++'s word-wise
// hash for the full skinning palette instead of serial byte multiplies.
uint64_t hashBytes(const void*data,size_t size){
 return size ? std::hash<std::string_view>{}({static_cast<const char*>(data), size}) : 0;
}
// Diagnostic-only capture: start between frames so every captured command
// buffer is created and committed inside the native Metal capture interval.
struct GPUFrameCapture {
 std::string path;unsigned seaFrames=0;bool seaDrawn=false,active=false;
 GPUFrameCapture(){const char*value=std::getenv("STORM_METAL_GPU_CAPTURE");if(value&&*value)path=value;}
 void stop(const char*reason){if(!active)return;[[MTLCaptureManager sharedCaptureManager] stopCapture];active=false;fprintf(stderr,"[StormMetal capture] %s: %s\n",reason,path.c_str());path.clear();}
 void present(id<MTLCommandQueue> queue){
  if(active){stop(seaDrawn?"sea frame captured":"frame captured without sea");path.clear();}
  else if(!path.empty()&&seaDrawn&&++seaFrames>=120){
   auto*manager=[MTLCaptureManager sharedCaptureManager];
   NSString*filename=[NSString stringWithUTF8String:path.c_str()];
   if(!filename.isAbsolutePath||![filename.pathExtension isEqualToString:@"gputrace"]||[[NSFileManager defaultManager] fileExistsAtPath:filename]){
    fprintf(stderr,"[StormMetal capture] requires an unused absolute .gputrace path\n");path.clear();
   }else if(manager.isCapturing||![manager supportsDestination:MTLCaptureDestinationGPUTraceDocument]){
    fprintf(stderr,"[StormMetal capture] unavailable (set MTL_CAPTURE_ENABLED=1; no other capture may be active)\n");path.clear();
   }else{
    auto*descriptor=[MTLCaptureDescriptor new];descriptor.captureObject=queue;descriptor.destination=MTLCaptureDestinationGPUTraceDocument;descriptor.outputURL=[NSURL fileURLWithPath:filename];
    NSError*error=nil;active=[manager startCaptureWithDescriptor:descriptor error:&error];
    if(active)fprintf(stderr,"[StormMetal capture] capturing next frame: %s\n",path.c_str());
    else{fprintf(stderr,"[StormMetal capture] failed: %s\n",error.localizedDescription.UTF8String);path.clear();}
   }
  }
  seaDrawn=false;
 }
};
struct Device;
Device* markerDevice=nullptr;
inline Surface* asSurface(storm_render::Surface* p){return (p&&p->GetType()==storm_render::ResourceKind::Surface)?static_cast<Surface*>(p):nullptr;}
inline Texture* asTexture(storm_render::BaseTexture* p){return (p&&p->GetType()==storm_render::ResourceKind::Texture)?static_cast<Texture*>(p):nullptr;}
inline CubeTexture* asCubeTexture(storm_render::BaseTexture* p){return (p&&p->GetType()==storm_render::ResourceKind::CubeTexture)?static_cast<CubeTexture*>(p):nullptr;}
inline VolumeTexture* asVolumeTexture(storm_render::BaseTexture* p){return (p&&p->GetType()==storm_render::ResourceKind::VolumeTexture)?static_cast<VolumeTexture*>(p):nullptr;}
inline VertexBuffer* asVertexBuffer(storm_render::VertexBuffer* p){return (p&&p->GetType()==storm_render::ResourceKind::VertexBuffer)?static_cast<VertexBuffer*>(p):nullptr;}
inline IndexBuffer* asIndexBuffer(storm_render::IndexBuffer* p){return (p&&p->GetType()==storm_render::ResourceKind::IndexBuffer)?static_cast<IndexBuffer*>(p):nullptr;}
inline bool sameNS(NSString* a,NSString* b){return a==b||[a isEqualToString:b];}
inline NSString* seaVertexNSString(SeaShaderKind k){switch(k){case SeaShaderKind::Sea2:return @"sea2_vs";case SeaShaderKind::Sea3:return @"sea3_vs";case SeaShaderKind::Foam:return @"seafoam_vs";case SeaShaderKind::Sun:return @"seasun_vs";default:return nil;}}
inline NSString* seaPixelNSString(SeaShaderKind k,bool modernPass){
 if(modernPass){switch(k){case SeaShaderKind::Sea2:return @"sea2_modern_fs";case SeaShaderKind::Sea3:return @"sea3_modern_fs";case SeaShaderKind::Foam:return @"seafoam_modern_fs";case SeaShaderKind::Sun:return @"seasun_modern_fs";default:return nil;}}
 switch(k){case SeaShaderKind::Sea2:return @"sea2_fs";case SeaShaderKind::Sea3:return @"sea3_fs";case SeaShaderKind::Foam:return @"seafoam_fs";case SeaShaderKind::Sun:return @"seasun_fs";default:return nil;}
}
template<class V> class FlatHashMap {
 struct Slot {uint64_t key=0;V value{};bool occupied=false;};
 std::vector<Slot> slots_;size_t count_=0;
 static uint64_t mix(uint64_t x)noexcept{x^=x>>33;x*=0xff51afd7ed558ccdULL;x^=x>>33;x*=0xc4ceb9fe1a85ec53ULL;x^=x>>33;return x;}
 void rehash(size_t newCap){
  std::vector<Slot> next(newCap);const size_t mask=newCap-1;
  for(auto&s:slots_){if(!s.occupied)continue;size_t idx=size_t(mix(s.key))&mask;while(next[idx].occupied)idx=(idx+1)&mask;next[idx]=std::move(s);}
  slots_.swap(next);
 }
public:
 explicit FlatHashMap(size_t initialCap=64):slots_(initialCap){}
 V* find(uint64_t key)noexcept{
  const size_t mask=slots_.size()-1;size_t idx=size_t(mix(key))&mask;
  while(slots_[idx].occupied){if(slots_[idx].key==key)return &slots_[idx].value;idx=(idx+1)&mask;}
  return nullptr;
 }
 V& operator[](uint64_t key){
  if((count_+1)*2>slots_.size())rehash(slots_.size()*2);
  const size_t mask=slots_.size()-1;size_t idx=size_t(mix(key))&mask;
  while(slots_[idx].occupied){if(slots_[idx].key==key)return slots_[idx].value;idx=(idx+1)&mask;}
  slots_[idx].key=key;slots_[idx].value={};slots_[idx].occupied=true;++count_;return slots_[idx].value;
 }
 void clear()noexcept{if(!count_)return;for(auto&s:slots_)if(s.occupied){s.occupied=false;s.value={};}count_=0;}
};
struct MatrixTable {
 std::array<storm_render::Matrix,260> fast{};
 std::map<int,storm_render::Matrix> extra;
 storm_render::Matrix& operator[](int s){return (s>=0&&s<int(fast.size()))?fast[s]:extra[s];}
 const storm_render::Matrix& at(int s)const{
  if(s>=0&&s<int(fast.size()))return fast[s];
  return extra.at(s);
 }
 void clear(){fast.fill({});extra.clear();}
};
// The imported caustic source uses clip Z for fog and lighting. Preserve its
// logical Z separately while vc[0..3] supplies the physical clip position.
static std::string causticLogicalDepthSource(){
 std::string source=causticShaderSource;const std::string anchor="CO o;o.p=causticMatrix(p,u.vc);";
 auto at=source.find(anchor);if(at==std::string::npos||source.find(anchor,at+anchor.size())!=std::string::npos)return {};
 source.replace(at,anchor.size(),"CO o;float logicalClipZ=dot(p,u.vc[255]);o.p=causticMatrix(p,u.vc);");
 unsigned replacements=0;for(size_t pos=0;(pos=source.find("o.p.z",pos))!=std::string::npos;pos+=12){source.replace(pos,5,"logicalClipZ");++replacements;}
 return replacements==2?source:std::string{};
}
// Own only completed CPU readbacks, never the device or a live render target.
// Backpressure bounds memory even for a burst of consecutive event frames.
struct CaptureWriter {
 dispatch_queue_t queue = dispatch_queue_create("storm.capture.png", DISPATCH_QUEUE_SERIAL);
 dispatch_semaphore_t slots = dispatch_semaphore_create(2);
 ~CaptureWriter() { dispatch_sync(queue, ^{}); }
 void submit(dispatch_block_t encode) {
  dispatch_semaphore_t available = slots;
  dispatch_semaphore_wait(available, DISPATCH_TIME_FOREVER);
  dispatch_async(queue, ^{
   @autoreleasepool { encode(); }
   dispatch_semaphore_signal(available);
  });
 }
};

struct Device : storm_render::Device {
 storm_metal::LightingScene lightingScene;LandShadow landShadow;storm_metal::RainOcclusion rainOcclusion;FrameArena frameArena;FFPFrameCache ffpCache;IndexedSpanFrameCache indexedSpanCache;FrameProfile profile;SDL_Window* profileWindow=nullptr;id<MTLDevice> metal; id<MTLCommandQueue> queue; id<MTLLibrary> library; id<MTLLibrary> seaLibrary,particlesLibrary,causticLibrary; bool seaLibraryAttempted=false,seaReflectionDepthKernelAttempted=false; simd_float4 vertexConstants[256]{},pixelConstants[32]{}; SDL_MetalView view; CAMetalLayer* layer;
 id<MTLCommandBuffer> command; id<MTLRenderCommandEncoder> encoder; id<CAMetalDrawable> drawable;GPUFrameCapture gpuCapture;
 const bool offscreen = std::getenv("STORM_BENCH_OFFSCREEN") != nullptr;
 id<MTLTexture> offscreenDisplay=nil;
 id benchmarkActivity=nil;
 int32_t lastTourShot=0;
 bool tourPlume=false;
 struct Flight {id<MTLCommandBuffer> command=nil;bool luminancePending=false;uint64_t frame=0;};
 FrameFlightRing flightRing;std::array<Flight,FrameFlightRing::count> flights;
 id<MTLTexture> sceneColorSnapshot,sceneDepthSnapshot,hudSceneSnapshot,snapshotDepthSource;bool sceneDepthReady=false,waterSnapshotTaken=false,waterSnapshotReady=false,hudSceneSnapshotReady=false,snapshotLogged=false,snapshotReverseZ=false;storm_render::Viewport snapshotViewport{};simd_float4x4 snapshotProjection{},snapshotView{};
 uint64_t sceneDepthEpoch=1,snapshotDepthEpoch=0;
 // The main scene uses reversed depth; independent offscreen targets remain forward-Z.
 static constexpr bool sceneReverseZEnabled=true;
 struct SeaMatrixBridge {bool queried=false,valid=false;Surface* color=nullptr;Surface* depth=nullptr;id<MTLTexture> texture=nil;uint64_t epoch=0;simd_float4x4 projection{};simd_float4 physical[4]{},logical[4]{};} seaMatrixBridge;
 struct ProducerDepthBridge {bool queried=false,valid=false;unsigned producer=0;Surface* color=nullptr;Surface* depth=nullptr;id<MTLTexture> texture=nil;uint64_t epoch=0;simd_float4x4 projection{};simd_float4 physical[4]{},logical[4]{};} producerDepthBridge;
 id<MTLComputePipelineState>seaReflectionDepthKernel=nil;uint64_t seaReflectionFrame=1,seaReflectionGeneration=1;
 CubeTexture*seaReflectionActiveCube=nullptr;uint32_t seaReflectionPass=0,seaReflectionGeometryDrawnMask=0;
 id<MTLRenderPipelineState> depthConventionCopyPipeline=nil;id<MTLDepthStencilState> depthConventionCopyState=nil;
 uint32_t childRefs=0;bool draining=false,drained=false;bool modernWater=false,modernEffects=false,modernLighting=false,cinematic=false;id<MTLRenderPipelineState> cinematicPipeline;
 MTLPixelFormat displayRampPipelineFormat=MTLPixelFormatInvalid;
 std::array<uint16_t,256> displayRamp{};
 bool displayRampActive=false;
 std::array<storm_metal::SceneMSAA,FrameFlightRing::count+1> sceneMSAA;unsigned encoderSamples=1;
 storm_metal::AntialiasingMode antialiasingMode=[](){const char*v=std::getenv("STORM_METAL_AA_MODE");if(v&&v[0]>='0'&&v[0]<='3'&&!v[1])return static_cast<storm_metal::AntialiasingMode>(v[0]-'0');const char*legacy=std::getenv("STORM_METAL_ANTIALIASING");return legacy&&std::strcmp(legacy,"1")==0?storm_metal::AntialiasingMode::MSAA4FXAA:storm_metal::AntialiasingMode::Off;}();
 unsigned msaaSamples=[](){const char*v=std::getenv("STORM_METAL_MSAA");return v&&v[0]&&!v[1]&&(v[0]=='0'||v[0]=='2'||v[0]=='4'||v[0]=='8')?unsigned(v[0]-'0'):4u;}();
 storm_metal::SeaLens seaLens; storm_metal::SeaLensInput seaLensInput{};
 storm_metal::FXAAPass fxaaPass;storm_metal::UnderwaterMedium underwaterMedium;storm_metal::UnderwaterUniforms underwaterUniforms{};storm_metal::OceanFloorRenderer oceanFloor;std::chrono::steady_clock::time_point oceanFloorEpoch=std::chrono::steady_clock::now();bool fxaaEnabled=storm_metal::antialiasingUsesFXAA(antialiasingMode);uint64_t fxaaFrames=0;
 storm_metal::MetalFXScene metalFX;unsigned upscalingMode=[](){const char*v=std::getenv("STORM_METAL_UPSCALING");return v&&v[0]>='0'&&v[0]<='3'&&!v[1]?unsigned(v[0]-'0'):0u;}();
 id<MTLTexture> hdrColor=nil;bool sceneHDR=false,hdrLit=false;
 bool sceneFramePrepared=false,sceneScaled=false,metalFXSceneClosed=false;size_t sceneScaleSlot=0;
 bool dynamicSkyEnabled=false,dynamicSkyActive=false,skyFogActive=false,solarVisualActive=false,interfaceBackSceneActive=false,menuWindowRoomDraw=false;uint32_t solarShape=0;float dynamicSkyElapsed=0;simd_float2 dynamicSkyPhase{};simd_float3 dynamicSkyFog{},skyFogColor{};storm_metal::DynamicSkyInput dynamicSkyInput{};storm_metal::DynamicSkyTemporal dynamicSkyTemporal{};id<MTLLibrary> dynamicSkyLibrary;
 storm_metal::VolumetricSky volumetricSky;storm_metal::LocalWeatherVolume localWeather;uint64_t dynamicSkyFrame=0,dynamicSkyWeatherFrame=~uint64_t(0);bool dynamicSkyWeatherSeeded=false;
 std::array<simd_float4,4> seaFill{};
 uint32_t seaFillWeatherAmbient=0;
 const bool dynamicNoCol=[](){const char*v=std::getenv("STORM_METAL_DYNAMIC_NO_COL");return !v||std::strcmp(v,"0")!=0;}();
 const bool authoredSeaFillEnabled=[](){
  const char* value=std::getenv("STORM_METAL_SEA_FILL");
  return !value||std::strcmp(value,"0")!=0;
 }();
 simd_float4 authoredSky{};FrameArena::Slice weatherLight;uint64_t authoredSkyFrame=~uint64_t(0);
 storm_metal::VolumetricSky::AuthoredTextures authoredFogTextures{};storm_metal::AuthoredAir authoredAir{};simd_float2 airOrientation{};
 float islandHorizon=0.f;
 id<MTLLibrary> cinematicPostFXLibrary;id<MTLRenderPipelineState> cinematicBrightPipeline,cinematicBlurPipeline,cinematicCompositePipeline,cinematicLuminancePipeline;id<MTLTexture> cinematicBloomA,cinematicBloomB;std::array<id<MTLTexture>,FrameFlightRing::count> cinematicLuminance{};id<MTLSamplerState> cinematicSampler;CinematicExposure cinematicExposure;std::chrono::steady_clock::time_point cinematicLastFrame{};bool cinematicLuminancePending=false,cinematicPostFXLogged=false;uint64_t cinematicPostFXFrames=0;
 storm_metal::SoftAimVolume aimVolume;
 storm_metal::ShipFireRenderer shipFire;
 storm_metal::PhonkNuclearRenderer phonkNuclear;
 storm_metal::MissileTrailVfx missileVfx;
 storm_metal::ClusterImpactRenderer clusterImpactRenderer;
 struct ClusterImpact { simd_float3 position,direction; float age,seed,radius,baseRadius; unsigned surface,warhead; uint8_t mergeCount; };
 struct QueuedNuclearBlast { simd_float3 center; float radius,baseRadius,age,seed,pressureFront,pressureLife; bool light; unsigned smokeSurface; float stemFloor; simd_float4x4 view,projection; simd_float3 origin; MTLViewport viewport; };
 std::vector<ClusterImpact> clusterImpacts,clusterImpactFallbacks;
 std::vector<QueuedNuclearBlast> nuclearBlasts;
 static void prepareNuclearBlasts(std::vector<QueuedNuclearBlast>& blasts, simd_float3 eye){
  if(blasts.empty())return;
  const auto prominence=[&](const QueuedNuclearBlast&b){
   const float dist=std::max(10.f,simd_length(b.center-eye));
   return (b.radius/(1.f+b.age*0.25f))/dist;
  };
  // Draw every active nuclear blast without dropping any; bound only the expensive
  // framebuffer refraction snapshot to the top 4 most prominent nearby blasts.
  std::sort(blasts.begin(),blasts.end(),[&](const auto&a,const auto&b){return prominence(a)>prominence(b);});
  size_t fullBudget=4;
  for(auto&b:blasts){
   if(!b.light&&b.age<std::max(9.f,b.pressureLife)&&fullBudget>0){--fullBudget;}
   else{b.light=true;}
  }
  std::stable_sort(blasts.begin(),blasts.end(),[&](const auto&a,const auto&b){
   return simd_length_squared(a.center-eye)>simd_length_squared(b.center-eye);
  });
 }
 bool clusterImpactDrawn=false,clusterVolumeReady=false;
 MTLPixelFormat clusterImpactFormat=MTLPixelFormatInvalid;
 storm_metal::ClusterImpactPreload clusterImpactPreload;
 std::string clusterImpactPreloadRoot;
 unsigned clusterImpactPreloadRetries=0;
 uint32_t clusterImpactSerial=0;
 simd_float3 clusterViewEye{};
 id<MTLTexture> missileVfxAtlas=nil; bool missileVfxAtlasTried=false,missileVfxTicked=false,missileVfxCameraValid=false,missileVfxDrawn=false;
 uint64_t missileVfxSea=0; simd_float4x4 missileVfxView{},missileVfxProjection{}; simd_float3 missileVfxOrigin{}; MTLViewport missileVfxViewport{};
 std::array<uint32_t,storm_metal::AuthoredSeaFill::bins> deckSkyBins{};float deckSkyYaw=0.f;bool deckSkyReady=false;
 storm_metal::ShipDeckDrawScope shipDeck;
 simd_float4 rainBody{};
 storm_metal::ShipFireSurfaceScope shipFireSurface;
 id<MTLLibrary> shipFireMaterialLibrary=nil;bool shipFireMaterialFailed=false,shipFireMaterialDraw=false,shipFireSceneClosed=false;
 std::string materialShaderSource;
 bool aimDirectPass=false,riggingMaterialDraw=false;
 struct AimModelScope {storm::sea_ai::manual_aim::AimRenderedReceiver receiver{};storm_metal::AimReceiverStamp stamp{};bool open=false,rigging=false,attempted=false,captured=false,water=false;}aimModelScope;
 storm_metal::AmbientOcclusionComposite ambientOcclusion;bool ambientOcclusionLogged=false;storm_metal::VolumetricLightShafts lightShafts;std::vector<storm_metal::LightShaftOpening> lightShaftMeshes,lightShaftAuthored;bool lightShaftsEnabled=true;size_t loggedShaftApertures=~size_t(0);
 uint64_t telemetryFrame=0,rawLocationDraws=0,rawSkinnedDraws=0,rawWorldDraws=0,nativeUnlitDraws=0,nativeUnlitVertices=0,legacyUnlitCpuDraws=0,legacyUnlitCpuVertices=0;unsigned worldMapModelRole=0,telemetryReceiverDraws=0,telemetryCasterRejects=0,telemetryReceiverRejects=0;bool backdropAlphaTraced=false;uint64_t diagnosticTick=0;
 uint64_t seaGeometryCandidates=0,seaRawEligible=0,seaShadowEligible=0,seaRawPackets=0,seaFastReturns=0,seaConvertedPackets=0,seaCandidateScopes[3]{},seaRejects[8]{};
 std::map<uint64_t,bool> alphaSignatures;
 Surface *back=nullptr,*depth=nullptr,*target=nullptr,*zbuffer=nullptr; VertexBuffer* vb=nullptr;IndexBuffer* ib=nullptr;storm_render::Program* vertexShader=nullptr;storm_render::Program* pixelShader=nullptr;Declaration* declaration=nullptr;uint32_t stride=0,offset=0;uint32_t fvf=storm_render::vertexFormat::xyz;storm_render::Viewport vp{};
 struct BoundTexture {Texture* flat=nullptr;CubeTexture* cube=nullptr;VolumeTexture* volume=nullptr;};
 BoundTexture boundTextures[8]{}; // Borrowed classifications; textures owns refs.
 std::array<uint32_t,256> rs{}; uint32_t ts[8][64]{},ss[8][16]{};storm_render::BaseTexture* textures[8]{};MatrixTable matrices;simd_float4x4 authoredWorld=matrix_identity_float4x4;bool authoredWorldValid=false;storm_render::Material material{}; storm_render::Light lights[8]{};bool enabled[8]{};bool ambientAssigned=false,directionalAssigned=false;
 id<MTLComputePipelineState> forestExpandKernel=nil;uint64_t forestShadowFrame=~uint64_t(0);unsigned forestShadowVertices=0;
 struct PendingClear {bool active=false;Surface* color=nullptr;Surface* depth=nullptr;uint32_t flags=0,c=0;float z=1.f;} pendingClear;
 struct PendingForestExpand {id<MTLBuffer> mesh=nil;NSUInteger meshOffset=0;id<MTLBuffer> instances=nil;NSUInteger instancesOffset=0;ForestDeformUniform deform{};id<MTLBuffer> expanded=nil;NSUInteger expandedOffset=0;id<MTLBuffer> indices=nil;NSUInteger indicesOffset=0;size_t expandedCount=0;};
 std::vector<PendingForestExpand> pendingForestExpands;
 bool sceneHudBoundaryCrossed=false;
 storm_metal::EffectLighting sceneSmoke{};
 struct FlashCue { simd_float3 center; float size,age,seed; };
 std::vector<FlashCue> flashCues;
 bool flashPublished=false,seaLightCaptured=false;
 void publishFlashes(){
  if(flashPublished||!modernLighting||!missileVfxTicked||landShadow.locationActive)return;
  flashPublished=true;
  const auto eye=shadowCameraWorld();
  for(const auto &cue:flashCues)
   sceneSmoke.offer(storm::vfx::nuclearLightDomain|std::bit_cast<uint32_t>(cue.seed),cue.center,cue.size,cue.age,sceneSmoke.longPulse,eye);
  for(const auto &cue:clusterImpacts)
   sceneSmoke.offer(storm::vfx::shellLightDomain|std::bit_cast<uint32_t>(cue.seed),cue.position,cue.baseRadius,cue.age,sceneSmoke.shortPulse,eye);
  sceneSmoke.flashes.publish();
  for(std::size_t i=0;i<sceneSmoke.flashes.size();++i){
   auto& flash=sceneSmoke.flashes[i];
   flash.source.type=uint32_t(storm_render::LightKind::Point);
   if(!lightingScene.authoredCatalog())lightingScene.beginAuthoredLights();
   if(!lightingScene.appendAuthoredLight(flash.id,flash.source))break;
  }
 }
 storm_metal::AimReceiverStamp aimEncoderStamp{};bool hasAimEncoderStamp=false;
 struct PerfGpuSnapshot {uint64_t draws=0,vertices=0,bytes=0,syncs=0,legacy3DDraws=0,legacyShadowDraws=0;double waitMs=0,drawableMs=0;} perfPrev;
 struct ExtraStream {VertexBuffer* buffer=nullptr;uint32_t offset=0,stride=0;};std::array<ExtraStream,16> streams{};Device* markerRegistration=(markerDevice=this);
 struct PipelineEntry {id<MTLRenderPipelineState> pipeline=nil;id<MTLLibrary> library=nil;MTLRenderPipelineDescriptor* descriptor=nil;bool specialize=false;};
 FlatHashMap<id<MTLSamplerState>> samplers{256}; FlatHashMap<PipelineEntry> pipelines{512}; std::array<id<MTLDepthStencilState>,64> depthStates{}; std::map<uint64_t,id<MTLDepthStencilState>> extraDepthStates;
 struct MaterialPipeline {id<MTLLibrary> library;MTLRenderPipelineDescriptor* descriptor;};
 MaterialPipeline activeMaterialPipelineValue{};
 MaterialPipeline* activeMaterialPipeline=nullptr;uint64_t activeMaterialKey=0;
 id<MTLRenderPipelineState> activeMaterialGeneric=nil;
 storm_metal::FfpSpecialization ffpSpecialization;
 // Like LandShadow::DrawBindings, this cache belongs to exactly one encoder.
 // finish() invalidates it, including target changes, snapshots and shadow passes.
 struct EncoderBindings {
  id<MTLBuffer> vb0=nil;NSUInteger vb0Offset=0;
  id<MTLRenderPipelineState> pipeline=nil;id<MTLDepthStencilState> depth=nil;
  MTLWinding winding=MTLWindingClockwise;MTLCullMode cull=MTLCullModeNone;
  MTLViewport viewport{};simd_float4 blend{};float bias=0,slope=0;
  bool hasVb0=false,hasPipeline=false,hasDepth=false,hasWinding=false,hasCull=false;
  bool hasViewport=false,hasBlend=false,hasBias=false;
  // Photo air uses the same ray transform across a whole batch. A cube
  // face, depth convention or viewport change must invalidate the binding.
  FrameArena::Slice lastLighting{};
  bool photoAir=false,reverseAir=false;
  simd_float4x4 airView{},airProjection{};
  simd_float4 airViewport{};
  std::array<id<MTLTexture>,10> shadows{};std::array<bool,10> hasShadow{};
  std::array<id<MTLTexture>,16> materialTextures{};
  std::array<id<MTLSamplerState>,8> materialSamplers{};
  uint16_t materialTextureMask=0;uint8_t materialSamplerMask=0;
 } encoderBindings;
 struct PreparedStage {Stage value{};uint32_t effective=0;bool valid=false;};
 std::array<PreparedStage,8> preparedStages;
 bool preparedMaterialsEnabled=[](){const char*v=std::getenv("STORM_METAL_PREPARED_MATERIALS");return !v||std::strcmp(v,"0")!=0;}();
 uint8_t samplerDirtyMask=0xff;
 struct CachedSampler {uint32_t addressV=0;id<MTLSamplerState> value=nil;};
 std::array<CachedSampler,8> cachedSamplers;
 id<MTLSamplerState> defaultMaterialSampler=nil;
 id<MTLSamplerState> fallbackSampler(){if(!defaultMaterialSampler)defaultMaterialSampler=[metal newSamplerStateWithDescriptor:[MTLSamplerDescriptor new]];return defaultMaterialSampler;}
 using PortFestival=storm_metal::PortFestival<BridgeAdvanced>;
 std::unique_ptr<PortFestival> festival=PortFestival::variant()!=PortFestival::Variant::off ?
     std::make_unique<PortFestival>() : nullptr;
 std::array<BridgeAdvanced,1024> advancedParticleBatch{};
 size_t advancedParticleArenaBytes=0;
 bool advancedParticleUploadReported=false;
 const bool advancedParticlePresentationEnabled=[](){
  const char*setting=std::getenv("STORM_METAL_PARTICLE_PRESENTATION");return !setting||std::strcmp(setting,"0")!=0;
 }();
 bool submissionCacheEnabled=true;
 uint64_t stateBindHits=0,shadowBindHits=0,samplerReuseHits=0;
 void bindVertexBuffer0(id<MTLBuffer> value,NSUInteger bufOffset){auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasVb0&&b.vb0==value&&b.vb0Offset==bufOffset){if(profile.enabled)++stateBindHits;return;}[encoder setVertexBuffer:value offset:bufOffset atIndex:0];b.vb0=value;b.vb0Offset=bufOffset;b.hasVb0=true;}
 void bindPipeline(id<MTLRenderPipelineState> value){auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasPipeline&&b.pipeline==value){if(profile.enabled)++stateBindHits;return;}[encoder setRenderPipelineState:value];b.pipeline=value;b.hasPipeline=true;}
 void bindDepth(id<MTLDepthStencilState> value){auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasDepth&&b.depth==value){if(profile.enabled)++stateBindHits;return;}[encoder setDepthStencilState:value];b.depth=value;b.hasDepth=true;}
 void bindWinding(MTLWinding value){auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasWinding&&b.winding==value){if(profile.enabled)++stateBindHits;return;}[encoder setFrontFacingWinding:value];b.winding=value;b.hasWinding=true;}
 void bindCull(MTLCullMode value){auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasCull&&b.cull==value){if(profile.enabled)++stateBindHits;return;}[encoder setCullMode:value];b.cull=value;b.hasCull=true;}
 MTLViewport rasterViewport(MTLViewport value)const{if(target==back&&sceneScaled){const auto color=sceneColor();const double x=double(color.width)/back->desc.Width,y=double(color.height)/back->desc.Height;value.originX*=x;value.originY*=y;value.width*=x;value.height*=y;}if(reverseSceneDepth()){const auto nearDepth=value.znear;value.znear=1.-value.zfar;value.zfar=1.-nearDepth;}return value;}
 simd_float4 screenViewport()const{const auto p=rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ});return {float(p.originX),float(p.originY),float(p.width),float(p.height)};}
 void bindViewport(MTLViewport value){value=rasterViewport(value);auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasViewport&&!std::memcmp(&b.viewport,&value,sizeof(value))){if(profile.enabled)++stateBindHits;return;}[encoder setViewport:value];b.viewport=value;b.hasViewport=true;}
 void bindBlendColor(simd_float4 value){auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasBlend&&simd_all(b.blend==value)){if(profile.enabled)++stateBindHits;return;}[encoder setBlendColorRed:value.x green:value.y blue:value.z alpha:value.w];b.blend=value;b.hasBlend=true;}
 void bindDepthBias(float bias,float slope){if(reverseSceneDepth()){bias=-bias;slope=-slope;}auto&b=encoderBindings;if(submissionCacheEnabled&&b.hasBias&&b.bias==bias&&b.slope==slope){if(profile.enabled)++stateBindHits;return;}[encoder setDepthBias:bias slopeScale:slope clamp:0];b.bias=bias;b.slope=slope;b.hasBias=true;}
 void bindShadowTexture(id<MTLTexture> value,unsigned index){auto&b=encoderBindings;const auto slot=index-16;if(submissionCacheEnabled&&b.hasShadow[slot]&&b.shadows[slot]==value){if(profile.enabled)++shadowBindHits;return;}[encoder setFragmentTexture:value atIndex:index];b.shadows[slot]=value;b.hasShadow[slot]=true;}
 void invalidateMaterialResources(){encoderBindings.materialTextureMask=0;encoderBindings.materialSamplerMask=0;}
 void bindMaterialTexture(id<MTLTexture> value,unsigned index){
  auto&b=encoderBindings;const uint16_t bit=uint16_t(1u<<index);
  if(preparedMaterialsEnabled&&(b.materialTextureMask&bit)&&b.materialTextures[index]==value)return;
  [encoder setFragmentTexture:value atIndex:index];
  if(preparedMaterialsEnabled){b.materialTextures[index]=value;b.materialTextureMask|=bit;}
 }
 void bindMaterialSampler(id<MTLSamplerState> value,unsigned index){
  auto&b=encoderBindings;const uint8_t bit=uint8_t(1u<<index);
  if(preparedMaterialsEnabled&&(b.materialSamplerMask&bit)&&b.materialSamplers[index]==value)return;
  [encoder setFragmentSamplerState:value atIndex:index];
  if(preparedMaterialsEnabled){b.materialSamplers[index]=value;b.materialSamplerMask|=bit;}
 }
 void invalidatePreparedStages(){for(auto&stage:preparedStages)stage.valid=false;}

// Vertex/index identities share nextBufferIdentity(). Keep one bounded LRU,
// like FFPFrameCache: a busy scene must not flush every resident mesh at 512.
struct RawBufferCache {
 static constexpr uint32_t kNone=~uint32_t(0);
 static constexpr size_t kMaxEntries=8192;
 static constexpr size_t kBuckets=16384;
 static constexpr size_t kBucketMask=kBuckets-1;
 struct Slot {uint64_t identity=0,revision=0;id<MTLBuffer> buffer=nil;uint32_t lruPrev=kNone,lruNext=kNone,nextFree=kNone;};
 std::vector<Slot> pool;std::vector<uint32_t> buckets;uint32_t lruHead=kNone,lruTail=kNone,freeHead=kNone;size_t activeCount=0;uint64_t residentBytes=0;
 static constexpr uint64_t byteBudget=FFPFrameCache::byteBudget;
 RawBufferCache():buckets(kBuckets,kNone){pool.reserve(kMaxEntries);}
 static uint64_t hashId(uint64_t ident)noexcept{ident^=ident>>33;ident*=0xff51afd7ed558ccdULL;ident^=ident>>33;return ident;}
 uint32_t findSlot(uint64_t ident)const noexcept{size_t idx=size_t(hashId(ident))&kBucketMask;while(buckets[idx]!=kNone){const uint32_t s=buckets[idx];if(pool[s].identity==ident)return s;idx=(idx+1)&kBucketMask;}return kNone;}
 void insertBucket(uint32_t s,uint64_t ident)noexcept{size_t idx=size_t(hashId(ident))&kBucketMask;while(buckets[idx]!=kNone)idx=(idx+1)&kBucketMask;buckets[idx]=s;}
 void removeBucket(uint64_t ident)noexcept{
  size_t idx=size_t(hashId(ident))&kBucketMask;while(buckets[idx]!=kNone&&pool[buckets[idx]].identity!=ident)idx=(idx+1)&kBucketMask;if(buckets[idx]==kNone)return;
  size_t cur=idx;for(size_t nxt=(cur+1)&kBucketMask;buckets[nxt]!=kNone;nxt=(nxt+1)&kBucketMask){const size_t home=size_t(hashId(pool[buckets[nxt]].identity))&kBucketMask;if(((cur-home)&kBucketMask)<((nxt-home)&kBucketMask)){buckets[cur]=buckets[nxt];cur=nxt;}}buckets[cur]=kNone;
 }
 void unlinkLru(uint32_t s)noexcept{auto&e=pool[s];if(e.lruPrev!=kNone)pool[e.lruPrev].lruNext=e.lruNext;else lruHead=e.lruNext;if(e.lruNext!=kNone)pool[e.lruNext].lruPrev=e.lruPrev;else lruTail=e.lruPrev;e.lruPrev=e.lruNext=kNone;}
 void linkLruTail(uint32_t s)noexcept{auto&e=pool[s];e.lruPrev=lruTail;e.lruNext=kNone;if(lruTail!=kNone)pool[lruTail].lruNext=s;else lruHead=s;lruTail=s;}
 void touch(uint32_t s)noexcept{if(s==lruTail)return;unlinkLru(s);linkLruTail(s);}
 void eraseSlot(uint32_t s)noexcept{auto&e=pool[s];residentBytes-=e.buffer.length;e.buffer=nil;unlinkLru(s);removeBucket(e.identity);e.identity=0;e.nextFree=freeHead;freeHead=s;--activeCount;}
 void insert(uint64_t ident,uint64_t rev,id<MTLBuffer> buf){
  uint32_t s=kNone;++activeCount;if(freeHead!=kNone){s=freeHead;freeHead=pool[s].nextFree;pool[s].nextFree=kNone;}else{s=uint32_t(pool.size());pool.emplace_back();}
  pool[s].identity=ident;pool[s].revision=rev;pool[s].buffer=buf;linkLruTail(s);insertBucket(s,ident);residentBytes+=buf.length;
 }
 void clear(){pool.clear();std::fill(buckets.begin(),buckets.end(),kNone);lruHead=lruTail=freeHead=kNone;activeCount=0;residentBytes=0;}
};RawBufferCache rawBuffers;
unsigned offscreenPointCasterDepth=0;
std::array<simd_float4,64> pointCasterInfluences{};unsigned pointCasterInfluenceCount=0;
void preparePointCasterInfluences(){
 pointCasterInfluenceCount=0;
 if(!landShadow.locationLightingReady()||(!landShadow.prepass.pointCount&&!landShadow.pendingPoint.valid))return;
 simd_float4x4 viewMatrix,projection;std::memcpy(&viewMatrix,&matrices[storm_render::TransformView],64);std::memcpy(&projection,&matrices[storm_render::TransformProjection],64);
 // Match Lights::GetShadowLights' four normalized inward view planes. Warm
 // eligible sources beyond the eight cube slots, so an admitted source can
 // consume a complete prior-frame caster set after a camera turn.
 const simd_float3 planes[]={simd_normalize(simd_make_float3(projection.columns[0].x,0,1)),simd_normalize(simd_make_float3(-projection.columns[0].x,0,1)),simd_normalize(simd_make_float3(0,-projection.columns[1].y,1)),simd_normalize(simd_make_float3(0,projection.columns[1].y,1))};
 for(unsigned i=0;i<lightingScene.authoredCount()&&pointCasterInfluenceCount<pointCasterInfluences.size();++i){const auto&source=lightingScene.relativeLight(i,landShadow.worldOrigin);if(!source.enabled||source.type!=uint32_t(storm_render::LightKind::Point)||source.positionRange.w<=.1f||(source.diffuse.x<=0&&source.diffuse.y<=0&&source.diffuse.z<=0))continue;const auto camera=simd_mul(viewMatrix,simd_make_float4(source.positionRange.xyz,1.f)).xyz;bool visible=true;for(const auto&plane:planes)if(simd_dot(plane,camera)<-source.positionRange.w){visible=false;break;}if(visible)pointCasterInfluences[pointCasterInfluenceCount++]=simd_make_float4(source.positionRange.xyz-landShadow.worldOrigin,source.positionRange.w);}
}
bool authoredGeometryEmitter=false;
struct SubmissionSlice {id<MTLBuffer> buffer=nil;NSUInteger offset=0,length=0;};
struct DynamicRawBuffer {uint64_t revision=~0ull,uploadIdentity=0;SubmissionSlice slice{};};
FlatHashMap<DynamicRawBuffer> dynamicRawUploads{64};
uint64_t frameCounter=1;
template<class Buffer> bool isChurnTransient(Buffer*source)const noexcept{
 if(!source)return false;
 if((source->usage&storm_render::usage::dynamic)!=0)return true;
 const uint64_t rev=source->cacheRevision,frame=frameCounter;
 if(!source->churnLastObservedFrame){
  source->churnLastObservedFrame=frame;source->churnLastRevision=rev;source->churnLastMutationFrame=frame;source->churnStreak=rev?1:0;return false;
 }
 if(rev!=source->churnLastRevision){
  if(frame>source->churnLastMutationFrame){
   if(!source->churnStreak||(frame-source->churnLastMutationFrame)>2)source->churnStreak=1;
   else if(source->churnStreak<16)++source->churnStreak;
   source->churnLastMutationFrame=frame;
  }
  source->churnLastRevision=rev;
 }else if(source->churnStreak&&(frame-source->churnLastMutationFrame)>2){
  source->churnStreak=0;
 }
 source->churnLastObservedFrame=frame;
 return source->churnStreak>=3;
}
// backend-opt-20260918: CPU work only; no shadow-map or shader quality changes.
bool backendOptimizationEnabled=true;
bool conservativeAnimatedBoundsEnabled=[] {
 const char* value=std::getenv("STORM_METAL_CONSERVATIVE_ANIMATED_BOUNDS");
 return !value||std::strcmp(value,"0")!=0;
}();
struct RawDrawBounds {simd_float3 minimum{},maximum{};bool conservative=false,finite=true;};
storm_metal::backend_optimization::BoundsCache<RawDrawBounds> rawBoundsCache;
std::vector<simd_float3> posedBoundsPositions;std::vector<uint8_t> posedBoundsReady;
bool preparePosedBounds(const IndexedSpan& span,uint32_t references){
 const uint32_t vertices=span.vertices();
 if(vertices>=references||vertices>65536)return false;
 if(posedBoundsPositions.size()<vertices){posedBoundsPositions.resize(vertices);posedBoundsReady.resize(vertices);}
 std::fill(posedBoundsReady.begin(),posedBoundsReady.begin()+vertices,0);return true;
}
storm_metal::backend_optimization::Statistics backendOptimizationStats;
bool inverseViewCached=false;simd_float4x4 inverseViewKey{},inverseViewValue{};

simd_float4x4 inverseViewForDraw(const simd_float4x4& viewMatrix){
 if(backendOptimizationEnabled&&inverseViewCached&&
    std::memcmp(&inverseViewKey,&viewMatrix,sizeof(viewMatrix))==0){
  if(profile.enabled)++backendOptimizationStats.viewHits;
  return inverseViewValue;
 }
 auto inverse=simd_inverse(viewMatrix);
 if(backendOptimizationEnabled){inverseViewKey=viewMatrix;inverseViewValue=inverse;inverseViewCached=true;}
 if(profile.enabled)++backendOptimizationStats.viewMisses;
 return inverse;
}

void reportBackendOptimization(){
 if(!profile.enabled)return;
 auto& p=backendOptimizationStats;
 if(++p.frames<120)return;
 std::fprintf(stderr,"[StormMetal] backend-opt-20260918 enabled=%d frames=%llu bounds_hit=%llu bounds_miss=%llu bounds_bypass=%llu bounds_skip=%llu indices_scanned=%llu indices_avoided=%llu bounds_cpu_ms=%.3f view_hit=%llu view_miss=%llu sampling_shared=%llu sampling_fallback=%llu sampling_bytes_saved=%llu\n",
  int(backendOptimizationEnabled),(unsigned long long)p.frames,
  (unsigned long long)p.boundsHits,(unsigned long long)p.boundsMisses,
  (unsigned long long)p.boundsBypassed,(unsigned long long)p.boundsSkipped,
  (unsigned long long)p.indicesScanned,(unsigned long long)p.indicesAvoided,
  p.boundsMilliseconds,(unsigned long long)p.viewHits,(unsigned long long)p.viewMisses,
  (unsigned long long)p.samplingShared,(unsigned long long)p.samplingFallbacks,
  (unsigned long long)p.samplingBytesSaved);
 std::fprintf(stderr,"[StormMetal] submission-cache enabled=%d raster_skipped=%llu shadow_textures_skipped=%llu sampler_reused=%llu\n",int(submissionCacheEnabled),(unsigned long long)stateBindHits,(unsigned long long)shadowBindHits,(unsigned long long)samplerReuseHits);
 stateBindHits=shadowBindHits=samplerReuseHits=0;
 p={};
}

struct SkinningSource {VertexBuffer*buffer;uint32_t maximumBone;};
static simd_float3 skinningBoundsPosition(const storm::metal::skinning::AnimatedVertex&v,const simd_float4x4*palette){
 const auto a=v.packedBones&255u,b=(v.packedBones>>8)&255u;
 simd_float4x4 skin;for(unsigned column=0;column<4;++column){skin.columns[column]=palette[a].columns[column]*v.weight+palette[b].columns[column]*(1.f-v.weight);skin.columns[column].x=-skin.columns[column].x;}
 return simd_mul(skin,simd_make_float4(v.position[0],v.position[1],v.position[2],1.f)).xyz;
}
storm::metal::skinning::Provider skinningProvider{};std::map<const storm::metal::skinning::AnimatedVertex*,SkinningSource> skinningSources;bool skinningPoseActive=false;id<MTLBuffer> skinningPalette=nil;NSUInteger skinningPaletteOffset=0;uint32_t skinningBoneCount=0;uint64_t skinningPoseHash=0;bool skinningPoseHashed=false;id<MTLRenderPipelineState> skinningShadowPipeline=nil;void* framePool=nullptr;
bool acceptSkinningVertices(const storm::metal::skinning::AnimatedVertex*vertices,uint32_t total,uint32_t bones){
 if(!vertices||!total||!bones||bones>256)return false;
 const size_t bytes=size_t(total)*sizeof(*vertices);auto found=skinningSources.find(vertices);VertexBuffer*facade=nullptr;
 if(found!=skinningSources.end()&&found->second.buffer->bytes.size()==bytes){
  if(found->second.maximumBone>=bones)return false;
  facade=found->second.buffer;
 }else{
  uint32_t maximumBone=0;
  for(uint32_t i=0;i<total;++i){uint32_t packed=vertices[i].packedBones;const uint32_t maximum=std::max(packed&255u,(packed>>8)&255u);if(maximum>=bones)return false;maximumBone=std::max(maximumBone,maximum);}
  if(found!=skinningSources.end()){found->second.buffer->Release();skinningSources.erase(found);}
  facade=new VertexBuffer(bytes);facade->usage=storm_render::usage::writeOnly;facade->fvf=storm_render::vertexFormat::xyz|storm_render::vertexFormat::normal|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::tex1;facade->gpuSkinned=true;skinningSources.emplace(vertices,SkinningSource{facade,maximumBone});
 }
 // AVERTEX0 is immutable between geometry-owner unlock/release notifications.
 // Upload each of the existing flight slots once; every character still uploads
 // its own animation palette in beginSkinningPose.
 const size_t slot=flightRing.current%FrameFlightRing::count;
 if(!facade->skinningRing[slot]||facade->skinningRingBytes[slot]!=bytes){
  facade->skinningRing[slot]=[metal newBufferWithLength:bytes options:MTLResourceStorageModeShared];if(!facade->skinningRing[slot])return false;
  facade->skinningRingBytes[slot]=bytes;std::memcpy([facade->skinningRing[slot] contents],vertices,bytes);
 }
 facade->gpuSkinningBuffer=facade->skinningRing[slot];return true;
}
void invalidateSkinningVertices(const storm::metal::skinning::AnimatedVertex*vertices){auto found=skinningSources.find(vertices);if(found==skinningSources.end())return;found->second.buffer->Release();skinningSources.erase(found);}
bool beginSkinningPose(void*device,const storm::metal::skinning::Matrix4x4*palette,uint32_t bones){if(skinningPoseActive||device!=static_cast<storm_render::Device*>(this)||!palette||!bones||bones>256)return false;auto slice=submissionBuffer(palette,size_t(bones)*sizeof(*palette));if(!slice.buffer)return false;skinningPalette=slice.buffer;skinningPaletteOffset=slice.offset;skinningBoneCount=bones;skinningPoseHash=0;skinningPoseHashed=false;skinningPoseActive=true;return true;}
// Every material/span in one pose consumes the same immutable palette slice.
uint64_t currentSkinningPoseHash(){if(!skinningPoseHashed){skinningPoseHash=hashBytes(static_cast<const uint8_t*>(skinningPalette.contents)+skinningPaletteOffset,size_t(skinningBoneCount)*sizeof(simd_float4x4));skinningPoseHashed=true;}return skinningPoseHash;}
void*bindSkinningVertices(const storm::metal::skinning::AnimatedVertex*vertices,uint32_t first,uint32_t count,uint32_t total){if(!skinningPoseActive||uint64_t(first)+count>total)return nullptr;auto found=skinningSources.find(vertices);if(found==skinningSources.end()||found->second.buffer->bytes.size()!=size_t(total)*sizeof(*vertices))return nullptr;return found->second.buffer;}
 void endSkinningPose(){skinningPoseActive=false;skinningBoneCount=0;skinningPalette=nil;skinningPaletteOffset=0;skinningPoseHash=0;skinningPoseHashed=false;}
void clearSkinningSources(){for(auto&entry:skinningSources)entry.second.buffer->Release();skinningSources.clear();endSkinningPose();skinningShadowPipeline=nil;}
Device(void* window,const storm_render::Presentation* pp){const char*submissionCacheMode=std::getenv("STORM_METAL_SUBMISSION_CACHE");submissionCacheEnabled=!submissionCacheMode||std::strcmp(submissionCacheMode,"0")!=0;const char*backendOptMode=std::getenv("STORM_METAL_BACKEND_OPT");backendOptimizationEnabled=!backendOptMode||std::strcmp(backendOptMode,"0")!=0;std::fprintf(stderr,"[StormMetal] backend-opt-20260918: %s\n",backendOptimizationEnabled?"on":"off (baseline)");framePool=objc_autoreleasePoolPush();profileWindow=(SDL_Window*)window;
 if(offscreen) {
  // Hidden windows must not turn a wall-clock frame test into an App Nap test.
  benchmarkActivity = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                                   reason:@"Measuring offscreen frame pacing"];
  std::fprintf(stderr,"[TourSurface] hidden=%d\n",(SDL_GetWindowFlags(profileWindow)&SDL_WINDOW_HIDDEN)!=0);
 }
 const char*profileMode=std::getenv("STORM_METAL_PROFILE");profile.enabled=profileMode&&std::strcmp(profileMode,"1")==0;profile.last=std::chrono::steady_clock::now();const char* waterMode=std::getenv("STORM_METAL_MODERN_WATER");modernWater=waterMode&&std::strcmp(waterMode,"1")==0;const char* effectsMode=std::getenv("STORM_METAL_MODERN_EFFECTS");modernEffects=effectsMode&&std::strcmp(effectsMode,"1")==0;const char*lightingMode=std::getenv("STORM_METAL_MODERN_LIGHTING");modernLighting=lightingMode&&std::strcmp(lightingMode,"1")==0;const char*cinematicMode=std::getenv("STORM_METAL_CINEMATIC");cinematic=cinematicMode&&std::strcmp(cinematicMode,"1")==0;const char*shaftMode=std::getenv("STORM_METAL_LIGHT_SHAFTS");lightShaftsEnabled=shaftMode&&std::strcmp(shaftMode,"1")==0;const char*skyMode=std::getenv("STORM_METAL_DYNAMIC_SKY");dynamicSkyEnabled=skyMode&&std::strcmp(skyMode,"1")==0;metal=MTLCreateSystemDefaultDevice();queue=[metal newCommandQueue];view=SDL_Metal_CreateView((SDL_Window*)window);layer=(__bridge CAMetalLayer*)SDL_Metal_GetLayer(view);layer.device=metal;layer.pixelFormat=MTLPixelFormatBGRA8Unorm;layer.framebufferOnly=NO;layer.displaySyncEnabled=pp->vSync;layer.drawableSize=CGSizeMake(pp->width,pp->height);NSError* e=nil;materialShaderSource=std::string(storm_metal::shipFireCommonMSL)+antiTilingMSL+storm_metal::cloudVisibilityMSL+storm_metal::skyFogMSL+storm_metal::skyIrradianceMSL+storm_metal::point_shadow::SamplingMSL+storm_metal::terrainReliefMSL+shaders+storm_island_forest::shaderSource+landShaderSource+postprocessShaderSource+LandShadow::materialSource;const auto&source=materialShaderSource;library=[metal newLibraryWithSource:[NSString stringWithUTF8String:source.c_str()] options:nil error:&e];if(!library)fprintf(stderr,"[StormMetal] shader compile: %s\n",e.localizedDescription.UTF8String);back=new Surface(metal,pp->width,pp->height,storm_render::AssetFormat::A8R8G8B8,false,false);auto bd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:pp->width height:pp->height mipmapped:NO];bd.storageMode=MTLStorageModePrivate;bd.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;back->gpu=[metal newTextureWithDescriptor:bd];depth=new Surface(metal,pp->width,pp->height,storm_render::AssetFormat::D32,true);back->bindOwner(this);depth->bindOwner(this);target=back;zbuffer=depth;vp={0,0,pp->width,pp->height,0,1};initializeStates();skinningProvider={this,[](void*c,const storm::metal::skinning::AnimatedVertex*v,uint32_t n,uint32_t b){return static_cast<Device*>(c)->acceptSkinningVertices(v,n,b);},[](void*c,void*d,const storm::metal::skinning::Matrix4x4*p,uint32_t b){return static_cast<Device*>(c)->beginSkinningPose(d,p,b);},[](void*c,const storm::metal::skinning::AnimatedVertex*v,uint32_t f,uint32_t n,uint32_t t){return static_cast<Device*>(c)->bindSkinningVertices(v,f,n,t);},[](void*c){static_cast<Device*>(c)->endSkinningPose();},[](void*c,const storm::metal::skinning::AnimatedVertex*v){static_cast<Device*>(c)->invalidateSkinningVertices(v);}};storm::metal::skinning::registerProvider(&skinningProvider);static const bool registeredTraceExit=[](){std::atexit([](){if(markerDevice&&markerDevice->profile.trace.output){markerDevice->synchronize();markerDevice->profile.trace.flush();}});return true;}();(void)registeredTraceExit;int drawableWidth=0,drawableHeight=0;SDL_Metal_GetDrawableSize((SDL_Window*)window,&drawableWidth,&drawableHeight);fprintf(stderr,"[StormMetal] direct Metal device %s; backbuffer %ux%u; SDL drawable %dx%d; samples %lu\n",metal.name.UTF8String,pp->width,pp->height,drawableWidth,drawableHeight,(unsigned long)back->gpu.sampleCount);fprintf(stderr,"[StormMetal] water mode: %s\n",modernWater?"modern Metal":"original shader fidelity");}
void initializeStates(){invalidatePreparedStages();samplerDirtyMask=0xff;for(auto&c:cachedSamplers)c={};authoredWorldValid=false;rawBoundsCache.clear();inverseViewCached=false;landShadow.resetFrame();landShadow.locationActive=false;ambientAssigned=directionalAssigned=false;rs.fill(0);rs[storm_render::RenderVertexColor]=true;rs[storm_render::RenderDiffuseMaterialSource]=storm_render::MaterialSourceDiffuseColor;rs[storm_render::RenderAmbientMaterialSource]=storm_render::MaterialSourceDiffuseColor;memset(ts,0,sizeof(ts));memset(ss,0,sizeof(ss));memset(lights,0,sizeof(lights));memset(enabled,0,sizeof(enabled));memset(vertexConstants,0,sizeof(vertexConstants));memset(pixelConstants,0,sizeof(pixelConstants));material={};matrices.clear();float pointSize=1,pointMax=256;memcpy(&rs[storm_render::RenderPointSize],&pointSize,4);memcpy(&rs[storm_render::RenderPointSizeMin],&pointSize,4);memcpy(&rs[storm_render::RenderPointSizeMax],&pointMax,4);memcpy(&rs[storm_render::RenderPointScaleA],&pointSize,4);for(int i=0;i<8;i++){ts[i][storm_render::StageColorOp]=i?storm_render::TextureOpDisable:storm_render::TextureOpModulate;ts[i][storm_render::StageAlphaOp]=i?storm_render::TextureOpDisable:storm_render::TextureOpSelectArg1;ts[i][storm_render::StageColorArg1]=storm_render::textureArg::texture;ts[i][storm_render::StageColorArg2]=storm_render::textureArg::current;ts[i][storm_render::StageAlphaArg1]=storm_render::textureArg::texture;ts[i][storm_render::StageAlphaArg2]=storm_render::textureArg::current;ts[i][storm_render::StageTexCoordIndex]=i;ts[i][storm_render::StageResultArg]=storm_render::textureArg::current;ts[i][storm_render::StageColorArg0]=storm_render::textureArg::current;ts[i][storm_render::StageAlphaArg0]=storm_render::textureArg::current;}rs[storm_render::RenderTextureFactor]=0xffffffff;rs[storm_render::RenderBlendFactor]=0xffffffff;rs[storm_render::RenderSourceBlendAlpha]=storm_render::BlendOne;rs[storm_render::RenderDestinationBlendAlpha]=storm_render::BlendZero;rs[storm_render::RenderDepthTest]=1;rs[storm_render::RenderDepthWrite]=1;rs[storm_render::RenderDepthCompare]=storm_render::CompareLessEqual;rs[storm_render::RenderSourceBlend]=storm_render::BlendOne;rs[storm_render::RenderDestinationBlend]=storm_render::BlendZero;material.Diffuse={1,1,1,1};for(int i:{storm_render::TransformWorld,storm_render::TransformView,storm_render::TransformProjection,storm_render::TransformTexture0,storm_render::TransformTexture1,storm_render::TransformTexture2,storm_render::TransformTexture3,storm_render::TransformTexture4,storm_render::TransformTexture5,storm_render::TransformTexture6,storm_render::TransformTexture7}){storm_render::Matrix m{};for(int k=0;k<4;k++)m.m[k][k]=1;matrices[i]=m;}}
void clearBindings(){if(drained)return;drained=true;hdrColor=nil;pendingClear={};pendingForestExpands.clear();sceneHudBoundaryCrossed=false;seaReflectionActiveCube=nullptr;seaReflectionPass=0;seaReflectionGeometryDrawnMask=0;advanceSceneDepthEpoch();synchronize();ffpSpecialization.reset();activeMaterialPipeline=nullptr;activeMaterialGeneric=nil;defaultMaterialSampler=nil;ffpCache.clear();indexedSpanCache.clear();rawBoundsCache.clear();inverseViewCached=false;rawBuffers.clear();dynamicRawUploads.clear();lightShaftMeshes.clear();lightShaftAuthored.clear();aimModelScope={};aimVolume.reset();shipFire.reset();shipFireSurface.clear();shipFireMaterialDraw=shipFireSceneClosed=false;finish();sceneColorSnapshot=nil;sceneDepthSnapshot=nil;hudSceneSnapshot=nil;snapshotDepthSource=nil;fxaaPass={};cinematicBloomA=nil;cinematicBloomB=nil;for(auto&texture:cinematicLuminance)texture=nil;cinematicLuminancePending=false;sceneDepthReady=waterSnapshotTaken=waterSnapshotReady=hudSceneSnapshotReady=false;for(unsigned i=0;i<8;++i){auto*old=textures[i];textures[i]=nullptr;boundTextures[i]={};if(old)old->Release();}auto release=[](auto*&p){auto*old=p;p=nullptr;if(old)old->Release();};release(vb);for(auto&stream:streams)release(stream.buffer);release(ib);release(vertexShader);release(pixelShader);release(declaration);metalFX.reset();sceneFramePrepared=sceneScaled=metalFXSceneClosed=sceneHDR=hdrLit=false;if(target!=back)release(target);else target=nullptr;if(zbuffer!=depth)release(zbuffer);else zbuffer=nullptr;release(back);release(depth);}
uint32_t Release()override{if(!refs)return 0;--refs;if(!draining&&refs==childRefs){draining=true;clearBindings();if(profile.trace.output)profile.trace.flush();draining=false;}auto remaining=refs;if(!remaining&&!draining){if(framePool){objc_autoreleasePoolPop(framePool);framePool=nullptr;}delete this;}return remaining;}
	 ~Device(){if(benchmarkActivity)[NSProcessInfo.processInfo endActivity:benchmarkActivity];storm::metal::skinning::registerProvider(nullptr);clearSkinningSources();if(markerDevice==this)markerDevice=nullptr;draining=true;clearBindings();gpuCapture.stop("device destroyed during capture");SDL_Metal_DestroyView(view);}
 void finish(bool finalizeShadowRegistry=false){if(encoder){[encoder endEncoding];encoder=nil;encoderBindings={};}encoderSamples=1;aimDirectPass=false;hasAimEncoderStamp=false;aimEncoderStamp={};if(finalizeShadowRegistry&&landShadow.prepass.frame&&landShadow.prepass.finished){if(landShadow.pendingPoint.valid&&!landShadow.packets.empty()){if(!command)command=[queue commandBuffer];landShadow.encodePendingPointCube(metal,command);}landShadow.finishRegistry();}}
 id<MTLTexture> sceneColor()const{return sceneHDR?hdrColor:displaySceneColor();}
 id<MTLTexture> displaySceneColor()const{return sceneScaled?metalFX.slots[sceneScaleSlot].color:back?back->gpu:nil;}
 id<MTLTexture> sceneDepth()const{return sceneScaled?metalFX.slots[sceneScaleSlot].depth:depth?depth->gpu:nil;}
 id<MTLTexture> renderColor()const{return target==back?sceneColor():target?target->gpu:nil;}
 // Only the finite geometry stage of the live sea cube sees world materials.
 // Other cube passes (sky, sun road) and the HUD must not inherit them.
 bool seaGeometryTarget()const{
  return seaReflectionPass==2&&seaReflectionActiveCube&&target&&target->slice<6&&
         target->gpu==seaReflectionActiveCube->gpu()&&zbuffer;
 }
 bool worldColorTarget()const{return (target==back&&zbuffer==depth)||seaGeometryTarget();}
 id<MTLTexture> renderDepth()const{
  if(seaGeometryTarget()&&zbuffer->gpu.pixelFormat==MTLPixelFormatDepth32Float&&zbuffer->gpu.width==seaReflectionActiveCube->gpu().width&&zbuffer->gpu.height==seaReflectionActiveCube->gpu().height)
   return seaReflectionActiveCube->reflectionRawDepthArray;
  return target==back&&zbuffer==depth?sceneDepth():zbuffer?zbuffer->gpu:nil;
 }
 bool reverseSceneDepth()const{return sceneReverseZEnabled&&zbuffer&&zbuffer==depth&&!landShadow.prepass.inPass;}
 MTLCompareFunction physicalDepthCompare()const{auto compare=(MTLCompareFunction)(rs[storm_render::RenderDepthCompare]-1);if(!reverseSceneDepth())return compare;switch(compare){case MTLCompareFunctionLess:return MTLCompareFunctionGreater;case MTLCompareFunctionLessEqual:return MTLCompareFunctionGreaterEqual;case MTLCompareFunctionGreater:return MTLCompareFunctionLess;case MTLCompareFunctionGreaterEqual:return MTLCompareFunctionLessEqual;default:return compare;}}
 simd_float4x4 physicalProjectionFor(bool reverse)const{simd_float4x4 p;std::memcpy(&p,&matrices.at(storm_render::TransformProjection),sizeof(p));if(reverse)for(auto&column:p.columns)column.z=column.w-column.z;return p;}
 simd_float4x4 physicalProjection()const{return physicalProjectionFor(reverseSceneDepth());}
 void invalidateProducerDepthBridge(){producerDepthBridge.queried=producerDepthBridge.valid=false;}
 void invalidateSeaMatrixBridge(){seaMatrixBridge.queried=seaMatrixBridge.valid=false;invalidateProducerDepthBridge();}
 // The pre-water snapshot deliberately survives water draws, but not a new
 // attachment generation or another depth writer after its capture.
 void advanceSceneDepthEpoch(){++sceneDepthEpoch;waterSnapshotReady=false;snapshotDepthSource=nil;invalidateSeaMatrixBridge();}
 bool seaBridgeCurrent()const{return seaMatrixBridge.queried&&seaMatrixBridge.color==target&&seaMatrixBridge.depth==zbuffer&&seaMatrixBridge.texture==renderDepth()&&seaMatrixBridge.epoch==sceneDepthEpoch&&!std::memcmp(&seaMatrixBridge.projection,&matrices.at(storm_render::TransformProjection),sizeof(simd_float4x4));}
 bool producerBridgeCurrent()const{const auto&b=producerDepthBridge;return b.queried&&b.color==target&&b.depth==zbuffer&&b.texture==renderDepth()&&b.epoch==sceneDepthEpoch&&!std::memcmp(&b.projection,&matrices.at(storm_render::TransformProjection),sizeof(b.projection));}
 bool consumeProducerMatrices(unsigned kind,const simd_float4*logical,simd_float4*physical,simd_float4*logicalZ=nullptr,const char**reason=nullptr){
  auto&b=producerDepthBridge;const char*failure=!b.valid?"missing publication":b.producer!=kind?"wrong producer":!producerBridgeCurrent()?"stale attachment, projection, or epoch":std::memcmp(b.logical,logical,sizeof(b.logical))?"logical matrix mismatch":nullptr;const bool matches=!failure;
  if(reason)*reason=failure;
  if(matches){std::memcpy(physical,b.physical,sizeof(b.physical));if(logicalZ)*logicalZ=b.logical[2];}
  invalidateProducerDepthBridge();return matches||!reverseSceneDepth();
 }
 storm_metal::SceneMSAA& sceneAA(){return sceneMSAA[sceneScaled?sceneScaleSlot+1:0];}
 bool prepareSceneFrame(bool discardColorDepth=false){
  if((sceneScaled||sceneHDR)&&!landShadow.prepass.inPass&&((target==back&&zbuffer!=depth)||(target!=back&&zbuffer==depth))&&!completeSceneScale(false))return false;
  if(sceneFramePrepared||sceneHudBoundaryCrossed||!back||target!=back||landShadow.prepass.inPass)return true;
  sceneFramePrepared=true;
  prepareScaledColor(discardColorDepth);
  auto output=displaySceneColor();
  if(!modernLighting||!depth||zbuffer!=depth||metalFXSceneClosed||
     interfaceBackSceneActive||output.pixelFormat!=MTLPixelFormatBGRA8Unorm||
     !fxaaPass.initialize(metal,output.pixelFormat)||!fxaaPass.seedPipeline)return true;
  if(!hdrColor||hdrColor.width!=output.width||hdrColor.height!=output.height){
   auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:output.width height:output.height mipmapped:NO];
   desc.storageMode=MTLStorageModePrivate;desc.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
   hdrColor=[metal newTextureWithDescriptor:desc];hdrColor.label=@"Extended scene RGB";
  }
  if(!hdrColor)return true;
  if(!discardColorDepth){
   finish();if(!command)command=[queue commandBuffer];
   if(!fxaaPass.encode(command,output,hdrColor,false))return true;
  }
  sceneHDR=true;sceneAA().invalidate(true,false);return true;
 }
 void prepareScaledColor(bool discardColorDepth){
  if(!upscalingMode||metalFXSceneClosed||!depth||zbuffer!=depth||back->gpu.pixelFormat!=MTLPixelFormatBGRA8Unorm||depth->gpu.pixelFormat!=MTLPixelFormatDepth32Float)return;
  sceneScaleSlot=flightRing.current;
  if(!metalFX.prepare(metal,back->desc.Width,back->desc.Height,upscalingMode))return;
  finish();if(!command)command=[queue commandBuffer];
  if(!discardColorDepth&&!metalFX.seed(command,metalFX.slots[sceneScaleSlot],back->gpu,depth->gpu))return;
  sceneScaled=true;advanceSceneDepthEpoch();if(!discardColorDepth)sceneAA().invalidate();
 }
 // Readbacks project without closing the FP16 scene. At the HUD boundary
 // combine tone mapping, optional FXAA and grading in one output draw.
 bool projectHDR(bool close,bool aa=false,unsigned grade=0,id<MTLTexture> lens=nil,id<MTLBuffer> exposure=nil){
  if(!sceneHDR)return true;
  if(!flushPendingClear())return false;
  finish();if(!command)command=[queue commandBuffer];
  if(!fxaaPass.encode(command,hdrColor,displaySceneColor(),aa,grade,hdrLit||waterSnapshotTaken,lens,exposure))return false;
  if(close){sceneHDR=false;sceneAA().invalidate(true,false);}
  if(aa)++fxaaFrames;
  return true;
 }
 bool materializeScene(){
  if(!projectHDR(false))return false;
  if(!sceneScaled)return true;
  flushPendingClear();finish();if(!command)command=[queue commandBuffer];
  sceneMSAA[0].invalidate();return metalFX.materialize(command,metalFX.slots[sceneScaleSlot],back->gpu,depth->gpu);
 }
 bool completeSceneScale(bool closesScene=true){
  if(!projectHDR(true))return false;
  if(!sceneScaled)return true;
  flushPendingClear();finish();if(!command)command=[queue commandBuffer];
  if(!metalFX.encode(command,metalFX.slots[sceneScaleSlot],back->gpu,depth->gpu)){
   std::fprintf(stderr,"[StormMetal] MetalFX encoding failed; preserving scene with native projection\n");if(!materializeScene())return false;
  }
  sceneScaled=false;sceneAA().invalidate();metalFXSceneClosed=closesScene;advanceSceneDepthEpoch();return true;
 }
 storm_render::Result copyDepthSurface(Surface*source,Surface*destination,storm_render::Rect from,storm_render::Rect to){
  if(!source||!destination||!(source->desc.Usage&storm_render::usage::depthStencil)||!(destination->desc.Usage&storm_render::usage::depthStencil)||!source->gpu||!destination->gpu||source->gpu==destination->gpu||source->gpu.pixelFormat!=MTLPixelFormatDepth32Float||destination->gpu.pixelFormat!=MTLPixelFormatDepth32Float||source->gpu.sampleCount!=1||destination->gpu.sampleCount!=1)return storm_render::result::invalidCall;
  if(from.left<0||from.top<0||from.right>int32_t(source->desc.Width)||from.bottom>int32_t(source->desc.Height)||to.left<0||to.top<0||to.right>int32_t(destination->desc.Width)||to.bottom>int32_t(destination->desc.Height)||from.right<=from.left||from.bottom<=from.top||to.right-to.left!=from.right-from.left||to.bottom-to.top!=from.bottom-from.top)return storm_render::result::invalidCall;
  const bool sourceMain=depth&&source->gpu==depth->gpu,destinationMain=depth&&destination->gpu==depth->gpu;
  const bool invert=sceneReverseZEnabled&&(sourceMain!=destinationMain);if(invert&&(source->slice||source->mip))return storm_render::result::invalidCall;
  if(invert&&!depthConventionCopyPipeline){
   const char*sourceCode=R"MSL(#include <metal_stdlib>
using namespace metal;
vertex float4 depth_copy_vs(uint i [[vertex_id]]){return float4(i==0?float2(-1,-1):i==1?float2(3,-1):float2(-1,3),0,1);}
struct DepthOut {float value [[depth(any)]];};
fragment DepthOut depth_copy_fs(float4 p [[position]],depth2d<float> source [[texture(0)]],constant uint4& rect [[buffer(0)]]) {uint2 coord=uint2(p.xy)-rect.zw+rect.xy;return {1.f-source.read(coord)};}
)MSL";
   NSError*error=nil;auto lib=[metal newLibraryWithSource:[NSString stringWithUTF8String:sourceCode] options:nil error:&error];if(!lib){fprintf(stderr,"[StormMetal] depth copy shader: %s\n",error.localizedDescription.UTF8String);return storm_render::result::failure;}
   auto descriptor=[MTLRenderPipelineDescriptor new];descriptor.vertexFunction=[lib newFunctionWithName:@"depth_copy_vs"];descriptor.fragmentFunction=[lib newFunctionWithName:@"depth_copy_fs"];descriptor.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
   depthConventionCopyPipeline=[metal newRenderPipelineStateWithDescriptor:descriptor error:&error];auto state=[MTLDepthStencilDescriptor new];state.depthCompareFunction=MTLCompareFunctionAlways;state.depthWriteEnabled=YES;depthConventionCopyState=[metal newDepthStencilStateWithDescriptor:state];
   if(!depthConventionCopyPipeline||!depthConventionCopyState){fprintf(stderr,"[StormMetal] depth copy pipeline: %s\n",error.localizedDescription.UTF8String);depthConventionCopyPipeline=nil;return storm_render::result::failure;}
  }
  if(destinationMain){if(!completeSceneScale(false))return storm_render::result::failure;}
  else if(sourceMain&&!materializeScene())return storm_render::result::failure;
  flushPendingClear();finish();if(!command)command=[queue commandBuffer];if(!command)return storm_render::result::failure;
  const NSUInteger width=NSUInteger(from.right-from.left),height=NSUInteger(from.bottom-from.top);
  if(invert){
   auto pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.depthAttachment.texture=destination->gpu;pass.depthAttachment.slice=destination->slice;pass.depthAttachment.level=destination->mip;pass.depthAttachment.loadAction=MTLLoadActionLoad;pass.depthAttachment.storeAction=MTLStoreActionStore;
   auto encoder=[command renderCommandEncoderWithDescriptor:pass];if(!encoder)return storm_render::result::failure;
   const simd_uint4 rect={uint32_t(from.left),uint32_t(from.top),uint32_t(to.left),uint32_t(to.top)};
   [encoder setRenderPipelineState:depthConventionCopyPipeline];[encoder setDepthStencilState:depthConventionCopyState];[encoder setFragmentTexture:source->gpu atIndex:0];[encoder setFragmentBytes:&rect length:sizeof(rect) atIndex:0];[encoder setScissorRect:MTLScissorRect{NSUInteger(to.left),NSUInteger(to.top),width,height}];[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[encoder endEncoding];
  }else{
   auto blit=[command blitCommandEncoder];if(!blit)return storm_render::result::failure;[blit copyFromTexture:source->gpu sourceSlice:source->slice sourceLevel:source->mip sourceOrigin:MTLOriginMake(from.left,from.top,0) sourceSize:MTLSizeMake(width,height,1) toTexture:destination->gpu destinationSlice:destination->slice destinationLevel:destination->mip destinationOrigin:MTLOriginMake(to.left,to.top,0)];[blit endEncoding];
  }
  destination->gpuDirty=true;invalidateSeaMatrixBridge();if(destinationMain){advanceSceneDepthEpoch();sceneDepthReady=false;sceneAA().invalidate(false,true);}return storm_render::result::ok;
 }
 bool prepareShipFireMaterial(){
  if(shipFireMaterialLibrary)return true;if(shipFireMaterialFailed)return false;
  NSError*error=nil;auto source=std::string("#define STORM_METAL_SHIP_FIRE_SURFACE 1\n")+materialShaderSource;
  shipFireMaterialLibrary=[metal newLibraryWithSource:[NSString stringWithUTF8String:source.c_str()] options:nil error:&error];
  if(!shipFireMaterialLibrary){std::fprintf(stderr,"[StormMetal] ship fire receiver shader: %s\n",error.localizedDescription.UTF8String);shipFireMaterialFailed=true;return false;}
  return true;
 }
 void bindFixedFunction(const Uniform&uniform,bool cloth=false){
  if(activeMaterialPipeline){
   const auto material=storm_metal::FfpSpecialization::material(uniform);
   auto specialized=ffpSpecialization.pipeline(metal,activeMaterialPipeline->library,
       activeMaterialPipeline->descriptor,activeMaterialKey,material);
   bindPipeline(specialized?specialized:activeMaterialGeneric);
  }
  if(!shipFireMaterialDraw){bindMaterialUniform(&uniform,sizeof(uniform));return;}
  ShipFireMaterialUniform extended{};extended.base=uniform;
  simd_float4x4 model;if(authoredWorldValid)model=authoredWorld;
  else{std::memcpy(&model,&matrices[storm_render::TransformWorld],sizeof(model));model.columns[3].xyz-=landShadow.worldOrigin;}
  shipFireSurface.fill(extended.surface,model,dynamicSkyElapsed);extended.surface.counts.y=cloth;
  bindMaterialUniform(&extended,sizeof(extended));
 }
 void bindMaterialUniform(const void*bytes,NSUInteger length){
  // Final draw data stays dynamic. Only its immutable upload is shared, using
  // the same completion-owned arena as the existing land sampling uniforms.
  if(preparedMaterialsEnabled){
   const uint64_t before=frameArena.allocations;const auto slice=frameArena.allocate(metal,length);
   if(slice.buffer&&slice.offset%256==0){
    std::memcpy(slice.data,bytes,length);
    [encoder setVertexBuffer:slice.buffer offset:slice.offset atIndex:1];
    [encoder setFragmentBuffer:slice.buffer offset:slice.offset atIndex:1];
    if(profile.enabled){profile.buffers+=frameArena.allocations-before;profile.bytes+=length;}
    return;
   }
  }
  [encoder setVertexBytes:bytes length:length atIndex:1];[encoder setFragmentBytes:bytes length:length atIndex:1];
 }
 void flushShipFire(){
  if(shipFire.empty())return;
  if(!back||target!=back||zbuffer!=depth||!depth||!sceneDepthReady||shipFireSceneClosed||landShadow.prepass.inPass){shipFire.clear();return;}
  flushPendingClear();finish();if(!command)command=[queue commandBuffer];
  if(seaLightCaptured)for(auto& volume:shipFire.volumes)
   volume.smoke=sceneSmoke.scatter(shipFire.camera.eye.xyz,volume.sourceRadius.xyz,shipFire.originAtDraw);
  sceneAA().invalidate(true,false);const auto count=shipFire.volumes.size();if(shipFire.encode(metal,command,sceneColor(),sceneDepth(),frameArena)&&profile.enabled){profile.draws+=3;profile.vertices+=count*150+3;profile.bytes+=count*sizeof(storm_metal::ShipFireVolume);}
 }
 void retireFlight(size_t slot,bool wait){auto&flight=flights[slot];if(!flight.command)return;const bool trackPerf=profile.enabled||storm::perf::IsActive();if(wait&&flight.command.status<MTLCommandBufferStatusCompleted){double waitBegin=trackPerf?FrameProfile::now():0;[flight.command waitUntilCompleted];if(trackPerf)profile.waitMs+=FrameProfile::now()-waitBegin;}if(flight.command.status<MTLCommandBufferStatusCompleted)return;if(profile.enabled)profile.commandComplete(flight.command,flight.frame);if(flight.command.GPUStartTime>0&&flight.command.GPUEndTime>=flight.command.GPUStartTime){const double cmdGpuMs=(flight.command.GPUEndTime-flight.command.GPUStartTime)*1000.;lightShafts.observeFrameGPU(cmdGpuMs);if(storm::perf::IsActive())storm::perf::RecordGpuCommandDuration(cmdGpuMs);}if(flight.command.error)fprintf(stderr,"[StormMetal] command error %s\n",flight.command.error.localizedDescription.UTF8String);if(flight.luminancePending&&flight.command.status==MTLCommandBufferStatusCompleted){float luminance=0;auto texture=cinematicLuminance[slot];[texture getBytes:&luminance bytesPerRow:sizeof(luminance) fromRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0];auto now=std::chrono::steady_clock::now();float seconds=cinematicLastFrame.time_since_epoch().count()?std::chrono::duration<float>(now-cinematicLastFrame).count():1.f/60.f;cinematicLastFrame=now;if(std::isfinite(luminance))cinematicExposure.update(luminance,seconds);}frameArena.rewindAfterCompletion(slot,flight.command);flight={};flightRing.retire(slot);}
 void retireCompletedFlights(){for(size_t slot=0;slot<flights.size();++slot)retireFlight(slot,false);}
 void prepareFrameSlot(){advanceSceneDepthEpoch();waterSnapshotTaken=false;seaLensInput={};advancedParticleArenaBytes=0;++frameCounter;++dynamicSkyFrame;++seaReflectionFrame;retireCompletedFlights();const size_t slot=flightRing.current;if(flightRing.mustWaitBeforeReuse())retireFlight(slot,true);frameArena.select(slot);}
 bool beginDynamicSky(float hour,float deltaSeconds,float coverage,float density,float windAngle,float windSpeed,float legacyBlend,float sunX,float sunY,float sunZ,uint32_t fogColor){
  dynamicSkyInput.hour=hour; // Weather remains the aim daylight owner with authored sky too.
  dynamicSkyActive=false;if(!metal)return false;
  if(!dynamicSkyLibrary){NSError*error=nil;dynamicSkyLibrary=[metal newLibraryWithSource:[NSString stringWithUTF8String:(std::string(storm_metal::dynamicSkyShaderSource)+storm_metal::localWeatherMSL).c_str()] options:nil error:&error];if(!dynamicSkyLibrary){fprintf(stderr,"[StormMetal] dynamic sky compile: %s; retaining authored sky\n",error.localizedDescription.UTF8String);dynamicSkyEnabled=false;return false;}}
  // Native WEATHER already smooths the parcel. Sky, rain, fog and source light
  // consume that same state, without a second four-second cloud transition.
  dynamicSkyTemporal.coverage=storm_metal::finiteSkyClamp(coverage,.38f,0.f,1.f);dynamicSkyTemporal.density=storm_metal::finiteSkyClamp(density,.55f,0.f,1.f);dynamicSkyWeatherSeeded=true;
  const float visualDelta=storm_metal::finiteSkyClamp(deltaSeconds,0.f,0.f,.1f);
  if(visualDelta>0.f&&dynamicSkyWeatherFrame!=dynamicSkyFrame){dynamicSkyWeatherFrame=dynamicSkyFrame;dynamicSkyElapsed=std::min(1'000'000.f,dynamicSkyElapsed+visualDelta);dynamicSkyPhase=storm_metal::advanceDynamicSkyPhase(dynamicSkyPhase,windAngle,windSpeed,visualDelta);}
  dynamicSkyInput={hour,dynamicSkyElapsed,dynamicSkyTemporal.coverage,dynamicSkyTemporal.density,windAngle,windSpeed,legacyBlend,dynamicSkyPhase.x,dynamicSkyPhase.y,{sunX,sunY,sunZ}};
  dynamicSkyInput.authoredLighting=modernLighting;
  dynamicSkyFog=color(fogColor).xyz;
  authoredSkyFrame=dynamicSkyFrame;
  if(!dynamicSkyEnabled){
   const auto weather=storm_metal::makeDynamicSkyUniform(dynamicSkyInput,dynamicSkyFog);
   if(authoredAir.tint[3]>0.f&&!volumetricSky.fogMatches(dynamicSkyFrame,weather,authoredAir,airOrientation)
       &&volumetricSky.prepareFog(metal,dynamicSkyLibrary)){
    finish();if(!command)command=[queue commandBuffer];
    volumetricSky.encodeFog(command,dynamicSkyFrame,weather,authoredAir,airOrientation);
   }
   dynamicSkyActive=true;return true;
  }
  finish();if(!command)command=[queue commandBuffer];auto weather=storm_metal::makeDynamicSkyUniform(dynamicSkyInput,dynamicSkyFog);
  if(!volumetricSky.encodeAir(metal,dynamicSkyLibrary,command,dynamicSkyFrame,weather,authoredAir,airOrientation)){fprintf(stderr,"[StormMetal] atmosphere allocation/input failure; retaining authored sky\n");dynamicSkyEnabled=false;return false;}
  std::array<simd_float4,5> incident{};incident[0].x=1.f;
  if(deckSkyReady&&seaFill[0].w>0.f&&(rs[storm_render::RenderAmbient]&0x00ffffffu)==seaFillWeatherAmbient){
   incident[1]=simd_make_float4(seaFill[0].xyz,1.f);
   for(unsigned i=1;i<4;++i)incident[1+i]=seaFill[i];
  }else{
   const auto amb=color(rs[storm_render::RenderAmbient]);
   const auto phase=storm_metal::panoramaPhase(dynamicSkyInput.hour,true);
   const float skyScale=.05f+.45f*std::max(phase.x,phase.y*.65f);
   incident[1]=simd_make_float4(amb.xyz*skyScale,1.f);
  }
  for(unsigned i=0;i<8;++i)if(enabled[i]&&lights[i].Type==storm_render::LightKind::Directional){incident[0].yzw+=simd_make_float3(lights[i].Diffuse.r,lights[i].Diffuse.g,lights[i].Diffuse.b);}
  weatherLight=frameArena.allocate(metal,sizeof(incident));if(!weatherLight.buffer)return false;std::memcpy(weatherLight.data,incident.data(),sizeof(incident));
  simd_float4x4 view,projection;memcpy(&view,&matrices[storm_render::TransformView],64);memcpy(&projection,&matrices[storm_render::TransformProjection],64);
  if(!localWeather.encode(metal,dynamicSkyLibrary,command,dynamicSkyFrame,weather,view,projection,landShadow.worldOrigin,volumetricSky.shape,volumetricSky.detail,volumetricSky.weatherNoise,volumetricSky.atmosphere,weatherLight.buffer,!(landShadow.locationActive&&landShadow.indoor),weatherLight.offset))return false;
  dynamicSkyActive=true;return true;
 }
 void setAuthoredSkyFog(void*const*sources,float amount,float rotation,const storm_metal::AuthoredAir* air){
  storm_metal::VolumetricSky::AuthoredTextures textures{};
  if(sources){bool valid=true;for(unsigned i=0;i<textures.size();++i){auto*texture=asTexture(static_cast<storm_render::BaseTexture*>(sources[i]));textures[i]=texture?texture->gpu():nil;valid&=textures[i]!=nil;}if(!valid)textures={};}
  if(sources||!air)authoredFogTextures=textures;
  authoredAir=air?*air:storm_metal::AuthoredAir{};
  airOrientation={std::clamp(amount,0.f,1.f),rotation};
 }
 bool wantsSeaFill()const{return authoredSeaFillEnabled&&modernLighting&&!cloudFieldCurrent();}
 void setSeaFill(const storm_metal::AuthoredSeaFill* fill,uint32_t weatherAmbient){
  seaFill={};deckSkyReady=fill && fill->valid;
  if(!deckSkyReady)return;
  deckSkyYaw=fill->yaw;
  for(unsigned i=0;i<deckSkyBins.size();++i){
   uint32_t c=0;for(float channel:fill->radiance[i])c=(c<<8)|uint32_t(std::clamp(channel,0.f,1.f)*255.f+.5f);
   deckSkyBins[i]=c;
  }
  seaFillWeatherAmbient=weatherAmbient&0x00ffffffu;
  for(unsigned i=0;i<4;++i)seaFill[i]={fill->sh[i][0],fill->sh[i][1],fill->sh[i][2],i==0?fill->ambientRemainder:0.f};
 }
 bool usesSeaFill()const{
  // Only replace the same ambient contribution we budgeted against. A scoped
  // receiver override (e.g. fading a sinking hull) must retain its own light.
  return wantsSeaFill()&&seaFill[0].w>0.f&&(rs[storm_render::RenderAmbient]&0x00ffffffu)==seaFillWeatherAmbient&&
         !landShadow.locationActive&&
         !landShadow.prepass.inPass&&!offscreenPointCasterDepth&&!worldMapModelRole&&
         !interfaceBackSceneActive&&!hudSceneSnapshotReady;
 }
 void endDynamicSky(){dynamicSkyActive=false;}
 bool cloudFieldCurrent()const{return dynamicSkyEnabled&&volumetricSky.primed&&volumetricSky.lastFrame==dynamicSkyFrame;}
 bool atmosphereCurrent()const{return dynamicSkyEnabled&&volumetricSky.airPrimed&&volumetricSky.airFrame==dynamicSkyFrame;}
 bool authoredFogCurrent()const{return !dynamicSkyEnabled&&volumetricSky.fogEnvironment!=nil&&volumetricSky.fogFrame==dynamicSkyFrame&&authoredAir.tint[3]>0.f;}
 bool skyFogEnvironmentCurrent()const{return atmosphereCurrent()||authoredFogCurrent();}
 bool prepareLocalWeather(){
  if(!atmosphereCurrent())return true;
  simd_float4x4 view,projection;memcpy(&view,&matrices[storm_render::TransformView],64);memcpy(&projection,&matrices[storm_render::TransformProjection],64);
  const bool outdoor=!(landShadow.locationActive&&landShadow.indoor);
  if(!outdoor&&!localWeather.current)return true;
  if(outdoor&&localWeather.matches(dynamicSkyFrame,view,projection,landShadow.worldOrigin))return true;
  // Reflections replace the view-dependent volume. Restore the consuming view
  // before opening its render encoder, rather than sampling a cube-face field.
  finish();if(!command)command=[queue commandBuffer];
  const auto weather=storm_metal::makeDynamicSkyUniform(dynamicSkyInput,dynamicSkyFog);
  return localWeather.encode(metal,dynamicSkyLibrary,command,dynamicSkyFrame,weather,view,projection,landShadow.worldOrigin,volumetricSky.shape,volumetricSky.detail,volumetricSky.weatherNoise,volumetricSky.atmosphere,weatherLight.buffer,outdoor,weatherLight.offset);
 }
 bool outdoorSkyLightingReady()const{return cloudFieldCurrent()&&volumetricSky.surfaceLightingReady&&!interfaceBackSceneActive&&!(landShadow.locationActive&&landShadow.indoor);}
 simd_float4 outdoorSunBalance()const{
  if(!modernLighting||(landShadow.locationActive&&landShadow.indoor))return simd_make_float4(1.f,1.f,1.f,1.f);
  if(landShadow.locationActive)return simd_make_float4(1.05f,0.95f,0.96f,1.f);
  float sunY=storm_metal::dynamicSkySunDirection(dynamicSkyInput.hour).y;
  for(unsigned i=0;i<8;++i)if(enabled[i]&&lights[i].Type==storm_render::LightKind::Directional){sunY=-lights[i].Direction.y;break;}
  const float day=std::clamp((sunY-.08f)/.18f,0.f,1.f);
  const simd_float4 twilight={1.03f,0.99f,0.98f,1.f},daylight={1.08f,1.08f,1.10f,1.f};
  return twilight+(daylight-twilight)*day;
 }
 simd_float4 outdoorSolarGain()const{return outdoorSkyLightingReady()?simd_make_float4(volumetricSky.surfaceSpectrum*volumetricSky.surfaceTransmission,1.f):simd_make_float4(1.f,1.f,1.f,1.f);}
 // Re-evaluate from draw-local weather state. A scoped ambient override
 // (e.g. a fading hull) must never be cached into the next material.
 struct SurfaceLight {
  const std::array<simd_float4,4>* sky;
  float ambientWeight;
  simd_float4 sunGain;
  simd_float3 diffuse(simd_float3 ambient,simd_float3 normal)const{
   return sky?ambient*ambientWeight+storm_metal::skyIrradiance(normal,sky->data()):ambient;
  }
 };
 SurfaceLight surfaceLight(bool allowSea=true)const{
  const auto gain=outdoorSolarGain()*outdoorSunBalance();
  if(outdoorSkyLightingReady())return {&volumetricSky.surfaceIrradiance,0.f,gain};
  if(allowSea&&usesSeaFill())return {&seaFill,seaFill[0].w,gain};
  return {nullptr,1.f,gain};
 }
 struct MarineLight {
  simd_float3 sky,incident;
  storm_weather_surface::Color paletteAmbient;
 };
 MarineLight marineLight(const SurfaceLight& light)const{
  const auto up=simd_make_float3(0.f,1.f,0.f);
  const auto sky=light.diffuse(color(rs[storm_render::RenderAmbient]).xyz,up);
  auto incident=sky;
  for(unsigned i=0;i<8;i++)if(enabled[i]&&lights[i].Type==storm_render::LightKind::Directional){
   const auto& l=lights[i];
   const auto dir=simd_make_float3(l.Direction.x,l.Direction.y,l.Direction.z);
   const float norm2=simd_length_squared(dir);
   if(norm2>1.e-8f&&std::isfinite(norm2))
    incident+=simd_make_float3(l.Diffuse.r,l.Diffuse.g,l.Diffuse.b)*light.sunGain.xyz*std::max(0.f,-dir.y/std::sqrt(norm2));
  }
  // The procedural sky supplies linear radiance; authored skies and
  // compatibility materials already use Storm's display-space values.
  auto tint=simd_clamp(light.sky==&volumetricSky.surfaceIrradiance?incident*.35f:sky,0.f,1.f);
  return {sky,incident,{tint.x,tint.y,tint.z}};
 }
 void prepareGrassLighting(simd_float4*vc)const{
  const auto light=surfaceLight();
  if(!light.sky)return;
  vc[37].xyz=light.diffuse(vc[37].xyz,{0,1,0});
  vc[38].xyz*=light.sunGain.xyz;
 }
 bool encodeSceneAmbientOcclusion(simd_float4x4 inverseProjection,float cap,float radius=.85f,float intensity=1.15f,float distanceRadiusSlope=0.f,id<MTLTexture> depthSource=nil,id<MTLTexture> surfaceDepth=nil,float bias=.035f){
  return ambientOcclusion.encode(metal,command,depthSource?:sceneDepth(),hudSceneSnapshot,sceneColor(),
      inverseProjection,cap,radius,intensity,distanceRadiusSlope,surfaceDepth,bias,sceneReverseZEnabled);
 }
 void bindSkyFog(){
  simd_float4x4 view,projection=physicalProjection();memcpy(&view,&matrices[storm_render::TransformView],64);
  const auto viewport=screenViewport();
  const bool reverse=reverseSceneDepth();
  const bool photo=submissionCacheEnabled&&authoredFogCurrent()&&!skyFogActive;
  auto& cache=encoderBindings;
  if(photo&&cache.photoAir&&cache.reverseAir==reverse&&simd_all(cache.airViewport==viewport)&&
     !std::memcmp(&cache.airView,&view,sizeof(view))&&!std::memcmp(&cache.airProjection,&projection,sizeof(projection)))return;
  cache.photoAir=photo;
  if(photo){cache.reverseAir=reverse;cache.airView=view;cache.airProjection=projection;cache.airViewport=viewport;}
  auto draw=storm_metal::makeSkyFogDraw(simd_inverse(simd_mul(projection,view)),viewport,skyFogEnvironmentCurrent(),skyFogActive,reverse);
  if(atmosphereCurrent()&&localWeather.transport){
   localWeather.bind(encoder,draw,landShadow.worldOrigin);
   draw.options.w=rs[storm_render::RenderBlend]?(rs[storm_render::RenderDestinationBlend]==storm_render::BlendOne?1.f:rs[storm_render::RenderSourceBlend]==storm_render::BlendOne&&rs[storm_render::RenderDestinationBlend]==storm_render::BlendInverseSourceAlpha?2.f:0.f):0.f;
   draw.options.z*=float(!(landShadow.locationActive&&landShadow.indoor));
  }else [encoder setFragmentTexture:volumetricSky.shape atIndex:27];
  [encoder setFragmentBytes:&draw length:sizeof(draw) atIndex:9];[encoder setFragmentTexture:volumetricSky.fogEnvironment atIndex:26];
 }
 simd_float4 solarDirectionBlend()const{
  if(!cloudFieldCurrent())return {};
  auto input=storm_metal::makeDynamicSkyUniform(dynamicSkyInput,dynamicSkyFog);
  return simd_make_float4(input.sunDirection_hour.xyz,volumetricSky.blend);
 }
 bool beginSolarVisual(){if(solarVisualActive)return false;solarVisualActive=true;return true;}
 void endSolarVisual(){solarVisualActive=false;solarShape=0;}
 storm_metal::DynamicSolarShapeUniform solarShapeParameters{};
 bool beginSolarShape(uint32_t shape,float halfSize,float distance){
  if(solarShape||!solarVisualActive||!cloudFieldCurrent()||shape<1||shape>2||!std::isfinite(halfSize)||!std::isfinite(distance)||halfSize<=0.f||distance<=0.f)return false;
  solarShape=shape;solarShapeParameters.cameraUp_extent.w=halfSize/distance;return true;
 }
 void endSolarShape(){solarShape=0;}
 void bindSolarVisual(){
  const auto direction=solarDirectionBlend();[encoder setFragmentBytes:&direction length:sizeof(direction) atIndex:8];
  simd_float4x4 view;memcpy(&view,&matrices[storm_render::TransformView],64);auto camera=simd_inverse(view);
  solarShapeParameters.cameraRight_shape=simd_make_float4(simd_normalize(camera.columns[0].xyz),float(solarShape));
  solarShapeParameters.cameraUp_extent.xyz=simd_normalize(camera.columns[1].xyz);
  [encoder setFragmentBytes:&solarShapeParameters length:sizeof(solarShapeParameters) atIndex:10];
  bindShadowTexture(volumetricSky.clouds[volumetricSky.from],16);bindShadowTexture(volumetricSky.clouds[volumetricSky.to],17);
  bindShadowTexture(volumetricSky.transmittance,18);
 }
 simd_float4x4 worldBillboardView()const{
  simd_float4x4 view;memcpy(&view,&matrices.at(storm_render::TransformView),64);
 auto origin=matrix_identity_float4x4;origin.columns[3]=simd_make_float4(landShadow.worldOrigin,1.f);
  return simd_mul(view,origin);
 }
 bool drawSkyStars(const BridgeBillboard*stars,uint32_t count,float,float){
  if(!dynamicSkyLibrary||authoredSkyFrame!=dynamicSkyFrame)return false;
  const bool clouds=cloudFieldCurrent();
  auto vertices=submissionBuffer(stars,size_t(count)*sizeof(*stars));if(!vertices.buffer)return false;
  if(storm_render::failed(applyState(clouds?0x10000ull:0x10001ull,dynamicSkyLibrary,@"dynamic_stars_vs",clouds?@"dynamic_stars_fs":@"authored_stars_fs")))return false;
  prepareFixedFunction();storm_metal::DynamicStarDrawUniform draw{};draw.view=worldBillboardView();draw.projection=physicalProjection();draw.camera=simd_inverse(draw.view).columns[3];
  draw.scale_blend=storm_metal::starRaster(screenViewport(),volumetricSky.blend);
  [encoder setVertexBytes:&draw length:sizeof(draw) atIndex:1];bindVertexBuffer0(vertices.buffer,vertices.offset);
  if(clouds){[encoder setFragmentBytes:&draw length:sizeof(draw) atIndex:1];invalidateMaterialResources();volumetricSky.bind(encoder);bindSkyFog();}
  [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:size_t(count)*6];return true;
 }
 bool beginSkyFog(uint32_t fogColor){skyFogActive=false;if(!metal)return false;skyFogColor=color(fogColor).xyz;skyFogActive=true;return true;}
 void endSkyFog(){skyFogActive=false;}
 id<MTLRenderPipelineState> postFXPipeline(NSString* fragment,MTLPixelFormat format){auto d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[cinematicPostFXLibrary newFunctionWithName:@"cinematic_postfx_vs"];d.fragmentFunction=[cinematicPostFXLibrary newFunctionWithName:fragment];d.colorAttachments[0].pixelFormat=format;NSError*error=nil;auto p=[metal newRenderPipelineStateWithDescriptor:d error:&error];if(!p)fprintf(stderr,"[StormMetal] cinematic postfx pipeline %s: %s\n",fragment.UTF8String,error.localizedDescription.UTF8String);return p;}
 bool prepareCinematicPostFX(){
  if(!cinematicPostFXLibrary){NSError*error=nil;cinematicPostFXLibrary=[metal newLibraryWithSource:[NSString stringWithUTF8String:cinematicPostFXShaderSource] options:nil error:&error];if(!cinematicPostFXLibrary){fprintf(stderr,"[StormMetal] cinematic postfx compile: %s\n",error.localizedDescription.UTF8String);return false;}cinematicBrightPipeline=postFXPipeline(@"cinematic_bright_fs",MTLPixelFormatRGBA16Float);cinematicBlurPipeline=postFXPipeline(@"cinematic_blur_fs",MTLPixelFormatRGBA16Float);cinematicCompositePipeline=postFXPipeline(@"cinematic_composite_fs",sceneColor().pixelFormat);cinematicLuminancePipeline=postFXPipeline(@"cinematic_luminance_fs",MTLPixelFormatR32Float);auto d=[MTLSamplerDescriptor new];d.minFilter=d.magFilter=MTLSamplerMinMagFilterLinear;d.sAddressMode=d.tAddressMode=MTLSamplerAddressModeClampToEdge;cinematicSampler=[metal newSamplerStateWithDescriptor:d];}
  auto plan=CinematicPostFXPlan::halfResolution(sceneColor().width,sceneColor().height);if(!plan.valid())return false;if(!cinematicBloomA||cinematicBloomA.width!=plan.bloomWidth||cinematicBloomA.height!=plan.bloomHeight||cinematicBloomA.pixelFormat!=MTLPixelFormatRGBA16Float){auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:plan.bloomWidth height:plan.bloomHeight mipmapped:NO];d.storageMode=MTLStorageModePrivate;d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;cinematicBloomA=[metal newTextureWithDescriptor:d];cinematicBloomB=[metal newTextureWithDescriptor:d];}for(auto&texture:cinematicLuminance)if(!texture){auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:1 height:1 mipmapped:NO];d.storageMode=MTLStorageModeShared;d.usage=MTLTextureUsageRenderTarget;texture=[metal newTextureWithDescriptor:d];}return cinematicBrightPipeline&&cinematicBlurPipeline&&cinematicCompositePipeline&&cinematicLuminancePipeline&&cinematicSampler&&cinematicBloomA&&cinematicBloomB&&cinematicLuminance[flightRing.current];
 }
 void encodePostFXPass(id<MTLTexture> destination,id<MTLRenderPipelineState> pipeline,id<MTLTexture> source,const CinematicPostFXUniforms&u){auto p=[MTLRenderPassDescriptor renderPassDescriptor];p.colorAttachments[0].texture=destination;p.colorAttachments[0].loadAction=MTLLoadActionDontCare;p.colorAttachments[0].storeAction=MTLStoreActionStore;auto e=[command renderCommandEncoderWithDescriptor:p];[e setRenderPipelineState:pipeline];[e setFragmentTexture:source atIndex:0];[e setFragmentBytes:&u length:sizeof(u) atIndex:0];[e setFragmentSamplerState:cinematicSampler atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e endEncoding];}
 bool encodeCinematicScene(){
  if(!prepareCinematicPostFX())return false;CinematicPostFXUniforms u=cinematicSceneTuning(landShadow.locationActive&&landShadow.indoor);u.edgeBlendEnabled=antialiasingMode==storm_metal::AntialiasingMode::Off?1.f:0.f;
  u.exposure*=cinematicExposure.value;
  encodePostFXPass(cinematicBloomA,cinematicBrightPipeline,hudSceneSnapshot,u);u.blurAxisX=1;u.blurAxisY=0;encodePostFXPass(cinematicBloomB,cinematicBlurPipeline,cinematicBloomA,u);u.blurAxisX=0;u.blurAxisY=1;encodePostFXPass(cinematicBloomA,cinematicBlurPipeline,cinematicBloomB,u);
  auto p=[MTLRenderPassDescriptor renderPassDescriptor];p.colorAttachments[0].texture=sceneColor();p.colorAttachments[0].loadAction=MTLLoadActionDontCare;p.colorAttachments[0].storeAction=MTLStoreActionStore;auto e=[command renderCommandEncoderWithDescriptor:p];[e setRenderPipelineState:cinematicCompositePipeline];[e setFragmentTexture:hudSceneSnapshot atIndex:0];[e setFragmentTexture:cinematicBloomA atIndex:1];[e setFragmentTexture:cinematicBloomB atIndex:2];[e setFragmentBytes:&u length:sizeof(u) atIndex:0];[e setFragmentSamplerState:cinematicSampler atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e endEncoding];
  p=[MTLRenderPassDescriptor renderPassDescriptor];p.colorAttachments[0].texture=cinematicLuminance[flightRing.current];p.colorAttachments[0].loadAction=MTLLoadActionDontCare;p.colorAttachments[0].storeAction=MTLStoreActionStore;e=[command renderCommandEncoderWithDescriptor:p];[e setRenderPipelineState:cinematicLuminancePipeline];[e setFragmentTexture:hudSceneSnapshot atIndex:0];[e setFragmentSamplerState:cinematicSampler atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e endEncoding];cinematicLuminancePending=true;
  ++cinematicPostFXFrames;return true;
 }
 void dispatchPendingForestExpands(){
  if(pendingForestExpands.empty())return;
  if(!command)command=[queue commandBuffer];
  if(!command||!forestExpandKernel){pendingForestExpands.clear();return;}
  auto compute=[command computeCommandEncoder];
  if(compute){
   [compute setComputePipelineState:forestExpandKernel];
   const NSUInteger tg=std::min(NSUInteger(256),forestExpandKernel.maxTotalThreadsPerThreadgroup);
   for(const auto&item:pendingForestExpands){
    [compute setBuffer:item.mesh offset:item.meshOffset atIndex:0];
    [compute setBuffer:item.instances offset:item.instancesOffset atIndex:1];
    [compute setBytes:&item.deform length:sizeof(item.deform) atIndex:2];
    [compute setBuffer:item.expanded offset:item.expandedOffset atIndex:3];
    [compute setBuffer:item.indices offset:item.indicesOffset atIndex:4];
    [compute dispatchThreads:MTLSizeMake(item.expandedCount,1,1) threadsPerThreadgroup:MTLSizeMake(tg,1,1)];
   }
   [compute endEncoding];
  }
  pendingForestExpands.clear();
 }
 simd_float3 shadowCameraWorld(){
  simd_float4x4 viewMatrix;std::memcpy(&viewMatrix,&matrices[storm_render::TransformView],sizeof(viewMatrix));
  return inverseViewForDraw(viewMatrix).columns[3].xyz-landShadow.worldOrigin;
 }
 void resolveTraversalShadow(){
  if(!back||target!=back||!landShadow.enabled||landShadow.locationActive||landShadow.resolved||landShadow.packets.empty()||zbuffer!=depth)return;
  if(std::none_of(landShadow.packets.begin(),landShadow.packets.end(),[](const auto&p){return p.receiverVisible;})){landShadow.resolved=true;return;}
  std::vector<storm_metal::sea_point_shadow::LightSnapshot> snapshots;
  for(const auto&packet:landShadow.packets)if(LandShadow::canReceivePoints(packet)){
   for(unsigned n=0;n<packet.lampCount;n++){
    const auto& frozen=landShadow.traversalLamps[packet.lampFirst+n];
    const auto pos=frozen.lamp.positionRange,rgb=frozen.lamp.color;
    snapshots.push_back({frozen.id,{pos.x,pos.y,pos.z},pos.w,{rgb.x,rgb.y,rgb.z},true,true});
   }
   for(unsigned slot=0;slot<8;slot++){
   const auto&receiver=packet.rawReceiver;const uint32_t bit=1u<<slot;
   if(!(receiver.lightMask&bit)||receiver.directionalMask&bit||receiver.spotMask&bit)continue;
   const auto influence=receiver.lightPositionRange[slot];
   if(std::isfinite(influence.x)&&std::isfinite(influence.y)&&std::isfinite(influence.z)&&std::isfinite(influence.w)&&
      LandShadow::knownRegistryBounds(packet)&&!storm_metal::point_shadow::LifecycleModel::intersects(packet.registryBounds,influence.xyz,influence.w))continue;
   snapshots.push_back({receiver.lightIds[slot],{receiver.lightPositionRange[slot].x,receiver.lightPositionRange[slot].y,receiver.lightPositionRange[slot].z},receiver.lightPositionRange[slot].w,{receiver.lightDiffuse[slot].x,receiver.lightDiffuse[slot].y,receiver.lightDiffuse[slot].z},true,true});
  }
  }
  std::array<storm_metal::sea_point_shadow::LightSnapshot,8> selected{};
  const unsigned pointCount=unsigned(storm_metal::sea_point_shadow::selectUnique(snapshots.data(),snapshots.size(),selected));
  const auto sun=landShadow.traversalSunSnapshot();
  const bool sunEnabled=sun.valid;
  const simd_float3 direction=sun.direction;
  if((!sunEnabled||simd_length(direction)<=.001f)&&!pointCount){landShadow.resolved=true;return;}
flushPendingClear();finish();if(!prepareLocalWeather())return;if(!command)command=[queue commandBuffer];dispatchPendingForestExpands();landShadow.fogEnvironment=skyFogEnvironmentCurrent()?volumetricSky.fogEnvironment:nil;localWeather.bind(nil,landShadow.localFog,landShadow.worldOrigin);landShadow.localFog.options.z*=float(atmosphereCurrent()&&!(landShadow.locationActive&&landShadow.indoor));landShadow.localVolume=localWeather.transport ?: volumetricSky.shape;bool applied=false;simd_float4x4 sunLight{};simd_float3 sunEye{};const simd_float4x4*combinedSun=nullptr;
  if(sunEnabled&&simd_length(direction)>.001f){
   sunEye=shadowCameraWorld();
   if(pointCount){
    if(landShadow.encode(metal,command,sceneColor(),sceneDepth(),sunEye,direction,false,&sunLight)){
     applied=true;combinedSun=&sunLight;
    }
   }else applied|=landShadow.encode(metal,command,sceneColor(),sceneDepth(),sunEye,direction);
  }
  if(pointCount&&landShadow.beginTraversalPointFrame()){
   landShadow.finishRegistry();std::array<LandShadow::TraversalPoint,8> points{};unsigned ready=0;
   // These lamps were consumed by this frame's visible receiver packets. Their
   // authored Range bounds illumination; camera distance cannot discard shadows.
   for(unsigned i=0;i<pointCount;i++){const auto&light=selected[i];const simd_float3 absolute={light.position[0],light.position[1],light.position[2]},relative=absolute-landShadow.worldOrigin;const float position[]={relative.x,relative.y,relative.z};if(landShadow.encodePointCube(metal,command,light.id,position,light.range))points[ready++]={light.id,absolute,light.range};}
   if(ready)applied|=landShadow.encodeTraversalPointReceivers(metal,command,sceneColor(),sceneDepth(),points.data(),ready,combinedSun);
   else if(combinedSun)applied|=landShadow.encode(metal,command,sceneColor(),sceneDepth(),sunEye,direction);
   landShadow.endTraversalPointFrame();
  }
  if(applied)sceneAA().invalidate(true,false);landShadow.resolved=true;landShadow.applied|=applied;
  static uint64_t traversalShadowReportTick=0;
  if(profile.enabled&&(++traversalShadowReportTick&127u)==0u){unsigned rawReceivers=0,directionalReceivers=0,skinnedPackets=0;for(const auto&packet:landShadow.packets){if(packet.raw&&packet.rawReceiver.receiverEnabled)++rawReceivers;if(packet.raw&&packet.rawReceiver.directionalMask)++directionalReceivers;if(packet.skinPalette)++skinnedPackets;}fprintf(stderr,"[StormMetal] sea shadow resolve: packets=%zu scopes=(%u,%u,%u) rawReceivers=%u directionalReceivers=%u skinned=%u sun=%d points=%u applied=%d candidates=%llu candidateScopes=(%llu,%llu,%llu) raw=%llu shadow=%llu packets=(raw:%llu,converted:%llu) fastReturn=%llu rejects=(collect:%llu,depth:%llu,alpha:%llu,index:%llu,dynamic:%llu,generated:%llu,special:%llu,uv:%llu)\n",landShadow.packets.size(),landShadow.registryDraws[0],landShadow.registryDraws[1],landShadow.registryDraws[2],rawReceivers,directionalReceivers,skinnedPackets,sunEnabled?1:0,pointCount,applied?1:0,seaGeometryCandidates,seaCandidateScopes[0],seaCandidateScopes[1],seaCandidateScopes[2],seaRawEligible,seaShadowEligible,seaRawPackets,seaConvertedPackets,seaFastReturns,seaRejects[0],seaRejects[1],seaRejects[2],seaRejects[3],seaRejects[4],seaRejects[5],seaRejects[6],seaRejects[7]);}
 }
 bool copySceneForPostFX(){
  if(!hudSceneSnapshot||hudSceneSnapshot.width!=sceneColor().width||hudSceneSnapshot.height!=sceneColor().height||hudSceneSnapshot.pixelFormat!=sceneColor().pixelFormat){
   auto descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:sceneColor().pixelFormat width:sceneColor().width height:sceneColor().height mipmapped:NO];descriptor.storageMode=MTLStorageModePrivate;descriptor.usage=MTLTextureUsageShaderRead;hudSceneSnapshot=[metal newTextureWithDescriptor:descriptor];
  }
  if(!hudSceneSnapshot)return false;auto blit=[command blitCommandEncoder];if(!blit)return false;
  [blit copyFromTexture:sceneColor() sourceSlice:back->slice sourceLevel:back->mip sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(sceneColor().width,sceneColor().height,1) toTexture:hudSceneSnapshot destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];[blit endEncoding];return true;
 }
 void captureTelemetryCamera(bool sceneBoundary){
  if(!StormMetalTelemetryEnabled())return;
  float origin[]={landShadow.worldOrigin.x,landShadow.worldOrigin.y,landShadow.worldOrigin.z};
  float viewport[]={float(vp.X),float(vp.Y),float(vp.Width),float(vp.Height)};
  StormMetalTelemetryCamera(&matrices[storm_render::TransformView].m[0][0],&matrices[storm_render::TransformProjection].m[0][0],origin,viewport,sceneBoundary);
 }
 id<MTLTexture> loadPhonkVfxAtlas(NSString*relative,unsigned grid){
  NSString*path=[[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:relative];
  NSData*data=[NSData dataWithContentsOfFile:path]; if(!data)data=[NSData dataWithContentsOfFile:relative];
  NSBitmapImageRep*bitmap=data?[[NSBitmapImageRep alloc] initWithData:data]:nil; CGImageRef image=bitmap.CGImage;
  if(!image){fprintf(stderr,"[StormMetal] VFX atlas unavailable: %s\n",relative.UTF8String);return nil;}
  size_t w=CGImageGetWidth(image),h=CGImageGetHeight(image);if(w<grid||h<grid||w>4096||h>4096||(grid==8&&(w%8||h%8)))return nil;
  std::vector<uint8_t> pixels(w*h*4);CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
  CGContextRef context=CGBitmapContextCreate(pixels.data(),w,h,8,w*4,space,CGBitmapInfo(kCGImageAlphaPremultipliedLast)|kCGBitmapByteOrder32Big);CGColorSpaceRelease(space);if(!context)return nil;
  CGContextDrawImage(context,CGRectMake(0,0,w,h),image);CGContextRelease(context);
  auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:w height:h mipmapped:NO];desc.storageMode=MTLStorageModeShared;desc.usage=MTLTextureUsageShaderRead;
  id<MTLTexture> texture=[metal newTextureWithDescriptor:desc];if(!texture)return nil;
  [texture replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:w*4];return texture;
 }
 bool prepareMissileVfxAtlas(){
  if(missileVfxAtlas||missileVfxAtlasTried)return missileVfxAtlas!=nil;missileVfxAtlasTried=true;
  missileVfxAtlas=loadPhonkVfxAtlas(@"RESOURCE/Textures/PhonkVFX/WispySmoke02_8x8.png",8);return missileVfxAtlas!=nil;
 }
 void beginClusterImpactPreload(){
  auto c=sceneColor();if(!c)return;
  NSFileManager*fm=[NSFileManager defaultManager];
  auto hasGround=[&](NSString*dir){return dir.length&&[fm fileExistsAtPath:[dir stringByAppendingPathComponent:@"GroundExplosion64.rg8"]];};
  NSString*bundlePath=[[NSBundle mainBundle] resourcePath];
  NSString*bundleRoot=bundlePath.length?[bundlePath stringByAppendingPathComponent:@"RESOURCE/Textures/PhonkVFX"]:nil;
  NSString*cwdRoot=[[fm currentDirectoryPath] stringByAppendingPathComponent:@"RESOURCE/Textures/PhonkVFX"];
  NSString*root=hasGround(bundleRoot)?bundleRoot:hasGround(cwdRoot)?cwdRoot:(bundleRoot.length?bundleRoot:cwdRoot);
  const std::string chosen=root.UTF8String?root.UTF8String:"";
  const auto phase=clusterImpactPreload.phase();
  if(phase==storm_metal::ClusterImpactPreload::Phase::Working||phase==storm_metal::ClusterImpactPreload::Phase::Ready)return;
  if(phase==storm_metal::ClusterImpactPreload::Phase::Failed){
   const bool canRetry=(!chosen.empty()&&chosen!=clusterImpactPreloadRoot&&hasGround(root))||clusterImpactPreloadRetries<1u;
   if(!canRetry)return;
   ++clusterImpactPreloadRetries;
   clusterImpactPreload={};
  }
  clusterImpactPreloadRoot=chosen;
  if(clusterImpactPreload.begin(metal,c.pixelFormat,root,profile.enabled))clusterImpactFormat=c.pixelFormat;
 }
 bool prepareClusterImpacts(){
  auto c=sceneColor(),z=sceneDepth();
  if(!c||!z||c.sampleCount!=1||z.sampleCount!=1||c.width!=z.width||c.height!=z.height)return false;
  if(!clusterVolumeReady){
   beginClusterImpactPreload();
   if(auto prepared=clusterImpactPreload.take()){
    clusterImpactRenderer=std::move(*prepared);clusterVolumeReady=true;
   }else{
    if(!clusterImpactRenderer.prepareDirect(metal,c.pixelFormat))return false;
    clusterVolumeReady=true;clusterImpactFormat=c.pixelFormat;
   }
  }
  if(clusterImpactFormat!=c.pixelFormat){
   if(!clusterImpactRenderer.prepareDirect(metal,c.pixelFormat))return false;
   clusterImpactFormat=c.pixelFormat;
  }
  return true;
 }
 void ensureSceneSmokeLighting(){
  if(seaLightCaptured||!modernLighting||interfaceBackSceneActive||target!=back)return;
  const auto lightField=surfaceLight();
  const auto marine=marineLight(lightField);
  auto irradiation=marine.incident;
  if(lightField.sky==&volumetricSky.surfaceIrradiance){
   auto toDisplay=[](float x){return std::pow(std::clamp(x,0.f,1.f),1.f/2.2f);};
   irradiation={toDisplay(irradiation.x),toDisplay(irradiation.y),toDisplay(irradiation.z)};
  }
  if(lightField.sky||ambientAssigned||directionalAssigned)
   sceneSmoke.incident=simd_clamp(irradiation,0.f,1.f);
  for(unsigned i=0;i<8;++i)if(enabled[i]&&lights[i].Type==storm_render::LightKind::Directional){
   const auto direction=simd_make_float3(-lights[i].Direction.x,-lights[i].Direction.y,-lights[i].Direction.z);
   const float norm2=simd_length_squared(direction);
   if(norm2>1.e-8f&&std::isfinite(norm2)){
    sceneSmoke.toLight=simd_normalize(direction);
    break;
   }
  }
  if(skyFogEnvironmentCurrent()&&rs[storm_render::RenderFog]){
   const float density=std::bit_cast<float>(rs[storm_render::RenderFogDensity]);
   if(density>0.f)sceneSmoke.extinction=storm_metal::marineAerosol(density)+13.5e-6f;
  }
  seaLightCaptured=true;
 }
 void flushMissileVfx(){
  // The emitting ship can leave the visible set before its world-space smoke
  // expires. The scene's current perspective camera remains usable at HUD.
  if(!missileVfxCameraValid&&missileVfxTicked&&missileVfx.hasVisible()&&target==back&&zbuffer==depth&&sceneDepthReady&&sceneColor()&&sceneDepth()){
   simd_float4x4 view,projection=physicalProjection();memcpy(&view,&matrices[storm_render::TransformView],sizeof(view));
   if(std::abs(projection.columns[2].w)>1.e-6f&&std::abs(projection.columns[3].w)<1.e-6f&&prepareMissileVfxAtlas()&&missileVfx.ready(metal,sceneColor().pixelFormat,sceneDepth().pixelFormat)){
    missileVfxView=view;missileVfxProjection=projection;missileVfxOrigin=landShadow.worldOrigin;missileVfxViewport=rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),0,1});missileVfxCameraValid=true;
   }
  }
  if(missileVfxDrawn||!missileVfxTicked||!missileVfxCameraValid||!missileVfxAtlas||!missileVfx.hasVisible()||!sceneDepthReady||!sceneColor()||!sceneDepth())return;
  ensureSceneSmokeLighting();
  missileVfxDrawn=true;flushPendingClear();finish();if(!command)command=[queue commandBuffer];
  auto inverse=simd_inverse(missileVfxView);auto eye=inverse.columns[3].xyz;
  auto v=missileVfxViewport;
  if(missileVfx.encode(metal,command,sceneColor(),sceneDepth(),missileVfxAtlas,simd_mul(missileVfxProjection,missileVfxView),eye,inverse.columns[0].xyz,inverse.columns[1].xyz,{float(v.originX),float(v.originY),float(v.width),float(v.height)},missileVfxOrigin,sceneReverseZEnabled,&frameArena,sceneSmoke))sceneAA().invalidate(true,false);
  else fprintf(stderr,"[StormMetal] missile VFX draw unavailable\n");
 }
 void captureClusterImpactCamera(){
  if(clusterImpacts.empty()||missileVfxCameraValid||target!=back||zbuffer!=depth||!depth||!sceneDepthReady||landShadow.prepass.inPass||vp.MinZ!=0.f||vp.MaxZ!=1.f)return;
  simd_float4x4 view,projection=physicalProjection();memcpy(&view,&matrices[storm_render::TransformView],sizeof(view));
  if(std::abs(projection.columns[2].w)<1.e-6f||std::abs(projection.columns[3].w)>1.e-6f||!prepareClusterImpacts())return;
  missileVfxView=view;missileVfxProjection=projection;missileVfxOrigin=landShadow.worldOrigin;
  missileVfxViewport=rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),0,1});missileVfxCameraValid=true;
 }
 void flushClusterImpacts(){
  if(clusterImpactDrawn||(clusterImpacts.empty()&&nuclearBlasts.empty()))return;
  captureClusterImpactCamera();
  if(!missileVfxCameraValid||!sceneDepthReady||(!clusterImpacts.empty()&&!prepareClusterImpacts())){
   clusterImpactDrawn=true;clusterImpactFallbacks.insert(clusterImpactFallbacks.end(),clusterImpacts.begin(),clusterImpacts.end());clusterImpacts.clear();nuclearBlasts.clear();return;
  }
  clusterImpactDrawn=true;flushPendingClear();finish();if(!command)command=[queue commandBuffer];
  const simd_float3 eye=simd_inverse(missileVfxView).columns[3].xyz-missileVfxOrigin;
  clusterViewEye=eye;
  const auto v=missileVfxViewport;const simd_float4 viewport={float(v.originX),float(v.originY),float(v.width),float(v.height)};
  std::vector<size_t> failedIndices;
  auto encodeHalfRange=[&](size_t beginIdx,size_t endIdx){
   if(beginIdx>=endIdx)return;
   id<MTLTexture> impactTarget=nil;
   auto impactEncoder=clusterImpactRenderer.beginHalfBatch(metal,command,sceneColor(),&impactTarget);
   if(!impactEncoder||!impactTarget){
    for(size_t idx=beginIdx;idx<endIdx;++idx)failedIndices.push_back(idx);
    return;
   }
   const float sx=float(impactTarget.width)/std::max(1.f,float(sceneColor().width));
   const float sy=float(impactTarget.height)/std::max(1.f,float(sceneColor().height));
   const simd_float4 halfViewport={viewport.x*sx,viewport.y*sy,std::max(1.f,viewport.z*sx),std::max(1.f,viewport.w*sy)};
   for(size_t idx=beginIdx;idx<endIdx;++idx){
    const auto &impact=clusterImpacts[idx];
    const auto surface=impact.surface==2u?storm_metal::ClusterImpactSurface::Sea:(impact.surface==1u||impact.surface==3u)?storm_metal::ClusterImpactSurface::Land:storm_metal::ClusterImpactSurface::Air;
    if(clusterImpactRenderer.encode(metal,command,impactTarget,sceneDepth(),missileVfxView,missileVfxProjection,missileVfxOrigin,halfViewport,
       impact.position,impact.radius,impact.age,surface,impact.seed,impact.direction,impact.warhead,impactEncoder,false,sceneSmoke)){
     sceneAA().invalidate(true,false);if(profile.enabled){++profile.draws;profile.vertices+=3;}
    }else{
     fprintf(stderr,"[StormMetal] cluster impact draw unavailable\n");
     failedIndices.push_back(idx);
    }
   }
   clusterImpactRenderer.endHalfBatch(command,sceneColor(),impactEncoder,viewport);
  };
  if(!clusterImpacts.empty()){
   std::stable_sort(clusterImpacts.begin(),clusterImpacts.end(),[&](const auto&a,const auto&b){
    return simd_length_squared(a.position-eye)>simd_length_squared(b.position-eye);
   });
   if(!clusterImpactRenderer.captureBackground(metal,command,sceneColor(),false))
    fprintf(stderr,"[StormMetal] cluster pressure snapshot unavailable\n");
  }
  if(!nuclearBlasts.empty()){
   prepareNuclearBlasts(nuclearBlasts, eye);
   size_t ciCursor=0;
   for(const auto&nb:nuclearBlasts){
    const float nbDistSq=simd_length_squared(nb.center-eye);
    size_t ciBatchEnd=ciCursor;
    while(ciBatchEnd<clusterImpacts.size()&&simd_length_squared(clusterImpacts[ciBatchEnd].position-eye)>nbDistSq)
     ++ciBatchEnd;
    encodeHalfRange(ciCursor,ciBatchEnd);
    ciCursor=ciBatchEnd;
    const float c[3]={nb.center.x,nb.center.y,nb.center.z};
    if(phonkNuclear.encode(metal,command,sceneColor(),sceneDepth(),nb.view,nb.projection,nb.origin,
        {float(nb.viewport.originX),float(nb.viewport.originY),float(nb.viewport.width),float(nb.viewport.height)},
        c,nb.radius,nb.age,nb.seed,nb.pressureFront,nb.pressureLife,nb.light,nb.smokeSurface,nb.stemFloor,sceneSmoke)){
     sceneAA().invalidate(true,false);if(profile.enabled){++profile.draws;profile.vertices+=3;}
    }
   }
   encodeHalfRange(ciCursor,clusterImpacts.size());
   nuclearBlasts.clear();
  }else{
   encodeHalfRange(0,clusterImpacts.size());
  }
  for(auto it=failedIndices.rbegin();it!=failedIndices.rend();++it){
   clusterImpactFallbacks.push_back(clusterImpacts[*it]);
   clusterImpacts.erase(clusterImpacts.begin()+ptrdiff_t(*it));
  }
 }
 void flushOrdnanceVfx(){
  // Depth-interleave MissileTrailVfx, ClusterImpacts, and NuclearBlasts strictly
  // back-to-front so distant impact smoke never draws over foreground ship/launch smoke.
  const bool wantVfx=!missileVfxDrawn&&missileVfxTicked&&missileVfx.hasVisible();
  const bool wantImpacts=!clusterImpactDrawn&&(!clusterImpacts.empty()||!nuclearBlasts.empty());
  if(!wantVfx&&!wantImpacts)return;
  if(wantVfx&&!wantImpacts){flushMissileVfx();return;}
  if(!wantVfx&&wantImpacts){flushClusterImpacts();return;}
  if(!missileVfxCameraValid&&target==back&&zbuffer==depth&&sceneDepthReady&&sceneColor()&&sceneDepth()){
   simd_float4x4 view,projection=physicalProjection();memcpy(&view,&matrices[storm_render::TransformView],sizeof(view));
   if(std::abs(projection.columns[2].w)>1.e-6f&&std::abs(projection.columns[3].w)<1.e-6f&&prepareMissileVfxAtlas()&&missileVfx.ready(metal,sceneColor().pixelFormat,sceneDepth().pixelFormat)){
    missileVfxView=view;missileVfxProjection=projection;missileVfxOrigin=landShadow.worldOrigin;missileVfxViewport=rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),0,1});missileVfxCameraValid=true;
   }
  }
  captureClusterImpactCamera();
  if(!missileVfxCameraValid||!sceneDepthReady||!sceneColor()||!sceneDepth()){
   flushMissileVfx();flushClusterImpacts();return;
  }
  const bool impactsReady=clusterImpacts.empty()||prepareClusterImpacts();
  if(!impactsReady){
   flushMissileVfx();flushClusterImpacts();return;
  }
  missileVfxDrawn=true;clusterImpactDrawn=true;flushPendingClear();finish();ensureSceneSmokeLighting();if(!command)command=[queue commandBuffer];
  const auto inverse=simd_inverse(missileVfxView);
  const simd_float3 rebasedEye=inverse.columns[3].xyz;
  const simd_float3 worldEye=rebasedEye-missileVfxOrigin;
  clusterViewEye=worldEye;
  const auto v=missileVfxViewport;
  const simd_float4 viewport={float(v.originX),float(v.originY),float(v.width),float(v.height)};
  const simd_float4x4 vp=simd_mul(missileVfxProjection,missileVfxView);
  storm_metal::MissileTrailVfx::PreparedBatch vfxBatch{};
  if(missileVfxAtlas)
   vfxBatch=missileVfx.prepareBatch(metal,sceneColor(),sceneDepth(),missileVfxAtlas,rebasedEye,inverse.columns[0].xyz,inverse.columns[1].xyz,viewport,missileVfxOrigin,&frameArena,inverse.columns[2].xyz,sceneSmoke);
  auto flushVfxRange=[&](size_t beginIdx,size_t endIdx,bool drawCones){
   if(!vfxBatch.buffer)return;
   if(beginIdx>=endIdx&&(!drawCones||!vfxBatch.coneCount))return;
   if(missileVfx.encodePreparedRange(command,sceneColor(),sceneDepth(),missileVfxAtlas,vp,rebasedEye,inverse.columns[0].xyz,inverse.columns[1].xyz,viewport,sceneReverseZEnabled,vfxBatch,beginIdx,endIdx,drawCones))
    sceneAA().invalidate(true,false);
  };
  std::vector<size_t> failedIndices;
  auto encodeHalfRange=[&](size_t beginIdx,size_t endIdx){
   if(beginIdx>=endIdx)return;
   id<MTLTexture> impactTarget=nil;
   auto impactEncoder=clusterImpactRenderer.beginHalfBatch(metal,command,sceneColor(),&impactTarget);
   if(!impactEncoder||!impactTarget){
    for(size_t idx=beginIdx;idx<endIdx;++idx)failedIndices.push_back(idx);
    return;
   }
   const float sx=float(impactTarget.width)/std::max(1.f,float(sceneColor().width));
   const float sy=float(impactTarget.height)/std::max(1.f,float(sceneColor().height));
   const simd_float4 halfViewport={viewport.x*sx,viewport.y*sy,std::max(1.f,viewport.z*sx),std::max(1.f,viewport.w*sy)};
   for(size_t idx=beginIdx;idx<endIdx;++idx){
    const auto &impact=clusterImpacts[idx];
    const auto surface=impact.surface==2u?storm_metal::ClusterImpactSurface::Sea:(impact.surface==1u||impact.surface==3u)?storm_metal::ClusterImpactSurface::Land:storm_metal::ClusterImpactSurface::Air;
    if(clusterImpactRenderer.encode(metal,command,impactTarget,sceneDepth(),missileVfxView,missileVfxProjection,missileVfxOrigin,halfViewport,
       impact.position,impact.radius,impact.age,surface,impact.seed,impact.direction,impact.warhead,impactEncoder,false,sceneSmoke)){
     sceneAA().invalidate(true,false);if(profile.enabled){++profile.draws;profile.vertices+=3;}
    }else{
     fprintf(stderr,"[StormMetal] cluster impact draw unavailable\n");
     failedIndices.push_back(idx);
    }
   }
   clusterImpactRenderer.endHalfBatch(command,sceneColor(),impactEncoder,viewport);
  };
  if(!clusterImpacts.empty()){
   std::stable_sort(clusterImpacts.begin(),clusterImpacts.end(),[&](const auto&a,const auto&b){
    return simd_length_squared(a.position-worldEye)>simd_length_squared(b.position-worldEye);
   });
   if(!clusterImpactRenderer.captureBackground(metal,command,sceneColor(),false))
    fprintf(stderr,"[StormMetal] cluster pressure snapshot unavailable\n");
  }
  if(!nuclearBlasts.empty()){
   prepareNuclearBlasts(nuclearBlasts, worldEye);
  }
  size_t vfxCursor=0, ciCursor=0, nbCursor=0;
  unsigned halfBatchesUsed=0;
  constexpr unsigned maxHalfBatches=6;
  while(ciCursor<clusterImpacts.size()||nbCursor<nuclearBlasts.size()){
   const float ciDistSq=ciCursor<clusterImpacts.size()?simd_length_squared(clusterImpacts[ciCursor].position-worldEye):-1.f;
   const float nbDistSq=nbCursor<nuclearBlasts.size()?simd_length_squared(nuclearBlasts[nbCursor].center-worldEye):-1.f;
   const bool drawNuclear=nbCursor<nuclearBlasts.size()&&(ciCursor>=clusterImpacts.size()||nbDistSq>=ciDistSq);
   const float eventDistSq=drawNuclear?nbDistSq:ciDistSq;
   size_t vfxEnd=vfxCursor;
   while(vfxEnd<vfxBatch.spriteCount&&missileVfx.preparedSpriteDistSq(vfxEnd)>eventDistSq)++vfxEnd;
   flushVfxRange(vfxCursor,vfxEnd,false);
   vfxCursor=vfxEnd;
   if(drawNuclear){
    const auto &nb=nuclearBlasts[nbCursor++];
    const float c[3]={nb.center.x,nb.center.y,nb.center.z};
    if(phonkNuclear.encode(metal,command,sceneColor(),sceneDepth(),nb.view,nb.projection,nb.origin,
        {float(nb.viewport.originX),float(nb.viewport.originY),float(nb.viewport.width),float(nb.viewport.height)},
        c,nb.radius,nb.age,nb.seed,nb.pressureFront,nb.pressureLife,nb.light,nb.smokeSurface,nb.stemFloor,sceneSmoke)){
     sceneAA().invalidate(true,false);if(profile.enabled){++profile.draws;profile.vertices+=3;}
    }
   }else{
    const float minBandDistSq=halfBatchesUsed+1u<maxHalfBatches?ciDistSq*0.64f:0.f;
    size_t ciEnd=ciCursor+1u;
    while(ciEnd<clusterImpacts.size()){
     const float dSq=simd_length_squared(clusterImpacts[ciEnd].position-worldEye);
     if(nbCursor<nuclearBlasts.size()&&dSq<=nbDistSq)break;
     if(dSq<minBandDistSq&&vfxCursor<vfxBatch.spriteCount&&missileVfx.preparedSpriteDistSq(vfxCursor)>dSq)break;
     ++ciEnd;
    }
    encodeHalfRange(ciCursor,ciEnd);
    ciCursor=ciEnd;
    ++halfBatchesUsed;
   }
  }
  flushVfxRange(vfxCursor,vfxBatch.spriteCount,true);
  nuclearBlasts.clear();
  for(auto it=failedIndices.rbegin();it!=failedIndices.rend();++it){
   clusterImpactFallbacks.push_back(clusterImpacts[*it]);
   clusterImpacts.erase(clusterImpacts.begin()+ptrdiff_t(*it));
  }
 }
 void markSceneHudBoundary(bool presentFallback=false){
  if(!back||target!=back||hudSceneSnapshotReady||metalFXSceneClosed)return;flushPendingClear();captureTelemetryCamera(!presentFallback);resolveTraversalShadow();flushShipFire();flushOrdnanceVfx();shipFireSceneClosed=true;sceneHudBoundaryCrossed=true;finish();if(!command)command=[queue commandBuffer];
  // Later geometry can invalidate refraction reuse, but AO still needs the
  // original pre-water depths to exclude water from contact lighting.
  const bool seaScenePresent=waterSnapshotTaken||(sceneDepthReady&&skyFogEnvironmentCurrent());
  const bool seaAoEligible=waterSnapshotTaken&&sceneDepthSnapshot&&sceneDepthReady&&sceneDepthSnapshot.width==sceneDepth().width&&sceneDepthSnapshot.height==sceneDepth().height;
  const bool aoActive=modernLighting&&depth&&sceneDepth().pixelFormat==MTLPixelFormatDepth32Float&&(landShadow.locationActive||seaAoEligible);
  const bool cinematicActive=cinematicSceneEnabled(cinematic,landShadow.locationActive,landShadow.indoor);
  // Open sea uses its own grade; interior bloom stays in the cinematic path.
  const bool gradeActive=cinematicActive&&!presentFallback;
  const bool seaGradeActive=!presentFallback&&modernLighting&&!landShadow.locationActive&&seaScenePresent&&!interfaceBackSceneActive;
  const unsigned gradeMode=gradeActive?1u:(seaGradeActive?2u:0u);
  const float waterDepth=storm::sea_camera_medium::depth();
  // Interior bloom and the underwater pass have their own LDR input contract.
  if((cinematicActive||(std::isfinite(waterDepth)&&waterDepth>0.f))&&!projectHDR(true))return;
  const bool underwaterActive=std::isfinite(waterDepth)&&waterDepth>0.f&&sceneDepthReady&&depth&&sceneDepth().pixelFormat==MTLPixelFormatDepth32Float&&underwaterMedium.ready(sceneColor().pixelFormat);
  const bool shaftsActive=lightShaftsEnabled&&landShadow.locationActive&&landShadow.indoor&&!lightShaftMeshes.empty()&&depth&&sceneDepth().pixelFormat==MTLPixelFormatDepth32Float&&enabled[0]&&lights[0].Type==storm_render::LightKind::Directional;
  const bool sceneCompositeReady=(fxaaEnabled||gradeMode!=0u)&&fxaaPass.initialize(metal,displaySceneColor().pixelFormat);
  if(fxaaEnabled&&!sceneCompositeReady){fprintf(stderr,"[StormMetal] FXAA disabled after setup failure\n");fxaaEnabled=false;}
  if(!aoActive&&!cinematicActive&&!shaftsActive&&!fxaaEnabled&&!gradeMode&&!sceneScaled&&!sceneHDR&&!underwaterActive)return;hudSceneSnapshotReady=true;
  if((aoActive||cinematicActive)&&!copySceneForPostFX()){completeSceneScale();return;}
  if(aoActive){
   simd_float4x4 projection=physicalProjectionFor(sceneReverseZEnabled);
   auto ambient=color(lightingScene.ambient());
   float ambientCap=0.20f,aoRadius=1.25f,aoIntensity=.68f,aoSlope=0.f,aoBias=.035f;
   id<MTLTexture> aoDepth=nil,aoSurfaceMask=nil;
   if(landShadow.locationActive&&landShadow.indoor){
    ambientCap=dynamicNoCol?(landShadow.roomClass==1u?0.24f:(landShadow.roomClass==3u?0.42f:0.36f)):std::clamp(std::max({ambient.x,ambient.y,ambient.z})*.55f,.025f,.32f);
    aoRadius=.80f;aoIntensity=1.05f;
   }else if(landShadow.locationActive){
    ambientCap=.16f;aoRadius=1.00f;aoIntensity=.50f;
   }else{
    ambientCap=.18f;aoRadius=.95f;aoIntensity=.60f;aoSlope=0.f;aoBias=.038f;
   }
   if(seaAoEligible){aoDepth=sceneDepthSnapshot;aoSurfaceMask=sceneDepth();}
   if(encodeSceneAmbientOcclusion(simd_inverse(projection),ambientCap,aoRadius,aoIntensity,aoSlope,aoDepth,aoSurfaceMask,aoBias)){
    if(!ambientOcclusionLogged){fprintf(stderr,"[StormMetal] full-res GPU ambient occlusion active before HUD; ambient cap %.3f\n",ambientCap);ambientOcclusionLogged=true;}
    if(cinematicActive){auto blit=[command blitCommandEncoder];[blit copyFromTexture:sceneColor() sourceSlice:back->slice sourceLevel:back->mip sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(sceneColor().width,sceneColor().height,1) toTexture:hudSceneSnapshot destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];[blit endEncoding];}
   }
  }
  if(cinematicActive){if(!encodeCinematicScene()){fprintf(stderr,"[StormMetal] cinematic postfx disabled after setup failure\n");cinematic=false;}else if(!cinematicPostFXLogged){fprintf(stderr,"[StormMetal] cinematic postfx active: FP16 half-resolution bloom, indoor scene boundary\n");cinematicPostFXLogged=true;}}
  if(shaftsActive){if(loggedShaftApertures!=lightShaftMeshes.size()){loggedShaftApertures=lightShaftMeshes.size();fprintf(stderr,"[StormMetal] shaft apertures n=%zu",lightShaftMeshes.size());for(const auto&opening:lightShaftMeshes)fprintf(stderr," c=(%.2f,%.2f,%.2f) hw=%.2f hh=%.2f",opening.center.x,opening.center.y,opening.center.z,opening.halfWidth,opening.halfHeight);fprintf(stderr,"\n");}simd_float4x4 viewMatrix,projectionMatrix;memcpy(&viewMatrix,&matrices[storm_render::TransformView],64);projectionMatrix=physicalProjectionFor(sceneReverseZEnabled);simd_float3 sun={lights[0].Direction.x,lights[0].Direction.y,lights[0].Direction.z};if(simd_length(sun)>.001f)lightShafts.encode(metal,command,sceneDepth(),sceneColor(),lightShaftMeshes.data(),unsigned(lightShaftMeshes.size()),simd_mul(projectionMatrix,viewMatrix),simd_inverse(viewMatrix).columns[3].xyz,landShadow.worldOrigin,simd_normalize(sun),lightShaftsEnabled,landShadow.locationActive,landShadow.indoor,sceneReverseZEnabled,{lights[0].Diffuse.r,lights[0].Diffuse.g,lights[0].Diffuse.b});}
  if(underwaterActive){underwaterUniforms.parameters.x=waterDepth;if(!copySceneForPostFX()||!underwaterMedium.encode(metal,command,hudSceneSnapshot,sceneDepth(),sceneColor(),underwaterUniforms))fprintf(stderr,"[StormMetal] underwater scene pass unavailable\n");else sceneAA().invalidate(true,false);}
  id<MTLTexture> lens=nil;
  if(seaGradeActive&&waterSnapshotTaken&&sceneDepthReady&&!underwaterActive&&!(waterDepth>0.f))
   lens=seaLens.encode(command,sceneColor(),sceneDepth(),seaLensInput,sceneReverseZEnabled);
  id<MTLBuffer> exposure=nil;
  if(seaGradeActive&&!underwaterActive&&!(waterDepth>0.f)){
   auto night=storm_metal::panoramaPhase(dynamicSkyInput.hour,true).z;
   exposure=seaLens.adapt(command,sceneColor(),night,frameCounter);
  }
  if(sceneHDR){if(!projectHDR(true,fxaaEnabled,gradeMode,lens,exposure))return;}
  else if(sceneCompositeReady&&copySceneForPostFX()&&fxaaPass.encode(command,hudSceneSnapshot,sceneColor(),fxaaEnabled,gradeMode,false,lens,exposure)&&fxaaEnabled)++fxaaFrames;
  completeSceneScale();
 }
 bool flushPendingClear(){
  if(!pendingClear.active)return true;
  auto pc=pendingClear;pendingClear.active=false;
  if(encoder)return true;
  if(pc.color==target&&pc.depth==zbuffer)return begin(true,pc.flags,pc.c,pc.z);
  Surface*savedTarget=target,*savedZ=zbuffer;target=pc.color;zbuffer=pc.depth;
  const bool ok=begin(true,pc.flags,pc.c,pc.z);
  if(ok)finish();
  target=savedTarget;zbuffer=savedZ;return ok;
 }
 bool begin(bool clear=false,uint32_t flags=0,uint32_t c=0,float z=1){if(!clear&&seaGeometryTarget())seaReflectionGeometryDrawnMask|=(1u<<target->slice);if(!encoder&&pendingClear.active&&pendingClear.color==target&&pendingClear.depth==zbuffer){clear=true;flags=pendingClear.flags;c=pendingClear.c;z=pendingClear.z;pendingClear.active=false;}if(clear&&(flags&storm_render::clear::depth))invalidateSeaMatrixBridge();if(!prepareSceneFrame())return false;target->gpuDirty=true;if(!command)command=[queue commandBuffer];if(encoder)return true;auto p=[MTLRenderPassDescriptor renderPassDescriptor];p.colorAttachments[0].texture=renderColor();p.colorAttachments[0].slice=target->slice;p.colorAttachments[0].level=target->mip;p.colorAttachments[0].loadAction=(clear&&(flags&storm_render::clear::color))?MTLLoadActionClear:MTLLoadActionLoad;p.colorAttachments[0].storeAction=MTLStoreActionStore;auto cc=color(c);p.colorAttachments[0].clearColor=MTLClearColorMake(cc.x,cc.y,cc.z,cc.w);id<MTLTexture> depthTex=renderDepth();if(zbuffer&&depthTex&&depthTex.width==renderColor().width&&depthTex.height==renderColor().height){p.depthAttachment.texture=depthTex;p.depthAttachment.slice=(depthTex.textureType==MTLTextureType2DArray)?target->slice:zbuffer->slice;p.depthAttachment.level=(depthTex.textureType==MTLTextureType2DArray)?0:zbuffer->mip;p.depthAttachment.loadAction=(clear&&(flags&storm_render::clear::depth))?MTLLoadActionClear:MTLLoadActionLoad;p.depthAttachment.storeAction=MTLStoreActionStore;p.depthAttachment.clearDepth=reverseSceneDepth()?1.f-z:z;}encoderSamples=1;
 // Main color keeps its sample coverage across the complete water pass.
 // Single-sample receiver metadata is stamped separately when MSAA is active.
 if(storm_metal::antialiasingSampleCount(antialiasingMode)&&msaaSamples&&target==back&&zbuffer==depth&&!landShadow.prepass.inPass&&!aimDirectPass&&!hudSceneSnapshotReady&&!sceneHudBoundaryCrossed&&!metalFXSceneClosed&&sceneAA().prepare(metal,renderColor(),renderDepth(),msaaSamples)&&sceneAA().attach(command,p,reverseSceneDepth()))encoderSamples=msaaSamples;
 else if(target==back&&zbuffer==depth)sceneAA().invalidate();
 if(aimDirectPass){aimVolume.attachModelTargets(p);aimEncoderStamp=aimModelScope.stamp;hasAimEncoderStamp=true;}encoder=[command renderCommandEncoderWithDescriptor:p];if(!encoder)return false;encoder.label=landShadow.prepass.inPass?@"Authored shadow caster":target->gpu.textureType==MTLTextureTypeCube?@"Sea reflection geometry":@"Scene geometry";return true;}
 bool canApplyGraphicsSettings(uint32_t flags,unsigned shadowQuality)const{return metal&&!landShadow.prepass.inPass&&!skinningPoseActive&&(flags&~storm_metal::knownGraphicsFlags)==0&&shadowQuality<=2;}
 bool applyGraphicsSettings(uint32_t flags,unsigned shadowQuality){
  if(!canApplyGraphicsSettings(flags,shadowQuality))return false;
  const bool nextDynamicLighting=(flags&1u)!=0,nextModernWater=(flags&2u)!=0,nextModernLighting=(flags&4u)!=0,nextCinematic=(flags&8u)!=0,nextShafts=(flags&16u)!=0,nextDynamicSky=(flags&32u)!=0;
  const auto nextAntialiasing=storm_metal::antialiasingModeFromFlags(flags);
  const bool nextFxaa=storm_metal::antialiasingUsesFXAA(nextAntialiasing);
  const unsigned nextUpscaling=(flags>>7)&3u;
  const char tier[]={char('0'+shadowQuality),0};const auto nextQuality=storm_metal::shadow_quality::settings(tier);
  const bool shadowChanged=landShadow.enabled!=nextDynamicLighting||landShadow.quality.tier!=nextQuality.tier;
  if(!shadowChanged&&modernWater==nextModernWater&&modernLighting==nextModernLighting&&cinematic==nextCinematic&&lightShaftsEnabled==nextShafts&&dynamicSkyEnabled==nextDynamicSky&&antialiasingMode==nextAntialiasing&&upscalingMode==nextUpscaling)return true;
  if(!completeSceneScale(false))return false;
  synchronize();hdrColor=nil;hdrLit=sceneFramePrepared=false;advanceSceneDepthEpoch();
  if(dynamicSkyEnabled!=nextDynamicSky){localWeather={};weatherLight={};volumetricSky.reset();dynamicSkyWeatherSeeded=false;dynamicSkyWeatherFrame=~uint64_t(0);}
  if(modernLighting!=nextModernLighting||dynamicSkyEnabled!=nextDynamicSky)seaFill={};
  upscalingMode=nextUpscaling;modernWater=nextModernWater;modernLighting=nextModernLighting;cinematic=nextCinematic;lightShaftsEnabled=nextShafts;dynamicSkyEnabled=nextDynamicSky;antialiasingMode=nextAntialiasing;fxaaEnabled=nextFxaa;dynamicSkyActive=skyFogActive=solarVisualActive=false;solarShape=0;
  ++seaReflectionFrame;++seaReflectionGeneration;
  sceneColorSnapshot=nil;sceneDepthSnapshot=nil;hudSceneSnapshot=nil;snapshotDepthSource=nil;sceneDepthReady=waterSnapshotTaken=waterSnapshotReady=hudSceneSnapshotReady=sceneHudBoundaryCrossed=false;pendingClear={};fxaaPass={};sceneMSAA={};ambientOcclusion={};ambientOcclusionLogged=false;cinematicBloomA=nil;cinematicBloomB=nil;for(auto&texture:cinematicLuminance)texture=nil;cinematicLuminancePending=false;
  if(shadowChanged)landShadow.reconfigure(nextDynamicLighting,nextQuality);
  return true;
 }
 storm_render::Result GetStatus()override{return storm_render::result::ok;}storm_render::Result GetCapabilities(storm_render::Capabilities*c)override{if(!c)return storm_render::result::invalidCall;*c={};return storm_render::result::ok;}
 storm_render::Result Reset(const storm_render::Presentation* pp)override{
  if(!pp||!pp->width||!pp->height)return storm_render::result::invalidCall;
  if(pp->colorFormat!=storm_render::AssetFormat::A8R8G8B8&&pp->colorFormat!=storm_render::AssetFormat::X8R8G8B8&&pp->colorFormat!=storm_render::AssetFormat::Unknown)return storm_render::result::notAvailable;
  // References returned by GetRenderTarget/GetDepthStencilSurface must be released
  // by the engine's LostRender phase before its ResetDevice call.
  if((back&&back->refs>1)||(depth&&depth->refs>1))return storm_render::result::invalidCall;
  auto*nextBack=new Surface(metal,pp->width,pp->height,storm_render::AssetFormat::A8R8G8B8,false,false);
  auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:pp->width height:pp->height mipmapped:NO];desc.storageMode=MTLStorageModePrivate;desc.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;nextBack->gpu=[metal newTextureWithDescriptor:desc];
  auto*nextDepth=pp->depthEnabled?new Surface(metal,pp->width,pp->height,pp->depthFormat,true):nullptr;
  if(!nextBack->gpu||(nextDepth&&!nextDepth->gpu)){nextBack->Release();if(nextDepth)nextDepth->Release();return storm_render::result::outOfMemory;}
  const bool previousLandLocation=landShadow.locationActive,previousLandIndoor=landShadow.indoor;const auto previousLandOrigin=landShadow.worldOrigin;
  dynamicSkyActive=skyFogActive=solarVisualActive=false;solarShape=0;++seaReflectionFrame;++seaReflectionGeneration;seaReflectionActiveCube=nullptr;seaReflectionPass=0;seaReflectionGeometryDrawnMask=0;synchronize();gpuCapture.stop("device reset during capture");gpuCapture.seaDrawn=false;clearBindings();drained=false;
  localWeather={};weatherLight={};authoredSky={};seaFill={};deckSkyReady=false;authoredFogTextures={};authoredAir={};airOrientation={};volumetricSky.reset();sceneMSAA={};dynamicSkyWeatherSeeded=false;dynamicSkyWeatherFrame=~uint64_t(0);
  back=nextBack;depth=nextDepth;back->bindOwner(this);if(depth)depth->bindOwner(this);target=back;zbuffer=depth;
  initializeStates();landShadow.locationActive=previousLandLocation;landShadow.indoor=previousLandIndoor;landShadow.worldOrigin=previousLandOrigin;fvf=storm_render::vertexFormat::xyz;stride=offset=0;vp={0,0,pp->width,pp->height,0,1};layer.displaySyncEnabled=pp->vSync;layer.drawableSize=CGSizeMake(pp->width,pp->height);
  fprintf(stderr,"[StormMetal] Reset backbuffer %ux%u\n",pp->width,pp->height);return storm_render::result::ok;
 }storm_render::Result BeginScene()override{return prepareSceneFrame()?storm_render::result::ok:storm_render::result::failure;}storm_render::Result EndScene()override{finish(true);return storm_render::result::ok;}
 void reportDiagnostics(){if(!profile.enabled||(++diagnosticTick&127u)!=0u)return;const auto&o=landShadow.worldOrigin;const auto&p=landShadow.prepass;simd_float4x4 view;memcpy(&view,&matrices[storm_render::TransformView],64);simd_float4x4 inverse=simd_inverse(view);simd_float3 camera=inverse.columns[3].xyz;simd_float3 aim=simd_mul(inverse,simd_make_float4(0.f,0.f,1.f,0.f)).xyz;float aimLength=simd_length(aim);if(aimLength>1e-5f)aim/=aimLength;float pitch=asin(std::clamp(aim.y,-1.f,1.f))*57.2957795f;unsigned complete=0;for(unsigned i=0;i<p.pointCount;i++)complete+=p.points[i].faces==63;fprintf(stderr,"[StormMetal] diag: origin=(%.1f,%.1f,%.1f) camRel=(%.2f,%.2f,%.2f) focus=(%.1f,%.1f,%.1f) indoor=%d active=%d applied=%d sun=%u lamps=%u complete=%u caster=%u openings=%llu shaftFrames=%llu tier=%u aimY=%.2f pitch=%.1f draws=%llu verts=%llu uploadMB=%.1f legacy3D=%llu legacyShadow=%llu\n",o.x,o.y,o.z,camera.x,camera.y,camera.z,p.focus.x,p.focus.y,p.focus.z,landShadow.indoor?1:0,landShadow.locationActive?1:0,landShadow.applied?1:0,p.sunValid,p.pointCount,complete,p.casterDraws,(unsigned long long)lightShaftMeshes.size(),(unsigned long long)lightShafts.encodedFrames(),lightShafts.budget().tier(),aim.y,pitch,profile.draws,profile.vertices,profile.bytes/1048576.0,profile.legacy3DDraws,profile.legacyShadowDraws);}
 void publishTelemetry(){if(!StormMetalTelemetryEnabled())return;captureTelemetryCamera(false);StormMetalTelemetryBeginLights(lightingScene.authoredCount(),landShadow.prepass.pointId);for(unsigned i=0;i<lightingScene.authoredCount();i++){const auto&light=lightingScene.relativeLight(i,landShadow.worldOrigin);float positionRange[4],color[4];memcpy(positionRange,&light.positionRange,sizeof(positionRange));memcpy(color,&light.diffuse,sizeof(color));const auto id=lightingScene.authoredId(i);StormMetalTelemetryLight(i,id,positionRange,color,id==landShadow.prepass.pointId,landShadow.shadowSlot(id)!=0);}unsigned complete=0;for(unsigned i=0;i<landShadow.prepass.pointCount;i++)complete+=landShadow.prepass.points[i].faces==63;StormMetalTelemetryShadows(landShadow.prepass.casterDraws,landShadow.prepass.casterVertices,telemetryReceiverDraws,telemetryCasterRejects,telemetryReceiverRejects,landShadow.prepass.pointCount,complete,landShadow.prepass.failed,landShadow.applied);StormMetalTelemetryPublish(telemetryFrame++);}
 // Sequence captures sample the graded back buffer before HUD compositing.
 // The ordinary single-frame diagnostic still includes the player interface.
 uint64_t captureTick=1,joinedPhotoFrame=~uint64_t(0);
 uint64_t rainFrame=0,lightningFrame=0,deckFilmFrame=0;
 float tourFilm=0.f,tourDamp=0.f;
 unsigned tourLightning=0,tourTrails=0,tourImpacts=0;
 float tourRain=0.f;
 void captureBackbuffer(bool beforeHud){
  static const char *capturePath = std::getenv("STORM_METAL_CAPTURE_PNG");
  static const bool sequence = std::getenv("STORM_METAL_CAPTURE_FRAMES") != nullptr;
  if(!capturePath || capturePath[0]!='/' || beforeHud!=sequence)return;
  static const auto frames = [] {
   std::vector<uint64_t> values;
   if (sequence) {
    const char *p = std::getenv("STORM_METAL_CAPTURE_FRAMES");
    while (*p) {
     char *end = nullptr;
     auto frame = std::strtoull(p, &end, 10);
     if (p == end || (*end && *end != ',')) break;
     if (frame) values.push_back(frame);
     if (!*end) break;
     p = end + 1;
    }
    std::sort(values.begin(), values.end());
   } else {
    const char *v = std::getenv("STORM_METAL_CAPTURE_FRAME");
    int n = v ? std::atoi(v) : 0;
    values.push_back(n > 0 ? uint64_t(n) : 220ull);
   }
   return values;
  }();
  const bool scheduled=storm::perf::passage ? storm::perf::shot>lastTourShot
                                             : std::binary_search(frames.begin(),frames.end(),captureTick);
  if (scheduled && storm::perf::passage) lastTourShot=storm::perf::shot;
  const char* event=nullptr;
  if(sequence){
   if(missileVfxDrawn&&missileVfx.hasVisible()&&tourTrails++==0)event="trail";
   // Record both submissions even on the same frame. Save the developed
   // plume rather than three nearly identical captures at the initial flash.
   if(clusterImpactDrawn&&!clusterImpacts.empty()){
    ++tourImpacts;
    if(!event&&storm::perf::passage&&!tourPlume&&storm::perf::seaTimeMs>=17750){
     tourPlume=true;event="impact";
    }
   }
   if(lightningFrame==captureTick&&tourLightning++==0)event="lightning";
   if((scheduled||event) && storm::perf::passage)
    std::fprintf(stderr,"[TourCue] shot=%d frame=%llu sample=%zu perf=%zu\n",
      scheduled?lastTourShot:0,(unsigned long long)captureTick,storm::perf::mixSamples.load(std::memory_order_relaxed),storm::perf::State().frameMs.size());
   if(scheduled||event)
    std::fprintf(stderr,"[TourFrame] frame=%llu land=%d indoor=%d rain=%.1f film=%.4f damp=%.4f depth=%.2f wind=%.1f cover=%.3f shafts=%llu apertures=%zu lightning=%u trails=%u impacts=%u event=%s\n",
        (unsigned long long)captureTick,landShadow.locationActive,landShadow.indoor,
        rainFrame==captureTick?tourRain:0.f,deckFilmFrame==captureTick?tourFilm:0.f,
        deckFilmFrame==captureTick?tourDamp:0.f,storm::sea_camera_medium::depth(),
        dynamicSkyInput.windSpeed,dynamicSkyInput.cloudCoverage,(unsigned long long)lightShafts.encodedFrames(),lightShaftMeshes.size(),tourLightning,tourTrails,tourImpacts,event?event:"-");
  }
  if (scheduled||event) {
   if (sequence) std::fprintf(stderr, "[SeaBenchCapture] frame=%llu hour=%.3f sky=%d field=%d photo=%d joined=%d fog=%llu/%llu\n",
       (unsigned long long)captureTick,dynamicSkyInput.hour,authoredSkyFrame==dynamicSkyFrame,skyFogEnvironmentCurrent(),authoredAir.tint[3]>0.f,
       joinedPhotoFrame==dynamicSkyFrame,(unsigned long long)volumetricSky.fogFrame,(unsigned long long)dynamicSkyFrame);
   if (auto *cube = boundTextures[3].cube) {
    std::fprintf(stderr, "[RefDiag] expected=0x%x valid=0x%x depth=0x%x bg=0x%x geom=0x%x gen=%llu/%llu orig=(%.1f,%.1f,%.1f) geoOrig=(%.1f,%.1f,%.1f)\n",
     cube->reflectionExpected, cube->reflectionValidMask, cube->reflectionDepthMask, cube->reflectionBackgroundMask, cube->reflectionGeometryMask,
     (unsigned long long)cube->reflectionGeneration, (unsigned long long)seaReflectionGeneration,
     cube->reflectionOrigin[0], cube->reflectionOrigin[1], cube->reflectionOrigin[2],
     cube->reflectionGeoOrigin[0], cube->reflectionGeoOrigin[1], cube->reflectionGeoOrigin[2]);
   }
   const NSUInteger w = back->gpu.width, h = back->gpu.height;
   std::vector<uint8_t> px(w * h * 4);
   if (readbackPrivateTexture(this, back->gpu, 0, 0, unsigned(w), unsigned(h), px.data())) {
    if (back->gpu.pixelFormat == MTLPixelFormatBGRA8Unorm)
     for (size_t i = 0; i < px.size(); i += 4) std::swap(px[i], px[i + 2]);
    if(sequence){
     unsigned lo=255,hi=0;
     for(NSUInteger y=0;y<h;y+=16)for(NSUInteger x=0;x<w;x+=16){
      const auto *pixel=px.data()+4*(w*y+x);
      const unsigned luminance=(54u*pixel[0]+183u*pixel[1]+19u*pixel[2])>>8;
      lo=std::min(lo,luminance);hi=std::max(hi,luminance);
     }
     std::fprintf(stderr,"[TourImage] frame=%llu lo=%u hi=%u\n",(unsigned long long)captureTick,lo,hi);
    }
    NSString *path = [NSString stringWithUTF8String:capturePath];
    if (sequence) path = [NSString stringWithFormat:@"%@-%llu.png", path.stringByDeletingPathExtension, (unsigned long long)captureTick];
    auto pixels = std::make_shared<std::vector<uint8_t>>(std::move(px));
    dispatch_block_t encode = ^{
     CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
     CGContextRef ctx = CGBitmapContextCreate(pixels->data(), w, h, 8, w * 4, cs, CGBitmapInfo(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrder32Big);
     CGImageRef img = ctx ? CGBitmapContextCreateImage(ctx) : nullptr;
     if (img) {
      NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:img];
      NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
      if (![png writeToFile:path atomically:YES]) std::fprintf(stderr, "[StormMetal] PNG capture failed: %s\n", path.fileSystemRepresentation);
      CGImageRelease(img);
     }
     if (ctx) CGContextRelease(ctx);
     CGColorSpaceRelease(cs);
    };
    if (sequence || offscreen) {
     static CaptureWriter writer;
     writer.submit(encode);
    } else encode();
   }
  }
 }
storm_render::Result Present()override {if(!hudSceneSnapshotReady&&!shipFireSceneClosed){resolveTraversalShadow();flushShipFire();flushOrdnanceVfx();}nuclearBlasts.clear();pendingForestExpands.clear();flushPendingClear();finish(true);if(!hudSceneSnapshotReady&&((std::isfinite(storm::sea_camera_medium::depth())&&storm::sea_camera_medium::depth()>0.f)||sceneHDR||sceneScaled||fxaaEnabled||(modernLighting&&landShadow.locationActive&&landShadow.indoor)||cinematicSceneEnabled(cinematic,landShadow.locationActive,landShadow.indoor)||storm_metal::lightShaftsEnabled(lightShaftsEnabled,landShadow.locationActive,landShadow.indoor,unsigned(lightShaftMeshes.size()),depth&&depth->gpu.pixelFormat==MTLPixelFormatDepth32Float)))markSceneHudBoundary(true);if((sceneHDR||sceneScaled)&&!completeSceneScale())return storm_render::result::failure;finish();
 captureBackbuffer(false);++captureTick;
 if(!command)command=[queue commandBuffer];double drawableBegin=profile.enabled?FrameProfile::now():0;if(offscreen){
  if(!offscreenDisplay || offscreenDisplay.width!=back->gpu.width || offscreenDisplay.height!=back->gpu.height){
   auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:layer.pixelFormat width:back->gpu.width height:back->gpu.height mipmapped:NO];
   desc.storageMode=MTLStorageModePrivate;
   desc.usage=MTLTextureUsageRenderTarget;
   offscreenDisplay=[metal newTextureWithDescriptor:desc];
   if(!offscreenDisplay)return storm_render::result::failure;
  }
 }else drawable=[layer nextDrawable];
 id<MTLTexture>display=offscreen?offscreenDisplay:drawable.texture;
 if(profile.enabled)profile.drawableMs+=FrameProfile::now()-drawableBegin;if(display){
 const uint16_t *ramp=nullptr;
 if(displayRampActive){
  const MTLPixelFormat format=display.pixelFormat;
  if(displayRampPipelineFormat!=format){
   displayRampPipelineFormat=format;
   NSError *error=nil;
   cinematicPipeline=makeCinematicPipeline(metal,format,&error);
   if(!cinematicPipeline)std::fprintf(stderr,"[StormMetal] display correction: %s\n",error.localizedDescription.UTF8String);
  }
  if(cinematicPipeline)ramp=displayRamp.data();
 }
 if(!encodeCinematicPresent(command,back->gpu,display,cinematicPipeline,false,ramp)){
  if(!ramp)return storm_render::result::failure;
  // If the optional pass cannot open an encoder, still submit this frame.
  // Suppress retries for this drawable format rather than stalling Present.
  cinematicPipeline=nil;
  if(!encodeCinematicPresent(command,back->gpu,display,nil,false))return storm_render::result::failure;
 }
 if(drawable)[command presentDrawable:drawable];}const size_t submittedSlot=flightRing.current;[command commit];flights[submittedSlot]={command,cinematicLuminancePending,profile.trace.sequence};flightRing.submitCurrent();command=nil;gpuCapture.present(queue);dynamicRawUploads.clear();drawable=nil;cinematicLuminancePending=false;hudSceneSnapshotReady=sceneHudBoundaryCrossed=false;pendingClear={};sceneFramePrepared=sceneScaled=metalFXSceneClosed=sceneHDR=hdrLit=false;publishTelemetry();reportDiagnostics();if(profile.trace.output){profile.traceSky=dynamicSkyLibrary&&authoredSkyFrame==dynamicSkyFrame;profile.tracePoints=0;for(const auto&point:landShadow.prepass.points)profile.tracePoints+=point.faces==63;}landShadow.resetFrame();telemetryReceiverDraws=telemetryCasterRejects=telemetryReceiverRejects=0;seaGeometryCandidates=seaRawEligible=seaShadowEligible=seaRawPackets=seaFastReturns=seaConvertedPackets=0;memset(seaCandidateScopes,0,sizeof(seaCandidateScopes));memset(seaRejects,0,sizeof(seaRejects));sceneDepthReady=waterSnapshotTaken=waterSnapshotReady=false;sceneSmoke=sceneSmoke.nextFrame();flashCues.clear();flashPublished=seaLightCaptured=false;missileVfxTicked=missileVfxCameraValid=missileVfxDrawn=false;clusterImpactDrawn=false;shipFire.clear();shipFireSurface.clear();shipFireMaterialDraw=shipFireSceneClosed=false;aimModelScope={};aimVolume.endFrame();prepareFrameSlot();reportBackendOptimization();ffpSpecialization.report(profile.enabled);if(storm::perf::IsActive()){auto deltaU64=[](uint64_t cur,uint64_t prev){return cur>=prev?cur-prev:cur;};auto deltaF64=[](double cur,double prev){return cur>=prev?cur-prev:cur;};storm::perf::GpuFrameMetrics gm{};gm.draws=deltaU64(profile.draws,perfPrev.draws);gm.verts=deltaU64(profile.vertices,perfPrev.vertices);gm.bytes=deltaU64(profile.bytes,perfPrev.bytes);gm.syncs=deltaU64(profile.syncs,perfPrev.syncs);gm.legacy3DDraws=deltaU64(profile.legacy3DDraws,perfPrev.legacy3DDraws);gm.legacyShadowDraws=deltaU64(profile.legacyShadowDraws,perfPrev.legacyShadowDraws);gm.waitMs=deltaF64(profile.waitMs,perfPrev.waitMs);gm.drawableMs=deltaF64(profile.drawableMs,perfPrev.drawableMs);gm.clusterImpacts=static_cast<uint32_t>(clusterImpacts.size());
 gm.missileVfxHeads=uint32_t(missileVfx.activeHeadCount());gm.missileVfxPuffs=uint32_t(missileVfx.storedCount());storm::perf::RecordGpuFrame(gm);}if(profile.enabled){if(profile.trace.output){profile.traceAnimated=rawSkinnedDraws;profile.traceMemory=metal.currentAllocatedSize;}profile.present((SDL_GetWindowFlags(profileWindow)&SDL_WINDOW_INPUT_FOCUS)!=0);perfPrev={profile.draws,profile.vertices,profile.bytes,profile.syncs,profile.legacy3DDraws,profile.legacyShadowDraws,profile.waitMs,profile.drawableMs};}else{profile.draws=0;profile.vertices=0;profile.bytes=0;profile.syncs=0;profile.waitMs=0;profile.drawableMs=0;profile.legacy3DDraws=0;profile.legacyShadowDraws=0;perfPrev={};}if(framePool){objc_autoreleasePoolPop(framePool);}framePool=objc_autoreleasePoolPush();return storm_render::result::ok;}
 storm_render::Result Clear(uint32_t f, storm_render::PackedColor c, float z)override{dynamicSkyActive=skyFogActive=solarVisualActive=false;solarShape=0;if(pendingClear.active&&(pendingClear.color!=target||pendingClear.depth!=zbuffer))flushPendingClear();finish();if(!prepareSceneFrame((f&(storm_render::clear::color|storm_render::clear::depth))==(storm_render::clear::color|storm_render::clear::depth)))return storm_render::result::failure;if(zbuffer==depth&&(f&storm_render::clear::depth)){advanceSceneDepthEpoch();waterSnapshotTaken=false;}if(target!=back&&zbuffer==depth&&(f&storm_render::clear::depth)){sceneDepthReady=false;waterSnapshotTaken=waterSnapshotReady=false;}if(target==back&&(f&(storm_render::clear::color|storm_render::clear::depth))){if(f&storm_render::clear::color)hdrLit=false;landShadow.resetFrame();pendingForestExpands.clear();lightingScene.beginFrame();flashPublished=false;waterSnapshotReady=false;shipFire.clear();shipFireSurface.clear();shipFireMaterialDraw=shipFireSceneClosed=false;if(f&storm_render::clear::depth){sceneDepthReady=zbuffer==depth&&z==1.f;aimModelScope={};aimVolume.beginFrame();}else sceneDepthReady=false;}if(f&storm_render::clear::depth)invalidateSeaMatrixBridge();if(target)target->gpuDirty=true;if(pendingClear.active&&pendingClear.color==target&&pendingClear.depth==zbuffer){pendingClear.flags|=f;if(f&storm_render::clear::color)pendingClear.c=c;if(f&storm_render::clear::depth)pendingClear.z=z;}else{pendingClear={true,target,zbuffer,f,c,z};}return storm_render::result::ok;}
 storm_render::Result CreateTexture(uint32_t w, uint32_t h, uint32_t l, uint32_t u, storm_render::AssetFormat f, storm_render::Texture**p)override{auto* resource=new Texture(metal,w,h,l,u,f);resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateCubeTexture(uint32_t edge, uint32_t l, uint32_t u, storm_render::AssetFormat f, storm_render::CubeTexture**p)override{if(!p)return storm_render::result::invalidCall;auto* resource=new CubeTexture(metal,edge,l,u,f);resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateVolumeTexture(uint32_t w, uint32_t h, uint32_t depth, uint32_t l, uint32_t u, storm_render::AssetFormat f, storm_render::VolumeTexture**p)override{if(!p)return storm_render::result::invalidCall;*p=nullptr;if(f!=storm_render::AssetFormat::A8R8G8B8&&f!=storm_render::AssetFormat::X8R8G8B8)return unsupported("volume texture format");auto* resource=new VolumeTexture(metal,w,h,depth,l,u,f);resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateVertexBuffer(uint32_t n, uint32_t usage, uint32_t vertexFormat, storm_render::VertexBuffer**p)override{auto* resource=new VertexBuffer(n);resource->usage=usage;resource->fvf=vertexFormat;resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateIndexBuffer(uint32_t n, uint32_t usage, storm_render::IndexFormat f, storm_render::IndexBuffer**p)override{auto* resource=new IndexBuffer(n,f);resource->usage=usage;resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateRenderTarget(uint32_t w, uint32_t h, storm_render::AssetFormat f, storm_render::Surface**p)override{auto* resource=new Surface(metal,w,h,f);resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateDepthStencilSurface(uint32_t w, uint32_t h, storm_render::AssetFormat f, storm_render::Surface**p)override{auto* resource=new Surface(metal,w,h,f,true);resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 storm_render::Result CreateOffscreenPlainSurface(uint32_t w, uint32_t h, storm_render::AssetFormat f, storm_render::Surface**p)override{auto* resource=new Surface(metal,w,h,f);resource->bindOwner(this);*p=resource;return storm_render::result::ok;}
 void synchronize(){flushPendingClear();finish();bool submitted=false;if(command){if(profile.enabled)++profile.syncs;const size_t slot=flightRing.current;[command commit];flights[slot]={command,cinematicLuminancePending,profile.trace.sequence};flightRing.submitCurrent();command=nil;cinematicLuminancePending=false;submitted=true;}for(size_t slot=0;slot<flights.size();++slot)retireFlight(slot,true);dynamicRawUploads.clear();frameArena.select(flightRing.current);if(!submitted)retireCompletedFlights();}
 storm_render::Result GetRenderTargetData(storm_render::Surface* source,storm_render::Surface* destination)override{if(profile.enabled)++profile.readbacks;auto*s=asSurface(source);auto*d=asSurface(destination);if(!s||!d||s->desc.Width!=d->desc.Width||s->desc.Height!=d->desc.Height)return storm_render::result::invalidCall;if(d->desc.Format!=storm_render::AssetFormat::A8R8G8B8&&d->desc.Format!=storm_render::AssetFormat::X8R8G8B8)return unsupported("render target readback format");if(s->gpu.pixelFormat!=MTLPixelFormatRGBA8Unorm&&s->gpu.pixelFormat!=MTLPixelFormatBGRA8Unorm)return unsupported("render target readback pixel format");flushPendingClear();if(s==back&&!materializeScene())return storm_render::result::failure;synchronize();NSUInteger w=s->desc.Width,h=s->desc.Height;std::vector<uint8_t> pixels(w*h*4);if(s->gpu.storageMode==MTLStorageModePrivate){if(!readbackPrivateTexture(this,s->gpu,s->mip,s->slice,unsigned(w),unsigned(h),pixels.data()))return storm_render::result::failure;}else{[s->gpu getBytes:pixels.data() bytesPerRow:w*4 bytesPerImage:w*h*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:s->mip slice:s->slice];}if(s->gpu.pixelFormat==MTLPixelFormatRGBA8Unorm)for(size_t i=0;i<pixels.size();i+=4)std::swap(pixels[i],pixels[i+2]);d->bytes=std::move(pixels);d->upload();return storm_render::result::ok;}
 storm_render::Result StretchRect(storm_render::Surface* source,const storm_render::Rect* sr,storm_render::Surface* destination,const storm_render::Rect* dr,storm_render::TextureFilter filter)override{auto*s=asSurface(source);auto*d=asSurface(destination);if(!s||!d)return storm_render::result::invalidCall;flushPendingClear();if((s->desc.Usage|d->desc.Usage)&storm_render::usage::depthStencil){const storm_render::Rect from=sr?*sr:storm_render::Rect{0,0,int32_t(s->desc.Width),int32_t(s->desc.Height)},to=dr?*dr:storm_render::Rect{0,0,int32_t(d->desc.Width),int32_t(d->desc.Height)};return copyDepthSurface(s,d,from,to);}if(d==back){if(!completeSceneScale())return storm_render::result::failure;sceneAA().invalidate();}else if(s==back&&!materializeScene())return storm_render::result::failure;storm_render::Rect a=sr?*sr:storm_render::Rect{0,0,int32_t(s->desc.Width),int32_t(s->desc.Height)},b=dr?*dr:storm_render::Rect{0,0,int32_t(d->desc.Width),int32_t(d->desc.Height)};if(a.left<0||a.top<0||a.right>int32_t(s->desc.Width)||a.bottom>int32_t(s->desc.Height)||b.left<0||b.top<0||b.right>int32_t(d->desc.Width)||b.bottom>int32_t(d->desc.Height))return storm_render::result::invalidCall;if(a.right<=a.left||a.bottom<=a.top||b.right<=b.left||b.bottom<=b.top)return storm_render::result::invalidCall;if(a.right-a.left!=b.right-b.left||a.bottom-a.top!=b.bottom-b.top||s->gpu.pixelFormat!=d->gpu.pixelFormat){auto supported=[](storm_render::AssetFormat f){return f==storm_render::AssetFormat::A8R8G8B8||f==storm_render::AssetFormat::X8R8G8B8;};if(!supported(s->desc.Format)||!supported(d->desc.Format))return unsupported("StretchRect packed format conversion");storm_render::Result hr=s->download();if(storm_render::failed(hr))return hr;if(s==d)return storm_render::result::invalidCall;hr=d->download();if(storm_render::failed(hr))return hr;int sw=a.right-a.left,sh=a.bottom-a.top,dw=b.right-b.left,dh=b.bottom-b.top;for(int y=0;y<dh;y++)for(int x=0;x<dw;x++){float fx=std::clamp((x+.5f)*sw/dw-.5f,0.f,float(sw-1)),fy=std::clamp((y+.5f)*sh/dh-.5f,0.f,float(sh-1));int x0=std::clamp(int(floor(fx)),0,sw-1),y0=std::clamp(int(floor(fy)),0,sh-1),x1=std::min(x0+1,sw-1),y1=std::min(y0+1,sh-1);float tx=std::clamp(fx-floor(fx),0.f,1.f),ty=std::clamp(fy-floor(fy),0.f,1.f);auto*out=d->bytes.data()+(b.top+y)*d->pitch+(b.left+x)*4;auto pixel=[&](int xx,int yy,int c){return s->bytes[(a.top+yy)*s->pitch+(a.left+xx)*4+c];};for(int c=0;c<4;c++){if(filter==storm_render::TextureFilterLinear){float top=pixel(x0,y0,c)*(1-tx)+pixel(x1,y0,c)*tx,bottom=pixel(x0,y1,c)*(1-tx)+pixel(x1,y1,c)*tx;out[c]=uint8_t(std::clamp(top*(1-ty)+bottom*ty,0.f,255.f));}else out[c]=pixel(std::min(x*sw/dw,sw-1),std::min(y*sh/dh,sh-1),c);}if(s->desc.Format==storm_render::AssetFormat::X8R8G8B8||d->desc.Format==storm_render::AssetFormat::X8R8G8B8)out[3]=255;}d->upload();return storm_render::result::ok;}finish();if(!command)command=[queue commandBuffer];auto blit=[command blitCommandEncoder];[blit copyFromTexture:s->gpu sourceSlice:s->slice sourceLevel:s->mip sourceOrigin:MTLOriginMake(a.left,a.top,0) sourceSize:MTLSizeMake(a.right-a.left,a.bottom-a.top,1) toTexture:d->gpu destinationSlice:d->slice destinationLevel:d->mip destinationOrigin:MTLOriginMake(b.left,b.top,0)];[blit endEncoding];d->gpuDirty=true;return storm_render::result::ok;}
 storm_render::Result UpdateSurface(storm_render::Surface* source,const storm_render::Rect* sr,storm_render::Surface* destination,const storm_render::Point* point)override{auto*s=asSurface(source);auto*d=asSurface(destination);if(!s||!d||s->desc.Format!=d->desc.Format||compressed(s->desc.Format))return unsupported("UpdateSurface format");if((s->desc.Usage|d->desc.Usage)&storm_render::usage::depthStencil){const storm_render::Rect from=sr?*sr:storm_render::Rect{0,0,int32_t(s->desc.Width),int32_t(s->desc.Height)};const uint32_t x=point?point->x:0,y=point?point->y:0;if(x>d->desc.Width||y>d->desc.Height||from.left<0||from.top<0||from.right<=from.left||from.bottom<=from.top||uint64_t(x)+uint64_t(from.right-from.left)>d->desc.Width||uint64_t(y)+uint64_t(from.bottom-from.top)>d->desc.Height)return storm_render::result::invalidCall;const storm_render::Rect to{int32_t(x),int32_t(y),int32_t(x+from.right-from.left),int32_t(y+from.bottom-from.top)};return copyDepthSurface(s,d,from,to);}if(d==back){flushPendingClear();if(!completeSceneScale())return storm_render::result::failure;sceneAA().invalidate();}storm_render::Rect r=sr?*sr:storm_render::Rect{0,0,int32_t(s->desc.Width),int32_t(s->desc.Height)};uint32_t x=point?point->x:0,y=point?point->y:0;if(r.left<0||r.top<0||r.right>int32_t(s->desc.Width)||r.bottom>int32_t(s->desc.Height)||r.right<=r.left||r.bottom<=r.top||x+r.right-r.left>d->desc.Width||y+r.bottom-r.top>d->desc.Height)return storm_render::result::invalidCall;uint32_t bytes=pixelBytes(s->desc.Format);for(int row=0;row<r.bottom-r.top;row++)memcpy(d->bytes.data()+(y+row)*d->pitch+x*bytes,s->bytes.data()+(r.top+row)*s->pitch+r.left*bytes,(r.right-r.left)*bytes);d->upload();return storm_render::result::ok;}
 storm_render::Result GetRenderTarget(storm_render::Surface**p)override{*p=target;target->AddRef();return storm_render::result::ok;}storm_render::Result SetRenderTarget(storm_render::Surface*p)override{auto*next=asSurface(p);if(!next)return storm_render::result::invalidCall;invalidateSeaMatrixBridge();if(next!=target){flushPendingClear();finish();if(next!=back)next->AddRef();if(target!=back)target->Release();target=next;}vp={0,0,target->desc.Width,target->desc.Height,0,1};return storm_render::result::ok;}
 storm_render::Result GetDepthStencilSurface(storm_render::Surface**p)override{*p=zbuffer;if(*p)(*p)->AddRef();return storm_render::result::ok;}storm_render::Result SetDepthStencilSurface(storm_render::Surface*p)override{auto*next=p?asSurface(p):nullptr;if(p&&!next)return storm_render::result::invalidCall;invalidateSeaMatrixBridge();if(next!=zbuffer){flushPendingClear();finish();if(next&&next!=depth)next->AddRef();if(zbuffer&&zbuffer!=depth)zbuffer->Release();zbuffer=next;}return storm_render::result::ok;}
 storm_render::Result SetTransform(storm_render::TransformSlot s,const storm_render::Matrix*m)override{if(!m)return storm_render::result::invalidCall;if(s==storm_render::TransformWorld)authoredWorldValid=false;auto&previous=matrices[s];if((s==storm_render::TransformProjection||s==storm_render::TransformView||s==storm_render::TransformWorld)&&std::memcmp(&previous,m,sizeof(*m)))invalidateSeaMatrixBridge();if(preparedMaterialsEnabled&&s>=storm_render::TransformTexture0&&s<=storm_render::TransformTexture7&&std::memcmp(&previous,m,sizeof(*m)))preparedStages[s-storm_render::TransformTexture0].valid=false;previous=*m;return storm_render::result::ok;}storm_render::Result GetTransform(storm_render::TransformSlot s,storm_render::Matrix*m)override{if(!m)return storm_render::result::invalidCall;*m=matrices[s];return storm_render::result::ok;}
 storm_render::Result SetViewport(const storm_render::Viewport*p)override{vp=*p;return storm_render::result::ok;}storm_render::Result GetViewport(storm_render::Viewport*p)override{*p=vp;return storm_render::result::ok;}
 storm_render::Result SetRenderState(storm_render::RenderStateField s,uint32_t v)override{if(s>=256)return storm_render::result::invalidCall;if(s==storm_render::RenderAmbient){ambientAssigned=true;if(rs[s]==v)return storm_render::result::ok;lightingScene.setAmbient(v);}else if(rs[s]==v){return storm_render::result::ok;}rs[s]=v;return storm_render::result::ok;}storm_render::Result GetRenderState(storm_render::RenderStateField s,uint32_t*v)override{if(!v||s>=256)return storm_render::result::invalidCall;*v=rs[s];return storm_render::result::ok;}
 storm_render::Result SetTextureStageState(uint32_t s,storm_render::StageField t,uint32_t v)override{if(s>=8||t>=64)return storm_render::result::invalidCall;if(preparedMaterialsEnabled&&ts[s][t]!=v)preparedStages[s].valid=false;ts[s][t]=v;return storm_render::result::ok;}storm_render::Result GetTextureStageState(uint32_t s,storm_render::StageField t,uint32_t*v)override{if(!v||s>=8||t>=64)return storm_render::result::invalidCall;*v=ts[s][t];return storm_render::result::ok;}
 storm_render::Result SetSamplerState(uint32_t s,storm_render::SamplerField t,uint32_t v)override{if(s>=8||t>=16)return storm_render::result::invalidCall;if(ss[s][t]==v)return storm_render::result::ok;ss[s][t]=v;samplerDirtyMask|=uint8_t(1u<<s);return storm_render::result::ok;}storm_render::Result GetSamplerState(uint32_t s,storm_render::SamplerField t,uint32_t*v)override{if(!v||s>=8||t>=16)return storm_render::result::invalidCall;*v=ss[s][t];return storm_render::result::ok;}
 storm_render::Result SetTexture(uint32_t s,storm_render::BaseTexture*p)override{if(s>=8)return storm_render::result::invalidCall;if(textures[s]==p)return storm_render::result::ok;if(p)p->AddRef();if(textures[s])textures[s]->Release();textures[s]=p;BoundTexture bound{};if(p){switch(p->GetType()){case storm_render::ResourceKind::Texture:bound.flat=static_cast<Texture*>(p);break;case storm_render::ResourceKind::CubeTexture:bound.cube=static_cast<CubeTexture*>(p);break;case storm_render::ResourceKind::VolumeTexture:bound.volume=static_cast<VolumeTexture*>(p);break;default:break;}}boundTextures[s]=bound;return storm_render::result::ok;}storm_render::Result GetTexture(uint32_t s,storm_render::BaseTexture**p)override{*p=textures[s];if(*p)(*p)->AddRef();return storm_render::result::ok;}
 storm_render::Result SetMaterial(const storm_render::Material*p)override{material=*p;return storm_render::result::ok;}storm_render::Result GetMaterial(storm_render::Material*p)override{*p=material;return storm_render::result::ok;}
 storm_render::Result SetLight(uint32_t i,const storm_render::Light*p)override{if(i>=8||!p)return storm_render::result::invalidCall;if(p->Type==storm_render::LightKind::Directional)directionalAssigned=true;lights[i]=*p;if(i==0&&p->Type==storm_render::LightKind::Directional){const auto ray=stableSunDirection(simd_make_float3(p->Direction.x,p->Direction.y,p->Direction.z));lights[i].Direction={ray.x,ray.y,ray.z};}if(p->Type==storm_render::LightKind::Directional&&enabled[i])landShadow.captureTraversalSun(lights[i]);storm_metal::SceneLight q{};q.type=uint32_t(lights[i].Type);q.positionRange={lights[i].Position.x,lights[i].Position.y,lights[i].Position.z,lights[i].Range};q.direction={lights[i].Direction.x,lights[i].Direction.y,lights[i].Direction.z,0};q.diffuse={lights[i].Diffuse.r,lights[i].Diffuse.g,lights[i].Diffuse.b,lights[i].Diffuse.a};q.ambient={lights[i].Ambient.r,lights[i].Ambient.g,lights[i].Ambient.b,lights[i].Ambient.a};q.attenuation={lights[i].Attenuation0,lights[i].Attenuation1,lights[i].Attenuation2,0};q.enabled=enabled[i];lightingScene.setLight(i,q);return storm_render::result::ok;}storm_render::Result LightEnable(uint32_t i,bool e)override{if(i>=8)return storm_render::result::invalidCall;enabled[i]=e;if(e&&lights[i].Type==storm_render::LightKind::Directional)landShadow.captureTraversalSun(lights[i]);lightingScene.setEnabled(i,e);return storm_render::result::ok;}
 storm_render::Result SetFVF(uint32_t v)override{if(declaration)declaration->Release();declaration=nullptr;fvf=v;return storm_render::result::ok;}storm_render::Result GetFVF(uint32_t*p)override{*p=fvf;return storm_render::result::ok;}
	 storm_render::Result SetStreamSource(uint32_t stream,storm_render::VertexBuffer*p,uint32_t o,uint32_t s)override{if(stream>=16)return storm_render::result::invalidCall;auto*buffer=asVertexBuffer(p);if(p&&!buffer)return storm_render::result::invalidCall;if(buffer&&o>buffer->bytes.size())return storm_render::result::invalidCall;if(buffer&&buffer->gpuSkinned){if(stream!=0||!skinningPoseActive||s!=36)return storm_render::result::invalidCall;s=sizeof(storm::metal::skinning::AnimatedVertex);}if(stream==0){if(vb==buffer&&offset==o&&stride==s)return storm_render::result::ok;if(buffer)buffer->AddRef();if(vb)vb->Release();vb=buffer;offset=o;stride=s;}else{if(streams[stream].buffer==buffer&&streams[stream].offset==o&&streams[stream].stride==s)return storm_render::result::ok;if(buffer)buffer->AddRef();if(streams[stream].buffer)streams[stream].buffer->Release();streams[stream]={buffer,o,s};}return storm_render::result::ok;}
 storm_render::Result GetStreamSource(uint32_t stream,storm_render::VertexBuffer**p,uint32_t*o,uint32_t*s)override{if(stream>=16||!p||!o||!s)return storm_render::result::invalidCall;*p=stream?streams[stream].buffer:vb;*o=stream?streams[stream].offset:offset;*s=stream?streams[stream].stride:stride;if(*p)(*p)->AddRef();return storm_render::result::ok;}storm_render::Result SetIndices(storm_render::IndexBuffer*p)override{auto*next=asIndexBuffer(p);if(p&&!next)return storm_render::result::invalidCall;if(ib==next)return storm_render::result::ok;if(next)next->AddRef();if(ib)ib->Release();ib=next;return storm_render::result::ok;}
 storm_render::Result CreateVertexDeclaration(const storm_render::VertexElement*p,storm_render::VertexLayout**d)override{if(!p||!d)return storm_render::result::invalidCall;*d=new Declaration(p);return storm_render::result::ok;}
 storm_render::Result SetVertexDeclaration(storm_render::VertexLayout*p)override{if(p)p->AddRef();if(declaration)declaration->Release();declaration=static_cast<Declaration*>(p);return storm_render::result::ok;}
 storm_render::Result SetProgram(storm_render::ProgramStage stage,storm_render::Program*p)override{
  if(stage!=storm_render::ProgramStage::Vertex&&stage!=storm_render::ProgramStage::Fragment)return storm_render::result::invalidCall;
  if(p&&p->stage!=stage)return storm_render::result::invalidCall;
  auto&slot=stage==storm_render::ProgramStage::Vertex?vertexShader:pixelShader;
  if(p)p->AddRef();if(slot)slot->Release();slot=p;return storm_render::result::ok;
 }
 storm_render::Result GetProgram(storm_render::ProgramStage stage,storm_render::Program**out)override{
  if(!out||(stage!=storm_render::ProgramStage::Vertex&&stage!=storm_render::ProgramStage::Fragment))return storm_render::result::invalidCall;
  *out=stage==storm_render::ProgramStage::Vertex?vertexShader:pixelShader;if(*out)(*out)->AddRef();return storm_render::result::ok;
 }
 storm_render::Result GetLight(uint32_t i,storm_render::Light*p)override{if(i>=8||!p)return storm_render::result::invalidCall;*p=lights[i];return storm_render::result::ok;}
 storm_render::Result GetLightEnable(uint32_t i,bool*p)override{if(i>=8||!p)return storm_render::result::invalidCall;*p=enabled[i];return storm_render::result::ok;}
 storm_render::Result SetVertexShaderConstantF(uint32_t start,const float*p,uint32_t n)override{if(!p||start>256||n>256-start)return storm_render::result::invalidCall;memcpy(vertexConstants+start,p,n*16);return storm_render::result::ok;}
 storm_render::Result SetPixelShaderConstantF(uint32_t start,const float*p,uint32_t n)override{if(!p||start>32||n>32-start)return storm_render::result::invalidCall;memcpy(pixelConstants+start,p,n*16);return storm_render::result::ok;}
 storm_render::Result GetVertexShaderConstantF(uint32_t start,float*p,uint32_t n)override{if(!p||start>256||n>256-start)return storm_render::result::invalidCall;memcpy(p,vertexConstants+start,n*16);return storm_render::result::ok;}
 storm_render::Result GetPixelShaderConstantF(uint32_t start,float*p,uint32_t n)override{if(!p||start>32||n>32-start)return storm_render::result::invalidCall;memcpy(p,pixelConstants+start,n*16);return storm_render::result::ok;}
	 id<MTLBuffer> residentBuffer(const std::vector<uint8_t>&bytes,uint64_t identity,uint64_t revision){
  const uint32_t found=rawBuffers.findSlot(identity);
  if(found!=RawBufferCache::kNone&&rawBuffers.pool[found].revision==revision){rawBuffers.touch(found);return rawBuffers.pool[found].buffer;}
  auto buffer=[metal newBufferWithBytes:bytes.data() length:bytes.size() options:MTLResourceStorageModeShared];if(!buffer)return nil;
  if(profile.enabled){++profile.buffers;profile.bytes+=bytes.size();}
  // Encoded commands and shadow packets retain old immutable buffers while
  // an Unlock revision or eviction replaces their cache entry.
  if(found!=RawBufferCache::kNone)rawBuffers.eraseSlot(found);
  if(buffer.length>RawBufferCache::byteBudget)return buffer;
  while((buffer.length>RawBufferCache::byteBudget-rawBuffers.residentBytes||rawBuffers.activeCount>=RawBufferCache::kMaxEntries)&&rawBuffers.lruHead!=RawBufferCache::kNone)rawBuffers.eraseSlot(rawBuffers.lruHead);
  rawBuffers.insert(identity,revision,buffer);
  return buffer;
 }
 // Repeated sail partitions/reflection faces share this submission's immutable
 // revision. A rewrite gets another arena region, never overwriting queued draws.
 template<class Buffer> DynamicRawBuffer dynamicBuffer(Buffer*source){
  if(!source||source->locked||source->bytes.empty())return {};
  auto&entry=dynamicRawUploads[source->cacheIdentity];
  if(!entry.slice.buffer||entry.revision!=source->cacheRevision){
   const uint64_t before=frameArena.allocations;auto slice=frameArena.allocate(metal,source->bytes.size());if(!slice.buffer)return {};
   std::memcpy(slice.data,source->bytes.data(),source->bytes.size());
   entry={source->cacheRevision,nextBufferIdentity(),{slice.buffer,slice.offset,slice.length}};
   if(profile.enabled){profile.buffers+=frameArena.allocations-before;profile.bytes+=slice.length;}
  }
  return entry;
 }
	 SubmissionSlice submissionBuffer(const void*bytes,NSUInteger length){if(!bytes||!length)return {};
	  auto tryBuffer=[&](auto*buf)->SubmissionSlice{
	   if(!buf||buf->bytes.empty())return {};
	   auto span=locateSourceSpan(bytes,length,buf->bytes.data(),buf->bytes.size(),buf->cacheIdentity,buf->cacheRevision,false,buf->locked);
	   if(!span.resident())return {};
	   const bool dynamic=isChurnTransient(buf);
	   if(!dynamic){auto buffer=residentBuffer(buf->bytes,buf->cacheIdentity,buf->cacheRevision);return {buffer,span.offset,length};}
	   auto&entry=dynamicRawUploads[buf->cacheIdentity];
	   if(entry.slice.buffer&&entry.revision==buf->cacheRevision)return {entry.slice.buffer,entry.slice.offset+span.offset,length};
	   if((entry.revision==buf->cacheRevision&&!entry.slice.buffer)||length*2>=buf->bytes.size()){
	    auto upload=dynamicBuffer(buf);
	    if(upload.slice.buffer)return {upload.slice.buffer,upload.slice.offset+span.offset,length};
	   }else{
	    entry={buf->cacheRevision,0,{}};
	   }
	   return {};
	  };
	  if(auto s=tryBuffer(vb);s.buffer)return s;
	  if(auto s=tryBuffer(ib);s.buffer)return s;
	  const uint64_t before=frameArena.allocations;auto slice=frameArena.allocate(metal,length);if(!slice.buffer)return {};memcpy(slice.data,bytes,length);if(profile.enabled){profile.buffers+=frameArena.allocations-before;profile.bytes+=length;}return {slice.buffer,slice.offset,length};
	 }
 // Every FFP receiver consumes the same bounded source catalog, including
 // rigid MODELRs inside locations that use the raw fallback submission.
 void populateReceiverLamps(LandShadow::Sampling& sampling,const simd_float4x4& worldMatrix,
                            simd_float3 localMin,simd_float3 localMax,
                            const simd_float4* lightDiffuse,bool selectedFallback=false,uint64_t*lampIds=nullptr)const{
  unsigned count=0;
  if(lightingScene.authoredCatalog()){
   sampling.flags.z|=1u;
   storm_metal::Bounds3 receiver{{INFINITY,INFINITY,INFINITY},{-INFINITY,-INFINITY,-INFINITY}};
   for(unsigned corner=0;corner<8;corner++){
    simd_float3 p={corner&1?localMax.x:localMin.x,corner&2?localMax.y:localMin.y,corner&4?localMax.z:localMin.z};
    const auto world=simd_mul(worldMatrix,simd_make_float4(p,1)).xyz;
    for(unsigned axis=0;axis<3;axis++){
     receiver.min[axis]=std::min(receiver.min[axis],world[axis]);
     receiver.max[axis]=std::max(receiver.max[axis],world[axis]);
    }
   }
   for(unsigned i=0;i<lightingScene.authoredCount()&&count<64;i++){
    const auto& source=lightingScene.relativeLight(i,landShadow.worldOrigin);
    LandShadow::PointLight lamp{source.positionRange,source.diffuse,source.attenuation};
    const float position[]={lamp.positionRange.x,lamp.positionRange.y,lamp.positionRange.z};
    if(!storm_metal::sphereIntersectsBounds(position,lamp.positionRange.w,receiver))continue;
    lamp.color.w=source.returnFraction;
    if(festival)festival->receiver(lightingScene.authoredId(i));
    if(lampIds)lampIds[count]=lightingScene.authoredId(i);
    sampling.lamps[count]=lamp;
    sampling.lamps[count++].attenuation.w=float(landShadow.shadowSlot(lightingScene.authoredId(i)));
   }
   for(unsigned li=1;li<8&&count<64;li++){
    const auto& source=lights[li];
    if(!enabled[li]||source.Type!=storm_render::LightKind::Point||landShadow.prepass.lightIds[li])continue;
    const float position[]={source.Position.x,source.Position.y,source.Position.z};
    if(!storm_metal::sphereIntersectsBounds(position,source.Range,receiver))continue;
    if(lampIds)lampIds[count]=0;
    sampling.lamps[count++]={{source.Position.x,source.Position.y,source.Position.z,source.Range},simd_make_float4(lightDiffuse[li].xyz,0.f),{source.Attenuation0,source.Attenuation1,source.Attenuation2,0}};
   }
  }else if(selectedFallback&&landShadow.selectedLampValid){
   sampling.lamps[count]=landShadow.selectedLamp;
   sampling.lamps[count].color.w=0.f;
   sampling.lamps[count++].attenuation.w=landShadow.prepass.pointValid?1.f:0.f;
  }
  sampling.flags.w=count;
 }

 // One immutable per-draw copy is shared by the vertex and fragment stages.
 // Skinned draws use slot 6 because slots 4 and 5 own the bone palette and SkinU.
 void bindLandSampling(const LandShadow::Sampling& lighting,int vertexIndex){
  if(backendOptimizationEnabled&&vertexIndex>=0){
   // Multiple materials in one mesh often share all lighting inputs.
   // Compare the complete immutable slice, including lamp slots. End of
   // encoder invalidates the pointer before the frame arena can rewind.
   auto& slice=encoderBindings.lastLighting;
   if(!slice.data||std::memcmp(slice.data,&lighting,sizeof(lighting))!=0){
    const auto before=frameArena.allocations;
    slice=frameArena.allocate(metal,sizeof(lighting));
    if(slice.data){
     std::memcpy(slice.data,&lighting,sizeof(lighting));
     if(profile.enabled){profile.buffers+=frameArena.allocations-before;profile.bytes+=sizeof(lighting);}
    }
   }
   // Conservatively require 256-byte constant-buffer alignment. If an allocator
   // configuration cannot provide it, preserve the original inline path.
   if(slice.buffer&&slice.offset%256==0){
    [encoder setVertexBuffer:slice.buffer offset:slice.offset atIndex:NSUInteger(vertexIndex)];
    [encoder setFragmentBuffer:slice.buffer offset:slice.offset atIndex:2];
    if(profile.enabled){++backendOptimizationStats.samplingShared;backendOptimizationStats.samplingBytesSaved+=sizeof(lighting);}
    return;
   }
   if(profile.enabled)++backendOptimizationStats.samplingFallbacks;
  }
  if(vertexIndex>=0)[encoder setVertexBytes:&lighting length:sizeof(lighting) atIndex:NSUInteger(vertexIndex)];
  [encoder setFragmentBytes:&lighting length:sizeof(lighting) atIndex:2];
 }

 void traceAlphaSignature(){if(!profile.enabled||(!rs[storm_render::RenderAlphaTest]&&!rs[storm_render::RenderBlend])||alphaSignatures.size()>=32)return;uint64_t key=1469598103934665603ull;auto add=[&](uint64_t value){key^=value;key*=1099511628211ull;};for(auto value:{uint64_t(landShadow.scope),uint64_t(fvf),uint64_t(rs[storm_render::RenderAlphaTest]),uint64_t(rs[storm_render::RenderAlphaReference]),uint64_t(rs[storm_render::RenderAlphaCompare]),uint64_t(rs[storm_render::RenderBlend]),uint64_t(rs[storm_render::RenderSourceBlend]),uint64_t(rs[storm_render::RenderDestinationBlend]),uint64_t(rs[storm_render::RenderDepthWrite])})add(value);for(unsigned i=0;i<4;i++){add(ts[i][storm_render::StageAlphaOp]);add(ts[i][storm_render::StageAlphaArg1]);add(ts[i][storm_render::StageAlphaArg2]);auto*t=boundTextures[i].flat;add(t&&!t->levels.empty()?uint32_t(t->levels[0]->desc.Format):0);}if(alphaSignatures.count(key))return;alphaSignatures[key]=true;fprintf(stderr,"[StormMetal alpha] role=%u fvf=%08x test=%u ref=%u func=%u blend=%u src=%u dst=%u zwrite=%u",landShadow.scope,fvf,rs[storm_render::RenderAlphaTest],rs[storm_render::RenderAlphaReference],rs[storm_render::RenderAlphaCompare],rs[storm_render::RenderBlend],rs[storm_render::RenderSourceBlend],rs[storm_render::RenderDestinationBlend],rs[storm_render::RenderDepthWrite]);for(unsigned i=0;i<4;i++){auto*t=boundTextures[i].flat;fprintf(stderr," s%u=%u/%u/%u fmt=%u tex=%s",i,ts[i][storm_render::StageAlphaOp],ts[i][storm_render::StageAlphaArg1],ts[i][storm_render::StageAlphaArg2],t&&!t->levels.empty()?unsigned(t->levels[0]->desc.Format):0,t&&!t->diagnosticLabel.empty()?t->diagnosticLabel.c_str():"-");}fprintf(stderr,"\n");}
 void traceBackdropAlpha(){if(!profile.enabled||backdropAlphaTraced)return;auto*t=boundTextures[0].flat;if(!t)return;std::string name=t->diagnosticLabel;for(char&c:name)c=char(std::toupper(static_cast<unsigned char>(c)));if(name.find("BACK4.TGA")==std::string::npos)return;backdropAlphaTraced=true;fprintf(stderr,"[StormMetal backdrop-alpha] test=%u ref=%u func=%u blend=%u src=%u dst=%u zwrite=%u alpha=%u/%u/%u meaningful=%u tex=%s\n",rs[storm_render::RenderAlphaTest],rs[storm_render::RenderAlphaReference],rs[storm_render::RenderAlphaCompare],rs[storm_render::RenderBlend],rs[storm_render::RenderSourceBlend],rs[storm_render::RenderDestinationBlend],rs[storm_render::RenderDepthWrite],ts[0][storm_render::StageAlphaOp],ts[0][storm_render::StageAlphaArg1],ts[0][storm_render::StageAlphaArg2],t->meaningfulAlpha(),t->diagnosticLabel.c_str());}
 id<MTLSamplerState> samplerFor(int i){auto*texture=boundTextures[i].flat;const uint32_t addressV=texture&&texture->clampBackdropV&&(ss[i][storm_render::SamplerAddressV]==0||ss[i][storm_render::SamplerAddressV]==storm_render::TextureAddressWrap)?storm_render::TextureAddressClamp:ss[i][storm_render::SamplerAddressV];auto&cached=cachedSamplers[i];const uint8_t bit=uint8_t(1u<<i);if(submissionCacheEnabled&&cached.value&&!(samplerDirtyMask&bit)&&cached.addressV==addressV){if(profile.enabled)++samplerReuseHits;return cached.value;}uint64_t sk=1469598103934665603ull;for(int j:{storm_render::SamplerMinFilter,storm_render::SamplerMagFilter,storm_render::SamplerMipFilter,storm_render::SamplerAddressU,storm_render::SamplerAddressV,storm_render::SamplerAddressW,storm_render::SamplerMaxAnisotropy,storm_render::SamplerBorderColor}){sk^=j==storm_render::SamplerAddressV?addressV:ss[i][j];sk*=1099511628211ull;}auto&samplerState=samplers[sk];if(!samplerState){auto sampler=[MTLSamplerDescriptor new];sampler.minFilter=ss[i][storm_render::SamplerMinFilter]==storm_render::TextureFilterPoint?MTLSamplerMinMagFilterNearest:MTLSamplerMinMagFilterLinear;sampler.magFilter=ss[i][storm_render::SamplerMagFilter]==storm_render::TextureFilterPoint?MTLSamplerMinMagFilterNearest:MTLSamplerMinMagFilterLinear;sampler.mipFilter=ss[i][storm_render::SamplerMipFilter]==storm_render::TextureFilterNone?MTLSamplerMipFilterNotMipmapped:ss[i][storm_render::SamplerMipFilter]==storm_render::TextureFilterPoint?MTLSamplerMipFilterNearest:MTLSamplerMipFilterLinear;auto address=[](uint32_t a){return a==storm_render::TextureAddressBorder?MTLSamplerAddressModeClampToBorderColor:a==storm_render::TextureAddressClamp?MTLSamplerAddressModeClampToEdge:a==storm_render::TextureAddressMirror?MTLSamplerAddressModeMirrorRepeat:MTLSamplerAddressModeRepeat;};sampler.sAddressMode=address(ss[i][storm_render::SamplerAddressU]);sampler.tAddressMode=address(addressV);sampler.rAddressMode=address(ss[i][storm_render::SamplerAddressW]);uint32_t border=ss[i][storm_render::SamplerBorderColor];sampler.borderColor=border==0xffffffff?MTLSamplerBorderColorOpaqueWhite:border==0xff000000?MTLSamplerBorderColorOpaqueBlack:MTLSamplerBorderColorTransparentBlack;sampler.maxAnisotropy=(ss[i][storm_render::SamplerMinFilter]!=storm_render::TextureFilterPoint&&ss[i][storm_render::SamplerMagFilter]!=storm_render::TextureFilterPoint)?16u:std::max(1u,std::min(16u,uint32_t(ss[i][storm_render::SamplerMaxAnisotropy])));samplerState=[metal newSamplerStateWithDescriptor:sampler];}if(submissionCacheEnabled){samplerDirtyMask&=~bit;cached.addressV=addressV;cached.value=samplerState;}return samplerState;}
id<MTLDepthStencilState> depthStateFor(bool depthTest,bool depthWrite){
 const uint32_t cmp=rs[storm_render::RenderDepthCompare];const bool reverse=reverseSceneDepth();
 if(cmp>=1&&cmp<=8){
  const uint32_t idx=(depthTest?1u:0u)|((depthTest&&depthWrite)?2u:0u)|(reverse?4u:0u)|((cmp-1u)<<3);
  auto&cached=depthStates[idx];
  if(!cached){auto d=[MTLDepthStencilDescriptor new];d.depthCompareFunction=depthTest?physicalDepthCompare():MTLCompareFunctionAlways;d.depthWriteEnabled=depthTest&&depthWrite;cached=[metal newDepthStencilStateWithDescriptor:d];}
  return cached;
 }
 uint64_t dk=uint64_t(depthTest)|uint64_t(depthWrite)<<8|uint64_t(cmp)<<16|uint64_t(reverse)<<40;
 auto&cached=extraDepthStates[dk];
 if(!cached){auto d=[MTLDepthStencilDescriptor new];d.depthCompareFunction=depthTest?physicalDepthCompare():MTLCompareFunctionAlways;d.depthWriteEnabled=depthTest&&depthWrite;cached=[metal newDepthStencilStateWithDescriptor:d];}
 return cached;
}
storm_render::Result applyStateLegacy(uint64_t shaderKey,id<MTLLibrary> shaderLibrary,NSString* vertexName,NSString* pixelName){ if(!begin())return storm_render::result::failure;bool hasDepth=zbuffer&&zbuffer->desc.Width==target->desc.Width&&zbuffer->desc.Height==target->desc.Height;uint64_t key=rs[storm_render::RenderBlend]|uint64_t(rs[storm_render::RenderSourceBlend])<<8|uint64_t(rs[storm_render::RenderDestinationBlend])<<16|uint64_t(hasDepth)<<24|uint64_t(renderColor().pixelFormat)<<32|(shaderKey^(uint64_t(encoderSamples)<<12))<<48;auto&entry=pipelines[key];if(!entry.pipeline){auto d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[shaderLibrary newFunctionWithName:vertexName];d.fragmentFunction=[shaderLibrary newFunctionWithName:pixelName];d.rasterSampleCount=encoderSamples;d.colorAttachments[0].pixelFormat=renderColor().pixelFormat;d.depthAttachmentPixelFormat=hasDepth?zbuffer->gpu.pixelFormat:MTLPixelFormatInvalid;auto blend=[](uint32_t b){switch(b){case storm_render::BlendZero:return MTLBlendFactorZero;case storm_render::BlendSourceAlpha:return MTLBlendFactorSourceAlpha;case storm_render::BlendInverseSourceAlpha:return MTLBlendFactorOneMinusSourceAlpha;case storm_render::BlendSourceColor:return MTLBlendFactorSourceColor;case storm_render::BlendInverseSourceColor:return MTLBlendFactorOneMinusSourceColor;case storm_render::BlendDestinationColor:return MTLBlendFactorDestinationColor;default:return MTLBlendFactorOne;}};d.colorAttachments[0].blendingEnabled=rs[storm_render::RenderBlend];d.colorAttachments[0].sourceRGBBlendFactor=blend(rs[storm_render::RenderSourceBlend]);d.colorAttachments[0].destinationRGBBlendFactor=blend(rs[storm_render::RenderDestinationBlend]);d.colorAttachments[0].sourceAlphaBlendFactor=MTLBlendFactorOne;d.colorAttachments[0].destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;NSError* e=nil;auto p=[metal newRenderPipelineStateWithDescriptor:d error:&e];if(!p){fprintf(stderr,"[StormMetal] pipeline %s\n",e.localizedDescription.UTF8String);return storm_render::result::failure;}entry.pipeline=p;}bindPipeline(entry.pipeline);bindDepth(depthStateFor(hasDepth&&rs[storm_render::RenderDepthTest],hasDepth&&rs[storm_render::RenderDepthWrite]));bindWinding(MTLWindingClockwise);bindCull(rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack);float depthBias=0,slopeBias=0;memcpy(&depthBias,&rs[storm_render::RenderDepthBias],4);memcpy(&slopeBias,&rs[storm_render::RenderSlopeScaleDepthBias],4);bindDepthBias(depthBias,slopeBias);bindViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ});return storm_render::result::ok;}
 static bool metalBlendFactor(uint32_t value,bool alpha,MTLBlendFactor&out){switch(value){case storm_render::BlendZero:out=MTLBlendFactorZero;return true;case storm_render::BlendOne:out=MTLBlendFactorOne;return true;case storm_render::BlendSourceColor:out=alpha?MTLBlendFactorSourceAlpha:MTLBlendFactorSourceColor;return true;case storm_render::BlendInverseSourceColor:out=alpha?MTLBlendFactorOneMinusSourceAlpha:MTLBlendFactorOneMinusSourceColor;return true;case storm_render::BlendSourceAlpha:out=MTLBlendFactorSourceAlpha;return true;case storm_render::BlendInverseSourceAlpha:out=MTLBlendFactorOneMinusSourceAlpha;return true;case storm_render::BlendDestinationAlpha:out=MTLBlendFactorDestinationAlpha;return true;case storm_render::BlendInverseDestinationAlpha:out=MTLBlendFactorOneMinusDestinationAlpha;return true;case storm_render::BlendDestinationColor:out=alpha?MTLBlendFactorDestinationAlpha:MTLBlendFactorDestinationColor;return true;case storm_render::BlendInverseDestinationColor:out=alpha?MTLBlendFactorOneMinusDestinationAlpha:MTLBlendFactorOneMinusDestinationColor;return true;case storm_render::BlendSourceAlphaSaturate:out=alpha?MTLBlendFactorOne:MTLBlendFactorSourceAlphaSaturated;return true;case storm_render::BlendFactor:out=alpha?MTLBlendFactorBlendAlpha:MTLBlendFactorBlendColor;return true;case storm_render::BlendInverseFactor:out=alpha?MTLBlendFactorOneMinusBlendAlpha:MTLBlendFactorOneMinusBlendColor;return true;default:return false;}}
 bool fixedFunctionStagesSupported(){for(unsigned i=0;i<8;i++){auto colorOp=static_cast<storm_render::TextureOp>(ts[i][storm_render::StageColorOp]);if(colorOp==storm_render::TextureOpDisable)return true;if(!storm_metal::compat::supportsTextureOp(colorOp)||!storm_metal::compat::supportsTextureOp(static_cast<storm_render::TextureOp>(ts[i][storm_render::StageAlphaOp])))return false;}return true;}
 bool islandHorizonDraw(const simd_float4x4& p)const{
  return islandHorizon>0.f&&worldColorTarget()&&!landShadow.prepass.inPass&&
      !offscreenPointCasterDepth&&!interfaceBackSceneActive&&!rs[storm_render::RenderBlend]&&
      (fvf&storm_render::vertexFormat::positionMask)!=storm_render::vertexFormat::xyzwTransformed&&
      vp.Width>0&&vp.Height>0&&p.columns[2].w==1.f&&p.columns[0].x>0.f&&p.columns[1].y>0.f;
 }
 bool islandBaseCoverage(const Texture*texture,bool inferred)const{
  return inferred&&islandHorizon>0.f&&texture&&texture->islandFoliage;
 }
 uint32_t islandAlphaReference()const{return 127u;}
 storm_render::Result applyState(uint64_t shaderKey,id<MTLLibrary> shaderLibrary,NSString* vertexName,NSString* pixelName){
  if(producerDepthBridge.queried)invalidateProducerDepthBridge();
  activeMaterialPipeline=nullptr;activeMaterialGeneric=nil;
  shipFireMaterialDraw=false;
  const bool fireReceiver=shaderLibrary==library&&shipFireSurface.count&&!landShadow.prepass.inPass&&!offscreenPointCasterDepth&&!interfaceBackSceneActive&&
      (fvf&storm_render::vertexFormat::positionMask)!=storm_render::vertexFormat::xyzwTransformed&&
      (sameNS(vertexName,@"vs")||sameNS(vertexName,@"vs_landraw")||sameNS(vertexName,@"vs_landlit")||sameNS(vertexName,@"vs_skinned")||sameNS(vertexName,@"bridge_compact_vs"));
  if(fireReceiver&&prepareShipFireMaterial()){shaderLibrary=shipFireMaterialLibrary;shaderKey|=0x80000ull;shipFireMaterialDraw=true;}
  const bool materialLibrary=shaderLibrary==library||shaderLibrary==shipFireMaterialLibrary;
  const bool fixedFunctionMaterial=materialLibrary&&
      (sameNS(pixelName,@"fs")||sameNS(pixelName,@"fs_landlit")||sameNS(pixelName,@"fs_solar")||sameNS(pixelName,@"fs_chart"));
  const bool specialize=ffpSpecialization.active()&&fixedFunctionMaterial;
  const auto stamp=aimReceiverStamp();
  const bool direct=aimModelScope.captured&&aimReceiverTarget()&&std::memcmp(&stamp,&aimModelScope.stamp,sizeof(stamp))==0&&rs[storm_render::RenderDepthTest]&&rs[storm_render::RenderDepthWrite]&&
      ((aimModelScope.water&&!separateWaterReceiver()&&shaderLibrary==seaLibrary&&(sameNS(pixelName,@"sea2_fs")||sameNS(pixelName,@"sea3_fs")||sameNS(pixelName,@"sea2_modern_fs")||sameNS(pixelName,@"sea3_modern_fs")))||
       (!aimModelScope.water&&materialLibrary&&(sameNS(pixelName,@"fs")||sameNS(pixelName,@"fs_landlit")||sameNS(pixelName,@"bridge_advanced_fs"))));
  if(encoder&&aimDirectPass!=direct)finish();
  // A perspective, depth-tested HUD marker is not a weather receiver. Keep
  // legacy per-technique fog opt-in, but don't infer local fog from depth
  // after the main scene has closed. The boundary closes scene effects even
  // when no HUD snapshot is needed (postFX off).
  const bool mainHud=target==back&&(shipFireSceneClosed||hudSceneSnapshotReady||metalFXSceneClosed);
  const bool implicitLocalFog=!mainHud&&localWeather.current&&rs[storm_render::RenderDepthTest]&&
      (fvf&storm_render::vertexFormat::positionMask)!=storm_render::vertexFormat::xyzwTransformed&&!interfaceBackSceneActive;
  const bool skyFog=skyFogEnvironmentCurrent()&&(rs[storm_render::RenderFog]||skyFogActive||implicitLocalFog)&&
      ((materialLibrary&&(sameNS(pixelName,@"fs")||sameNS(pixelName,@"fs_landlit")||sameNS(pixelName,@"fs_solar")||sameNS(pixelName,@"fs_solar_shape")||sameNS(pixelName,@"bridge_advanced_fs")))||
       shaderLibrary==particlesLibrary||
       (shaderLibrary==seaLibrary&&(sameNS(pixelName,@"sea2_modern_fs")||sameNS(pixelName,@"sea3_modern_fs")||sameNS(pixelName,@"seafoam_modern_fs")||sameNS(pixelName,@"seasun_modern_fs"))));
  if(skyFog&&!prepareLocalWeather())return storm_render::result::failure;
  aimDirectPass=direct;if(!begin())return storm_render::result::failure;
  if(zbuffer==depth&&!landShadow.prepass.inPass&&rs[storm_render::RenderDepthTest]&&rs[storm_render::RenderDepthWrite]&&renderDepth()&&renderColor()&&renderDepth().width==renderColor().width&&renderDepth().height==renderColor().height){
   if(target!=back)advanceSceneDepthEpoch();
   else if(waterSnapshotReady&&shaderLibrary!=seaLibrary)advanceSceneDepthEpoch();
  }
  // Ship::Realize admits only its hull. Keep the normal FFP variants and
  // uploads for every other material, shadows, UI, cloth and unlit passes.
  const bool shipSurfacePass=shipDeck.active()&&worldColorTarget()&&
     !landShadow.prepass.inPass&&!offscreenPointCasterDepth&&!interfaceBackSceneActive&&
     materialLibrary&&sameNS(pixelName,@"fs_landlit")&&
     (sameNS(vertexName,@"vs_landraw")||sameNS(vertexName,@"vs_landlit"))&&
     boundTextures[0].flat;
  if(const auto shipSurfaceRole=shipSurfacePass ? shipDeck.role(boundTextures[0].flat->diagnosticLabel) : 0u){
   simd_float4x4 model,view;
   if(authoredWorldValid)model=authoredWorld;
   else{std::memcpy(&model,&matrices[storm_render::TransformWorld],sizeof(model));model.columns[3].xyz-=landShadow.worldOrigin;}
   std::memcpy(&view,&matrices[storm_render::TransformView],sizeof(view));
   auto eye=inverseViewForDraw(view).columns[3];eye.xyz-=landShadow.worldOrigin;
   simd_float4 toSun={0,0,0,0};
   if(enabled[0]&&lights[0].Type==storm_render::LightKind::Directional){
    const auto&dir=lights[0].Direction;toSun={-dir.x,-dir.y,-dir.z,0};
   }
   auto surface=shipDeck.uniform(model,eye,toSun,shipSurfaceRole);
   const auto light=surfaceLight();
   auto ambient=color(rs[storm_render::RenderAmbient]).xyz;
   auto sky=light.sky?light.diffuse(ambient,{0,1,0}):ambient*.64f+color(rs[storm_render::RenderFogColor]).xyz*.36f;
   const bool photo=light.sky==&seaFill&&deckSkyReady;
   surface.skyLight=simd_make_float4(sky,photo?1.f:0.f);
   if(photo){surface.xWorld.w=deckSkyYaw;std::copy(deckSkyBins.begin(),deckSkyBins.end(),surface.skyBins);}
   [encoder setFragmentBytes:&surface length:sizeof(surface) atIndex:11];
   pixelName=@"fs_deck";shaderKey|=1ull<<40;
  }
  if(skyFog){shaderKey|=0x40000ull;bindSkyFog();}
  if(direct){const auto identity=aimVolume.modelIdentity();[encoder setFragmentBytes:&identity length:sizeof(identity) atIndex:7];}
 // Island color fades over the same sky in both views. Keep the semantic
 // RenderBlend state opaque for material cutouts and shadow/depth ownership.
 const bool horizonBlend=fixedFunctionMaterial&&islandHorizon>0.f&&islandHorizonDraw(physicalProjection());
 const bool riggingCutoutMSAA=encoderSamples>1&&riggingMaterialDraw&&rs[storm_render::RenderAlphaTest]&&rs[storm_render::RenderDepthWrite];
 const bool blend=!riggingCutoutMSAA&&(horizonBlend||rs[storm_render::RenderBlend]),separate=!riggingCutoutMSAA&&(horizonBlend||rs[storm_render::RenderSeparateAlphaBlend]);
 const uint32_t src=horizonBlend?storm_render::BlendSourceAlpha:rs[storm_render::RenderSourceBlend],
                dst=horizonBlend?storm_render::BlendInverseSourceAlpha:rs[storm_render::RenderDestinationBlend];
 const uint32_t srcAlpha=horizonBlend?storm_render::BlendOne:(separate?rs[storm_render::RenderSourceBlendAlpha]:src),
                dstAlpha=horizonBlend?storm_render::BlendInverseSourceAlpha:(separate?rs[storm_render::RenderDestinationBlendAlpha]:dst);
 const bool alphaToCoverage=encoderSamples>1&&(riggingCutoutMSAA||(!blend&&rs[storm_render::RenderAlphaTest]));
 bool hasDepth=zbuffer&&zbuffer->desc.Width==target->desc.Width&&zbuffer->desc.Height==target->desc.Height;uint64_t key=1469598103934665603ull;auto add=[&](uint64_t value){key^=value;key*=1099511628211ull;};for(uint64_t value:{uint64_t(blend),uint64_t(src),uint64_t(dst),uint64_t(separate),uint64_t(srcAlpha),uint64_t(dstAlpha),uint64_t(hasDepth),uint64_t(renderColor().pixelFormat),shaderKey,uint64_t(direct),uint64_t(encoderSamples),uint64_t(alphaToCoverage)})add(value);
 auto*entry=pipelines.find(key);
 if(!entry||!entry->pipeline){MTLBlendFactor srcRGB,dstRGB,srcA,dstA;if(!metalBlendFactor(src,false,srcRGB)||!metalBlendFactor(dst,false,dstRGB)||!metalBlendFactor(srcAlpha,true,srcA)||!metalBlendFactor(dstAlpha,true,dstA))return unsupported("authored blend factor");if(skyFog)pixelName=[pixelName stringByAppendingString:@"_skyfog"];if(direct)pixelName=[pixelName stringByAppendingString:@"_aim"];auto d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[shaderLibrary newFunctionWithName:vertexName];d.fragmentFunction=fixedFunctionMaterial?[shaderLibrary newFunctionWithName:pixelName constantValues:[MTLFunctionConstantValues new] error:nil]:[shaderLibrary newFunctionWithName:pixelName];d.rasterSampleCount=encoderSamples;d.alphaToCoverageEnabled=alphaToCoverage;d.colorAttachments[0].pixelFormat=renderColor().pixelFormat;if(direct){d.colorAttachments[1].pixelFormat=MTLPixelFormatR32Float;d.colorAttachments[2].pixelFormat=MTLPixelFormatRG32Uint;}d.depthAttachmentPixelFormat=hasDepth?zbuffer->gpu.pixelFormat:MTLPixelFormatInvalid;d.colorAttachments[0].blendingEnabled=blend;d.colorAttachments[0].sourceRGBBlendFactor=srcRGB;d.colorAttachments[0].destinationRGBBlendFactor=dstRGB;d.colorAttachments[0].sourceAlphaBlendFactor=srcA;d.colorAttachments[0].destinationAlphaBlendFactor=dstA;NSError*e=nil;auto p=[metal newRenderPipelineStateWithDescriptor:d error:&e];if(!p){fprintf(stderr,"[StormMetal] pipeline %s\n",e.localizedDescription.UTF8String);return storm_render::result::failure;}auto&slot=pipelines[key];slot={p,specialize?shaderLibrary:nil,specialize?d:nil,specialize};entry=&slot;}
 // Material state is finalized after applyState. Defer its one cached bind to
 // bindFixedFunction so a resident variant never thrashes through generic first.
 if(specialize){activeMaterialPipelineValue={entry->library,entry->descriptor};activeMaterialPipeline=&activeMaterialPipelineValue;activeMaterialKey=key;activeMaterialGeneric=entry->pipeline;}
 else bindPipeline(entry->pipeline);
 auto blendColor=color(rs[storm_render::RenderBlendFactor]);bindBlendColor(blendColor);bindDepth(depthStateFor(hasDepth&&rs[storm_render::RenderDepthTest],hasDepth&&rs[storm_render::RenderDepthWrite]));bindWinding(MTLWindingClockwise);bindCull(rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack);float depthBias=0,slopeBias=0;memcpy(&depthBias,&rs[storm_render::RenderDepthBias],4);memcpy(&slopeBias,&rs[storm_render::RenderSlopeScaleDepthBias],4);bindDepthBias(depthBias,slopeBias);bindViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ});return storm_render::result::ok;}
 static uint32_t count(storm_render::Primitive t,uint32_t n){return t==storm_render::PrimitiveLineStrip?n+1:t==storm_render::PrimitiveTriangleList?n*3:t==storm_render::PrimitiveLineList?n*2:t==storm_render::PrimitivePointList?n:n+2;}
 bool aimReceiverTarget()const{
  return aimVolume.enabled()&&target==back&&zbuffer==depth&&target&&zbuffer&&target->gpu&&zbuffer->gpu&&
      !target->slice&&!target->mip&&!zbuffer->slice&&!zbuffer->mip&&!landShadow.prepass.inPass&&
      target->gpu.sampleCount==1&&zbuffer->gpu.sampleCount==1&&zbuffer->gpu.pixelFormat==MTLPixelFormatDepth32Float&&
      target->desc.Width==zbuffer->desc.Width&&target->desc.Height==zbuffer->desc.Height&&
      vp.MinZ==0.f&&vp.MaxZ==1.f&&vp.Width&&vp.Height&&vp.X<=target->desc.Width&&vp.Y<=target->desc.Height&&
      vp.Width<=target->desc.Width-vp.X&&vp.Height<=target->desc.Height-vp.Y;
 }
 storm_metal::AimReceiverStamp aimReceiverStamp(){
  simd_float4x4 viewMatrix,projectionMatrix;memcpy(&viewMatrix,&matrices[storm_render::TransformView],64);projectionMatrix=physicalProjection();
  return {simd_mul(projectionMatrix,viewMatrix),simd_make_float4(landShadow.worldOrigin,0.f),screenViewport()};
 }
 bool beginAimReceiver(unsigned kind){
  // Sea.cpp opens this only around the live water mesh, after reflection work.
  // Capture remains lazy: a real depth-writing Sea2/Sea3 submission owns MRT.
  if(kind!=1||aimModelScope.open||!aimReceiverTarget())return false;
  aimModelScope={};aimModelScope.receiver.receiverToken=0x20000000u;
  aimModelScope.stamp=aimReceiverStamp();aimModelScope.open=aimModelScope.water=true;return true;
 }
 void endAimReceiver(unsigned kind){if(kind==1&&aimModelScope.water)endAimModel();}
 bool beginAimModel(uint64_t modelId,bool rigging=false){
  // Empty/culled models and non-depth-writing cloth allocate no GPU work. The
  // first actual depth-writing D3D submission starts its ordinary MRT draw.
  if(aimModelScope.open||!aimReceiverTarget())return false;
  const auto*receiver=aimVolume.receiver(modelId);if(!receiver)return false;
  aimModelScope={*receiver,aimReceiverStamp(),true,rigging,false,false};return true;
 }
 void captureAimModelBeforeDraw(bool waterDraw=false){
  if(!aimModelScope.open||aimModelScope.water!=waterDraw||aimModelScope.attempted||!rs[storm_render::RenderDepthTest]||!rs[storm_render::RenderDepthWrite]||!aimReceiverTarget())return;
  const auto stamp=aimReceiverStamp();
  if(std::memcmp(&stamp,&aimModelScope.stamp,sizeof(stamp))!=0)return;
  aimModelScope.attempted=true;if(!command)command=[queue commandBuffer];
  aimModelScope.captured=aimVolume.beginModel(aimModelScope.receiver,aimModelScope.rigging,metal,command,renderDepth(),renderColor().pixelFormat,stamp);
  if(aimModelScope.captured&&encoder&&aimDirectPass&&(!hasAimEncoderStamp||std::memcmp(&aimEncoderStamp,&aimModelScope.stamp,sizeof(aimEncoderStamp))!=0))finish();
 }
 void endAimModel(){
  const bool captured=aimModelScope.captured;aimModelScope={};if(!captured)return;
  if(!aimReceiverTarget()){aimVolume.cancelModel();return;}
  if(!command)command=[queue commandBuffer];
  aimVolume.endModel(command,renderDepth(),aimReceiverStamp());
 }
 bool drawAimVolume(const storm::sea_ai::manual_aim::AimVolumeSection*sections,uint32_t sectionCount,
     const storm::sea_ai::manual_aim::AimVolumePlane*planes,uint32_t planeCount,
     const storm::sea_ai::manual_aim::AimVolumeRelationVertex*relationVertices,uint32_t relationVertexCount,
     const storm::sea_ai::manual_aim::AimWaterContactVertex*waterVertices,uint32_t waterVertexCount,
     const storm::sea_ai::manual_aim::AimContactSection*contactSections,uint32_t contactSectionCount,
     const storm::sea_ai::manual_aim::AimContactTriangle*contactTriangles,uint32_t contactTriangleCount,
     const float*axis,const float*lateral,const float*up,float readiness,bool smoothContact=true){
  if(!aimVolume.enabled())return false;
  // Only the live main perspective scene is supported. A missing safe volume
  // pass must never fall back to the old alpha-polygon corridor shell.
  if(target!=back||zbuffer!=depth||!target||!zbuffer||!target->gpu||!zbuffer->gpu||
     target->slice||target->mip||zbuffer->slice||zbuffer->mip||!sceneDepthReady||landShadow.prepass.inPass||
     vp.MinZ!=0.f||vp.MaxZ!=1.f||!vp.Width||!vp.Height||vp.X>target->desc.Width||vp.Y>target->desc.Height||
     vp.Width>target->desc.Width-vp.X||vp.Height>target->desc.Height-vp.Y)
   return aimVolume.fail(storm_metal::SoftAimVolume::Resources,"not a supported live scene/depth target");
  simd_float4x4 viewMatrix,projectionMatrix;
  memcpy(&viewMatrix,&matrices[storm_render::TransformView],sizeof(viewMatrix));projectionMatrix=physicalProjection();
  if(std::abs(projectionMatrix.columns[2].w)<1.e-6f||std::abs(projectionMatrix.columns[3].w)>1.e-6f)
   return aimVolume.fail(storm_metal::SoftAimVolume::Camera,"non-perspective aim camera");
  storm_metal::AimVolumeFrame frame;
  if(!aimVolume.buildFrame(sections,sectionCount,planes,planeCount,relationVertices,relationVertexCount,waterVertices,waterVertexCount,contactSections,contactSectionCount,contactTriangles,contactTriangleCount,axis,lateral,up,readiness,landShadow.worldOrigin,
      simd_mul(projectionMatrix,viewMatrix),inverseViewForDraw(viewMatrix),
      screenViewport(),frame,smoothContact))return false;
  frame.uniforms.surfaceStyle.x=storm_metal::aimSurfaceDaylight(dynamicSkyInput.hour);
  if((!frame.scissor.width||!frame.scissor.height)&&(!frame.contactScissor.width||!frame.contactScissor.height))return true;
  const auto sectionSlice=submissionBuffer(frame.sections.data(),frame.sections.size()*sizeof(frame.sections[0]));
  const auto planeSlice=submissionBuffer(planes,size_t(planeCount)*sizeof(*planes));
  const auto contactSectionSlice=submissionBuffer(frame.contactSections.data(),frame.contactSections.size()*sizeof(storm::sea_ai::manual_aim::AimContactSection));
  const auto contactTriangleSlice=submissionBuffer(frame.contactTriangles.data(),frame.contactTriangles.size()*sizeof(storm::sea_ai::manual_aim::AimContactTriangle));
  const auto waterSlice=submissionBuffer(frame.waterVertices.data(),frame.waterVertices.size()*sizeof(storm::sea_ai::manual_aim::AimWaterContactVertex));
  const auto airSlice=submissionBuffer(frame.airVertices.data(),frame.airVertices.size()*sizeof(frame.airVertices[0]));
  if(!sectionSlice.buffer||!planeSlice.buffer||(contactSectionCount&&!contactSectionSlice.buffer)||(contactTriangleCount&&!contactTriangleSlice.buffer)||(waterVertexCount&&!waterSlice.buffer)||(!frame.airVertices.empty()&&!airSlice.buffer))return aimVolume.fail(storm_metal::SoftAimVolume::Resources,"cannot upload volume hull");
  flushPendingClear();finish();if(!command)command=[queue commandBuffer];
  const bool drawn=aimVolume.encode(metal,command,renderColor(),renderDepth(),sectionSlice.buffer,sectionSlice.offset,
      planeSlice.buffer,planeSlice.offset,waterSlice.buffer,waterSlice.offset,contactSectionSlice.buffer,contactSectionSlice.offset,contactTriangleSlice.buffer,contactTriangleSlice.offset,airSlice.buffer,airSlice.offset,frame);
  // The private pass is ended and Device.encoder stays nil. The next scene/HUD
  // draw restores its normal color/depth attachments and all D3D render state.
  if(drawn){sceneAA().invalidate(true,false);target->gpuDirty=true;if(profile.enabled){
   if(frame.contactScissor.width&&frame.contactScissor.height){++profile.draws;profile.vertices+=3;}
   if(frame.scissor.width&&frame.scissor.height){++profile.draws;profile.vertices+=3;
    if(!frame.airVertices.empty()){++profile.draws;profile.vertices+=frame.airVertices.size();}}
  }}
  return drawn;
 }
 bool separateWaterReceiver()const{return aimModelScope.water&&aimModelScope.captured&&storm_metal::antialiasingSampleCount(antialiasingMode)&&msaaSamples;}
 template<class Draw> bool stampSeaReceiver(SeaShaderKind kind,id<MTLBuffer>vertices,NSUInteger vertexOffset,id<MTLBuffer>constants,NSUInteger constantOffset,Draw draw){
  // A min-resolved foreground depth cannot represent uncovered MSAA samples.
  // Keep the visible draw multisampled; this cheap pass touches metadata only.
  finish();if(!command)command=[queue commandBuffer];
  const uint64_t key=0x7365610000000000ull|(uint64_t(renderColor().pixelFormat)<<16)|uint64_t(kind);auto&entry=pipelines[key];
  if(!entry.pipeline){auto p=[MTLRenderPipelineDescriptor new];p.vertexFunction=[seaLibrary newFunctionWithName:seaVertexNSString(kind)];p.fragmentFunction=[seaLibrary newFunctionWithName:@"sea_identity_fs"];
   p.colorAttachments[0].pixelFormat=renderColor().pixelFormat;p.colorAttachments[0].writeMask=MTLColorWriteMaskNone;
   p.colorAttachments[1].pixelFormat=MTLPixelFormatR32Float;p.colorAttachments[2].pixelFormat=MTLPixelFormatRG32Uint;p.depthAttachmentPixelFormat=renderDepth().pixelFormat;
   NSError*error=nil;auto pso=[metal newRenderPipelineStateWithDescriptor:p error:&error];if(!pso){fprintf(stderr,"[StormMetal] sea receiver pipeline: %s\n",error.localizedDescription.UTF8String);return false;}entry.pipeline=pso;
  }
  auto pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.colorAttachments[0].texture=renderColor();pass.colorAttachments[0].loadAction=MTLLoadActionLoad;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
  pass.depthAttachment.texture=renderDepth();pass.depthAttachment.loadAction=MTLLoadActionLoad;pass.depthAttachment.storeAction=MTLStoreActionStore;aimVolume.attachModelTargets(pass);
  auto e=[command renderCommandEncoderWithDescriptor:pass];if(!e)return false;e.label=@"Water receiver identity";
  [e setRenderPipelineState:entry.pipeline];auto depthState=depthStateFor(rs[storm_render::RenderDepthTest]!=0,false);
  [e setDepthStencilState:depthState];[e setFrontFacingWinding:MTLWindingClockwise];[e setCullMode:rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack];
  float bias=0,slope=0;memcpy(&bias,&rs[storm_render::RenderDepthBias],4);memcpy(&slope,&rs[storm_render::RenderSlopeScaleDepthBias],4);if(reverseSceneDepth()){bias=-bias+2.f;slope=-slope+1.5f;}else{bias-=2.f;slope-=1.5f;}[e setDepthBias:bias slopeScale:slope clamp:0];[e setViewport:rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ})];
  [e setVertexBuffer:vertices offset:vertexOffset atIndex:0];[e setVertexBuffer:constants offset:constantOffset atIndex:1];const auto identity=aimVolume.modelIdentity();[e setFragmentBytes:&identity length:sizeof(identity) atIndex:7];draw(e);[e endEncoding];
  // Neither resolved scene attachment changed, so retain its MSAA samples.
  return true;
 }
 bool prepareSeaScene(SeaUniform& u){
  if(!prepareSceneFrame())return false;u.projection=physicalProjection();memcpy(&u.viewMatrix,&matrices[storm_render::TransformView],64);u.viewport=screenViewport();
  if(target!=back||zbuffer!=depth||!sceneDepthReady||!zbuffer||zbuffer->gpu.pixelFormat!=MTLPixelFormatDepth32Float||target->gpu.sampleCount!=1||zbuffer->gpu.sampleCount!=1||target->desc.Width!=zbuffer->desc.Width||target->desc.Height!=zbuffer->desc.Height||vp.MinZ!=0||vp.MaxZ!=1)return false;
  if(!std::isfinite(simd_determinant(u.projection))||std::abs(simd_determinant(u.projection))<1.e-12f)return false;
  u.inverseProjection=simd_inverse(u.projection);u.sceneSize={float(renderColor().width),float(renderColor().height),1.f/renderColor().width,1.f/renderColor().height};
  if(waterSnapshotTaken){if(!waterSnapshotReady||snapshotDepthEpoch!=sceneDepthEpoch||snapshotDepthSource!=renderDepth()||snapshotReverseZ!=reverseSceneDepth()||memcmp(&snapshotViewport,&vp,sizeof(vp))||memcmp(&snapshotProjection,&u.projection,64)||memcmp(&snapshotView,&u.viewMatrix,64))return false;u.depthRefractionEnabled=1;return true;}
  NSUInteger width=renderColor().width,height=renderColor().height;
  if(!sceneColorSnapshot||!sceneDepthSnapshot||sceneColorSnapshot.width!=width||sceneColorSnapshot.height!=height||sceneColorSnapshot.pixelFormat!=renderColor().pixelFormat){auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:renderColor().pixelFormat width:width height:height mipmapped:NO];desc.storageMode=MTLStorageModePrivate;desc.usage=MTLTextureUsageShaderRead;sceneColorSnapshot=[metal newTextureWithDescriptor:desc];desc.pixelFormat=MTLPixelFormatDepth32Float;sceneDepthSnapshot=[metal newTextureWithDescriptor:desc];}
  if(!sceneColorSnapshot||!sceneDepthSnapshot)return false;
  flushPendingClear();finish();if(!command)command=[queue commandBuffer];if(!command)return false;auto blit=[command blitCommandEncoder];if(!blit)return false;
  [blit copyFromTexture:renderColor() sourceSlice:target->slice sourceLevel:target->mip sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(width,height,1) toTexture:sceneColorSnapshot destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
  [blit copyFromTexture:renderDepth() sourceSlice:zbuffer->slice sourceLevel:zbuffer->mip sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(width,height,1) toTexture:sceneDepthSnapshot destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];[blit endEncoding];
  snapshotViewport=vp;snapshotProjection=u.projection;snapshotView=u.viewMatrix;snapshotDepthSource=renderDepth();snapshotDepthEpoch=sceneDepthEpoch;snapshotReverseZ=reverseSceneDepth();waterSnapshotTaken=waterSnapshotReady=true;u.depthRefractionEnabled=1;
  if(!snapshotLogged){fprintf(stderr,"[StormMetal] GPU scene color/depth snapshot %lux%lu before water\n",(unsigned long)width,(unsigned long)height);snapshotLogged=true;}return true;
 }
 // The source and compile options are fixed for this device lifetime. A failed
 // compile must never be retried by every water draw and reflection every frame.
 bool prepareSeaLibrary(){
  if(seaLibraryAttempted)return seaLibrary!=nil;
  seaLibraryAttempted=true;
  NSError*error=nil;
  seaLibrary=[metal newLibraryWithSource:[NSString stringWithUTF8String:seaShaderSource] options:nil error:&error];
  if(!seaLibrary)fprintf(stderr,"[StormMetal] sea shader compile failed; skipping water passes: %s\n",error.localizedDescription.UTF8String ?: "unknown Metal error");
  return seaLibrary!=nil;
 }
 bool prepareSeaReflectionDepthKernel(){
  if(!prepareSeaLibrary())return false;
  if(seaReflectionDepthKernelAttempted)return seaReflectionDepthKernel!=nil;
  seaReflectionDepthKernelAttempted=true;
  NSError*error=nil;
  auto function=[seaLibrary newFunctionWithName:@"sea_reflection_depth"];
  if(function)seaReflectionDepthKernel=[metal newComputePipelineStateWithFunction:function error:&error];
  if(!seaReflectionDepthKernel)fprintf(stderr,"[StormMetal] sea reflection depth unavailable; retaining color-only reflection: %s\n",error.localizedDescription.UTF8String ?: "missing sea_reflection_depth function");
  return seaReflectionDepthKernel!=nil;
 }
 storm_render::Result drawSea(SeaShaderKind kind,storm_render::Primitive type,uint32_t primitives,const uint8_t* data,uint32_t vertexStride,const void* indexData,storm_render::IndexFormat indexFormat,int32_t base){
 const bool reverse=reverseSceneDepth();const bool bridgeMatches=seaBridgeCurrent()&&seaMatrixBridge.valid&&!std::memcmp(seaMatrixBridge.logical,vertexConstants+24,sizeof(seaMatrixBridge.logical));
 simd_float4 physicalSea[4]{},logicalSeaZ{};if(bridgeMatches){std::memcpy(physicalSea,seaMatrixBridge.physical,sizeof(physicalSea));logicalSeaZ=seaMatrixBridge.logical[2];}invalidateSeaMatrixBridge();
 if(reverse&&!bridgeMatches){fprintf(stderr,"[StormMetal] sea draw rejected: missing, stale, or mismatched physical WVP\n");return storm_render::result::failure;}
 if(!data||vertexStride<32||type!=storm_render::PrimitiveTriangleList)return storm_render::result::invalidCall;
 if(modernWater&&kind==SeaShaderKind::Foam&&vertexStride>=60u&&vertexConstants[240].x>.5f&&vertexConstants[240].y<=0.f&&vertexConstants[245].w<=0.f&&vertexConstants[243].z<=0.f)return storm_render::result::ok;
 if(!prepareSeaLibrary())return storm_render::result::failure;
 uint32_t vertexCount=primitives*3;if(indexData){uint32_t maximum=0;for(uint32_t i=0;i<vertexCount;i++)maximum=std::max(maximum,indexFormat==storm_render::IndexFormat::UInt32?((const uint32_t*)indexData)[i]:uint32_t(((const uint16_t*)indexData)[i]));if(base<0)return storm_render::result::invalidCall;vertexCount=maximum+base+1;}
	 auto vertices=submissionBuffer(data,size_t(vertexCount)*vertexStride);if(!vertices.buffer)return storm_render::result::outOfMemory;
 SeaUniform uniforms{};memcpy(uniforms.vc,vertexConstants,sizeof(vertexConstants));memcpy(uniforms.pc,pixelConstants,sizeof(pixelConstants));uniforms.stride=vertexStride;uniforms.fogColor=color(rs[storm_render::RenderFogColor]);uniforms.fogEnabled=rs[storm_render::RenderFog];
 const auto lightField=surfaceLight();
 const auto marine=marineLight(lightField);
 const bool procedural=lightField.sky==&volumetricSky.surfaceIrradiance;
 auto irradiation=marine.incident;
 if(procedural){
  auto toDisplay=[](float x){return std::pow(std::clamp(x,0.f,1.f),1.f/2.2f);};
  irradiation={toDisplay(irradiation.x),toDisplay(irradiation.y),toDisplay(irradiation.z)};
 }
 uniforms.waterIrradiance=simd_make_float4(irradiation,(lightField.sky||ambientAssigned||directionalAssigned)?1.f:0.f);
 if(reverse){
  std::memcpy(uniforms.vc+24,physicalSea,sizeof(physicalSea));uniforms.logicalClipZRow=logicalSeaZ;uniforms.sceneReverseZ=1;
 }
 if(modernLighting&&modernWater&&skyFogEnvironmentCurrent()&&uniforms.fogEnabled){
  const float density=std::bit_cast<float>(rs[storm_render::RenderFogDensity]);
  if(density>0.f)uniforms.airExtinction=storm_metal::marineAerosol(density)+13.5e-6f;
 }
 const float camWaterDepth=storm::sea_camera_medium::depth();
 if(!interfaceBackSceneActive&&target==back){
  if(std::isfinite(camWaterDepth))uniforms.cameraMedium=camWaterDepth>0.f?1u:0u;
  else uniforms.cameraMedium=2u; // isolated fixtures without published camera depth keep legacy viewToEye.y<0 fallback
 }
 float fallbackRange=0.f;
 if(uniforms.vc[225].z==1.f&&vertexStride>=60u&&uniforms.vc[240].x>.5f){
  const unsigned count=std::min(7u,unsigned(std::max(0.f,uniforms.vc[225].x)));
  for(unsigned i=0;i<count;++i)fallbackRange+=uniforms.vc[226+i].z+uniforms.vc[226+i].w;
 }
 const float stormBlend=uniforms.vc[235].w>.5f?std::clamp(uniforms.vc[235].z,0.f,1.f):std::clamp((fallbackRange-4.f)/10.f,0.f,1.f);
 const float irrLuma=std::clamp(.2126f*uniforms.waterIrradiance.x+.7152f*uniforms.waterIrradiance.y+.0722f*uniforms.waterIrradiance.z,0.f,1.f);
 const float stormReflCeiling=std::clamp(irrLuma*.76f+.04f,0.06f,0.40f);
 const storm_weather_surface::Color authoredWater{uniforms.vc[29].x,uniforms.vc[29].y,uniforms.vc[29].z};
 const storm_weather_surface::Color fog{uniforms.fogColor.x,uniforms.fogColor.y,uniforms.fogColor.z};
 const auto palette=storm_weather_surface::derive(authoredWater,fog,marine.paletteAmbient);
 const float ceiling=procedural?std::max(.00001f,simd_dot(marine.sky,simd_make_float3(.2126f,.7152f,.0722f))):storm_weather_surface::reflectionCeiling(fog);
 const float bound=ceiling+(std::min(ceiling,stormReflCeiling)-ceiling)*stormBlend;
 const auto pigment=storm_weather_surface::scale(palette.water,procedural?.56f:1.f);
 uniforms.weatherWater={pigment[0],pigment[1],pigment[2],bound};
 uniforms.weatherFoam={palette.foam[0],palette.foam[1],palette.foam[2],1.f};
 auto bumpMatrix=[&](int stage){simd_float4 m;uint32_t bits[4]={ts[stage][storm_render::StageBumpEnvMatrix00],ts[stage][storm_render::StageBumpEnvMatrix01],ts[stage][storm_render::StageBumpEnvMatrix10],ts[stage][storm_render::StageBumpEnvMatrix11]};memcpy(&m,bits,16);return m;};uniforms.bump1=bumpMatrix(1);uniforms.bump3=bumpMatrix(3);
 uniforms.solarSpectrum=outdoorSkyLightingReady()?simd_make_float4(volumetricSky.surfaceSpectrum,1.f):simd_make_float4(1.f,1.f,1.f,1.f);
 // Native weather drives a directional light even with the procedural sky off.
 // Reserve this draw-local constant, not global D3D state; Cloud/SunRoad keep
 // their own cloud-cache validity. No light means no directional crest term.
 bool hasDirectionalLight=false;
 uniforms.pc[31]=simd_make_float4(0.f,0.f,0.f,0.f);
 if(modernWater&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3||kind==SeaShaderKind::Sun))
 for(unsigned i=0;i<8;++i)if(enabled[i]&&lights[i].Type==storm_render::LightKind::Directional){
  const auto& light=lights[i];const auto direction=simd_make_float3(-light.Direction.x,-light.Direction.y,-light.Direction.z);
  const float norm2=simd_length_squared(direction);if(!(norm2>1.e-8f&&std::isfinite(norm2)))continue;
  auto radiance=simd_make_float3(light.Diffuse.r,light.Diffuse.g,light.Diffuse.b)*lightField.sunGain.xyz;
  const float energy=simd_dot(radiance,simd_make_float3(.2126f,.7152f,.0722f));
  if(!std::isfinite(energy))continue;
  uniforms.pc[31]=simd_make_float4(simd_normalize(direction),std::clamp(energy,0.f,1.f));
  hasDirectionalLight=true;
  if(!outdoorSkyLightingReady()){
   const float maxChannel=std::max({radiance.x,radiance.y,radiance.z});
   if(std::isfinite(maxChannel)&&maxChannel>1.e-4f){
    uniforms.solarSpectrum=simd_make_float4(std::clamp(radiance.x/maxChannel,0.f,1.f),std::clamp(radiance.y/maxChannel,0.f,1.f),std::clamp(radiance.z/maxChannel,0.f,1.f),1.f);
   }
  }
  break;
 }
 const auto& coast=storm_metal::oceanCoastState();
 const float coastInvSpan=1.f/(float(storm_metal::OceanCoastState::kSize)*storm_metal::OceanCoastState::kStep);
 uniforms.coastSpec=coast.valid
  ?simd_make_float4(coast.originX,coast.originZ,coastInvSpan,1.f)
  :simd_make_float4(0.f,0.f,0.f,0.f);
 if(uniforms.vc[235].w>.5f){
  uniforms.seaOpticsParams=simd_make_float4(uniforms.vc[235].x,std::clamp(uniforms.vc[235].y,0.f,1.f),stormBlend,hasDirectionalLight?1.f:0.f);
 }else{
  uniforms.seaOpticsParams=simd_make_float4(uniforms.vc[2].x,std::clamp(fallbackRange/10.f,0.f,1.f),stormBlend,hasDirectionalLight?1.f:0.f);
 }
 uniforms.solarDirectionBlend=solarDirectionBlend();
 if(cloudFieldCurrent()||hasDirectionalLight){simd_float4x4 v,p;memcpy(&v,&matrices[storm_render::TransformView],64);memcpy(&p,&matrices[storm_render::TransformProjection],64);simd_float4 clip=simd_mul(p,simd_mul(v,simd_make_float4(cloudFieldCurrent()?uniforms.solarDirectionBlend.xyz:uniforms.pc[31].xyz,0.f)));if(clip.w>0.001f)uniforms.sunScreen={clip.x/clip.w*.5f+.5f,1.f-(clip.y/clip.w*.5f+.5f),1.f,0.f};}
 auto*volume=boundTextures[kind==SeaShaderKind::Foam?4:0].volume;auto*cube=boundTextures[3].cube;uniforms.bumpIsVolume=volume!=nullptr;
 const uint32_t expectedFaces=cube?cube->reflectionExpected:0u;
 const uint32_t validFaces=cube?(cube->reflectionValidMask&cube->reflectionDepthMask&cube->reflectionBackgroundMask):0u;
 if(modernWater&&kind==SeaShaderKind::Sea2&&cube&&expectedFaces&&cube->reflectionGeneration==seaReflectionGeneration&&(validFaces&expectedFaces)==expectedFaces){
  simd_float4x4 viewMatrix;memcpy(&viewMatrix,&matrices[storm_render::TransformView],64);
  auto camera=inverseViewForDraw(viewMatrix).columns[3].xyz-landShadow.worldOrigin;
  uniforms.reflectionCameraOffset=simd_make_float4(camera-simd_make_float3(cube->reflectionOrigin[0],cube->reflectionOrigin[1],cube->reflectionOrigin[2]),float(expectedFaces));
  const auto geoOrigin=simd_make_float3(cube->reflectionGeoOrigin[0],cube->reflectionGeoOrigin[1],cube->reflectionGeoOrigin[2]);
  for(unsigned f=0;f<6;++f){
   if(!(expectedFaces&(1u<<f))){
    uniforms.reflectionFaceOffsets[f]=simd_make_float4(uniforms.reflectionCameraOffset.xyz,0.f);
    continue;
   }
   const bool hasGeo=(cube->reflectionGeometryMask&(1u<<f))!=0u;
   const auto faceOrigin=hasGeo?simd_make_float3(cube->reflectionFaceOrigin[f][0],cube->reflectionFaceOrigin[f][1],cube->reflectionFaceOrigin[f][2]):geoOrigin;
   uniforms.reflectionFaceOffsets[f]=simd_make_float4(camera-faceOrigin,hasGeo?1.f:0.f);
  }
  uniforms.reflectionGeometryMask=cube->reflectionGeometryMask&expectedFaces;
 }
 if((kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sun)&&!cube)return unsupported("sea cube map absent");
 bool modernPass=modernWater&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3||kind==SeaShaderKind::Foam||kind==SeaShaderKind::Sun);
 bool seaShadows=false;
 id<MTLTexture> lampMaps[8]={};
 if(modernPass&&kind==SeaShaderKind::Sea2&&!interfaceBackSceneActive&&target==back&&zbuffer==depth&&landShadow.enabled&&!landShadow.locationActive&&!landShadow.packets.empty()){
  const auto sun=landShadow.traversalSunSnapshot();
  if(sun.valid&&simd_length(sun.direction)>.001f){
   const auto sunEye=shadowCameraWorld();
   flushPendingClear();finish();if(!command)command=[queue commandBuffer];
   if(command&&landShadow.renderSunDepths(metal,command,sceneColor(),sceneDepth(),sunEye,sun.direction,true)){
    landShadow.seaSampling(uniforms.vc[241].xy,uniforms.sunWorld,uniforms.sunFocusSplits);
    uniforms.seaShadowSpec={1.f,1.f/float(landShadow.sunShadowResolution),LandShadow::SeaSunFadeStart,LandShadow::SeaSunFadeEnd};
    seaShadows=true;
   }
  }
  // The main water pass follows opaque geometry. Resolve before taking the
  // refraction snapshot so the hull and water reuse the same shadow cubes.
  if(modernLighting&&lightingScene.authoredCount()&&uniforms.cameraMedium!=1u){
   resolveTraversalShadow();
   const auto eye=shadowCameraWorld()+landShadow.worldOrigin;
   for(unsigned i=0;i<lightingScene.authoredCount()&&uniforms.lampCount<8;++i){
    const unsigned slot=landShadow.shadowSlot(lightingScene.authoredId(i));
    if(!slot)continue;
    const auto&point=landShadow.prepass.points[slot-1];
    const auto&source=lightingScene.relativeLight(i,landShadow.worldOrigin);
    const auto fromEye=point.position-eye;
    if(!source.enabled||!point.map)continue;
    const unsigned k=uniforms.lampCount++;
    uniforms.lampFromEye[k]=simd_make_float4(fromEye,point.range);
    uniforms.lampColor[k]=source.diffuse;
    uniforms.lampFalloff[k]=source.attenuation;
    lampMaps[k]=point.map;
   }
   if(profile.enabled&&uniforms.lampCount){
    if(sceneSmoke.flashes.size()){
     static bool traced=false;
     for(unsigned i=0;!traced&&i<sceneSmoke.flashes.size();++i)
      if(landShadow.shadowSlot(sceneSmoke.flashes[i].id)){
       fprintf(stderr,"[StormMetal] local flash shared by scene receivers and water\n");traced=true;
      }
    }
    static unsigned lampTick=0;
    if(!(lampTick++&255u))fprintf(stderr,"[StormMetal] sea receivers: %u shadowed local lights; first slot height %.1fm range %.1fm\n",uniforms.lampCount,uniforms.lampFromEye[0].y+uniforms.vc[23].y,uniforms.lampFromEye[0].w);
   }
  }
 }
 if(modernWater&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3||kind==SeaShaderKind::Sun)){
  if(prepareSeaScene(uniforms)&&kind!=SeaShaderKind::Sun)
   seaLensInput=storm_metal::SeaLensInput::make(uniforms.sunScreen,uniforms.solarSpectrum.xyz,
     uniforms.pc[31].w,stormBlend,uniforms.projection.columns[1].y,cinematic,lightShaftsEnabled);
 }
 uniforms.hdr=sceneHDR&&target==back;
 if(primitives&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3))captureAimModelBeforeDraw(true);
 const auto savedDepthWrite=rs[storm_render::RenderDepthWrite];
 if(aimModelScope.water&&aimModelScope.captured&&(kind==SeaShaderKind::Foam||kind==SeaShaderKind::Sun))rs[storm_render::RenderDepthWrite]=false;
 auto hr=applyState(uint64_t(kind)|(modernPass?0x100ull:0),seaLibrary,seaVertexNSString(kind),seaPixelNSString(kind,modernPass));rs[storm_render::RenderDepthWrite]=savedDepthWrite;if(storm_render::failed(hr))return hr;
	 auto constants=submissionBuffer(&uniforms,sizeof(uniforms));if(!constants.buffer)return storm_render::result::outOfMemory;bindVertexBuffer0(vertices.buffer,vertices.offset);[encoder setVertexBuffer:constants.buffer offset:constants.offset atIndex:1];[encoder setFragmentBuffer:constants.buffer offset:constants.offset atIndex:1];
 for(int stage=0;stage<8;stage++){auto* texture=boundTextures[stage].flat;bindMaterialTexture(texture?texture->gpu():nil,stage);bindMaterialSampler(samplerFor(stage),stage);}
 bindMaterialTexture(volume?volume->gpu():nil,8);bindMaterialTexture(cube?cube->gpu():nil,9);bindMaterialTexture(uniforms.depthRefractionEnabled?sceneColorSnapshot:nil,10);bindMaterialTexture(uniforms.depthRefractionEnabled?sceneDepthSnapshot:nil,11);
 bindMaterialTexture(volumetricSky.clouds[volumetricSky.from],12);bindMaterialTexture(volumetricSky.clouds[volumetricSky.to],13);
 const bool useCubeParallax=uniforms.reflectionCameraOffset.w>0.f;
 bindMaterialTexture(useCubeParallax?cube->reflectionDepth:nil,14);bindMaterialTexture(useCubeParallax?cube->reflectionBackground:nil,15);
 bindShadowTexture(useCubeParallax?cube->reflectionDepthCoarse:nil,16);
 id<MTLTexture> coastTex=(modernWater&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3)&&coast.valid)?oceanFloor.syncCoastTexture(metal):nil;
 bindShadowTexture(coastTex,17);
 if(modernPass&&kind==SeaShaderKind::Sea2){
  bindShadowTexture(seaShadows?landShadow.map:nil,18);
  bindShadowTexture(seaShadows?landShadow.farMap:nil,19);
  if(uniforms.lampCount)[encoder setFragmentTextures:lampMaps withRange:NSMakeRange(28,8)];
 }
	 decltype(vertices) indices{};if(indexData){indices=submissionBuffer(indexData,size_t(primitives)*3*(indexFormat==storm_render::IndexFormat::UInt32?4:2));if(!indices.buffer)return storm_render::result::outOfMemory;}
 auto draw=[&](id<MTLRenderCommandEncoder>e){if(indexData)[e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:primitives*3 indexType:indexFormat==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16 indexBuffer:indices.buffer indexBufferOffset:indices.offset instanceCount:1 baseVertex:base baseInstance:0];else [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:primitives*3];};draw(encoder);
 if(primitives&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3)&&separateWaterReceiver()){
  if(!stampSeaReceiver(kind,vertices.buffer,vertices.offset,constants.buffer,constants.offset,draw))return storm_render::result::failure;
  if(profile.enabled){++profile.draws;profile.vertices+=primitives*3;}
 }
 const bool mainSeaDraw=!interfaceBackSceneActive&&target==back&&primitives&&(kind==SeaShaderKind::Sea2||kind==SeaShaderKind::Sea3);
 // Capture once from the main sea pass, before effects flush with HUD render state.
 if(mainSeaDraw&&modernLighting){
  seaLightCaptured=true;
  if(uniforms.waterIrradiance.w>0.f)sceneSmoke.incident=simd_clamp(irradiation,0.f,1.f);
  if(hasDirectionalLight)sceneSmoke.toLight=uniforms.pc[31].xyz;
  sceneSmoke.extinction=uniforms.airExtinction;
  if(uniforms.fogEnabled&&sceneSmoke.extinction==0.f)
   sceneSmoke.extinction=.69314718f*std::max(0.f,uniforms.vc[1].w);
 }
 if(mainSeaDraw){if(!gpuCapture.path.empty())gpuCapture.seaDrawn=true;if(profile.trace.output)++profile.traceSea;}
 return storm_render::result::ok;
 }
 Stage fixedFunctionStage(unsigned i,uint32_t textured,uint32_t stochastic){
  Stage stage{};
  stage.color={ts[i][storm_render::StageColorOp],ts[i][storm_render::StageColorArg1],ts[i][storm_render::StageColorArg2],ts[i][storm_render::StageColorArg0]};
  if(!textures[i]&&(ts[i][storm_render::StageColorArg1]&storm_render::textureArg::selectMask)==storm_render::textureArg::texture)stage.color.x=storm_render::TextureOpDisable;
  stage.alpha={ts[i][storm_render::StageAlphaOp],ts[i][storm_render::StageAlphaArg1],ts[i][storm_render::StageAlphaArg2],ts[i][storm_render::StageAlphaArg0]};
  stage.coord=ts[i][storm_render::StageTexCoordIndex];stage.result=ts[i][storm_render::StageResultArg];stage.transformFlags=ts[i][storm_render::StageTextureTransform];stage.constantColor=color(ts[i][storm_render::StageConstant]);
  std::memcpy(&stage.transform,&matrices[storm_render::TransformTexture0+i],64);stage.textured=textured;stage.stochastic=stochastic;return stage;
 }
 bool menuWindowLightingDraw()const{
  if(!interfaceBackSceneActive||!menuWindowRoomDraw||landShadow.prepass.inPass||offscreenPointCasterDepth||
     !rs[storm_render::RenderLighting]||!(fvf&storm_render::vertexFormat::normal)||
     (fvf&storm_render::vertexFormat::positionMask)!=storm_render::vertexFormat::xyz||
     !boundTextures[0].flat||!storm_metal::menuWindowRoomMaterial(boundTextures[0].flat->diagnosticLabel))return false;
  // Only draws without projected texture coordinates can lend these
  // varyings to the aperture shader in the CPU-expanded route.
  for(unsigned i=0;i<8&&ts[i][storm_render::StageColorOp]!=storm_render::TextureOpDisable;++i)
   if(ts[i][storm_render::StageTexCoordIndex]>>16)return false;
  return true;
 }
 Uniform prepareFixedFunction(bool bindResources=true){Uniform u{};simd_float4x4 w,v,p;memcpy(&w,&matrices[storm_render::TransformWorld],64);memcpy(&v,&matrices[storm_render::TransformView],64);p=physicalProjection();u.depthMode.x=reverseSceneDepth();u.m=simd_mul(p,simd_mul(v,w));u.viewport={float(vp.X),float(vp.Y),float(vp.Width),float(vp.Height)};u.transformed=(fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyzwTransformed;u.alphaTest=rs[storm_render::RenderAlphaTest]?rs[storm_render::RenderAlphaCompare]:0;u.alphaRef=rs[storm_render::RenderAlphaReference]/255.f;if(riggingMaterialDraw&&rs[storm_render::RenderAlphaTest]&&rs[storm_render::RenderDepthWrite]){u.alphaRef=std::max(u.alphaRef,64.f/255.f);if(!u.alphaTest)u.alphaTest=storm_render::CompareGreater;}u.specularEnable=rs[storm_render::RenderSpecular]!=false;u.factor=color(rs[storm_render::RenderTextureFactor]);u.fogColor=color(rs[storm_render::RenderFogColor]);auto rf=[&](int state){float f;uint32_t bits=rs[state];memcpy(&f,&bits,4);return f;};u.fogParams={rf(storm_render::RenderFogStart),rf(storm_render::RenderFogEnd),rf(storm_render::RenderFogDensity),float(rs[storm_render::RenderFog]?(rs[storm_render::RenderFogTableMode]?rs[storm_render::RenderFogTableMode]:rs[storm_render::RenderFogVertexMode]):0)};
 if(modernLighting&&skyFogEnvironmentCurrent()&&!u.transformed&&!skyFogActive&&
    !interfaceBackSceneActive&&!worldMapModelRole&&!(landShadow.locationActive&&landShadow.indoor)&&
    (u.fogParams.w==1.f||u.fogParams.w==2.f)&&u.fogParams.z>0.f&&
    p.columns[2].w==1.f&&p.columns[0].x>0.f&&p.columns[1].y>0.f){
  u.viewport=screenViewport();
  u.fogParams={1.f/p.columns[0].x,1.f/p.columns[1].y,storm_metal::marineAerosol(u.fogParams.z),-u.fogParams.w};
  u.airEye=storm_metal::airEye(inverseViewForDraw(v),landShadow.worldOrigin);
 }
 // Horizon is scoped by the ISLAND terrain/fort/seabed submission, not the
 // general model role; reflection cubes keep their own camera and projection.
 if(islandHorizonDraw(p)){
  u.viewport=screenViewport();
  u.depthMode.y=std::bit_cast<uint32_t>(1.f/islandHorizon);
  u.depthMode.z=std::bit_cast<uint32_t>(1.f/p.columns[0].x);
  u.depthMode.w=std::bit_cast<uint32_t>(1.f/p.columns[1].y);
 }
 if(menuWindowLightingDraw()){
  // The same weather that shades the harbor feeds the visible aperture.
  // The room uses the unattenuated sky ambient here, not the uniform
  // legacy ambient (which remains capped on ordinary interior draws).
  u.menuWindowSky=simd_make_float4(simd_clamp(color(rs[storm_render::RenderAmbient]).xyz*1.5f,0.f,1.f),1.f);
  if(enabled[0]&&lights[0].Type==storm_render::LightKind::Directional){
   const auto&sun=lights[0];const auto fromSun=simd_make_float4(-sun.Direction.x,-sun.Direction.y,-sun.Direction.z,0.f);
   const auto local=simd_mul(simd_transpose(w),fromSun).xyz;
   const float length=simd_length(local);
   if(length>1.e-5f){
    u.menuWindowSun=simd_make_float4(local/length,0.f);
    u.menuWindowSunColor=simd_make_float4(sun.Diffuse.r,sun.Diffuse.g,sun.Diffuse.b,0.f)*outdoorSolarGain();
   }
  }
 }
__unsafe_unretained id<MTLTexture> shaderTextures[16]{};
__unsafe_unretained id<MTLSamplerState> shaderSamplers[8]{};
unsigned activeStages=0;
for(unsigned i=0;i<8;i++){
 if(ts[i][storm_render::StageColorOp]==storm_render::TextureOpDisable){u.stages[i].color.x=storm_render::TextureOpDisable;break;}
 auto*tex=boundTextures[i].flat;auto*cube=boundTextures[i].cube;
 const uint32_t textured=cube?2:tex?1:0;
 const uint32_t stochastic=tex&&tex->antiTiling&&(ss[i][storm_render::SamplerAddressU]==0||ss[i][storm_render::SamplerAddressU]==storm_render::TextureAddressWrap)&&(ss[i][storm_render::SamplerAddressV]==0||ss[i][storm_render::SamplerAddressV]==storm_render::TextureAddressWrap)?1:0;
 // State/texture-transform writers invalidate the stage; mutable texture labels
 // and nil/flat/cube/volume presence are checked here, without caching gpu().
 const uint32_t effective=uint32_t(textures[i]!=nullptr)|(textured<<1)|(stochastic<<3);
 auto&cached=preparedStages[i];
 if(preparedMaterialsEnabled){if(!cached.valid||cached.effective!=effective){cached.value=fixedFunctionStage(i,textured,stochastic);cached.effective=effective;cached.valid=true;}u.stages[i]=cached.value;}
 else u.stages[i]=fixedFunctionStage(i,textured,stochastic);
 shaderTextures[8+i]=cube?cube->gpu():nil;shaderTextures[i]=tex?tex->gpu():nil;shaderSamplers[i]=samplerFor(i);
 ++activeStages;
}
if(bindResources){
 if(preparedMaterialsEnabled){
  for(unsigned i=0;i<activeStages;i++){bindMaterialTexture(shaderTextures[i],i);bindMaterialTexture(shaderTextures[8+i],8+i);bindMaterialSampler(shaderSamplers[i],i);}
  if(activeStages<8){auto fallback=fallbackSampler();for(unsigned i=activeStages;i<8;i++)bindMaterialSampler(fallback,i);}
 }else{
  if(activeStages<8){auto fallback=fallbackSampler();for(unsigned i=activeStages;i<8;i++)shaderSamplers[i]=fallback;}
  [encoder setFragmentTextures:shaderTextures withRange:NSMakeRange(0,16)];
  [encoder setFragmentSamplerStates:shaderSamplers withRange:NSMakeRange(0,8)];
 }
}
// Scope 2 covers sea ship hulls, which inherit test-off from sea/sky techniques; strict-coverage nets/holes must still cut out.
 auto*baseTexture=boundTextures[0].flat;const bool inferredWorldCoverage=(landShadow.scope==1||landShadow.scope==2)&&!rs[storm_render::RenderBlend]&&baseTexture&&baseTexture->coverageMask();if(islandBaseCoverage(baseTexture,inferredWorldCoverage)){
  u.baseCoverage=1;u.alphaTest=storm_render::CompareGreater;u.alphaRef=islandAlphaReference()/255.f;
 }else if(inferredWorldCoverage){if(!u.alphaTest){u.alphaTest=storm_render::CompareGreater;u.alphaRef=24.f/255.f;}if(u.stages[0].alpha.x==storm_render::TextureOpDisable){u.stages[0].alpha={storm_render::TextureOpSelectArg1,storm_render::textureArg::texture,storm_render::textureArg::current,storm_render::textureArg::current};}}
u.surfaceLight=simd_make_float4(1.f,1.f,1.f,0.f);
// LIGHTING is the material contract, including textured geometry without normals.
// Apply incident light after texture combiners so texture/tfactor cannot bypass it.
if(rs[storm_render::RenderLighting]&&!u.transformed&&!(fvf&storm_render::vertexFormat::normal)){
 const auto light=surfaceLight();
 auto incident=light.sky?marineLight(light).incident:color(rs[storm_render::RenderAmbient]).xyz;
 u.surfaceLight=simd_make_float4(incident,1.f);
}
else if(modernLighting&&rs[storm_render::RenderLighting]&&!u.transformed){
 // Authored reflection maps are reflectance, not an independent emitter.
 // Negative w admits reflection modulation only; ordinary combiners stay intact.
 u.surfaceLight.w=-1.f;
}
return u;}
 storm_render::Result drawLand(ProgramKind kind,storm_render::Primitive type,uint32_t primitives,const uint8_t* data,uint32_t vertexStride,const void* indexData,storm_render::IndexFormat indexFormat,int32_t base,const IndexedSpan* indexed){
  if(!data||base<0||vertexStride<(kind==ProgramKind::Grass?32:24))return storm_render::result::invalidCall;
  if(type!=storm_render::PrimitiveTriangleList&&type!=storm_render::PrimitiveTriangleStrip)return unsupported("land primitive type");
  uint32_t vertexCount=count(type,primitives),indexCount=vertexCount;
  if(indexData){uint32_t maximum=0;if(backendOptimizationEnabled&&indexed)maximum=indexed->last;else for(uint32_t i=0;i<indexCount;i++)maximum=std::max(maximum,indexFormat==storm_render::IndexFormat::UInt32?((const uint32_t*)indexData)[i]:uint32_t(((const uint16_t*)indexData)[i]));vertexCount=maximum+base+1;}
  const unsigned matrixSlot=kind==ProgramKind::Grass?32:0;simd_float4 producerMatrix[4];std::memcpy(producerMatrix,vertexConstants+matrixSlot,sizeof(producerMatrix));
  if(!consumeProducerMatrices(kind==ProgramKind::Grass?1:3,vertexConstants+matrixSlot,producerMatrix))return storm_render::result::failure;
  auto hr=applyState(uint64_t(kind),library,kind==ProgramKind::Grass?@"grass_vs":@"worldmap_vs",@"fs");if(storm_render::failed(hr))return hr;
  Uniform u=prepareFixedFunction();LandUniform l{};memcpy(l.vc,vertexConstants,sizeof(vertexConstants));std::memcpy(l.vc+matrixSlot,producerMatrix,sizeof(producerMatrix));l.stride=vertexStride;if(kind==ProgramKind::Grass)prepareGrassLighting(l.vc);
	  auto vertices=submissionBuffer(data,size_t(vertexCount)*vertexStride);if(!vertices.buffer)return storm_render::result::outOfMemory;
	  auto constants=submissionBuffer(&l,sizeof(l));if(!constants.buffer)return storm_render::result::outOfMemory;bindVertexBuffer0(vertices.buffer,vertices.offset);bindFixedFunction(u);[encoder setVertexBuffer:constants.buffer offset:constants.offset atIndex:2];
  MTLPrimitiveType primitive=type==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:MTLPrimitiveTypeTriangle;
	  if(indexData){auto indices=submissionBuffer(indexData,size_t(indexCount)*(indexFormat==storm_render::IndexFormat::UInt32?4:2));if(!indices.buffer)return storm_render::result::outOfMemory;[encoder drawIndexedPrimitives:primitive indexCount:indexCount indexType:indexFormat==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16 indexBuffer:indices.buffer indexBufferOffset:indices.offset instanceCount:1 baseVertex:base baseInstance:0];}else [encoder drawPrimitives:primitive vertexStart:0 vertexCount:vertexCount];return storm_render::result::ok;
 }
 storm_render::Result drawEffect(ProgramKind kind,storm_render::Primitive type,uint32_t primitives,const uint8_t* data,uint32_t vertexStride,const void* indexData,storm_render::IndexFormat indexFormat,int32_t base){
  uint32_t minimum=kind==ProgramKind::Particles?56:36;
  if(!data||vertexStride<minimum||type!=storm_render::PrimitiveTriangleList||base<0)return storm_render::result::invalidCall;
  id<MTLLibrary> __strong& program=kind==ProgramKind::Particles?particlesLibrary:causticLibrary;
  if(!program){NSError*error=nil;const std::string source=kind==ProgramKind::Particles?std::string(particlesShaderSource):causticLogicalDepthSource();if(source.empty())return storm_render::result::failure;const auto combined=std::string(storm_metal::skyFogMSL)+source;program=[metal newLibraryWithSource:[NSString stringWithUTF8String:combined.c_str()] options:nil error:&error];if(!program){fprintf(stderr,"[StormMetal] effect shader compile: %s\n",error.localizedDescription.UTF8String);return storm_render::result::failure;}}
  uint32_t countVertices=primitives*3,vertexCount=countVertices;
  if(indexData){uint32_t maximum=0;for(uint32_t i=0;i<countVertices;i++)maximum=std::max(maximum,indexFormat==storm_render::IndexFormat::UInt32?((const uint32_t*)indexData)[i]:uint32_t(((const uint16_t*)indexData)[i]));vertexCount=maximum+base+1;}
	  auto vertices=submissionBuffer(data,size_t(vertexCount)*vertexStride);if(!vertices.buffer)return storm_render::result::outOfMemory;
  SeaUniform u{};memcpy(u.vc,vertexConstants,sizeof(vertexConstants));memcpy(u.pc,pixelConstants,sizeof(pixelConstants));u.stride=vertexStride;u.fogColor=color(rs[storm_render::RenderFogColor]);u.fogEnabled=rs[storm_render::RenderFog];
  if(kind==ProgramKind::Caustic){u.vc[255]=u.vc[2];if(!consumeProducerMatrices(2,vertexConstants,u.vc,&u.vc[255]))return storm_render::result::failure;}
  if(kind==ProgramKind::Particles&&reverseSceneDepth()){
   // bb_processor publishes the transpose of the current logical projection
   // in vc7..10; retain its separately authored view matrix in vc3..6.
   const auto logical=simd_transpose(physicalProjectionFor(false));
   if(std::memcmp(u.vc+7,&logical,sizeof(logical)))return storm_render::result::failure;
   const auto physical=simd_transpose(physicalProjection());std::memcpy(u.vc+7,&physical,sizeof(physical));
  }
  auto*texture0=boundTextures[0].flat;bool modernParticle=modernEffects&&kind==ProgramKind::Particles;bool waterParticle=modernParticle&&texture0&&texture0->weatherWaterEffect;
  if(waterParticle){
   const storm_weather_surface::Color fog{u.fogColor.x,u.fogColor.y,u.fogColor.z};
   const auto foam=storm_weather_surface::deriveFoam(fog,marineLight(surfaceLight()).paletteAmbient);
   u.weatherFoam={foam[0],foam[1],foam[2],1.f};
  }
  NSString*particleFragment=waterParticle?@"particle_water_fs":modernParticle?@"particle_modern_fs":@"particle_fs";auto hr=applyState(uint64_t(kind)|(modernParticle?0x200ull:0)|(waterParticle?0x400ull:0),program,kind==ProgramKind::Particles?@"particle_vs":@"caustic_vs",kind==ProgramKind::Particles?particleFragment:@"caustic_fs");if(storm_render::failed(hr))return hr;
	  auto constants=submissionBuffer(&u,sizeof(u));if(!constants.buffer)return storm_render::result::outOfMemory;bindVertexBuffer0(vertices.buffer,vertices.offset);[encoder setVertexBuffer:constants.buffer offset:constants.offset atIndex:1];[encoder setFragmentBuffer:constants.buffer offset:constants.offset atIndex:1];
  for(int i=0;i<8;i++){auto*texture=boundTextures[i].flat;bindMaterialTexture(texture?texture->gpu():nil,i);bindMaterialSampler(samplerFor(i),i);}
	  if(indexData){auto indices=submissionBuffer(indexData,size_t(countVertices)*(indexFormat==storm_render::IndexFormat::UInt32?4:2));if(!indices.buffer)return storm_render::result::outOfMemory;[encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:countVertices indexType:indexFormat==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16 indexBuffer:indices.buffer indexBufferOffset:indices.offset instanceCount:1 baseVertex:base baseInstance:0];}else [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:countVertices];
  return storm_render::result::ok;
 }
 struct BridgeUniform {simd_float4x4 m,view,projection;simd_float4 viewport;uint32_t stride,fvf,transformed,mode;simd_float4 params,smokeLight,softDepth;};
 // Set only while billboard particles are drawn: light direction in view space
 // (w = contrast) and the depth equation of the opaque snapshot (z = enabled).
 simd_float4 particleSmokeLight{},particleSoftDepth{};
 bool drawBridge(const void*data,size_t bytes,NSUInteger vertices,NSString*vertexName,uint64_t key,uint32_t mode=0,simd_float4 params={0,0,0,0},MTLPrimitiveType primitive=MTLPrimitiveTypeTriangle,NSString*fragmentName=@"fs",bool transientUpload=false,id<MTLTexture> vertexTexture0=nil){
  if(!vertices)return true;if(!data||!bytes||!library||vertices>UINT32_MAX)return false;
	  SubmissionSlice buffer{};
  if(transientUpload){
   auto transient=[metal newBufferWithBytes:data length:bytes options:MTLResourceStorageModeShared];
   if(!transient)return false;
   buffer={transient,0,bytes};
   if(profile.enabled){++profile.buffers;profile.bytes+=bytes;}
  }else buffer=submissionBuffer(data,bytes);
  if(!buffer.buffer)return false;
  const bool solar=solarVisualActive&&cloudFieldCurrent()&&sameNS(fragmentName,@"fs");
  auto hr=applyState((0x8000ull+key)|(solar?0x20000ull:0),library,vertexName,solar?@"fs_solar":fragmentName);if(storm_render::failed(hr))return false;
  Uniform u=prepareFixedFunction();BridgeUniform bridge{};bridge.m=u.m;memcpy(&bridge.view,&matrices[storm_render::TransformView],64);bridge.projection=physicalProjection();bridge.viewport=u.viewport;bridge.mode=mode;bridge.params=params;bridge.smokeLight=particleSmokeLight;bridge.softDepth=particleSoftDepth;
  if(solar)bindSolarVisual();
  bridge.view=worldBillboardView();
  for(int i=0;i<8;i++){auto*texture=boundTextures[i].flat;bindMaterialTexture(texture?texture->gpu():nil,i);bindMaterialSampler(samplerFor(i),i);}
  if(particleSoftDepth.z>.5f)[encoder setFragmentTexture:sceneDepthSnapshot atIndex:28];
  if(vertexTexture0)[encoder setVertexTexture:vertexTexture0 atIndex:0];
	  bindVertexBuffer0(buffer.buffer,buffer.offset);bindFixedFunction(u);[encoder setVertexBytes:&bridge length:sizeof(bridge) atIndex:2];
  [encoder drawPrimitives:primitive vertexStart:0 vertexCount:vertices];if(profile.enabled){++profile.draws;profile.vertices+=vertices;}return true;
 }
 void drawAdvancedBillboards(const BridgeAdvanced*particles,size_t count,uint32_t blend){
  if(!count||count>UINT32_MAX/6)return;
  const bool upgraded=advancedParticlePresentationEnabled;
  const auto*atlas=boundTextures[0].flat;
  const bool magnify=upgraded&&modernEffects&&atlas&&atlas==boundTextures[1].flat;
  const bool closeSmoke=magnify&&blend==1&&rs[storm_render::RenderSeparateAlphaBlend]==0;
  const simd_float4 params={float(magnify),float(closeSmoke),0,0};
  if(!seaLightCaptured&&modernLighting&&target==back&&!interfaceBackSceneActive&&!shipFireSceneClosed)
   ensureSceneSmokeLighting();
  const bool lightSmoke=seaLightCaptured&&target==back&&!interfaceBackSceneActive&&!shipFireSceneClosed;
  if(!upgraded&&!lightSmoke){
   drawBridge(particles,count*sizeof(*particles),count*6,@"bridge_advanced_vs",5+blend,0,params,
              MTLPrimitiveTypeTriangle,@"bridge_advanced_fs");
   return;
  }
  const auto smokeCell=[](const float*uv){
   if(uv[2]-uv[0]!=.125f||uv[3]-uv[1]!=.125f)return false;
   const unsigned cell=unsigned(uv[1]*8.f+.5f)*8u+unsigned(uv[0]*8.f+.5f);
   return cell==3||cell==6||(cell>=12&&cell<=15)||cell==32||cell==33||cell==35;
  };
  struct ParticleSurface {Device&d;~ParticleSurface(){d.particleSmokeLight=d.particleSoftDepth={};if(d.encoder)[d.encoder setFragmentTexture:nil atIndex:28];}} particleSurface{*this};
  if(lightSmoke){
   const auto toward=simd_mul(worldBillboardView(),simd_make_float4(sceneSmoke.toLight,0.f)).xyz;
   const auto&incident=sceneSmoke.incident;
   // Overcast and night light has no side: keep only part of the contrast.
   const float contrast=.45f+.55f*std::clamp((incident.x+incident.y+incident.z)/3.f*1.6f-.25f,0.f,1.f);
   if(simd_length_squared(toward)>1.e-6f)particleSmokeLight=simd_make_float4(simd_normalize(toward),contrast);
  }
  {
   const auto lens=physicalProjection();
   if(waterSnapshotReady&&sceneDepthSnapshot&&target==back&&zbuffer==depth&&snapshotDepthEpoch==sceneDepthEpoch&&
      snapshotReverseZ==reverseSceneDepth()&&!memcmp(&snapshotProjection,&lens,64)&&!memcmp(&snapshotViewport,&vp,sizeof(vp))&&
      sceneDepthSnapshot.width==renderColor().width&&sceneDepthSnapshot.height==renderColor().height&&std::abs(lens.columns[2].w-1.f)<1.e-4f)
    particleSoftDepth={lens.columns[2].z,lens.columns[3].z,1.f,0.f};
  }
  // Keep the existing 544 KiB high-water limit even with the smoke flag. A
  // rare larger burst doesn't pin excess buffers; preserve order across chunks.
  constexpr size_t arenaBudget=544*1024;
  auto submit=[&](const BridgeAdvanced*records,size_t size){
   if(!size)return;
   if(lightSmoke){
    const auto eye=shadowCameraWorld();
    const bool localFog=skyFogEnvironmentCurrent()&&(rs[storm_render::RenderFog]||skyFogActive||
        (localWeather.current&&rs[storm_render::RenderDepthTest]));
    for(size_t i=0;i<size;++i)if(records[i].closeSmokeDetail||(records[i].addPower>=.9f&&smokeCell(records[i].uv0)&&smokeCell(records[i].uv1))){
     if(records!=advancedParticleBatch.data()){
      std::copy_n(records,size,advancedParticleBatch.data());
      records=advancedParticleBatch.data();
     }
     auto& p=advancedParticleBatch[i];
     p.color=sceneSmoke.smokeTint(p.color,eye,{p.center[0],p.center[1],p.center[2]},localFog);
    }
   }
   const size_t bytes=size*sizeof(*records),aligned=(bytes+255u)&~size_t(255);
   bool transient=aligned>arenaBudget-advancedParticleArenaBytes;
   if(!transient)advancedParticleArenaBytes+=aligned;
   if(!drawBridge(records,bytes,size*6,@"bridge_advanced_vs",5+blend,0,params,
                  MTLPrimitiveTypeTriangle,@"bridge_advanced_fs",transient)&&!advancedParticleUploadReported){
    advancedParticleUploadReported=true;
    std::fprintf(stderr,"[StormMetal] advanced particle batch skipped: %zu billboard records\n",size);
   }
  };
  if(!upgraded||count<=advancedParticleBatch.size()){
   for(size_t i=0;i<count;i+=advancedParticleBatch.size())
    submit(particles+i,std::min(count-i,advancedParticleBatch.size()));
   return;
  }

  const auto view=worldBillboardView(),projection=physicalProjection();
  const auto raster=screenViewport();
  const auto visible=[&](const BridgeAdvanced&particle){
   return storm_metal::particlePresentationBounds(view,projection,raster.zw,particle);
  };
  // Population limits are applied when admitting new particles. Do not
  // recompute the opacity of effects in flight when new ones arrive.
  size_t used=0;
  for(size_t i=0;i<count;++i){
   if(!visible(particles[i]).visible)continue;
   advancedParticleBatch[used++]=particles[i];
   if(used==advancedParticleBatch.size()){submit(advancedParticleBatch.data(),used);used=0;}
  }
  submit(advancedParticleBatch.data(),used);
 }

 bool drawIslandForest(const storm_island_forest::Vertex*vertices,size_t vertexCount,const storm_island_forest::Instance*instances,size_t instanceCount,const float*world,float seconds,const float*wind){
  using namespace storm_island_forest;
  if(!vertexCount||!instanceCount)return true;
  if(!vertices||!instances||!world||!wind||!library||vertexCount>20000||instanceCount>MaximumVisible||vertexCount%3)return false;
  ForestDeformUniform deform{};std::memcpy(&deform.world,world,64);deform.world.columns[3].xyz+=landShadow.worldOrigin;deform.wind={seconds,wind[0],wind[1],wind[2]};deform.vertexCount=uint32_t(vertexCount);deform.instanceCount=uint32_t(instanceCount);
  auto mesh=submissionBuffer(vertices,vertexCount*sizeof(*vertices)),roots=submissionBuffer(instances,instanceCount*sizeof(*instances));if(!mesh.buffer||!roots.buffer)return false;
  simd_float4x4 view,projection=physicalProjection();std::memcpy(&view,&matrices[storm_render::TransformView],64);
  const auto camera=simd_inverse(view).columns[3].xyz;
  auto hr=applyState(0x8103ull,library,@"island_forest_vs",@"fs_landlit");if(storm_render::failed(hr))return false;
  Uniform u=prepareFixedFunction();u.m=simd_mul(projection,view);u.transformed=0;u.surfaceLight={0,0,0,0};u.specularEnable=0;u.baseCoverage=1;
  RawLandUniform raw{};raw.m=u.m;raw.world=matrix_identity_float4x4;raw.materialDiffuse=raw.materialAmbient=raw.materialSkyAmbient={1,1,1,1};raw.sceneAmbient=color(rs[storm_render::RenderAmbient]);raw.stride=sizeof(storm_island_forest::Vertex);raw.normalOffset=offsetof(storm_island_forest::Vertex,normal);raw.colorOffset=offsetof(storm_island_forest::Vertex,color);raw.uvOffset=offsetof(storm_island_forest::Vertex,uv);raw.uvCount=raw.hasColor=raw.diffuseFromColor=raw.ambientFromColor=raw.authoredAlpha=1;
  const auto field=surfaceLight();
  raw.sceneAmbient.xyz*=field.ambientWeight;
  if(field.sky)std::copy(field.sky->begin(),field.sky->end(),raw.skyLight);
  if(field.sky==&volumetricSky.surfaceIrradiance){raw.materialAmbient=raw.materialSkyAmbient={.55f,.58f,.60f,1.f};raw.ambientFromColor=0;raw.outdoorResponse=modernLighting?1u:0u;raw.cameraPosition.w=landShadow.worldOrigin.y;raw.authoredAlpha|=24u;}
  const auto gain=field.sunGain;
  for(unsigned i=0;i<8;i++)if(enabled[i]){const auto&light=lights[i];raw.lightMask|=1u<<i;raw.lightDiffuse[i]={light.Diffuse.r,light.Diffuse.g,light.Diffuse.b,light.Diffuse.a};raw.lightAmbient[i]={light.Ambient.r,light.Ambient.g,light.Ambient.b,light.Ambient.a};raw.lightDirection[i]={light.Direction.x,light.Direction.y,light.Direction.z,0};raw.lightPositionRange[i]={light.Position.x,light.Position.y,light.Position.z,light.Range};raw.lightAttenuation[i]={light.Attenuation0,light.Attenuation1,light.Attenuation2,0};if(light.Type==storm_render::LightKind::Directional){raw.directionalMask|=1u<<i;raw.lightDiffuse[i]*=gain;}}
  auto sampling=landShadow.sampling(matrix_identity_float4x4);
  bindVertexBuffer0(mesh.buffer,mesh.offset);bindFixedFunction(u);[encoder setVertexBytes:&deform length:sizeof(deform) atIndex:2];[encoder setVertexBytes:&raw length:sizeof(raw) atIndex:3];bindLandSampling(sampling,4);[encoder setVertexBuffer:roots.buffer offset:roots.offset atIndex:5];bindShadowTexture(landShadow.map,16);bindShadowTexture(landShadow.farMap,17);for(unsigned i=0;i<8;i++)bindShadowTexture(landShadow.prepass.points[i].map,18+i);
  [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:vertexCount instanceCount:instanceCount];if(profile.enabled){++profile.draws;profile.vertices+=vertexCount*instanceCount;}
  // Only the nearby shadow footprint needs a concrete stream. It is expanded
  // by the same GPU function, then uses the existing raw caster/receiver and
  // point registry unchanged; no per-tree draw calls or CPU mesh expansion.
  if(!landShadow.enabled||landShadow.locationActive||landShadow.resolved||landShadow.prepass.frame||target!=back||zbuffer!=depth)return true;
  if(forestShadowFrame!=dynamicSkyFrame){forestShadowFrame=dynamicSkyFrame;forestShadowVertices=0;}
  const unsigned remaining=MaximumShadowVertices-std::min(MaximumShadowVertices,forestShadowVertices);if(remaining<vertexCount)return true;
  std::vector<storm_island_forest::Instance> shadowRoots;shadowRoots.reserve(std::min(instanceCount,size_t(remaining/vertexCount)));
  simd_float3 minimum={INFINITY,INFINITY,INFINITY},maximum={-INFINITY,-INFINITY,-INFINITY};
  for(size_t i=0;i<instanceCount&&shadowRoots.size()<remaining/vertexCount;i++){const auto&r=instances[i];auto p=simd_mul(deform.world,simd_make_float4(r.root[0],r.root[1],r.root[2],1)).xyz;const float reach=landShadow.farSunCoverage()+r.scale*3.f;if(simd_length(p.xz-camera.xz)>reach)continue;shadowRoots.push_back(r);minimum=simd_min(minimum,p-simd_make_float3(r.scale,.5f,r.scale));maximum=simd_max(maximum,p+simd_make_float3(r.scale,r.scale*1.1f,r.scale));}
  if(shadowRoots.empty())return true;
  if(!forestExpandKernel){NSError*error=nil;forestExpandKernel=[metal newComputePipelineStateWithFunction:[library newFunctionWithName:@"island_forest_expand"] error:&error];if(!forestExpandKernel){fprintf(stderr,"[StormMetal] forest expansion: %s\n",error.localizedDescription.UTF8String);return false;}}
  deform.instanceCount=uint32_t(shadowRoots.size());const size_t expandedCount=vertexCount*shadowRoots.size();auto shadowInstances=submissionBuffer(shadowRoots.data(),shadowRoots.size()*sizeof(shadowRoots[0]));auto expanded=frameArena.allocate(metal,expandedCount*sizeof(*vertices)),indices=frameArena.allocate(metal,expandedCount*sizeof(uint32_t));if(!shadowInstances.buffer||!expanded.buffer||!indices.buffer)return false;
  pendingForestExpands.push_back({mesh.buffer,mesh.offset,shadowInstances.buffer,shadowInstances.offset,deform,expanded.buffer,expanded.offset,indices.buffer,indices.offset,expandedCount});forestShadowVertices+=unsigned(expandedCount);
  auto*texture=boundTextures[0].flat;LandShadow::Packet packet{};packet.vertices=expanded.buffer;packet.vertexOffset=expanded.offset;packet.indices=indices.buffer;packet.indexOffset=indices.offset;packet.count=expandedCount;packet.primitive=MTLPrimitiveTypeTriangle;packet.cull=MTLCullModeNone;packet.world=matrix_identity_float4x4;packet.mvp=u.m;packet.viewport=rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ});packet.alphaTexture=texture?texture->gpu():nil;packet.sampler=samplerFor(0);packet.alphaRef=u.alphaRef;packet.alphaTest=true;packet.alphaFunc=storm_render::CompareGreater;packet.modulation=1;packet.fogColor=u.fogColor;packet.fogParams=u.fogParams;packet.airEye=u.airEye;packet.reverseZ=u.depthMode.x!=0;packet.raw=true;packet.indexType=MTLIndexTypeUInt32;packet.registryStride=raw.stride;packet.registryUvOffset=raw.uvOffset;packet.registryColorOffset=raw.colorOffset;packet.registryUseColorAlpha=true;packet.registryBounds={minimum,maximum};
  const uint64_t geometry[]={uint64_t(vertexCount),uint64_t(expandedCount),uint64_t(raw.stride)};const uint64_t version=hashBytes(&deform,sizeof(deform))^hashBytes(shadowRoots.data(),shadowRoots.size()*sizeof(shadowRoots[0]));packet.registryKey={uint64_t(vertices),version,uint64_t(vertices)^1u,version,hashBytes(geometry,sizeof(geometry)),0,texture?texture->cacheIdentity:0,0};packet.rawCaster={raw.stride,raw.colorOffset,raw.uvOffset,1,1,1,1};
  auto&r=packet.rawReceiver;r.world=raw.world;r.materialDiffuse=raw.materialDiffuse;r.materialAmbient=raw.materialAmbient;r.sceneAmbient=raw.sceneAmbient;std::copy(std::begin(raw.skyLight),std::end(raw.skyLight),r.skyLight);r.stride=raw.stride;r.normalOffset=raw.normalOffset;r.colorOffset=raw.colorOffset;r.hasColor=1;r.lightMask=raw.lightMask;r.directionalMask=raw.directionalMask;r.diffuseFromColor=r.ambientFromColor=1;
  for(unsigned i=0;i<8;i++){r.lightDiffuse[i]=raw.lightDiffuse[i];r.lightAmbient[i]=raw.lightAmbient[i];r.lightDirection[i]=raw.lightDirection[i];r.lightPositionRange[i]=raw.lightPositionRange[i];r.lightAttenuation[i]=raw.lightAttenuation[i];r.lightIds[i]=landShadow.prepass.lightIds[i];}
  const unsigned previous=landShadow.scope;landShadow.scope=1;landShadow.append(packet,expandedCount);landShadow.scope=previous;return true;
 }
 bool drawGrass(const BridgeGrass*instances,size_t count){
  if(!count)return true;if(!instances||!library)return false;auto buffer=submissionBuffer(instances,count*sizeof(*instances));if(!buffer.buffer)return false;
  simd_float4 producerMatrix[4];std::memcpy(producerMatrix,vertexConstants+32,sizeof(producerMatrix));const char*failure=nullptr;if(!consumeProducerMatrices(1,vertexConstants+32,producerMatrix,nullptr,&failure)){fprintf(stderr,"[StormMetal] grass draw rejected: %s\n",failure?failure:"physical view-projection unavailable");return false;}
  auto hr=applyState(0x8002ull,library,@"bridge_grass_vs",@"fs");if(storm_render::failed(hr))return false;Uniform u=prepareFixedFunction();GrassUniform grass{};memcpy(grass.vc,vertexConstants,sizeof(grass.vc));std::memcpy(grass.vc+32,producerMatrix,sizeof(producerMatrix));prepareGrassLighting(grass.vc);
  bindVertexBuffer0(buffer.buffer,buffer.offset);bindFixedFunction(u);[encoder setVertexBytes:&grass length:sizeof(grass) atIndex:2];[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:count*6];if(profile.enabled){++profile.draws;profile.vertices+=count*6;}return true;
 }
 FrameArena::Slice triangleFanIndices(uint32_t primitives,const void*indices,storm_render::IndexFormat format){
  const size_t bytes=size_t(primitives)*3*sizeof(uint32_t);auto slice=frameArena.allocate(metal,bytes);if(!slice.buffer)return slice;
  auto*out=static_cast<uint32_t*>(slice.data);const bool wide=format==storm_render::IndexFormat::UInt32;
  const uint32_t anchor=indices?readIndex(indices,wide,0):0;
  for(uint32_t triangle=0;triangle<primitives;triangle++){out[triangle*3]=anchor;out[triangle*3+1]=indices?readIndex(indices,wide,triangle+1):triangle+1;out[triangle*3+2]=indices?readIndex(indices,wide,triangle+2):triangle+2;}
  if(profile.enabled)profile.bytes+=bytes;return slice;
 }
 bool drawCompact(storm_render::Primitive type,uint32_t compactFVF,uint32_t primitives,const void*vertices,uint32_t vertexStride,const void*indices=nullptr,storm_render::IndexFormat indexFormat=storm_render::IndexFormat::UInt16,uint32_t minimum=0,uint32_t vertexCount=0){
  uint32_t references=0;if(!indexedCount(type,primitives,references)||!vertices||!vertexStride)return false;
  const uint32_t position=compactFVF&storm_render::vertexFormat::positionMask;const uint32_t tex=(compactFVF&storm_render::vertexFormat::texCountMask)>>storm_render::vertexFormat::texCountShift;
  const uint32_t allowed=storm_render::vertexFormat::positionMask|storm_render::vertexFormat::normal|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::specular|storm_render::vertexFormat::texCountMask|0x00ff0000u;
  if((compactFVF&~allowed)||(position!=storm_render::vertexFormat::xyz&&position!=storm_render::vertexFormat::xyzwTransformed)||tex>1||vertexShader||pixelShader||declaration||!fixedFunctionStagesSupported())return false;
  uint32_t required=position==storm_render::vertexFormat::xyzwTransformed?16:12;if(compactFVF&storm_render::vertexFormat::normal)required+=12;if(compactFVF&storm_render::vertexFormat::diffuse)required+=4;if(compactFVF&storm_render::vertexFormat::specular)required+=4;if(tex){const uint32_t texSizes[4]={8,12,16,4};required+=texSizes[(compactFVF>>16)&3];}if(vertexStride<required)return false;
  uint32_t uploadVertices=references;if(indices){if((indexFormat!=storm_render::IndexFormat::UInt16&&indexFormat!=storm_render::IndexFormat::UInt32)||!vertexCount)return false;IndexedSpan span;if(!indexedSpan(indices,indexFormat==storm_render::IndexFormat::UInt32,references,0,minimum,vertexCount,uint64_t(minimum)+vertexCount,span))return false;uploadVertices=minimum+vertexCount;}
  if(references)captureAimModelBeforeDraw();
	  auto buffer=submissionBuffer(vertices,size_t(uploadVertices)*vertexStride);if(!buffer.buffer)return false;auto hr=applyState(0x8f00ull,library,@"bridge_compact_vs",@"fs");if(storm_render::failed(hr))return false;
  Uniform u=prepareFixedFunction();BridgeUniform bridge{};bridge.m=u.m;bridge.viewport=u.viewport;bridge.stride=vertexStride;bridge.fvf=compactFVF;bridge.transformed=position==storm_render::vertexFormat::xyzwTransformed;
	  bindVertexBuffer0(buffer.buffer,buffer.offset);bindFixedFunction(u);[encoder setVertexBytes:&bridge length:sizeof(bridge) atIndex:2];
	  MTLPrimitiveType metalType=type==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:type==storm_render::PrimitiveLineStrip?MTLPrimitiveTypeLineStrip:type==storm_render::PrimitiveLineList?MTLPrimitiveTypeLine:type==storm_render::PrimitivePointList?MTLPrimitiveTypePoint:MTLPrimitiveTypeTriangle;
	  if(type==storm_render::PrimitiveTriangleFan){auto fanIndices=triangleFanIndices(primitives,indices,indexFormat);if(!fanIndices.buffer)return false;[encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:NSUInteger(primitives)*3 indexType:MTLIndexTypeUInt32 indexBuffer:fanIndices.buffer indexBufferOffset:fanIndices.offset];}else if(indices){auto ibuffer=submissionBuffer(indices,size_t(references)*(indexFormat==storm_render::IndexFormat::UInt32?4:2));if(!ibuffer.buffer)return false;[encoder drawIndexedPrimitives:metalType indexCount:references indexType:indexFormat==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16 indexBuffer:ibuffer.buffer indexBufferOffset:ibuffer.offset];}else [encoder drawPrimitives:metalType vertexStart:0 vertexCount:references];if(profile.enabled){++profile.draws;profile.vertices+=references;}return true;
 }
 storm_render::Result rejectDraw(storm_render::Primitive type,uint32_t vertexStride){
  auto*vs=vertexShader;auto*ps=pixelShader;
  char message[320];std::snprintf(message,sizeof(message),"draw combo VS(sea=%u,program=%u) PS(sea=%u,program=%u) declaration=%zu primitive=%u stride=%u FVF=%08x streams=0:%u,1:%u",vs?unsigned(vs->kind):0,vs?unsigned(generalProgramKind(vs)):0,ps?unsigned(ps->kind):0,ps?unsigned(generalProgramKind(ps)):0,declaration?declaration->elements.size():0,unsigned(type),vertexStride,unsigned(fvf),stride,streams[1].stride);return unsupported(message);
 }
 storm_render::Result drawDeclaredPoints(uint32_t start,uint32_t countPoints){
  if(!declaration||vertexShader||pixelShader)return rejectDraw(storm_render::PrimitivePointList,stride);
  const storm_render::VertexElement *position=nullptr,*diffuse=nullptr;
  for(const auto&e:declaration->elements){if(e.Stream==255)break;if(e.Method!=storm_render::VertexMethod::Default||e.UsageIndex)return unsupported("point declaration method/index");if(e.Usage==storm_render::VertexSemantic::Position&&e.Type==storm_render::VertexComponent::Float3)position=&e;else if(e.Usage==storm_render::VertexSemantic::Color&&e.Type==storm_render::VertexComponent::Color)diffuse=&e;else return unsupported("point declaration element");}
  if(!position||!diffuse)return storm_render::result::invalidCall;
  auto fetch=[&](const storm_render::VertexElement&e,uint32_t index,uint32_t size)->const uint8_t*{if(e.Stream>=16)return nullptr;auto*b=e.Stream?streams[e.Stream].buffer:vb;uint32_t step=e.Stream?streams[e.Stream].stride:stride,off=e.Stream?streams[e.Stream].offset:offset;if(!b||!step)return nullptr;size_t at=size_t(off)+size_t(index)*step+e.Offset;if(at>b->bytes.size()||size>b->bytes.size()-at)return nullptr;return b->bytes.data()+at;};
  auto stateFloat=[&](storm_render::RenderStateField state){float value;memcpy(&value,&rs[state],4);return value;};
  simd_float4x4 world,view,projection;memcpy(&world,&matrices[storm_render::TransformWorld],64);memcpy(&view,&matrices[storm_render::TransformView],64);memcpy(&projection,&matrices[storm_render::TransformProjection],64);auto modelView=simd_mul(view,world);
  struct PointQuad {float x,y,z,rhw;uint32_t color;float u,v;};std::vector<PointQuad> quads;quads.reserve(size_t(countPoints)*6);
  for(uint32_t i=0;i<countPoints;i++){const uint8_t*point=fetch(*position,start+i,12),*packed=fetch(*diffuse,start+i,4);if(!point||!packed)return storm_render::result::invalidCall;float xyz[3];uint32_t tint;memcpy(xyz,point,12);memcpy(&tint,packed,4);auto eye=simd_mul(modelView,simd_make_float4(xyz[0],xyz[1],xyz[2],1));auto clip=simd_mul(projection,eye);if(clip.w<=0||clip.z<0||clip.z>clip.w)continue;
   float size=stateFloat(storm_render::RenderPointSize);if(rs[storm_render::RenderPointScale]){float distance=simd_length(eye.xyz),denominator=stateFloat(storm_render::RenderPointScaleA)+stateFloat(storm_render::RenderPointScaleB)*distance+stateFloat(storm_render::RenderPointScaleC)*distance*distance;size*=vp.Height/std::sqrt(std::max(1.e-20f,denominator));}size=std::clamp(size,stateFloat(storm_render::RenderPointSizeMin),std::max(stateFloat(storm_render::RenderPointSizeMin),std::min(256.f,stateFloat(storm_render::RenderPointSizeMax))));float half=size*.5f,x=vp.X+(clip.x/clip.w+1)*vp.Width*.5f,y=vp.Y+(1-clip.y/clip.w)*vp.Height*.5f,z=vp.MinZ+(clip.z/clip.w)*(vp.MaxZ-vp.MinZ);if(x+half<vp.X||x-half>vp.X+vp.Width||y+half<vp.Y||y-half>vp.Y+vp.Height)continue;
   const float corners[6][2]={{0,0},{1,0},{0,1},{1,0},{1,1},{0,1}};for(auto&corner:corners)quads.push_back({x+(corner[0]*2-1)*half,y+(corner[1]*2-1)*half,z,1/clip.w,tint,rs[storm_render::RenderPointSprite]?corner[0]:0,rs[storm_render::RenderPointSprite]?corner[1]:0});
  }
  if(quads.empty())return storm_render::result::ok;
  auto*savedDeclaration=declaration;uint32_t savedFVF=fvf,savedLighting=rs[storm_render::RenderLighting],savedCull=rs[storm_render::RenderCullMode];declaration=nullptr;fvf=storm_render::vertexFormat::xyzwTransformed|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::tex1;rs[storm_render::RenderLighting]=false;rs[storm_render::RenderCullMode]=storm_render::CullNone;
  storm_render::Result result=draw(storm_render::PrimitiveTriangleList,uint32_t(quads.size()/3),(const uint8_t*)quads.data(),sizeof(PointQuad),nullptr,storm_render::IndexFormat::UInt16);
  declaration=savedDeclaration;fvf=savedFVF;rs[storm_render::RenderLighting]=savedLighting;rs[storm_render::RenderCullMode]=savedCull;return result;
 }
storm_render::Result draw(storm_render::Primitive t,uint32_t n,const uint8_t* data,uint32_t st,const void* indices,storm_render::IndexFormat fmt,int32_t base=0,const IndexedSpan* indexed=nullptr,bool boundIndexed=false,const IndexedSpanFrameCache::Key* validatedKey=nullptr){bool depthPass=landShadow.prepass.inPass;if(!landShadow.shipAuxiliaryDetail&&(depthPass||offscreenPointCasterDepth))return storm_render::result::ok;if(!depthPass&&!fixedFunctionStagesSupported())return unsupported("fixed-function texture operation");if(depthPass&&(!landShadow.scope||(rs[storm_render::RenderBlend]&&!rs[storm_render::RenderDepthWrite])))return storm_render::result::ok;bool transformedFVF=!declaration&&(fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyzwTransformed;auto*vsProgram=(transformedFVF||depthPass)?nullptr:vertexShader;auto*psProgram=depthPass?nullptr:pixelShader;ProgramKind special=ProgramKind::None;
 if(vsProgram&&psProgram&&seaProgramKind(vsProgram)!=SeaShaderKind::None&&seaProgramKind(vsProgram)==seaProgramKind(psProgram))return drawSea(seaProgramKind(vsProgram),t,n,data,st,indices,fmt,base);
 if(vsProgram&&psProgram&&generalProgramKind(vsProgram)==generalProgramKind(psProgram)&&(generalProgramKind(vsProgram)==ProgramKind::Particles||generalProgramKind(vsProgram)==ProgramKind::Caustic))return drawEffect(generalProgramKind(vsProgram),t,n,data,st,indices,fmt,base);
 if(vsProgram&&!psProgram&&(generalProgramKind(vsProgram)==ProgramKind::Grass||generalProgramKind(vsProgram)==ProgramKind::Worldmap))special=generalProgramKind(vsProgram);
 else if(!vsProgram&&psProgram&&generalProgramKind(psProgram)==ProgramKind::Postprocess)special=ProgramKind::Postprocess;
 else if(vsProgram||psProgram||declaration){if(depthPass){landShadow.prepass.failed=true;++telemetryCasterRejects;}return rejectDraw(t,st);}
 if(special==ProgramKind::Grass||special==ProgramKind::Worldmap)return drawLand(special,t,n,data,st,indices,fmt,base,indexed);
if(!data||!library)return storm_render::result::invalidCall;
uint32_t textureCoordinates=(fvf&storm_render::vertexFormat::texCountMask)>>storm_render::vertexFormat::texCountShift;if(textureCoordinates>8)return storm_render::result::invalidCall;uint32_t requiredStride=(fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyzwTransformed?16:12;requiredStride+=(fvf&storm_render::vertexFormat::normal)?12:0;requiredStride+=(fvf&storm_render::vertexFormat::diffuse)?4:0;requiredStride+=(fvf&storm_render::vertexFormat::specular)?4:0;for(uint32_t uv=0;uv<textureCoordinates;uv++){const uint32_t sizes[]={2,3,4,1};requiredStride+=sizes[(fvf>>(16+uv*2))&3]*4;}if(st<requiredStride)return storm_render::result::invalidCall;
// Matrices and material/light colors cannot change within one draw call.
simd_float4x4 worldMatrix,viewMatrix;memcpy(&worldMatrix,&matrices[storm_render::TransformWorld],64);memcpy(&viewMatrix,&matrices[storm_render::TransformView],64);
bool generatedCoordinates=false;for(int stage=0;stage<8;stage++){if(ts[stage][storm_render::StageColorOp]==storm_render::TextureOpDisable)break;if(ts[stage][storm_render::StageTexCoordIndex]>>16){generatedCoordinates=true;break;}}
auto mc=[](storm_render::Color4 q){return simd_make_float4(q.r,q.g,q.b,q.a);};
auto materialDiffuse=mc(material.Diffuse),materialAmbient=mc(material.Ambient),materialEmissive=mc(material.Emissive),materialSpecular=mc(material.Specular),sceneAmbient=color(rs[storm_render::RenderAmbient]);
const bool menuRoom=menuWindowLightingDraw();
const float sunCutoffZ=interfaceBackSceneActive&&!menuRoom?22.f:0.f;
const auto inverseView=inverseViewForDraw(viewMatrix);const simd_float4 cameraWorld=inverseView.columns[3];const simd_float3 infiniteViewer=simd_normalize(simd_mul(inverseView,simd_make_float4(0.f,0.f,1.f,0.f)).xyz);
if(modernLighting&&landShadow.locationActive&&landShadow.indoor){
 if(dynamicNoCol&&!interfaceBackSceneActive){
  if(landShadow.roomClass==1u){sceneAmbient=simd_make_float4(0.125f,0.116f,0.105f,1.f);}
  else if(landShadow.roomClass==3u){sceneAmbient=simd_make_float4(0.285f,0.265f,0.235f,1.f);}
  else{sceneAmbient=simd_make_float4(0.265f,0.235f,0.195f,1.f);}
 }else{
  const auto fill=interiorAmbient({sceneAmbient.x,sceneAmbient.y,sceneAmbient.z},true);sceneAmbient.x=fill[0];sceneAmbient.y=fill[1];sceneAmbient.z=fill[2];
 }
}
else if(modernLighting&&landShadow.locationActive){
 sceneAmbient.xyz=outdoorNightAmbient(sceneAmbient.xyz,true);
 // Correct legacy Day.c greenish Sun.Ambient (R==G>B) to clean neutral sky shadow tint.
 sceneAmbient.xyz*=simd_make_float3(1.02f,0.94f,1.06f);
}
if(interfaceBackSceneActive){sceneAmbient.x=std::min(sceneAmbient.x,0.16f);sceneAmbient.y=std::min(sceneAmbient.y,0.13f);sceneAmbient.z=std::min(sceneAmbient.z,0.10f);}
bool alphaDisabled=ts[0][storm_render::StageAlphaOp]==storm_render::TextureOpDisable;
for(unsigned stage=1;alphaDisabled&&stage<8&&ts[stage][storm_render::StageColorOp]!=storm_render::TextureOpDisable;stage++)alphaDisabled=ts[stage][storm_render::StageAlphaOp]==storm_render::TextureOpDisable;
auto*landTexture=boundTextures[0].flat;const bool inferredWorldCoverage=(landShadow.scope==1||landShadow.scope==2)&&!rs[storm_render::RenderBlend]&&landTexture&&landTexture->coverageMask();const bool strictIslandCoverage=islandBaseCoverage(landTexture,inferredWorldCoverage);const bool effectiveAlphaTest=rs[storm_render::RenderAlphaTest]||inferredWorldCoverage;const bool recoverAlpha=inferredWorldCoverage&&!rs[storm_render::RenderAlphaTest];const uint32_t effectiveAlphaFunc=strictIslandCoverage||recoverAlpha?storm_render::CompareGreater:rs[storm_render::RenderAlphaCompare];const uint32_t effectiveAlphaRef=strictIslandCoverage?islandAlphaReference():(recoverAlpha?24:rs[storm_render::RenderAlphaReference]);const bool selectedTextureAlpha=(ts[0][storm_render::StageAlphaOp]==storm_render::TextureOpSelectArg1&&ts[0][storm_render::StageAlphaArg1]==storm_render::textureArg::texture)||(ts[0][storm_render::StageAlphaOp]==storm_render::TextureOpSelectArg2&&ts[0][storm_render::StageAlphaArg2]==storm_render::textureArg::texture);bool alphaContract=!effectiveAlphaTest||inferredWorldCoverage||(alphaDisabled&&(depthPass||landShadow.prepass.finished)&&(effectiveAlphaFunc==storm_render::CompareGreater||effectiveAlphaFunc==storm_render::CompareGreaterEqual))||((effectiveAlphaFunc==storm_render::CompareGreater||effectiveAlphaFunc==storm_render::CompareGreaterEqual)&&(selectedTextureAlpha||(ts[0][storm_render::StageAlphaOp]==storm_render::TextureOpModulate&&((ts[0][storm_render::StageAlphaArg1]==storm_render::textureArg::texture&&(ts[0][storm_render::StageAlphaArg2]==storm_render::textureArg::current||ts[0][storm_render::StageAlphaArg2]==storm_render::textureArg::diffuse))||(ts[0][storm_render::StageAlphaArg2]==storm_render::textureArg::texture&&(ts[0][storm_render::StageAlphaArg1]==storm_render::textureArg::current||ts[0][storm_render::StageAlphaArg1]==storm_render::textureArg::diffuse))))));
// One world-draw owner decides receiver coverage for location meshes and MODELR
// objects. Caster capture remains conservative because alpha-tested geometry must
// reproduce authored coverage; a completed prepass can relight every opaque FFP
// partition, including untextured/lightmapped partitions and generated UV passes.
const bool worldDraw=!riggingMaterialDraw&&landShadow.collecting()&&target==back&&zbuffer==depth&&(fvf&storm_render::vertexFormat::normal)&&((fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyz)&&(landShadow.scope==1||landShadow.scope==2)&&rs[storm_render::RenderDepthTest]&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip||t==storm_render::PrimitiveTriangleFan);
const bool blendedCharacterReceiver=landShadow.scope==2&&landShadow.locationLightingReady();
const bool opaqueReceiver=rs[storm_render::RenderDepthWrite]&&!rs[storm_render::RenderBlend];
const bool noColAlphaProp=dynamicNoCol&&landShadow.scope==1&&rs[storm_render::RenderBlend]&&rs[storm_render::RenderDestinationBlend]!=storm_render::BlendOne;
const bool receiverEligible=worldDraw&&landShadow.prepass.finished&&(blendedCharacterReceiver||opaqueReceiver||noColAlphaProp);
// Depth coverage is semantic: Z-writing blended characters are opaque casters;
// alpha test needs a reproducible texture-alpha contract. Extra lightmap stages,
// generated coordinates and an absent texture on untextured geometry do not
// change whether the draw writes depth.
const bool shadowDepthCoverage=rs[storm_render::RenderDepthWrite]&&(!effectiveAlphaTest||(alphaContract&&landTexture));
// Outside Location, MODELR traversal is the authoritative world registry: ship
// hull, mast, cannons, deck player and sailors all enter through this role. The
// final-color/direct-light ratio is texture-stage invariant, so multistage and
// lightmapped opaque objects share this registry.
bool activeSeaPoint=false;for(unsigned light=0;light<8;light++){const auto&candidate=lights[light];activeSeaPoint|=enabled[light]&&candidate.Type==storm_render::LightKind::Point&&candidate.Range>.1f&&(candidate.Diffuse.r>0||candidate.Diffuse.g>0||candidate.Diffuse.b>0)&&landShadow.prepass.lightIds[light];}
const bool activeSun=enabled[0]&&lights[0].Type==storm_render::LightKind::Directional;
const bool seaTraversalCandidate=worldDraw&&!landShadow.locationActive&&!landShadow.prepass.frame&&shadowDepthCoverage;
if(seaTraversalCandidate&&!interfaceBackSceneActive&&target==back&&zbuffer==depth)publishFlashes();
// ShipLights clears its D3D slots before DECK_CAMERA and Sailors submit their
// animated MODELRs. A preceding packet has already frozen the exact lamp
// identity and parameters, so it may admit those late casters without keeping
// a stale slot alive into a no-lamp frame.
const bool priorSeaPoint=seaTraversalCandidate&&landShadow.scope==2&&!activeSun&&!activeSeaPoint&&landShadow.hasTraversalPointSnapshot();
const bool priorSeaSun=seaTraversalCandidate&&landShadow.scope==2&&!activeSun&&landShadow.hasTraversalSunSnapshot();
// Geometry ownership cannot depend on when Weather or ShipLights happens to
// submit its light packet. Resolve remains source-gated, so a no-light frame
// records eligible geometry but never applies a stale shadow.
const bool traversalCapture=seaTraversalCandidate;
const bool dynamicDraw=!depthPass&&(receiverEligible||traversalCapture);
const bool bakedRelight=dynamicDraw&&landShadow.scope==1,actualLighting=((rs[storm_render::RenderLighting]&&(fvf&storm_render::vertexFormat::normal))||dynamicDraw)&&!depthPass;const bool prepassLit=dynamicDraw&&landShadow.prepass.finished;
const bool preserveAuthoredStatic=!dynamicNoCol&&prepassLit&&landShadow.scope==1&&!landShadow.indoor&&!rs[storm_render::RenderLighting];
const bool modernLit=modernLighting&&actualLighting&&(fvf&storm_render::vertexFormat::normal)&&((fvf&storm_render::vertexFormat::positionMask)!=storm_render::vertexFormat::xyzwTransformed);
// One completed sky sample drives every CPU/raw/skinned lighting consumer and
// its shadow packet. Local lamps retain their authored state; sky irradiance replaces the outdoor ambient proxy.
const auto field=surfaceLight(modernLit&&rs[storm_render::RenderLighting]&&special==ProgramKind::None);
const auto solarGain=field.sunGain;
if(field.sky==&volumetricSky.surfaceIrradiance){
 // Authored COLOR1 actors need the WEATHER bounce at night: upper-hemisphere
 // sky SH alone goes black on their vertical and downward-facing surfaces.
 // Keep daylight, prelit locations, sea and interiors on their existing paths.
 const bool actorAmbient=landShadow.locationActive&&!landShadow.indoor&&landShadow.scope==2&&
  rs[storm_render::RenderLighting]&&(fvf&storm_render::vertexFormat::normal)&&(fvf&storm_render::vertexFormat::diffuse)&&
  rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderAmbientMaterialSource]==storm_render::MaterialSourceDiffuseColor&&
  materialAmbient.x==0.f&&materialAmbient.y==0.f&&materialAmbient.z==0.f;
 const float night=actorAmbient?std::clamp(-storm_metal::dynamicSkySunDirection(dynamicSkyInput.hour).y/.13f,0.f,1.f):0.f;
 sceneAmbient.xyz*=night*night*(3.f-2.f*night);
}else sceneAmbient.xyz*=field.ambientWeight;
const std::array<simd_float4,4> skyLight=field.sky?*field.sky:std::array<simd_float4,4>{};
simd_float4 lightAmbient[8],lightDiffuse[8],lightSpecular[8];
for(int li=0;li<8;li++)if(enabled[li]){const bool isSun=lights[li].Type==storm_render::LightKind::Directional;const simd_float4 transmission=isSun?solarGain:simd_make_float4(1.f,1.f,1.f,1.f);lightAmbient[li]=mc(lights[li].Ambient);lightDiffuse[li]=mc(lights[li].Diffuse)*transmission;lightSpecular[li]=mc(lights[li].Specular)*transmission;}
uint32_t inputCount=count(t,n);bool fan=t==storm_render::PrimitiveTriangleFan;uint32_t drawCount=fan?n*3:inputCount;const IndexedSpan*rawIndexed=indexed;if(indexed&&indexed->vertices()>=drawCount)indexed=nullptr;uint32_t num=indexed?indexed->vertices():drawCount;uint64_t previousAllocations=frameArena.allocations;
const bool gpuSkinned=vb&&vb->gpuSkinned&&vb->gpuSkinningBuffer&&skinningPoseActive&&skinningPalette&&st==sizeof(storm::metal::skinning::AnimatedVertex);
bool rawUV=true;for(uint32_t uv=0;uv<textureCoordinates;uv++)rawUV&=((fvf>>(16+uv*2))&3)==0;
// MODELR has already applied bone transforms when it writes this exact stream.
// Do not decode that 36-byte CPU-skinned result into the 112-byte compatibility
// vertex a second time: Metal can consume position/normal/color/UV directly.
constexpr uint32_t skinnedModelFVF=storm_render::vertexFormat::xyz|storm_render::vertexFormat::normal|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::tex1;
const bool rawSkinnedLayout=!declaration&&fvf==skinnedModelFVF&&st==36;
// Resolve WEATHER bounce before the conversion cache hashes sceneAmbient.
const bool sunlitActor=landShadow.locationActive&&!landShadow.indoor&&actualLighting&&
 rs[storm_render::RenderLighting]&&enabled[0]&&lights[0].Type==storm_render::LightKind::Directional&&
 (gpuSkinned||(rawSkinnedLayout&&landShadow.scope==2));
if(sunlitActor){
  const float sunLuma=std::max(0.f,0.299f*lightDiffuse[0].x+0.587f*lightDiffuse[0].y+0.114f*lightDiffuse[0].z);
  const float dayBounce=std::min(sunLuma*0.22f,0.22f);
  sceneAmbient.xyz+=simd_make_float3(dayBounce*1.06f,dayBounce*0.98f,dayBounce*0.95f);
}
constexpr float actorReflectance=.88f;
auto applyActorAlbedo=[&](RawLandUniform&raw,bool authored){
 if(!sunlitActor||!authored)return;
 raw.materialAmbient=simd_make_float4(actorReflectance,actorReflectance,actorReflectance,1.f);
 raw.materialSkyAmbient=raw.materialAmbient;
 raw.ambientFromColor=0;
 raw.outdoorResponse=modernLighting;
 raw.authoredAlpha|=8u;
};
auto setWorldHDR=[&](Uniform&u){
 u.hdr=sceneHDR&&target==back&&modernLit&&!worldMapModelRole&&!interfaceBackSceneActive&&!preserveAuthoredStatic;
 if(u.hdr)hdrLit=true;
};
const unsigned conversionKind=dynamicDraw?2:actualLighting?1:0;const double conversionBegin=profile.enabled?FrameProfile::now():0;
// Depth-only COLOR1 casters contain the same local vertices as unlit FFP.
// Per-face transforms, alpha-test state and textures remain per-draw bindings.
const bool depthUsesVertexAlpha=!depthPass||!rs[storm_render::RenderLighting]||(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse));
// Conversion is expensive for large outdoor locations because legacy fixed-function
// lighting is baked into the expanded vertex stream. Cache that exact result too:
// view/projection remain draw uniforms, while every input that can change decoded
// vertices, baked colors or shadow-removal fractions contributes to this signature.
std::array<uint64_t,8> conversionParts{};
auto conversionSignature=[&](){uint64_t h=1469598103934665603ull;unsigned group=0;auto add=[&](const void*p,size_t size){auto*b=static_cast<const uint8_t*>(p);for(size_t i=0;i<size;i++){h^=b[i];h*=1099511628211ull;if(profile.enabled){conversionParts[group]^=b[i];conversionParts[group]*=1099511628211ull;}}};
 add(&actualLighting,sizeof(actualLighting));add(&dynamicDraw,sizeof(dynamicDraw));add(&bakedRelight,sizeof(bakedRelight));add(&preserveAuthoredStatic,sizeof(preserveAuthoredStatic));add(&prepassLit,sizeof(prepassLit));add(&modernLit,sizeof(modernLit));add(&sunCutoffZ,sizeof(sunCutoffZ));add(&menuRoom,sizeof(menuRoom));
 if(actualLighting||dynamicDraw){
  // Storm puts the camera origin in WORLD's translation and in every light's
  // Position, including the directional sun. Sun/ambient conversion consumes
  // only the normal basis: hashing those unused positions misses on camera bob.
  group=1;for(unsigned column=0;column<3;++column)add(&worldMatrix.columns[column],3*sizeof(float));
  group=2;add(&materialDiffuse,sizeof(materialDiffuse));add(&materialAmbient,3*sizeof(float));add(&materialEmissive,3*sizeof(float));add(&materialSpecular,3*sizeof(float));add(&material.Power,sizeof(material.Power));add(&rs[storm_render::RenderSpecular],sizeof(uint32_t));add(&rs[storm_render::RenderLocalViewer],sizeof(uint32_t));add(&rs[storm_render::RenderSpecularMaterialSource],sizeof(uint32_t));if(rs[storm_render::RenderSpecular]){if(rs[storm_render::RenderLocalViewer])add(&cameraWorld,3*sizeof(float));else add(&infiniteViewer,sizeof(infiniteViewer));}group=3;add(&sceneAmbient,3*sizeof(float));
  bool usesPosition=sunCutoffZ>0.0f;
  for(unsigned li=0;li<8;++li){group=li?5:4;const auto&light=lights[li];const bool consumed=enabled[li]&&!(prepassLit&&lightingScene.authoredCatalog()&&li>0&&landShadow.prepass.lightIds[li])&&!(prepassLit&&li==0&&light.Type==storm_render::LightKind::Directional&&(landShadow.indoor||!landShadow.locationActive)&&!landShadow.prepass.sunValid);add(&consumed,sizeof(consumed));if(!consumed)continue;
   add(&light.Type,sizeof(light.Type));add(&light.Diffuse,3*sizeof(float));add(&light.Ambient,3*sizeof(float));if(rs[storm_render::RenderSpecular])add(&light.Specular,3*sizeof(float));
   if(light.Type==storm_render::LightKind::Directional)add(&light.Direction,sizeof(light.Direction));
   else {usesPosition=true;add(&light.Position,sizeof(light.Position));add(&light.Range,sizeof(light.Range));add(&light.Attenuation0,sizeof(light.Attenuation0));add(&light.Attenuation1,sizeof(light.Attenuation1));add(&light.Attenuation2,sizeof(light.Attenuation2));if(light.Type==storm_render::LightKind::Spot){add(&light.Direction,sizeof(light.Direction));add(&light.Theta,sizeof(light.Theta));add(&light.Phi,sizeof(light.Phi));add(&light.Falloff,sizeof(light.Falloff));}}
   const bool pointContribution=prepassLit&&li>0&&landShadow.prepass.pointId&&landShadow.prepass.lightIds[li]==landShadow.prepass.pointId;add(&pointContribution,sizeof(pointContribution));
  }
  group=6;add(&solarGain,sizeof(solarGain));add(skyLight.data(),sizeof(skyLight));if(usesPosition)add(&worldMatrix.columns[3],3*sizeof(float));
  group=7;add(&rs[storm_render::RenderVertexColor],sizeof(uint32_t));add(&rs[storm_render::RenderDiffuseMaterialSource],sizeof(uint32_t));add(&rs[storm_render::RenderAmbientMaterialSource],sizeof(uint32_t));add(&landShadow.scope,sizeof(landShadow.scope));add(&landShadow.indoor,sizeof(landShadow.indoor));add(&landShadow.locationActive,sizeof(landShadow.locationActive));}
 return h;};
// Animated MODELR buffers are rewritten with DISCARD. Dedicated persistent
// Metal buffers per revision cost hundreds of allocations without frame reuse.
const bool dynamicSource=vb&&((vb->usage&storm_render::usage::dynamic)||(ib&&(ib->usage&storm_render::usage::dynamic)));
// Menus and the HUD use unlit XYZRHW/XYZ fixed-function streams, including a
// DISCARD-written font VB and Draw*PrimitiveUP rectangles. Preserve those
// authored bytes and decode their compact FVF directly in Metal. The previous
// path expanded every source vertex into the 112-byte compatibility structure
// on the CPU even though no lighting or generated coordinates were required.
const uint32_t compactAllowed=storm_render::vertexFormat::positionMask|storm_render::vertexFormat::normal|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::specular|storm_render::vertexFormat::texCountMask|0x00ff0000u;
const uint32_t compactPosition=fvf&storm_render::vertexFormat::positionMask;
bool compactUv=textureCoordinates<=4;
for(uint32_t uv=0;uv<textureCoordinates&&compactUv;++uv)compactUv=((fvf>>(16+uv*2))&3)==0;
const bool nativeUnlit=!offscreenPointCasterDepth&&!dynamicSkyActive&&!skyFogActive&&!solarVisualActive&&!(worldMapModelRole&&boundIndexed&&!dynamicSource&&(fvf&storm_render::vertexFormat::normal))&&!depthPass&&!actualLighting&&!generatedCoordinates&&special==ProgramKind::None&&!(vb&&vb->gpuSkinned)&&
 (t==storm_render::PrimitivePointList||t==storm_render::PrimitiveLineList||t==storm_render::PrimitiveLineStrip||t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip||t==storm_render::PrimitiveTriangleFan)&&
 (compactPosition==storm_render::vertexFormat::xyz||compactPosition==storm_render::vertexFormat::xyzwTransformed)&&!(fvf&~compactAllowed)&&compactUv&&
 (!(fvf&storm_render::vertexFormat::specular)||!rs[storm_render::RenderSpecular]);
if(nativeUnlit){
 const bool hasIndices=indices!=nullptr;const IndexedSpan*span=rawIndexed;
 if(!hasIndices||span){
  const int64_t first=hasIndices?int64_t(span->first)+base:0,last=hasIndices?int64_t(span->last)+base:int64_t(inputCount)-1;
  if(first>=0&&last>=first){
   auto rawVertices=submissionBuffer(data+size_t(first)*st,size_t(last-first+1)*st);
   auto rawIndices=hasIndices&&!fan?submissionBuffer(indices,size_t(inputCount)*(fmt==storm_render::IndexFormat::UInt32?4:2)):SubmissionSlice{};
   auto fanIndices=fan?triangleFanIndices(n,indices,fmt):FrameArena::Slice{};
   if(rawVertices.buffer&&(fan?bool(fanIndices.buffer):(!hasIndices||rawIndices.buffer))){
    auto stateResult=applyState(0x8f01ull,library,@"bridge_compact_vs",@"fs");if(storm_render::failed(stateResult))return stateResult;
    Uniform u=prepareFixedFunction();BridgeUniform bridge{};bridge.m=u.m;bridge.viewport=u.viewport;bridge.stride=st;bridge.fvf=fvf;bridge.transformed=compactPosition==storm_render::vertexFormat::xyzwTransformed;
    bindVertexBuffer0(rawVertices.buffer,rawVertices.offset);bindFixedFunction(u);[encoder setVertexBytes:&bridge length:sizeof(bridge) atIndex:2];
    MTLPrimitiveType metalType=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:t==storm_render::PrimitiveLineStrip?MTLPrimitiveTypeLineStrip:t==storm_render::PrimitiveLineList?MTLPrimitiveTypeLine:t==storm_render::PrimitivePointList?MTLPrimitiveTypePoint:MTLPrimitiveTypeTriangle;
    if(fan)[encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:drawCount indexType:MTLIndexTypeUInt32 indexBuffer:fanIndices.buffer indexBufferOffset:fanIndices.offset instanceCount:1 baseVertex:hasIndices?base-first:0 baseInstance:0];else if(hasIndices)[encoder drawIndexedPrimitives:metalType indexCount:drawCount indexType:fmt==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16 indexBuffer:rawIndices.buffer indexBufferOffset:rawIndices.offset instanceCount:1 baseVertex:base-first baseInstance:0];else [encoder drawPrimitives:metalType vertexStart:0 vertexCount:num];
    const uint32_t submittedVertices=uint32_t(last-first+1);++nativeUnlitDraws;nativeUnlitVertices+=submittedVertices;if(profile.enabled){++profile.rawUnlitDraws;profile.rawUnlitVertices+=submittedVertices;}return storm_render::result::ok;
   }
  }
 }
}
// The sun prepass used to expand every immutable location partition into the
// 112-byte compatibility vertex. Preserve the original indexed span instead:
// position, authored alpha and UV0 are decoded by the depth-only Metal shader.
const bool outdoorLocationShadow=depthPass&&landShadow.locationActive&&!landShadow.indoor&&landShadow.scope==1;
const bool rawOutdoorShadow=outdoorLocationShadow&&boundIndexed&&vb&&ib&&!vb->locked&&!ib->locked&&!dynamicSource&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip)&&((fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyz)&&textureCoordinates<=4&&rawUV&&alphaContract&&(!effectiveAlphaTest||(landTexture&&textureCoordinates));
const bool rawSkinnedShadow=depthPass&&landShadow.scope==2&&gpuSkinned&&boundIndexed&&ib&&!ib->locked&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip)&&alphaContract&&(!effectiveAlphaTest||landTexture);
if(rawOutdoorShadow||rawSkinnedShadow){
 auto rawVertices=rawSkinnedShadow?vb->gpuSkinningBuffer:residentBuffer(vb->bytes,vb->cacheIdentity,vb->cacheRevision),rawIndices=residentBuffer(ib->bytes,ib->cacheIdentity,ib->cacheRevision);if(!rawVertices||!rawIndices)return storm_render::result::outOfMemory;
 const bool hasColor=(fvf&storm_render::vertexFormat::diffuse)!=0;const bool useColorAlpha=hasColor&&(!rs[storm_render::RenderLighting]||(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor));
 const uint32_t colorOffset=rawSkinnedShadow?32:12+((fvf&storm_render::vertexFormat::normal)?12:0),uvOffset=rawSkinnedShadow?36:colorOffset+(hasColor?4:0)+((fvf&storm_render::vertexFormat::specular)?4:0);
 LandShadow::RawCasterUniform raw{st,colorOffset,uvOffset,uint32_t(hasColor),uint32_t(useColorAlpha),uint32_t(textureCoordinates!=0),rs[storm_render::RenderLighting]?materialDiffuse.w:1.f};
 ++landShadow.prepass.casterDraws;landShadow.prepass.casterVertices+=num;if(landShadow.scope==2)++landShadow.prepass.sceneCasterDraws;else ++landShadow.prepass.locationCasterDraws;if(profile.enabled){++profile.rawShadowDraws;profile.rawShadowVertices+=num;}
 simd_float4x4 projection=physicalProjection();simd_float4x4 receiverToWorld=matrix_identity_float4x4;receiverToWorld.columns[3]=simd_make_float4(-landShadow.worldOrigin,1.f);auto mvp=simd_mul(projection,simd_mul(viewMatrix,simd_mul(receiverToWorld,worldMatrix)));LandShadow::Uniform shadow{mvp,mvp,{inferredWorldCoverage?0.f:(alphaDisabled?-1.f:0.f),float(effectiveAlphaTest),effectiveAlphaRef/255.f,float(effectiveAlphaFunc)},{},{}};
if(rawSkinnedShadow){if(!landShadow.prepareCasters(metal))return storm_render::result::failure;if(!skinningShadowPipeline){auto d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[library newFunctionWithName:@"vs_skin_depth"];d.fragmentFunction=[landShadow.library newFunctionWithName:@"land_cutout"];d.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;NSError*error=nil;skinningShadowPipeline=[metal newRenderPipelineStateWithDescriptor:d error:&error];if(!skinningShadowPipeline){fprintf(stderr,"[StormMetal] skinning shadow pipeline: %s\n",error.localizedDescription.UTF8String);return storm_render::result::failure;}}bindPipeline(skinningShadowPipeline);SkinUniform skin{skinningBoneCount};[encoder setVertexBuffer:skinningPalette offset:skinningPaletteOffset atIndex:4];[encoder setVertexBytes:&skin length:sizeof(skin) atIndex:5];[encoder setVertexBytes:&shadow.lightWorld length:sizeof(shadow.lightWorld) atIndex:6];}else bindPipeline(landShadow.rawCaster);bindDepth(landShadow.writeDepth);bindCull(rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack);bindVertexBuffer0(rawVertices,offset);[encoder setVertexBytes:&shadow length:sizeof(shadow) atIndex:1];[encoder setVertexBytes:&raw length:sizeof(raw) atIndex:3];[encoder setFragmentBytes:&shadow length:sizeof(shadow) atIndex:1];bindMaterialTexture(landTexture?landTexture->gpu():nil,0);bindMaterialSampler(samplerFor(0),0);MTLPrimitiveType rawType=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:MTLPrimitiveTypeTriangle;NSUInteger rawIndexOffset=NSUInteger(static_cast<const uint8_t*>(indices)-ib->bytes.data());MTLIndexType rawIndexType=fmt==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16;[encoder drawIndexedPrimitives:rawType indexCount:drawCount indexType:rawIndexType indexBuffer:rawIndices indexBufferOffset:rawIndexOffset instanceCount:1 baseVertex:base baseInstance:0];return storm_render::result::ok;
}
if(outdoorLocationShadow){if(profile.enabled){++profile.legacyShadowDraws;profile.legacyShadowVertices+=num;}const char*required=getenv("STORM_METAL_REQUIRE_NATIVE_SHADOW");if(required&&strcmp(required,"0")!=0){landShadow.prepass.failed=true;++telemetryCasterRejects;return storm_render::result::notAvailable;}}
// Outdoor location meshes are immutable legacy FVF buffers. Keep their authored
// bytes resident and evaluate the same ambient/sun response in Metal instead of
// expanding 112-byte CPU vertices (plus lighting fractions) every frame.
bool noLegacyPoints=true;if(!lightingScene.authoredCatalog())for(unsigned li=1;li<8;li++)noLegacyPoints&=!enabled[li]||lights[li].Type==storm_render::LightKind::Directional;
const bool rawLocation=prepassLit&&landShadow.locationActive&&landShadow.scope==1&&boundIndexed&&rawIndexed&&vb&&ib&&!vb->locked&&!ib->locked&&!dynamicSource&&!generatedCoordinates&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip)&&(fvf&storm_render::vertexFormat::normal)&&!(fvf&storm_render::vertexFormat::specular)&&textureCoordinates<=4&&rawUV;const bool rawOutdoor=rawLocation&&!landShadow.indoor;const bool rawIndoor=rawLocation&&landShadow.indoor;
// Sea ship/deck FFP geometry has moving WORLD matrices. Baking its lighting on
// the CPU therefore misses every frame although the authored stream is static.
// Directional light is position-independent: Metal consumes the original FVF
// stream and WORLD remains a per-draw uniform, preserving ship motion.
const bool rawSeaLit=!landShadow.locationActive&&!dynamicDraw&&actualLighting&&boundIndexed&&rawIndexed&&vb&&ib&&!vb->locked&&!ib->locked&&!dynamicSource&&!generatedCoordinates&&special==ProgramKind::None&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip)&&(fvf&storm_render::vertexFormat::normal)&&textureCoordinates<=4&&rawUV;
// The ship deck and hull use the ordinary lit sea FFP path rather than a
// MODELR scope. They are the receivers for mast and character shadows, so keep
// this already-classified world geometry in the traversal registry. Custom sea
// shaders, water, particles, unlit UI and dynamic effects never satisfy
// rawSeaLit.
// Ship MODELR leaves alpha testing enabled across opaque deck/hull partitions,
// while their fixed-function alpha combiner is not always one of the narrow
// legacy patterns accepted by alphaContract. They still write depth without
// blending and carry texture alpha in the raw packet, so preserve their cutout
// in the shadow caster instead of dropping the whole ship from the registry.
const bool seaShadowDepthCoverage=rs[storm_render::RenderDepthWrite]&&
 (!effectiveAlphaTest||(landTexture&&(alphaContract||!rs[storm_render::RenderBlend])));
const bool rawSeaShadow=!riggingMaterialDraw&&rawSeaLit&&landShadow.enabled&&!landShadow.prepass.frame&&!landShadow.resolved&&target==back&&zbuffer==depth&&seaShadowDepthCoverage;
const bool seaGeometryCandidate=!riggingMaterialDraw&&!landShadow.locationActive&&!depthPass&&landShadow.enabled&&target==back&&zbuffer==depth&&
 (fvf&storm_render::vertexFormat::normal)&&((fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyz)&&
 (t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip||t==storm_render::PrimitiveTriangleFan);
if(seaGeometryCandidate){++seaGeometryCandidates;++seaCandidateScopes[std::min(landShadow.scope,2u)];if(rawSeaLit)++seaRawEligible;if(rawSeaShadow)++seaShadowEligible;
 if(!landShadow.collecting())++seaRejects[0];if(!rs[storm_render::RenderDepthTest]||!rs[storm_render::RenderDepthWrite])++seaRejects[1];if(!seaShadowDepthCoverage)++seaRejects[2];
 if(!boundIndexed||!rawIndexed||!vb||!ib||vb->locked||ib->locked||base<0)++seaRejects[3];if(dynamicSource)++seaRejects[4];if(generatedCoordinates)++seaRejects[5];if(special!=ProgramKind::None)++seaRejects[6];if(textureCoordinates>4||!rawUV)++seaRejects[7];}
const size_t rawIndexWidth=fmt==storm_render::IndexFormat::UInt32?4u:2u;const uintptr_t rawIndexBegin=reinterpret_cast<uintptr_t>(indices),rawIndexStorageBegin=ib?reinterpret_cast<uintptr_t>(ib->bytes.data()):0;const bool rawIndexRange=indices&&ib&&rawIndexBegin>=rawIndexStorageBegin&&rawIndexBegin-rawIndexStorageBegin<=ib->bytes.size()&&uint64_t(inputCount)*rawIndexWidth<=ib->bytes.size()-(rawIndexBegin-rawIndexStorageBegin);
storm::metal::sail::DrawContract sailDraw{};sailDraw.fvf=fvf;sailDraw.stride=st;sailDraw.textureCoordinates=textureCoordinates;sailDraw.boundIndexed=boundIndexed;sailDraw.hasVertexBuffer=vb!=nullptr;sailDraw.hasIndexBuffer=ib!=nullptr;sailDraw.hasIndexData=indices!=nullptr;sailDraw.indexRangeValid=rawIndexRange;sailDraw.vertexLocked=vb&&vb->locked;sailDraw.indexLocked=ib&&ib->locked;sailDraw.dynamicSource=dynamicSource;sailDraw.generatedCoordinates=generatedCoordinates;sailDraw.fixedFunctionProgram=special==ProgramKind::None;sailDraw.nonnegativeBase=base>=0;sailDraw.trianglePrimitive=t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip;sailDraw.rawUv=rawUV;
const bool rawDynamicSail=rawIndexed&&storm::metal::sail::eligible(sailDraw);
const bool rawWorld=traversalCapture&&boundIndexed&&vb&&ib&&!vb->locked&&!ib->locked&&!dynamicSource&&!generatedCoordinates&&special==ProgramKind::None&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip)&&((fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyz)&&(fvf&storm_render::vertexFormat::normal)&&textureCoordinates<=4&&rawUV;
const bool rawSkinned=gpuSkinned&&boundIndexed&&ib&&!ib->locked&&!generatedCoordinates&&special==ProgramKind::None&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip);
const bool rawWdmModel=worldMapModelRole&&boundIndexed&&rawIndexed&&vb&&ib&&!vb->locked&&!ib->locked&&!dynamicSource&&!generatedCoordinates&&special==ProgramKind::None&&base>=0&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip)&&(fvf&storm_render::vertexFormat::normal)&&textureCoordinates<=4&&rawUV;
if(rawOutdoor||rawIndoor||rawSeaLit||rawDynamicSail||rawWorld||rawSkinned||rawWdmModel){
 if(rawOutdoor||rawIndoor)++rawLocationDraws;
 if(rawSkinned)++rawSkinnedDraws;
 if(rawDynamicSail&&profile.enabled){++profile.rawSailDraws;profile.rawSailVertices+=num;}
 if(rawWorld||rawWdmModel){++rawWorldDraws;if(profile.enabled){++profile.rawWorldDraws;profile.rawWorldVertices+=num;}}
 if(profile.enabled){++profile.rawOutdoorDraws;profile.rawOutdoorVertices+=num;}
 // Location point cubes may consume last frame's registry before scene draws.
 // Sea traversal prunes unseen packets before cube encoding, so only that
 // domain may use frame-arena geometry; location keeps immutable residency.
 const bool unlitRawModel=(rawSkinned||rawWdmModel)&&!rs[storm_render::RenderLighting];
 Uniform u{};simd_float4x4 rawProjection=physicalProjection();u.depthMode.x=reverseSceneDepth();u.m=simd_mul(rawProjection,simd_mul(viewMatrix,worldMatrix));
 uint32_t colorOffset=rawSkinned?32:24,specularOffset=colorOffset+((fvf&storm_render::vertexFormat::diffuse)?4:0),uvOffset=rawSkinned?36:specularOffset+((fvf&storm_render::vertexFormat::specular)?4:0);
 const bool outdoorLighting=landShadow.locationActive&&!landShadow.indoor;
 const bool authoredOutdoorAlbedo=rawSkinned&&outdoorLighting&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor&&materialAmbient.x==0.f&&materialAmbient.y==0.f&&materialAmbient.z==0.f;
 RawLandUniform raw{};raw.m=u.m;raw.world=worldMatrix;raw.materialDiffuse=materialDiffuse;raw.materialAmbient=rawOutdoor?materialDiffuse:materialAmbient;raw.materialSkyAmbient=raw.materialAmbient;raw.materialEmissive=materialEmissive;raw.materialSpecular=materialSpecular;raw.materialPower=material.Power;raw.sunCutoffZ=sunCutoffZ;raw.sceneAmbient=sceneAmbient;std::copy(skyLight.begin(),skyLight.end(),raw.skyLight);raw.cameraPosition=cameraWorld;raw.cameraPosition.w=0.f;raw.cameraPosition.xyz=rs[storm_render::RenderLocalViewer]?cameraWorld.xyz:infiniteViewer;raw.specularEnable=rs[storm_render::RenderSpecular]!=false;raw.localViewer=rs[storm_render::RenderLocalViewer]!=false;raw.stride=st;raw.normalOffset=12;raw.colorOffset=colorOffset;raw.specularOffset=specularOffset;raw.uvOffset=uvOffset;raw.uvCount=textureCoordinates;raw.hasColor=(fvf&storm_render::vertexFormat::diffuse)!=0;raw.hasSpecular=(fvf&storm_render::vertexFormat::specular)!=0;raw.unlit=unlitRawModel;raw.diffuseFromColor=raw.unlit||(raw.hasColor&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor);raw.ambientFromColor=authoredOutdoorAlbedo||(raw.hasColor&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderAmbientMaterialSource]==storm_render::MaterialSourceDiffuseColor);raw.specularFromColor=raw.hasSpecular&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderSpecularMaterialSource]==storm_render::MaterialSourceSpecularColor;raw.outdoorResponse=modernLighting&&(rawOutdoor||(rawSkinned&&outdoorLighting&&!authoredOutdoorAlbedo));raw.authoredAlpha=rawOutdoor?(preserveAuthoredStatic?3u:1u):0u;raw.worldMapLighting=rawWdmModel;
 if(dynamicNoCol&&(rawOutdoor||rawIndoor)){
  if(rawOutdoor){
   raw.materialDiffuse=simd_make_float4(.92f,.92f,.92f,materialDiffuse.w);
   raw.materialAmbient=simd_make_float4(.62f,.62f,.62f,1.f);
   raw.materialSkyAmbient=raw.materialAmbient;
   raw.diffuseFromColor=0;raw.ambientFromColor=0;
   raw.outdoorResponse=modernLighting?1u:0u;
   raw.authoredAlpha=1u;
  }else{
   const float indoorDiff=landShadow.roomClass==1u?.88f:(landShadow.roomClass==3u?.78f:.78f);
   const float indoorAmb=landShadow.roomClass==1u?.54f:(landShadow.roomClass==3u?.72f:.70f);
   raw.materialDiffuse=simd_make_float4(indoorDiff,indoorDiff,indoorDiff,materialDiffuse.w);
   raw.materialAmbient=simd_make_float4(indoorAmb,indoorAmb,indoorAmb,1.f);
   raw.materialSkyAmbient=raw.materialAmbient;
   raw.diffuseFromColor=0;raw.ambientFromColor=0;
   raw.authoredAlpha=5u;
  }
 }
 const bool seaOutdoor=!landShadow.locationActive&&!interfaceBackSceneActive&&!hudSceneSnapshotReady&&
                       !worldMapModelRole&&!offscreenPointCasterDepth&&!unlitRawModel&&
                       modernLighting&&outdoorSkyLightingReady()&&
                       (rawSeaLit||rawWorld||rawSkinned||rawDynamicSail);
 if(seaOutdoor){
  const simd_float4 seaSkyTint=rawDynamicSail?simd_make_float4(.72f,.74f,.78f,1.f):simd_make_float4(.46f,.48f,.52f,1.f);
  raw.materialAmbient=raw.diffuseFromColor?seaSkyTint:(materialDiffuse*seaSkyTint);
  raw.materialSkyAmbient=seaSkyTint;
  raw.ambientFromColor=0;
  raw.outdoorResponse=1u;
  raw.cameraPosition.w=landShadow.worldOrigin.y;
  raw.authoredAlpha|=24u;
 }
 applyActorAlbedo(raw,authoredOutdoorAlbedo);
 for(unsigned li=0;li<8;li++)if(enabled[li]&&((rawSeaLit||rawDynamicSail||rawWorld||rawSkinned||rawWdmModel||rawOutdoor||rawIndoor)||li==0)){auto&light=lights[li];if(prepassLit&&li>0&&light.Type!=storm_render::LightKind::Directional&&lightingScene.authoredCatalog())continue;if(prepassLit&&li==0&&light.Type==storm_render::LightKind::Directional&&(landShadow.indoor||!landShadow.locationActive)&&!landShadow.prepass.sunValid)continue;raw.lightMask|=1u<<li;const bool catalogPoint=modernLit&&lightingScene.authoredCatalog()&&light.Type==storm_render::LightKind::Point;raw.lightDiffuse[li]=catalogPoint?simd_make_float4(0):lightDiffuse[li];raw.lightAmbient[li]=catalogPoint?simd_make_float4(0):lightAmbient[li];raw.lightSpecular[li]=catalogPoint?simd_make_float4(0):lightSpecular[li];if(light.Type==storm_render::LightKind::Directional){raw.directionalMask|=1u<<li;raw.lightDirection[li]={light.Direction.x,light.Direction.y,light.Direction.z,0};}else{raw.lightPositionRange[li]={light.Position.x,light.Position.y,light.Position.z,light.Range};raw.lightAttenuation[li]={light.Attenuation0,light.Attenuation1,light.Attenuation2,0};if(light.Type==storm_render::LightKind::Spot){raw.spotMask|=1u<<li;raw.lightDirection[li]={light.Direction.x,light.Direction.y,light.Direction.z,0};raw.lightSpot[li]={light.Theta,light.Phi,light.Falloff,0};}}}
if(priorSeaSun&&!(raw.lightMask&1u)){const auto sun=landShadow.traversalSunSnapshot();raw.lightMask|=1u;raw.directionalMask|=1u;raw.lightDiffuse[0]=sun.diffuse*solarGain;raw.lightAmbient[0]=sun.ambient;raw.lightDirection[0]=simd_make_float4(sun.direction,0.f);}
 // The native deforming ShipSail stream draws both intact and perforated
 // canvas. Its mesh/material role is separate from normal-bearing ropes,
 // timber, islands, and map miniatures. Mask passes keep their old input.
 if(rawDynamicSail&&modernLit&&rs[storm_render::RenderLighting]&&!landShadow.locationActive&&
    !worldMapModelRole&&!offscreenPointCasterDepth&&target==back&&zbuffer==depth){
  static const bool enabled=[](){const char*mode=std::getenv("STORM_METAL_SAIL_TRANSMISSION");return !mode||std::strcmp(mode,"0")!=0;}();
  if(enabled){
   raw.sailEye=simd_make_float4(cameraWorld.xyz,.26f);
   // ShipSail authors distinct ambient and directional coefficients.
   // The generic sea tint would apply the weak direct response to both.
   if(seaOutdoor){raw.materialSkyAmbient=materialAmbient;raw.authoredAlpha&=~8u;}
  }
 }
 if((rainBody.x>0.f||rainBody.y>0.f)&&(rawSkinned||(rawSkinnedLayout&&dynamicSource))) {
  raw.bodyRain=rainBody;raw.sailEye=simd_make_float4(cameraWorld.xyz,0.f);
 }
 const bool captureRawShadow=!riggingMaterialDraw&&rs[storm_render::RenderDepthWrite]&&((offscreenPointCasterDepth&&landShadow.locationActive)||rawSeaShadow||(traversalCapture&&(rawWorld||rawDynamicSail||rawSkinned))||(landShadow.locationActive&&prepassLit&&(rawOutdoor||rawIndoor||rawSkinned)));
 // The shared view gate also consumes the bounds of non-casting rigging.
 raw.worldMapLighting=rawWdmModel?worldMapModelRole:0u;
 const bool needRawBounds=boundIndexed;
 // Larger receiver bounds may admit harmless out-of-range lamps, but must not
 // fill the 64 slots ahead of a lamp selected by the exact posed bound.
 bool allowConservativeBounds=rawSkinned&&conservativeAnimatedBoundsEnabled;
 if(allowConservativeBounds&&lightingScene.authoredCatalog()){
  unsigned potentialLights=lightingScene.authoredCount();
  for(unsigned li=1;li<8;++li)if(enabled[li]&&lights[li].Type==storm_render::LightKind::Point&&!landShadow.prepass.lightIds[li])++potentialLights;
  allowConservativeBounds=potentialLights<=64;
 }
 simd_float3 rawMin={INFINITY,INFINITY,INFINITY},rawMax={-INFINITY,-INFINITY,-INFINITY};
 bool rawBoundsFinite=true;
 if(needRawBounds){
  const double boundsBegin=profile.enabled?FrameProfile::now():0;
  // The immutable animated facade has no CPU vertex payload. Its bounds must
  // use the GPU source and current palette, just like the vertex shader.
  // A pose hash supplies its content revision so repeated spans reuse bounds.
  const bool cacheBounds=backendOptimizationEnabled&&(!dynamicSource||rawSkinned)&&
      !vb->locked&&!ib->locked&&vb->cacheIdentity&&ib->cacheIdentity&&rawIndexRange;
  storm_metal::backend_optimization::BoundsKey boundsKey{};
  if(cacheBounds)boundsKey={
      vb->cacheIdentity,rawSkinned?currentSkinningPoseHash():vb->cacheRevision,ib->cacheIdentity,ib->cacheRevision,
      uint64_t(data-vb->bytes.data()),uint64_t(static_cast<const uint8_t*>(indices)-ib->bytes.data()),
      uint64_t(drawCount),uint64_t(st),uint64_t(int64_t(base)),uint64_t(rawIndexWidth),uint64_t(fvf)};
  const auto* cachedBounds=cacheBounds?rawBoundsCache.find(boundsKey):nullptr;
  if(cachedBounds&&(!cachedBounds->conservative||allowConservativeBounds)){
   rawMin=cachedBounds->minimum;rawMax=cachedBounds->maximum;rawBoundsFinite=cachedBounds->finite;
   if(profile.enabled){++backendOptimizationStats.boundsHits;backendOptimizationStats.indicesAvoided+=drawCount;}
  }else{
   const auto* boundVertices=rawSkinned?static_cast<const uint8_t*>(vb->gpuSkinningBuffer.contents)+offset:data;
   const auto* boundPalette=rawSkinned?reinterpret_cast<const simd_float4x4*>(static_cast<const uint8_t*>(skinningPalette.contents)+skinningPaletteOffset):nullptr;
   // The validated immutable index topology is independent of animation pose.
   // SIMD min/max ignore repeated values (including nonfinite/zero values).
   const std::vector<uint32_t>* uniqueIndices=nullptr;
   if(cacheBounds&&rawSkinned&&indexed&&validatedKey){
    uniqueIndices=indexedSpanCache.unique(*validatedKey,
        [&](uint64_t i){return readIndex(indices,fmt==storm_render::IndexFormat::UInt32,i);});
   }
   bool conservativeBounds=false;
   if(allowConservativeBounds&&uniqueIndices){
    const auto* boxes=indexedSpanCache.animatedBoxes(*validatedKey,offset,st,skinningBoneCount,
        [&](uint32_t vertex){storm::metal::skinning::AnimatedVertex animated;std::memcpy(&animated,boundVertices+size_t(int64_t(vertex)+base)*st,sizeof(animated));return animated;});
    storm_metal::animated_bounds::Bounds posed;
    if(boxes&&storm_metal::animated_bounds::pose(*boxes,reinterpret_cast<const float*>(boundPalette),skinningBoneCount,posed)){
     rawMin=simd_make_float3(posed.minimum[0],posed.minimum[1],posed.minimum[2]);rawMax=simd_make_float3(posed.maximum[0],posed.maximum[1],posed.maximum[2]);conservativeBounds=true;
    }
   }
   const uint32_t boundsCount=uniqueIndices?uint32_t(uniqueIndices->size()):drawCount;
   const bool reusePosedBounds=!uniqueIndices&&cacheBounds&&rawSkinned&&indexed&&preparePosedBounds(*indexed,drawCount);
   for(uint32_t i=0;i<(conservativeBounds?0:boundsCount);i++){
    uint32_t vertex=uniqueIndices?(*uniqueIndices)[i]:readIndex(indices,fmt==storm_render::IndexFormat::UInt32,i);auto*p=boundVertices+size_t(int64_t(vertex)+base)*st;simd_float3 position;
    if(reusePosedBounds){
     const uint32_t slot=vertex-indexed->first;
     if(!posedBoundsReady[slot]){storm::metal::skinning::AnimatedVertex animated;std::memcpy(&animated,p,sizeof(animated));posedBoundsPositions[slot]=skinningBoundsPosition(animated,boundPalette);posedBoundsReady[slot]=1;}
     position=posedBoundsPositions[slot];
    }else if(rawSkinned){storm::metal::skinning::AnimatedVertex animated;std::memcpy(&animated,p,sizeof(animated));position=skinningBoundsPosition(animated,boundPalette);}
    else std::memcpy(&position,p,12);
    rawBoundsFinite&=std::isfinite(position.x)&&std::isfinite(position.y)&&std::isfinite(position.z);
    rawMin=simd_min(rawMin,position);rawMax=simd_max(rawMax,position);
   }
   if(cacheBounds)rawBoundsCache.insert(boundsKey,RawDrawBounds{rawMin,rawMax,conservativeBounds,rawBoundsFinite});
   if(profile.enabled){const auto scanned=conservativeBounds?0:boundsCount;backendOptimizationStats.indicesScanned+=scanned;backendOptimizationStats.indicesAvoided+=drawCount-scanned;if(cacheBounds)++backendOptimizationStats.boundsMisses;else ++backendOptimizationStats.boundsBypassed;}
  }
  if(profile.enabled)backendOptimizationStats.boundsMilliseconds+=FrameProfile::now()-boundsBegin;
 }else if(profile.enabled){++backendOptimizationStats.boundsSkipped;backendOptimizationStats.indicesAvoided+=drawCount;}
 const bool rawVisible=!offscreenPointCasterDepth&&(!rawBoundsFinite||!storm_metal::outsideDrawView(rawMin,rawMax,u.m));
 if(!rawVisible&&!captureRawShadow)return storm_render::result::ok;
 const bool allowTransient=!(landShadow.locationActive&&captureRawShadow);
 const bool transientSail=allowTransient&&((rawDynamicSail&&!landShadow.locationActive)||(!rawSkinned&&isChurnTransient(vb)));
 const auto sailUpload=transientSail?dynamicBuffer(vb):DynamicRawBuffer{};
 const bool transientIndices=allowTransient&&((rawDynamicSail&&!landShadow.locationActive)||isChurnTransient(ib));
 const auto sailIndexUpload=transientIndices?dynamicBuffer(ib):DynamicRawBuffer{};
 auto rawVertices=rawSkinned?vb->gpuSkinningBuffer:(transientSail?sailUpload.slice.buffer:residentBuffer(vb->bytes,vb->cacheIdentity,vb->cacheRevision));
 auto rawIndices=transientIndices?sailIndexUpload.slice.buffer:residentBuffer(ib->bytes,ib->cacheIdentity,ib->cacheRevision);if(!rawVertices||!rawIndices)return storm_render::result::outOfMemory;
 if(rawVisible){const bool chartLand=rawWdmModel&&worldMapModelRole==2u;auto stateResult=applyState((rawSkinned?0x1900ull:0x1800ull)|(unlitRawModel?1ull:0ull)|(chartLand?2ull:0ull),library,rawSkinned?@"vs_skinned":@"vs_landraw",chartLand?@"fs_chart":unlitRawModel?@"fs":@"fs_landlit");if(storm_render::failed(stateResult))return stateResult;++telemetryReceiverDraws;}
 u=prepareFixedFunction(rawVisible);
 const bool litWorld=rawVisible&&modernLit&&worldColorTarget()&&!rawWdmModel&&!interfaceBackSceneActive&&!preserveAuthoredStatic;
 if(litWorld)setWorldHDR(u);
 const bool shoreSurface=landTexture&&landShadow.locationActive&&!landShadow.indoor&&landShadow.scope==1&&!rs[storm_render::RenderBlend];
 const float relief=!landTexture?0.f:landTexture->reliefHeight>0.f?landTexture->reliefHeight:shoreSurface?storm_metal::kShoreReliefPerTileMetre:0.f;
 if(litWorld&&relief!=0.f&&(rawOutdoor||rawSeaLit||rawWorld)&&
    !u.baseCoverage&&!landTexture->islandFoliage&&(raw.directionalMask&1u)&&!landTexture->coverageMask()){
  auto sun=-raw.lightDirection[0].xyz;
  if(simd_length_squared(sun)>1.e-8f)u.terrainSun=simd_make_float4(simd_normalize(sun),relief);
 }
 auto lighting=landShadow.sampling(worldMatrix);lighting.flags.z=preserveAuthoredStatic?2u:0u;
 uint64_t lampIds[64];
 if(!offscreenPointCasterDepth)populateReceiverLamps(lighting,worldMatrix,rawMin,rawMax,lightDiffuse,false,lampIds);
 NSUInteger rawVertexOffset=offset,rawIndexOffset=NSUInteger(static_cast<const uint8_t*>(indices)-ib->bytes.data());int32_t rawBaseVertex=base;
 if(rawDynamicSail){storm::metal::sail::IndexedBinding binding{};if(!storm::metal::sail::indexedBinding(offset,st,base,rawIndexed->first,rawIndexed->vertices(),vb->bytes.size(),rawIndexOffset/rawIndexWidth,rawIndexWidth,drawCount,ib->bytes.size(),binding))return storm_render::result::invalidCall;rawVertexOffset=NSUInteger(binding.vertexBufferOffset);rawIndexOffset=NSUInteger(binding.indexBufferOffset);rawBaseVertex=binding.metalBaseVertex;raw.normalOffset=storm::metal::sail::kNormalOffset;raw.uvOffset=storm::metal::sail::kUv0Offset;}
 const NSUInteger logicalRawVertexOffset=rawVertexOffset;
 const NSUInteger logicalRawIndexOffset=rawIndexOffset;
 if(transientSail)rawVertexOffset+=sailUpload.slice.offset;
 if(transientIndices)rawIndexOffset+=sailIndexUpload.slice.offset;
 if(rawVisible){bindVertexBuffer0(rawVertices,rawVertexOffset);bindFixedFunction(u,rawDynamicSail);[encoder setVertexBytes:&raw length:sizeof(raw) atIndex:3];if(rawSkinned){SkinUniform skin{skinningBoneCount,uint32_t(!rs[storm_render::RenderLighting])};[encoder setVertexBuffer:skinningPalette offset:skinningPaletteOffset atIndex:4];[encoder setVertexBytes:&skin length:sizeof(skin) atIndex:5];}bindLandSampling(lighting,rawSkinned?6:4);bindShadowTexture(landShadow.map,16);bindShadowTexture(landShadow.farMap,17);for(unsigned slot=0;slot<8;slot++)bindShadowTexture(landShadow.prepass.points[slot].map,18+slot);
 }
 MTLPrimitiveType rawType=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:MTLPrimitiveTypeTriangle;MTLIndexType rawIndexType=fmt==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16;if(rawVisible)[encoder drawIndexedPrimitives:rawType indexCount:drawCount indexType:rawIndexType indexBuffer:rawIndices indexBufferOffset:rawIndexOffset instanceCount:1 baseVertex:rawBaseVertex baseInstance:0];
 if(captureRawShadow){
  ++seaRawPackets;
  LandShadow::Packet packet{};packet.vertices=rawVertices;packet.indices=rawIndices;packet.vertexOffset=rawVertexOffset;packet.indexOffset=rawIndexOffset;packet.count=drawCount;packet.primitive=rawType;packet.cull=rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack;packet.world=worldMatrix;packet.mvp=u.m;packet.viewport=rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ});packet.alphaTexture=landTexture?landTexture->gpu():nil;packet.sampler=samplerFor(0);packet.alphaRef=effectiveAlphaRef/255.f;packet.alphaTest=effectiveAlphaTest;packet.alphaFunc=effectiveAlphaFunc;packet.modulation=ts[0][storm_render::StageColorOp]==storm_render::TextureOpModulate2X?2.f:1.f;packet.fogColor=u.fogColor;packet.fogParams=u.fogParams;packet.airEye=u.airEye;packet.reverseZ=u.depthMode.x!=0;packet.raw=true;packet.indexType=rawIndexType;packet.baseVertex=rawBaseVertex;packet.authoredWorld=authoredWorld;packet.authoredWorldValid=authoredWorldValid;packet.registryLocalBounds={rawMin,rawMax};
  uint64_t geometry[]={uint64_t(logicalRawVertexOffset),uint64_t(logicalRawIndexOffset),uint64_t(drawCount),uint64_t(raw.stride),uint64_t(fvf),uint64_t(rawBaseVertex),uint64_t(fmt)};uint64_t materialState[]={landTexture?landTexture->cacheIdentity:0,landTexture?landTexture->cacheRevision:0,uint64_t(effectiveAlphaTest),uint64_t(effectiveAlphaRef),uint64_t(effectiveAlphaFunc),uint64_t(rs[storm_render::RenderCullMode])};packet.registryKey={vb->cacheIdentity,transientSail?sailUpload.uploadIdentity:vb->cacheRevision,ib->cacheIdentity,transientIndices?sailIndexUpload.uploadIdentity:ib->cacheRevision,hashBytes(geometry,sizeof(geometry)),0,hashBytes(materialState,sizeof(materialState)),0};packet.registryStride=raw.stride;packet.registryUvOffset=raw.uvOffset;packet.registryColorOffset=raw.colorOffset;packet.registryBounds.minimum={INFINITY,INFINITY,INFINITY};packet.registryBounds.maximum={-INFINITY,-INFINITY,-INFINITY};for(unsigned corner=0;corner<8;corner++){simd_float3 p={corner&1?rawMax.x:rawMin.x,corner&2?rawMax.y:rawMin.y,corner&4?rawMax.z:rawMin.z};auto w=simd_mul(worldMatrix,simd_make_float4(p,1)).xyz;packet.registryBounds.minimum=simd_min(packet.registryBounds.minimum,w);packet.registryBounds.maximum=simd_max(packet.registryBounds.maximum,w);}
  const bool useColorAlpha=!strictIslandCoverage&&raw.hasColor&&(!rs[storm_render::RenderLighting]||(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor));packet.registryUseColorAlpha=useColorAlpha;packet.skinPalette=rawSkinned?skinningPalette:nil;packet.skinPaletteOffset=rawSkinned?skinningPaletteOffset:0;packet.boneCount=rawSkinned?skinningBoneCount:0;if(rawSkinned&&skinningPalette&&skinningBoneCount)packet.registryKey.poseState=currentSkinningPoseHash();packet.rawCaster={raw.stride,raw.colorOffset,raw.uvOffset,raw.hasColor,uint32_t(useColorAlpha),uint32_t(raw.uvCount!=0),strictIslandCoverage?1.f:materialDiffuse.w};
  auto&receiver=packet.rawReceiver;receiver.world=worldMatrix;receiver.materialDiffuse=raw.materialDiffuse;receiver.materialAmbient=raw.materialAmbient;receiver.materialEmissive=raw.materialEmissive;receiver.sceneAmbient=raw.sceneAmbient;std::copy(std::begin(raw.skyLight),std::end(raw.skyLight),receiver.skyLight);receiver.stride=raw.stride;receiver.normalOffset=raw.normalOffset;receiver.colorOffset=raw.colorOffset;receiver.hasColor=raw.hasColor;receiver.lightMask=raw.lightMask;receiver.directionalMask=raw.directionalMask;receiver.spotMask=raw.spotMask;receiver.diffuseFromColor=raw.diffuseFromColor;receiver.ambientFromColor=raw.ambientFromColor;receiver.receiverEnabled=!raw.unlit;for(unsigned li=0;li<8;li++){receiver.lightDiffuse[li]=enabled[li]?lightDiffuse[li]:simd_make_float4(0);receiver.lightAmbient[li]=enabled[li]?lightAmbient[li]:simd_make_float4(0);receiver.lightDirection[li]=raw.lightDirection[li];receiver.lightPositionRange[li]=raw.lightPositionRange[li];receiver.lightAttenuation[li]=raw.lightAttenuation[li];receiver.lightIds[li]=landShadow.prepass.lightIds[li];}
  packet.receiverVisible=rawVisible;
  if(rawVisible&&modernLit&&!landShadow.locationActive&&lightingScene.authoredCatalog()&&!landShadow.overBudget){
   // Color uses the bounded per-fragment catalog instead of legacy point slots.
   // Keep directional and spot terms; never apply point energy twice.
   receiver.lightMask&=receiver.directionalMask|receiver.spotMask;
   packet.lampFirst=unsigned(landShadow.traversalLamps.size());
   packet.lampCount=lighting.flags.w;
   for(unsigned n=0;n<packet.lampCount;n++)
    landShadow.traversalLamps.push_back({lampIds[n],lighting.lamps[n]});
  }
  if(offscreenPointCasterDepth&&landShadow.locationActive)landShadow.registerPacket(packet);
  else landShadow.append(packet,num);
 }
 return storm_render::result::ok;
}
if(offscreenPointCasterDepth)return storm_render::result::ok;
const bool legacy3D=special==ProgramKind::None&&!depthPass&&actualLighting&&(fvf&storm_render::vertexFormat::normal)&&((fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyz)&&(t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip||t==storm_render::PrimitiveTriangleFan);
if(legacy3D){
 const uintptr_t rawFbDataBegin=reinterpret_cast<uintptr_t>(data);
 const uintptr_t rawFbStorageBegin=vb?reinterpret_cast<uintptr_t>(vb->bytes.data()):0;
 const bool rawFbBoundVertices=vb&&!vb->locked&&rawFbDataBegin>=rawFbStorageBegin&&
  rawFbDataBegin-rawFbStorageBegin<=vb->bytes.size();
 const size_t rawFbVertexOffset=rawFbBoundVertices?size_t(rawFbDataBegin-rawFbStorageBegin):0;
 const bool rawFbIndexed=boundIndexed&&rawIndexed&&ib&&!ib->locked&&indices&&rawIndexRange;
 const int64_t rawFbFirstPhysical=rawFbIndexed?int64_t(rawIndexed->first)+base:0;
 const int64_t rawFbLastPhysical=rawFbIndexed?int64_t(rawIndexed->last)+base:int64_t(inputCount)-1;
 const bool rawFbVertexRange=rawFbBoundVertices&&rawFbFirstPhysical>=0&&
  rawFbLastPhysical>=rawFbFirstPhysical&&uint64_t(rawFbLastPhysical+1)*st<=
  vb->bytes.size()-rawFbVertexOffset;
 const bool rawFallbackLit=rawFbVertexRange&&(!boundIndexed||rawFbIndexed)&&
  !generatedCoordinates&&textureCoordinates<=4&&rawUV&&
  (t==storm_render::PrimitiveTriangleList||t==storm_render::PrimitiveTriangleStrip||t==storm_render::PrimitiveTriangleFan);
 if(rawFallbackLit){
  const size_t rawFbVertexBytes=size_t(rawFbLastPhysical-rawFbFirstPhysical+1)*st;
  auto rawFbVertices=submissionBuffer(data+size_t(rawFbFirstPhysical)*st,rawFbVertexBytes);
  auto rawFbIndices=rawFbIndexed&&t!=storm_render::PrimitiveTriangleFan?
   submissionBuffer(indices,size_t(inputCount)*rawIndexWidth):SubmissionSlice{};
  if(!rawFbVertices.buffer||(rawFbIndexed&&t!=storm_render::PrimitiveTriangleFan&&!rawFbIndices.buffer))return storm_render::result::outOfMemory;
  auto stateResultFb=applyState(0x1800ull,library,@"vs_landraw",@"fs_landlit");
  if(storm_render::succeeded(stateResultFb)){
   ++telemetryReceiverDraws;Uniform ufb=prepareFixedFunction();
   const bool outdoorLightingFb=landShadow.locationActive&&!landShadow.indoor;
   const bool authoredOutdoorAlbedoFb=outdoorLightingFb&&landShadow.scope==2&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse)&&materialAmbient.x==0.f&&materialAmbient.y==0.f&&materialAmbient.z==0.f;
   uint32_t colorOffsetFb=24,specularOffsetFb=colorOffsetFb+((fvf&storm_render::vertexFormat::diffuse)?4:0),uvOffsetFb=specularOffsetFb+((fvf&storm_render::vertexFormat::specular)?4:0);
   RawLandUniform rawfb{};rawfb.m=ufb.m;rawfb.world=worldMatrix;rawfb.materialDiffuse=materialDiffuse;rawfb.materialAmbient=materialAmbient;rawfb.materialSkyAmbient=rawfb.materialAmbient;rawfb.materialEmissive=materialEmissive;rawfb.materialSpecular=materialSpecular;rawfb.materialPower=material.Power;rawfb.sunCutoffZ=sunCutoffZ;rawfb.sceneAmbient=sceneAmbient;std::copy(skyLight.begin(),skyLight.end(),rawfb.skyLight);rawfb.cameraPosition=cameraWorld;rawfb.cameraPosition.w=0.f;rawfb.cameraPosition.xyz=rs[storm_render::RenderLocalViewer]?cameraWorld.xyz:infiniteViewer;rawfb.specularEnable=rs[storm_render::RenderSpecular]!=false;rawfb.localViewer=rs[storm_render::RenderLocalViewer]!=false;rawfb.stride=st;rawfb.normalOffset=12;rawfb.colorOffset=colorOffsetFb;rawfb.specularOffset=specularOffsetFb;rawfb.uvOffset=uvOffsetFb;rawfb.uvCount=textureCoordinates;rawfb.hasColor=(fvf&storm_render::vertexFormat::diffuse)!=0;rawfb.hasSpecular=(fvf&storm_render::vertexFormat::specular)!=0;rawfb.unlit=0;rawfb.diffuseFromColor=rawfb.hasColor&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor;rawfb.ambientFromColor=rawfb.hasColor&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderAmbientMaterialSource]==storm_render::MaterialSourceDiffuseColor;rawfb.specularFromColor=rawfb.hasSpecular&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderSpecularMaterialSource]==storm_render::MaterialSourceSpecularColor;rawfb.outdoorResponse=modernLighting&&outdoorLightingFb&&!authoredOutdoorAlbedoFb;rawfb.authoredAlpha=0;rawfb.worldMapLighting=0;
   applyActorAlbedo(rawfb,authoredOutdoorAlbedoFb);
   setWorldHDR(ufb);
   if((rainBody.x>0.f||rainBody.y>0.f)&&rawSkinnedLayout&&dynamicSource) {
    rawfb.bodyRain=rainBody;rawfb.sailEye=simd_make_float4(cameraWorld.xyz,0.f);
   }
   if(outdoorLightingFb && !rawfb.unlit && !rawfb.diffuseFromColor) {
       // Just like the software loop, simulate the ambient modification logic.
       rawfb.materialAmbient = simd_max(rawfb.materialAmbient, rawfb.materialDiffuse*.38f);
   }
   for(unsigned li=0;li<8;li++)if(enabled[li]){auto&lght=lights[li];if(prepassLit&&li>0&&lght.Type!=storm_render::LightKind::Directional&&lightingScene.authoredCatalog())continue;if(prepassLit&&li==0&&lght.Type==storm_render::LightKind::Directional&&(landShadow.indoor||!landShadow.locationActive)&&!landShadow.prepass.sunValid)continue;rawfb.lightMask|=1u<<li;rawfb.lightDiffuse[li]=lightDiffuse[li];rawfb.lightAmbient[li]=lightAmbient[li];rawfb.lightSpecular[li]=lightSpecular[li];if(lght.Type==storm_render::LightKind::Directional){rawfb.directionalMask|=1u<<li;rawfb.lightDirection[li]={lght.Direction.x,lght.Direction.y,lght.Direction.z,0};}else{rawfb.lightPositionRange[li]={lght.Position.x,lght.Position.y,lght.Position.z,lght.Range};rawfb.lightAttenuation[li]={lght.Attenuation0,lght.Attenuation1,lght.Attenuation2,0};if(lght.Type==storm_render::LightKind::Spot){rawfb.spotMask|=1u<<li;rawfb.lightDirection[li]={lght.Direction.x,lght.Direction.y,lght.Direction.z,0};rawfb.lightSpot[li]={lght.Theta,lght.Phi,lght.Falloff,0};}}}
   auto lightingFb=landShadow.sampling(worldMatrix);
   if(prepassLit&&lightingScene.authoredCatalog()){
    // Local bounds are immutable across WORLD/camera changes. Reuse the same
    // source-revision cache as the resident raw path rather than rescanning
    // the harbor boat's indexed geometry every frame.
    const bool cacheBounds=backendOptimizationEnabled&&!dynamicSource&&vb->cacheIdentity&&
     (!rawFbIndexed||ib->cacheIdentity);
    const storm_metal::backend_optimization::BoundsKey boundsKey={
     vb->cacheIdentity,vb->cacheRevision,rawFbIndexed?ib->cacheIdentity:0,rawFbIndexed?ib->cacheRevision:0,
     rawFbVertexOffset,rawFbIndexed?uint64_t(static_cast<const uint8_t*>(indices)-ib->bytes.data()):0,
     inputCount,st,rawFbIndexed?uint64_t(int64_t(base)):0,rawFbIndexed?rawIndexWidth:0,fvf};
    RawDrawBounds bounds{{INFINITY,INFINITY,INFINITY},{-INFINITY,-INFINITY,-INFINITY}};
    if(const auto* cachedBounds=cacheBounds?rawBoundsCache.find(boundsKey):nullptr)bounds=*cachedBounds;
    else{
     for(uint32_t i=0;i<inputCount;i++){
      const int64_t vertex=rawFbIndexed?int64_t(readIndex(indices,fmt==storm_render::IndexFormat::UInt32,i))+base:i;
      simd_float3 position;std::memcpy(&position,data+size_t(vertex)*st,12);
      bounds.minimum=simd_min(bounds.minimum,position);bounds.maximum=simd_max(bounds.maximum,position);
      bounds.finite&=std::isfinite(position.x)&&std::isfinite(position.y)&&std::isfinite(position.z);
     }
     if(cacheBounds)rawBoundsCache.insert(boundsKey,bounds);
    }
    populateReceiverLamps(lightingFb,worldMatrix,bounds.minimum,bounds.maximum,lightDiffuse);
   }
   bindVertexBuffer0(rawFbVertices.buffer,rawFbVertices.offset);
   bindFixedFunction(ufb);
   [encoder setVertexBytes:&rawfb length:sizeof(rawfb) atIndex:3];
   bindLandSampling(lightingFb,4);
   bindShadowTexture(landShadow.map,16);
   bindShadowTexture(landShadow.farMap,17);
   for(unsigned slot=0;slot<8;slot++)bindShadowTexture(landShadow.prepass.points[slot].map,18+slot);
   auto*tex0=boundTextures[0].flat;bindMaterialTexture(tex0?tex0->gpu():nil,0);bindMaterialSampler(samplerFor(0),0);
   auto*tex1=boundTextures[1].flat;if(tex1)bindMaterialTexture(tex1->gpu(),1);
   if(t==storm_render::PrimitiveTriangleFan){
    const size_t fanIndexBytes=size_t(n)*3*sizeof(uint32_t);auto fanIndices=frameArena.allocate(metal,fanIndexBytes);if(!fanIndices.buffer)return n?storm_render::result::outOfMemory:storm_render::result::ok;
    auto*fanOut=static_cast<uint32_t*>(fanIndices.data);const bool wide=fmt==storm_render::IndexFormat::UInt32;const uint32_t anchor=rawFbIndexed?readIndex(indices,wide,0):0;
    for(uint32_t triangle=0;triangle<n;triangle++){fanOut[triangle*3]=anchor;fanOut[triangle*3+1]=rawFbIndexed?readIndex(indices,wide,triangle+1):triangle+1;fanOut[triangle*3+2]=rawFbIndexed?readIndex(indices,wide,triangle+2):triangle+2;}
    if(profile.enabled)profile.bytes+=fanIndexBytes;
    [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:NSUInteger(n)*3 indexType:MTLIndexTypeUInt32 indexBuffer:fanIndices.buffer indexBufferOffset:fanIndices.offset instanceCount:1 baseVertex:(rawFbIndexed?-int(rawIndexed->first):0) baseInstance:0];
   }else if(rawFbIndexed){
    const MTLPrimitiveType rawFbType=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:MTLPrimitiveTypeTriangle;
    [encoder drawIndexedPrimitives:rawFbType indexCount:inputCount indexType:fmt==storm_render::IndexFormat::UInt32?MTLIndexTypeUInt32:MTLIndexTypeUInt16 indexBuffer:rawFbIndices.buffer indexBufferOffset:rawFbIndices.offset instanceCount:1 baseVertex:-int(rawIndexed->first) baseInstance:0];
   }else{
    const MTLPrimitiveType rawFbType=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:MTLPrimitiveTypeTriangle;
    [encoder drawPrimitives:rawFbType vertexStart:0 vertexCount:inputCount];
   }
   if(traversalCapture)++seaFastReturns;
   return storm_render::result::ok;
  }
 }
 if(profile.enabled){++profile.legacy3DDraws;profile.legacy3DVertices+=num;}
 static bool logged=false;if(!logged){fprintf(stderr,"[StormMetal] legacy 3D conversion remains: location=%d indoor=%d role=%u FVF=%08x indexed=%d bound=%d dynamic=%d generated=%d special=%u\n",landShadow.locationActive,landShadow.indoor,landShadow.scope,fvf,rawIndexed!=nullptr,boundIndexed,dynamicSource,generatedCoordinates,unsigned(special));logged=true;}
 const char*required=getenv("STORM_METAL_REQUIRE_NATIVE_3D");if(required&&strcmp(required,"0")!=0)return storm_render::result::notAvailable;
}
if(skyFogActive&&modernLighting&&skyFogEnvironmentCurrent()&&authoredAir.tint[3]>0.f)return storm_render::result::ok;
const bool cacheable=!skyFogActive&&boundIndexed&&indexed&&vb&&ib&&!vb->locked&&!ib->locked&&!dynamicSource&&depthUsesVertexAlpha&&!generatedCoordinates&&special==ProgramKind::None&&(fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyz;
FFPFrameCache::Key cacheKey{};const FFPFrameCache::Value* cached=nullptr;
if(cacheable){cacheKey={vb->cacheIdentity,vb->cacheRevision,ib->cacheIdentity,ib->cacheRevision,offset,st,fvf,uint32_t(base),uint64_t(static_cast<const uint8_t*>(indices)-ib->bytes.data()),uint64_t(fmt),uint64_t(t),n,(uint64_t(indexed->first)<<32)|indexed->last,conversionSignature()};ffpCache.observe(vb->cacheIdentity,vb->cacheRevision,ib->cacheIdentity,ib->cacheRevision);cached=ffpCache.find(cacheKey);if(profile.enabled)profile.conversion(cacheKey,conversionParts,conversionKind,cached!=nullptr);}
else if(profile.enabled){const unsigned reason=!boundIndexed||!vb||!ib?0:!indexed?1:vb->locked||ib->locked?2:!depthUsesVertexAlpha?3:generatedCoordinates?4:special!=ProgramKind::None?5:(fvf&storm_render::vertexFormat::positionMask)!=storm_render::vertexFormat::xyz?6:7;++profile.conversionBypass[conversionKind][reason];}
if(conversionKind==0){++legacyUnlitCpuDraws;legacyUnlitCpuVertices+=num;if(profile.enabled){++profile.legacyUnlitCpuDraws;profile.legacyUnlitCpuVertices+=num;}}
FrameArena::Slice vertexSlice,indexSlice,directSlice;
simd_float3 localMin={INFINITY,INFINITY,INFINITY},localMax={-INFINITY,-INFINITY,-INFINITY};
if(cached){vertexSlice=cached->vertices;indexSlice=cached->indices;directSlice=cached->direct;localMin=simd_make_float3(cached->localMin[0],cached->localMin[1],cached->localMin[2]);localMax=simd_make_float3(cached->localMax[0],cached->localMax[1],cached->localMax[2]);if(profile.enabled){++profile.cacheHits;if(actualLighting)++profile.litCacheHits;if(dynamicDraw)++profile.dynamicCacheHits;profile.cacheSavedBytes+=vertexSlice.length+indexSlice.length+directSlice.length;}}
else {
for(uint32_t i=0;i<num;i++){uint32_t sourceIndex=fan?(i%3==0?0:i/3+(i%3)):i;uint32_t ix=indexed?indexed->first+i:indices?readIndex(indices,fmt==storm_render::IndexFormat::UInt32,sourceIndex):sourceIndex;const auto*p=data+size_t(int64_t(ix)+base)*st;float position[3];memcpy(position,p,sizeof(position));localMin=simd_min(localMin,simd_make_float3(position[0],position[1],position[2]));localMax=simd_max(localMax,simd_make_float3(position[0],position[1],position[2]));}
const size_t vertexBytes=size_t(num)*sizeof(Vertex),indexBytes=indexed?size_t(drawCount)*4:0,directBytes=dynamicDraw?size_t(num)*sizeof(LandShadow::DirectLighting):0,totalStaticBytes=vertexBytes+indexBytes+directBytes;bool persistent=cacheable&&ffpCache.admit(cacheKey)&&ffpCache.canInsert(totalStaticBytes);
if(persistent){const double allocationBegin=profile.enabled?FrameProfile::now():0;id<MTLBuffer> vertexBuffer=[metal newBufferWithLength:vertexBytes options:MTLResourceStorageModeShared];id<MTLBuffer> indexBuffer=indexed?[metal newBufferWithLength:indexBytes options:MTLResourceStorageModeShared]:nil;id<MTLBuffer> directBuffer=dynamicDraw?[metal newBufferWithLength:directBytes options:MTLResourceStorageModeShared]:nil;if(vertexBuffer&&(!indexed||indexBuffer)&&(!dynamicDraw||directBuffer)){vertexSlice={vertexBuffer,0,vertexBytes,vertexBuffer.contents};if(indexed)indexSlice={indexBuffer,0,indexBytes,indexBuffer.contents};if(dynamicDraw)directSlice={directBuffer,0,directBytes,directBuffer.contents};}else persistent=false;if(profile.enabled)profile.persistentAllocMs+=FrameProfile::now()-allocationBegin;}
if(!persistent){if(indexed)indexSlice=frameArena.allocate(metal,indexBytes);vertexSlice=frameArena.allocate(metal,vertexBytes);}
if(!vertexSlice.buffer||(indexed&&!indexSlice.buffer))return num?storm_render::result::outOfMemory:storm_render::result::ok;
if(indexed){auto*out=static_cast<uint32_t*>(indexSlice.data);for(uint32_t i=0;i<drawCount;i++){uint32_t sourceIndex=fan?(i%3==0?0:i/3+i%3):i;out[i]=readIndex(indices,fmt==storm_render::IndexFormat::UInt32,sourceIndex)-indexed->first;}if(profile.enabled)profile.bytes+=indexBytes;}
if(dynamicDraw&&!directSlice.buffer){directSlice=frameArena.allocate(metal,directBytes);if(!directSlice.buffer)return storm_render::result::outOfMemory;}auto*directColors=static_cast<LandShadow::DirectLighting*>(directSlice.data);
if(profile.enabled){profile.buffers+=frameArena.allocations-previousAllocations+(persistent?(1+(indexed?1:0)+(dynamicDraw?1:0)):0);profile.bytes+=vertexBytes+directBytes;}
auto*vertices=static_cast<Vertex*>(vertexSlice.data);
for(uint32_t i=0;i<num;i++){uint32_t sourceIndex=fan?(i%3==0?0:i/3+(i%3)):i;uint32_t ix=indexed?indexed->first+i:indices?readIndex(indices,fmt==storm_render::IndexFormat::UInt32,sourceIndex):sourceIndex;auto p=data+size_t(int64_t(ix)+base)*st;Vertex&v=vertices[i];v={};memcpy(v.p,p,12);v.p[3]=1;uint32_t at=12;if((fvf&storm_render::vertexFormat::positionMask)==storm_render::vertexFormat::xyzwTransformed){memcpy(v.p,p,16);at=16;}simd_float3 normal={0,1,0},specularLighting={0,0,0};if(fvf&storm_render::vertexFormat::normal){memcpy(&normal,p+at,12);at+=12;}simd_float4 c={1,1,1,1};if(fvf&storm_render::vertexFormat::diffuse){uint32_t packed;memcpy(&packed,p+at,4);at+=4;c=color(packed);if(skyFogActive)c.xyz=skyFogColor;}if(depthPass&&rs[storm_render::RenderLighting]&&!(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor))c.w=materialDiffuse.w;

if(actualLighting&&(fvf&storm_render::vertexFormat::normal)){const auto localNormal=normal;auto wn=simd_mul(worldMatrix,simd_make_float4(normal,0));normal=simd_normalize(wn.xyz);auto wp=simd_mul(worldMatrix,simd_make_float4(v.p[0],v.p[1],v.p[2],1));const auto authoredColor=c;float authoredAlpha=c.w;auto diffuse=materialDiffuse;auto ambient=bakedRelight?(landShadow.indoor?materialDiffuse*c:materialDiffuse):materialAmbient;if(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse))diffuse=c;if(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderAmbientMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse))ambient=c;const bool outdoorLighting=landShadow.locationActive&&!landShadow.indoor;const bool seaOutdoorFallback=!landShadow.locationActive&&!interfaceBackSceneActive&&!hudSceneSnapshotReady&&!worldMapModelRole&&!offscreenPointCasterDepth&&modernLit&&outdoorSkyLightingReady();const bool effectiveOutdoor=outdoorLighting||seaOutdoorFallback;const bool authoredOutdoorAlbedo=outdoorLighting&&landShadow.scope==2&&rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderDiffuseMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse)&&materialAmbient.x==0.f&&materialAmbient.y==0.f&&materialAmbient.z==0.f;
const bool modernResponse=modernLit&&(!authoredOutdoorAlbedo||sunlitActor);
if(authoredOutdoorAlbedo)ambient=sunlitActor?simd_make_float4(actorReflectance,actorReflectance,actorReflectance,1.f):diffuse*actorReflectance;
const auto skyAlbedo=seaOutdoorFallback?(diffuse.xyz*simd_make_float3(.62f,.64f,.68f)):authoredOutdoorAlbedo?(diffuse.xyz*actorReflectance):storm_metal::skyReflectance(ambient.xyz,diffuse.xyz,rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderAmbientMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse),skyLight.data());if(effectiveOutdoor)ambient=simd_max(ambient,diffuse*.38f);simd_float3 sunContribution={0,0,0},pointContribution={0,0,0};simd_float3 lighting=materialEmissive.xyz+ambient.xyz*sceneAmbient.xyz*(modernResponse?modernAmbientFactor(normal.y,effectiveOutdoor):1.f)+skyAlbedo*storm_metal::skyIrradiance(normal,skyLight.data());float roomWeight=0.f;
if(menuRoom){
 const auto p=storm_metal::menuWindowPoint(v.p[0],v.p[1],v.p[2]);
 roomWeight=storm_metal::menuWindowRoomWeight(p);
 lighting*=1.f-roomWeight;
 std::memcpy(v.cameraNormal,&localNormal,3*sizeof(float));
 std::memcpy(v.cameraPosition,&diffuse,3*sizeof(float));
}
auto specularMaterial=materialSpecular;if(rs[storm_render::RenderVertexColor]&&rs[storm_render::RenderSpecularMaterialSource]==storm_render::MaterialSourceDiffuseColor&&(fvf&storm_render::vertexFormat::diffuse))specularMaterial=c;for(int li=0;li<8;li++)if(enabled[li]){auto& l=lights[li];if(sunCutoffZ>0.f&&li==0&&l.Type==storm_render::LightKind::Directional&&wp.z>=sunCutoffZ)continue;if(prepassLit&&lightingScene.authoredCatalog()&&li>0&&landShadow.prepass.lightIds[li])continue;if(prepassLit&&li==0&&l.Type==storm_render::LightKind::Directional&&(landShadow.indoor||!landShadow.locationActive)&&!landShadow.prepass.sunValid)continue;simd_float3 direction;float attenuation=li==0&&l.Type==storm_render::LightKind::Directional?1.f-roomWeight:1.f;if(l.Type==storm_render::LightKind::Directional)direction=simd_make_float3(-l.Direction.x,-l.Direction.y,-l.Direction.z);else{simd_float3 position={l.Position.x,l.Position.y,l.Position.z};direction=position-wp.xyz;float distance=simd_length(direction);if(distance>l.Range)continue;attenuation=1/std::max(.0001f,l.Attenuation0+l.Attenuation1*distance+l.Attenuation2*distance*distance);}direction=simd_normalize(direction);if(l.Type==storm_render::LightKind::Spot){const auto spotDirection=simd_normalize(simd_make_float3(-l.Direction.x,-l.Direction.y,-l.Direction.z));const float rho=simd_dot(spotDirection,direction),inner=std::cos(l.Theta*.5f),outer=std::cos(l.Phi*.5f);const float spot=rho>=inner?1.f:rho<=outer?0.f:std::pow(std::clamp((rho-outer)/std::max(1.e-6f,inner-outer),0.f,1.f),l.Falloff);attenuation*=spot;}const float ndotl=std::max(0.f,simd_dot(normal,direction));auto direct=attenuation*diffuse.xyz*lightDiffuse[li].xyz*(modernResponse&&l.Type==storm_render::LightKind::Directional?modernSunResponse(ndotl,effectiveOutdoor):ndotl);lighting+=attenuation*ambient.xyz*lightAmbient[li].xyz+direct;if(rs[storm_render::RenderSpecular]&&material.Power>0.f&&ndotl>0.f){const simd_float3 eye=rs[storm_render::RenderLocalViewer]?simd_normalize(cameraWorld.xyz-wp.xyz):infiniteViewer;const simd_float3 halfway=simd_normalize(direction+eye);specularLighting+=attenuation*specularMaterial.xyz*lightSpecular[li].xyz*std::pow(std::max(0.f,simd_dot(normal,halfway)),material.Power);}if(dynamicDraw&&li==0&&l.Type==storm_render::LightKind::Directional)sunContribution=direct;if(prepassLit&&li>0&&landShadow.prepass.pointId&&landShadow.prepass.lightIds[li]==landShadow.prepass.pointId)pointContribution+=direct;}c=simd_make_float4(simd_clamp(lighting,0.f,1.f),bakedRelight?authoredAlpha:diffuse.w);if(dynamicDraw)directColors[i]={simd_make_float4(c.xyz-simd_clamp(lighting-sunContribution,0.f,1.f),0),simd_make_float4(c.xyz-simd_clamp(lighting-pointContribution,0.f,1.f),0),simd_make_float4(normal,0),diffuse};if(preserveAuthoredStatic){directColors[i].point=simd_make_float4(c.xyz,0);c=authoredColor;specularLighting={0,0,0};}}v.specular[0]=std::clamp(specularLighting.x,0.f,1.f);v.specular[1]=std::clamp(specularLighting.y,0.f,1.f);v.specular[2]=std::clamp(specularLighting.z,0.f,1.f);v.specular[3]=0.f;if(fvf&storm_render::vertexFormat::specular){if(!actualLighting||preserveAuthoredStatic){uint32_t packed;memcpy(&packed,p+at,4);auto spec=color(packed);memcpy(v.specular,&spec,16);}at+=4;}if(generatedCoordinates){auto cameraPosition=simd_mul(viewMatrix,simd_mul(worldMatrix,simd_make_float4(v.p[0],v.p[1],v.p[2],1)));auto normal4=simd_make_float4(normal,0);if(!actualLighting)normal4=simd_mul(worldMatrix,normal4);auto cameraNormal=simd_mul(viewMatrix,normal4);memcpy(v.cameraPosition,&cameraPosition,16);memcpy(v.cameraNormal,&cameraNormal,16);}memcpy(v.c,&c,16);for(uint32_t uv=0;uv<std::min(4u,uint32_t((fvf&storm_render::vertexFormat::texCountMask)>>storm_render::vertexFormat::texCountShift));uv++){uint32_t sizes[]={2,3,4,1};uint32_t components=sizes[(fvf>>(16+uv*2))&3];if(at+components*4>st)return storm_render::result::invalidCall;memcpy(v.uv+uv*2,p+at,std::min(2u,components)*4);at+=components*4;}}
if(persistent)ffpCache.insert(cacheKey,{vertexSlice,indexSlice,directSlice,{localMin.x,localMin.y,localMin.z},{localMax.x,localMax.y,localMax.z}});
}
if(skyFogActive&&atmosphereCurrent()&&localWeather.current){const float haze=0.f;auto*fogVertices=static_cast<Vertex*>(vertexSlice.data);for(uint32_t i=0;i<num;++i)fogVertices[i].c[3]*=haze;}
if(profile.enabled)profile.conversionMs[conversionKind]+=FrameProfile::now()-conversionBegin;
if(fan)t=storm_render::PrimitiveTriangleList;
 if(dynamicSkyActive&&t==storm_render::PrimitiveTriangleList&&!declaration&&fvf==(storm_render::vertexFormat::xyz|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::tex2|storm_render::vertexFormat::texCoord2)){
  auto*current=boundTextures[0].flat;auto*next=boundTextures[1].flat;auto stateResult=applyState(0x40ull,dynamicSkyLibrary,@"dynamic_sky_vs",@"authored_sky_fs");if(storm_render::failed(stateResult)){dynamicSkyActive=false;dynamicSkyEnabled=false;return draw(t,n,data,st,indices,fmt,base,indexed,boundIndexed);}
  Uniform fixed=prepareFixedFunction(false);storm_metal::DynamicSkyDrawUniform drawUniform{};drawUniform.mvp=fixed.m;simd_float4x4 skyView;memcpy(&skyView,&matrices[storm_render::TransformView],64);memcpy(&drawUniform.rayFromLocal,&matrices[storm_render::TransformWorld],64);drawUniform.rayFromLocal.columns[3].xyz-=inverseViewForDraw(skyView).columns[3].xyz;drawUniform.hasCurrentTexture=current?1u:0u;drawUniform.hasNextTexture=next&&ts[1][storm_render::StageColorOp]!=storm_render::TextureOpDisable?1u:0u;drawUniform.textureBlend=drawUniform.hasNextTexture?fixed.factor.w:0.f;drawUniform.authored=authoredSky;auto weather=storm_metal::makeDynamicSkyUniform(dynamicSkyInput,dynamicSkyFog);bindSkyFog();
  if(authoredAir.tint[3]>0.f)std::memcpy(&drawUniform.tint,authoredAir.tint,sizeof(drawUniform.tint));
  if(drawUniform.authored.w>.5f&&!rs[storm_render::RenderBlend]&&!rs[storm_render::RenderAlphaTest])
   drawUniform.authored.w=2.f; // opaque sea cap, no photo alpha needed
  // SKY already holds all five RGBA faces of each weather set.
  // Reuse their handles, including for cube reflections. Unknown/partial sets
  // must still draw the original per-face inputs, never a stale neighbor.
  id<MTLTexture> active[4]{};
  for(unsigned i=0;i<4;++i)if(auto *flat=boundTextures[i].flat)active[i]=flat->gpu();
  for(unsigned face=0;face<5&&active[0];++face){
   if(authoredFogTextures[face]!=active[0] ||
      (drawUniform.hasNextTexture&&authoredFogTextures[5+face]!=active[1]) ||
      (authoredSky.y>.5f&&authoredSky.z>0.f&&(authoredFogTextures[10+face]!=active[2]||authoredFogTextures[15+face]!=active[3])))continue;
   drawUniform.panoramaFace=face;break;
  }
  if(drawUniform.panoramaFace<5){
   if(drawUniform.authored.w>.5f)joinedPhotoFrame=dynamicSkyFrame;
   for(unsigned i=0;i<16;++i)bindMaterialTexture(authoredFogTextures[i],i);
   for(unsigned i=16;i<20;++i)bindShadowTexture(authoredFogTextures[i],i);
  }else{
   for(unsigned set=0;set<4;++set)bindMaterialTexture(active[set],set*5);
  }
  bindVertexBuffer0(vertexSlice.buffer,vertexSlice.offset);[encoder setVertexBytes:&drawUniform length:sizeof(drawUniform) atIndex:1];[encoder setFragmentBytes:&drawUniform length:sizeof(drawUniform) atIndex:1];[encoder setFragmentBytes:&weather length:sizeof(weather) atIndex:2];bindMaterialSampler(samplerFor(0),0);
  if(indexed)[encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:drawCount indexType:MTLIndexTypeUInt32 indexBuffer:indexSlice.buffer indexBufferOffset:indexSlice.offset];else [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:num];return storm_render::result::ok;
 }
 if(depthPass){
  auto*texture=boundTextures[0].flat;if(!encoder||!alphaContract||(effectiveAlphaTest&&!inferredWorldCoverage&&!alphaDisabled&&!texture)){landShadow.prepass.failed=true;++telemetryCasterRejects;if(!landShadow.loggedCasterFailure){fprintf(stderr,"[StormMetal] caster rejected: role=%u encoder=%d texture=%d alphaTest=%u alphaFunc=%u alphaOp=%u args=%u,%u FVF=%08x\n",landShadow.scope,encoder!=nil,texture!=nullptr,unsigned(effectiveAlphaTest),unsigned(effectiveAlphaFunc),ts[0][storm_render::StageAlphaOp],ts[0][storm_render::StageAlphaArg1],ts[0][storm_render::StageAlphaArg2],fvf);landShadow.loggedCasterFailure=true;}return storm_render::result::invalidCall;}
  ++landShadow.prepass.casterDraws;landShadow.prepass.casterVertices+=num;if(landShadow.scope==2)++landShadow.prepass.sceneCasterDraws;else ++landShadow.prepass.locationCasterDraws;
  simd_float4x4 projection=physicalProjection();simd_float4x4 receiverToWorld=matrix_identity_float4x4;receiverToWorld.columns[3]=simd_make_float4(-landShadow.worldOrigin,1.f);auto mvp=simd_mul(projection,simd_mul(viewMatrix,simd_mul(receiverToWorld,worldMatrix)));LandShadow::Uniform shadow{mvp,mvp,{inferredWorldCoverage?0.f:(alphaDisabled?-1.f:0.f),float(effectiveAlphaTest),effectiveAlphaRef/255.f,float(effectiveAlphaFunc)},{},{}};
  bindPipeline(landShadow.caster);bindDepth(landShadow.writeDepth);bindCull(rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack);bindVertexBuffer0(vertexSlice.buffer,vertexSlice.offset);[encoder setVertexBytes:&shadow length:sizeof(shadow) atIndex:1];[encoder setFragmentBytes:&shadow length:sizeof(shadow) atIndex:1];bindMaterialTexture(texture?texture->gpu():nil,0);bindMaterialSampler(samplerFor(0),0);auto type=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:MTLPrimitiveTypeTriangle;if(indexed)[encoder drawIndexedPrimitives:type indexCount:drawCount indexType:MTLIndexTypeUInt32 indexBuffer:indexSlice.buffer indexBufferOffset:indexSlice.offset];else [encoder drawPrimitives:type vertexStart:0 vertexCount:num];return storm_render::result::ok;
 }
 const bool solar=solarVisualActive&&cloudFieldCurrent()&&!prepassLit&&special==ProgramKind::None;
 auto stateResult=applyState(uint64_t(special)|(prepassLit?0x800ull:0)|(solar?0x20000ull:0)|(uint64_t(solar?solarShape:0)<<24),library,prepassLit?@"vs_landlit":@"vs",prepassLit?@"fs_landlit":special==ProgramKind::Postprocess?@"postprocess_fs":solar?(solarShape?@"fs_solar_shape":@"fs_solar"):@"fs");if(storm_render::failed(stateResult)){if(prepassLit)++telemetryReceiverRejects;return stateResult;}if(prepassLit)++telemetryReceiverDraws;Uniform u=prepareFixedFunction();if(solar)bindSolarVisual();
 if(prepassLit){setWorldHDR(u);auto lighting=landShadow.sampling(worldMatrix);lighting.flags.z=preserveAuthoredStatic?2u:0u;
 populateReceiverLamps(lighting,worldMatrix,localMin,localMax,lightDiffuse,true);
[encoder setVertexBuffer:directSlice.buffer offset:directSlice.offset atIndex:2];bindLandSampling(lighting,4);bindShadowTexture(landShadow.map,16);bindShadowTexture(landShadow.farMap,17);for(unsigned slot=0;slot<8;slot++)bindShadowTexture(landShadow.prepass.points[slot].map,18+slot);}
bindVertexBuffer0(vertexSlice.buffer,vertexSlice.offset);bindFixedFunction(u);MTLPrimitiveType type=t==storm_render::PrimitiveTriangleStrip?MTLPrimitiveTypeTriangleStrip:t==storm_render::PrimitiveLineStrip?MTLPrimitiveTypeLineStrip:t==storm_render::PrimitiveLineList?MTLPrimitiveTypeLine:t==storm_render::PrimitivePointList?MTLPrimitiveTypePoint:MTLPrimitiveTypeTriangle;if(indexed)[encoder drawIndexedPrimitives:type indexCount:drawCount indexType:MTLIndexTypeUInt32 indexBuffer:indexSlice.buffer indexBufferOffset:indexSlice.offset];else [encoder drawPrimitives:type vertexStart:0 vertexCount:num];if(dynamicDraw&&!prepassLit){++seaConvertedPackets;landShadow.append({vertexSlice.buffer,indexSlice.buffer,directSlice.buffer,vertexSlice.offset,indexSlice.offset,directSlice.offset,indexed?drawCount:num,type,rs[storm_render::RenderCullMode]==storm_render::CullNone?MTLCullModeNone:rs[storm_render::RenderCullMode]==storm_render::CullClockwise?MTLCullModeFront:MTLCullModeBack,worldMatrix,u.m,rasterViewport(MTLViewport{double(vp.X),double(vp.Y),double(vp.Width),double(vp.Height),vp.MinZ,vp.MaxZ}),landTexture->gpu(),samplerFor(0),effectiveAlphaRef/255.f,effectiveAlphaTest,effectiveAlphaFunc,ts[0][storm_render::StageColorOp]==storm_render::TextureOpModulate2X?2.f:1.f,u.fogColor,u.fogParams,u.airEye},num);}return storm_render::result::ok;}
 storm_render::Result DrawPrimitive(storm_render::Primitive t,uint32_t start,uint32_t n)override{if(n)captureAimModelBeforeDraw();traceBackdropAlpha();traceAlphaSignature();if(profile.enabled){++profile.draws;profile.vertices+=count(t,n);}if(declaration&&t==storm_render::PrimitivePointList)return drawDeclaredPoints(start,n);return vb?draw(t,n,vb->bytes.data()+offset+start*stride,stride,nullptr,storm_render::IndexFormat::UInt16):storm_render::result::invalidCall;}
 static bool indexedCount(storm_render::Primitive t,uint32_t n,uint32_t&result){uint64_t value=0;switch(t){case storm_render::PrimitiveLineList:value=uint64_t(n)*2;break;case storm_render::PrimitiveLineStrip:value=uint64_t(n)+1;break;case storm_render::PrimitiveTriangleList:value=uint64_t(n)*3;break;case storm_render::PrimitiveTriangleStrip:case storm_render::PrimitiveTriangleFan:value=uint64_t(n)+2;break;default:return false;}if(value>UINT32_MAX||(t==storm_render::PrimitiveTriangleFan&&uint64_t(n)*3>UINT32_MAX))return false;result=uint32_t(value);return true;}
 storm_render::Result DrawIndexedPrimitive(storm_render::Primitive t,int32_t b,uint32_t minimum,uint32_t vertexCount,uint32_t start,uint32_t n)override{
  if(!n)return storm_render::result::ok;uint32_t references=0;if(!vb||!ib||!stride||offset>vb->bytes.size()||!indexedCount(t,n,references)||(ib->format!=storm_render::IndexFormat::UInt16&&ib->format!=storm_render::IndexFormat::UInt32))return storm_render::result::invalidCall;
  size_t width=ib->format==storm_render::IndexFormat::UInt32?4:2;uint64_t endIndex=uint64_t(start)+references;if(endIndex>ib->bytes.size()/width)return storm_render::result::invalidCall;const void*indices=ib->bytes.data()+size_t(start)*width;IndexedSpan span;const size_t available=(vb->bytes.size()-offset)/stride;
  const bool cacheable=!vb->locked&&!ib->locked;const IndexedSpanFrameCache::Key spanKey={ib->cacheIdentity,ib->cacheRevision,vb->cacheIdentity,vb->cacheRevision,uint64_t(start)*width,references,uint32_t(b),minimum,vertexCount,available};if(cacheable)indexedSpanCache.observe(spanKey);const IndexedSpan*cached=cacheable?indexedSpanCache.find(spanKey):nullptr;
  if(cached)span=*cached;else{if(!indexedSpan(indices,width==4,references,b,minimum,vertexCount,available,span))return storm_render::result::invalidCall;if(cacheable)indexedSpanCache.insert(spanKey,span);}
  captureAimModelBeforeDraw();traceBackdropAlpha();traceAlphaSignature();if(profile.enabled){++profile.draws;profile.vertices+=references;}return draw(t,n,vb->bytes.data()+offset,stride,indices,ib->format,b,&span,true,cacheable?&spanKey:nullptr);
 }
 storm_render::Result DrawPrimitiveUP(storm_render::Primitive t,uint32_t n,const void*p,uint32_t s)override{if(n)captureAimModelBeforeDraw();traceBackdropAlpha();traceAlphaSignature();if(profile.enabled){++profile.draws;profile.vertices+=count(t,n);}return draw(t,n,(const uint8_t*)p,s,nullptr,storm_render::IndexFormat::UInt16);}
 storm_render::Result DrawIndexedPrimitiveUP(storm_render::Primitive t,uint32_t minimum,uint32_t vertexCount,uint32_t n,const void*i,storm_render::IndexFormat f,const void*p,uint32_t s)override{
  if(!n)return storm_render::result::ok;uint32_t references=0;if(!p||!s||(f!=storm_render::IndexFormat::UInt16&&f!=storm_render::IndexFormat::UInt32)||!indexedCount(t,n,references))return storm_render::result::invalidCall;IndexedSpan span;if(!indexedSpan(i,f==storm_render::IndexFormat::UInt32,references,0,minimum,vertexCount,uint64_t(minimum)+vertexCount,span))return storm_render::result::invalidCall;
  captureAimModelBeforeDraw();traceBackdropAlpha();traceAlphaSignature();if(profile.enabled){++profile.draws;profile.vertices+=references;}return draw(t,n,(const uint8_t*)p,s,i,f,0,&span);
 }
};
}
namespace sm {
void retainDeviceResource(storm_render::Device* d){auto*p=static_cast<Device*>(d);++p->childRefs;p->AddRef();}
void releaseDeviceResource(storm_render::Device* d){auto*p=static_cast<Device*>(d);--p->childRefs;p->Release();}
storm_render::Result synchronizeDevice(storm_render::Device* d){if(!d)return storm_render::result::invalidCall;auto*device=static_cast<Device*>(d);if(device->profile.enabled)++device->profile.readbacks;if(!device->materializeScene())return storm_render::result::failure;device->synchronize();return storm_render::result::ok;}
bool readbackPrivateTexture(storm_render::Device* d,id<MTLTexture> tex,unsigned mip,unsigned slice,unsigned w,unsigned h,void*dst){
 if(!d||!tex||!w||!h||!dst)return false;
 auto*dev=static_cast<Device*>(d);dev->synchronize();
 const NSUInteger bytesPerRow=NSUInteger(w)*4,totalBytes=bytesPerRow*NSUInteger(h);
 id<MTLBuffer> staging=[dev->metal newBufferWithLength:totalBytes options:MTLResourceStorageModeShared];
 if(!staging)return false;
 id<MTLCommandBuffer> cmd=[dev->queue commandBuffer];
 id<MTLBlitCommandEncoder> blit=cmd?[cmd blitCommandEncoder]:nil;
 if(!blit)return false;
 [blit copyFromTexture:tex sourceSlice:slice sourceLevel:mip sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(w,h,1) toBuffer:staging destinationOffset:0 destinationBytesPerRow:bytesPerRow destinationBytesPerImage:totalBytes];
 [blit endEncoding];[cmd commit];[cmd waitUntilCompleted];
 std::memcpy(dst,staging.contents,totalBytes);
 return cmd.status==MTLCommandBufferStatusCompleted;
}
bool uploadPrivateTexture(storm_render::Device* d,id<MTLTexture> tex,unsigned mip,unsigned slice,unsigned w,unsigned h,const void*src){
 if(!d||!tex||!w||!h||!src)return false;
 auto*dev=static_cast<Device*>(d);
 const NSUInteger bytesPerRow=NSUInteger(w)*4,totalBytes=bytesPerRow*NSUInteger(h);
 id<MTLBuffer> staging=[dev->metal newBufferWithLength:totalBytes options:MTLResourceStorageModeShared];
 if(!staging)return false;
 std::memcpy(staging.contents,src,totalBytes);
 if(dev->back&&tex==dev->back->gpu&&!dev->completeSceneScale(false))return false;
 dev->flushPendingClear();dev->finish();
 if(!dev->command)dev->command=[dev->queue commandBuffer];
 id<MTLBlitCommandEncoder> blit=dev->command?[dev->command blitCommandEncoder]:nil;
 if(!blit)return false;
 [blit copyFromBuffer:staging sourceOffset:0 sourceBytesPerRow:bytesPerRow sourceBytesPerImage:totalBytes sourceSize:MTLSizeMake(w,h,1) toTexture:tex destinationSlice:slice destinationLevel:mip destinationOrigin:MTLOriginMake(0,0,0)];
 [blit endEncoding];
 if((dev->back&&tex==dev->back->gpu)||dev->sceneAA().resolvedColor==tex)dev->sceneAA().invalidate(true,false);
 return true;
}
extern "C" bool StormMetalFlushFrameTrace(void*pointer){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(!d->profile.trace.output)return false;d->synchronize();return d->profile.trace.flush();}
}
// The sea producer owns its shifted view. Both WVPs arrive in the same
// transposed row layout as vc24..27; no precomposed matrix is reversed here.
extern "C" bool StormMetalGetProducerPhysicalProjection(void*pointer,float projection[16]){
 if(!pointer||!projection)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->invalidateProducerDepthBridge();if(!d->target||!d->zbuffer||d->landShadow.prepass.inPass||!d->prepareSceneFrame()||!d->renderDepth())return false;
 const auto p=d->physicalProjection();std::memcpy(projection,&p,sizeof(p));auto&b=d->producerDepthBridge;
 b.color=d->target;b.depth=d->zbuffer;b.texture=d->renderDepth();b.epoch=d->sceneDepthEpoch;std::memcpy(&b.projection,&d->matrices.at(storm_render::TransformProjection),sizeof(b.projection));b.queried=true;return true;
}
extern "C" bool StormMetalSetProducerDrawMatrices(void*pointer,unsigned producer,const float physical[16],const float logical[16]){
 if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));auto&b=d->producerDepthBridge;b.valid=false;
 if(!physical||!logical||producer<1||producer>3||!d->producerBridgeCurrent()){d->invalidateProducerDepthBridge();return false;}
 for(unsigned i=0;i<16;++i)if(!std::isfinite(physical[i])||!std::isfinite(logical[i])){d->invalidateProducerDepthBridge();return false;}
 std::memcpy(b.physical,physical,sizeof(b.physical));std::memcpy(b.logical,logical,sizeof(b.logical));b.producer=producer;b.valid=true;return true;
}
extern "C" bool StormMetalGetSeaPhysicalProjection(void*pointer,float outProjection[16]){
 if(!pointer||!outProjection)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->invalidateSeaMatrixBridge();if(!d->target||!d->zbuffer||d->landShadow.prepass.inPass)return false;if(!d->prepareSceneFrame()||!d->renderDepth())return false;
 const auto p=d->physicalProjection();std::memcpy(outProjection,&p,sizeof(p));
 auto&b=d->seaMatrixBridge;b.color=d->target;b.depth=d->zbuffer;b.texture=d->renderDepth();b.epoch=d->sceneDepthEpoch;std::memcpy(&b.projection,&d->matrices.at(storm_render::TransformProjection),sizeof(b.projection));b.queried=true;return true;
}
extern "C" bool StormMetalSetSeaDrawMatrices(void*pointer,const float physicalWvp[16],const float logicalWvp[16]){
 if(!pointer||!physicalWvp||!logicalWvp)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));auto&b=d->seaMatrixBridge;b.valid=false;
 if(!d->seaBridgeCurrent())return false;for(unsigned i=0;i<16;++i)if(!std::isfinite(physicalWvp[i])||!std::isfinite(logicalWvp[i]))return false;
 std::memcpy(b.physical,physicalWvp,sizeof(b.physical));std::memcpy(b.logical,logicalWvp,sizeof(b.logical));b.valid=true;return true;
}
extern "C" uint32_t StormMetalBeginSeaReflectionCube(void*pointer,void*texture,uint32_t faces,uint32_t dirtyFaces,const float*origin){
 if(!pointer||!texture)return 0u;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 auto*cube=asCubeTexture(static_cast<storm_render::BaseTexture*>(static_cast<storm_render::CubeTexture*>(texture)));
 if(!cube)return 0u;
 d->seaReflectionActiveCube=nullptr;d->seaReflectionPass=0;d->seaReflectionGeometryDrawnMask=0;
 if(!d->modernWater||!origin||(faces!=0x37u&&faces!=0x3fu)||!cube->gpu()){cube->reflectionExpected=0;return 0u;}
 simd_float4x4 projection;memcpy(&projection,&d->matrices[storm_render::TransformProjection],64);
 if(!std::isfinite(simd_determinant(projection))||std::abs(simd_determinant(projection))<1.e-12f){cube->reflectionExpected=0;return 0u;}
 for(unsigned i=0;i<3;i++)if(!std::isfinite(origin[i])){cube->reflectionExpected=0;return 0u;}
 if(!d->prepareSeaReflectionDepthKernel()){cube->reflectionExpected=0;return 0u;}
 const NSUInteger edge=cube->gpu().width,coarseEdge=std::max<NSUInteger>(1,(edge+3u)/4u);
 const NSUInteger coarseMips=(coarseEdge>=4u)?3u:1u;
 bool allocated=false;
 if(!cube->reflectionDepth||!cube->reflectionDepthArray||!cube->reflectionDepthCoarse||!cube->reflectionDepthCoarseArray||!cube->reflectionDepthCoarseTopArray||!cube->reflectionBackground||!cube->reflectionRawDepthArray){
  auto desc=[MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatR32Float size:edge mipmapped:NO];desc.storageMode=MTLStorageModePrivate;desc.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsagePixelFormatView;
  cube->reflectionDepth=[d->metal newTextureWithDescriptor:desc];cube->reflectionDepthArray=[cube->reflectionDepth newTextureViewWithPixelFormat:MTLPixelFormatR32Float textureType:MTLTextureType2DArray levels:NSMakeRange(0,1) slices:NSMakeRange(0,6)];
  auto coarseDesc=[MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRG32Float size:coarseEdge mipmapped:(coarseMips>1u)];coarseDesc.mipmapLevelCount=coarseMips;coarseDesc.storageMode=MTLStorageModePrivate;coarseDesc.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsagePixelFormatView;
  cube->reflectionDepthCoarse=[d->metal newTextureWithDescriptor:coarseDesc];
  cube->reflectionDepthCoarseArray=[cube->reflectionDepthCoarse newTextureViewWithPixelFormat:MTLPixelFormatRG32Float textureType:MTLTextureType2DArray levels:NSMakeRange(0,1) slices:NSMakeRange(0,6)];
  cube->reflectionDepthCoarseTopArray=[cube->reflectionDepthCoarse newTextureViewWithPixelFormat:MTLPixelFormatRG32Float textureType:MTLTextureType2DArray levels:NSMakeRange(coarseMips-1u,1) slices:NSMakeRange(0,6)];
  auto bgDesc=[MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:cube->gpu().pixelFormat size:edge mipmapped:NO];bgDesc.storageMode=MTLStorageModePrivate;bgDesc.usage=MTLTextureUsageShaderRead;cube->reflectionBackground=[d->metal newTextureWithDescriptor:bgDesc];
  auto rawDesc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:edge height:edge mipmapped:NO];rawDesc.textureType=MTLTextureType2DArray;rawDesc.arrayLength=6;rawDesc.storageMode=MTLStorageModePrivate;rawDesc.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
  cube->reflectionRawDepthArray=[d->metal newTextureWithDescriptor:rawDesc];
  if(!cube->reflectionDepth||!cube->reflectionDepthArray||!cube->reflectionDepthCoarse||!cube->reflectionDepthCoarseArray||!cube->reflectionDepthCoarseTopArray||!cube->reflectionBackground||!cube->reflectionRawDepthArray){cube->reflectionExpected=0;return 0u;}
  allocated=true;
 }
 bool fullReset=allocated||cube->reflectionGeneration!=d->seaReflectionGeneration||cube->reflectionExpected!=faces||memcmp(cube->reflectionProjection,&projection,64)!=0;
 const uint32_t completeMask=cube->reflectionValidMask&cube->reflectionDepthMask&cube->reflectionBackgroundMask;
 if(!fullReset&&(completeMask&faces)!=faces)fullReset=true;
 if(!fullReset){
  if(cube->reflectionGeometryMask&faces){
   const float dx=origin[0]-cube->reflectionGeoOrigin[0],dy=origin[1]-cube->reflectionGeoOrigin[1],dz=origin[2]-cube->reflectionGeoOrigin[2];
   if(dx*dx+dy*dy+dz*dz>2.5f*2.5f)fullReset=true;
  }
  if(!fullReset){
   for(unsigned f=0;f<6;++f){
    if(!(faces&(1u<<f)))continue;
    const float dx=origin[0]-cube->reflectionFaceOrigin[f][0],dy=origin[1]-cube->reflectionFaceOrigin[f][1],dz=origin[2]-cube->reflectionFaceOrigin[f][2];
    if(dx*dx+dy*dy+dz*dz>2.5f*2.5f){fullReset=true;break;}
   }
  }
 }
 uint32_t effectiveDirty=fullReset?faces:(dirtyFaces&faces);
 if(!effectiveDirty)effectiveDirty=faces;
 if(!fullReset&&(cube->reflectionGeometryMask&faces)!=0){
  const float dx=origin[0]-cube->reflectionGeoOrigin[0],dy=origin[1]-cube->reflectionGeoOrigin[1],dz=origin[2]-cube->reflectionGeoOrigin[2];
  if(dx*dx+dy*dy+dz*dz>1.e-6f)effectiveDirty|=(cube->reflectionGeometryMask&faces);
 }
 cube->reflectionPendingGeoDirtyMask=effectiveDirty;
 if(fullReset){
  cube->reflectionValidMask=0;cube->reflectionDepthMask=0;cube->reflectionBackgroundMask=0;cube->reflectionGeometryMask&=faces;
  for(unsigned i=0;i<3;++i)cube->reflectionGeoOrigin[i]=origin[i];
  for(unsigned f=0;f<6;++f)cube->reflectionFaceFrame[f]=0;
 }else{
  cube->reflectionValidMask&=~effectiveDirty;
  cube->reflectionDepthMask&=~effectiveDirty;
 }
 for(unsigned i=0;i<3;i++){cube->reflectionPendingOrigin[i]=origin[i];cube->reflectionOrigin[i]=origin[i];}
 memcpy(cube->reflectionProjection,&projection,64);
 cube->reflectionGeneration=d->seaReflectionGeneration;
 cube->reflectionExpected=faces;
 d->seaReflectionActiveCube=cube;d->seaReflectionPass=1;
 return effectiveDirty;
}
extern "C" uint32_t StormMetalSeaReflectionMissingBackgroundMask(void*pointer,void*texture,uint32_t faceMask){
 if(!pointer||!texture)return 0u;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 auto*cube=asCubeTexture(static_cast<storm_render::BaseTexture*>(static_cast<storm_render::CubeTexture*>(texture)));
 if(!cube||d->seaReflectionActiveCube!=cube||!cube->reflectionExpected)return 0u;
 return (faceMask&cube->reflectionExpected)&~cube->reflectionBackgroundMask;
}
extern "C" void StormMetalCaptureSeaReflectionBackgroundMask(void*pointer,void*texture,uint32_t faceMask){
 if(!pointer||!texture)return;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 auto*cube=asCubeTexture(static_cast<storm_render::BaseTexture*>(static_cast<storm_render::CubeTexture*>(texture)));
 if(!cube||d->seaReflectionActiveCube!=cube||!cube->reflectionExpected)return;
 faceMask&=cube->reflectionExpected;
 const uint32_t restoreMask=(cube->reflectionPendingGeoDirtyMask&cube->reflectionExpected)&~faceMask;
 if(restoreMask&&(cube->reflectionBackgroundMask&restoreMask)!=restoreMask){
  cube->reflectionExpected=0;d->seaReflectionActiveCube=nullptr;d->seaReflectionPass=0;return;
 }
 if(!faceMask&&!restoreMask){d->seaReflectionPass=2;return;}
 d->flushPendingClear();d->finish();
 if(!d->command)d->command=[d->queue commandBuffer];
 auto blit=d->command?[d->command blitCommandEncoder]:nil;
 if(!blit){cube->reflectionExpected=0;d->seaReflectionActiveCube=nullptr;d->seaReflectionPass=0;return;}
 blit.label=@"Sea reflection background";
 const NSUInteger edge=cube->gpu().width;
 for(uint32_t face=0;face<6;++face){
  if(faceMask&(1u<<face)){
   [blit copyFromTexture:cube->gpu() sourceSlice:face sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(edge,edge,1) toTexture:cube->reflectionBackground destinationSlice:face destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
  }else if(restoreMask&(1u<<face)){
   [blit copyFromTexture:cube->reflectionBackground sourceSlice:face sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(edge,edge,1) toTexture:cube->gpu() destinationSlice:face destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
  }
 }
 [blit endEncoding];
 cube->reflectionBackgroundMask|=faceMask;
 d->seaReflectionPass=2;
}
extern "C" void StormMetalEndSeaReflectionGeometryFace(void*pointer,void*texture,uint32_t face){
 if(!pointer||!texture||face>=6)return;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 auto*cube=asCubeTexture(static_cast<storm_render::BaseTexture*>(static_cast<storm_render::CubeTexture*>(texture)));
 if(!cube)return;
 if(d->pendingClear.active&&d->pendingClear.color&&d->pendingClear.color->gpu==cube->gpu()&&d->pendingClear.color->slice==face&&d->pendingClear.flags==storm_render::clear::depth){
  d->pendingClear={};
 }
}
extern "C" void StormMetalCaptureSeaReflectionDepthMask(void*pointer,void*texture,uint32_t faceMask){
 if(!pointer||!texture)return;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 auto*cube=asCubeTexture(static_cast<storm_render::BaseTexture*>(static_cast<storm_render::CubeTexture*>(texture)));
 if(!cube||d->seaReflectionActiveCube!=cube||!cube->reflectionExpected){
  d->seaReflectionActiveCube=nullptr;d->seaReflectionPass=0;d->seaReflectionGeometryDrawnMask=0;return;
 }
 faceMask&=cube->reflectionExpected;
 const uint32_t drawnMask=d->seaReflectionGeometryDrawnMask&faceMask;
 const uint32_t prevGeometryMask=cube->reflectionGeometryMask;
 const uint32_t computeMask=faceMask&(drawnMask|prevGeometryMask);
 d->seaReflectionPass=0;d->seaReflectionActiveCube=nullptr;d->seaReflectionGeometryDrawnMask=0;
 d->flushPendingClear();d->finish();
 if(!faceMask)return;
 if((cube->reflectionBackgroundMask&faceMask)!=faceMask){cube->reflectionExpected=0;return;}
 if(computeMask){
  if(!d->command)d->command=[d->queue commandBuffer];
  auto compute=d->command?[d->command computeCommandEncoder]:nil;
  if(!compute){cube->reflectionExpected=0;return;}
  compute.label=@"Sea reflection radial depth";
  simd_float4x4 projection;memcpy(&projection,cube->reflectionProjection,64);
  const auto inverse=simd_inverse(projection);
  const NSUInteger edge=cube->gpu().width;
  const MTLSize groups=MTLSizeMake((edge+15u)/16u,(edge+15u)/16u,1);
  const MTLSize threads=MTLSizeMake(16,16,1);
  [compute setComputePipelineState:d->seaReflectionDepthKernel];
  [compute setTexture:cube->reflectionRawDepthArray atIndex:0];
  [compute setTexture:cube->reflectionDepthArray atIndex:1];
  [compute setTexture:cube->reflectionDepthCoarseArray atIndex:2];
  [compute setTexture:cube->reflectionDepthCoarseTopArray atIndex:3];
  [compute setBytes:&inverse length:64 atIndex:0];
  for(uint32_t face=0;face<6;++face){
   if(!(computeMask&(1u<<face)))continue;
   const simd_uint2 faceClear={face,(drawnMask&(1u<<face))?0u:1u};
   [compute setBytes:&faceClear length:sizeof(faceClear) atIndex:1];
   [compute dispatchThreadgroups:groups threadsPerThreadgroup:threads];
  }
  [compute endEncoding];
 }
 cube->reflectionDepthMask|=faceMask;
 cube->reflectionGeometryMask=((prevGeometryMask&~faceMask)|drawnMask)&cube->reflectionExpected;
 cube->reflectionValidMask|=faceMask;
 cube->reflectionPendingGeoDirtyMask=0;
 if(drawnMask!=0||!(prevGeometryMask&cube->reflectionExpected&~faceMask)){
  for(unsigned i=0;i<3;++i)cube->reflectionGeoOrigin[i]=cube->reflectionPendingOrigin[i];
 }
 for(uint32_t face=0;face<6;++face){
  if(!(faceMask&(1u<<face)))continue;
  cube->reflectionFaceFrame[face]=d->seaReflectionFrame;
  for(unsigned i=0;i<3;++i)cube->reflectionFaceOrigin[face][i]=cube->reflectionPendingOrigin[i];
 }
}
extern "C" bool StormMetalDrawRainField(void*pointer,const storm_metal::rain::Draw*draw,float drops){
 if(!pointer||!draw||!(drops>0.f))return false;
 drops=std::min(drops,float(storm_metal::rain::Field::limit));
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 const auto vp=d->screenViewport(); // real raster size, also under MetalFX
 const float depth=d->target==d->back ? storm::sea_camera_medium::depth() : NAN;
 const float air=std::isfinite(depth)?std::clamp((.18f-depth)*2.f,0.f,1.f):1.f;
 if(air<=0.f)return true;
 storm_metal::rain::Draw patched=*draw;
 const simd_float3 eyeWorld=d->shadowCameraWorld();
 patched.roofEye[0]=eyeWorld.x; patched.roofEye[1]=eyeWorld.y; patched.roofEye[2]=eyeWorld.z; patched.roofEye[3]=0.f;
 id<MTLTexture> roofTex=nil;
 if(d->target==d->back&&d->sceneColor()&&d->sceneDepth()){
  const double nowSec=CACurrentMediaTime();
  d->rainOcclusion.updateWetness(std::clamp(drops/float(storm_metal::rain::Field::limit),0.f,1.f),nowSec);
  if(d->rainOcclusion.prepare(d->metal,d->sceneColor().pixelFormat)){
   if(d->rainOcclusion.roofFrame!=d->captureTick&&!d->landShadow.packets.empty()){
    d->flushPendingClear();d->finish();
    if(!d->command)d->command=[d->queue commandBuffer];
    if(d->landShadow.prepare(d->metal,d->sceneColor().pixelFormat,d->sceneDepth().pixelFormat)){
     d->rainOcclusion.roofValid=d->landShadow.renderTopDownDepth(
      d->metal,d->command,d->rainOcclusion.roofDepth,storm_metal::RainOcclusion::Resolution,
      eyeWorld,storm_metal::RainOcclusion::Coverage,storm_metal::RainOcclusion::TopOffset,
      storm_metal::RainOcclusion::DepthEnvelope,d->rainOcclusion.centerXZ,d->rainOcclusion.topY);
     d->rainOcclusion.roofFrame=d->captureTick;
    }
   }
   if(d->rainOcclusion.roofValid&&d->rainOcclusion.roofDepth){
    const auto rb=d->rainOcclusion.roofBounds();
    patched.roofBounds[0]=rb.x; patched.roofBounds[1]=rb.y; patched.roofBounds[2]=rb.z; patched.roofBounds[3]=rb.w;
    patched.roofEye[3]=storm_metal::RainOcclusion::DepthEnvelope;
    roofTex=d->rainOcclusion.roofDepth;
    if(d->rainOcclusion.wetness>0.004f&&d->sceneDepthReady){
     d->flushPendingClear();d->finish();
     if(!d->command)d->command=[d->queue commandBuffer];
     simd_float4x4 viewM;std::memcpy(&viewM,&d->matrices[storm_render::TransformView],sizeof(viewM));
     const simd_float4x4 projM=d->physicalProjection();
     const simd_float4x4 vpM=simd_mul(projM,viewM);
     const simd_float3 eyeRebased=d->inverseViewForDraw(viewM).columns[3].xyz;
     const simd_float3 skyC={draw->sky[0],draw->sky[1],draw->sky[2]};
     const simd_float3 sunD={draw->towardSun[0],draw->towardSun[1],draw->towardSun[2]};
     const float sunI=std::max({draw->sun[0],draw->sun[1],draw->sun[2]});
     if(d->rainOcclusion.encodeWetness(d->metal,d->command,d->sceneColor(),d->sceneDepth(),
        vpM,eyeRebased,d->landShadow.worldOrigin,vp,d->reverseSceneDepth(),skyC,sunD,sunI)){
      d->sceneAA().invalidate(true,false);
     }
    }
   }
  }
 }
 const bool rendered=d->drawBridge(&patched,sizeof(patched),size_t(std::ceil(drops))*6,@"rain_field_vs",31,0,
                      {drops,vp.z,vp.w,air},MTLPrimitiveTypeTriangle,@"rain_field_fs",false,roofTex);
 if(rendered&&d->target==d->back){d->rainFrame=d->captureTick;d->tourRain=drops;}
 return rendered;
}
extern "C" void StormMetalDrawBillboards(void*pointer,const BridgeBillboard*rects,uint32_t count,const char*technique,uint32_t atlasX,uint32_t atlasY,float scaleX,float scaleY){if(!pointer||!rects||!count||!technique)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(std::strcmp(technique,"stars")==0&&d->drawSkyStars(rects,count,scaleX,scaleY))return;
 const bool coronaDepthTest=d->target==d->back&&d->zbuffer==d->depth&&std::strcmp(technique,"coronas")==0;
 const uint32_t savedDepthTest=d->rs[storm_render::RenderDepthTest],savedDepthWrite=d->rs[storm_render::RenderDepthWrite];
 if(coronaDepthTest){d->rs[storm_render::RenderDepthTest]=1u;d->rs[storm_render::RenderDepthWrite]=0u;}
 const bool drawn=d->drawBridge(rects,size_t(count)*sizeof(*rects),size_t(count)*6,@"bridge_billboard_vs",1,0,
      {float(std::max(1u,atlasX)),float(std::max(1u,atlasY)),scaleX,scaleY});
 if(coronaDepthTest){d->rs[storm_render::RenderDepthTest]=savedDepthTest;d->rs[storm_render::RenderDepthWrite]=savedDepthWrite;}
 if(drawn&&d->target==d->back&&std::strcmp(technique,"lightning")==0)d->lightningFrame=d->captureTick;
}
extern "C" void StormMetalBeginShipFireSurface(void*pointer,const float*world,const StormMetalShipFirePoint*points,uint32_t count){
 if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->shipFireSurface.begin(world,points,count);
}
extern "C" void StormMetalEndShipFireSurface(void*pointer){
 if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->shipFireSurface.clear();
}
extern "C" void StormMetalDrawShipFire(void*pointer,const float*world,const StormMetalShipFirePoint*points,uint32_t count,const float*wind,float seconds){
 if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 // Reflections retain scoped charred receiver materials, but their temporary
 // targets cannot enqueue flames into the live player's camera/depth scene.
 if(d->target!=d->back||d->zbuffer!=d->depth||!d->depth||!d->sceneDepthReady||d->shipFireSceneClosed||d->landShadow.prepass.inPass||
    d->target->slice||d->target->mip||d->zbuffer->slice||d->zbuffer->mip||d->vp.MinZ!=0.f||d->vp.MaxZ!=1.f)return;
 simd_float4x4 view,projection=d->physicalProjection();std::memcpy(&view,&d->matrices[storm_render::TransformView],sizeof(view));
 if(std::abs(projection.columns[2].w)<1.e-6f||std::abs(projection.columns[3].w)>1.e-6f)return;
 auto rf=[&](int state){float value;std::memcpy(&value,&d->rs[state],sizeof(value));return value;};
 const simd_float4 fogParams={rf(storm_render::RenderFogStart),rf(storm_render::RenderFogEnd),rf(storm_render::RenderFogDensity),float(d->rs[storm_render::RenderFog]?(d->rs[storm_render::RenderFogTableMode]?d->rs[storm_render::RenderFogTableMode]:d->rs[storm_render::RenderFogVertexMode]):0)};
 d->shipFire.append(world,points,count,wind,seconds,d->landShadow.worldOrigin,view,projection,
    d->screenViewport(),color(d->rs[storm_render::RenderFogColor]),fogParams,storm_metal::aimSurfaceDaylight(d->dynamicSkyInput.hour),d->reverseSceneDepth());
}
extern "C" bool StormMetalDrawIslandForest(void*pointer,const storm_island_forest::Vertex*vertices,size_t vertexCount,const storm_island_forest::Instance*instances,size_t instanceCount,const float*world,float seconds,const float*wind){
 if(!pointer||!world||!wind||!std::isfinite(seconds))return false;for(unsigned i=0;i<16;i++)if(!std::isfinite(world[i]))return false;for(unsigned i=0;i<3;i++)if(!std::isfinite(wind[i]))return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const auto savedStates=d->rs;uint32_t savedStages[8][64];std::memcpy(savedStages,d->ts,sizeof(savedStages));const auto savedFVF=d->fvf;
 d->fvf=storm_render::vertexFormat::xyz|storm_render::vertexFormat::normal|storm_render::vertexFormat::diffuse|storm_render::vertexFormat::tex1;
 d->invalidatePreparedStages();d->rs[storm_render::RenderDepthTest]=true;d->rs[storm_render::RenderDepthWrite]=true;d->rs[storm_render::RenderAlphaTest]=true;d->rs[storm_render::RenderAlphaCompare]=storm_render::CompareGreater;d->rs[storm_render::RenderAlphaReference]=d->islandAlphaReference();d->rs[storm_render::RenderBlend]=false;d->rs[storm_render::RenderCullMode]=storm_render::CullNone;d->rs[storm_render::RenderSpecular]=false;
 for(unsigned i=1;i<8;i++){d->ts[i][storm_render::StageColorOp]=storm_render::TextureOpDisable;d->ts[i][storm_render::StageAlphaOp]=storm_render::TextureOpDisable;}
 d->ts[0][storm_render::StageColorOp]=storm_render::TextureOpModulate;d->ts[0][storm_render::StageColorArg1]=storm_render::textureArg::diffuse;d->ts[0][storm_render::StageColorArg2]=storm_render::textureArg::texture;d->ts[0][storm_render::StageAlphaOp]=storm_render::TextureOpModulate;d->ts[0][storm_render::StageAlphaArg1]=storm_render::textureArg::diffuse;d->ts[0][storm_render::StageAlphaArg2]=storm_render::textureArg::texture;d->ts[0][storm_render::StageTexCoordIndex]=0;d->ts[0][storm_render::StageTextureTransform]=0;
 const bool result=d->drawIslandForest(vertices,vertexCount,instances,instanceCount,world,seconds,wind);d->rs=savedStates;std::memcpy(d->ts,savedStages,sizeof(savedStages));d->fvf=savedFVF;d->invalidatePreparedStages();return result;
}
extern "C" bool StormMetalDrawGrass(void*pointer,const void*instances,size_t count,size_t instanceStride,const float*constants,size_t constantCount,bool lit,float dataScale,float maxWidth,float maxHeight,bool alphaTest,unsigned alphaRef,bool alphaBlend,unsigned srcBlend,unsigned dstBlend){
 if(!pointer||(!instances&&count)||instanceStride!=sizeof(BridgeGrass)||!constants||constantCount<42*4||constantCount>256*4||!std::isfinite(dataScale)||!std::isfinite(maxWidth)||!std::isfinite(maxHeight))return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(!count)return true;
 uint32_t oldTest=d->rs[storm_render::RenderAlphaTest],oldRef=d->rs[storm_render::RenderAlphaReference],oldBlend=d->rs[storm_render::RenderBlend],oldSrc=d->rs[storm_render::RenderSourceBlend],oldDst=d->rs[storm_render::RenderDestinationBlend],oldCull=d->rs[storm_render::RenderCullMode],oldColorOp=d->ts[0][storm_render::StageColorOp],oldColorArg1=d->ts[0][storm_render::StageColorArg1],oldColorArg2=d->ts[0][storm_render::StageColorArg2],oldAlphaOp=d->ts[0][storm_render::StageAlphaOp],oldAlphaArg1=d->ts[0][storm_render::StageAlphaArg1],oldAlphaArg2=d->ts[0][storm_render::StageAlphaArg2],oldStage1ColorOp=d->ts[1][storm_render::StageColorOp],oldStage1AlphaOp=d->ts[1][storm_render::StageAlphaOp];
 d->invalidatePreparedStages();d->rs[storm_render::RenderAlphaTest]=alphaTest;d->rs[storm_render::RenderAlphaReference]=alphaRef;d->rs[storm_render::RenderBlend]=alphaBlend;d->rs[storm_render::RenderSourceBlend]=srcBlend;d->rs[storm_render::RenderDestinationBlend]=dstBlend;d->rs[storm_render::RenderCullMode]=storm_render::CullNone;d->ts[0][storm_render::StageColorOp]=lit?storm_render::TextureOpModulate2X:storm_render::TextureOpModulate;d->ts[0][storm_render::StageColorArg1]=storm_render::textureArg::diffuse;d->ts[0][storm_render::StageColorArg2]=storm_render::textureArg::texture;d->ts[0][storm_render::StageAlphaOp]=storm_render::TextureOpModulate;d->ts[0][storm_render::StageAlphaArg1]=storm_render::textureArg::texture;d->ts[0][storm_render::StageAlphaArg2]=storm_render::textureArg::diffuse;d->ts[1][storm_render::StageColorOp]=storm_render::TextureOpDisable;d->ts[1][storm_render::StageAlphaOp]=storm_render::TextureOpDisable;
 memcpy(d->vertexConstants,constants,constantCount*sizeof(float));bool ok=d->drawGrass(static_cast<const BridgeGrass*>(instances),count);
 d->invalidatePreparedStages();d->rs[storm_render::RenderAlphaTest]=oldTest;d->rs[storm_render::RenderAlphaReference]=oldRef;d->rs[storm_render::RenderBlend]=oldBlend;d->rs[storm_render::RenderSourceBlend]=oldSrc;d->rs[storm_render::RenderDestinationBlend]=oldDst;d->rs[storm_render::RenderCullMode]=oldCull;d->ts[0][storm_render::StageColorOp]=oldColorOp;d->ts[0][storm_render::StageColorArg1]=oldColorArg1;d->ts[0][storm_render::StageColorArg2]=oldColorArg2;d->ts[0][storm_render::StageAlphaOp]=oldAlphaOp;d->ts[0][storm_render::StageAlphaArg1]=oldAlphaArg1;d->ts[0][storm_render::StageAlphaArg2]=oldAlphaArg2;d->ts[1][storm_render::StageColorOp]=oldStage1ColorOp;d->ts[1][storm_render::StageAlphaOp]=oldStage1AlphaOp;return ok;
}
extern "C" void StormMetalQueueFlashLight(void*pointer,const float*center,float size,float age,float seed){
 if(!pointer||!center||age>=storm_metal::EffectLighting::longPulse)return;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->modernLighting)d->flashCues.push_back({{center[0],center[1],center[2]},size,age,seed});
}
extern "C" void StormMetalMissileVfxTick(void*pointer,uint64_t sea,float dt){
 if(!pointer||!sea)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->missileVfxSea!=sea){d->missileVfx.clear();d->clusterImpacts.clear();d->clusterImpactFallbacks.clear();d->nuclearBlasts.clear();d->flashCues.clear();d->missileVfxSea=sea;d->missileVfxTicked=false;}
 if(!d->missileVfxTicked){
  d->missileVfx.beginFrame(dt);
  if(std::isfinite(dt)&&dt>0.f){for(auto &impact:d->clusterImpacts)impact.age+=dt;std::erase_if(d->clusterImpacts,[](const auto &impact){return impact.age>=storm_metal::clusterImpactLife(impact.warhead);});}
  d->missileVfxTicked=true;
 }
}
extern "C" bool StormMetalClusterImpact(void*pointer,const float*position,const float*direction,unsigned surface,float radius,unsigned warhead){
 if(!pointer||!position||!direction||surface>4||warhead<1||(warhead>4&&warhead!=storm_metal::thermobaricWarhead&&warhead!=storm_metal::tandemWarhead&&warhead!=storm_metal::focusedContactStyle)||!std::isfinite(radius)||radius<=0.f)return false;
 for(unsigned i=0;i<3;i++)if(!std::isfinite(position[i])||!std::isfinite(direction[i]))return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->shipFireSceneClosed||d->hudSceneSnapshotReady)return false;
 simd_float3 incoming={direction[0],direction[1],direction[2]};float length=simd_length(incoming);
 if(!std::isfinite(length)||length<1.e-5f||!d->prepareClusterImpacts())return false;
 const simd_float3 pos={position[0],position[1],position[2]};
 const simd_float3 dir=incoming/length;
 const size_t maxActiveClusterImpacts=storm_metal::activeVisualEffectBudget().clusterImpactLimit();
 const bool isFocused=(warhead==storm_metal::focusedContactStyle);
 const bool isThermo=(warhead==storm_metal::thermobaricWarhead);
 if(!isFocused){
  for(auto &existing:d->clusterImpacts){
   if(existing.surface!=surface)continue;
   const bool exFocused=(existing.warhead==storm_metal::focusedContactStyle);
   const bool exThermo=(existing.warhead==storm_metal::thermobaricWarhead);
   if(exFocused||exThermo!=isThermo||existing.age>=0.75f||existing.mergeCount>=2)continue;
   const float mergeDist=0.45f*std::max(existing.baseRadius,radius);
   if(simd_length_squared(existing.position-pos)<=mergeDist*mergeDist){
    const float w=1.f/float(existing.mergeCount+2u);
    existing.position=existing.position*(1.f-w)+pos*w;
    const auto merged=existing.direction*(1.f-w)+dir*w;
    if(simd_length_squared(merged)>1.e-8f)existing.direction=simd_normalize(merged);
    existing.age=std::min(existing.age,0.08f);
    existing.radius=std::min(existing.baseRadius*1.45f,std::max(existing.radius,radius*1.12f));
    ++existing.mergeCount;
    return true;
   }
  }
  if(maxActiveClusterImpacts!=0&&d->clusterImpacts.size()>=maxActiveClusterImpacts){
   // Never evict an active explosion/impact; reject new arrivals under finite budgets.
   return false;
  }
 }
 d->clusterImpacts.push_back({pos,dir,0.f,float(++d->clusterImpactSerial%4096u),radius,radius,surface,warhead,0u});
 return true;
}
extern "C" void StormMetalClusterImpactCapture(void*pointer){
 if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->captureClusterImpactCamera();
}
extern "C" void StormMetalPreloadSeaImpacts(void*pointer){
 if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginClusterImpactPreload();
}
extern "C" bool StormMetalClusterImpactTakeFallback(void*pointer,float*position,unsigned*surface,unsigned*warhead){
 if(!pointer||!position||!surface||!warhead)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->clusterImpactFallbacks.empty())return false;const auto impact=d->clusterImpactFallbacks.back();d->clusterImpactFallbacks.pop_back();
 position[0]=impact.position.x;position[1]=impact.position.y;position[2]=impact.position.z;*surface=impact.surface;*warhead=impact.warhead;return true;
}
extern "C" void StormMetalMissileVfxBurst(void*pointer,const float*position,unsigned type){
 if(!pointer||!position||type>7)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.burst({position[0],position[1],position[2]},static_cast<storm_metal::MissileVfxType>(type));
}
extern "C" void StormMetalMissileVfxContactFlash(void*pointer,const float*position,unsigned type){
 if(!pointer||!position||type>7)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.burstFlash({position[0],position[1],position[2]},static_cast<storm_metal::MissileVfxType>(type));
}
extern "C" void StormMetalMissileWaterSplash(void*pointer,const float*position,const float*direction,float scale){
 if(!pointer||!position||!direction||!std::isfinite(scale)||scale<=0.f)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.waterSplash({position[0],position[1],position[2]},{direction[0],direction[1],direction[2]},scale);
}
extern "C" void StormMetalMissileVfxObservedSegment(void*pointer,const float*from,const float*to,float dt,float endLag,unsigned type){
 if(!pointer||!from||!to||type>8)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.emitSegment({from[0],from[1],from[2]},{to[0],to[1],to[2]},dt,static_cast<storm_metal::MissileVfxType>(type),endLag);
}
extern "C" void StormMetalMissileVfxSegment(void*pointer,const float*from,const float*to,float dt,unsigned type){
 StormMetalMissileVfxObservedSegment(pointer,from,to,dt,0.f,type);
}
extern "C" bool StormMetalMissileVfxCapture(void*pointer){
 if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->target!=d->back||d->zbuffer!=d->depth||!d->depth||!d->sceneDepthReady||d->landShadow.prepass.inPass||d->vp.MinZ!=0.f||d->vp.MaxZ!=1.f||!d->missileVfxTicked||!d->missileVfx.hasVisible())return false;
 std::memcpy(&d->missileVfxView,&d->matrices[storm_render::TransformView],sizeof(simd_float4x4));d->missileVfxProjection=d->physicalProjection();
 if(std::abs(d->missileVfxProjection.columns[2].w)<1.e-6f||std::abs(d->missileVfxProjection.columns[3].w)>1.e-6f)return false;
 if(!d->prepareMissileVfxAtlas()||!d->sceneColor()||!d->sceneDepth()||d->sceneColor().sampleCount!=1||d->sceneDepth().sampleCount!=1||!d->missileVfx.ready(d->metal,d->sceneColor().pixelFormat,d->sceneDepth().pixelFormat))return false;
 d->missileVfxOrigin=d->landShadow.worldOrigin;d->missileVfxViewport=d->rasterViewport(MTLViewport{double(d->vp.X),double(d->vp.Y),double(d->vp.Width),double(d->vp.Height),0,1});d->missileVfxCameraValid=true;return true;
}
extern "C" void StormMetalMissileVfxMotor(void*pointer,const float*tail,const float*direction,unsigned type,float phase){
 if(!pointer||!tail||!direction||type>9)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.motor({tail[0],tail[1],tail[2]},{direction[0],direction[1],direction[2]},static_cast<storm_metal::MissileVfxType>(type),phase);
}
extern "C" void StormMetalMissileVfxMotorThrottle(void*pointer,const float*tail,const float*direction,float throttle,float phase){
 if(!pointer||!tail||!direction)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.motor({tail[0],tail[1],tail[2]},{direction[0],direction[1],direction[2]},storm_metal::MissileVfxType::Kalibr,phase,throttle);
}
extern "C" void StormMetalMissileVfxShock(void*pointer,const float*head,const float*direction,float speed,float heat,float bodyRadius,float altitude){
 if(!pointer||!head||!direction)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.motor({head[0],head[1],head[2]},{direction[0],direction[1],direction[2]},storm_metal::MissileVfxType::ShockCone,speed,heat,1,0,{0,0,0},-1.f,0.f,bodyRadius,altitude);
}
extern "C" void StormMetalMissileVfxMotorBend(void*pointer,const float*tail,const float*direction,const float*bend,unsigned type,float phase,float speed,float motorAge,float throttle){
 if(!pointer||!tail||!direction||!bend||type>9)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.motor({tail[0],tail[1],tail[2]},{direction[0],direction[1],direction[2]},static_cast<storm_metal::MissileVfxType>(type),phase,throttle,1,0,{bend[0],bend[1],bend[2]},speed,motorAge);
}
extern "C" void StormMetalMissileVfxReentry(void*pointer,const float*head,const float*direction,float speed,float heat,unsigned style,unsigned seed,float bodyLength,float bodyRadius){
 if(!pointer||!head||!direction)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.reentry({head[0],head[1],head[2]},{direction[0],direction[1],direction[2]},speed,heat,style,seed,bodyLength,bodyRadius);
}
extern "C" void StormMetalMissileVfxDivert(void*pointer,const float*position,const float*direction,float intensity,float phase){
 if(!pointer||!position||!direction)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->missileVfx.divert({position[0],position[1],position[2]},{direction[0],direction[1],direction[2]},intensity,phase);
}
extern "C" void StormMetalDrawPhonkNuclearBlast(void*pointer,const float*center,float radius,float age,float seed,float pressureFront,float pressureLife,bool light,unsigned smokeSurface,float stemFloor){
 if(!pointer||!center)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->target!=d->back||d->zbuffer!=d->depth||!d->depth||!d->sceneDepthReady||d->shipFireSceneClosed||d->hudSceneSnapshotReady||d->landShadow.prepass.inPass||
    d->vp.MinZ!=0.f||d->vp.MaxZ!=1.f)return;
 simd_float4x4 view,projection;std::memcpy(&view,&d->matrices[storm_render::TransformView],sizeof(view));
 projection=d->physicalProjection();
 if(std::abs(projection.columns[2].w)<1.e-6f||std::abs(projection.columns[3].w)>1.e-6f)return;
 const auto viewport=d->rasterViewport(MTLViewport{double(d->vp.X),double(d->vp.Y),double(d->vp.Width),double(d->vp.Height),0,1});
 d->nuclearBlasts.push_back({{center[0],center[1],center[2]},radius,radius,age,seed,pressureFront,pressureLife,light,smokeSurface,stemFloor,view,projection,d->landShadow.worldOrigin,viewport});
}
extern "C" void StormMetalDrawParticleSprites(void*pointer,const BridgeSprite*sprites,size_t count,uint32_t plane,uint32_t blend){if(!pointer||(!sprites&&count)||plane>1||blend>1)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));uint32_t oldBlend=d->rs[storm_render::RenderBlend],oldSrc=d->rs[storm_render::RenderSourceBlend],oldDst=d->rs[storm_render::RenderDestinationBlend],oldCull=d->rs[storm_render::RenderCullMode],oldZWrite=d->rs[storm_render::RenderDepthWrite];d->rs[storm_render::RenderBlend]=true;d->rs[storm_render::RenderDepthWrite]=false;d->rs[storm_render::RenderSourceBlend]=blend?storm_render::BlendOne:storm_render::BlendSourceAlpha;d->rs[storm_render::RenderDestinationBlend]=storm_render::BlendInverseSourceAlpha;d->rs[storm_render::RenderCullMode]=storm_render::CullNone;d->drawBridge(sprites,count*sizeof(*sprites),count*6,@"bridge_sprite_vs",3+blend,plane);d->rs[storm_render::RenderBlend]=oldBlend;d->rs[storm_render::RenderDepthWrite]=oldZWrite;d->rs[storm_render::RenderSourceBlend]=oldSrc;d->rs[storm_render::RenderDestinationBlend]=oldDst;d->rs[storm_render::RenderCullMode]=oldCull;}
extern "C" void StormMetalDrawAdvancedParticles(void*pointer,const BridgeAdvanced*particles,size_t count,uint32_t blend){if(!pointer||(!particles&&count)||blend>1)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));uint32_t oldBlend=d->rs[storm_render::RenderBlend],oldSrc=d->rs[storm_render::RenderSourceBlend],oldDst=d->rs[storm_render::RenderDestinationBlend],oldCull=d->rs[storm_render::RenderCullMode],oldZWrite=d->rs[storm_render::RenderDepthWrite];d->rs[storm_render::RenderBlend]=true;d->rs[storm_render::RenderDepthWrite]=false;d->rs[storm_render::RenderSourceBlend]=blend?storm_render::BlendOne:storm_render::BlendSourceAlpha;d->rs[storm_render::RenderDestinationBlend]=storm_render::BlendInverseSourceAlpha;d->rs[storm_render::RenderCullMode]=storm_render::CullNone;d->drawAdvancedBillboards(particles,count,blend);d->rs[storm_render::RenderBlend]=oldBlend;d->rs[storm_render::RenderDepthWrite]=oldZWrite;d->rs[storm_render::RenderSourceBlend]=oldSrc;d->rs[storm_render::RenderDestinationBlend]=oldDst;d->rs[storm_render::RenderCullMode]=oldCull;}
extern "C" bool StormMetalDrawCompactPrimitive(void*pointer,uint32_t primitiveType,uint32_t compactFVF,uint32_t primitiveCount,const void*vertices,uint32_t vertexStride){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawCompact(static_cast<storm_render::Primitive>(primitiveType),compactFVF,primitiveCount,vertices,vertexStride);}
extern "C" bool StormMetalDrawWorldColorTriangles(void*pointer,const StormMetalWorldColorVertex*vertices,uint32_t vertexCount){
 if(!pointer||!vertices||!vertexCount||vertexCount%3)return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 struct BindingScope{
  Device&device;storm_render::Program*vertex;storm_render::Program*fragment;Declaration*layout;
  explicit BindingScope(Device&value):device(value),vertex(value.vertexShader),fragment(value.pixelShader),layout(value.declaration){device.vertexShader=nullptr;device.pixelShader=nullptr;device.declaration=nullptr;}
  ~BindingScope(){device.vertexShader=vertex;device.pixelShader=fragment;device.declaration=layout;}
 }binding(*d);
 return d->drawCompact(storm_render::PrimitiveTriangleList,storm_render::vertexFormat::xyz|storm_render::vertexFormat::diffuse,vertexCount/3,vertices,sizeof(StormMetalWorldColorVertex));
}
extern "C" bool StormMetalDrawCompactIndexedPrimitive(void*pointer,uint32_t primitiveType,uint32_t minimum,uint32_t vertexCount,uint32_t primitiveCount,const void*indices,uint32_t indexFormat,const void*vertices,uint32_t vertexStride){return pointer&&indices&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawCompact(static_cast<storm_render::Primitive>(primitiveType),static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->fvf,primitiveCount,vertices,vertexStride,indices,static_cast<storm_render::IndexFormat>(indexFormat),minimum,vertexCount);}
extern "C" void StormMetalSetAimEnabled(void*pointer,bool enabled){if(pointer){auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(!enabled)d->aimModelScope={};d->aimVolume.setEnabled(enabled);}}
extern "C" bool StormMetalBeginAimOwnShip(void*pointer){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(d->interfaceBackSceneActive){fprintf(stderr,"[StormMetal] player ship render clears stale InterfaceBackScene domain\n");StormMetalLandLocation(pointer,false);}return d->beginAimReceiver(0);}
extern "C" void StormMetalEndAimOwnShip(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endAimReceiver(0);}
extern "C" bool StormMetalBeginAimWater(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginAimReceiver(1);}
extern "C" void StormMetalEndAimWater(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endAimReceiver(1);}
extern "C" void StormMetalSetAimRenderedReceivers(void*pointer,const storm::sea_ai::manual_aim::AimRenderedReceiver*receivers,uint32_t count){if(pointer){auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->aimModelScope={};d->aimVolume.setReceivers(receivers,count);}}
extern "C" bool StormMetalBeginAimModel(void*pointer,uint64_t modelId){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginAimModel(modelId);}
extern "C" bool StormMetalBeginRainBody(void*pointer,float film,float absorbed) {
 if(!pointer||!storm_metal::shipDeckSurfaceEnabled())return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 // Absorption belongs to the actor, not the selected lighting profile.
 if(d->target!=d->back||d->zbuffer!=d->depth||d->landShadow.prepass.inPass||
    d->offscreenPointCasterDepth||d->interfaceBackSceneActive||d->rainBody.x||d->rainBody.y)return false;
 d->rainBody={film,absorbed,0,0};return true;
}
extern "C" void StormMetalEndRainBody(void*pointer) {
 if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->rainBody={};
}
extern "C" bool StormMetalBeginShipDeckSurface(void*pointer,const float*world,const char*model,const storm::ship::deck_wetness::Patch*patches,uint32_t count,
                                            const storm::ship::deck_wetness::RainSurface*rain,float waterline){
 if(!pointer)return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 const bool rainActive=rain&&rain->invX>0.f&&rain->invZ>0.f&&(rain->liquid>0.f||rain->damp>0.f);
 // Legacy lighting keeps its original dry deck and only admits a real
 // surface film or retained moisture. Modern lighting keeps its grain/spray.
 const bool bound=storm_metal::shipDeckSurfaceEnabled()&&(d->modernLighting||rainActive)&&d->worldColorTarget()&&
        d->shipDeck.begin(world,model,d->modernLighting?patches:nullptr,d->modernLighting?count:0,rain,d->modernLighting,waterline);
 if(bound&&d->target==d->back&&rainActive&&d->deckFilmFrame!=d->captureTick){
  d->tourFilm=rain->liquid;d->tourDamp=rain->damp;d->deckFilmFrame=d->captureTick;
 }
 return bound;
}
extern "C" void StormMetalEndShipDeckSurface(void*pointer){
 if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->shipDeck.end();
}
extern "C" bool StormMetalBeginAimRigging(void*pointer,uint64_t modelId){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginAimModel(modelId,true);}
extern "C" bool StormMetalSetRiggingDraw(void*pointer,bool active){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const bool previous=d->riggingMaterialDraw;d->riggingMaterialDraw=active;return previous;}
extern "C" void StormMetalEndAimModel(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endAimModel();}
extern "C" bool StormMetalDrawAimVolume(void*pointer,const storm::sea_ai::manual_aim::AimVolumeSection*sections,uint32_t sectionCount,
    const storm::sea_ai::manual_aim::AimVolumePlane*planes,uint32_t planeCount,
    const storm::sea_ai::manual_aim::AimVolumeRelationVertex*relationVertices,uint32_t relationVertexCount,
    const storm::sea_ai::manual_aim::AimWaterContactVertex*waterVertices,uint32_t waterVertexCount,
    const storm::sea_ai::manual_aim::AimContactSection*contactSections,uint32_t contactSectionCount,
    const storm::sea_ai::manual_aim::AimContactTriangle*contactTriangles,uint32_t contactTriangleCount,const float*axis,const float*lateral,const float*up,float readiness,bool smoothContact){
 return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawAimVolume(sections,sectionCount,planes,planeCount,relationVertices,relationVertexCount,waterVertices,waterVertexCount,contactSections,contactSectionCount,contactTriangles,contactTriangleCount,axis,lateral,up,readiness,smoothContact);
}
extern "C" bool StormMetalDrawGlyphInstances(void*pointer,const BridgeGlyph*glyphs,uint32_t count,float z,float rhw){return pointer&&(!count||glyphs)&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawBridge(glyphs,size_t(count)*sizeof(*glyphs),size_t(count)*6,@"bridge_glyph_vs",7,0,{z,rhw,0,0});}
extern "C" unsigned StormMetalBeginWdmModel(void*pointer,unsigned role){if(!pointer||!storm::metal::world_map::validRole(role))return 0;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));unsigned previous=d->worldMapModelRole;d->worldMapModelRole=role;return previous;}
extern "C" void StormMetalEndWdmModel(void*pointer,unsigned previousRole){if(!pointer||!storm::metal::world_map::validRole(previousRole))return;static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->worldMapModelRole=previousRole;}
extern "C" bool StormMetalDrawWdmScreenRects(void*pointer,const BridgeScreenRect*rects,uint32_t count,const char*technique){return pointer&&technique&&(!count||rects)&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawBridge(rects,size_t(count)*sizeof(*rects),size_t(count)*6,@"bridge_screen_vs",8);}
extern "C" bool StormMetalDrawWdmQuad(void*pointer,const BridgeQuad&quad,const char*technique){if(!pointer||!technique)return false;const bool forecastRain=std::strcmp(technique,"WdmRain")==0;return static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawBridge(&quad,sizeof(quad),6,@"bridge_quad_vs",forecastRain?19:9,0,{0,0,0,0},MTLPrimitiveTypeTriangle,forecastRain?@"worldmap_rain_veil_fs":@"fs");}
extern "C" bool StormMetalDrawWdmDangerDisc(void*pointer,const BridgeDisc&disc,const char*technique){return pointer&&technique&&disc.radius>0&&disc.segments>=3&&disc.segments<=4096&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawBridge(&disc,sizeof(disc),size_t(disc.segments)*3,@"bridge_disc_vs",10);}
extern "C" bool StormMetalDrawWdmShipWake(void*pointer,const BridgeWake&wake,const char*technique){if(!pointer||!technique||!wake.centerline||wake.points<2||wake.points>4096)return false;return static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->drawBridge(wake.centerline,size_t(wake.points)*16,size_t(wake.points)*2,@"bridge_wake_vs",11,wake.points,{wake.y,wake.baseV,wake.alpha,wake.speedScale},MTLPrimitiveTypeTriangleStrip);}
extern "C" bool StormMetalDrawWdmOcean(void*pointer,const BridgeOceanVertex*vertices,uint32_t vertexCount,const BridgeOceanParams&params){
 if(!pointer||!vertices||!params.cellsX||!params.cellsZ||params.cellsX>512||params.cellsZ>512)return false;
 const uint32_t required=(params.cellsX+1u)*(params.cellsZ+1u);
 if(vertexCount<required)return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(!d->library)return false;
 auto slice=d->submissionBuffer(vertices,size_t(required)*sizeof(BridgeOceanVertex));
 if(!slice.buffer)return false;
 if(storm_render::failed(d->applyState(0x8000ull+24ull+(params.passMode&1u),d->library,@"worldmap_ocean_vs",@"worldmap_ocean_fs")))return false;
 Uniform u=d->prepareFixedFunction();
 for(int i=0;i<8;i++){auto*texture=d->boundTextures[i].flat;d->bindMaterialTexture(texture?texture->gpu():nil,i);d->bindMaterialSampler(d->samplerFor(i),i);}
 d->bindVertexBuffer0(slice.buffer,slice.offset);
 d->bindFixedFunction(u);
 [d->encoder setVertexBytes:&params length:sizeof(params) atIndex:2];
 [d->encoder setFragmentBytes:&params length:sizeof(params) atIndex:2];
 const NSUInteger drawVerts=size_t(params.cellsX)*size_t(params.cellsZ)*6u;
 [d->encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:drawVerts];
 if(d->profile.enabled){++d->profile.draws;d->profile.vertices+=drawVerts;}
 return true;
}
storm_render::Result storm_render::createMetalDevice(void*window,const Presentation*presentation,storm_render::Device**out){
 if(!out)return result::invalidCall;*out=nullptr;
 if(!window||!presentation||!presentation->width||!presentation->height)return result::invalidCall;
 // Imported screen_bpp is not the Metal drawable format. Initial creation
 // always uses RGBA8, including the engine's historical R5G6B5 default.
 auto*device=new ::Device(window,presentation);
 if(!device->metal||!device->queue||!device->library||!device->back||!device->back->gpu){device->Release();return result::failure;}
 *out=device;return result::ok;
}
storm_render::Result storm_render::importProgram(ProgramStage stage,const uint32_t*asset,Program**out){
 if(!out)return result::invalidCall;*out=nullptr;if(!asset)return result::invalidCall;
 ProgramKind kind=ProgramKind::None;
 if(stage==ProgramStage::Vertex){
  kind=ProgramKind(uint32_t(identifySeaVertexShader(asset)));
  if(identifyParticlesVertexShader(asset))kind=ProgramKind::Particles;
  else if(identifyCausticVertexShader(asset))kind=ProgramKind::Caustic;
  else if(identifyLandVertexShader(asset)==LandShaderKind::Grass)kind=ProgramKind::Grass;
  else if(identifyLandVertexShader(asset)==LandShaderKind::Worldmap)kind=ProgramKind::Worldmap;
 }else if(stage==ProgramStage::Fragment){
  kind=ProgramKind(uint32_t(identifySeaPixelShader(asset)));
  if(identifyParticlesPixelShader(asset))kind=ProgramKind::Particles;
  else if(identifyCausticPixelShader(asset))kind=ProgramKind::Caustic;
  else if(identifyPostprocessPixelShader(asset))kind=ProgramKind::Postprocess;
 }else return result::invalidCall;
 if(kind==ProgramKind::None)return unsupported("unported imported program");
 *out=new Program(stage,kind);return result::ok;
}
extern "C" void storm_metal_label_texture(storm_render::BaseTexture*resource,const char*name){auto*texture=asTexture(resource);if(!texture||!name)return;texture->diagnosticLabel=name;texture->reliefHeight=storm_metal::terrainReliefHeight(name);texture->antiTiling=storm_metal::anti_tiling::kindForLabel(name)==storm_metal::anti_tiling::Kind::naturalDiffuse;texture->clampBackdropV=storm_metal::texture_edges::clampBackdropV(name);texture->islandFoliage=storm_metal::texture_edges::islandFoliage(name);texture->restoreFoliageMipCoverage();texture->weatherWaterEffect=storm_weather_surface::isWaterEffectTexture(name);std::string value(name);for(char&c:value)c=char(std::toupper(static_cast<unsigned char>(c)));if(value.find("ROCKA2.TGA")!=std::string::npos)texture->rockK2Variant=1;else if(value.find("ROCKB2.TGA")!=std::string::npos)texture->rockK2Variant=2;else if(value.find("ROCKC2.TGA")!=std::string::npos)texture->rockK2Variant=3;}
// Model loading starts a new location-owned aperture catalog. Frame refreshes
// retain those meshes but must not retain transient locator submissions.
extern "C" void StormMetalResetLightShaftOpenings(void*pointer){if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->lightShaftAuthored.clear();d->lightShaftMeshes.clear();}
extern "C" void StormMetalBeginLightShaftOpenings(void*pointer){if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->lightShaftMeshes=d->lightShaftAuthored;}
extern "C" bool StormMetalLightShaftOpening(void*pointer,uint64_t authoredId,const float*center,const float*right,const float*up,float halfWidth,float halfHeight){
 if(!pointer||!authoredId||!center||!right||!up||!std::isfinite(halfWidth)||!std::isfinite(halfHeight)||halfWidth<=0||halfHeight<=0)return false;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));storm_metal::LightShaftOpening opening{};opening.authoredId=authoredId;opening.center={center[0],center[1],center[2]};opening.right={right[0],right[1],right[2]};opening.up={up[0],up[1],up[2]};opening.halfWidth=halfWidth;opening.halfHeight=halfHeight;if(simd_length(opening.right)<.001f||simd_length(opening.up)<.001f)return false;
 // An authored id owns every rectangle derived from it; publishing the id again replaces the whole set.
 auto publish=[&](std::vector<storm_metal::LightShaftOpening>&slots){slots.erase(std::remove_if(slots.begin(),slots.end(),[&](const storm_metal::LightShaftOpening&slot){return slot.authoredId==authoredId;}),slots.end());if(slots.size()<storm_metal::lightShaftOpeningLimit)slots.push_back(opening);};
 publish(d->lightShaftMeshes);if(d->lightShaftMeshes.size()==1)fprintf(stderr,"[StormMetal] authored light shaft openings active\n");return true;
}
extern "C" bool StormMetalLightShaftMesh(void*pointer,uint64_t authoredId,const float*positions,uint32_t vertexCount,const uint16_t*indices,uint32_t indexCount){
 if(!pointer||!authoredId||!positions||!indices||vertexCount<3||vertexCount>65535||indexCount<3||indexCount%3||indexCount>65536)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));for(size_t i=0;i<size_t(vertexCount)*3;i++)if(!std::isfinite(positions[i]))return false;for(uint32_t i=0;i<indexCount;i++)if(indices[i]>=vertexCount)return false;
 // One aperture per authored opening, never one box per whole object: a LocationWindows object
 // groups the glass of several windows, and its box is the size of the building.
 storm_metal::ShaftAperture apertures[storm_metal::lightShaftOpeningLimit];
 const unsigned apertureCount=storm_metal::deriveShaftApertures(positions,vertexCount,indices,indexCount,apertures,storm_metal::lightShaftOpeningLimit);
 if(!apertureCount)return false;
 auto publish=[&](std::vector<storm_metal::LightShaftOpening>&slots){slots.erase(std::remove_if(slots.begin(),slots.end(),[&](const storm_metal::LightShaftOpening&slot){return slot.authoredId==authoredId;}),slots.end());unsigned added=0;for(unsigned i=0;i<apertureCount&&slots.size()<storm_metal::lightShaftOpeningLimit;i++){storm_metal::LightShaftOpening opening{};opening.authoredId=authoredId;opening.center=apertures[i].center;opening.right=apertures[i].right;opening.up=apertures[i].up;opening.halfWidth=apertures[i].halfWidth;opening.halfHeight=apertures[i].halfHeight;if(simd_length(opening.right)<.001f||simd_length(opening.up)<.001f)continue;slots.push_back(opening);++added;}return added;};
 if(!publish(d->lightShaftAuthored))return false;
 publish(d->lightShaftMeshes);return true;
}
extern "C" uint64_t StormMetalLightShaftFrames(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->lightShafts.encodedFrames():0;}
extern "C" unsigned StormMetalLightShaftTier(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->lightShafts.budget().tier():0;}
extern "C" unsigned StormMetalLightShaftMeshCount(void*pointer){return pointer?unsigned(static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->lightShaftMeshes.size()):0;}
void storm_render::markSceneBoundary(storm_render::Device*context,SceneBoundary boundary){if(!context)return;auto*device=static_cast<::Device*>(context);if(boundary==SceneBoundary::Effects){device->resolveTraversalShadow();device->flushShipFire();}else{
  const bool first=!device->sceneHudBoundaryCrossed;
  if(first&&device->festival)device->festival->draw(*device,device->festival->tick());
  device->markSceneHudBoundary();
  if(first&&device->sceneHudBoundaryCrossed)device->captureBackbuffer(true);
 }
}
void storm_render::markSceneBoundary(SceneBoundary boundary){markSceneBoundary(::markerDevice,boundary);}
extern "C" bool StormMetalSceneHudSnapshotReady(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->hudSceneSnapshotReady;}
extern "C" uint64_t StormMetalCinematicPostFXFrames(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->cinematicPostFXFrames:0;}
extern "C" bool StormMetalBeginDynamicSky(void*pointer,float hour,float deltaSeconds,float cloudCoverage,float cloudDensity,float windAngle,float windSpeed,float legacyTextureBlend,float sunX,float sunY,float sunZ,uint32_t fogColor){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginDynamicSky(hour,deltaSeconds,cloudCoverage,cloudDensity,windAngle,windSpeed,legacyTextureBlend,sunX,sunY,sunZ,fogColor);}
extern "C" bool StormMetalPrepareDynamicSky(void*pointer,float hour,float deltaSeconds,float cloudCoverage,float cloudDensity,float windAngle,float windSpeed,float legacyTextureBlend,float sunX,float sunY,float sunZ,uint32_t fogColor){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const bool previous=d->dynamicSkyActive;const bool ready=d->beginDynamicSky(hour,deltaSeconds,cloudCoverage,cloudDensity,windAngle,windSpeed,legacyTextureBlend,sunX,sunY,sunZ,fogColor);d->dynamicSkyActive=previous&&ready;return ready;}
extern "C" void StormMetalEndDynamicSky(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endDynamicSky();}
extern "C" bool StormMetalDynamicSkyActive(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->dynamicSkyActive;}
extern "C" void StormMetalSetAuthoredSky(void*pointer,float blend,bool present,float amount,bool seaHorizon){if(pointer){auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->authoredSky={std::clamp(blend,0.f,1.f),float(present),std::clamp(amount,0.f,1.f),float(seaHorizon&&d->target==d->back&&d->zbuffer==d->depth)};}}
extern "C" bool StormMetalWantsSeaFill(void*pointer){
 if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 return d->wantsSeaFill()||(d->modernLighting&&storm_metal::shipDeckSurfaceEnabled());
}
extern "C" void StormMetalSetSeaFill(void*pointer,const storm_metal::AuthoredSeaFill* fill,uint32_t weatherAmbient){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->setSeaFill(fill,weatherAmbient);}
extern "C" void StormMetalSetAuthoredSkyFog(void*pointer,void*const*sources,float amount,float rotation,const storm_metal::AuthoredAir* air){
 if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->setAuthoredSkyFog(sources,amount,rotation,air);
}
extern "C" void StormMetalPublishSeaCamera(void*pointer,float depth){
 if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(d->target!=d->back||d->zbuffer!=d->depth||d->landShadow.prepass.inPass||!std::isfinite(depth)||d->vp.MinZ!=0.f||d->vp.MaxZ!=1.f||!d->vp.Width||!d->vp.Height)return;
 d->underwaterMedium.request(d->metal,d->displaySceneColor().pixelFormat);
 if(depth>0.f){simd_float4x4 view,projection=d->physicalProjection();memcpy(&view,&d->matrices[storm_render::TransformView],64);
 d->underwaterUniforms.depthConvention={float(d->reverseSceneDepth()),0,0,0};d->underwaterUniforms.inverseView=simd_inverse(view);d->underwaterUniforms.inverseProjection=simd_inverse(projection);d->underwaterUniforms.viewport=d->screenViewport();
 const auto field=d->surfaceLight();
 simd_float3 sunDir={0.3f,0.8f,0.5f};float sunEnergy=0.f;
 for(unsigned i=0;i<8;++i)if(d->enabled[i]&&d->lights[i].Type==storm_render::LightKind::Directional){
  const auto&l=d->lights[i];simd_float3 toSun={-l.Direction.x,-l.Direction.y,-l.Direction.z};
  if(simd_length_squared(toSun)>1.e-6f){
   sunDir=simd_normalize(toSun);
   auto diff=simd_make_float3(l.Diffuse.r,l.Diffuse.g,l.Diffuse.b)*field.sunGain.xyz;
   sunEnergy=std::clamp(simd_dot(diff,simd_make_float3(.2126f,.7152f,.0722f)),0.f,1.5f);
   break;
  }
 }
 if(sunEnergy<=0.f&&d->cloudFieldCurrent()){
  const auto sdb=d->solarDirectionBlend();
  if(simd_length_squared(sdb.xyz)>1.e-6f){sunDir=simd_normalize(sdb.xyz);sunEnergy=std::clamp(sunDir.y*2.f,0.f,1.f);}
 }
 auto waterEnv=d->marineLight(field).incident;
 if(!field.sky&&!d->ambientAssigned&&!d->directionalAssigned)waterEnv={.65f,.65f,.65f};
 d->underwaterUniforms.lightDirection=simd_make_float4(sunDir,sunEnergy);
 d->underwaterUniforms.ambientColor=simd_make_float4(simd_clamp(waterEnv,0.05f,1.5f),1.f);
 if(!d->landShadow.locationActive&&d->begin()){
  if(auto pso=d->oceanFloor.pipeline(d->metal,d->encoderSamples,d->renderColor().pixelFormat,d->renderDepth()?d->renderDepth().pixelFormat:MTLPixelFormatDepth32Float)){
   if(auto ds=d->oceanFloor.depthState(d->reverseSceneDepth())){
    const auto camWorld=d->inverseViewForDraw(view).columns[3].xyz-d->landShadow.worldOrigin;
    const float step=storm_metal::OceanFloorRenderer::kGridStep;
    const float halfSpan=0.5f*float(storm_metal::OceanFloorRenderer::kGridCells)*step;
    const float snapX=std::floor(camWorld.x/step)*step-halfSpan;
    const float snapZ=std::floor(camWorld.z/step)*step-halfSpan;
    simd_float3 sunCol={};
    for(unsigned i=0;i<8;++i)if(d->enabled[i]&&d->lights[i].Type==storm_render::LightKind::Directional){
     sunCol=simd_make_float3(d->lights[i].Diffuse.r,d->lights[i].Diffuse.g,d->lights[i].Diffuse.b)*field.sunGain.xyz;
     break;
    }
    const float elapsed=std::chrono::duration<float>(std::chrono::steady_clock::now()-d->oceanFloorEpoch).count();
    id<MTLTexture> coastTex=d->oceanFloor.syncCoastTexture(d->metal);
    const auto &coast=storm_metal::oceanCoastState();
    const float coastInvSpan=1.f/(float(storm_metal::OceanCoastState::kSize)*storm_metal::OceanCoastState::kStep);
    const simd_float4 coastSpec=coast.valid
     ?simd_make_float4(coast.originX,coast.originZ,coastInvSpan,1.f)
     :simd_make_float4(0.f,0.f,0.f,0.f);
    storm_metal::OceanFloorUniforms u{
     simd_mul(projection,view),
     simd_make_float4(d->landShadow.worldOrigin,elapsed),
     simd_make_float4(snapX,snapZ,step,float(storm_metal::OceanFloorRenderer::kGridCells)),
     coastSpec,
     simd_make_float4(sunDir,sunEnergy),
     simd_make_float4(sunCol,1.f),
     d->underwaterUniforms.ambientColor
    };
    d->bindPipeline(pso);
    d->bindDepth(ds);
    d->bindCull(MTLCullModeNone);
    d->bindDepthBias(0.f,0.f);
    d->bindViewport(MTLViewport{double(d->vp.X),double(d->vp.Y),double(d->vp.Width),double(d->vp.Height),d->vp.MinZ,d->vp.MaxZ});
    if(coastTex)[d->encoder setVertexTexture:coastTex atIndex:0];
    if(auto samp=d->oceanFloor.coastSampler())[d->encoder setVertexSamplerState:samp atIndex:0];
    [d->encoder setVertexBytes:&u length:sizeof(u) atIndex:1];
    [d->encoder setFragmentBytes:&u length:sizeof(u) atIndex:1];
    const uint32_t vCount=storm_metal::OceanFloorRenderer::kGridCells*storm_metal::OceanFloorRenderer::kGridCells*6u;
    [d->encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:vCount];
    if(d->profile.enabled){++d->profile.draws;d->profile.vertices+=vCount;}
   }
  }
 }
 }
 storm::sea_camera_medium::publish(depth);
}
extern "C" bool StormMetalBeginSkyFog(void*pointer,uint32_t fogColor){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginSkyFog(fogColor);}
extern "C" void StormMetalEndSkyFog(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endSkyFog();}
extern "C" bool StormMetalSkyFogActive(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->skyFogActive;}
extern "C" bool StormMetalBeginSolarVisual(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginSolarVisual();}
extern "C" void StormMetalEndSolarVisual(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endSolarVisual();}
extern "C" bool StormMetalSolarVisualActive(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->solarVisualActive;}
extern "C" bool StormMetalBeginSolarShape(void*pointer,uint32_t shape,float halfSize,float distance){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->beginSolarShape(shape,halfSize,distance);}
extern "C" void StormMetalEndSolarShape(void*pointer){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->endSolarShape();}
extern "C" bool StormMetalCloudFieldCurrent(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->cloudFieldCurrent();}
extern "C" unsigned StormMetalBeginLandModel(void*pointer,unsigned role){if(!pointer)return 0;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));auto previous=d->landShadow.scope;d->landShadow.scope=role;return previous;}
extern "C" bool StormMetalSetGeometryEmitter(void*pointer,bool active){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const bool previous=d->authoredGeometryEmitter;d->authoredGeometryEmitter=active;return previous;}
extern "C" bool StormMetalGeometryEmitter(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->authoredGeometryEmitter;}
extern "C" bool StormMetalModernLighting(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->modernLighting;}
extern "C" unsigned StormMetalBeginSceneModel(void*pointer){if(!pointer)return 0;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));auto previous=d->landShadow.scope;if(!previous)d->landShadow.scope=2;return previous;}
extern "C" float StormMetalSetIslandHorizon(void*pointer,float range){if(!pointer)return 0.f;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const float previous=d->islandHorizon;d->islandHorizon=range;return previous;}
extern "C" bool StormMetalSetShipAuxiliaryDetail(void*pointer,bool visible){
 // Reject foreign device pointers without dereferencing them. The renderer's
 // marker owns the active native device; null/non-Metal consumers keep detail.
 if(!pointer||pointer!=static_cast<storm_render::Device*>(markerDevice))return true;
 auto&detail=markerDevice->landShadow.shipAuxiliaryDetail;const bool previous=detail;detail=visible;return previous;
}
extern "C" bool StormMetalBeginOffscreenPointCaster(void*pointer,const float*center,float radius){
 if(!pointer||!center)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(!d->landShadow.shipAuxiliaryDetail)return false;
 // Both node and submesh frustum rejects enter this capture-only scope.
 // At sea the same depth-writing materials feed the current sun maps, not
 // the persistent location lamp registry. Never collect reflection faces.
 if(!d->landShadow.locationActive){
  if(!d->landShadow.collecting()||d->landShadow.overBudget||d->target!=d->back||d->zbuffer!=d->depth||
     d->worldMapModelRole||d->interfaceBackSceneActive||d->hudSceneSnapshotReady)return false;
  if(!d->landShadow.intersectsSeaSunVolume(d->shadowCameraWorld(),simd_make_float3(center[0],center[1],center[2]),radius))return false;
  ++d->offscreenPointCasterDepth;return true;
 }
 if(!d->landShadow.locationLightingReady())return false;
 {
  const auto&frame=d->landShadow.prepass;
  if(!frame.pointCount&&!d->landShadow.pendingPoint.valid)return false;
  const simd_float3 c=simd_make_float3(center[0],center[1],center[2])+d->landShadow.worldOrigin;bool intersects=false;
  if(frame.pointCount){for(unsigned i=0;i<frame.pointCount;++i){const auto&p=frame.points[i];const float reach=p.range+std::max(radius,0.f);intersects|=simd_length_squared(p.position-c)<=reach*reach;}}
  else{for(unsigned i=0;i<d->lightingScene.authoredCount();++i){const auto&p=d->lightingScene.relativeLight(i,d->landShadow.worldOrigin).positionRange;const float reach=p.w+std::max(radius,0.f);intersects|=simd_length_squared(p.xyz-c)<=reach*reach;}}
  // Snapshot centers are absolute; camera rebasing cannot change admission.
  for(unsigned i=0;!intersects&&i<d->pointCasterInfluenceCount;++i){const auto&p=d->pointCasterInfluences[i];const float reach=p.w+std::max(radius,0.f);intersects=simd_length_squared(p.xyz-simd_make_float3(center[0],center[1],center[2]))<=reach*reach;}
  if(!intersects)return false;
 }
 ++d->offscreenPointCasterDepth;return true;
}
extern "C" void StormMetalEndOffscreenPointCaster(void*pointer){if(pointer){auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(d->offscreenPointCasterDepth)--d->offscreenPointCasterDepth;}}
extern "C" bool StormMetalBeginOffscreenLocalPointCaster(void*pointer,const float*center,float radius){
 if(!pointer||!center)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 simd_float4x4 world;std::memcpy(&world,&d->matrices[storm_render::TransformWorld],sizeof(world));
 const auto absolute=simd_mul(world,simd_make_float4(center[0],center[1],center[2],1.f)).xyz-d->landShadow.worldOrigin;
 const float scale=std::max({simd_length(world.columns[0].xyz),simd_length(world.columns[1].xyz),simd_length(world.columns[2].xyz)});
 const float position[]={absolute.x,absolute.y,absolute.z};return StormMetalBeginOffscreenPointCaster(pointer,position,radius*scale);
}
extern "C" void StormMetalSetWorldOrigin(void*pointer,const float*origin){if(pointer&&origin)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.worldOrigin={origin[0],origin[1],origin[2]};}
extern "C" void StormMetalSetAuthoredWorld(void*pointer,const float*world){
 if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->authoredWorldValid=false;
 if(!world)return;for(unsigned i=0;i<16;i++)if(!std::isfinite(world[i]))return;
 std::memcpy(&d->authoredWorld,world,sizeof(d->authoredWorld));d->authoredWorldValid=true;
}
extern "C" bool StormMetalGetAuthoredWorld(void*pointer,float*world){
 if(!pointer||!world)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(!d->authoredWorldValid)return false;
 std::memcpy(world,&d->authoredWorld,sizeof(d->authoredWorld));return true;
}
extern "C" void StormMetalRebaseWorld(void*pointer,const float*world){
 if(!pointer||!world)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const bool authored=d->authoredWorldValid;
 storm_render::Matrix matrix;std::memcpy(&matrix,world,sizeof(matrix));d->SetTransform(storm_render::TransformWorld,&matrix);d->authoredWorldValid=authored;
}
extern "C" void StormMetalLandInterior(void*pointer,bool indoor){if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->landShadow.indoor=indoor;if(!indoor)d->landShadow.roomClass=0;d->lightingScene.setDomain(indoor?storm_metal::LightingDomain::Interior:storm_metal::LightingDomain::Outdoor);}
extern "C" void StormMetalLandRoomClass(void*pointer,unsigned roomClass){if(!pointer)return;static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.roomClass=roomClass;}
extern "C" void StormMetalInterfaceBackScene(void*pointer,bool active){
 if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(active){if(d->interfaceBackSceneActive)return;d->interfaceBackSceneActive=true;d->landShadow.resetFrame();d->lightingScene.clearAuthoredLights();d->lightShaftMeshes.clear();d->landShadow.locationActive=true;d->landShadow.indoor=true;d->lightingScene.setDomain(storm_metal::LightingDomain::Interior);}
 else{if(!d->interfaceBackSceneActive)return;d->interfaceBackSceneActive=false;d->landShadow.locationActive=false;d->landShadow.indoor=false;d->lightingScene.setDomain(storm_metal::LightingDomain::Sea);d->lightingScene.clearAuthoredLights();d->landShadow.resetFrame();d->lightShaftMeshes.clear();}
}
extern "C" bool StormMetalSetDisplayColorRamp(void *pointer,const uint16_t *ramp){
 if(!pointer)return false;
 auto *device=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 if(ramp)std::copy_n(ramp,device->displayRamp.size(),device->displayRamp.begin());
 device->displayRampActive=ramp!=nullptr;
 return true;
}
extern "C" bool StormMetalSetMenuWindowRoom(void*pointer,bool active){
 if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 const bool previous=d->menuWindowRoomDraw;d->menuWindowRoomDraw=active;return previous;
}
extern "C" bool StormMetalInterfaceBackSceneActive(void*pointer){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));return d->interfaceBackSceneActive&&d->landShadow.locationActive&&d->landShadow.indoor;}
extern "C" bool StormMetalLandLightingReady(void*pointer){if(!pointer)return false;return static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.locationLightingReady();}
extern "C" bool StormMetalOutdoorSunShadowsReady(void*pointer){if(!pointer)return false;auto&l=static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow;return l.enabled&&l.locationActive&&!l.indoor&&l.prepass.finished&&!l.prepass.failed&&l.prepass.sunValid==3;}
extern "C" void StormMetalSetBakedStaticEnvironment(void*pointer,bool active){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.bakedStaticEnvironment=active;}
extern "C" bool StormMetalBakedStaticEnvironment(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.bakedStaticEnvironment;}
extern "C" bool StormMetalOutdoorPointShadowReady(void*pointer){if(!pointer)return false;auto&l=static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow;return l.enabled&&l.locationActive&&!l.indoor&&l.prepass.finished&&!l.prepass.failed&&l.prepass.pointValid&&l.prepass.pointCount==1;}
extern "C" void StormMetalShadowLamp(void*pointer,const storm_render::Light*light){if(!pointer||!light)return;auto&l=static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow;auto p=sm::relativeLightPosition({light->Position.x,light->Position.y,light->Position.z},l.worldOrigin);l.selectedLamp={{p.x,p.y,p.z,light->Range},{light->Diffuse.r,light->Diffuse.g,light->Diffuse.b,1},{light->Attenuation0,light->Attenuation1,light->Attenuation2,0}};l.selectedLampValid=light->Type==storm_render::LightKind::Point;}
extern "C" bool StormMetalBeginShadowFrame(void*pointer,uint64_t scene,uint64_t generation,const float*focus){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->pointCasterInfluenceCount=0;if(d->landShadow.prepass.scene!=scene)d->authoredWorldValid=false;return d->landShadow.beginFrame(scene,generation,focus);}
extern "C" void StormMetalBeginSceneLights(void*pointer){
 if(!pointer)return;
 auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));
 d->lightingScene.beginAuthoredLights();
 if(d->festival)d->festival->prepare(*d,d->festival->tick());
}
static bool publishSceneLight(void*pointer,uint64_t id,const storm_render::Light*light,float returnFraction){
 if(!pointer||!light||!id||light->Type!=storm_render::LightKind::Point||light->Range<=.1f)return false;
 auto&scene=static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->lightingScene;
 if(!scene.authoredCatalog())scene.beginAuthoredLights();
 storm_metal::SceneLight source{};
 source.type=uint32_t(storm_render::LightKind::Point);
 source.positionRange={light->Position.x,light->Position.y,light->Position.z,light->Range};
 source.diffuse={light->Diffuse.r,light->Diffuse.g,light->Diffuse.b,1};
 source.ambient={light->Ambient.r,light->Ambient.g,light->Ambient.b,1.f};
 source.returnFraction=returnFraction;
 source.attenuation={light->Attenuation0,light->Attenuation1,light->Attenuation2,0};
 source.enabled=true;
 return scene.appendAuthoredLight(id,source);
}
extern "C" bool StormMetalSceneLight(void*pointer,uint64_t id,const storm_render::Light*light){
 return publishSceneLight(pointer,id,light,0.f);
}
extern "C" bool StormMetalSceneLantern(void*pointer,uint64_t id,const storm_render::Light*light){
 return publishSceneLight(pointer,id,light,.075f);
}
extern "C" bool StormMetalShadowPassMatrices(void*pointer,float*outView,float*outProjection){
 if(!pointer||!outView||!outProjection)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(!d->landShadow.prepass.inPass)return false;
 std::memcpy(outView,&d->matrices.at(storm_render::TransformView),64);std::memcpy(outProjection,&d->matrices.at(storm_render::TransformProjection),64);return true;
}
extern "C" bool StormMetalBeginShadowPass(void*pointer,unsigned kind,unsigned face,uint64_t lightId,const float*positionOrRay,float range,float*outView,float*outProjection){
 if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->invalidateSeaMatrixBridge();d->flushPendingClear();d->finish();float stableRay[3];if(kind==0&&positionOrRay){const auto ray=stableSunDirection(simd_make_float3(positionOrRay[0],positionOrRay[1],positionOrRay[2]));stableRay[0]=ray.x;stableRay[1]=ray.y;stableRay[2]=ray.z;positionOrRay=stableRay;}if(!d->landShadow.beginPass(d->metal,kind,face,lightId,positionOrRay,range,outView,outProjection))return false;if(!d->command)d->command=[d->queue commandBuffer];d->encoder=d->landShadow.beginDepthEncoder(d->command);return d->encoder!=nil;
}
extern "C" void StormMetalEndShadowPass(void*pointer){if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(d->landShadow.prepass.inPass){d->finish();d->landShadow.endPass();}}
extern "C" uint64_t StormMetalMSAAPasses(void*pointer){if(!pointer)return 0;uint64_t count=0;for(const auto&slot:static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->sceneMSAA)count+=slot.passes;return count;}
extern "C" uint64_t StormMetalFXAAFrames(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->fxaaFrames:0;}
extern "C" bool StormMetalSetPointShadowWeight(void*pointer,uint64_t id,float weight){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.setPointShadowWeight(id,weight);}
extern "C" bool StormMetalRenderPointShadowCube(void*pointer,uint64_t lightId,const float*position,float range){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->flushPendingClear();d->finish();if(!d->command)d->command=[d->queue commandBuffer];return d->landShadow.encodePointCube(d->metal,d->command,lightId,position,range);}
extern "C" uint64_t StormMetalPointShadowCpuFaceTraversals(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.pointRegistry.statistics().cpuFaceTraversals:0;}
extern "C" uint64_t StormMetalPointShadowCpuDraws(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.pointRegistry.statistics().cpuShadowDraws:0;}
extern "C" uint64_t StormMetalPointShadowGpuCullDispatches(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.pointRegistry.statistics().gpuCullDispatches:0;}
extern "C" uint64_t StormMetalPointShadowIndirectFaceSubmissions(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.pointRegistry.statistics().indirectFaceSubmissions:0;}
extern "C" unsigned StormMetalSunShadowResolution(void*pointer){if(!pointer)return 0;auto&l=static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow;return l.map?unsigned(l.map.width):0;}
extern "C" float StormMetalSunShadowCoverage(void*pointer,unsigned cascade){if(!pointer||cascade>1)return 0.f;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));return cascade?d->landShadow.farSunCoverage():LandShadow::NearSunCoverage;}
extern "C" unsigned StormMetalPointShadowResolution(void*pointer){if(!pointer)return 0;auto&l=static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow;return l.prepass.pointMap?unsigned(l.prepass.pointMap.width):0;}
extern "C" bool StormMetalEndShadowFrame(void*pointer){if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));const bool applied=d->landShadow.endFrame();d->preparePointCasterInfluences();return applied;}
extern "C" void StormMetalSetLightIdentity(void*pointer,unsigned slot,uint64_t lightId){if(pointer&&slot<8)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.prepass.lightIds[slot]=lightId;}
extern "C" void StormMetalEndLandModel(void*pointer,unsigned previous){if(pointer)static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.scope=previous;}
extern "C" void StormMetalLandLocation(void*pointer,bool active){if(!pointer)return;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));d->interfaceBackSceneActive=false;if(d->landShadow.locationActive!=active){d->authoredWorldValid=false;d->landShadow.shipAuxiliaryDetail=true;}d->landShadow.locationActive=active;if(!active){d->landShadow.indoor=false;d->lightingScene.setDomain(storm_metal::LightingDomain::Sea);d->lightingScene.clearAuthoredLights();d->landShadow.resetFrame();}}
extern "C" bool StormMetalLandShadowResolved(void*pointer){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->landShadow.applied;}
extern "C" uint64_t StormMetalRawLocationDraws(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->rawLocationDraws:0;}
extern "C" uint64_t StormMetalRawSkinnedDraws(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->rawSkinnedDraws:0;}
extern "C" uint64_t StormMetalRawWorldDraws(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->rawWorldDraws:0;}
extern "C" uint64_t StormMetalNativeUnlitDraws(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->nativeUnlitDraws:0;}
extern "C" uint64_t StormMetalNativeUnlitVertices(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->nativeUnlitVertices:0;}
extern "C" uint64_t StormMetalLegacyUnlitCpuDraws(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->legacyUnlitCpuDraws:0;}
extern "C" uint64_t StormMetalLegacyUnlitCpuVertices(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->legacyUnlitCpuVertices:0;}
extern "C" bool StormMetalResolveLandLighting(void*pointer){
 if(!pointer)return false;auto*d=static_cast<Device*>(static_cast<storm_render::Device*>(pointer));if(!d->landShadow.enabled||!d->landShadow.locationActive)return false;if(d->landShadow.prepass.frame)return d->landShadow.applied;if(d->landShadow.resolved)return d->landShadow.applied;
 if(d->target!=d->back||d->zbuffer!=d->depth||!d->command||!d->enabled[0]||d->lights[0].Type!=storm_render::LightKind::Directional){d->landShadow.resolved=true;return false;}
 auto&sun=d->lights[0];simd_float3 direction={sun.Direction.x,sun.Direction.y,sun.Direction.z};if(simd_length(direction)<.001f){d->landShadow.resolved=true;return false;}d->flushPendingClear();d->finish();
 d->sceneAA().invalidate(true,false);return d->landShadow.encode(d->metal,d->command,d->sceneColor(),d->sceneDepth(),d->shadowCameraWorld(),direction);
}

extern "C" bool StormMetalCanApplyGraphicsSettings(void*pointer,uint32_t flags,uint32_t shadowQuality){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->canApplyGraphicsSettings(flags,shadowQuality);}
extern "C" bool StormMetalApplyGraphicsSettings(void*pointer,uint32_t flags,uint32_t shadowQuality){return pointer&&static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->applyGraphicsSettings(flags,shadowQuality);}

extern "C" uint64_t StormMetalUpscalingFrames(void*pointer){return pointer?static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->metalFX.encodedFrames:0;}
extern "C" uint32_t StormMetalSceneWidth(void*pointer){return pointer?uint32_t(static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->sceneColor().width):0;}
extern "C" uint32_t StormMetalSceneHeight(void*pointer){return pointer?uint32_t(static_cast<Device*>(static_cast<storm_render::Device*>(pointer))->sceneColor().height):0;}
