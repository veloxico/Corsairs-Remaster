
void WhrDeleteSeaEnvironment()
{
	DeleteAttribute(&Sea,"");
}

// The sea entity outlives individual weather presets. Scalar settings are
// overwritten below; discard optional material branches, not live sea state.
void WhrResetSeaMaterials()
{
    DeleteAttribute(&Sea, "NativeSeaProfilesReady");
    DeleteAttribute(&Sea, "NativeSeaProfiles");
    DeleteAttribute(&Sea, "Sea2");
    DeleteAttribute(&Sea, "Bump");
    DeleteAttribute(&Sea, "CubeMap");
    DeleteAttribute(&Sea, "Fog");
    DeleteAttribute(&Sea, "GF2MX");
    DeleteAttribute(&Sea, "GF3");
    DeleteAttribute(&Sea, "Pena");
    DeleteAttribute(&Sea, "Road");
    DeleteAttribute(&Sea, "Sky");
    DeleteAttribute(&Sea, "Sun");
    DeleteAttribute(&Sea, "Water");
}

void WhrCreateSeaEnvironment()
{
	aref	aCurWeather = GetCurrentWeather();
	aref	aSea; makearef(aSea,aCurWeather.Sea);
	aref	aSea2; makearef(aSea2, aCurWeather.Sea2);
	aref	aCommon; makearef(aCommon, WhrCommonParams.Sea);
	int   i;
	float fMaxSeaHeight;

	if (CheckAttribute(&Sea,"MaxSeaHeight")) { fMaxSeaHeight = stf(Sea.MaxSeaHeight); }
	//#20190613-01
	if(fMaxSeaHeight < 0.0) return;
	WhrResetSeaMaterials();

	Sea.Clear = "";
    // Prepare the wind material once per scene, including cabin/location-only
    // callers. Previously the same preset and sky write ran up to three times.
    float nativeWind = Whr_GetWindSpeed();
    string sPreset = WhrGetSeaPresetFromWind(nativeWind);
    WhrSetSeaPreset(iCurWeatherNum, sPreset, nativeWind);

	Sea.Transparency = Whr_GetFloat(aSea,"Transparency");
	Sea.FrenelCoefficient = Whr_GetFloat(aSea,"FrenelCoefficient");
	Sea.WaterReflection = Whr_GetFloat(aSea,"WaterReflection");
	Sea.WaterAttenuation = Whr_GetFloat(aSea,"WaterAttenuation");

	Sea.Sea2.BumpScale = Whr_GetFloat(aSea2, "BumpScale");

	ref mchr = GetMainCharacter();
	string sLocation = mchr.location;
    int sceneLocation = FindLocation(sLocation);

	float FogDensity = 10.0;
	float FogSeaDensity = 10.0;

	if (sceneLocation != -1 && !bCabinStarted)
		{
			Sea.LodScale = 0.5;
			Sea.MaxVertices = 32000;
			Sea.MaxIndices = 33200;
			Sea.MaxWaveDistance = 10.0;
			Sea.MaxDim = 65536 * 8;
			Sea.MinDim = 128;
			Sea.GridStep = 0.081;// GridStepPC*5.0;
			if (CheckAttribute(aCurWeather, "Storm") && sti(aCurWeather.Storm) == true)
			{
				fMaxSeaHeight = 2.0;
			}
			else
            {
				fMaxSeaHeight = 0.5;
			}
			FogDensity = 100.0;
			FogSeaDensity = 100.0;

			Sea.Sea2.LodScale = 0.399;
			Sea.Sea2.GridStep = 0.081;
			Sea.Sea2.BumpScale = 0.3;
		}
		else
		{
        if (CheckAttribute(aCurWeather, "Storm") && sti(aCurWeather.Storm) == true)
		{
		    SetSeaSettings();
			fMaxSeaHeight = 200.0;
			Log_TestInfo("Шторм включен, волны по Мах разрешены");
		}
		else
		{
			i = FindIsland(sLocation);
			if ( i != -1)
			{
				SetSeaSettings();
				fMaxSeaHeight = SetMaxSeaHeight(i);
				// fMaxSeaHeight = 200.0;
			}
			else
			{
				SetSeaSettings();
				fMaxSeaHeight = 200.0;
			}
		}
	}
	Sea.Lights = aCurWeather.Lights;

	Sea.Water.Color = Whr_GetColor(aSea,"Water.Color");

	Sea.Sun.Color = Whr_GetColor(aCurWeather,"Sun.Color");
	Sea.Sun.HeightAngle = Whr_GetFloat(aCurWeather,"Sun.HeightAngle");
	Sea.Sun.AzimuthAngle = Whr_GetFloat(aCurWeather,"Sun.AzimuthAngle");

	string sCurFog = Whr_GetCurrentFog();
	Sea.Fog.Color = Whr_GetColor(aCurWeather, sCurFog + ".Color");
	Sea.Fog.Enable = Whr_GetLong(aCurWeather, sCurFog + ".Enable");
	Sea.Fog.Start = Whr_GetFloat(aCurWeather, sCurFog + ".Start");
	Sea.Fog.Density = Whr_GetFloat(aCurWeather, sCurFog + ".Density") * FogDensity;
	Sea.Fog.SeaDensity = Whr_GetFloat(aCurWeather, sCurFog + ".SeaDensity") * FogSeaDensity;

	Sea.Pena.Color = Whr_GetColor(aSea,"Pena.Color");
	Sea.Pena.DepthSmall = 20.0;
	Sea.Pena.DepthBig = 20.0;
	Sea.Pena.BigIslandMultiply = Whr_GetFloat(aCommon, "Pena.BigIslandMultiply");
	Sea.Pena.SmallIslandMultiply = Whr_GetFloat(aCommon, "Pena.SmallIslandMultiply");

	Sea.Bump.Dir = Whr_GetString(aSea, "Bump.Dir");
	Sea.Bump.Tile = Whr_GetFloat(aSea, "Bump.Tile");
	Sea.Bump.Ang = Whr_GetFloat(aSea, "Bump.Ang");
	Sea.Bump.Speed = Whr_GetFloat(aSea, "Bump.Speed");
	Sea.Bump.Scale = Whr_GetFloat(aSea, "Bump.Scale");
	Sea.Bump.AnimSpeed = Whr_GetFloat(aSea, "Bump.AnimSpeed");
	Sea.Bump.MipLevels = 4;
	Sea.Bump.Size = 128;

	Sea.GF2MX.BumpDir = Whr_GetString(aSea, "GF2MX.Bump.Dir");
	Sea.GF2MX.BumpTile = Whr_GetFloat(aSea, "GF2MX.Bump.Tile");
	Sea.GF2MX.BumpAnimSpeed = Whr_GetFloat(aSea, "GF2MX.Bump.AnimSpeed");
	Sea.GF2MX.WaterColor = Whr_GetColor(aSea, "GF2MX.Water.Color");
	Sea.GF2MX.SkyColor = Whr_GetColor(aSea, "GF2MX.Sky.Color");

	Sea.GF3.BumpDir = Whr_GetString(aSea, "Bump.Dir");
	Sea.GF3.BumpTile = Whr_GetFloat(aSea, "Bump.Tile");
	Sea.GF3.BumpAnimSpeed = Whr_GetFloat(aSea, "Bump.AnimSpeed");
	Sea.GF3.WaterColor = Whr_GetColor(aSea, "Water.Color");
	Sea.GF3.SkyColor = Whr_GetColor(aSea, "Sky.Color");

	// Sun road section
	Sea.Road.Start = Whr_GetFloat(aSea, "SunRoad.Start");
	Sea.Road.Color1 = Whr_GetColor(aSea, "SunRoad.Color1");
	Sea.Road.Color2 = Whr_GetColor(aSea, "SunRoad.Color2");
	Sea.Road.Power = Whr_GetFloat(aSea, "SunRoad.Power");

	if (CheckAttribute(aSea, "SunRoad.Special"))
	{
		Sea.Sun.HeightAngle = Whr_GetFloat(aSea, "SunRoad.Special.HeightAngle");
		Sea.Sun.AzimuthAngle = Whr_GetFloat(aSea, "SunRoad.Special.AzimuthAngle");
	}

	Sea.CubeMap.Size = 2048;
	Sea.CubeMap.VectorsSize = 1024;

	Sea.CubeMap.Format = "r5g6b5";

	Sea.Sky.Color = Whr_GetColor(aSea, "Sky.Color");

	Sea.Sea2.FoamEnable = true;

	// Advanced Sea initialize
	Sea.Sea2.WaterColor = Whr_GetColor(aSea2, "WaterColor");
	Sea.Sea2.SkyColor = Whr_GetColor(aSea2, "SkyColor");

	Sea.Sea2.Amp1 = Whr_GetFloat(aSea2, "Amp1");
	Sea.Sea2.AnimSpeed1 = Whr_GetFloat(aSea2, "AnimSpeed1");
	Sea.Sea2.Scale1 = Whr_GetFloat(aSea2, "Scale1");
	Sea.Sea2.MoveSpeed1 = Whr_GetString(aSea2, "MoveSpeed1");

	Sea.Sea2.Amp2 = Whr_GetFloat(aSea2, "Amp2");
	Sea.Sea2.AnimSpeed2 = Whr_GetFloat(aSea2, "AnimSpeed2");
	Sea.Sea2.Scale2 = Whr_GetFloat(aSea2, "Scale2");
	Sea.Sea2.MoveSpeed2 = Whr_GetString(aSea2, "MoveSpeed2");

	Sea.Sea2.PosShift = Whr_GetFloat(aSea2, "PosShift");

	Sea.Sea2.Reflection = Whr_GetFloat(aSea2, "Reflection");
	Sea.Sea2.Transparency = Whr_GetFloat(aSea2, "Transparency");
	Sea.Sea2.Attenuation = Whr_GetFloat(aSea2, "Attenuation");
	Sea.Sea2.Frenel = Whr_GetFloat(aSea2, "Frenel");

if (sPreset == "strong_breeze_land" && CheckAttribute(&WeatherParams, "Storm") && sti(WeatherParams.Storm) == 1) {
        Sea.Fog.SeaDensity = 0.00045;
        Sea.Sea2.Reflection = 0.25;
        Sea.Sea2.WaterColor = argb(0, 12, 36, 44);
    }
    if(sceneLocation == -1)
	{
		Sea.Sea2.FoamEnable = true;
		if (CheckAttribute(&WeatherParams,"Rain") && sti(WeatherParams.Rain) == true){
		Sea.Fog.SeaDensity = 0.00038;
		Sea.Sea2.Reflection = 0.25;
		Sea.Sea2.Transparency = 0.16;
		}
	} else {
		ref loc;
		loc = &Locations[sceneLocation];
		if(loc.type == "seashore" 
			|| loc.type == "x_seashore"
			|| loc.type == "questisland"
			|| loc.type == "mayak"){
		fMaxSeaHeight = 0.85;
		Sea.Sea2.FoamEnable = true;
		// Sea.Sea2.SkyColor = argb(0, 250, 250, 250);
		Sea.Sea2.Reflection = 0.60;
	
		if( GetTime() >= 23.0 || GetTime() < 7.0 ) {
			Sea.Sea2.Transparency = 0.22;
			Sea.Sea2.WaterColor = argb(0, 8, 24, 34);
		} else {
		if( GetTime() >= 7.0 && GetTime() < 9.0 ) {
			Sea.Sea2.Transparency = 0.45;
			Sea.Sea2.WaterColor = argb(0, 18, 88, 98);
		} else {
		if( GetTime() >= 9.0 && GetTime() < 10.0 ) {
			Sea.Sea2.Transparency = 0.48;
			Sea.Sea2.WaterColor = argb(0, 20, 102, 112);
		} else {
		if( GetTime() >= 10.0 && GetTime() < 19.0 )	{
			Sea.Sea2.Transparency = 0.45;
			// Sea.Sea2.WaterColor = argb(0,0,255,225);
			if (CheckAttribute(&WeatherParams,"Rain") && sti(WeatherParams.Rain) == true){
				Sea.Fog.SeaDensity = 0.0008;
				Sea.Sea2.Reflection = 0.32;
				Sea.Sea2.Transparency = 0.35;
				Sea.Sea2.WaterColor = argb(0, 20, 76, 86);
			}
		} else {
		if( GetTime() >= 19.0 && GetTime() < 21.0 )	{
			Sea.Sea2.Transparency = 0.38;
			Sea.Sea2.WaterColor = argb(0, 16, 68, 82);
		} else {
		if( GetTime() >= 21.0 && GetTime() < 23.0 ) {
			Sea.Sea2.Transparency = 0.26;
			Sea.Sea2.WaterColor = argb(0, 10, 32, 44);	
		}}}}}}}
	} else {
		if(loc.type == "fort"){
		fMaxSeaHeight = 1.5;
		Sea.Fog.SeaDensity = 0.0006;
		Sea.Sea2.Scale1 = 3.0;
		Sea.Sea2.Scale2 = 3.0;
		Sea.Sea2.FoamEnable = true;
		Sea.Sea2.FoamK = 1.5;
		Sea.Sea2.FoamUV = 1.0;
		Sea.Sea2.Reflection = 0.58;
		Sea.Sea2.Transparency = 0.38;
		if( GetTime() >= 23.0 || GetTime() < 7.0 ) {
			Sea.Sea2.FoamK = 1.0;	
			Sea.Sea2.WaterColor = argb(0, 8, 22, 34);
		} else {
		if( GetTime() >= 7.0 && GetTime() < 9.0 ) {
			Sea.Sea2.FoamK = 1.0;
			Sea.Sea2.WaterColor = argb(0, 14, 68, 86);
		} else {
		if( GetTime() >= 9.0 && GetTime() < 10.0 ) {
			Sea.Sea2.WaterColor = argb(0, 16, 88, 106);
		} else {
		if( GetTime() >= 10.0 && GetTime() < 19.0 )	{
			Sea.Sea2.WaterColor = argb(0, 18, 98, 118);
			if (CheckAttribute(&WeatherParams,"Rain") && sti(WeatherParams.Rain) == true){
				Sea.Fog.SeaDensity = 0.002;
				Sea.Sea2.Reflection = 0.30;
				Sea.Sea2.Transparency = 0.26;
				Sea.Sea2.WaterColor = argb(0, 16, 66, 82);
			}
		} else {
		if( GetTime() >= 19.0 && GetTime() < 21.0 )	{
			Sea.Sea2.FoamK = 1.25;
			Sea.Sea2.WaterColor = argb(0, 14, 56, 74);	
		} else {
		if( GetTime() >= 21.0 && GetTime() < 23.0 ) {
			Sea.Sea2.FoamK = 1.0;
			Sea.Sea2.WaterColor = argb(0, 10, 34, 48);	
		}}}}}}}
	} else {
		if(loc.type == "town"){
		// fMaxSeaHeight = 0.5;
		Sea.Sea2.FoamEnable = true;
		Sea.Sea2.Reflection = 0.58;
		Sea.Sea2.Transparency = 0.32;
		if( GetTime() >= 23.0 || GetTime() < 7.0 ) {
			Sea.Sea2.WaterColor = argb(0, 8, 22, 34);
		} else {
		if( GetTime() >= 7.0 && GetTime() < 9.0 ) {
			Sea.Sea2.WaterColor = argb(0, 16, 76, 92);
		} else {
		if( GetTime() >= 9.0 && GetTime() < 10.0 ) {
			Sea.Sea2.WaterColor = argb(0, 18, 94, 110);
		} else {
		if( GetTime() >= 10.0 && GetTime() < 19.0 )	{
			Sea.Sea2.WaterColor = argb(0, 20, 104, 120);
			if (CheckAttribute(&WeatherParams,"Rain") && sti(WeatherParams.Rain) == true){
				Sea.Fog.SeaDensity = 0.01;
				Sea.Sea2.Reflection = 0.30;
				Sea.Sea2.Transparency = 0.24;
				Sea.Sea2.WaterColor = argb(0, 16, 70, 84);
			}
		} else {
		if( GetTime() >= 19.0 && GetTime() < 21.0 )	{
			Sea.Sea2.WaterColor = argb(0, 15, 62, 80);	
		} else {
		if( GetTime() >= 21.0 && GetTime() < 23.0 ) {
			Sea.Sea2.WaterColor = argb(0, 10, 36, 50);
		}}}}}}}
	} else {
		Sea.Sea2.Reflection = 0.58;
		Sea.Sea2.Transparency = 0.32;
		if( GetTime() >= 23.0 || GetTime() < 7.0 ) {
			Sea.Sea2.WaterColor = argb(0, 8, 22, 34);
		} else {
		if( GetTime() >= 7.0 && GetTime() < 9.0 ) {
			Sea.Sea2.WaterColor = argb(0, 16, 76, 92);
		} else {
		if( GetTime() >= 9.0 && GetTime() < 10.0 ) {
			Sea.Sea2.WaterColor = argb(0, 18, 94, 110);
		} else {
		if( GetTime() >= 10.0 && GetTime() < 19.0 )	{
			Sea.Sea2.WaterColor = argb(0, 20, 104, 120);
			if (CheckAttribute(&WeatherParams,"Rain") && sti(WeatherParams.Rain) == true){
				Sea.Fog.SeaDensity = 0.01;
				Sea.Sea2.Reflection = 0.30;
				Sea.Sea2.Transparency = 0.24;
				Sea.Sea2.WaterColor = argb(0, 16, 70, 84);
			}
		} else {
		if( GetTime() >= 19.0 && GetTime() < 21.0 )	{
			Sea.Sea2.WaterColor = argb(0, 15, 62, 80);	
		} else {
		if( GetTime() >= 21.0 && GetTime() < 23.0 ) {
			Sea.Sea2.WaterColor = argb(0, 10, 36, 50);	
		}}}}}}
	}

	Sea.Sea2.SimpleSea = sti(InterfaceStates.SimpleSea);

	//#20171220-01 Foam enable
	Sea.Sea2.FoamEnable = Whr_GetLong(aSea2, "FoamEnable");
	Sea.Sea2.FoamK = Whr_GetFloat(aSea2, "FoamK");
	Sea.Sea2.FoamV = Whr_GetFloat(aSea2, "FoamV");
	Sea.Sea2.FoamUV = Whr_GetFloat(aSea2, "FoamUV");
	Sea.Sea2.FoamTexDisturb = Whr_GetFloat(aSea2, "FoamTexDisturb");

	// Палубы абордажа стоят низко над водой (тартана 0.8): даже в шторм волна не должна их заливать.
	if (sceneLocation != -1 && !bCabinStarted && CheckAttribute(&Locations[sceneLocation], "filespath.models"))
	{
		if (findsubstr(Locations[sceneLocation].filespath.models, "decks" , 0) != -1) fMaxSeaHeight = 0.5;
	}
	Sea.MaxSeaHeight = fMaxSeaHeight;
    WhrBindNativeSeaProfiles();
    WhrUpdateNativeSeaCap();
	Sea.isDone = "";
	//Log_TestInfo("Whether Sea.MaxSeaHeight " + Sea.MaxSeaHeight);

	// boal 14/09/06 запоминаем стреднюю волну для моря (не локации)
	if (bSeaActive && !bAbordageStarted)
	{
		pchar.SystemInfo.ScaleSeaHeight = GetScaleSeaHeight();
	}
}

void WhrUpdateNativeSeaCap()
{
    if (!bSeaActive || bCabinStarted || FindLocation(pchar.location) != -1) return;
    int islandIndex = FindIsland(pchar.location);
    if (islandIndex >= 0) Sea.MaxSeaHeight = SetMaxSeaHeight(islandIndex);
    else Sea.MaxSeaHeight = 200.0;
}

void SetSeaSettings()
{
	Sea.LodScale = LodScale;
	Sea.MaxVertices = MaxVertices;
	Sea.MaxIndices = MaxIndices;
	Sea.MaxWaveDistance = MaxWaveDistance;
	Sea.MaxDim = 65536 * 8;
	Sea.MinDim = 128;
	//Sea.GridStep = GridStepPC;
	Sea.GridStep = 0.1 + 0.1 * (1.0 - stf(InterfaceStates.SeaDetails));

	Sea.Sea2.LodScale = 0.399;
	Sea.Sea2.GridStep = 0.07 + 0.1 * (1.0 - stf(InterfaceStates.SeaDetails));
}

void SetSeaGridStep(float SeaDetails)
{
	if (!IsEntity(&Sea)) { return; }

	ref mchr = GetMainCharacter();
	string sLocation = mchr.location;

	// if current location is land - return
	if(FindLocation(sLocation) != -1)
	{
		if(CheckAttribute(&locations[FindLocation(sLocation)], "fastreload"))
		{
			return;
		}
	}

	Sea.Sea2.GridStep = 0.07 + 0.1 * (1.0 - SeaDetails);

	Sea.Sea2.SimpleSea = sti(InterfaceStates.SimpleSea);
}

// boal 14.09.06 относительная высота волны
float GetScaleSeaHeight()
{
	/*
	из ядра
	float fScale = (fMaxSeaHeight >= _fAmp1 + _fAmp2) ? 1.0f : fMaxSeaHeight / (_fAmp1 + _fAmp2);

		fAmp1 = _fAmp1 * fScale;
		fAmp2 = _fAmp2 * fScale;

    будеи считать среднюю волну как (а1 + а2)/2
	*/
	float fMaxSeaHeight = 0.0;

	if (CheckAttribute(&Sea, "MaxSeaHeight")) { fMaxSeaHeight = stf(Sea.MaxSeaHeight); }

	aref arWeath = GetCurrentWeather();
	float fAmp1, fAmp2;

	fAmp1 = stf(arWeath.Sea2.Amp1);
	fAmp2 = stf(arWeath.Sea2.Amp2);

	float fScale;
	if (fMaxSeaHeight >= (fAmp1 + fAmp2))
	{
		fScale = 1.0;
	}
	else
	{
		fScale = fMaxSeaHeight / (fAmp1 + fAmp2);
	}

	fAmp1 = fAmp1 * fScale;
	fAmp2 = fAmp2 * fScale;

	return (fAmp1 + fAmp2) / 2.0;
}
