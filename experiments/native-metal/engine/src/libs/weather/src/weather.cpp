#include "weather.h"
#include "astronomy.h"
#include "core.h"
#include "lightning.h"
#include "sun_glow.h"
#include "water_flare.h"
#include "math_inlines.h"

CREATE_CLASS(WEATHER)

CREATE_CLASS(RAIN)

CREATE_CLASS(SUNGLOW)

CREATE_CLASS(LIGHTNING)

CREATE_CLASS(SKY)

CREATE_CLASS(WATERFLARE)

CREATE_CLASS(Astronomy)

WEATHER::WEATHER()
{
}

WEATHER::~WEATHER()
{
    SaveWeatherEngine();
    CleanUP();
}

void WEATHER::SetDevice()
{
    pRS = static_cast<VDX9RENDER *>(core.GetService("dx9render"));
    Assert(pRS);

    // LoadWeatherIni();
}

bool WEATHER::Init()
{
    SetDevice();
    SetBeginData();
    return true;
}

void WEATHER::SetBeginData()
{
    fFloats[whf_time_counter] = 0.f;
    fFloats[whf_time_speed] = 0.f;
    fUpdateFrequence = 0.f;

    // sun moving data
    bSunPresent = false;
    fSunHeight = 3.f / 4.f * PId2;
    fSunBegAngle = 0.f;
    fSunBegTime = 5.5f;
    fSunEndAngle = PI;
    fSunEndTime = 19.f;
    // moon moving data
    bMoonPresent = false;
    fMoonHeight = 5.f / 4.f * PId2;
    fMoonBegAngle = PId2;
    fMoonBegTime = 23.5f;
    fMoonEndAngle = -PId2;
    fMoonEndTime = 4.5f;
}

void WEATHER::Move()
{
}

void WEATHER::Realize(uint32_t Delta_Time)
{
}

void WEATHER::Execute(uint32_t Delta_Time)
{
    UpdateWeatherEngine(Delta_Time);
    /*    if (dwFrames) SetLong(whi_weather_update,0);

      WIN32_FIND_DATA    wfd;
      HANDLE h = fio->_FindFirstFile(WHT_INI_FILE,&wfd);
      if (INVALID_HANDLE_VALUE != h)
      {
        FILETIME ft_new = wfd.ftLastWriteTime;
        fio->_FindClose(h);

        if (CompareFileTime(&ft_old,&ft_new)!=0) LoadWeatherIni();
      }

      dwFrames--;
    */
    if (fFloats[whf_time_speed] != 0.f)
    {
        const auto fOldTimer = fFloats[whf_time_counter];
        fFloats[whf_time_counter] += core.GetDeltaTime() * fFloats[whf_time_speed];
        // change of day
        if (fFloats[whf_time_counter] > 24.f)
            fFloats[whf_time_counter] -= 24.f;

        UpdateSunMoonPos();

        if (static_cast<int32_t>(fFloats[whf_time_counter] * fUpdateFrequence) !=
            static_cast<int32_t>(fOldTimer * fUpdateFrequence))
        {
            core.Event("WeatherTimeUpdate", "f", fFloats[whf_time_counter]);
        }
        // updating date in scripts
        // if( fFloats[whf_time_counter] fOldTimer
    }
#ifdef STORM_METAL_WEATHER_VISUAL_STATE
    UpdateVisualState(Delta_Time);
    SetCommonStates();
#endif
}

void WEATHER::UpdateSunMoonPos()
{
    // sun
    auto fK = (fFloats[whf_time_counter] - fSunBegTime) / (fSunEndTime - fSunBegTime);
    if (fK < 0.f || fK > 1.f)
    {
        bSunPresent = false;
        fFloats[whf_sun_height_angle] = -PId2;
        fFloats[whf_sun_azimuth_angle] = 0.f;

        vVectors[whv_sun_pos] = CVECTOR(0, -5000.f, 0);
    }
    else
    {
        bSunPresent = true;
        fFloats[whf_sun_height_angle] = (fSunHeight + 0.2f) * sinf(fK * PI) - 0.2f;
        fFloats[whf_sun_azimuth_angle] = fSunBegAngle + fK * (fSunEndAngle - fSunBegAngle);

        CVECTOR vSun;
        vSun.x = 5000.0f;
        vSun.y = 0.0f;
        vSun.z = 0.0f;
        RotateAroundY(vSun.x, vSun.y, cosf(-fFloats[whf_sun_height_angle]), sinf(-fFloats[whf_sun_height_angle]));
        RotateAroundY(vSun.x, vSun.z, cosf(fFloats[whf_sun_azimuth_angle]), sinf(fFloats[whf_sun_azimuth_angle]));
        vVectors[whv_sun_pos] = vSun;
    }

    // moon
    if (fMoonBegTime < fMoonEndTime)
        fK = (fFloats[whf_time_counter] - fMoonBegTime) / (fMoonEndTime - fMoonBegTime);
    else
    {
        fK = (fFloats[whf_time_counter] - fMoonBegTime);
        if (fK < 0.f)
            fK += 24.f;
        fK /= 24.f + fMoonEndTime - fMoonBegTime;
    }
    if (fK < 0.f || fK > 1.f)
    {
        bMoonPresent = false;
        /*fFloats[whf_sun_height_angle] = -PId2;
        fFloats[whf_sun_azimuth_angle] = 0.f;

        vVectors[whv_sun_pos] = CVECTOR(0,-5000.f,0);*/
    }
    else
    {
        bMoonPresent = true;
        fFloats[whf_sun_height_angle] = (fK < 0.5f) ? (fMoonHeight * fK * 2.f) : (fMoonHeight * (1.f - fK) * 2.f);
        fFloats[whf_sun_azimuth_angle] = fMoonBegAngle + fK * (fMoonEndAngle - fMoonBegAngle);

        CVECTOR vMoon;
        vMoon.x = 5000.0f;
        vMoon.y = 0.0f;
        RotateAroundY(vMoon.x, vMoon.y, cosf(-fFloats[whf_sun_height_angle]), sinf(-fFloats[whf_sun_height_angle]));
        vMoon.z = 0.0f;
        RotateAroundY(vMoon.x, vMoon.z, cosf(fFloats[whf_sun_azimuth_angle]), sinf(fFloats[whf_sun_azimuth_angle]));
        vVectors[whv_sun_pos] = vMoon;
    }
}

bool WEATHER::CreateState(ENTITY_STATE_GEN *state_gen)
{
    return true;
}

bool WEATHER::LoadState(ENTITY_STATE *state)
{
    return true;
}

void WEATHER::CleanUP()
{
    pRS->SetRenderState(storm_render::RenderFog, false);
    pRS->LightEnable(0, false);
}

/*void WEATHER::LoadWeatherIni()
{
    char    section[256],param[256],str[256];
    int32_t    i;
    uint32_t    r,g,b;

    CleanUP();

    INIFILE * ini;
    WIN32_FIND_DATA    wfd;
    HANDLE h = fio->_FindFirstFile(WHT_INI_FILE,&wfd);
    if (INVALID_HANDLE_VALUE != h)
    {
        ft_old = wfd.ftLastWriteTime;
        fio->_FindClose(h);
    }
    ini = fio->OpenIniFile(WHT_INI_FILE);
    if(!ini) throw std::runtime_error("weather.ini file not found!");

    //iHour = ini->GetInt(0,"iCurHour",0);
    iHour = AttributesPointer->GetAttributeAsuint32_t("Hour",0);

    sprintf_s(section,"%s%d:00",(iHour<10) ? "0" : "", iHour);

    ZERO4(fFloats,iLongs,dwColors,vVectors);

    // load float parameters
    for (i=0;i<iNumFloatNames;i++)
    {
        fFloats[FloatNames[i].dwCode] = (float)ini->GetDouble(section,FloatNames[i].name,1000.0);
    }

    // load int32_t parameters
    for (i=0;i<iNumLongNames;i++)
    {
        iLongs[LongNames[i].dwCode] = ini->GetInt(section,LongNames[i].name,0);
    }

    // load colors parameters
    for (i=0;i<iNumColorNames;i++)
    {
        str[0] = 0;
        ini->ReadString(section,ColorNames[i].name,str,sizeof(str)-1,"255,255,255");
        sscanf(str,"%d,%d,%d",&r,&g,&b);
        dwColors[ColorNames[i].dwCode] = RGB(r,g,b);
    }

    // load vectors parameters

    // load harmonics
    if (GetInt(whi_harmonics_num)>0)
    {
        pHarmonics = new sea_harmonic_t[GetInt(whi_harmonics_num)];
        for (i=0;i<iLongs[whi_harmonics_num];i++)
        {
            str[0] = 0;
            sprintf_s(param,"Harmonic%d",i);
            ini->ReadString(section,param,str,sizeof(str)-1,"1,0.0,20.0,0.1202,80.87,-28.00");
            sea_harmonic_t *pH = &pHarmonics[i];
            pH->bUse = true;
            sscanf(str,"%d,%f,%f,%f,%f,%f",&pH->bUse,&pH->fAng,&pH->fLen,&pH->fAmp,&pH->fPhase,&pH->fPhaseDelta);
        }
    }
    // load strings
    for (i=0;i<iNumStringNames;i++)
    {
        str[0] = 0;
        ini->ReadString(section,StringNames[i].name,str,sizeof(str)-1,"");
        pStrings[StringNames[i].dwCode] = (char*)new char[strlen(str)+1];
        strcpy_s(pStrings[StringNames[i].dwCode],str);
    }

    SetLong(whi_weather_update,1);
    dwFrames = 0;

    delete ini;

    SetCommonStates();

    core.Trace("Weather: Load ini complete");
}*/

void WEATHER::SetCommonStates()
{
    pRS->SetRenderState(storm_render::RenderFog, GetInt(whi_fog_enable));

#ifdef STORM_METAL_WEATHER_VISUAL_STATE
    auto fDensity = visualState.fogDensity;
    const auto fogColor = visualState.fogColor;
    const auto dwAmbient = visualState.ambientColor;
    const auto sunColor = visualState.sunColor;
    const auto fSunHeightAngle = visualState.sunHeight;
    const auto fSunAzimuthAngle = visualState.sunAzimuth;
#else
    auto fDensity = GetFloat(whf_fog_density);
    const auto fogColor = GetColor(whc_fog_color);
    const auto dwAmbient = GetColor(whc_sun_ambient);
    const auto sunColor = GetColor(whc_sun_color);
    const auto fSunHeightAngle = GetFloat(whf_sun_height_angle);
    const auto fSunAzimuthAngle = GetFloat(whf_sun_azimuth_angle);
#endif
    pRS->SetRenderState(storm_render::RenderFogColor, fogColor);
    pRS->SetRenderState(storm_render::RenderFogDensity, *((uint32_t *)&fDensity));

    pRS->SetRenderState(storm_render::RenderAmbient, dwAmbient);

    // setup sun light
    CVECTOR vSun, vSunColor, vSunLight;
    storm_render::Light sun;

#ifdef STORM_METAL_WEATHER_VISUAL_STATE
    GetVisualVector(whv_sun_pos,&vSun);
    if (!bMoonPresent && core.GetEntityId("location"))
        storm_weather::authored::raiseLandSun(vSun.x, vSun.y, vSun.z, fSunHeightAngle);
#else
    if (fFloats[whf_time_speed] == 0.f)
    {
        vSun.x = 5000.0f;
        vSun.y = 0.0f;
        RotateAroundY(vSun.x, vSun.y, cosf(-fSunHeightAngle), sinf(-fSunHeightAngle));

        vSun.z = 0.0f;
        RotateAroundY(vSun.x, vSun.z, cosf(fSunAzimuthAngle), sinf(fSunAzimuthAngle));

        vVectors[whv_sun_pos] = vSun;
    }
    else
    {
        UpdateSunMoonPos();
        vSun = vVectors[whv_sun_pos];
    }
#endif

    vSunColor.x = static_cast<float>((sunColor >> 16) & 0xFF) / 255.f;
    vSunColor.y = static_cast<float>((sunColor >> 8) & 0xFF) / 255.f;
    vSunColor.z = static_cast<float>(sunColor & 0xFF) / 255.f;
    // A below-horizon sun must not light the scene: fade the directional
    // color across civil twilight. Moonlight is preserved by construction:
    // while the moon is up whf_sun_height_angle carries its height.
    vSunColor = vSunColor * CLAMP((fSunHeightAngle + 0.12f) / 0.14f);
#ifdef STORM_METAL_WEATHER_VISUAL_STATE
    vSunColor = vSunColor * GetVisualSunVisibility();
#endif

    sun.Type = storm_render::LightKind::Directional;
    sun.Diffuse.r = vSunColor.x;
    sun.Diffuse.g = vSunColor.y;
    sun.Diffuse.b = vSunColor.z;
    sun.Diffuse.a = 1.0f;
    sun.Specular.r = vSunColor.x;
    sun.Specular.g = vSunColor.y;
    sun.Specular.b = vSunColor.z;
    sun.Specular.a = 1.0f;
    sun.Ambient.r = sun.Ambient.g = sun.Ambient.b = sun.Ambient.a = 0.0f;
    vSunLight = -(!(CVECTOR(vSun.x, vSun.y, vSun.z)));
    sun.Direction.x = vSunLight.x;
    sun.Direction.y = vSunLight.y;
    sun.Direction.z = vSunLight.z;
    sun.Range = 100000;
    sun.Attenuation0 = 1;
    sun.Attenuation1 = 0;
    sun.Attenuation2 = 0;
    sun.Falloff = 0;
    sun.Theta = 1;
    sun.Phi = 1;

    pRS->SetLight(0, &sun);
    pRS->LightEnable(0, true);

    pRS->SetRenderState(storm_render::RenderLighting, false);
}

/*bool WEATHER::SetHour(int32_t hour)
{
    if (iHour == hour) return false;
    iHour = hour;

    INIFILE *ini = fio->OpenIniFile(WHT_INI_FILE);
    if(!ini) throw std::runtime_error("weather.ini file not found!");
    ini->WriteLong(0,"iCurHour",iHour);
    delete ini;

    AttributesPointer->SetAttributeUseuint32_t("Hour",iHour);

    LoadWeatherIni();
    return true;
}*/

int32_t WEATHER::GetInt(uint32_t dwCode)
{
    return iLongs[dwCode];
}

uint32_t WEATHER::GetColor(uint32_t dwCode, CVECTOR *vOut)
{
    vOut->x = static_cast<float>((dwColors[dwCode] >> 0x10) & 0xFF) / 255.0f;
    vOut->y = static_cast<float>((dwColors[dwCode] >> 0x8) & 0xFF) / 255.0f;
    vOut->z = static_cast<float>((dwColors[dwCode]) & 0xFF) / 255.0f;
    return dwColors[dwCode];
}

uint32_t WEATHER::GetColor(uint32_t dwCode)
{
    return dwColors[dwCode];
}

float WEATHER::GetFloat(uint32_t dwCode)
{
    if (weatherState && dwCode == whf_wind_speed) return weatherEngine.local().speed;
    if (weatherState && dwCode == whf_wind_angle) return weatherEngine.local().angle;
    return fFloats[dwCode];
}

#ifdef STORM_METAL_WEATHER_VISUAL_STATE
void WEATHER::UpdateVisualState(uint32_t deltaTime, bool completeSceneBind)
{
    if (completeSceneBind && visualSceneBindPending)
    {
        visualState.initialized = false;
        visualSceneBindPending = false;
    }
    ApplyWeatherConditions();
    visualState.update(fFloats[whf_fog_density], dwColors[whc_fog_color], dwColors[whc_sun_ambient],
                       dwColors[whc_sun_color], fFloats[whf_wind_angle], fFloats[whf_wind_speed],
                       visualRainTarget, fFloats[whf_time_counter], fFloats[whf_sun_height_angle],
                       fFloats[whf_sun_azimuth_angle], static_cast<float>(deltaTime) * .001f);
    // The bolt, sky, water and decks see the same short discharge. Only
    // change this frame's output, never the time-smoothed weather channels.
    if (weatherOutside && visualRainTarget > 0.f) {
        const auto lightning = core.GetEntityId("lightning");
        auto *bolt = lightning ? static_cast<LIGHTNING *>(core.GetEntityPointer(lightning)) : nullptr;
        const float pulse = bolt ? bolt->skyPulse() : 0.f;
        if (pulse > 0.f) {
            auto flash = [pulse](uint32_t value, float scale) {
                uint32_t result = value & 0xff000000u;
                for (unsigned i = 0; i < 3; ++i) {
                    const float v = float((value >> (8*i)) & 255u);
                    result |= uint32_t(v + (255.f-v)*scale*pulse*(1.f-.12f*i)) << (8*i);
                }
                return result;
            };
            visualState.fogColor = flash(visualState.fogColor, .29f);
            visualState.ambientColor = flash(visualState.ambientColor, .34f);
        }
    }
#ifdef STORM_METAL_DYNAMIC_SKY_BRIDGE
    if(const auto id=core.GetEntityId("sky"))
        static_cast<SKY *>(core.GetEntityPointer(id))->PrepareVisualSun(deltaTime);
#endif
}

float WEATHER::GetVisualFloat(uint32_t code)
{
    if (!visualState.initialized)
        UpdateVisualState(0);
    if (code == whf_fog_density) return visualState.fogDensity;
    if (code == whf_wind_angle) return visualState.windAngle;
    if (code == whf_wind_speed) return visualState.windSpeed;
    if (code == whf_time_counter) return visualState.timeOfDay;
    if (code == whf_sun_height_angle || code == whf_sun_azimuth_angle) {
        CVECTOR sun;GetVisualVector(whv_sun_pos,&sun);
        return code==whf_sun_height_angle?std::asin(std::clamp(sun.y/5000.f,-1.f,1.f)):std::atan2(-sun.z,sun.x);
    }
    return GetFloat(code);
}

uint32_t WEATHER::GetVisualColor(uint32_t code)
{
    if (!visualState.initialized)
        UpdateVisualState(0);
    if (code == whc_fog_color) return visualState.fogColor;
    if (code == whc_sun_ambient) return visualState.ambientColor;
    if (code == whc_sun_color) return visualState.sunColor;
    return GetColor(code);
}

void WEATHER::GetVisualVector(uint32_t code, CVECTOR *vOut)
{
    if (code != whv_sun_pos) { GetVector(code, vOut); return; }
    if (!visualState.initialized)
        UpdateVisualState(0);
#ifdef STORM_METAL_DYNAMIC_SKY_BRIDGE
    if(!bMoonPresent) {
        *vOut=CVECTOR(0.f,-5000.f,0.f);
        if(GetVisualSunVisibility()>0.f)
            if(const auto id=core.GetEntityId("sky"))
                static_cast<SKY *>(core.GetEntityPointer(id))->GetAuthoredSun(*vOut);
        return;
    }
#endif
    vOut->x = 5000.0f;
    vOut->y = 0.0f;
    RotateAroundY(vOut->x, vOut->y, cosf(-visualState.sunHeight), sinf(-visualState.sunHeight));
    vOut->z = 0.0f;
    RotateAroundY(vOut->x, vOut->z, cosf(visualState.sunAzimuth), sinf(visualState.sunAzimuth));
}

float WEATHER::GetVisualSunVisibility()
{
    if(!visualState.initialized)UpdateVisualState(0);
    if(bMoonPresent)return 1.f;
#ifdef STORM_METAL_DYNAMIC_SKY_BRIDGE
    if(!bSunPresent)return 0.f;
    if(const auto id=core.GetEntityId("sky")) {
        CVECTOR direction;
        return static_cast<SKY *>(core.GetEntityPointer(id))->GetAuthoredSun(direction);
    }
    return 0.f;
#else
    return 1.f;
#endif
}
#endif

void WEATHER::GetVector(uint32_t dwCode, CVECTOR *vOut)
{
    *vOut = vVectors[dwCode];
}

uint32_t WEATHER::AttributeChanged(ATTRIBUTES *pAttribute)
{
    auto *const pParent = pAttribute->GetParent(); // if (*pAttribute == "Hour")
    if (*pParent == "fog")
    {
        if (*pAttribute == "Enable")
        {
            iLongs[whi_fog_enable] = pAttribute->GetAttributeAsDword();
            return 0;
        }
        if (*pAttribute == "Start")
        {
            fFloats[whf_fog_start] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Density")
        {
            fFloats[whf_fog_density] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Color")
        {
            dwColors[whc_fog_color] = pAttribute->GetAttributeAsDword();
            return 0;
        }
    }
    if (*pParent == "wind")
    {
        if (*pAttribute == "Angle")
        {
            fFloats[whf_wind_angle] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Speed")
        {
            fFloats[whf_wind_speed] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        return 0;
    }
    if (*pParent == "sun")
    {
        if (*pAttribute == "Height")
        {
            fSunHeight = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "BegAngle")
        {
            fSunBegAngle = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "BegTime")
        {
            fSunBegTime = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "EndAngle")
        {
            fSunEndAngle = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "EndTime")
        {
            fSunEndTime = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Color")
        {
            dwColors[whc_sun_color] = pAttribute->GetAttributeAsDword();
            return 0;
        }
        if (*pAttribute == "Ambient")
        {
            dwColors[whc_sun_ambient] = pAttribute->GetAttributeAsDword();
            return 0;
        }
        if (fFloats[whf_time_speed] == 0.f)
        {
            if (*pAttribute == "HeightAngle")
            {
                fFloats[whf_sun_height_angle] = pAttribute->GetAttributeAsFloat();
                return 0;
            }
            if (*pAttribute == "AzimuthAngle")
            {
                fFloats[whf_sun_azimuth_angle] = pAttribute->GetAttributeAsFloat();
                return 0;
            }
        }
    }
    if (*pParent == "moon")
    {
        if (*pAttribute == "Height")
        {
            fMoonHeight = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "BegAngle")
        {
            fMoonBegAngle = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "BegTime")
        {
            fMoonBegTime = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "EndAngle")
        {
            fMoonEndAngle = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "EndTime")
        {
            fMoonEndTime = pAttribute->GetAttributeAsFloat();
            return 0;
        }
    }
    if (*pParent == "time")
    {
        if (*pAttribute == "time")
        {
            fFloats[whf_time_counter] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "speed")
        {
            fFloats[whf_time_speed] = pAttribute->GetAttributeAsFloat();
            if (fFloats[whf_time_speed] != 0.f)
                fFloats[whf_time_speed] = 0.001f / fFloats[whf_time_speed];
            return 0;
        }
        if (*pAttribute == "updatefrequence")
        {
            fUpdateFrequence = pAttribute->GetAttributeAsFloat();
            return 0;
        }
    }
    if (*pAttribute == "isDone")
    {
#ifdef STORM_METAL_WEATHER_VISUAL_STATE
        UpdateSunMoonPos();
        // The following outside message completes the scene's weather palette.
        // Keep the bind pending until that final context is available.
        UpdateVisualState(0);
#endif
        SetCommonStates();
    }
    return 0;
}

#include "weather_engine_integration.hpp"
