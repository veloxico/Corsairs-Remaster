// boal 14.02.06 меню дебугера
// Unified debug & Phonk missile settings UI
string totalInfo;
int idLngFile = -1;
int remInt = 0;
string textLine = "***********************************"

object DebugMenu;
int DebugMenuCount = 0;
int DebugMenuGroup = 0;
bool PhonkMissileSettings = false;
bool DebugWeatherManual = false;
int DebugWeatherStrength = 75;
int DebugStormWind = 75;
bool DebugWeatherOpenedManual = false;
int DebugWeatherOpenedStrength = 75;
int DebugWeatherOpenedWind = 75;
int PhonkMissileSection = 0;
int PhonkListSection = -1;
string PhonkLastStatus = "";
int DebugMenuLastState = 0;

void DebugWeather_Restore()
{
	// The debugger segment is unloaded after running an effect; InterfaceStates is not.
	DebugWeatherManual = false;
	DebugWeatherStrength = 75;
	if (CheckAttribute(&InterfaceStates,"DebugWeather.Manual"))
		DebugWeatherManual = sti(InterfaceStates.DebugWeather.Manual) != 0;
	if (CheckAttribute(&InterfaceStates,"DebugWeather.Strength"))
		DebugWeatherStrength = makeint(Clampf(stf(InterfaceStates.DebugWeather.Strength) * 0.01) * 100.0 + 0.5);
	// Preserve the old coupled value until a separate wind setting is chosen.
	DebugStormWind = DebugWeatherStrength;
	if (CheckAttribute(&InterfaceStates,"DebugWeather.Wind"))
		DebugStormWind = makeint(Clampf(stf(InterfaceStates.DebugWeather.Wind) * 0.01) * 100.0 + 0.5);
	DebugWeatherOpenedManual = DebugWeatherManual;
	DebugWeatherOpenedStrength = DebugWeatherStrength;
	DebugWeatherOpenedWind = DebugStormWind;
	// Seed both controls before the interface creates its native nodes.
	GameInterface.nodes.WEATHER_STRENGTH.value = Clampf((DebugWeatherStrength + 0.45) / 100.0);
	GameInterface.nodes.WEATHER_WIND.value = Clampf((DebugStormWind + 0.45) / 100.0);
}

void DebugWeather_RememberStrength(float normalized)
{
	DebugWeatherStrength = makeint(Clampf(normalized) * 100.0 + 0.5);
	InterfaceStates.DebugWeather.Strength = DebugWeatherStrength;
}

float DebugWeather_SelectedStrength()
{
	// The slider writes this value synchronously; eSlideChange is posted for later.
	if (CheckAttribute(&GameInterface,"nodes.WEATHER_STRENGTH.value"))
		DebugWeather_RememberStrength(stf(GameInterface.nodes.WEATHER_STRENGTH.value));
	return DebugWeatherStrength * 0.01;
}

void DebugWeather_RememberWind(float normalized)
{
	DebugStormWind = makeint(Clampf(normalized) * 100.0 + 0.5);
	InterfaceStates.DebugWeather.Wind = DebugStormWind;
}

float DebugWeather_SelectedWind()
{
	if (CheckAttribute(&GameInterface,"nodes.WEATHER_WIND.value"))
		DebugWeather_RememberWind(stf(GameInterface.nodes.WEATHER_WIND.value));
	return DebugStormWind * 0.01;
}

void DebugWeather_Show()
{
	bool visible = DebugMenuGroup == 1 && !PhonkMissileSettings;
	SetNodeUsing("WEATHER_MODE",visible);
	SetSelectable("WEATHER_MODE",visible);
	SetNodeUsing("WEATHER_STRENGTH",visible && DebugWeatherManual);
	SetSelectable("WEATHER_STRENGTH",visible && DebugWeatherManual);
	SetNodeUsing("WEATHER_VALUE",visible && DebugWeatherManual);
	SetNodeUsing("WEATHER_WIND",visible && DebugWeatherManual);
	SetSelectable("WEATHER_WIND",visible && DebugWeatherManual);
	SetNodeUsing("WEATHER_WIND_VALUE",visible && DebugWeatherManual);
	if (!visible) return;
	string caption = "Погода: авто";
	if (DebugWeatherManual) caption = "Погода: ручная";
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"WEATHER_MODE",0,"#" + caption);
	SetFormatedText("WEATHER_VALUE","Сила шторма: " + DebugWeatherStrength + "%");
	SetFormatedText("WEATHER_WIND_VALUE","Сила ветра: " + DebugStormWind + "%");
}

void DebugWeather_Slide()
{
	string node = GetEventData();
	int step = GetEventData();
	float value = GetEventData();
	if (DebugMenuGroup != 1 || !DebugWeatherManual || PhonkMissileSettings) return;
	if (node == "WEATHER_STRENGTH")
	{
		DebugWeather_RememberStrength(value);
		SetFormatedText("WEATHER_VALUE","Сила шторма: " + DebugWeatherStrength + "%");
	}
	if (node == "WEATHER_WIND")
	{
		DebugWeather_RememberWind(value);
		SetFormatedText("WEATHER_WIND_VALUE","Сила ветра: " + DebugStormWind + "%");
	}
}

// This is the ordinary return to sailing. Starting another named effect
// owns its own request and must not accidentally start a storm as well.
void DebugWeather_ApplyOnReturn()
{
	if (PhonkMissileSettings || !DebugWeatherManual || !bSeaActive ||
		bAbordageStarted || IsEntity(&worldMap) || !IsEntity(&Sea) ||
		!IsEntity(&Weather) || GreatRecipe_Locked()) return;
	// Click/Return can beat the posted slide event. Read both native positions.
	float strength = DebugWeather_SelectedStrength();
	float wind = DebugWeather_SelectedWind();
	if (DebugWeatherOpenedManual && DebugWeatherOpenedStrength == DebugWeatherStrength &&
		DebugWeatherOpenedWind == DebugStormWind) return;
	Whr_RequestWeather(strength, strength, 30.0 * wind, 600.0, false, false);
	DebugWeatherOpenedManual = true;
	DebugWeatherOpenedStrength = DebugWeatherStrength;
	DebugWeatherOpenedWind = DebugStormWind;
}

bool DebugWeather_Tsunami(int shape)
{
	if (!DebugWeatherManual)
	{
		if (shape == 1) return SeaTsunami_StartMapWithShape(1);
		return SeaTsunami_Start();
	}
	float strength = DebugWeather_SelectedStrength();
	if (IsEntity(&worldMap)) return SeaTsunami_StartMapWithStrength(shape,strength);
	return SeaTsunami_StartWithSeverity(strength);
}

int PhonkWarhead_Id(int row)
{
	if (row == 0) return 0;
	if (row == 1) return 1;
	if (row == 2) return 2;
	if (row == 3) return 4;
	if (row == 4) return PHONK_WARHEAD_THERMOBARIC;
	if (row == 5) return PHONK_WARHEAD_TANDEM;
	if (row == 6) return PHONK_WARHEAD_KINETIC;
	if (row == 7) return 5;
	return -1;
}

string PhonkWarhead_Name(int id)
{
	if (id == 0) return "Ядерная";
	if (id == 1 || id == 3) return "Фугасная";
	if (id == 2) return "Кассетная";
	if (id == 4) return "Зажигательная";
	if (id == PHONK_WARHEAD_THERMOBARIC) return "Термобарическая";
	if (id == PHONK_WARHEAD_TANDEM) return SeaPhonk_FocusedImpactLabel();
	if (id == PHONK_WARHEAD_KINETIC) return "Кинетический лом";
	if (id == 5) return "Случайная";
	return "";
}

string PhonkMissile_RoleDesc(int type)
{
	switch (type)
	{
		case 0: return "Кинжал — аэробаллистическая гиперзвуковая ракета с высоким заходом и скоростным пикированием."; break;
		case 1: return "Калибр — крылатая ракета с огибанием островов и маловысотным выходом на цель."; break;
		case 2: return "Шторм — тяжёлая баллистическая ракета с высокой параболической траекторией."; break;
		case 3: return "Случайная — выбирает случайную ударную ракету при каждом пуске."; break;
		case 4: return "Орешник — баллистическая ракета с крутым высотным ударом; на малых дистанциях заходит по дуге."; break;
		case 5: return "Пэтриот (ПВО) — управляемый зенитный перехватчик: захватывает воздушные цели в зоне прицела или летит по лучу."; break;
		case 6: return "Панцирь (ПВО) — быстрая зенитная ракета ближнего перехвата с упреждением по любым ракетам в воздухе."; break;
		case 7: return "Циркон — гиперзвуковая противокорабельная ракета: плавный разгон, полёт над водой и терминальная горка."; break;
	}
	return "";
}

string PhonkMissile_SpawnClassName(int shipClass)
{
	switch (shipClass)
	{
		case 1: return "биланчета"; break;
		case 2: return "корвет"; break;
		case 3: return "фрегат"; break;
		case 4: return "линкор"; break;
		case 5: return "мановар"; break;
	}
	return "случайный";
}

string PhonkMissile_SpawnDefenseName(int dtype)
{
	if (dtype == 0) return "Панцирь";
	if (dtype == 1) return "Patriot";
	if (dtype == 4) return "Панцирь + Patriot 10%";
	return "случайный";
}

string PhonkMissile_PlayerDefenseName(int dtype)
{
	if (dtype == 1) return "Patriot";
	if (dtype == 3) return "Панцирь + Patriot 10%";
	return "Панцирь";
}

float PhonkMissile_Multiplier(string path)
{
	float value = 1.0;
	if (CheckAttribute(pchar,path)) value = stf(pchar.(path));
	if (value < 0.25) value = 0.25;
	if (value > 4.0) value = 4.0;
	return value;
}

float PhonkMissile_WarheadScale(string path)
{
	float value = 1.0;
	if (CheckAttribute(pchar,path)) value = stf(pchar.(path));
	if (value < 0.5) value = 0.5;
	if (value > 2.0) value = 2.0;
	return value;
}

float PhonkMissile_StepNorm(int curStep, int steps)
{
	if (steps <= 0) return 0.0;
	if (curStep <= 0) return 0.0;
	if (curStep >= steps) return 1.0;
	return Clampf((curStep + 0.45) / steps);
}

void PhonkMissile_HideSlider(int idx)
{
	SetNodeUsing("PHONK_SLIDE_LBL" + idx,false);
	SetNodeUsing("PHONK_SLIDE_VAL" + idx,false);
	SetNodeUsing("PHONK_SLIDE" + idx,false);
	SetSelectable("PHONK_SLIDE" + idx,false);
}

void PhonkMissile_SetSlider(int idx, string title, string valueText, int steps, int curStep, bool syncPos)
{
	string slideNode = "PHONK_SLIDE" + idx;
	SetNodeUsing("PHONK_SLIDE_LBL" + idx,true);
	SetNodeUsing("PHONK_SLIDE_VAL" + idx,true);
	SetNodeUsing(slideNode,true);
	SetSelectable(slideNode,true);
	SetFormatedText("PHONK_SLIDE_LBL" + idx, title);
	SetFormatedText("PHONK_SLIDE_VAL" + idx, valueText);
	if (syncPos)
	{
		SendMessage(&GameInterface,"lsll",MSG_INTERFACE_MSG_TO_NODE,slideNode,1,steps);
		SendMessage(&GameInterface,"lslf",MSG_INTERFACE_MSG_TO_NODE,slideNode,3,PhonkMissile_StepNorm(curStep, steps));
	}
}

void PhonkMissile_ListRefresh()
{
	bool warheads = PhonkMissileSection == 1;
	int current = sti(Sea.Phonk.MissileWarhead);
	if (current == 3) current = 1;
	int activeRow = sti(Sea.Phonk.MissileType) + 1;
	int headRow;
	if (warheads)
	{
		activeRow = 1;
		for (headRow = 0; headRow < 8; headRow++)
		{
			if (PhonkWarhead_Id(headRow) == current) activeRow = headRow + 1;
		}
	}
	int selected = activeRow;
	if (PhonkListSection == PhonkMissileSection && CheckAttribute(&GameInterface,"PHONK_MISSILES.select"))
		selected = sti(GameInterface.PHONK_MISSILES.select);
	PhonkListSection = PhonkMissileSection;
	DeleteAttribute(&GameInterface,"PHONK_MISSILES");
	int type = 0;
	string name = SeaPhonk_MissileName(type);
	if (warheads) name = PhonkWarhead_Name(PhonkWarhead_Id(type));
	while (name != "")
	{
		string row = "tr" + (type + 1);
		bool isCurrent = (warheads && PhonkWarhead_Id(type) == current) || (!warheads && type == sti(Sea.Phonk.MissileType));
		GameInterface.PHONK_MISSILES.(row).td1.str = name;
		GameInterface.PHONK_MISSILES.(row).td2.align = "right";
		if (isCurrent)
		{
			GameInterface.PHONK_MISSILES.(row).td1.color = argb(255,255,232,148);
			GameInterface.PHONK_MISSILES.(row).td2.str = "[*]";
			GameInterface.PHONK_MISSILES.(row).td2.color = argb(255,255,222,120);
			GameInterface.PHONK_MISSILES.(row).speccolor = argb(52,210,170,84);
		}
		else
		{
			GameInterface.PHONK_MISSILES.(row).td1.color = argb(255,216,226,236);
			GameInterface.PHONK_MISSILES.(row).td2.str = "";
		}
		type = type + 1;
		name = SeaPhonk_MissileName(type);
		if (warheads) name = PhonkWarhead_Name(PhonkWarhead_Id(type));
	}
	if (selected < 1 || selected > type) selected = activeRow;
	GameInterface.PHONK_MISSILES.select = selected;
	GameInterface.PHONK_MISSILES.top = 0;
	Table_UpdateWindow("PHONK_MISSILES");
}

void PhonkMissile_ListSelect(int type)
{
	if (!PhonkMissileSettings || type < 0) return;
	PhonkLastStatus = "";
	if (PhonkMissileSection == 1)
	{
		int head = PhonkWarhead_Id(type);
		if (head < 0) return;
		Sea.Phonk.MissileWarhead = head;
		GameInterface.PHONK_MISSILES.select = type + 1;
		PhonkMissile_RefreshFull(true);
		return;
	}
	if (PhonkMissileSection != 0 || SeaPhonk_MissileName(type) == "") return;
	Sea.Phonk.MissileType = type;
	Sea.Phonk.Weapon = 7;
	GameInterface.PHONK_MISSILES.select = type + 1;
	PhonkMissile_RefreshFull(true);
}

void PhonkMissile_TableClick()
{
	string node = GetEventData();
	int row = GetEventData();
	if (node == "PHONK_MISSILES") PhonkMissile_ListSelect(row);
}

void PhonkMissile_TableActivate()
{
	string node = GetEventData();
	int row = GetEventData();
	if (node == "PHONK_MISSILES") PhonkMissile_ListSelect(row);
}

void SeaPhonk_SyncEnemyCannons()
{
	if (!CheckAttribute(pchar,"SeaPhonk.Enemy.CannonsEnabled")) pchar.SeaPhonk.Enemy.CannonsEnabled = 1;
	if (!CheckAttribute(pchar,"SeaPhonk.Enemy.CannonRange")) pchar.SeaPhonk.Enemy.CannonRange = 0;
	if (IsEntity(&Sea))
	{
		Sea.Phonk.EnemyCannonsEnabled = sti(pchar.SeaPhonk.Enemy.CannonsEnabled) != 0;
		Sea.Phonk.EnemyCannonRange = sti(pchar.SeaPhonk.Enemy.CannonRange);
	}
}

string PhonkMissile_SpawnSummary()
{
	string cannonText = "ВЫКЛ";
	if (sti(pchar.SeaPhonk.Enemy.CannonsEnabled))
	{
		int cRange = sti(pchar.SeaPhonk.Enemy.CannonRange);
		if (cRange > 0) cannonText = "до " + cRange + " м";
		else cannonText = "штатные";
	}
	string summary = "Спавн: " + PhonkMissile_SpawnClassName(sti(pchar.SeaPhonk.Spawn.ShipClass));
	int dist = sti(pchar.SeaPhonk.Spawn.Distance);
	if (dist > 0) summary += ", " + dist + " м";
	else summary += ", авто";
	summary += "  |  Пушки врагов: " + cannonText;
	if (sti(pchar.SeaPhonk.Spawn.Custom))
	{
		summary += NewStr() + "Ракеты цели: " + SeaPhonk_MissileName(sti(pchar.SeaPhonk.Spawn.MissileType));
		summary += " (" + PhonkWarhead_Name(sti(pchar.SeaPhonk.Spawn.Warhead)) + ")";
		summary += ", залп " + sti(pchar.SeaPhonk.Spawn.Volley);
		summary += ", пауза " + FloatToString(stf(pchar.SeaPhonk.Spawn.FireInterval), 1) + " с";
		int mRange = sti(pchar.SeaPhonk.Spawn.MissileRange);
		if (mRange > 0) summary += ", дист. до " + mRange + " м";
	}
	else
	{
		summary += NewStr() + "Ракеты цели: случайные (1–5 в залпе)";
	}
	if (!sti(pchar.SeaPhonk.Spawn.DefenseEnabled))
	{
		summary += NewStr() + "ПВО цели: выключена";
	}
	else if (sti(pchar.SeaPhonk.Spawn.DefenseCustom))
	{
		summary += NewStr() + "ПВО цели: " + PhonkMissile_SpawnDefenseName(sti(pchar.SeaPhonk.Spawn.AirDefenseType));
		summary += ", " + sti(pchar.SeaPhonk.Spawn.DefenseRange) + " м, пауза " + FloatToString(stf(pchar.SeaPhonk.Spawn.DefenseInterval), 2) + " с, макс " + sti(pchar.SeaPhonk.Spawn.DefenseMax) + " (" + sti(pchar.SeaPhonk.Spawn.DefensePerTarget) + "/цель)";
	}
	else
	{
		summary += NewStr() + "ПВО цели: случайные параметры";
	}
	return summary;
}

void PhonkMissile_RefreshFull(bool syncSliders)
{
	int i;
	int val;
	float fval;
	string label;
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY0",0,"#Ракета");
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY1",0,"#Боеголовка");
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY2",0,"#Моё ПВО");
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY3",0,"#Спавн и бой");
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY4",0,"#Ракеты цели");
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY5",0,"#ПВО цели");
	for (i = 0; i < 8; i++) SetNodeUsing("SELECTED" + i, i == PhonkMissileSection);

	bool isListTab = PhonkMissileSection == 0 || PhonkMissileSection == 1;
	SetNodeUsing("PHONK_MISSILES", isListTab);
	SetSelectable("PHONK_MISSILES", isListTab);
	SetNodeUsing("PHONK_MISSILES_SCROLL", false);
	SetSelectable("PHONK_MISSILES_SCROLL", false);

	int actionCount = 0;
	if (PhonkMissileSection >= 2) actionCount = 4;
	for (i = 0; i < 4; i++)
	{
		bool showAct = i < actionCount;
		SetNodeUsing("ACTION" + i, showAct);
		SetSelectable("ACTION" + i, showAct);
	}
	SetNodeUsing("PHONK_LEFT_HINT", PhonkMissileSection >= 2);

	SetNodeUsing("PHONK_TOGGLE0", PhonkMissileSection == 0);
	SetSelectable("PHONK_TOGGLE0", PhonkMissileSection == 0);
	SetNodeUsing("PHONK_RIGHT_HDR", PhonkMissileSection != 0);

	for (i = 0; i < 4; i++) PhonkMissile_HideSlider(i);

	bool nuclear = sti(Sea.Phonk.MissileWarhead) == 0;
	bool cluster = sti(Sea.Phonk.MissileWarhead) == 2;
	int curMissile = sti(Sea.Phonk.MissileType);
	int curWarhead = sti(Sea.Phonk.MissileWarhead);
	if (curWarhead == 3) curWarhead = 1;

	if (PhonkMissileSection == 0)
	{
		SetFormatedText("SECTION_TITLE", "Ракета  —  " + SeaPhonk_MissileName(curMissile));
		if (syncSliders) PhonkMissile_ListRefresh();
		if (sti(Sea.Phonk.MissileHoming) != 0) label = "Наведение: ВКЛ";
		else label = "Наведение: ВЫКЛ";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"PHONK_TOGGLE0",0,"#" + label);

		int intervalStep = makeint(stf(Sea.Phonk.NuclearInterval) * 10.0 + 0.5);
		PhonkMissile_SetSlider(0, "Интервал залпа", FloatToString(stf(Sea.Phonk.NuclearInterval), 1) + " с", 100, intervalStep, syncSliders);

		if (curMissile != 3)
		{
			string missilePath = "SeaPhonk.Missile" + curMissile + ".";
			float speedMult = PhonkMissile_Multiplier(missilePath + "Speed");
			float accelMult = PhonkMissile_Multiplier(missilePath + "Acceleration");
			int speedStep = makeint((speedMult - 0.25) / 0.05 + 0.5);
			int accelStep = makeint((accelMult - 0.25) / 0.05 + 0.5);
			PhonkMissile_SetSlider(1, "Скорость", "x" + FloatToString(speedMult, 2), 75, speedStep, syncSliders);
			PhonkMissile_SetSlider(2, "Ускорение", "x" + FloatToString(accelMult, 2), 75, accelStep, syncSliders);
		}
		int rangeVal = sti(Sea.Phonk.MissileRange);
		int rangeStep = makeint((rangeVal - 500.0) / 250.0 + 0.5);
		PhonkMissile_SetSlider(3, "Дальность пуска", rangeVal + " м", 78, rangeStep, syncSliders);

		label = PhonkMissile_RoleDesc(curMissile);
		label += NewStr() + "Активная БЧ: " + PhonkWarhead_Name(curWarhead) + "  |  Дальность: " + rangeVal + " м";
	}
	else if (PhonkMissileSection == 1)
	{
		SetFormatedText("SECTION_TITLE", "Боеголовка  —  " + PhonkWarhead_Name(curWarhead));
		if (syncSliders) PhonkMissile_ListRefresh();
		if (curWarhead == 5)
		{
			SetFormatedText("PHONK_RIGHT_HDR", "Случайный выбор при каждом пуске");
		}
		else
		{
			SetFormatedText("PHONK_RIGHT_HDR", "Параметры боеголовки");
			if (nuclear)
			{
				PhonkMissile_SetSlider(0, "Зарядов в ракете", "" + sti(Sea.Phonk.NuclearWarheads), 19, sti(Sea.Phonk.NuclearWarheads) - 1, syncSliders);
				PhonkMissile_SetSlider(1, "Мощность (уровень)", "" + sti(Sea.Phonk.NuclearPowerLimit), 9, sti(Sea.Phonk.NuclearPowerLimit) - 1, syncSliders);
			}
			else
			{
				string wSetting = "SeaPhonk.Warhead" + curWarhead;
				float wPower = PhonkMissile_WarheadScale(wSetting + ".Power");
				float wRadius = PhonkMissile_WarheadScale(wSetting + ".Radius");
				int pStep = makeint((wPower - 0.5) / 0.05 + 0.5);
				int rStep = makeint((wRadius - 0.5) / 0.05 + 0.5);
				float wBal = -1.0;
				if (CheckAttribute(&Sea, "Phonk.WarheadBalance")) wBal = stf(Sea.Phonk.WarheadBalance);
				int bStep = 0;
				string bText = "Авто";
				if (wBal >= 0.0)
				{
					bStep = 1 + makeint(wBal * 20.0 + 0.5);
					if (bStep < 1) bStep = 1;
					if (bStep > 21) bStep = 21;
					int pct = (bStep - 1) * 5;
					if (curWarhead == PHONK_WARHEAD_KINETIC) bText = "" + pct + "% (вес)";
					else bText = "" + (100 - pct) + "/" + pct + " (К/ВВ)";
				}
				if (cluster)
				{
					PhonkMissile_SetSlider(0, "Суббоеприпасы", "" + sti(Sea.Phonk.ClusterCount), 10, sti(Sea.Phonk.ClusterCount) - 20, syncSliders);
					PhonkMissile_SetSlider(1, "Множитель урона", "x" + FloatToString(wPower, 2), 30, pStep, syncSliders);
					PhonkMissile_SetSlider(2, "Радиус поражения", "x" + FloatToString(wRadius, 2), 30, rStep, syncSliders);
					PhonkMissile_SetSlider(3, "Баланс Кинетика/ВВ", bText, 21, bStep, syncSliders);
				}
				else if (curWarhead == PHONK_WARHEAD_KINETIC)
				{
					PhonkMissile_SetSlider(0, "Множитель урона", "x" + FloatToString(wPower, 2), 30, pStep, syncSliders);
					PhonkMissile_SetSlider(1, "Вес лома (Авто/ручн)", bText, 21, bStep, syncSliders);
				}
				else
				{
					PhonkMissile_SetSlider(0, "Множитель урона", "x" + FloatToString(wPower, 2), 30, pStep, syncSliders);
					PhonkMissile_SetSlider(1, "Радиус поражения", "x" + FloatToString(wRadius, 2), 30, rStep, syncSliders);
					PhonkMissile_SetSlider(2, "Баланс Кинетика/ВВ", bText, 21, bStep, syncSliders);
				}
			}
		}
		switch (curWarhead)
		{
			case 0: label = "Ядерная — мощный взрыв и ударная волна поражают большую акваторию."; break;
			case 1: label = "Фугасная — сбалансированный взрыв: рвёт паруса и экипаж осколками, ровный урон по корпусу."; break;
			case 2: label = "Кассетная — раскрывается в воздухе спиралью суббоеприпасов; при прямом попадании бьёт как фугасная."; break;
			case 4: label = "Зажигательная — сниженный фугасный импульс, но сильный стойкий пожар по корпусу и рангоуту."; break;
			case 5: label = "Случайная — при каждом пуске подбирает случайную неядерную боеголовку."; break;
			case PHONK_WARHEAD_TANDEM: label = SeaPhonk_FocusedImpactLabel() + " — направленная кумулятивная струя пробивает корпус и форты по оси, слабый сплэш."; break;
			case PHONK_WARHEAD_THERMOBARIC: label = "Термобарическая — широкий объёмный взрыв, ударный толчок по корпусу и тяжёлое поражение экипажа."; break;
			case PHONK_WARHEAD_KINETIC: label = "Кинетический лом — ноль ВВ, чисто инерционный удар массой; лёгкий лом быстрее разгоняется, тяжёлый глубже пробивает и хуже сбивается с курса ПВО."; break;
		}
	}
	else if (PhonkMissileSection == 2)
	{
		SetFormatedText("SECTION_TITLE", "Моё ПВО (корабль игрока)");
		SetFormatedText("PHONK_RIGHT_HDR", "Параметры авто-перехвата");
		bool adAvail = CheckAttribute(&Sea,"Phonk.AirDefenseAvailable") && sti(Sea.Phonk.AirDefenseAvailable) != 0;
		if (!adAvail) label = "ПВО: недоступна";
		else if (sti(Sea.Phonk.AirDefenseEnabled) != 0) label = "ПВО: ВКЛ";
		else label = "ПВО: ВЫКЛ";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION0",0,"#" + label);
		if (sti(Sea.Phonk.AirDefenseEconomy) != 0) label = "Режим: экономный";
		else label = "Режим: полный";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION1",0,"#" + label);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION2",0,"#Тип: " + PhonkMissile_PlayerDefenseName(sti(Sea.Phonk.AirDefenseType)));
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION3",0,"#На цель: до " + sti(Sea.Phonk.AirDefensePerTarget));

		int adRange = sti(Sea.Phonk.AirDefenseRange);
		float adInt = stf(Sea.Phonk.AirDefenseInterval);
		int adMax = sti(Sea.Phonk.AirDefenseMax);
		PhonkMissile_SetSlider(0, "Дальность перехвата", adRange + " м", 76, makeint((adRange - 400.0) / 100.0 + 0.5), syncSliders);
		PhonkMissile_SetSlider(1, "Интервал пуска", FloatToString(adInt, 2) + " с", 98, makeint((adInt - 0.1) / 0.05 + 0.5), syncSliders);
		PhonkMissile_SetSlider(2, "Макс. в воздухе", "" + adMax, 31, adMax - 1, syncSliders);

		SetFormatedText("PHONK_LEFT_HINT", "Экономный режим бережёт перехватчики на неопасные цели." + NewStr() + "Полный режим сбивает все ракеты в зоне.");
		label = "Автоматическая ПВО вашего корабля: " + PhonkMissile_PlayerDefenseName(sti(Sea.Phonk.AirDefenseType)) + ", дальность " + adRange + " м, пауза " + FloatToString(adInt, 2) + " с, до " + adMax + " в воздухе.";
	}
	else if (PhonkMissileSection == 3)
	{
		SetFormatedText("SECTION_TITLE", "Спавн и бой в море");
		SetFormatedText("PHONK_RIGHT_HDR", "Дистанция спавна и пушек");
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION0",0,"#Класс: " + PhonkMissile_SpawnClassName(sti(pchar.SeaPhonk.Spawn.ShipClass)));
		if (sti(pchar.SeaPhonk.Enemy.CannonsEnabled) != 0) label = "Пушки врагов: ВКЛ";
		else label = "Пушки врагов: ВЫКЛ";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION1",0,"#" + label);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION2",0,"#Применить к живым в море");
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION3",0,"#Убрать спавн-корабли");

		val = sti(pchar.SeaPhonk.Spawn.Distance);
		int distStep = makeint(val / 250.0 + 0.5);
		if (distStep < 0) distStep = 0;
		if (distStep > 80) distStep = 80;
		if (val <= 0) label = "авто";
		else label = val + " м";
		PhonkMissile_SetSlider(0, "Дистанция спавна", label, 80, distStep, syncSliders);

		val = sti(pchar.SeaPhonk.Enemy.CannonRange);
		int cRangeStep = 0;
		if (val <= 0) label = "штатная";
		else
		{
			label = val + " м";
			cRangeStep = makeint((val - 100.0) / 50.0 + 0.5);
			if (cRangeStep < 1) cRangeStep = 1;
			if (cRangeStep > 78) cRangeStep = 78;
		}
		PhonkMissile_SetSlider(1, "Дальность пушек врагов", label, 78, cRangeStep, syncSliders);

		SetFormatedText("PHONK_LEFT_HINT", "Авто-дистанция: враг на 8250 м, союзник на 600 м." + NewStr() + "Пушки врагов: отключение оставляет им только ракеты.");
		label = PhonkMissile_SpawnSummary();
	}
	else if (PhonkMissileSection == 4)
	{
		SetFormatedText("SECTION_TITLE", "Ракетное вооружение цели");
		SetFormatedText("PHONK_RIGHT_HDR", "Залп и дистанция пуска");
		if (sti(pchar.SeaPhonk.Spawn.Custom) != 0) label = "Вооружение: своё";
		else label = "Вооружение: случайное";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION0",0,"#" + label);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION1",0,"#Ракета: " + SeaPhonk_MissileName(sti(pchar.SeaPhonk.Spawn.MissileType)));
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION2",0,"#БЧ: " + PhonkWarhead_Name(sti(pchar.SeaPhonk.Spawn.Warhead)));
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION3",0,"#Применить к живым в море");

		val = sti(pchar.SeaPhonk.Spawn.Volley);
		if (val < 1) val = 1;
		if (val > 16) val = 16;
		PhonkMissile_SetSlider(0, "Ракет в залпе", "" + val, 15, val - 1, syncSliders);

		fval = stf(pchar.SeaPhonk.Spawn.FireInterval);
		if (fval < 1.0) fval = 1.0;
		if (fval > 20.0) fval = 20.0;
		PhonkMissile_SetSlider(1, "Пауза между залпами", FloatToString(fval, 1) + " с", 38, makeint((fval - 1.0) / 0.5 + 0.5), syncSliders);

		val = sti(pchar.SeaPhonk.Spawn.MissileRange);
		int mrStep = 0;
		if (val <= 0) label = "без лимита";
		else
		{
			label = val + " м";
			mrStep = makeint((val - 500.0) / 500.0 + 0.5);
			if (mrStep < 1) mrStep = 1;
			if (mrStep > 39) mrStep = 39;
		}
		PhonkMissile_SetSlider(2, "Макс. дальность пуска", label, 39, mrStep, syncSliders);

		SetFormatedText("PHONK_LEFT_HINT", "Случайное выбирает тип, БЧ и залп (1–5) при спавне." + NewStr() + "Своё задаёт точный залп при спавне и обновлении.");
		label = PhonkMissile_SpawnSummary();
	}
	else
	{
		SetFormatedText("SECTION_TITLE", "ПВО цели (спавн и живые враги)");
		SetFormatedText("PHONK_RIGHT_HDR", "Параметры ПВО цели");
		if (sti(pchar.SeaPhonk.Spawn.DefenseEnabled) != 0) label = "ПВО цели: ВКЛ";
		else label = "ПВО цели: ВЫКЛ";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION0",0,"#" + label);
		if (sti(pchar.SeaPhonk.Spawn.DefenseCustom) != 0) label = "Режим: свой";
		else label = "Режим: случайный";
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION1",0,"#" + label);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION2",0,"#Тип: " + PhonkMissile_SpawnDefenseName(sti(pchar.SeaPhonk.Spawn.AirDefenseType)));
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"ACTION3",0,"#Применить к живым в море");

		int eRange = sti(pchar.SeaPhonk.Spawn.DefenseRange);
		float eInt = stf(pchar.SeaPhonk.Spawn.DefenseInterval);
		int eMax = sti(pchar.SeaPhonk.Spawn.DefenseMax);
		int ePerTarget = SeaPhonk_DefensePerTarget(sti(pchar.SeaPhonk.Spawn.DefensePerTarget));
		PhonkMissile_SetSlider(0, "Дальность ПВО цели", eRange + " м", 76, makeint((eRange - 400.0) / 100.0 + 0.5), syncSliders);
		PhonkMissile_SetSlider(1, "Интервал пуска", FloatToString(eInt, 2) + " с", 98, makeint((eInt - 0.1) / 0.05 + 0.5), syncSliders);
		PhonkMissile_SetSlider(2, "Макс. в воздухе", "" + eMax, 31, eMax - 1, syncSliders);
		PhonkMissile_SetSlider(3, "На 1 ракету (слотов)", "" + ePerTarget, 7, ePerTarget - 1, syncSliders);

		SetFormatedText("PHONK_LEFT_HINT", "Свой режим применяет все ползунки справа к спавну." + NewStr() + "Нажмите «Применить», чтобы обновить цели на воде.");
		label = PhonkMissile_SpawnSummary();
	}

	if (PhonkLastStatus != "") label = PhonkLastStatus + NewStr() + label;
	SetFormatedText("DEBUGER_INFO", label);
}

void PhonkMissile_Refresh()
{
	PhonkMissile_RefreshFull(true);
}

void PhonkMissile_ResetSection()
{
	if (PhonkMissileSection == 0)
	{
		int mType = sti(Sea.Phonk.MissileType);
		Sea.Phonk.MissileHoming = 1;
		Sea.Phonk.NuclearInterval = 1.0;
		Sea.Phonk.MissileRange = 9000;
		if (mType != 3)
		{
			string mSpeedPath = "SeaPhonk.Missile" + mType + ".Speed";
			string mAccelPath = "SeaPhonk.Missile" + mType + ".Acceleration";
			pchar.(mSpeedPath) = 1.0;
			pchar.(mAccelPath) = 1.0;
		}
		PhonkLastStatus = "Параметры ракеты сброшены к стандартным.";
	}
	else if (PhonkMissileSection == 1)
	{
		int wType = sti(Sea.Phonk.MissileWarhead);
		if (wType == 3) wType = 1;
		if (wType == 0)
		{
			Sea.Phonk.NuclearWarheads = 1;
			Sea.Phonk.NuclearPowerLimit = 1;
		}
		else if (wType != 5)
		{
			if (wType == 2) Sea.Phonk.ClusterCount = 24;
			string wPowerPath = "SeaPhonk.Warhead" + wType + ".Power";
			string wRadiusPath = "SeaPhonk.Warhead" + wType + ".Radius";
			pchar.(wPowerPath) = 1.0;
			pchar.(wRadiusPath) = 1.0;
		}
		PhonkLastStatus = "Параметры боеголовки сброшены к стандартным.";
	}
	else if (PhonkMissileSection == 2)
	{
		Sea.Phonk.AirDefenseEconomy = 1;
		Sea.Phonk.AirDefenseType = 3;
		pchar.SeaPhonk.AirDefenseType = 3;
		Sea.Phonk.AirDefensePerTarget = 3;
		pchar.SeaPhonk.AirDefensePerTarget = 3;
		Sea.Phonk.AirDefenseRange = 3000;
		Sea.Phonk.AirDefenseInterval = 0.15;
		Sea.Phonk.AirDefenseMax = 12;
		PhonkLastStatus = "Настройки вашего ПВО сброшены к стандартным.";
	}
	else if (PhonkMissileSection == 3)
	{
		pchar.SeaPhonk.Enemy.CannonsEnabled = 1;
		pchar.SeaPhonk.Enemy.CannonRange = 0;
		SeaPhonk_SyncEnemyCannons();
		pchar.SeaPhonk.Spawn.ShipClass = 0;
		pchar.SeaPhonk.Spawn.Distance = 0;
		PhonkLastStatus = "Параметры спавна и пушек врагов сброшены.";
	}
	else if (PhonkMissileSection == 4)
	{
		pchar.SeaPhonk.Spawn.Custom = 0;
		pchar.SeaPhonk.Spawn.MissileType = 3;
		pchar.SeaPhonk.Spawn.Warhead = 5;
		pchar.SeaPhonk.Spawn.Volley = 3;
		pchar.SeaPhonk.Spawn.FireInterval = 5.0;
		pchar.SeaPhonk.Spawn.MissileRange = 0;
		PhonkLastStatus = "Ракетное вооружение цели сброшено.";
	}
	else
	{
		pchar.SeaPhonk.Spawn.DefenseEnabled = 1;
		pchar.SeaPhonk.Spawn.DefenseCustom = 0;
		pchar.SeaPhonk.Spawn.AirDefenseType = 2;
		pchar.SeaPhonk.Spawn.DefenseRange = 1600;
		pchar.SeaPhonk.Spawn.DefenseInterval = 0.3;
		pchar.SeaPhonk.Spawn.DefenseMax = 4;
		pchar.SeaPhonk.Spawn.DefensePerTarget = 3;
		pchar.SeaPhonk.Spawn.DefenseSpeed = 600;
		PhonkLastStatus = "Настройки ПВО цели сброшены к стандартным.";
	}
	PhonkMissile_RefreshFull(true);
}

void PhonkMissile_Command(string node)
{
	int updated;
	int warhead;
	int dCur;
	PhonkLastStatus = "";
	if (node == "CATEGORY0" || node == "CATEGORY1" || node == "CATEGORY2" ||
	    node == "CATEGORY3" || node == "CATEGORY4" || node == "CATEGORY5")
	{
		if (node == "CATEGORY0") PhonkMissileSection = 0;
		if (node == "CATEGORY1") PhonkMissileSection = 1;
		if (node == "CATEGORY2") PhonkMissileSection = 2;
		if (node == "CATEGORY3") PhonkMissileSection = 3;
		if (node == "CATEGORY4") PhonkMissileSection = 4;
		if (node == "CATEGORY5") PhonkMissileSection = 5;
		PhonkMissile_RefreshFull(true);
		return;
	}
	if (node == "PHONK_SPAWN_ENEMY")
	{
		if (SeaPhonkTest_Start()) PhonkLastStatus = "Создан вражеский корабль.";
		else PhonkLastStatus = "Не удалось создать врага (нужно море и свободный слот).";
		PhonkMissile_RefreshFull(false);
		return;
	}
	if (node == "PHONK_SPAWN_ALLY")
	{
		if (SeaPhonkTest_StartAlly()) PhonkLastStatus = "Создан союзный корабль.";
		else PhonkLastStatus = "Не удалось создать союзника (нужно море и свободный слот).";
		PhonkMissile_RefreshFull(false);
		return;
	}
	if (node == "PHONK_RESET_BTN")
	{
		PhonkMissile_ResetSection();
		return;
	}
	if (PhonkMissileSection == 0)
	{
		if (node == "PHONK_TOGGLE0") Sea.Phonk.MissileHoming = !sti(Sea.Phonk.MissileHoming);
	}
	else if (PhonkMissileSection == 2)
	{
		switch (node)
		{
			case "ACTION0":
				if (CheckAttribute(&Sea,"Phonk.AirDefenseAvailable") && sti(Sea.Phonk.AirDefenseAvailable) != 0)
					Sea.Phonk.AirDefenseEnabled = !sti(Sea.Phonk.AirDefenseEnabled);
			break;
			case "ACTION1":
				Sea.Phonk.AirDefenseEconomy = !sti(Sea.Phonk.AirDefenseEconomy);
			break;
			case "ACTION2":
				Sea.Phonk.AirDefenseType = SeaPhonk_PlayerDefenseType((sti(Sea.Phonk.AirDefenseType) + 1) % 4);
				pchar.SeaPhonk.AirDefenseType = sti(Sea.Phonk.AirDefenseType);
			break;
			case "ACTION3":
				Sea.Phonk.AirDefensePerTarget = sti(Sea.Phonk.AirDefensePerTarget) % 8 + 1;
				pchar.SeaPhonk.AirDefensePerTarget = sti(Sea.Phonk.AirDefensePerTarget);
			break;
		}
	}
	else if (PhonkMissileSection == 3)
	{
		switch (node)
		{
			case "ACTION0":
				pchar.SeaPhonk.Spawn.ShipClass = (sti(pchar.SeaPhonk.Spawn.ShipClass) + 1) % 6;
			break;
			case "ACTION1":
				pchar.SeaPhonk.Enemy.CannonsEnabled = !sti(pchar.SeaPhonk.Enemy.CannonsEnabled);
				SeaPhonk_SyncEnemyCannons();
			break;
			case "ACTION2":
				SeaPhonk_SyncEnemyCannons();
				updated = SeaPhonkTest_ApplyToLive();
				PhonkLastStatus = "Настройки применены в море; обновлено спавн-кораблей: " + updated + ".";
			break;
			case "ACTION3":
				SeaPhonkTest_Stop();
				PhonkLastStatus = "Созданные тестовые корабли убраны с моря.";
			break;
		}
	}
	else if (PhonkMissileSection == 4)
	{
		switch (node)
		{
			case "ACTION0":
				pchar.SeaPhonk.Spawn.Custom = !sti(pchar.SeaPhonk.Spawn.Custom);
			break;
			case "ACTION1":
				pchar.SeaPhonk.Spawn.MissileType = SeaPhonk_NextAttackMissileType(sti(pchar.SeaPhonk.Spawn.MissileType));
				pchar.SeaPhonk.Spawn.Custom = 1;
			break;
			case "ACTION2":
				warhead = sti(pchar.SeaPhonk.Spawn.Warhead);
				if (warhead == 5) warhead = 1;
				else if (warhead == 1) warhead = 2;
				else if (warhead == 2) warhead = 4;
				else if (warhead == 4) warhead = PHONK_WARHEAD_THERMOBARIC;
				else if (warhead == PHONK_WARHEAD_THERMOBARIC) warhead = PHONK_WARHEAD_TANDEM;
				else if (warhead == PHONK_WARHEAD_TANDEM) warhead = PHONK_WARHEAD_KINETIC;
				else warhead = 5;
				pchar.SeaPhonk.Spawn.Warhead = warhead;
				pchar.SeaPhonk.Spawn.Custom = 1;
			break;
			case "ACTION3":
				SeaPhonk_SyncEnemyCannons();
				updated = SeaPhonkTest_ApplyToLive();
				PhonkLastStatus = "Вооружение применено в море; обновлено спавн-кораблей: " + updated + ".";
			break;
		}
	}
	else
	{
		switch (node)
		{
			case "ACTION0":
				pchar.SeaPhonk.Spawn.DefenseEnabled = !sti(pchar.SeaPhonk.Spawn.DefenseEnabled);
				pchar.SeaPhonk.Spawn.DefenseCustom = 1;
			break;
			case "ACTION1":
				pchar.SeaPhonk.Spawn.DefenseCustom = !sti(pchar.SeaPhonk.Spawn.DefenseCustom);
			break;
			case "ACTION2":
				dCur = sti(pchar.SeaPhonk.Spawn.AirDefenseType);
				if (dCur == 2) pchar.SeaPhonk.Spawn.AirDefenseType = 0;
				else if (dCur == 0) pchar.SeaPhonk.Spawn.AirDefenseType = 1;
				else if (dCur == 1) pchar.SeaPhonk.Spawn.AirDefenseType = 4;
				else pchar.SeaPhonk.Spawn.AirDefenseType = 2;
				pchar.SeaPhonk.Spawn.DefenseCustom = 1;
			break;
			case "ACTION3":
				SeaPhonk_SyncEnemyCannons();
				updated = SeaPhonkTest_ApplyToLive();
				PhonkLastStatus = "ПВО цели применено в море; обновлено спавн-кораблей: " + updated + ".";
			break;
		}
	}
	PhonkMissile_RefreshFull(false);
}

void PhonkMissile_Slide()
{
	string node = GetEventData();
	int step = GetEventData();
	float value = GetEventData();
	if (!PhonkMissileSettings) return;
	PhonkLastStatus = "";
	if (PhonkMissileSection == 0)
	{
		if (node == "PHONK_SLIDE0") Sea.Phonk.NuclearInterval = step * 0.1;
		if (node == "PHONK_SLIDE1")
		{
			string sPath = "SeaPhonk.Missile" + sti(Sea.Phonk.MissileType) + ".Speed";
			pchar.(sPath) = 0.25 + step * 0.05;
		}
		if (node == "PHONK_SLIDE2")
		{
			string aPath = "SeaPhonk.Missile" + sti(Sea.Phonk.MissileType) + ".Acceleration";
			pchar.(aPath) = 0.25 + step * 0.05;
		}
		if (node == "PHONK_SLIDE3") Sea.Phonk.MissileRange = 500 + step * 250;
	}
	else if (PhonkMissileSection == 1)
	{
		int warhead = sti(Sea.Phonk.MissileWarhead);
		if (warhead == 3) warhead = 1;
		if (warhead == 0)
		{
			if (node == "PHONK_SLIDE0") Sea.Phonk.NuclearWarheads = 1 + step;
			if (node == "PHONK_SLIDE1") Sea.Phonk.NuclearPowerLimit = 1 + step;
		}
		else if (warhead == 2)
		{
			if (node == "PHONK_SLIDE0") Sea.Phonk.ClusterCount = 20 + step;
			if (node == "PHONK_SLIDE1") pchar.SeaPhonk.Warhead2.Power = 0.5 + step * 0.05;
			if (node == "PHONK_SLIDE2") pchar.SeaPhonk.Warhead2.Radius = 0.5 + step * 0.05;
			if (node == "PHONK_SLIDE3")
			{
				if (step <= 0) Sea.Phonk.WarheadBalance = -1.0;
				else Sea.Phonk.WarheadBalance = (step - 1) * 0.05;
			}
		}
		else if (warhead == PHONK_WARHEAD_KINETIC)
		{
			string kPath = "SeaPhonk.Warhead" + warhead + ".Power";
			if (node == "PHONK_SLIDE0") pchar.(kPath) = 0.5 + step * 0.05;
			if (node == "PHONK_SLIDE1")
			{
				if (step <= 0) Sea.Phonk.WarheadBalance = -1.0;
				else Sea.Phonk.WarheadBalance = (step - 1) * 0.05;
			}
		}
		else if (warhead != 5)
		{
			string pPath = "SeaPhonk.Warhead" + warhead + ".Power";
			string rPath = "SeaPhonk.Warhead" + warhead + ".Radius";
			if (node == "PHONK_SLIDE0") pchar.(pPath) = 0.5 + step * 0.05;
			if (node == "PHONK_SLIDE1") pchar.(rPath) = 0.5 + step * 0.05;
			if (node == "PHONK_SLIDE2")
			{
				if (step <= 0) Sea.Phonk.WarheadBalance = -1.0;
				else Sea.Phonk.WarheadBalance = (step - 1) * 0.05;
			}
		}
	}
	else if (PhonkMissileSection == 2)
	{
		if (node == "PHONK_SLIDE0") Sea.Phonk.AirDefenseRange = 400 + step * 100;
		if (node == "PHONK_SLIDE1") Sea.Phonk.AirDefenseInterval = 0.1 + step * 0.05;
		if (node == "PHONK_SLIDE2") Sea.Phonk.AirDefenseMax = 1 + step;
	}
	else if (PhonkMissileSection == 3)
	{
		if (node == "PHONK_SLIDE0") pchar.SeaPhonk.Spawn.Distance = step * 250;
		if (node == "PHONK_SLIDE1")
		{
			if (step == 0) pchar.SeaPhonk.Enemy.CannonRange = 0;
			else pchar.SeaPhonk.Enemy.CannonRange = 100 + step * 50;
			SeaPhonk_SyncEnemyCannons();
		}
	}
	else if (PhonkMissileSection == 4)
	{
		if (node == "PHONK_SLIDE0") { pchar.SeaPhonk.Spawn.Volley = 1 + step; pchar.SeaPhonk.Spawn.Custom = 1; }
		if (node == "PHONK_SLIDE1") { pchar.SeaPhonk.Spawn.FireInterval = 1.0 + step * 0.5; pchar.SeaPhonk.Spawn.Custom = 1; }
		if (node == "PHONK_SLIDE2")
		{
			if (step == 0) pchar.SeaPhonk.Spawn.MissileRange = 0;
			else pchar.SeaPhonk.Spawn.MissileRange = 500 + step * 500;
			pchar.SeaPhonk.Spawn.Custom = 1;
		}
	}
	else
	{
		if (node == "PHONK_SLIDE0") { pchar.SeaPhonk.Spawn.DefenseRange = 400 + step * 100; pchar.SeaPhonk.Spawn.DefenseCustom = 1; }
		if (node == "PHONK_SLIDE1") { pchar.SeaPhonk.Spawn.DefenseInterval = 0.1 + step * 0.05; pchar.SeaPhonk.Spawn.DefenseCustom = 1; }
		if (node == "PHONK_SLIDE2") { pchar.SeaPhonk.Spawn.DefenseMax = 1 + step; pchar.SeaPhonk.Spawn.DefenseCustom = 1; }
		if (node == "PHONK_SLIDE3") { pchar.SeaPhonk.Spawn.DefensePerTarget = 1 + step; pchar.SeaPhonk.Spawn.DefenseCustom = 1; }
	}
	PhonkMissile_RefreshFull(false);
}

void PhonkMissile_FocusFirstSlider()
{
	if (GetSelectable("PHONK_TOGGLE0")) { SetCurrentNode("PHONK_TOGGLE0"); return; }
	for (int s = 0; s < 4; s++)
	{
		if (GetSelectable("PHONK_SLIDE" + s)) { SetCurrentNode("PHONK_SLIDE" + s); return; }
	}
}

void DebugMenu_Add(int group, string action, string label)
{
	string key = "a" + DebugMenuCount;
	DebugMenu.actions.(key).group = group;
	DebugMenu.actions.(key).action = action;
	DebugMenu.actions.(key).label = label;
	DebugMenuCount++;
}

bool DebugMenu_CheatEnabled(string name)
{
	string pending = "DebugCheats.Pending." + name;
	if (CheckAttribute(pchar,pending)) return sti(pchar.(pending)) != 0;
	string attribute = "DebugCheats." + name;
	return CheckAttribute(pchar,attribute) && sti(pchar.(attribute)) != 0;
}

string DebugMenu_ActionTitle(string action, string label)
{
	if (action == "TSUNAMI_START" && IsEntity(&worldMap)) return "Цунами: дуга";
	if (action == "WHIRLPOOL" && IsEntity(&Sea) && CheckAttribute(&Sea,"Whirlpool.Active") && sti(Sea.Whirlpool.Active)) return "Убрать водоворот";
	return label;
}

// Returns badge text and sets DebugMenuLastState: 0 = plain action, 1 = ON, 2 = OFF, 3 = partial/pending, -1 = disabled.
string DebugMenu_StatusText(string action)
{
	DebugMenuLastState = 0;
	if (!DebugMenu_Enabled(action)) { DebugMenuLastState = -1; return "Н/Д"; }
	bool state = false;
	bool toggle = false;
	bool first = false;
	bool second = false;
	bool pending = false;
	switch (action)
	{
		case "BTN_SPECIAL1": state = bNoEatNoRats; toggle = true; break;
		case "BTN_SPECIAL2": state = bQuestLogShow; toggle = true; break;
		case "BTN_SPECIAL3": state = TestRansackCaptain; toggle = true; break;
		case "BTN_SPECIAL4": state = bLocatorShow; toggle = true; break;
		case "BTN_SPECIAL5": state = bExpLogShow; toggle = true; break;
		case "BTN_SPECIAL6": state = bPGGLogShow; toggle = true; break;
		case "BTN_SPECIAL7": state = locCameraEnableFree; toggle = true; break;
		case "BTN_SPECIAL8": state = bWorldAlivePause; toggle = true; break;
		case "BTN_SPECIAL9": state = bBettaTestMode; toggle = true; break;
		case "B_F10": state = LAi_IsImmortal(pchar); toggle = true; break;
		case "B_F13": state = !CheckAttribute(pchar,"worldmapencountersoff") || pchar.worldmapencountersoff != "1"; toggle = true; break;
		case "B_F14": state = globalSGMode; toggle = true; break;
		case "PHONK": state = CheckAttribute(pchar,"SeaPhonk.Active") && sti(pchar.SeaPhonk.Active) != 0; toggle = true; break;
		case "PHONK_SUBMARINE": state = SeaPhonk_IsSubmarine(); toggle = true; break;
		case "PHONK_MUSIC": state = !SeaPhonk_IsMusicMuted(); toggle = true; break;
		case "INFINITE_ENERGY": state = LAi_HasInfiniteEnergy(pchar); toggle = true; break;
		case "ENEMY_ALL": state = CheckAttribute(pchar,"DebugEnemyAll") && sti(pchar.DebugEnemyAll); toggle = true; break;
		case "INVISIBLE_AI": state = CheckAttribute(pchar,"DebugInvisibleAI") && sti(pchar.DebugInvisibleAI); toggle = true; break;
		case "AUTOPILOT_TRADE": state = SeaAutopilot_Mode() == 1; toggle = true; break;
		case "AUTOPILOT_HUNT": state = SeaAutopilot_Mode() == 2; toggle = true; break;
		case "INSTANT_CANNON_RELOAD":
			state = DebugMenu_CheatEnabled("InstantCannonReload");
			pending = CheckAttribute(pchar,"DebugCheats.Pending.InstantCannonReload");
			if (pending) { DebugMenuLastState = 3; if (state) return "ВКЛ*"; return "ВЫКЛ*"; }
			toggle = true;
		break;
		case "UNLIMITED_AMMO":
			state = DebugMenu_CheatEnabled("UnlimitedAmmo");
			pending = CheckAttribute(pchar,"DebugCheats.Pending.UnlimitedAmmo");
			if (pending) { DebugMenuLastState = 3; if (state) return "ВКЛ*"; return "ВЫКЛ*"; }
			toggle = true;
		break;
		case "SURVIVAL_CHEATS":
			first = LAi_IsImmortal(pchar);
			second = LAi_HasInfiniteEnergy(pchar);
			if (first && second) { DebugMenuLastState = 1; return "ВКЛ"; }
			if (!first && !second) { DebugMenuLastState = 2; return "ВЫКЛ"; }
			DebugMenuLastState = 3;
			return "ЧАСТИЧНО";
		break;
		case "CANNON_CHEATS":
			first = DebugMenu_CheatEnabled("InstantCannonReload");
			second = DebugMenu_CheatEnabled("UnlimitedAmmo");
			pending = CheckAttribute(pchar,"DebugCheats.Pending.InstantCannonReload") || CheckAttribute(pchar,"DebugCheats.Pending.UnlimitedAmmo");
			if (pending) { DebugMenuLastState = 3; if (first && second) return "ВКЛ*"; if (!first && !second) return "ВЫКЛ*"; return "ЧАСТИЧНО*"; }
			if (first && second) { DebugMenuLastState = 1; return "ВКЛ"; }
			if (!first && !second) { DebugMenuLastState = 2; return "ВЫКЛ"; }
			DebugMenuLastState = 3;
			return "ЧАСТИЧНО";
		break;
	}
	if (toggle)
	{
		if (state) { DebugMenuLastState = 1; return "ВКЛ"; }
		DebugMenuLastState = 2;
		return "ВЫКЛ";
	}
	return ">";
}

bool DebugMenu_Enabled(string action)
{
	bool seaEffects = !bAbordageStarted && bSeaActive && IsEntity(&Sea) && !IsEntity(&worldMap);
	switch (action)
	{
		case "PERF_CAPTURE": return true; break;
		case "PERF_STRESS": return seaEffects; break;
		case "TSUNAMI_START": return !bAbordageStarted && ((bSeaActive && IsEntity(&Sea)) || IsEntity(&worldMap)); break;
		case "TSUNAMI_RING": return !bAbordageStarted && IsEntity(&worldMap); break;
		case "WEATHER_TORNADO": return seaEffects; break;
		case "WEATHER_RAIN": return !bAbordageStarted && IsEntity(&Weather); break;
		case "WEATHER_STORM": return !bAbordageStarted && IsEntity(&Weather); break;
		case "WEATHER_NEXT": return !bAbordageStarted && IsEntity(&Weather); break;
		case "PHONK": return !bAbordageStarted && !IsEntity(&worldMap); break;
		case "PHONK_SUBMARINE": return seaEffects; break;
		case "PHONK_MUSIC": return seaEffects; break;
		case "WHIRLPOOL": return seaEffects && !GreatRecipe_Locked(); break;
		case "AUTOPILOT_TRADE": return seaEffects || IsEntity(&worldMap); break;
		case "AUTOPILOT_HUNT": return seaEffects || IsEntity(&worldMap); break;
		case "BOARDING_OPEN": return LAi_IsBoardingProcess(); break;
	}
	return true;
}

void DebugMenu_Refresh()
{
	DeleteAttribute(&DebugMenu,"slots");
	int selected = 1;
	int top = 0;
	if (CheckAttribute(&GameInterface,"DEBUG_ACTIONS.select")) selected = sti(GameInterface.DEBUG_ACTIONS.select);
	if (CheckAttribute(&GameInterface,"DEBUG_ACTIONS.top")) top = sti(GameInterface.DEBUG_ACTIONS.top);
	DeleteAttribute(&GameInterface,"DEBUG_ACTIONS");
	int slot = 0;
	int stateCode = 0;
	for (int i = 0; i < DebugMenuCount; i++)
	{
		string key = "a" + i;
		if (sti(DebugMenu.actions.(key).group) != DebugMenuGroup) continue;
		slot++;
		string node = "tr" + slot;
		string action = DebugMenu.actions.(key).action;
		DebugMenu.slots.(node) = action;
		string badge = DebugMenu_StatusText(action);
		stateCode = DebugMenuLastState;
		GameInterface.DEBUG_ACTIONS.(node).td1.str = DebugMenu_ActionTitle(action, DebugMenu.actions.(key).label);
		GameInterface.DEBUG_ACTIONS.(node).td2.str = badge;
		GameInterface.DEBUG_ACTIONS.(node).td2.align = "right";
		if (stateCode == -1)
		{
			GameInterface.DEBUG_ACTIONS.(node).td1.color = argb(255,115,122,130);
			GameInterface.DEBUG_ACTIONS.(node).td2.color = argb(255,105,112,120);
		}
		else if (stateCode == 1)
		{
			GameInterface.DEBUG_ACTIONS.(node).td1.color = argb(255,234,248,238);
			GameInterface.DEBUG_ACTIONS.(node).td2.color = argb(255,116,232,148);
			GameInterface.DEBUG_ACTIONS.(node).speccolor = argb(34,76,196,118);
		}
		else if (stateCode == 2)
		{
			GameInterface.DEBUG_ACTIONS.(node).td1.color = argb(255,216,226,236);
			GameInterface.DEBUG_ACTIONS.(node).td2.color = argb(255,134,146,160);
		}
		else if (stateCode == 3)
		{
			GameInterface.DEBUG_ACTIONS.(node).td1.color = argb(255,246,236,204);
			GameInterface.DEBUG_ACTIONS.(node).td2.color = argb(255,244,204,112);
			GameInterface.DEBUG_ACTIONS.(node).speccolor = argb(32,216,174,82);
		}
		else
		{
			GameInterface.DEBUG_ACTIONS.(node).td1.color = argb(255,222,232,242);
			GameInterface.DEBUG_ACTIONS.(node).td2.color = argb(255,196,174,126);
		}
	}
	if (selected < 1 || selected > slot) selected = 1;
	if (top < 0) top = 0;
	if (selected <= top) top = selected - 1;
	if (selected > top + 11) top = selected - 11;
	if (top < 0) top = 0;
	GameInterface.DEBUG_ACTIONS.top = top;
	GameInterface.DEBUG_ACTIONS.select = selected;
	Table_UpdateWindow("DEBUG_ACTIONS");
}

string DebugMenu_GroupName(int group)
{
	switch (group)
	{
		case 0: return "Бой и читы"; break;
		case 1: return "Погода и море"; break;
		case 2: return "Персонаж"; break;
		case 3: return "Корабль"; break;
		case 4: return "Мир и телепорт"; break;
		case 5: return "Квесты"; break;
		case 6: return "Камера и UI"; break;
		case 7: return "Профиль и логи"; break;
	}
	return "";
}

void DebugMenu_SelectGroup(int group)
{
	DebugMenuGroup = group;
	DebugWeather_Show();
	GameInterface.DEBUG_ACTIONS.select = 1;
	GameInterface.DEBUG_ACTIONS.top = 0;
	for (int i = 0; i < 8; i++) SetNodeUsing("SELECTED" + i,i == group);
	DebugMenu_Refresh();
	string title = DebugMenu_GroupName(group);
	string hint;
	switch (group)
	{
		case 0: hint = "Одиночный клик или Enter переключает режим. (* — применится после текущего залпа)"; break;
		case 1: hint = "Ручные настройки погоды ниже применятся в море при выходе из меню."; break;
		case 2: hint = "Деньги, очки навыков, перки, лечение, репутация и торговая лицензия."; break;
		case 3: hint = "Готовые наборы героя и корабля, флаги команды и быстрая смена класса (1–7)."; break;
		case 4: hint = "Время, встречи, отношения наций и перезагрузка. Внизу — быстрый телепорт: локация, группа, локатор."; break;
		case 5: hint = "Состояние квестов и тестовые переходы."; break;
		case 6: hint = "Камера, локаторы и скрытие UI. Свободная камера требует debug-клавиш в engine.ini."; break;
		case 7: hint = "Профилировщик (5с CPU+GPU), автопилот эскадры, логи и статистика читов."; break;
	}
	SetFormatedText("SECTION_TITLE",title);
	SetNodeUsing("DEBUGER_INFO",true);
	SetSelectable("DEBUGER_INFO",group != 1);
	SetNodeUsing("DEBUGER_SCROLL",group != 1);
	SetNodeUsing("DEBUGER_INFO_2",false);
	SetFormatedText("DEBUGER_INFO",hint);
	SendMessage(&GameInterface,"lsl",MSG_INTERFACE_MSG_TO_NODE,"DEBUGER_INFO",5);
}

void DebugMenu_FirstAction()
{
	SetCurrentNode("DEBUG_ACTIONS");
}

void DebugMenu_TableClick()
{
	string node = GetEventData();
	int row = GetEventData();
	if (PhonkMissileSettings) return;
	if (node == "DEBUG_ACTIONS") DebugMenu_ExecuteRow(row);
}

bool DebugEffects_Whirlpool()
{
	if (!bSeaActive || bAbordageStarted || !IsEntity(&Sea) || IsEntity(&worldMap) || GreatRecipe_Locked()) return false;
	if (CheckAttribute(&Sea,"Whirlpool.Active") && sti(Sea.Whirlpool.Active))
	{
		Sea.Whirlpool.Start = 0;
		return true;
	}
	if (!CheckAttribute(pchar,"Ship.Pos.x") || !CheckAttribute(pchar,"Ship.Pos.z") || !CheckAttribute(pchar,"Ship.Ang.y")) return false;
	// Start at the navigable rim, using the existing native water/current field.
	float radius = 700.0;
	Sea.Whirlpool.CenterX = stf(pchar.Ship.Pos.x) + sin(stf(pchar.Ship.Ang.y)) * radius * 0.78;
	Sea.Whirlpool.CenterZ = stf(pchar.Ship.Pos.z) + cos(stf(pchar.Ship.Ang.y)) * radius * 0.78;
	Sea.Whirlpool.Radius = radius;
	Sea.Whirlpool.Intensity = 1.0;
	if (DebugWeatherManual) Sea.Whirlpool.Intensity = DebugWeather_SelectedStrength();
	Sea.Whirlpool.Duration = 90.0;
	Sea.Whirlpool.ResumeAge = 0.0;
	Sea.Whirlpool.Start = 1;
	return true;
}

void DebugMenu_GivePerks()
{
	aref perks;
	makearef(perks,ChrPerksList.list);
	for (int i = 0; i < GetAttributesNum(perks); i++)
	{
		string name = GetAttributeName(GetAttributeN(perks,i));
		// Free perks select special game modes (WildCaribbean), not ordinary abilities.
		if (CheckAttribute(perks,name + ".NPCOnly") || CheckAttribute(perks,name + ".Hiden") || CheckAttribute(perks,name + ".Free")) continue;
		if (!CheckCharacterPerk(pchar,name)) SetCharacterPerk(pchar,name);
	}
	Event("eSwitchPerks","l",GetMainCharacterIndex());
	SetFormatedText("DEBUGER_INFO","Выданы все обычные личные и корабельные перки. Особые режимы игры не меняются.");
	Statistic_AddValue(pchar,"Cheats.AllPerks",1);
}

void DebugEffects_Run(string node)
{
	if (!DebugMenu_Enabled(node) || (bAbordageStarted && node != "AUTOPILOT_OFF")) return;
	bool resume = false;
	switch (node)
	{
		case "PERF_CAPTURE":
			SeaPhonk_StartPerfCapture();
			resume = true;
		break;
		case "PERF_STRESS":
			SeaPhonk_StartPerfStress();
			resume = true;
		break;
		case "TSUNAMI_START": resume = DebugWeather_Tsunami(0); break;
		case "TSUNAMI_RING": resume = DebugWeather_Tsunami(1); break;
		case "WEATHER_RAIN":
			Whr_RequestWeather(0.85, 0.0, 8.5, 600.0, false, false);
			Whr_UpdateWeather();
			resume = true;
		break;
		case "WEATHER_STORM":
			float strength = 1.0;
			float wind = 1.0;
			if (DebugWeatherManual)
			{
				strength = DebugWeather_SelectedStrength();
				wind = DebugWeather_SelectedWind();
			}
			Whr_RequestWeather(strength, strength, 30.0 * wind, 600.0, false, false);
			resume = true;
		break;
		case "WEATHER_TORNADO": resume = Whr_DebugTornado(); break;
		case "WEATHER_NEXT": Whr_LoadNextWeather(1); resume = true; break;
		case "PHONK": SeaPhonk_Toggle(); DebugMenu_Refresh(); break;
		case "PHONK_SUBMARINE": SeaPhonk_ToggleSubmarine(); DebugMenu_Refresh(); break;
		case "PHONK_MUSIC": SeaPhonk_ToggleMusic(); DebugMenu_Refresh(); break;
		case "WHIRLPOOL": resume = DebugEffects_Whirlpool(); break;
		case "AUTOPILOT_TRADE": SeaAutopilot_SetMode(1); resume = true; break;
		case "AUTOPILOT_HUNT": SeaAutopilot_SetMode(2); resume = true; break;
		case "AUTOPILOT_OFF": SeaAutopilot_Stop(); resume = true; break;
	}
	if (resume) IDoExit(RC_INTERFACE_QUICK_SAVE);
}

void DebugMenu_SetCheat(string name, bool reloadCannons, bool desired)
{
	string attribute = "DebugCheats." + name;
	if (reloadCannons)
	{
		string pending = "DebugCheats.Pending." + name;
		bool current = CheckAttribute(pchar,attribute) && sti(pchar.(attribute));
		if (desired == current)
		{
			DeleteAttribute(pchar,pending);
			aref flags;
			makearef(flags,pchar.DebugCheats.Pending);
			if (GetAttributesNum(flags) == 0) DeleteAttribute(pchar,"DebugCheats.Pending");
		}
		else pchar.(pending) = desired;
		// The sea controller commits after the current salvo; ashore there are no loaded rounds.
		if (!bSeaLoaded || !IsEntity(&AISea) || !IsEntity(pchar)) Cannon_ApplyPendingCheats(pchar);
	}
	else
	{
		if (desired) pchar.(attribute) = true;
		else DeleteAttribute(pchar,attribute);
		if (name == "InfiniteEnergy" && desired) pchar.chr_ai.energy = LAi_GetCharacterMaxEnergy(pchar);
	}
	Statistic_AddValue(pchar,"Cheats." + name,1);
}

void DebugMenu_ToggleCheat(string name, bool reloadCannons)
{
	DebugMenu_SetCheat(name,reloadCannons,!DebugMenu_CheatEnabled(name));
}

void DebugMenu_ToggleSurvival()
{
	bool enabled = !(LAi_IsImmortal(pchar) && LAi_HasInfiniteEnergy(pchar));
	LAi_SetImmortal(pchar,enabled);
	DebugMenu_SetCheat("InfiniteEnergy",false,enabled);
}

void DebugMenu_ToggleCannons()
{
	bool enabled = !(DebugMenu_CheatEnabled("InstantCannonReload") && DebugMenu_CheatEnabled("UnlimitedAmmo"));
	DebugMenu_SetCheat("InstantCannonReload",true,enabled);
	DebugMenu_SetCheat("UnlimitedAmmo",true,enabled);
}

void InitInterface(string iniName)
{
	int i;
	StartAboveForm(true);

	DebugWeather_Restore();
	SendMessage(&GameInterface,"ls",MSG_INTERFACE_INIT,iniName);
	SetNodeUsing("WEATHER_MODE",false); SetSelectable("WEATHER_MODE",false);
	SetNodeUsing("WEATHER_STRENGTH",false); SetSelectable("WEATHER_STRENGTH",false);
	SetNodeUsing("WEATHER_VALUE",false);
	SetNodeUsing("WEATHER_WIND",false); SetSelectable("WEATHER_WIND",false);
	SetNodeUsing("WEATHER_WIND_VALUE",false);
	for (i = 0; i < 4; i++) PhonkMissile_HideSlider(i);
	for (i = 0; i < 4; i++) { SetNodeUsing("ACTION" + i,false); SetSelectable("ACTION" + i,false); }
	SetNodeUsing("PHONK_TOGGLE0",false); SetSelectable("PHONK_TOGGLE0",false);
	SetNodeUsing("PHONK_RIGHT_HDR",false);
	SetNodeUsing("PHONK_LEFT_HINT",false);
	SetNodeUsing("PHONK_SPAWN_ENEMY",false); SetSelectable("PHONK_SPAWN_ENEMY",false);
	SetNodeUsing("PHONK_SPAWN_ALLY",false); SetSelectable("PHONK_SPAWN_ALLY",false);
	SetNodeUsing("PHONK_RESET_BTN",false); SetSelectable("PHONK_RESET_BTN",false);
	SetNodeUsing("PHONK_MISSILES",false); SetSelectable("PHONK_MISSILES",false);
	SetNodeUsing("PHONK_MISSILES_SCROLL",false); SetSelectable("PHONK_MISSILES_SCROLL",false);

	PhonkMissileSettings = CheckAttribute(&Sea,"Phonk.MissileSettings") && sti(Sea.Phonk.MissileSettings) != 0;
	SetNodeUsing("DEBUG_ACTIONS",!PhonkMissileSettings); SetSelectable("DEBUG_ACTIONS",!PhonkMissileSettings);
	SetNodeUsing("DEBUG_ACTIONS_SCROLL",!PhonkMissileSettings); SetSelectable("DEBUG_ACTIONS_SCROLL",!PhonkMissileSettings);

	if (PhonkMissileSettings)
	{
		if (!CheckAttribute(&Sea,"Phonk.MissileRange")) Sea.Phonk.MissileRange = 9000;
		if (!CheckAttribute(&Sea,"Phonk.MissileType")) Sea.Phonk.MissileType = 3;
		if (!CheckAttribute(&Sea,"Phonk.MissileHoming")) Sea.Phonk.MissileHoming = 1;
		if (!CheckAttribute(&Sea,"Phonk.MissileWarhead")) Sea.Phonk.MissileWarhead = 5;
		if (sti(Sea.Phonk.MissileWarhead) == 3) Sea.Phonk.MissileWarhead = 1;
		if (!CheckAttribute(&Sea,"Phonk.ClusterCount")) Sea.Phonk.ClusterCount = 24;
		if (sti(Sea.Phonk.ClusterCount) < 20) Sea.Phonk.ClusterCount = 20;
		if (sti(Sea.Phonk.ClusterCount) > 30) Sea.Phonk.ClusterCount = 30;
		if (!CheckAttribute(&Sea,"Phonk.NuclearWarheads")) Sea.Phonk.NuclearWarheads = 1;
		if (!CheckAttribute(&Sea,"Phonk.NuclearPowerLimit")) Sea.Phonk.NuclearPowerLimit = 1;
		if (!CheckAttribute(&Sea,"Phonk.NuclearInterval")) Sea.Phonk.NuclearInterval = 1.0;
		if (!CheckAttribute(&Sea,"Phonk.AirDefenseEnabled")) Sea.Phonk.AirDefenseEnabled = 0;
		if (!CheckAttribute(&Sea,"Phonk.AirDefenseType")) Sea.Phonk.AirDefenseType = 3;
		Sea.Phonk.AirDefenseType = SeaPhonk_PlayerDefenseType(sti(Sea.Phonk.AirDefenseType));
		if (!CheckAttribute(&Sea,"Phonk.AirDefenseEconomy")) Sea.Phonk.AirDefenseEconomy = 1;
		if (!CheckAttribute(&Sea,"Phonk.AirDefenseRange")) Sea.Phonk.AirDefenseRange = 3000;
		if (!CheckAttribute(&Sea,"Phonk.AirDefenseInterval")) Sea.Phonk.AirDefenseInterval = 0.15;
		if (stf(Sea.Phonk.AirDefenseInterval) < 0.1) Sea.Phonk.AirDefenseInterval = 0.1;
		if (stf(Sea.Phonk.AirDefenseInterval) > 5.0) Sea.Phonk.AirDefenseInterval = 5.0;
		if (!CheckAttribute(&Sea,"Phonk.AirDefenseMax")) Sea.Phonk.AirDefenseMax = 12;
		if (sti(Sea.Phonk.AirDefenseMax) < 1) Sea.Phonk.AirDefenseMax = 1;
		if (sti(Sea.Phonk.AirDefenseMax) > 32) Sea.Phonk.AirDefenseMax = 32;
		if (!CheckAttribute(&Sea,"Phonk.AirDefensePerTarget")) Sea.Phonk.AirDefensePerTarget = 3;
		Sea.Phonk.AirDefensePerTarget = SeaPhonk_DefensePerTarget(sti(Sea.Phonk.AirDefensePerTarget));
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.Distance")) pchar.SeaPhonk.Spawn.Distance = 0;
		if (sti(pchar.SeaPhonk.Spawn.Distance) < 0) pchar.SeaPhonk.Spawn.Distance = 0;
		if (sti(pchar.SeaPhonk.Spawn.Distance) > 20000) pchar.SeaPhonk.Spawn.Distance = 20000;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.Custom")) pchar.SeaPhonk.Spawn.Custom = 0;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefenseCustom")) pchar.SeaPhonk.Spawn.DefenseCustom = sti(pchar.SeaPhonk.Spawn.Custom);
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.ShipClass")) pchar.SeaPhonk.Spawn.ShipClass = 0;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.MissileType")) pchar.SeaPhonk.Spawn.MissileType = 3;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.Warhead")) pchar.SeaPhonk.Spawn.Warhead = 5;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.Volley")) pchar.SeaPhonk.Spawn.Volley = 3;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.FireInterval")) pchar.SeaPhonk.Spawn.FireInterval = 5.0;
		if (stf(pchar.SeaPhonk.Spawn.FireInterval) < 1.0) pchar.SeaPhonk.Spawn.FireInterval = 1.0;
		if (stf(pchar.SeaPhonk.Spawn.FireInterval) > 20.0) pchar.SeaPhonk.Spawn.FireInterval = 20.0;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefenseEnabled")) pchar.SeaPhonk.Spawn.DefenseEnabled = 1;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.AirDefenseType")) pchar.SeaPhonk.Spawn.AirDefenseType = 2;
		pchar.SeaPhonk.Spawn.AirDefenseType = SeaPhonk_SpawnDefenseType(sti(pchar.SeaPhonk.Spawn.AirDefenseType));
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefenseRange")) pchar.SeaPhonk.Spawn.DefenseRange = 1600;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefenseInterval")) pchar.SeaPhonk.Spawn.DefenseInterval = 0.3;
		if (stf(pchar.SeaPhonk.Spawn.DefenseInterval) < 0.1) pchar.SeaPhonk.Spawn.DefenseInterval = 0.1;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefenseMax")) pchar.SeaPhonk.Spawn.DefenseMax = 4;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefensePerTarget")) pchar.SeaPhonk.Spawn.DefensePerTarget = 3;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.DefenseSpeed")) pchar.SeaPhonk.Spawn.DefenseSpeed = 600;
		if (!CheckAttribute(pchar,"SeaPhonk.Spawn.MissileRange")) pchar.SeaPhonk.Spawn.MissileRange = 0;
		if (!CheckAttribute(pchar,"SeaPhonk.Enemy.CannonsEnabled")) pchar.SeaPhonk.Enemy.CannonsEnabled = 1;
		if (!CheckAttribute(pchar,"SeaPhonk.Enemy.CannonRange")) pchar.SeaPhonk.Enemy.CannonRange = 0;
		SeaPhonk_SyncEnemyCannons();

		PhonkMissileSection = 0;
		PhonkListSection = -1;
		PhonkLastStatus = "";
		SetFormatedText("TITLE","Ракеты");
		for (i = 0; i < 8; i++) { SetNodeUsing("CATEGORY" + i,i < 6); SetSelectable("CATEGORY" + i,i < 6); SetNodeUsing("SELECTED" + i,false); }
		SetNodeUsing("TELEPORT_EDIT",false); SetNodeUsing("V_TELEPORT_EDIT",false); SetNodeUsing("TELEPORT_BTN",false);
		SetNodeUsing("PHONK_SPAWN_ENEMY",true); SetSelectable("PHONK_SPAWN_ENEMY",true);
		SetNodeUsing("PHONK_SPAWN_ALLY",true); SetSelectable("PHONK_SPAWN_ALLY",true);
		SetNodeUsing("PHONK_RESET_BTN",true); SetSelectable("PHONK_RESET_BTN",true);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"PHONK_SPAWN_ENEMY",0,"#Создать врага");
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"PHONK_SPAWN_ALLY",0,"#Создать союзника");
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"PHONK_RESET_BTN",0,"#Сбросить");
		SetNodeUsing("DEBUGER_INFO",true); SetSelectable("DEBUGER_INFO",false); SetNodeUsing("DEBUGER_INFO_2",false); SetNodeUsing("DEBUGER_SCROLL",false);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CLOSE",0,"#Вернуться в игру");
		SetEventHandler("InterfaceBreak","ProcessCancelExit",0);
		SetEventHandler("exitCancel","ProcessCancelExit",0);
		SetEventHandler("evntDoPostExit","DoPostExit",0);
		SetEventHandler("ievnt_command","ProcCommand",0);
		SetEventHandler("eSlideChange","PhonkMissile_Slide",0);
		SetEventHandler("OnTableClick","PhonkMissile_TableClick",0);
		SetEventHandler("TableActivate","PhonkMissile_TableActivate",0);
		PhonkMissile_RefreshFull(true);
		SetCurrentNode("PHONK_MISSILES");
		return;
	}

	SetFormatedText("TITLE","Дебаг-меню");
	// TEXTBUTTON's INI string is a localization key; #literal is supported by message 0.
	for (i = 0; i < 8; i++)
	{
		SetNodeUsing("CATEGORY" + i,true);
		SetSelectable("CATEGORY" + i,true);
		SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CATEGORY" + i,0,"#" + DebugMenu_GroupName(i));
	}
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"CLOSE",0,"#Вернуться в игру");
	SendMessage(&GameInterface,"lsls",MSG_INTERFACE_MSG_TO_NODE,"TELEPORT_BTN",0,"#Телепорт");

	CalculateInfoData();
	CalculateCheatsInfo(); // Warship. Статистика - сколько читов юзали

	DebugMenu_SelectGroup(0);

	SetEventHandler("eSlideChange","DebugWeather_Slide",0);
	SetEventHandler("evMenuWheelCorrection","DebugMenu_AdjustWheel",0);
	SetEventHandler("OnTableClick","DebugMenu_TableClick",0);
	SetEventHandler("InterfaceBreak","ProcessCancelExit",0);
	SetEventHandler("exitCancel","ProcessCancelExit",0);
	SetEventHandler("evntDoPostExit","DoPostExit",0);
	SetEventHandler("ievnt_command","ProcCommand",0);

	GameInterface.teleport_edit.str = "Pirates_Shipyard, reload, reload1";
	DebugMenu_FirstAction();
}

void ProcessCancelExit()
{
	DebugWeather_ApplyOnReturn();
	IDoExit( RC_INTERFACE_QUICK_SAVE );
}

void DebugMenu_AdjustWheel()
{
	// The ordinary wheel event still feeds every other screen and camera.
	nWeelStep += GetEventData();
}

void IDoExit(int exitCode)
{
	if (PhonkMissileSettings && IsEntity(&Sea)) DeleteAttribute(&Sea,"Phonk.MissileSettings");
	EndAboveForm(true);

	DelEventHandler("InterfaceBreak","ProcessCancelExit");
	DelEventHandler("exitCancel","ProcessCancelExit");
	DelEventHandler("evntDoPostExit","DoPostExit");
	DelEventHandler("ievnt_command","ProcCommand");
	DelEventHandler("eSlideChange","DebugWeather_Slide");
	DelEventHandler("evMenuWheelCorrection","DebugMenu_AdjustWheel");
	DelEventHandler("OnTableClick","DebugMenu_TableClick");
	if (PhonkMissileSettings)
	{
		DelEventHandler("eSlideChange","PhonkMissile_Slide");
		DelEventHandler("OnTableClick","PhonkMissile_TableClick");
		DelEventHandler("TableActivate","PhonkMissile_TableActivate");
	}
	PhonkMissileSettings = false;

	if(bSeaActive)
	{
		RefreshBattleInterface();
	}

	interfaceResultCommand = exitCode;
	EndCancelInterface(true);
}

void DoPostExit()
{
	int exitCode = GetEventData();
	IDoExit(exitCode);
}

void CalculateInfoData()
{
	DeleteAttribute(&DebugMenu,"");
	DebugMenuCount = 0;

	// 0: Бой и читы
	DebugMenu_Add(0,"B_F10","Бессмертие героя и корабля");
	DebugMenu_Add(0,"SURVIVAL_CHEATS","Бессмертие и энергия");
	DebugMenu_Add(0,"CANNON_CHEATS","Пушки без перезарядки и БК");
	DebugMenu_Add(0,"PHONK","Фонк-режим");
	DebugMenu_Add(0,"PHONK_SUBMARINE","Режим подлодки");
	DebugMenu_Add(0,"PHONK_MUSIC","Фонк-музыка");
	DebugMenu_Add(0,"B_F14","Дробовик");
	DebugMenu_Add(0,"ENEMY_ALL","Враг всем");
	DebugMenu_Add(0,"INVISIBLE_AI","Невидимка для ИИ");
	DebugMenu_Add(0,"BOARDING_OPEN","Абордаж: открыть путь дальше");

	// 1: Погода и море
	DebugMenu_Add(1,"TSUNAMI_START","Цунами");
	DebugMenu_Add(1,"TSUNAMI_RING","Цунами: кольцо (карта)");
	DebugMenu_Add(1,"WHIRLPOOL","Водоворот");
	DebugMenu_Add(1,"WEATHER_RAIN","Дождь (без шторма)");
	DebugMenu_Add(1,"WEATHER_STORM","Шторм (10 мин)");
	DebugMenu_Add(1,"WEATHER_TORNADO","Показать торнадо");
	DebugMenu_Add(1,"WEATHER_NEXT","Сменить погоду");
	DebugMenu_Add(1,"B_F9","Ветер 16,5");

	// 2: Персонаж
	DebugMenu_Add(2,"B_F1","Золото +200 000");
	DebugMenu_Add(2,"B_F5","Очки навыков +35");
	DebugMenu_Add(2,"B_F7","Все навыки — 100");
	DebugMenu_Add(2,"ALL_PERKS","Все обычные перки");
	DebugMenu_Add(2,"HEAL","Здоровье и энергия");
	DebugMenu_Add(2,"SUPPLIES","Лекарства (20) и патроны (100)");
	DebugMenu_Add(2,"B_F11","Репутация +10");
	DebugMenu_Add(2,"B_F27","Репутация -10");
	DebugMenu_Add(2,"B_F19","Шкиперу: навыки +35");
	DebugMenu_Add(2,"B_F24","Лицензия на 30 дней");

	// 3: Корабль
	DebugMenu_Add(3,"B_F6","Ранг 20 и «Арабелла»");
	DebugMenu_Add(3,"B_F31","Ранг 35 и «Сантисима»");
	DebugMenu_Add(3,"B_F32","Ранг 10 и бриг");
	DebugMenu_Add(3,"BTN_SPECIAL1","Без еды и крыс");
	DebugMenu_Add(3,"BTN_SPECIAL3","Капитаны сдаются");
	DebugMenu_Add(3,"B_F4","Опыт команды +10");
	DebugMenu_Add(3,"B_F40","Следующая расцветка");
	DebugMenu_Add(3,"B_F41","Обновить корабли");
	DebugMenu_Add(3,"B_F39","Заменить корабль: класс 1");
	DebugMenu_Add(3,"B_F38","Заменить корабль: класс 2");
	DebugMenu_Add(3,"B_F37","Заменить корабль: класс 3");
	DebugMenu_Add(3,"B_F36","Заменить корабль: класс 4");
	DebugMenu_Add(3,"B_F35","Заменить корабль: класс 5");
	DebugMenu_Add(3,"B_F34","Заменить корабль: класс 6");
	DebugMenu_Add(3,"B_F33","Заменить корабль: класс 7");

	// 4: Мир и телепорт
	DebugMenu_Add(4,"B_F25","Перезагрузить локацию");
	DebugMenu_Add(4,"B_F8","Следующая таверна");
	DebugMenu_Add(4,"B_F15","Отношения наций");
	DebugMenu_Add(4,"B_F13","Встречи на карте");
	DebugMenu_Add(4,"BTN_SPECIAL8","Пауза живого мира");
	DebugMenu_Add(4,"B_F16","Пропустить 5 дней");
	DebugMenu_Add(4,"B_F30","Пропустить 20 дней");
	DebugMenu_Add(4,"B_F12","Награда за голову +50");
	DebugMenu_Add(4,"B_F29","Награда за голову -50");
	DebugMenu_Add(4,"B_F28","Летучий Голландец");
	DebugMenu_Add(4,"B_F20","Обновить свет маяков");

	// 5: Квесты
	DebugMenu_Add(5,"B_F2","Запись об идоле");
	DebugMenu_Add(5,"B_F17","Список квестов героя");
	DebugMenu_Add(5,"B_F22","Аскольд и «Синяя птица»");

	// 6: Камера и UI
	DebugMenu_Add(6,"BTN_SPECIAL7","Свободная камера");
	DebugMenu_Add(6,"B_F21","Камера рядом с героем");
	DebugMenu_Add(6,"B_F18","Скрыть / показать UI");
	DebugMenu_Add(6,"BTN_SPECIAL4","Показывать локаторы");
	DebugMenu_Add(6,"B_F3","Локация и координаты");
	DebugMenu_Add(6,"B_F23","Данные камеры");

	// 7: Профиль и логи
	DebugMenu_Add(7,"PERF_CAPTURE","Снять профиль (5с CPU+GPU)");
	DebugMenu_Add(7,"PERF_STRESS","Стресс-стенд (взрывы + 5с профиль)");
	DebugMenu_Add(7,"AUTOPILOT_TRADE","Автопилот: торговля");
	DebugMenu_Add(7,"AUTOPILOT_HUNT","Автопилот: охота");
	DebugMenu_Add(7,"AUTOPILOT_OFF","Ручное управление");
	DebugMenu_Add(7,"B_F26","Данные героя и корабля");
	DebugMenu_Add(7,"DEBUG_STATS","Статистика читов");
	DebugMenu_Add(7,"BTN_SPECIAL2","Логи квестов");
	DebugMenu_Add(7,"BTN_SPECIAL5","Логи опыта");
	DebugMenu_Add(7,"BTN_SPECIAL6","Логи капитанов");
	DebugMenu_Add(7,"BTN_SPECIAL9","Бета-тест");
	DebugMenu_Add(7,"B_F42","Обновить локации");
}

void DebugMenu_ExecuteRow(int rowIndex)
{
	if (rowIndex < 0) return;
	string row = "tr" + (rowIndex + 1);
	if (!CheckAttribute(&DebugMenu,"slots." + row)) return;
	string action = DebugMenu.slots.(row);
	if (!DebugMenu_Enabled(action)) return;
	SetNodeUsing("DEBUGER_INFO",true);
	SetNodeUsing("DEBUGER_SCROLL",DebugMenuGroup != 1);
	SetNodeUsing("DEBUGER_INFO_2",false);
	DebugMenu_ExecuteAction(action);
}

void DebugMenu_ExecuteAction(string nodName)
{
	if (nodName == "DEBUG_STATS")
	{
		CalculateCheatsInfo();
		SetNodeUsing("DEBUGER_INFO",false);
		SetNodeUsing("DEBUGER_SCROLL",false);
		SetNodeUsing("DEBUGER_INFO_2",true);
		SetCurrentNode("DEBUGER_INFO_2");
		return;
	}
	if (nodName == "PERF_CAPTURE" || nodName == "PERF_STRESS" || nodName == "TSUNAMI_START" || nodName == "TSUNAMI_RING" || nodName == "PHONK" || nodName == "PHONK_MUSIC" || nodName == "WHIRLPOOL" ||
		nodName == "WEATHER_RAIN" || nodName == "WEATHER_STORM" || nodName == "WEATHER_TORNADO" || nodName == "WEATHER_NEXT" ||
		nodName == "AUTOPILOT_TRADE" || nodName == "AUTOPILOT_HUNT" || nodName == "AUTOPILOT_OFF")
	{
		DebugEffects_Run(nodName);
		return;
	}

	switch(nodName)
	{
		case "SURVIVAL_CHEATS": DebugMenu_ToggleSurvival(); break;
		case "ENEMY_ALL": pchar.DebugEnemyAll = !CheckAttribute(pchar,"DebugEnemyAll") || !sti(pchar.DebugEnemyAll); break;
		case "INVISIBLE_AI": pchar.DebugInvisibleAI = !CheckAttribute(pchar,"DebugInvisibleAI") || !sti(pchar.DebugInvisibleAI); break;
		case "CANNON_CHEATS": DebugMenu_ToggleCannons(); break;
		case "INFINITE_ENERGY": DebugMenu_ToggleCheat("InfiniteEnergy",false); break;
		case "INSTANT_CANNON_RELOAD": DebugMenu_ToggleCheat("InstantCannonReload",true); break;
		case "UNLIMITED_AMMO": DebugMenu_ToggleCheat("UnlimitedAmmo",true); break;
		case "ALL_PERKS": DebugMenu_GivePerks(); break;
		case "BOARDING_OPEN":
			SetFormatedText("DEBUGER_INFO", Boarding_DebugOpenPath());
			Statistic_AddValue(pchar,"Cheats.BoardingOpen",1);
		break;
		case "HEAL":
			LAi_UseAtidoteBottle(pchar);
			LAi_SetCurHPMax(pchar);
			SetFormatedText("DEBUGER_INFO","Здоровье и энергия восстановлены, отравление снято.");
			Statistic_AddValue(pchar,"Cheats.Heal",1);
		break;
		case "SUPPLIES":
			TakeNItems(pchar,"potion2",20);
			TakeNItems(pchar,"bullet",100);
			SetFormatedText("DEBUGER_INFO","Получено 20 лечебных эликсиров и 100 пуль.");
			Statistic_AddValue(pchar,"Cheats.Supplies",1);
		break;
		case "BTN_SPECIAL1": CalculateInfoDataS1(); break;
		case "BTN_SPECIAL2": CalculateInfoDataS2(); break;
		case "BTN_SPECIAL3": CalculateInfoDataS3(); break;
		case "BTN_SPECIAL4": CalculateInfoDataS4(); break;
		case "BTN_SPECIAL5": CalculateInfoDataS5(); break;
		case "BTN_SPECIAL6": CalculateInfoDataS6(); break;
		case "BTN_SPECIAL7": CalculateInfoDataS7(); break;
		case "BTN_SPECIAL8": CalculateInfoDataS8(); break;
		case "BTN_SPECIAL9": CalculateInfoDataS9(); break;
		case "B_F1": CalculateInfoDataF1(); break;
		case "B_F2": CalculateInfoDataF2(); break;
		case "B_F3": CalculateInfoDataF3(); break;
		case "B_F4": CalculateInfoDataF4(); break;
		case "B_F5": CalculateInfoDataF5(); break;
		case "B_F6": CalculateInfoDataF6(); break;
		case "B_F7": CalculateInfoDataF7(); break;
		case "B_F8": CalculateInfoDataF8(); break;
		case "B_F9": CalculateInfoDataF9(); break;
		case "B_F10": CalculateInfoDataF10(); break;
		case "B_F11": CalculateInfoDataF11(); break;
		case "B_F12": CalculateInfoDataF12(); break;
		case "B_F13": CalculateInfoDataF13(); break;
		case "B_F14": CalculateInfoDataF14(); break;
		case "B_F15": CalculateInfoDataF15(); break;
		case "B_F16": CalculateInfoDataF16(); break;
		case "B_F17": CalculateInfoDataF17(); break;
		case "B_F18": CalculateInfoDataF18(); break;
		case "B_F19": CalculateInfoDataF19(); break;
		case "B_F20": CalculateInfoDataF20(); break;
		case "B_F21": CalculateInfoDataF21(); break;
		case "B_F22": CalculateInfoDataF22(); break;
		case "B_F23": CalculateInfoDataF23(); break;
		case "B_F24": CalculateInfoDataF24(); break;
		case "B_F25": CalculateInfoDataF25(); break;
		case "B_F26": CalculateInfoDataF26(); break;
		case "B_F27": CalculateInfoDataF27(); break;
		case "B_F28": CalculateInfoDataF28(); break;
		case "B_F29": CalculateInfoDataF29(); break;
		case "B_F30": CalculateInfoDataF30(); break;
		case "B_F31": CalculateInfoDataF31(); break;
		case "B_F32": CalculateInfoDataF32(); break;
		case "B_F33": CalculateInfoDataF33(); break;
		case "B_F34": CalculateInfoDataF34(); break;
		case "B_F35": CalculateInfoDataF35(); break;
		case "B_F36": CalculateInfoDataF36(); break;
		case "B_F37": CalculateInfoDataF37(); break;
		case "B_F38": CalculateInfoDataF38(); break;
		case "B_F39": CalculateInfoDataF39(); break;
		case "B_F40": CalculateInfoDataF40(); break;
		case "B_F41": CalculateInfoDataF41(); break;
		case "B_F42": CalculateInfoDataF42(); break;
	}

	// These original handlers close and unload this segment themselves.
	if (nodName == "B_F2" || nodName == "B_F15" || nodName == "B_F25") return;
	CalculateCheatsInfo(); // Статистика по читам
	DebugMenu_Refresh();
}

void ProcCommand()
{
	string comName = GetEventData();
	string nodName = GetEventData();
	int idx;
	int next;

	if (PhonkMissileSettings)
	{
		if (nodName == "CLOSE")
		{
			if (comName == "activate" || comName == "click") { ProcessCancelExit(); return; }
			if (comName == "upstep") { SetCurrentNode("CATEGORY5"); return; }
			if (comName == "rightstep") { SetCurrentNode("PHONK_SPAWN_ENEMY"); return; }
			return;
		}
		if (nodName == "CATEGORY5" && comName == "downstep") { SetCurrentNode("CLOSE"); return; }
		for (idx = 0; idx < 6; idx++)
		{
			if (nodName != "CATEGORY" + idx) continue;
			if (comName == "activate" || comName == "click" || comName == "rightstep")
			{
				PhonkMissile_Command(nodName);
				if (PhonkMissileSection == 0 || PhonkMissileSection == 1) SetCurrentNode("PHONK_MISSILES");
				else SetCurrentNode("ACTION0");
			}
			return;
		}
		if (nodName == "PHONK_SPAWN_ENEMY" || nodName == "PHONK_SPAWN_ALLY" || nodName == "PHONK_RESET_BTN")
		{
			if (comName == "activate" || comName == "click") { PhonkMissile_Command(nodName); return; }
			if (comName == "leftstep")
			{
				if (nodName == "PHONK_SPAWN_ENEMY") SetCurrentNode("CLOSE");
				if (nodName == "PHONK_SPAWN_ALLY") SetCurrentNode("PHONK_SPAWN_ENEMY");
				if (nodName == "PHONK_RESET_BTN") SetCurrentNode("PHONK_SPAWN_ALLY");
				return;
			}
			if (comName == "rightstep")
			{
				if (nodName == "PHONK_SPAWN_ENEMY") SetCurrentNode("PHONK_SPAWN_ALLY");
				if (nodName == "PHONK_SPAWN_ALLY") SetCurrentNode("PHONK_RESET_BTN");
				if (nodName == "PHONK_RESET_BTN") SetCurrentNode("CLOSE");
				return;
			}
			if (comName == "upstep")
			{
				if (PhonkMissileSection == 0 || PhonkMissileSection == 1) SetCurrentNode("PHONK_MISSILES");
				else SetCurrentNode("ACTION0");
				return;
			}
			return;
		}
		if (nodName == "PHONK_MISSILES")
		{
			if (comName == "leftstep") SetCurrentNode("CATEGORY" + PhonkMissileSection);
			if (comName == "rightstep") PhonkMissile_FocusFirstSlider();
			return;
		}
		if (nodName == "PHONK_TOGGLE0")
		{
			if (comName == "activate" || comName == "click") { PhonkMissile_Command("PHONK_TOGGLE0"); return; }
			if (comName == "leftstep" || comName == "upstep") { SetCurrentNode("PHONK_MISSILES"); return; }
			if (comName == "downstep")
			{
				for (next = 0; next < 4; next++) { if (GetSelectable("PHONK_SLIDE" + next)) { SetCurrentNode("PHONK_SLIDE" + next); return; } }
			}
			return;
		}
		for (idx = 0; idx < 4; idx++)
		{
			if (nodName != "ACTION" + idx) continue;
			if (!GetSelectable(nodName)) return;
			if (comName == "activate" || comName == "click") { PhonkMissile_Command(nodName); return; }
			if (comName == "leftstep") { SetCurrentNode("CATEGORY" + PhonkMissileSection); return; }
			if (comName == "rightstep") { PhonkMissile_FocusFirstSlider(); return; }
			if (comName == "upstep" && idx > 0 && GetSelectable("ACTION" + (idx - 1))) { SetCurrentNode("ACTION" + (idx - 1)); return; }
			if (comName == "downstep")
			{
				if (idx < 3 && GetSelectable("ACTION" + (idx + 1))) SetCurrentNode("ACTION" + (idx + 1));
				else SetCurrentNode("PHONK_SPAWN_ENEMY");
				return;
			}
			return;
		}
		for (idx = 0; idx < 4; idx++)
		{
			if (nodName != "PHONK_SLIDE" + idx) continue;
			if (comName == "upstep")
			{
				for (next = idx - 1; next >= 0; next--) { if (GetSelectable("PHONK_SLIDE" + next)) { SetCurrentNode("PHONK_SLIDE" + next); return; } }
				if (GetSelectable("PHONK_TOGGLE0")) { SetCurrentNode("PHONK_TOGGLE0"); return; }
				if (PhonkMissileSection == 0 || PhonkMissileSection == 1) SetCurrentNode("PHONK_MISSILES");
				else SetCurrentNode("ACTION0");
				return;
			}
			if (comName == "downstep")
			{
				for (next = idx + 1; next < 4; next++) { if (GetSelectable("PHONK_SLIDE" + next)) { SetCurrentNode("PHONK_SLIDE" + next); return; } }
				SetCurrentNode("PHONK_RESET_BTN");
				return;
			}
			return;
		}
		return;
	}

	if (nodName == "WEATHER_MODE")
	{
		if (comName == "activate" || comName == "click")
		{
			DebugWeatherManual = !DebugWeatherManual;
			InterfaceStates.DebugWeather.Manual = DebugWeatherManual;
			DebugWeather_Show();
		}
		if (comName == "upstep" || comName == "leftstep") DebugMenu_FirstAction();
		if (comName == "rightstep" && DebugWeatherManual) SetCurrentNode("WEATHER_STRENGTH");
		return;
	}
	if (nodName == "WEATHER_STRENGTH")
	{
		if (comName == "upstep") DebugMenu_FirstAction();
		if (comName == "downstep") SetCurrentNode("WEATHER_WIND");
		return;
	}
	if (nodName == "WEATHER_WIND")
	{
		if (comName == "upstep") SetCurrentNode("WEATHER_STRENGTH");
		if (comName == "downstep") SetCurrentNode("WEATHER_MODE");
		return;
	}
	if (nodName == "CLOSE")
	{
		if (comName == "activate" || comName == "click") { ProcessCancelExit(); return; }
		if (comName == "upstep") { SetCurrentNode("CATEGORY7"); return; }
		if (comName == "rightstep") { SetCurrentNode("TELEPORT_EDIT"); return; }
		return;
	}
	if (nodName == "CATEGORY4" && comName == "downstep") { SetCurrentNode("CATEGORY5"); return; }
	for (idx = 0; idx < 8; idx++)
	{
		if (nodName != "CATEGORY" + idx) continue;
		if (comName == "activate" || comName == "click" || comName == "rightstep")
		{
			DebugMenu_SelectGroup(idx);
			DebugMenu_FirstAction();
		}
		return;
	}
	if ((nodName == "DEBUGER_INFO" || nodName == "DEBUGER_INFO_2") && comName == "leftstep")
	{
		SetCurrentNode("CATEGORY" + DebugMenuGroup);
		return;
	}
	// A wheel operates the hovered node, not necessarily the one that has
	// keyboard focus. Return must follow the row the player just selected.
	if ((nodName == "DEBUG_ACTIONS" || nodName == "DEBUG_ACTIONS_SCROLL") &&
		(comName == "upstep" || comName == "downstep" || comName == "speedup" || comName == "speeddown"))
	{
		DebugMenu_FirstAction();
		return;
	}
	if (nodName == "DEBUG_ACTIONS")
	{
		if (comName == "leftstep") { SetCurrentNode("CATEGORY" + DebugMenuGroup); return; }
		if (comName == "rightstep" && DebugMenuGroup == 1) { SetCurrentNode("WEATHER_MODE"); return; }
		// Single click executes via OnTableClick; Enter executes here; ignore dblclick to prevent double toggle.
		if (comName != "activate") return;
		DebugMenu_ExecuteRow(sti(GameInterface.DEBUG_ACTIONS.select) - 1);
		return;
	}
	if (nodName == "TELEPORT_BTN" && (comName == "activate" || comName == "click"))
	{
		ReloadByStr();
		return;
	}
}

string descS1 = "Не потреблять провизию и не получать ущерб от крыс";
void CalculateInfoDataS1()
{
	totalInfo = descS1;
	bNoEatNoRats = !bNoEatNoRats;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S1", 1);
}

string descS2 = "Логирование квестов";
void CalculateInfoDataS2()
{
	totalInfo = descS2;
	bQuestLogShow = !bQuestLogShow;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S2", 1);
}

string descS3 = "Капитаны всегда сдаются";
void CalculateInfoDataS3()
{
	totalInfo = descS3;
	TestRansackCaptain = !TestRansackCaptain;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S3", 1);
}

string descS4 = "Показывать локаторы";
void CalculateInfoDataS4()
{
	totalInfo = descS4;
	bLocatorShow = !bLocatorShow;
	if(bLocatorShow)
	{
		ShowAllLocators(); 
		worldMap.debug = "true"; 
		worldMap.evwin = "true";
	}
	else
	{
		HideAllLocators();
		worldMap.debug = "false";
		worldMap.evwin = "false";
	}
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);

	Statistic_AddValue(PChar, "Cheats.S4", 1);
}

string descS5 = "Логирование опыта";
void CalculateInfoDataS5()
{
	totalInfo = descS5;
	bExpLogShow = !bExpLogShow;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S5", 1);
}

string descS6 = "Логирование капитанов (ПГГ)";
void CalculateInfoDataS6()
{
	totalInfo = descS6;
	bPGGLogShow = !bPGGLogShow;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S6", 1);
}

string descS7 = "Свободная камера (должны быть включены дебаг клавиши в engine.ini!)";
void CalculateInfoDataS7()
{
	totalInfo = descS7;
	locCameraEnableFree = !locCameraEnableFree;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S7", 1);
}

string descS8 = "Живой мир - снять ограничения для наций";
void CalculateInfoDataS8()
{
	totalInfo = descS8;
	bWorldAlivePause = !bWorldAlivePause;
	
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S8", 1);
}

string descS9 = "Режим Бетатеста";
void CalculateInfoDataS9()
{
	totalInfo = descS9;
	bBettaTestMode = !bBettaTestMode;
		
	totalInfo = totalInfo + NewStr();
	totalInfo = totalInfo + "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
	
	Statistic_AddValue(PChar, "Cheats.S9", 1);
}

string descF1 = "Золото + 200 000";
void CalculateInfoDataF1()
{
	// тут высчитываем нужную информацию и выводим в totalInfo - Инициализация -->
	totalInfo = descF1;
	Pchar.money = sti(Pchar.money) + 200000;
	/*Pchar.quest.SetTreasureHunter.win_condition.l1          = "location";
                Pchar.quest.SetTreasureHunter.win_condition.l1.location = Pchar.location.from_sea;
                Pchar.quest.SetTreasureHunter.win_condition             = "SetTreasureHunter";
      */
	//Characters[GetCharacterIndex("Luisa Drake")].perks.list.Ciras = "1";
	totalInfo = totalInfo + GetAssembledString(" Денег у #sName#а теперь #dmoney#",	Pchar);
    // тут высчитываем нужную информацию и выводим в totalInfo <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);

	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F1", 1);
}

string descF2 = "Добавить запись №10 о проклятом идоле";
void CalculateInfoDataF2()
{
	totalInfo = descF2;
			pchar.questTemp.PDM_PI_Rostov = "PDM_PI_Rostov";

			AddQuestRecord("PDM_Cursed_Idol", "10");
			AddQuestUserData("PDM_Cursed_Idol", "sSex", GetSexPhrase("лся","лась"));
	//GiveItem2Character(pchar, "icollection");
	/*pchar.questTemp.Tichingitu = "true";
	AddDialogExitQuestFunction("SetTichingituJail");
	SetFunctionTimerCondition("FreeTichingituOver", 0, 0, 10, false);*/
    
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);

    ProcessCancelExit();
    
    // Статистика по читам
    Statistic_AddValue(PChar, "Cheats.F2", 1);
}
////////////////////////////////////////////////////////////////////////

string descF3 = "ID текущей локации +коорд     ";
void CalculateInfoDataF3()
{
	// -->
	totalInfo = descF3;
	ref mc;
	mc = GetMainCharacter();

	float locx, locy, locz;
	if (bSeaActive && !bAbordageStarted)
	{
	    if (CheckAttribute(mc, "Ship.pos.x"))
		{
		    totalInfo = totalInfo + NewStr() + mc.location + "     ship(x,z)= "+mc.Ship.pos.x +", "+mc.Ship.pos.z);
			totalInfo = totalInfo + NewStr() + " Sea_Coord.X " + Sea_GetRealCoordX(makefloat(mc.Ship.pos.x)) + " Sea_Coord.Z " + Sea_GetRealCoordZ(makefloat(mc.Ship.pos.z));
			
		    if (false)//CheckAttribute(mc, "WMShip.Pos.x") && worldMap.island != "")
	        {
	            string sTemp = mc.curIslandId;
	            float r1 = stf(worldMap.islands.(sTemp).GoMapRadius);

				r1 *= WDM_MAP_TO_SEA_SCALE;
	            float d2 = GetDistance2D(stf(mc.Ship.Pos.x),
	                              stf(mc.Ship.Pos.z),
	                              stf(worldMap.islands.(sTemp).position.rx),
	                              stf(worldMap.islands.(sTemp).position.rz));

	            totalInfo = totalInfo + "         Координаты для карты radius= " + r1 + "   GetDistance2D= " + d2 + "      ";
	        }
		}
	}
	else
	{
  		if (IsEntity(loadedLocation))
  		{
			GetCharacterPos(GetMainCharacter(), &locx, &locy, &locz);
			totalInfo = totalInfo + "id = " + mc.location + " (x,y,z)= "+locx + ", " +locy + ", "+locz;
			totalInfo = totalInfo + NewStr() + "filespath.models = " + loadedLocation.filespath.models;
			totalInfo = totalInfo + NewStr() + "image = " + loadedLocation.image;
			totalInfo = totalInfo + NewStr() + "models.locators = " + loadedLocation.models.always.locators;
			
			if(CheckAttribute(LoadedLocation, "islandId"))
			{
				totalInfo = totalInfo + NewStr() + "islandId = " + LoadedLocation.islandId;
			}
			
			if(CheckAttribute(LoadedLocation, "townsack"))
			{
				totalInfo = totalInfo + NewStr() + "townsack = " + LoadedLocation.townsack;
			}
		}
	}
/*	
	aref rootItems;
    makearef(rootItems, worldMap);  //Islands[0]
	DumpAttributes(rootItems);
*/	
	totalInfo = totalInfo + NewStr() + " MapShipX " +	worldMap.playerShipX + " MapShipZ " + worldMap.playerShipZ + " X " + worldMap.island.x + " Z " + worldMap.island.z;
	
	totalInfo = totalInfo + NewStr() + " Map_Coord.X " + Map_GetRealCoordX(makefloat(worldMap.playerShipX)) + " Map_Coord.Z " + Map_GetRealCoordZ(makefloat(worldMap.playerShipZ));
	
	totalInfo = totalInfo + NewStr() + " Zero_Point_X " + makefloat(worldMap.zeroX) + " Zero_Point_Z " + makefloat(worldMap.zeroZ);
    // <
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	GetRealCoordsObjects();
	
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F3", 1);
}
////////////////////////////////////////////////////////////////////////

string descF4 = "Опыт команды +10";
void CalculateInfoDataF4()
{
	// -->
	totalInfo = descF4;
	//locCameraLock(3);    Камеру зафиксировать на угол (мордой вперёд)
	///mc.model.animation = "man";
	//mc.model = "napitan";
	//SetNewModelToChar(mc);
    ChangeCrewExp(pchar, "Sailors", 10);
	ChangeCrewExp(pchar, "Cannoners", 10);
	ChangeCrewExp(pchar, "Soldiers", 10);

	//float mhp = LAi_GetCharacterMaxHP(mc) + 5;
	//LAi_SetHP(mc,mhp,mhp);
	//totalInfo = totalInfo+ " iNumShips="+iNumShips+" iNumFantoms="+iNumFantoms;
	//ddCharacterExp(mc, 3000);
    // <
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F4", 1);
}

////////////////////////////////////////////////////////////////////////
string descF5 = "Добавить 35 свободных очков навыков";
int BOAL_debug_num = 1;
void CalculateInfoDataF5()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF5;
    /*  pchar.PatentNation = "eng";
      GiveItem2Character(pchar, "patent_" + pchar.PatentNation);
      EquipCharacterbyItem(pchar, "patent_" + pchar.PatentNation);
      */
    pchar.Skill.FreeSkill = sti(pchar.Skill.FreeSkill) + 35;
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    	
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F5", 1);
}
////////////////////////////////////////////////////////////////////////
string descF6 = "Миллион, СЛ с 32-ым калибром, 20-ый ранг";

void CalculateInfoDataF6()
{
	ref mc;
	string sEquipItem;
	totalInfo = descF6;
	mc = GetMainCharacter();
	SetRandSelfSkill(mc, 50, 85);
	SetRandShipSkill(mc, 50, 85);
	
//	SetRandSelfSkill(mc, 100, 100);
//	SetRandShipSkill(mc, 100, 100);
	mc.rank = 20;
	LAi_SetHP(mc, 250.0, 250.0);
//	mc.Ship.Type = GenerateShipExt(SHIP_SANTISIMA, true, mc);
	mc.Ship.Type = GenerateShipExt(SHIP_ARABELLA, true, mc);
	SetBaseShipData(mc);
	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS32;
	SetCrewQuantityFull(mc);
	AddCrewMorale(mc, 80);
	ChangeCrewExp(mc, "Sailors", 50);
	ChangeCrewExp(mc, "Cannoners", 50);
	ChangeCrewExp(mc, "Soldiers", 50);

	SetCharacterGoods(mc, GOOD_BALLS, 1700);
	SetCharacterGoods(mc, GOOD_GRAPES, 1700);
	SetCharacterGoods(mc, GOOD_KNIPPELS, 1700);
	SetCharacterGoods(mc, GOOD_BOMBS, 1700);
	SetCharacterGoods(mc, GOOD_FOOD, 1000);
	SetCharacterGoods(mc, GOOD_POWDER, 3000);
	SetCharacterGoods(mc, GOOD_WEAPON, 600); 
	SetCharacterGoods(mc, GOOD_MEDICAMENT, 600);
	
	sEquipItem = GetCharacterEquipByGroup(mc, BLADE_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, GUN_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, SPYGLASS_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, CIRASS_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);

	AddMoneyToCharacter(mc, 1000000);
	AddItems(mc, "spyglass3", 1);
	AddItems(mc, "pistol5", 1);
	
	sEquipItem = GetGeneratedItem("blade27");
	AddItems(mc, sEquipItem, 1);
	
	AddItems(mc, "bullet", 50);
	AddItems(mc, "GunPowder", 50);
	AddItems(mc, "cirass3", 1);

	EquipCharacterbyItem(mc, "spyglass3");
	EquipCharacterbyItem(mc, "pistol5");
 	EquipCharacterbyItem(mc, sEquipItem);
 	EquipCharacterbyItem(mc, "cirass3");
 	
 	SetHalfPerksToChar(mc, false);
 	
	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	
	SetFormatedText("DEBUGER_INFO", totalInfo);
	
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F6", 1);
/*
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF6;
	ref mc = GetMainCharacter();
    mc.Ship.Type = GenerateShipExt(SHIP_FLYINGDUTCHMAN, true, mc);
    SetBaseShipData(mc);
    mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS24;
    SetCrewQuantityFull(mc);

    SetCharacterGoods(mc,GOOD_FOOD,2000);
	SetCharacterGoods(mc,GOOD_BALLS,2000);//2000);
    SetCharacterGoods(mc,GOOD_GRAPES,300);//700);
    SetCharacterGoods(mc,GOOD_KNIPPELS,400);//700);
    SetCharacterGoods(mc,GOOD_BOMBS,2000);//1500);
    SetCharacterGoods(mc,GOOD_POWDER,2000);
    SetCharacterGoods(mc,GOOD_PLANKS,10);
    SetCharacterGoods(mc,GOOD_RUM,40);//600);
    SetCharacterGoods(mc,GOOD_WEAPON,2000);//2000);

    if (mc.location.from_sea == "")
    {
        //setCharacterShipLocation(mc, mc.HeroParam.Location);
    }

	GiveItem2Character(mc,"spyglass5");
	GiveItem2Character(mc,"pistol7");
	aref arItm;
	Items_FindItem("pistol7",&arItm);
	arItm.chargespeed = 3;
	arItm.dmg_min = 1600.0;
	arItm.dmg_max = 2650.0;

	GiveItem2Character(mc,"blade15");
	//GiveItem2Character(mc,"indian11");
	//GiveItem2Character(mc,"cirass5");
	TakeNItems(mc,"bullet", 180);
	mc.perks.list.Gunman = "1";
	mc.perks.list.BasicDefense = "1";
	mc.perks.list.AdvancedDefense = "1";
	mc.perks.list.Ciras = "1";
	mc.perks.list.FlagPir = "1";
	mc.perks.list.FlagEng = "1";
	mc.perks.list.FlagHol = "1";
	mc.perks.list.FlagSpa = "1";
	mc.perks.list.FlagFra = "1";
	//mc.reputation = "89";

	EquipCharacterbyItem(mc, "spyglass5");
	EquipCharacterbyItem(mc, "pistol7");
 	EquipCharacterbyItem(mc, "blade32");
 	//EquipCharacterbyItem(mc, "map_good");
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);

	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F6", 1);
*/	
}
////////////////////////////////////////////////////////////////////////
string descF7 = "Поднять все личные и корабельные навыки до 100";

void CalculateInfoDataF7()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF7;

    /*pchar.questTemp.Waiting_time = "0";
    pchar.questTemp.State = "empty";
    SaveCurrentQuestDateParam("questTemp");
    if (sti(pchar.questTemp.CurQuestNumber)<12)
    {
        pchar.questTemp.CurQuestNumber = sti(pchar.questTemp.CurQuestNumber)+1;
    }
    else
    {
        pchar.questTemp.CurQuestNumber = "2";
    }
    Log_SetStringToLog("Вы можете получить у Мэдифорда квест " + pchar.questTemp.CurQuestNumber + ".");
    */
    /*int i;

	for (i=0; i<MAX_COLONIES; i++)
	{
		SetPriceListByStoreMan(&Colonies[i]);
	}
    // <*/
    
	SetSelfSkill(PChar, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX);
	SetShipSkill(PChar, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX, SKILL_MAX);
    
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F7", 1);
}
////////////////////////////////////////////////////////////////////////
string descF8 = "телепорт по тавернам";

void CalculateInfoDataF8()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF8;
	ref mc, ch;
	int n, idx;
	mc = GetMainCharacter();
    idx = GetCharIDXByParam("TavernMan", "location", mc.location);
    bool ok = true;
    while (ok)
    {
        for(n=0; n<MAX_CHARACTERS; n++)
    	{
    		makeref(ch,Characters[n]);
    		if (CheckAttribute(ch, "TavernMan"))
    		{
                if (ch.location == "none") continue; // фикс для новых, невидимых до поры островов
                if (n > idx)
                {
                    ok = false;
                    if (GetCityFrom_Sea(ch.City) != "")
                    {
                        setCharacterShipLocation(mc, GetCityFrom_Sea(ch.City));
                        setWDMPointXZ(GetCityFrom_Sea(ch.City));
                    }
                    DoQuestReloadToLocation(ch.location,"reload","reload1", "");
                    Log_Info(ch.location);
                    break;
                }
    		}
        }
        idx = -1;
    }
	// <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F8", 1);
}
////////////////////////////////////////////////////////////////////////
string descF9 = "Ветер == 16.5"//"DumpAttributes(&Weather)";//"Репутация в минус";
void CalculateInfoDataF9()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF9;
/*	
    aref	aCurWeather = GetCurrentWeather();
    trace("----------------------GetCurrentWeather()------------------");
    DumpAttributes(aCurWeather);
    trace("--------------------DumpAttributes(&Weather)------------------");
    DumpAttributes(&Weather)
    trace("--------------------     end dump       ------------------");      
*/
    Weather.Wind.Speed = 16.5;
	pchar.wind.speed = Weather.Wind.Speed;
	fWeatherSpeed = stf(Weather.Wind.Speed);
	
    /*
    ref mc;
	mc = GetMainCharacter();
	if ( sti(mc.reputation) > REPUTATION_MIN)
	{
	   mc.reputation = sti(mc.reputation) -10;
	   if (sti(mc.reputation) < REPUTATION_MIN)
	   {
	       mc.reputation = REPUTATION_MIN;
	   }
	}
	*/
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F9", 1);
}
////////////////////////////////////////////////////////////////////////
string descF10 = "Бессмертие вкл/выкл";

void CalculateInfoDataF10()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF10;
	ref mc;
	mc = GetMainCharacter();
			if(LAi_IsImmortal(mc))
			{
				LAi_SetImmortal(mc, false);
				Log_SetStringToLog("God mode OFF");
			}else{
				LAi_SetImmortal(mc, true);
				Log_SetStringToLog("God mode ON");
			}
    // <--
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F10", 1);
}
////////////////////////////////////////////////////////////////////////
string descF11 = "Репутация в плюс";

void CalculateInfoDataF11()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");

	totalInfo = descF11;
	// -->

    int i, cn;
    ref mc;
	mc = GetMainCharacter();

    if ( sti(mc.reputation) < REPUTATION_MAX)
	{
	   mc.reputation = sti(mc.reputation) + 10;
	   if (sti(mc.reputation) > REPUTATION_MAX)
	   {
	       mc.reputation = REPUTATION_MAX;
	   }
	}
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F11", 1);
}
////////////////////////////////////////////////////////////////////////

string descF12 = "НЗГ у всех наций +50";//Заменить текущий корабль на ЧА";  //"LaunchMunityCapture";
void CalculateInfoDataF12()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF12;
    for (int j=0; j< MAX_NATIONS; j++)
	{
        ChangeCharacterNationReputation(pchar, j, -50);
    }
/*	PChar.Ship.Type = SHIP_CYCLOPUS;
	SetBaseShipData(PChar);
	PChar.Ship.Crew.Quantity = 1400;
	PChar.Ship.Cannons.Type          = CANNON_TYPE_CULVERINE_LBS24;

	SetCharacterGoods(PChar,GOOD_BALLS,2000);
    SetCharacterGoods(PChar,GOOD_GRAPES,700);
    SetCharacterGoods(PChar,GOOD_KNIPPELS,700);
    SetCharacterGoods(PChar,GOOD_BOMBS,1500);
    SetCharacterGoods(PChar,GOOD_POWDER,1500);
    SetCharacterGoods(PChar,GOOD_SAILCLOTH,5);
    SetCharacterGoods(PChar,GOOD_PLANKS,10);
    SetCharacterGoods(PChar,GOOD_FOOD,2000);
    SetCharacterGoods(PChar,GOOD_WEAPON,2000);
	PChar.SystemInfo.CabinType = "My_Cabin";          */

	//ref rNames;
	//rNames = &sFrWomenNames;
	//makeref(rNames, sRndShpEnName);
    //totalInfo = GetArraySize(rNames) + "---- " +rNames[20];

    //LAi_SetActorType(PChar);
    //LAi_ActorAnimation(PChar, "attack_left_1", "", -1);
    //DoQuestCheckDelay("pchar_back_to_player", 15.0);

    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно! ";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F12", 1);
}

string descF13 = "Worldmap encounters ON/OFF";
void CalculateInfoDataF13()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF13;

    ref mc;
	mc = GetMainCharacter();
    if(CheckAttribute(mc,"worldmapencountersoff") == 0)
	{
		mc.worldmapencountersoff = "1";
		Log_SetStringToLog("Worldmap encounters OFF");
	}
	else
	{
		if(mc.worldmapencountersoff == "1")
		{
			mc.worldmapencountersoff = "0";
			Log_SetStringToLog("Worldmap encounters ON");
		}
		else
		{
			mc.worldmapencountersoff = "1";
			Log_SetStringToLog("Worldmap encounters OFF");
		}
	}
    // <--
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F13", 1);
}

string descF14 = "Shotgun mode ON\OFF";
void CalculateInfoDataF14()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF14;
    if(globalSGMode != false)
	{
		globalSGMode = false;
		Log_SetStringToLog("Shotgun mode OFF");
	}else{
		globalSGMode = true;
		Log_SetStringToLog("Shotgun mode ON");
	}
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно! Qfreze=";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F14", 1);
}

string descF15 = "Вызвать смену отношений наций";
void CalculateInfoDataF15()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF15;

    DoQuestCheckDelay("Nation_Legend_Map", 2.0);
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    ProcessCancelExit();
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F15", 1);
}

string descF16 = "+5 дней";
void CalculateInfoDataF16()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF16;

    LAi_Fade("", "");
    for (int i = 1; i<=5; i++)
    {
		AddDataToCurrent(0, 0, 1);
	}
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F16", 1);
}

string descF17 = "Список квестов в pchar";
void CalculateInfoDataF17()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF17;

    aref  curItem;
	aref  arItem;
	aref rootItems;
	int i, j, n;
	string attributeName;
	ref ch;

	//makeref(ch,Characters[GetCharacterIndex("Oxbay Commander")]);
	//makearef(rootItems,ch.Ship);
    //makearef(rootItems,Characters[GetMainCharacterIndex()].Items);
    //makearef(rootItems,ShipsTypes[Characters[GetMainCharacterIndex()].Ship.Type].Cannons.Borts.cannonl);

    makearef(rootItems, pchar.quest);

    //aref qst = makearef(qst, pchar.quest);

    trace("=================================================");
    DumpAttributes(PChar);//&GameInterface);
    trace("=================================================");
    Log_Info("DumpAttributes");
    /*for(i=0; i<GetAttributesNum(rootItems); i++)
    {
		curItem = GetAttributeN(rootItems, i);
		j = sti(GetAttributeValue(curItem));
		totalInfo = totalInfo+"   "+i+"= "+//LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                    GetAttributeName(curItem)+" value="+j;

        for(n=0; n<GetAttributesNum(curItem); n++)
        {
                 arItem = GetAttributeN(curItem,n);
		         j = sti(GetAttributeValue(arItem));
		         totalInfo = totalInfo+//LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                    "   --> "+n+"= "+GetAttributeName(arItem)+" value="+j;
        }

    }*/
    remInt++;
    totalInfo = totalInfo + " page " + remInt;
    for(i=0; i<GetAttributesNum(rootItems); i++)
    {
        if (i > remInt*60 || i < (remInt-1)*60) continue;

        curItem = GetAttributeN(rootItems, i);
		j = sti(GetAttributeValue(curItem));
		totalInfo = totalInfo+"   "+i+"= "+//LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                    GetAttributeName(curItem);// + " : " + GetAttributeValue(curItem);

        /*for(n=0; n<GetAttributesNum(curItem); n++)
        {
                 arItem = GetAttributeN(curItem,n);
		         j = sti(GetAttributeValue(arItem));
		         totalInfo = totalInfo+//LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                    "   --> "+n+"= "+GetAttributeName(arItem)+" value="+j;
        } */

    }
    if (i <= remInt*60) remInt = 0;
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F17", 1);
}

string descF18 = "ChangeShowIntarface - для скринов без надписей";
void CalculateInfoDataF18()
{
	idLngFile = LanguageOpenFile("ItemsDescribe.txt");
	// -->
	totalInfo = descF18;

    //LandEncTemplate[4].enc1.chance = 1.0;
    //LandEncTemplate[4].enc2.chance = 1.0;
    //
    /*if (bSeaActive)
    {
        Weathers[iCurWeatherNum].Wind.Speed.Min = 9.9;
    	Weathers[iCurWeatherNum].Wind.Speed.Max = 10.1;
	} */
	ChangeShowIntarface();
    // <
    totalInfo = totalInfo + LanguageConvertString(idLngFile,"new_string") + LanguageConvertString(idLngFile,"new_string") +
                "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F18", 1);
}

string descF19 = "Добавить шкиперу 35 свободных очков навыков";
void CalculateInfoDataF19()
{
    totalInfo = descF19;
	// -->
    if (sti(pchar.Fellows.Passengers.navigator) != -1)
	{
	    ref chr = GetCharacter(sti(pchar.Fellows.Passengers.navigator));

    	chr.Skill.FreeSkill  = sti(chr.Skill.FreeSkill) + 35;
    }
    else
    {
        totalInfo = "Нет офицера";
    }
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F19", 1);
}

string descF20 = "Обновление света на маяках";
void CalculateInfoDataF20()
{
    totalInfo = descF20;
	// -->
	Sea_CreateLighthouse("Jamaica");
	Sea_CreateLighthouse("Cuba1");
	Sea_CreateLighthouse("Cuba2");
	SendMessage(&lighthouseLightModel, "lffffffffffff", MSG_MODEL_SET_POSITION,-116.0, 55.0, -1568.5, 1, 0, 0, 0, 1, 0, 0, 0, 1);
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F20", 1);
}

string descF21 = "Повернуть камеру в точку (-5, 2, -5) относительно ГГ";
void CalculateInfoDataF21()
{
    totalInfo = descF21;
	// -->
	//locCameraRotateAroundHero(0.0, 3.0, 0.0, 0.03, 0.0, 3.0, 0.0, 200);
	//locCameraRotateAroundHero(0.0, 1.0, 0.0, 0.0, 0.01, 5.0, 0.0, 150);
	//locCameraRotateAroundHero(0.0, 1.0, 0.0, -0.03, 0.03, 7.0, 0.0, 225);
	//locCameraFlyToPosition(stf(Camera.pos.x), stf(Camera.pos.y), stf(Camera.pos.z), stf(Camera.pos.x), stf(Camera.pos.y) + 30, stf(Camera.pos.z), 0.9, -1);
	locCameraLockNearHero(-5.0, 2.0, -5.0, 200, true);
	
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F21", 1);
}

string descF22 = "Аскольд инфо";
void CalculateInfoDataF22()
{
	ref sld = ItemsFromID("Rock_letter");
    totalInfo = descF22;
	totalInfo = "Рендомный хозяин магаза: " + pchar.questTemp.Ascold.TraderId + NewStr() +
	"Рендомный мерчант(колония): " + pchar.questTemp.Ascold.MerchantColony + NewStr() +
	"Рендомный верфист: " + pchar.questTemp.Ascold.ShipyarderId + NewStr() +
	"Скрижали: " + sld.startLocation;
	if (pchar.questTemp.BlueBird.City != "")
	{
		totalInfo = totalInfo + NewStr()+ "Где будут слухи по флейту торговца: " + pchar.questTemp.BlueBird.City;
	}
	else
	{
		totalInfo = totalInfo + NewStr()+ "Слухи по флейтам торговцев ещё не активированы.";
	}
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F22", 1);
}

string descF23 = "Дамп аттрибутов камеры";
void CalculateInfoDataF23()
{
    totalInfo = descF23;
	// -->
    DumpAttributes(&Camera);
	totalInfo += "\n\nCamera.pos.x == " + Camera.pos.x +
		"\nCamera.pos.y = " + Camera.pos.y +
		"\nCamera.pos.z == " + Camera.pos.z +
		"\n\nCamera.ang.z == " + Camera.ang.y +
		"\nCamera.ang.y == " + Camera.ang.z +
		"\nCamera.ang.x == " + Camera.ang.y + "\n\n";
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F23", 1);
}

string descF24 = "Лицензия";
void CalculateInfoDataF24()
{
    totalInfo = descF24;
	// -->	
    GiveNationLicence(sti(pchar.nation), 30);
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F24", 1);
}

string descF25 = "Перегруз локации - для КОЛОВ";
void CalculateInfoDataF25()
{
    totalInfo = descF25;
	// -->
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
    ProcessCancelExit();
    if( bSeaActive && !bAbordageStarted )
    {
    	Sea_ReloadStart();
	}
	else
	{
	    DoQuestReloadToLocation(pchar.location, pchar.location.group, pchar.location.locator, "");
	}
	
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F25", 1);
}

string descF26 = "Дамп атрибутов ГГ";
void CalculateInfoDataF26()
{
	totalInfo = descF26;
	// -->
    ref characterRef = GetMainCharacter();
		
	trace("==================== " + characterRef.ID + " ====================");
	DumpAttributes(characterRef);
	trace("========================================");

	ref realShip;
	int shipType = sti(characterRef.Ship.Type);

	if(shipType != SHIP_NOTUSED) // Есть ли корабль вообще
	{
		realShip = GetRealShip(shipType);	
		DumpAttributes(realShip);
	}
		
	Log_Info("Дамп аттрибутов ГГ");			
	// <--
	totalInfo = totalInfo + NewStr() + NewStr() +
		"Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.26", 1);
}

string descF27 = "Репутация ГГ в минус";
void CalculateInfoDataF27()
{
    totalInfo = descF27;
	// -->
	if ( sti(pchar.reputation) > 1)
	{
	   pchar.reputation = sti(pchar.reputation) - 10;
	   if (sti(pchar.reputation) < 1)
	   {
	       pchar.reputation = 1;
	   }
	}
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F27", 1);
}

string descF28 = "Летучий Голландец";
void CalculateInfoDataF28()
{
    totalInfo = descF28;
	// -->
	if (bSeaActive && !bAbordageStarted && IsEntity(&Sea) && !IsEntity(&worldMap))
	{
		if (!SeaDebugGhost_Start())
		{
			SetFormatedText("DEBUGER_INFO", totalInfo + NewStr() + NewStr() + "Не удалось создать корабль в море.");
			return;
		}
	}
	else GhostShipOnMap();
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F28", 1);
}

string descF29 = "НЗГ у всех наций -50";
void CalculateInfoDataF29()
{
    totalInfo = descF29;
	// -->
	for (int j=0; j< MAX_NATIONS; j++)
	{
        ChangeCharacterNationReputation(pchar, j, 50);
    }
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F29", 1);
}

string descF30 = "+20 дней";
void CalculateInfoDataF30()
{
    totalInfo = descF30;
	// -->
	LAi_Fade("", "");
	AddDataToCurrent(0, 0, 20);
    // <--
    totalInfo = totalInfo + NewStr() + NewStr() +
                "Команда отработала успешно!";
    SetFormatedText("DEBUGER_INFO",totalInfo);
    
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F30", 1);
}

string descF31 = "Супер корабль, полная прокачка ГГ, все перки, предметы";
void CalculateInfoDataF31()
{
	ref mc;
	string sEquipItem;
	totalInfo = descF31;
	mc = GetMainCharacter();
	SetRandSelfSkill(mc, 100, 100);
	SetRandShipSkill(mc, 100, 100);
	mc.rank = 35;
	LAi_SetHP(mc, 370.0, 370.0)
//	mc.Ship.Type = GenerateShipExt(SHIP_CORVETTE_QUEST, true, mc);
	//mc.Ship.Type = GenerateShipExt(SHIP_SOLEYRU, true, mc);
	mc.Ship.Type = GenerateShipExt(SHIP_SANTISIMA, true, mc);

	SetBaseShipData(mc);
	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS36;
//	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS24;
	SetCrewQuantityFull(mc);
	AddCrewMorale(mc, 100);
	ChangeCrewExp(mc, "Sailors", 100);
	ChangeCrewExp(mc, "Cannoners", 100);
	ChangeCrewExp(mc, "Soldiers", 100);

	SetCharacterGoods(mc, GOOD_BALLS, 3000);
	SetCharacterGoods(mc, GOOD_GRAPES, 3000);
	SetCharacterGoods(mc, GOOD_KNIPPELS, 3000);
	SetCharacterGoods(mc, GOOD_BOMBS, 3000);
	SetCharacterGoods(mc, GOOD_FOOD, 1500);
	SetCharacterGoods(mc, GOOD_POWDER, 6000);
	SetCharacterGoods(mc, GOOD_WEAPON, 1300);
	SetCharacterGoods(mc, GOOD_MEDICAMENT, 1300);

	sEquipItem = GetCharacterEquipByGroup(mc, BLADE_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, GUN_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, SPYGLASS_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, CIRASS_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);

	AddMoneyToCharacter(mc, 10000000);
	AddItems(mc, "spyglass5", 1);
	AddItems(mc, "pistol5", 1);
	
	sEquipItem = GetGeneratedItem("blade32");
	AddItems(mc, sEquipItem, 1);
	
	AddItems(mc, "bullet", 50);
	AddItems(mc, "GunPowder", 50);
	AddItems(mc, "Map_Best", 1);
	AddItems(mc, "cirass5", 1);

	EquipCharacterbyItem(mc, "spyglass5");
	EquipCharacterbyItem(mc, "pistol5");
 	EquipCharacterbyItem(mc, sEquipItem);
 	EquipCharacterbyItem(mc, "cirass5");
 	
 	SelAllPerksToChar(mc, false);
	 	
	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	
	SetFormatedText("DEBUGER_INFO", totalInfo);
		
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F31", 1);
}

string descF32 = "Простой корабль, неполная прокачка ГГ";
void CalculateInfoDataF32()
{
	ref mc;
	string sEquipItem;
	totalInfo = descF32;
	mc = GetMainCharacter();
	SetRandSelfSkill(mc, 40, 75);
	SetRandShipSkill(mc, 40, 75);
	mc.rank = 10;
//	mc.Ship.Type = GenerateShipExt(SHIP_XebekVML, true, mc);
	mc.Ship.Type = GenerateShipExt(SHIP_BRIGSW, true, mc);
	SetBaseShipData(mc);
	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS24;
	SetCrewQuantityFull(mc);
	AddCrewMorale(mc, 80);
	ChangeCrewExp(mc, "Sailors", 50);
	ChangeCrewExp(mc, "Cannoners", 50);
	ChangeCrewExp(mc, "Soldiers", 50);

	SetCharacterGoods(mc, GOOD_BALLS, 700);
	SetCharacterGoods(mc, GOOD_GRAPES, 700);
	SetCharacterGoods(mc, GOOD_KNIPPELS, 700);
	SetCharacterGoods(mc, GOOD_BOMBS, 700);
	SetCharacterGoods(mc, GOOD_FOOD, 500);
	SetCharacterGoods(mc, GOOD_POWDER, 2000);
	SetCharacterGoods(mc, GOOD_WEAPON, 500);
	SetCharacterGoods(mc, GOOD_MEDICAMENT, 600);

	sEquipItem = GetCharacterEquipByGroup(mc, BLADE_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, GUN_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, SPYGLASS_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);
	sEquipItem = GetCharacterEquipByGroup(mc, CIRASS_ITEM_TYPE);
	RemoveItems(mc, sEquipItem, 1);

	AddMoneyToCharacter(mc, 1000000);
	AddItems(mc, "spyglass3", 1);
	AddItems(mc, "pistol5", 1);
	
	sEquipItem = GetGeneratedItem("blade27");
	AddItems(mc, sEquipItem, 1);
	
	AddItems(mc, "bullet", 50);
	AddItems(mc, "GunPowder", 50);
	AddItems(mc, "cirass3", 1);

	EquipCharacterbyItem(mc, "spyglass3");
	EquipCharacterbyItem(mc, "pistol5");
 	EquipCharacterbyItem(mc, sEquipItem);
 	EquipCharacterbyItem(mc, "cirass3");
 	
 	SetHalfPerksToChar(mc, false);
 	
	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	
	SetFormatedText("DEBUGER_INFO", totalInfo);
	
	// Статистика по читам
	Statistic_AddValue(PChar, "Cheats.F32", 1);
}

// --->>> методы перебора кораблей через дебаг
int FindShipNum(int iTargetClass)	//ZhilyaevDm подбираем корабли определнного класса и возвращаем следующий
{
	int iShips[25];
	int iShipNum = 0;
	int iCurrentShipNum = 0;
	int iShipForGen = 0;
	int i;
	object rShip;

	ref mc;
	mc = GetMainCharacter();

	if (sti(mc.ship.type) != SHIP_NOTUSED) { iCurrentShipNum = sti(mc.Ship.Type); }

	for (i = SHIP_BARKAS; i <= SHIP_MANOWAR; i++)
	{
		rShip = GetShipByType(i);
		int iCurShipClass = MakeInt(rShip.Class);

		if (iTargetClass == iCurShipClass)
		{
			iShips[iShipNum] = i;
			iShipNum++;
		}
	}

	iShipForGen = iShips[0];
	for (i = 0; i < iShipNum, i++)
	{
		rShip = GetShipByType(iShips[i]);
		int ShipType = MakeInt(rShip.Type);

		if (i == iShipNum - 1) { iShipForGen = iShips[0]; break; }
		if (sti(RealShips[sti(mc.Ship.Type)].basetype) == iShips[i])
		{
			iShipForGen = iShips[i + 1];
			break;
		}
	}

	mc = GetMainCharacter();
	mc.Ship.Type = GenerateShipExt(iShipForGen, true, mc);
	SetBaseShipData(mc);

	if (sti(RealShips[sti(mc.Ship.Type)].CannonsQuantity) != 0) 
	{
		switch (sti(RealShips[sti(mc.Ship.Type)].MaxCaliber))
		{
			case 3:		mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS3; break;
			case 6:		mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS6; break;
			case 8:		mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS8; break;
			case 12:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS12; break;
			case 16:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS16; break;
			case 20:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS20; break;
			case 24:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS24; break;
			case 32:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS32; break;
			case 36:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS36; break;
			case 42:	mc.Ship.Cannons.Type = CANNON_TYPE_CANNON_LBS42; break;
		}
	}

	AddCrewMorale(mc, 100);
	SetCrewQuantityFull(mc);
	ChangeCrewExp(mc, "Sailors", 100);
	ChangeCrewExp(mc, "Cannoners", 100);
	ChangeCrewExp(mc, "Soldiers", 100);

	SetCharacterGoods(mc, GOOD_BALLS, 450 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_GRAPES, 450 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_KNIPPELS, 450 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_BOMBS, 450 * (7 - iTargetClass));

	SetCharacterGoods(mc, GOOD_FOOD, 150 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_POWDER, 800 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_WEAPON, 130 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_MEDICAMENT, 130 * (7 - iTargetClass));

	SetCharacterGoods(mc, GOOD_PLANKS, 40 * (7 - iTargetClass));
	SetCharacterGoods(mc, GOOD_SAILCLOTH, 40 * (7 - iTargetClass));
	SetCharacterGoods(pchar, GOOD_EBONY , 200 * (7 - iTargetClass));	
	//return RealShips[sti(mc.Ship.Type)].BaseName;
	return sti(mc.Ship.Type);
}

string NationalHullName(int iHullNum, bool isNationalHull)
{
	if (isNationalHull == true)
	{
		switch (iHullNum)
		{
		case 1: return " - Английская расцветка";	break;
		case 2: return " - Французская расцветка";	break;
		case 3: return " - Испанская расцветка";	break;
		case 4: return " - Голландская расцветка";	break;
		}
	}
	return " - нет национальных цветов";
}

string descF33 = "Перебрать корабли 7-го класса";	//ZhilyaevDm
void CalculateInfoDataF33()
{
	totalInfo = descF33;

	int iShipType = FindShipNum(7);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F33", 1);
}

string descF34 = "Перебрать корабли 6-го класса";	//ZhilyaevDm
void CalculateInfoDataF34()
{
	totalInfo = descF34;

	int iShipType = FindShipNum(6);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F34", 1);
}

string descF35 = "Перебрать корабли 5-го класса";	//ZhilyaevDm
void CalculateInfoDataF35()
{
	totalInfo = descF35;

	int iShipType = FindShipNum(5);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F35", 1);
}

string descF36 = "Перебрать корабли 4-го класса";	//ZhilyaevDm
void CalculateInfoDataF36()
{
	totalInfo = descF36;

	int iShipType = FindShipNum(4);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F36", 1);
}

string descF37 = "Перебрать корабли 3-го класса";	//ZhilyaevDm
void CalculateInfoDataF37()
{
	totalInfo = descF37;

	int iShipType = FindShipNum(3);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F37", 1);
}

string descF38 = "Перебрать корабли 2-го класса";	//ZhilyaevDm
void CalculateInfoDataF38()
{
	totalInfo = descF38;

	int iShipType = FindShipNum(2);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F38", 1);
}

string descF39 = "Перебрать корабли 1-го класса";	//ZhilyaevDm
void CalculateInfoDataF39()
{
	totalInfo = descF39;

	int iShipType = FindShipNum(1);

	int hullamount = sti(RealShips[iShipType].HullsAmount);
	string sName = RealShips[iShipType].BaseName;
	string str = "False";
	if (RealShips[iShipType].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\nВыбран корабль : " + sName + " - " + XI_ConvertString(sName);
	totalInfo += "\n\nНацирнальные цвета корпуса = " + str + "\n"
		+ "Выбранный хулл / Количество хуллов : " + sti(RealShips[iShipType].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[iShipType].ship.upgrades.hull), RealShips[iShipType].isNationalHull) + "\n\n";

	totalInfo = totalInfo + NewStr() + NewStr() + "Команда отработала успешно!";
	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F39", 1);
}

string descF40 = "Перекраска корабля ГГ";	//ZhilyaevDm
void CalculateInfoDataF40()
{
	ref mc;
	totalInfo = descF40;
	mc = GetMainCharacter();

	int iHullNum = sti(RealShips[sti(mc.Ship.Type)].ship.upgrades.hull) + 1;
	string str = "False";

	if (sti(mc.ship.type) != SHIP_NOTUSED)
	{
		if (RealShips[sti(mc.Ship.Type)].isNationalHull == true)
		{
			if (iHullNum > 4)
				iHullNum = 1;
		}
		else
		{
			if (iHullNum > sti(RealShips[sti(mc.Ship.Type)].HullsAmount))
				iHullNum = 1;
		}

		RealShips[sti(mc.Ship.Type)].ship.upgrades.hull = iHullNum;
	}
	int hullamount = sti(RealShips[sti(mc.Ship.Type)].HullsAmount);
	if (RealShips[sti(mc.Ship.Type)].isNationalHull == true) { hullamount = 4; str = "True"; }

	totalInfo += "\n\nНацирнальные цвета корпуса = " + str +
		"\nВыбранный хулл / Количество хуллов : " + sti(RealShips[sti(mc.Ship.Type)].ship.upgrades.hull) + " / "
		+ hullamount + NationalHullName(sti(RealShips[sti(mc.Ship.Type)].ship.upgrades.hull), RealShips[sti(mc.Ship.Type)].isNationalHull) + "\n";

	SetFormatedText("DEBUGER_INFO", totalInfo);
	Statistic_AddValue(PChar, "Cheats.F40", 1);
}

// --->>> обновления массивов кораблей и локаций
string descF41 = "Обновление массива кораблей";
void CalculateInfoDataF41()
{
    totalInfo = descF41;

    ShipsInit();
	//InitItems();
	
	
    totalInfo = totalInfo + NewStr() + "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);

    // Статистика по читам
    Statistic_AddValue(PChar, "Cheats.F41", 1);
}

string descF42 = "Обновление массива локаций";
void CalculateInfoDataF42()
{
    totalInfo = descF42;

    LocationInit();
	IslandsInit();

    totalInfo = totalInfo + NewStr() + "Команда отработала успешно!";
    LanguageCloseFile(idLngFile);
    SetFormatedText("DEBUGER_INFO",totalInfo);

    // Статистика по читам
    Statistic_AddValue(PChar, "Cheats.F41", 1);
}

void ReloadByStr()
{
	// разбор строки
	string  loc = stripblank(GetSubStringByNum(GameInterface.teleport_edit.str, 0));
	string  grp = stripblank(GetSubStringByNum(GameInterface.teleport_edit.str, 1));
	string  ltr = stripblank(GetSubStringByNum(GameInterface.teleport_edit.str, 2));

    int i = FindLocation(loc);
    if (i != -1)
    {
        if(CheckAttribute(&locations[i],"fastreload"))
        {
			if (GetCityFrom_Sea(locations[i].fastreload) != "")
		    {
		        setCharacterShipLocation(pchar, GetCityFrom_Sea(locations[i].fastreload));
		        setWDMPointXZ(GetCityFrom_Sea(locations[i].fastreload));
		    }
	    }
	    else
	    {
	        if (locations[i].type == "seashore" || locations[i].type == "mayak")
	        {
	            setCharacterShipLocation(pchar, loc));
		        setWDMPointXZ(loc);
	        }
	    }
	    DoQuestReloadToLocation(loc, grp, ltr, "");
	    Log_Info(loc);
	    
		// Статистика по читам
		Statistic_AddValue(PChar, "Cheats.ReloadByStr", 1);
    }
    else
    {
        Log_Info("Нет локации");
    }
}

void GetRealCoordsObjects()
{
	trace("---------");
	trace("Barbados (island)					: " + Map_GetRealCoordX(946.0062) + " " + Map_GetRealCoordZ(-486.9014));
	trace("Бриджтаун 							: " + Map_GetRealCoordX(903.6217) + " " + Map_GetRealCoordZ(-522.2799));
	trace("Mayak2 (маяк Барбадоса)				: " + Map_GetRealCoordX(918.619) + " " + Map_GetRealCoordZ(-506.827));
	trace("Shore4 (мыс Гаррисон)				: " + Map_GetRealCoordX(919.808) + " " + Map_GetRealCoordZ(-448.061));
	trace("Shore5 (мыс Раггед Пойнт)			: " + Map_GetRealCoordX(983.787) + " " + Map_GetRealCoordZ(-518.14));	
	trace("---------");
	trace("Antigua (island)						: " + Map_GetRealCoordX(903.9222) + " " + Map_GetRealCoordZ(109.0605));
	trace("Сент-Джонс 							: " + Map_GetRealCoordX(852.4083) + " " + Map_GetRealCoordZ(128.9092));
	trace("Shore1 (мыс Бун)						: " + Map_GetRealCoordX(880.892) + " " + Map_GetRealCoordZ(148.897));
	trace("Shore2 (залив Уиллогби)				: " + Map_GetRealCoordX(931.028) + " " + Map_GetRealCoordZ(74.5353));
	trace("---------");
	trace("Curacao (island) 					: " + Map_GetRealCoordX(383.4142) + " " + Map_GetRealCoordZ(-691.11));
	trace("Виллемштадт 							: " + Map_GetRealCoordX(396.1) + " " + Map_GetRealCoordZ(-722.8));	
	trace("Shore22 (Пальмовый берег)			: " + Map_GetRealCoordX(354.604) + " " + Map_GetRealCoordZ(-678.54));
	trace("Shore23 (Мыс Кальвинистов)			: " + Map_GetRealCoordX(347.313) + " " + Map_GetRealCoordZ(-705.112));
	trace("Shore24 (берег Приют Контрабандиста)	: " + Map_GetRealCoordX(455.427) + " " + Map_GetRealCoordZ(-740.655));
	trace("---------");
	trace("SentMartin (island)					: " + Map_GetRealCoordX(921.559) + " " + Map_GetRealCoordZ(523.596));
	trace("Мариго 								: " + Map_GetRealCoordX(900.0994) + " " + Map_GetRealCoordZ(501.6531));	
	trace("Shore40 (берег Спасения)				: " + Map_GetRealCoordX(924.442) + " " + Map_GetRealCoordZ(554.385));	
	trace("Shore41 (бухта Неистового ветра)		: " + Map_GetRealCoordX(898.877) + " " + Map_GetRealCoordZ(522.703));	
	trace("---------");
	trace("Guadeloupe (island)					: " + Map_GetRealCoordX(537.114) + " " + Map_GetRealCoordZ(-25.3853));	
	trace("Бас-Тер 								: " + Map_GetRealCoordX(462.2107) + " " + Map_GetRealCoordZ(-73.0837));		
	trace("Mayak4 (маяк Гваделупы)				: " + Map_GetRealCoordX(465.076) + " " + Map_GetRealCoordZ(-38.9423));		
	trace("Shore28 (бухта Морн л'О)				: " + Map_GetRealCoordX(536.636) + " " + Map_GetRealCoordZ(26.1279));		
	trace("Shore29 (пляж Капстер)				: " + Map_GetRealCoordX(507.669) + " " + Map_GetRealCoordZ(-75.4176));		
	trace("Shore30 (бухта Гран Бур)				: " + Map_GetRealCoordX(549.807) + " " + Map_GetRealCoordZ(-69.7107));		
	trace("Shore31 (мыс Недоступный)			: " + Map_GetRealCoordX(589.889) + " " + Map_GetRealCoordZ(-65.0601));		
	trace("---------");
	trace("Martinique (island) 					: " + Map_GetRealCoordX(538.524) + " " + Map_GetRealCoordZ(-385.567));		
	trace("Форт-де-Франс 						: " + Map_GetRealCoordX(513.51) + " " + Map_GetRealCoordZ(-397.645));		
	trace("Ле-Франсуа 							: " + Map_GetRealCoordX(559.008) + " " + Map_GetRealCoordZ(-368.16));		
	trace("Shore38 (пляж Ламантен)				: " + Map_GetRealCoordX(481.181) + " " + Map_GetRealCoordZ(-340.832));		
	trace("Shore39 (бухта Ле Марен)				: " + Map_GetRealCoordX(557.181) + " " + Map_GetRealCoordZ(-422.987));		
	trace("---------");
	trace("Bermudes (island)					: " + Map_GetRealCoordX(920.738) + " " + Map_GetRealCoordZ(920.767));		
	trace("Пиратское поселение 					: " + Map_GetRealCoordX(931.059) + " " + Map_GetRealCoordZ(928.281));		
	trace("Shore3 (залив Руны)					: " + Map_GetRealCoordX(915.745) + " " + Map_GetRealCoordZ(966.469));		
	trace("Shore_ship1 (бухта Разбитого Корыта) : " + Map_GetRealCoordX(968.947) + " " + Map_GetRealCoordZ(923.636));		
	trace("---------");
	trace("Maracaibo (areal) 					: " + Map_GetRealCoordX(178.51) + " " + Map_GetRealCoordZ(-870.37));		
	trace("Маракайбо 							: " + Map_GetRealCoordX(134.82) + " " + Map_GetRealCoordZ(-939.65));		
	trace("Shore37 (бухта Гуахира)				: " + Map_GetRealCoordX(140.753) + " " + Map_GetRealCoordZ(-828.99));		
	trace("Shore_ship3 (мыс Несбывшихся Надежд)	: " + Map_GetRealCoordX(198.162) + " " + Map_GetRealCoordZ(-994.035));		
	trace("---------");
	trace("Beliz (areal) 						: " + Map_GetRealCoordX(-896.084) + " " + Map_GetRealCoordZ(230.227));		
	trace("Shore_ship2 (залив Гибели)			: " + Map_GetRealCoordX(-1022.94) + " " + Map_GetRealCoordZ(629.355));		
	trace("Shore6 (мыс Каточе)					: " + Map_GetRealCoordX(-909.655) + " " + Map_GetRealCoordZ(629.079));		
	trace("Shore7 (залив Косумель)				: " + Map_GetRealCoordX(-915.581) + " " + Map_GetRealCoordZ(409.002));		
	trace("Shore8 (бухта Четумаль)				: " + Map_GetRealCoordX(-963.489) + " " + Map_GetRealCoordZ(281.628));		
	trace("Белиз 								: " + Map_GetRealCoordX(-978.396) + " " + Map_GetRealCoordZ(158.751));		
	trace("Shore9 (бухта Аматике)				: " + Map_GetRealCoordX(-1017.2) + " " + Map_GetRealCoordZ(-33.7293));		
	trace("Shore10 (лагуна Каратаска)			: " + Map_GetRealCoordX(-818.198) + " " + Map_GetRealCoordZ(-177.208));		
	trace("---------");
	trace("Jamaica (island)						: " + Map_GetRealCoordX(-298.0) + " " + Map_GetRealCoordZ(-128.0));		
	trace("Порт-Ройал 							: " + Map_GetRealCoordX(-250.157) + " " + Map_GetRealCoordZ(-150.839));		
	trace("Shore35 (мыс Негрил)					: " + Map_GetRealCoordX(-446.951) + " " + Map_GetRealCoordZ(-107.118));			
	trace("Shore36 (бухта Портленд)				: " + Map_GetRealCoordX(-281.543) + " " + Map_GetRealCoordZ(-164.245));			
	trace("Mayak3 (маяк Порт Рояля)				: " + Map_GetRealCoordX(-224.127) + " " + Map_GetRealCoordZ(-163.435));			
	trace("---------");
	trace("PuertoRico (island) 					: " + Map_GetRealCoordX(506.489) + " " + Map_GetRealCoordZ(460.815));			
	trace("Сан-Хуан 							: " + Map_GetRealCoordX(528.645) + " " + Map_GetRealCoordZ(484.18));				
	trace("Shore44 (бухта Агуадилья)			: " + Map_GetRealCoordX(392.82) + " " + Map_GetRealCoordZ(501.808));				
	trace("Shore45 (пляж Фахардо)				: " + Map_GetRealCoordX(602.049) + " " + Map_GetRealCoordZ(458.322));				
	trace("---------");
	trace("Cuba1 (areal) 						: " + Map_GetRealCoordX(-358.027) + " " + Map_GetRealCoordZ(819.223));				
	trace("Сантьяго 							: " + Map_GetRealCoordX(-339.796) + " " + Map_GetRealCoordZ(771.839));					
	trace("Пуэрто-Принсипе 						: " + Map_GetRealCoordX(-282.032) + " " + Map_GetRealCoordZ(839.056));					
	trace("Shore11 (мыс Камагуэй)				: " + Map_GetRealCoordX(-386.907) + " " + Map_GetRealCoordZ(883.044));				
	trace("Shore12 (залив Анна Мария)			: " + Map_GetRealCoordX(-468.486) + " " + Map_GetRealCoordZ(838.497));				
	trace("Mayak9 (маяк Сантьяго)				: " + Map_GetRealCoordX(-333.295) + " " + Map_GetRealCoordZ(723.486));				
	trace("---------");
	trace("Cuba2 (areal) 						: " + Map_GetRealCoordX(-640.61) + " " + Map_GetRealCoordZ(870.058));					
	trace("Гавана 								: " + Map_GetRealCoordX(-663.685) + " " + Map_GetRealCoordZ(913.862));					
	trace("Shore13 (залив Батабано)				: " + Map_GetRealCoordX(-613.56) + " " + Map_GetRealCoordZ(886.009));				
	trace("Shore14 (бухта Хувентуд)				: " + Map_GetRealCoordX(-653.269) + " " + Map_GetRealCoordZ(871.013));				
	trace("Shore15 (мыс Сан Антонио)			: " + Map_GetRealCoordX(-715.129) + " " + Map_GetRealCoordZ(797.212));				
	trace("Mayak10 (маяк Гаваны)				: " + Map_GetRealCoordX(-647.18) + " " + Map_GetRealCoordZ(925.046));				
	trace("---------");
	trace("Tortuga (island) 					: " + Map_GetRealCoordX(102.328) + " " + Map_GetRealCoordZ(852.912));				
	trace("Тортуга 								: " + Map_GetRealCoordX(116.875) + " " + Map_GetRealCoordZ(817.942));				
	trace("Shore58 (пляж Глаз Рыбы)				: " + Map_GetRealCoordX(131.064) + " " + Map_GetRealCoordZ(849.44));				
	trace("Mayak6 (маяк Тортуги)				: " + Map_GetRealCoordX(103.23) + " " + Map_GetRealCoordZ(812.356));				
	trace("---------");
	trace("Trinidad (island)					: " + Map_GetRealCoordX(889.76) + " " + Map_GetRealCoordZ(-774.746));				
	trace("Порт-оф-Спейн 						: " + Map_GetRealCoordX(848.282) + " " + Map_GetRealCoordZ(-822.588));				
	trace("Shore59 (бухта Скарборо)				: " + Map_GetRealCoordX(937.322) + " " + Map_GetRealCoordZ(-737.478));				
	trace("Shore60 (мыс Галера)					: " + Map_GetRealCoordX(906.25) + " " + Map_GetRealCoordZ(-757.928));				
	trace("Mayak1 (маяк Тринидада и Тобаго)		: " + Map_GetRealCoordX(821.24) + " " + Map_GetRealCoordZ(-847.69));				
	trace("---------");
	trace("Nevis (island)						: " + Map_GetRealCoordX(681.595) + " " + Map_GetRealCoordZ(256.013));				
	trace("Чарльзтаун 							: " + Map_GetRealCoordX(658.918) + " " + Map_GetRealCoordZ(241.972));				
	trace("Shore42 (бухта Ньюкасл)				: " + Map_GetRealCoordX(690.047) + " " + Map_GetRealCoordZ(291.621));					
	trace("Shore43 (пляж Бат)					: " + Map_GetRealCoordX(684.026) + " " + Map_GetRealCoordZ(212.793));					
	trace("Mayak5 (маяк Невиса)					: " + Map_GetRealCoordX(663.418) + " " + Map_GetRealCoordZ(228.281));					
	trace("---------");
	trace("Hispaniola1 (areal) 					: " + Map_GetRealCoordX(198.977) + " " + Map_GetRealCoordZ(588.696));					
	trace("Санто-Доминго 						: " + Map_GetRealCoordX(198.683) + " " + Map_GetRealCoordZ(547.97));					
	trace("Ла-Вега 								: " + Map_GetRealCoordX(166.708) + " " + Map_GetRealCoordZ(662.952));					
	trace("Shore32 (мыс Исабела)				: " + Map_GetRealCoordX(130.591) + " " + Map_GetRealCoordZ(682.362));						
	trace("Shore33 (бухта Самана)				: " + Map_GetRealCoordX(229.081) + " " + Map_GetRealCoordZ(593.727));						
	trace("Mayak8 (маяк Санто-Доминго)			: " + Map_GetRealCoordX(168.314) + " " + Map_GetRealCoordZ(520.218));						
	trace("---------");
	trace("Hispaniola2 (areal) 					: " + Map_GetRealCoordX(-47.1762) + " " + Map_GetRealCoordZ(625.596));					
	trace("Порт-о-Пренс 						: " + Map_GetRealCoordX(22.521) + " " + Map_GetRealCoordZ(592.233));					
	trace("Shore34 (бухта Гонаив)				: " + Map_GetRealCoordX(0.999614) + " " + Map_GetRealCoordZ(643.122));							
	trace("Mayak7 (маяк Порт-о-Пренса)			: " + Map_GetRealCoordX(-14.9756) + " " + Map_GetRealCoordZ(606.258));						
	trace("---------");
	trace("Dominica 							: " + Map_GetRealCoordX(783.057) + " " + Map_GetRealCoordZ(-256.833));					
	trace("Shore27 (мыс Скотс Хед)				: " + Map_GetRealCoordX(779.89) + " " + Map_GetRealCoordZ(-295.002));								
	trace("Shore26 (пляж Касл Брус)				: " + Map_GetRealCoordX(803.577) + " " + Map_GetRealCoordZ(-252.617));								
	trace("---------");
	trace("Теркс 								: " + Map_GetRealCoordX(443.257) + " " + Map_GetRealCoordZ(939.102));						
	trace("Shore57 (залив Южный)				: " + Map_GetRealCoordX(434.944) + " " + Map_GetRealCoordZ(923.524));								
	trace("Shore56 (залив Северный)				: " + Map_GetRealCoordX(444.298) + " " + Map_GetRealCoordZ(954.975));								
	trace("---------");
	trace("Кайман 								: " + Map_GetRealCoordX(-489.6) + " " + Map_GetRealCoordZ(362.455));						
	trace("Shore17 (залив Эсмеральды)			: " + Map_GetRealCoordX(-505.038) + " " + Map_GetRealCoordZ(348.115));									
	trace("Shore16 (Пустынный пляж)				: " + Map_GetRealCoordX(-449.837) + " " + Map_GetRealCoordZ(366.308));
	trace("---------");
	trace("Panama (areal) 						: " + Map_GetRealCoordX(-395.198) + " " + Map_GetRealCoordZ(-972.801));							
	trace("Панама 								: " + Map_GetRealCoordX(-389.965) + " " + Map_GetRealCoordZ(-949.118));							
	trace("Shore63 (залив Сан Мигель) 			: " + Map_GetRealCoordX(-328.166) + " " + Map_GetRealCoordZ(-1023.72));
	trace("---------");
	trace("PortoBello (areal) 					: " + Map_GetRealCoordX(-435.73) + " " + Map_GetRealCoordZ(-895.763));							
	trace("Порто-Белло 							: " + Map_GetRealCoordX(-427.183) + " " + Map_GetRealCoordZ(-907.277));
	trace("Shore46 (лагуна Чирики)				: " + Map_GetRealCoordX(-627.474) + " " + Map_GetRealCoordZ(-940.853));
	trace("Shore47 (залив Москитос)				: " + Map_GetRealCoordX(-486.49) + " " + Map_GetRealCoordZ(-976.966));
	trace("Shore48 (Дарьенский залив)			: " + Map_GetRealCoordX(-279.316) + " " + Map_GetRealCoordZ(-1005.49));
	trace("---------");
	trace("Cartahena (areal) 					: " + Map_GetRealCoordX(-51.2104) + " " + Map_GetRealCoordZ(-851.77));								
	trace("Картахена 							: " + Map_GetRealCoordX(-26.7669) + " " + Map_GetRealCoordZ(-872.535));								
	trace("Shore25 (бухта Ковеньяс)				: " + Map_GetRealCoordX(-115.589) + " " + Map_GetRealCoordZ(-937.387));
	trace("Mayak11 (маяк Картахены)				: " + Map_GetRealCoordX(-65.6347) + " " + Map_GetRealCoordZ(-842.072));
	trace("---------");
	trace("Caracas (areal) 						: " + Map_GetRealCoordX(435.126) + " " + Map_GetRealCoordZ(-936.197));								
	trace("Каракас 								: " + Map_GetRealCoordX(440.684) + " " + Map_GetRealCoordZ(-960.339));
	trace("Shore21 (мыс Аруба)					: " + Map_GetRealCoordX(410.688) + " " + Map_GetRealCoordZ(-913.531));
	trace("---------");
	trace("Cumana (areal) 						: " + Map_GetRealCoordX(767.999) + " " + Map_GetRealCoordZ(-936.266));								
	trace("Кумана 								: " + Map_GetRealCoordX(691.343) + " " + Map_GetRealCoordZ(-896.619));								
	trace("Shore20 (пляж Лос Текес)				: " + Map_GetRealCoordX(574.327) + " " + Map_GetRealCoordZ(-929.042));
	trace("Shore19 (бухта Карупано)				: " + Map_GetRealCoordX(768.622) + " " + Map_GetRealCoordZ(-914.469));
	trace("Shore18 (берег Бока де ла Сьерпе)	: " + Map_GetRealCoordX(924.423) + " " + Map_GetRealCoordZ(-969.921));
	trace("---------");
	trace("SantaCatalina (areal) 				: " + Map_GetRealCoordX(-742.269) + " " + Map_GetRealCoordZ(-563.205));									
	trace("Санта-Каталина 						: " + Map_GetRealCoordX(-769.375) + " " + Map_GetRealCoordZ(-537.051));
	trace("Shore53 (Берег Москитов)				: " + Map_GetRealCoordX(-792.718) + " " + Map_GetRealCoordZ(-331.728));
	trace("Shore54 (мыс Перлас)					: " + Map_GetRealCoordX(-760.343) + " " + Map_GetRealCoordZ(-484.106));
	trace("Shore55 (залив Сан Хуан дель Норте)	: " + Map_GetRealCoordX(-736.763) + " " + Map_GetRealCoordZ(-756.295));
	trace("---------");
	trace("ГПК									: " + Map_GetRealCoordX(-938.667) + " " + Map_GetRealCoordZ(938.654));										
	trace("---------");
	trace("Teno (areal)							: " + Map_GetRealCoordX(-966.062) + " " + Map_GetRealCoordZ(-294.232));										
	trace("Теночтитлан 							: " + Map_GetRealCoordX(-969.194) + " " + Map_GetRealCoordZ(-305.237));										
	trace("Shore61 (Тепейакак) 					: " + Map_GetRealCoordX(-955.553) + " " + Map_GetRealCoordZ(-281.197));
	trace("Shore62 (Истапалапу)					: " + Map_GetRealCoordX(-935.811) + " " + Map_GetRealCoordZ(-316.162));
	trace("---------");	
}
