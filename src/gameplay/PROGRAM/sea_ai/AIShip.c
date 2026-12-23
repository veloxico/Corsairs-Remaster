object	Sail, Rope, Flag, Vant, VantL, VantZ ;

#define MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER				1000.0
#define MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER_FORT		1400.0
#define MIN_ENEMY_DISTANCE_TO_DISABLE_ENTER_2_LOCATION		1150.0

bool	bAbordageShipCanBe = false;
int		iAbordageShipEnemyCharacter;

//bool	bNoDamage2Us = false;
bool	bCanEnterToLand = false;
aref	arIslandReload;
string	sIslandLocator;
string	sIslandID;
string	sSeaSoundPostfix;
int		iShipPriorityExecute = 2;
int		iShipPriorityRealize = 31;
bool	bUpdatePosMode = false;
int		iVicSoundTime = 0;
string	sSeaStartMusicName;
bool	isEnemyAround = false;
bool bSeaTravelSuperiority = false;
int iBortReloadSoundID = -1;
int iBortReloadGeneration = 0;

int		iNumShips = 0;
int		Ships[MAX_SHIPS_ON_SEA];

void Ship_EnsureListCapacity()
{
    if (GetArraySize(&Ships) <= iNumShips) SetArraySize(&Ships, iNumShips + 16);
}

#define SHIP_DETONATE_SMALL		"ShipDetonateSmall"

#event_handler("Ship_StartLoad", "Ship_StartLoad");
#event_handler("Ship_EndLoad", "Ship_EndLoad");

void CreateRiggingEnvironment()
{
	CreateEntity(&Sail, "Sail");
	LayerAddObject(sCurrentSeaExecute, &Sail, iShipPriorityExecute + 1);
	LayerAddObject(sCurrentSeaRealize, &Sail, iShipPriorityRealize + 1);
	LayerAddObject(SAILS_TRACE, &Sail, 10);
	LayerAddObject(SEA_REFLECTION2, &Sail, 3);
	Sail.MinSpeed = 0.05;

	CreateEntity(&Rope, "Rope");
	LayerAddObject(sCurrentSeaExecute, &Rope, iShipPriorityExecute + 2);
	// Draw after Sea (65530) so alpha-blended distant ropes/vants (ZWrite=false)
	// composite over water below the horizon instead of being overwritten by Sea.
	LayerAddObject(sCurrentSeaRealize, &Rope, 65531);
	
	CreateEntity(&Flag, "Flag");
	LayerAddObject(sCurrentSeaExecute, &Flag, iShipPriorityExecute + 3);
	LayerAddObject(sCurrentSeaRealize, &Flag, iShipPriorityRealize + 3);
	LayerAddObject(SEA_REFLECTION2, &Flag, 3);
	
	CreateEntity(&Vant, "Vant");
	LayerAddObject(sCurrentSeaExecute, &Vant, iShipPriorityExecute + 4);
	LayerAddObject(sCurrentSeaRealize, &Vant, 65531);
	
	CreateEntity(&VantL, "VantL");
	LayerAddObject(sCurrentSeaExecute, &VantL, iShipPriorityExecute + 4);
	LayerAddObject(sCurrentSeaRealize, &VantL, 65531);
	
	CreateEntity(&VantZ, "VantZ");
	LayerAddObject(sCurrentSeaExecute, &VantZ, iShipPriorityExecute + 4);
	LayerAddObject(sCurrentSeaRealize, &VantZ, 65531);
	
	iNumShips = 0;
}

void DeleteRiggingEnvironment()
{
	DeleteClass(&Sail);
	DeleteClass(&Rope);
	DeleteClass(&Flag);
	DeleteClass(&Vant);
	DeleteClass(&VantL);
	DeleteClass(&VantZ);
}

void DeleteShipEnvironment()
{
	DelEventHandler("Ship_CanRepeatFire", "Ship_CanRepeatFire");
	Ship_ClearBortsReloadedEvent(GetMainCharacter());
	if (iBortReloadSoundID != -1) StopSound(iBortReloadSoundID, 100);
	iBortReloadSoundID = -1;
	DeleteRiggingEnvironment();

	DelEventHandler(SHIP_CHANGE_CHARGE, "Ship_ChangeChargeEvent");  // нигде не используется???
	DelEventHandler(SHIP_DROP_GOOD, "DropGoodsToSea");
	DelEventHandler(SHIP_HULL_HIT, "Ship_HullHitEvent");
	DelEventHandler(SHIP_CHECK_RELOAD_ENABLE, "Ship_CheckMainCharacter");
	DelEventHandler(SHIP_DETONATE_SMALL, "Ship_DetonateSmall");
	DelEventHandler(SHIP_BRANDER_DETONATE, "Ship_BranderDetonate");
	DelEventHandler(SHIP_FIRE_DAMAGE, "Ship_FireDamage");
	DelEventHandler("Ship_FireContext", "Ship_FireContext");
	DelEventHandler("Ship_FireStep", "Ship_FireStep");
	DelEventHandler("Ship_SurrenderEpoch", "Ship_SurrenderEpoch");
	DelEventHandler("SeaPhonk_Flood", "SeaPhonk_Flood");
	DelEventHandler("SeaPhonk_HullCut", "SeaPhonk_HullCut");
	DelEventHandler("SeaPhonk_NuclearHullCut", "SeaPhonk_NuclearHullCut");
	DelEventHandler("SeaPhonk_InterceptNuclearHullCut", "SeaPhonk_InterceptNuclearHullCut");
	DelEventHandler("SeaPhonk_NuclearWave", "SeaPhonk_NuclearWave");
	DelEventHandler("SeaPhonk_InterceptNuclearWave", "SeaPhonk_InterceptNuclearWave");
	DelEventHandler("SeaPhonk_NuclearPressure", "SeaPhonk_NuclearPressure");
	DelEventHandler("SeaPhonk_InterceptNuclearPressure", "SeaPhonk_InterceptNuclearPressure");
	DelEventHandler("SeaPhonk_ClusterFlame", "SeaPhonk_ClusterFlame");
	DelEventHandler("SeaPhonk_MissilePuff", "SeaPhonk_MissilePuff");
	DelEventHandler("SeaPhonk_ConventionalDamage", "SeaPhonk_ConventionalDamage");
	DelEventHandler("SeaPhonk_InterceptConventionalDamage", "SeaPhonk_InterceptConventionalDamage");
	DelEventHandler("SeaPhonk_FragmentHit", "SeaPhonk_FragmentHit");
	DelEventHandler("SeaPhonk_MissileAttack", "SeaPhonk_MissileAttack");
	DelEventHandler("SeaPhonk_NuclearPower", "SeaPhonk_NuclearPower");
	DelEventHandler(SHIP_BORT_RELOADED, "Ship_OnBortReloaded");
	DelEventHandler(SHIP_ACTIVATE_FIRE_PLACE, "Ship_ActivateFirePlace");
	DelEventHandler(SHIP_UPDATE_PARAMETERS, "Ship_UpdateParameters");
	DelEventHandler(SHIP_CHECK_SITUATION, "Ship_CheckSituation");
	DelEventHandler(WHR_LIGHTNING, "Ship_Lightning");
	DelEventHandler("eSwitchPerks", "Ship_UpdatePerks");
	DelEventHandler("TornadoDamage", "Ship_TornadoDamage");
	DelEventHandler(SHIP_GET_RUNAWAY_POINT, "Ship_GetRunAwayPoint");
	DelEventHandler("frame", "Ship_VicSoundTime");
	DelEventHandler("Ship_SailsMoveSound", "Ship_SailsMoveSound");
	DelEventHandler("Ship_BortReloadEvent", "Ship_BortReloadEvent");


	for (int i=0; i<iNumShips; i++) 
	{ 
		// delete particles from ship/etc
		SendMessage(&Characters[Ships[i]], "l", MSG_SHIP_SAFE_DELETE); 

		// delete sounds from ship
		if (CheckAttribute(&Characters[Ships[i]], "Ship.Sounds"))
		{
			aref sounds; makearef(sounds, Characters[Ships[i]].Ship.Sounds);
			Ship_ReleaseStaticSounds(sounds);
		}
	}

	// scan characters for delete snd id's
	DeleteEntitiesByType("ship");
}

void ClearAllFire() // boal new
{
    for (int i=0; i<iNumShips; i++)
	{
		// delete particles from ship/etc
		SendMessage(&Characters[Ships[i]], "l", MSG_SHIP_SAFE_DELETE);
	}
}
// boal new сбросить всем в море проверку смотрения на флаг.
void Sea_ClearCheckFlag() 
{
    if (bSeaActive)
    {
		int i;
		
		for (i=0; i<iNumShips; i++)
		{
			if (!CheckAttribute(&Characters[Ships[i]], "DontCheckFlag"))
			{
			    DeleteAttribute(&Characters[Ships[i]], "CheckFlagYet"); // флаг распознования врага
			    DeleteAttribute(&Characters[Ships[i]], "CheckFlagDate");
				    DeleteAttribute(&Characters[Ships[i]], "CrimeKnowsHero");
			}
			
		}
		// фортам трем
		for (i=0; i<MAX_COLONIES; i++)
		{
			if (CheckAttribute(&colonies[i], "commanderIdx"))
			{
				if (!CheckAttribute(&Characters[sti(colonies[i].commanderIdx)], "DontCheckFlag"))
				{
					DeleteAttribute(&Characters[sti(colonies[i].commanderIdx)], "CheckFlagYet"); // флаг распознования врага
				    DeleteAttribute(&Characters[sti(colonies[i].commanderIdx)], "CheckFlagDate");
			    }
			}
		}
	}
}

void CreateShipEnvironment()
{
	SetEventHandler("Ship_CanRepeatFire", "Ship_CanRepeatFire", 0);
	Ship_ClearBortsReloadedEvent(GetMainCharacter());
	iBortReloadSoundID = -1;
	bSeaTravelSuperiority = false;
	isEnemyAround = false;
	bUpdatePosMode = false;
	iVicSoundTime = 0;

	bAbordageFortCanBe = false;
	bAbordageShipCanBe = false;
	bCanEnterToLand = false;
	sIslandLocator = "";
	sIslandID = "";
	
	for (int i = 0; i < GetArraySize(&Ships); i++) Ships[i] = -1;

	aref arCurWeather = GetCurrentWeather();
	sSeaSoundPostfix = arCurWeather.Sounds.Sea.Postfix;

	CreateRiggingEnvironment();

	SetEventHandler(SEA_GET_LAYERS, "SeaAI_GetLayers", 0);

	SetEventHandler(SHIP_NOT_ENOUGH_BALLS, "Ship_NotEnoughBalls", 0);
	SetEventHandler(SHIP_GET_CURRENT_BALLS_NUM, "Ship_GetCurrentBallsNum", 0);
	SetEventHandler(SHIP_SHIP2ISLAND_COLLISION, "Ship_Ship2IslandCollision", 0);
	SetEventHandler(SHIP_SHIP2SHIP_COLLISION, "Ship_Ship2ShipCollision", 0);
	SetEventHandler(SHIP_SAIL_DAMAGE, "Ship_SailDamage", 0);
	SetEventHandler(SHIP_FIRE_DAMAGE, "Ship_FireDamage", 0);
	SetEventHandler("Ship_FireContext", "Ship_FireContext", 0);
	SetEventHandler("Ship_FireStep", "Ship_FireStep", 0);
	SetEventHandler("Ship_SurrenderEpoch", "Ship_SurrenderEpoch", 0);
	SetEventHandler("SeaPhonk_Flood", "SeaPhonk_Flood", 0);
	SetEventHandler("SeaPhonk_HullCut", "SeaPhonk_HullCut", 0);
	SetEventHandler("SeaPhonk_NuclearHullCut", "SeaPhonk_NuclearHullCut", 0);
	SetEventHandler("SeaPhonk_InterceptNuclearHullCut", "SeaPhonk_InterceptNuclearHullCut", 0);
	SetEventHandler("SeaPhonk_NuclearWave", "SeaPhonk_NuclearWave", 0);
	SetEventHandler("SeaPhonk_InterceptNuclearWave", "SeaPhonk_InterceptNuclearWave", 0);
	SetEventHandler("SeaPhonk_NuclearPressure", "SeaPhonk_NuclearPressure", 0);
	SetEventHandler("SeaPhonk_InterceptNuclearPressure", "SeaPhonk_InterceptNuclearPressure", 0);
	SetEventHandler("SeaPhonk_ClusterFlame", "SeaPhonk_ClusterFlame", 0);
	SetEventHandler("SeaPhonk_MissilePuff", "SeaPhonk_MissilePuff", 0);
	SetEventHandler("SeaPhonk_ConventionalDamage", "SeaPhonk_ConventionalDamage", 0);
	SetEventHandler("SeaPhonk_InterceptConventionalDamage", "SeaPhonk_InterceptConventionalDamage", 0);
	SetEventHandler("SeaPhonk_FragmentHit", "SeaPhonk_FragmentHit", 0);
	SetEventHandler("SeaPhonk_MissileAttack", "SeaPhonk_MissileAttack", 0);
	SetEventHandler("SeaPhonk_NuclearPower", "SeaPhonk_NuclearPower", 0);
	SetEventHandler(SHIP_CHECK_SITUATION, "Ship_CheckSituation", 0);
	SetEventHandler(SHIP_TO_STRAND, "Ship_OnStrand", 0);
	SetEventHandler(SHIP_DEAD, "Ship_OnDead", 0);
	SetEventHandler(SHIP_UPDATE_PARAMETERS, "Ship_UpdateParameters", 0);
	SetEventHandler(SHIP_DROP_GOOD, "DropGoodsToSea", 0);
	SetEventHandler(SHIP_CREATE, "Ship_OnCreate", 0);
	SetEventHandler(SHIP_BORT_RELOADED, "Ship_OnBortReloaded", 0);
	SetEventHandler(SHIP_CHANGE_CHARGE, "Ship_ChangeChargeEvent", 0);
	SetEventHandler(SHIP_HULL_HIT, "Ship_HullHitEvent", 0);
	SetEventHandler(SHIP_CHECK_RELOAD_ENABLE, "Ship_CheckMainCharacter", 0);
	SetEventHandler(SHIP_FIRE_ACTION, "Ship_FireAction", 0);
	SetEventHandler(SHIP_GET_BORT_FIRE_DELTA, "Ship_GetBortFireDelta", 0);
	SetEventHandler(SHIP_DETONATE_SMALL, "Ship_DetonateSmall", 0);
	SetEventHandler(SHIP_ACTIVATE_FIRE_PLACE, "Ship_ActivateFirePlace", 0);
	SetEventHandler(WHR_LIGHTNING, "Ship_Lightning", 0);
	SetEventHandler(SHIP_CREATELOADSHIP, "Ship_LoadShip", 0);
	SetEventHandler(SHIP_LOAD_SHIPACTIVATEFIREPLACE, "Ship_LoadShipActivateFirePlace", 0);
	SetEventHandler(SHIP_GET_RUNAWAY_POINT, "Ship_GetRunAwayPoint", 0);
	SetEventHandler("TornadoDamage", "Ship_TornadoDamage", 0);

	SetEventHandler(SHIP_BRANDER_DETONATE, "Ship_BranderDetonate", 0);
	SetEventHandler(SHIP_MAST_DAMAGE, "Ship_MastDamage", 0);	
	SetEventHandler("eSwitchPerks", "Ship_UpdatePerks", 0);
	SetEventHandler("frame", "Ship_VicSoundTime", 0);
	SetEventHandler("Ship_SailsMoveSound", "Ship_SailsMoveSound", 0);
	SetEventHandler("Ship_BortReloadEvent", "Ship_BortReloadEvent", 0);
}	

float Ship_GetBortFireDelta()
{
	aref aCharacter = GetEventData();
	float x = GetEventData();
	float y = GetEventData();
	float z = GetEventData();
	float fDistance = GetDistance2D(x, z, stf(aCharacter.Ship.Pos.x), stf(aCharacter.Ship.Pos.z));

	float fSkill = 0.5;
	if (CheckAttribute(aCharacter, "TmpSkill.Accuracy"))
	{
		fSkill = stf(aCharacter.TmpSkill.Accuracy);
	}
	if (CheckCharacterPerk(aCharacter, "GunProfessional")) { fSkill = fSkill + 0.12; }
	if (CheckCharacterPerk(aCharacter, "LongRangeShoot"))  { fSkill = fSkill + 0.06; }
	if (fSkill > 1.25) { fSkill = 1.25; }

	float fAccuracy = 1.22 - fSkill;
	if (iArcadeSails == 1) { fAccuracy = fAccuracy - 0.15; }
	if (fAccuracy < 0.08)  { fAccuracy = 0.08; }
	if (fAccuracy > 1.20)  { fAccuracy = 1.20; }

	float fDistNorm = fDistance / 1000.0;
	if (fDistNorm > 1.0) { fDistNorm = 1.0; }

	// Нелинейный разброс: в упор (до 60-70м) ошибка < 1м даже для новичка,
	// на средней (300м) мастер 1-2м / новичок 15м,
	// на предельной (700-800м) мастер 6м (половина залпа в силуэт), новичок 50м (2% шальных).
	float fBaseSpread = pow(fDistNorm, 1.45) * 55.0;
	float fRadius = fAccuracy * fBaseSpread;

	if (fDistance < 60.0 && fRadius > 1.2)
	{
		fRadius = 1.2;
	}

	return fRadius;
}

string Ship_GetGroupID(ref rCharacter)
{
 	if (CheckAttribute(rCharacter, "SeaAI.Group"))// boal fix bug
    {
        return rCharacter.SeaAI.Group.Name;
    }
    else
    {
        return "";
    }
}
// Evidence-based crime reporting. Tactical hostility stays local; public
// reputation, hunter, patent and nation consequences require a surviving report.
int Crime_GetCrewLeakRisk(int severity)
{
	int morale = 50;
	if (CheckAttribute(pchar, "Ship.Crew.Morale")) morale = sti(pchar.Ship.Crew.Morale);

	int debtBand = 0;
	if (CheckAttribute(pchar, "CrewPayment"))
	{
		int debt = sti(pchar.CrewPayment);
		if (debt > 0) debtBand = 1;
		if (debt >= 25000) debtBand = 2;
		if (debt >= 75000) debtBand = 3;
	}

	int risk = 10 + severity * 8 + debtBand * 10;
	if (morale < 50) risk = risk + (50 - morale) / 2;
	risk = risk - GetSummonSkillFromNameToOld(pchar, SKILL_LEADERSHIP) * 4;
	risk = risk - GetSummonSkillFromNameToOld(pchar, SKILL_SNEAK) * 2;
	if (CheckOfficersPerk(pchar, "IronWill")) risk = risk - 10;
	if (risk < 0) risk = 0;
	if (risk > 85) risk = 85;
	return risk;
}

void Crime_ApplyPatentConsequence(int victimNation)
{
	if (!isMainCharacterPatented()) return;
	int patentNation = sti(Items[sti(pchar.EquipedPatentId)].Nation);
	if (GetNationRelation(patentNation, victimNation) == RELATION_ENEMY) return;

	TakeItemFromCharacter(pchar, "patent_" + NationShortName(patentNation));
	ChangeCharacterHunterScore(pchar, NationShortName(patentNation) + "hunter", 40);
	Items[sti(pchar.EquipedPatentId)].TitulCur = 1;
	Items[sti(pchar.EquipedPatentId)].TitulCurNext = 0;
	RemoveCharacterEquip(pchar, "patent");
}

void Crime_ApplyPublicConsequences(int nation, int severity, bool identityKnown)
{
	Crime_ApplyPublicConsequencesDelta(nation, severity, identityKnown, 0);
}

void Crime_ApplyPublicConsequencesDelta(int nation, int severity, bool identityKnown, int reportedSeverity)
{
	if (!identityKnown || severity <= reportedSeverity) return;
	int repLoss = 1;
	int hunter = 3;
	if (severity == 2)
	{
		repLoss = 3;
		hunter = 6;
	}
	if (severity >= 3)
	{
		repLoss = 5;
		hunter = 10;
	}
	int priorRepLoss = 0;
	int priorHunter = 0;
	if (reportedSeverity == 1) { priorRepLoss = 1; priorHunter = 3; }
	if (reportedSeverity == 2) { priorRepLoss = 3; priorHunter = 6; }
	if (reportedSeverity >= 3) { priorRepLoss = 5; priorHunter = 10; }
	ChangeCharacterReputation(pchar, -(repLoss - priorRepLoss));

	if (nation < 0 || nation >= MAX_NATIONS || nation == PIRATE) return;
	int newHunter = ChangeCharacterHunterScore(pchar, NationShortName(nation) + "hunter", hunter - priorHunter);
	Crime_ApplyPatentConsequence(nation);
	int journalHunter = ChangeCharacterHunterScore(pchar, NationShortName(nation) + "hunter", 0);
	string crimeBody = "Власти державы " + XI_ConvertString(GetNationNameByType(nation)) + " установили личность капитана. Репутация снижена на " + repLoss + ". Текущий розыск: " + journalHunter + ".";
	if (newHunter >= 10) crimeBody += " Отношения с державой стали враждебными.";
	Journal_SetSystemEntry("SystemPublicCrime" + NationShortName(nation), "SystemPublicCrime", crimeBody);
	if (newHunter >= 10)
	{
		SetNationRelation2MainCharacter(nation, RELATION_ENEMY);
		DoQuestCheckDelay("NationUpdate", 0.3);
	}
}

bool Crime_HasFleetCrew()
{
	for (int i = 0; i < COMPANION_MAX; i++)
	{
		int companionIndex = GetCompanionIndex(pchar, i);
		if (companionIndex < 0) continue;
		ref companion = GetCharacter(companionIndex);
		if (!CheckAttribute(companion, "Ship.Type") || sti(companion.Ship.Type) == SHIP_NOTUSED) continue;
		if (CheckAttribute(companion, "Ship.Crew.Quantity") && sti(companion.Ship.Crew.Quantity) > 0) return true;
	}
	return false;
}

void Crime_QueueCrewLeak(int nation, int severity)
{
	if (!Crime_HasFleetCrew()) return;
	if (severity < 1) severity = 1;
	if (severity > 3) severity = 3;
	int nextId = 1;
	if (CheckAttribute(pchar, "Crime.DeferredReports.NextId")) nextId = sti(pchar.Crime.DeferredReports.NextId) + 1;
	pchar.Crime.DeferredReports.NextId = nextId;
	string reportKey = "d" + nextId;
	pchar.Crime.DeferredReports.Items.(reportKey).Nation = nation;
	pchar.Crime.DeferredReports.Items.(reportKey).Severity = severity;
}

void Crime_ResolveDeferredReports()
{
	if (!CheckAttribute(pchar, "Crime.DeferredReports.Items")) return;
	if (!Crime_HasFleetCrew())
	{
		DeleteAttribute(pchar, "Crime.DeferredReports.Items");
		return;
	}
	aref reports;
	makearef(reports, pchar.Crime.DeferredReports.Items);
	int count = GetAttributesNum(reports);
	for (int i = 0; i < count; i++)
	{
		aref report = GetAttributeN(reports, i);
		int nation = sti(report.Nation);
		int severity = sti(report.Severity);
		if (rand(99) < Crime_GetCrewLeakRisk(severity))
		{
			Crime_ApplyPublicConsequences(nation, severity, true);
		}
	}
	DeleteAttribute(pchar, "Crime.DeferredReports.Items");
}

void Crime_RecordDebtRepudiation(int severity)
{
	// Wage disputes damage the captain's name and hiring prospects, but they
	// are not a crime against a crown and must not create national pursuit.
	Crime_QueueCrewLeak(-1, severity);
}

void CrimeLand_RememberTarget(ref target)
{
	string targetKey = "t" + target.index;
	pchar.Crime.Land.Targets.(targetKey).Index = target.index;
	pchar.Crime.Land.Targets.(targetKey).Location = pchar.location;
}

void CrimeLand_CloseTarget(int targetIndex)
{
	string targetKey = "t" + targetIndex;
	DeleteAttribute(pchar, "Crime.Land.Targets." + targetKey);
}

void Crime_MarkPlayerIntent(ref target, string action)
{
	// Resolution belongs to the previous incident, not to this NPC forever.
	DeleteAttribute(target, "Crime.ReportResolved");
	target.Crime.PlayerIntent = action;
	target.Crime.PlayerIntentDay = GetDataDay();
	target.CrimeIntent.Dialog.AttackerIndex = GetMainCharacterIndex();
	target.CrimeIntent.Dialog.Action = action;
	target.CrimeIntent.Dialog.Day = GetDataDay();
	CrimeLand_RememberTarget(target);
	WdmMilitaryParticipationHit(target, true);
}

bool Crime_HasPlayerIntent(ref target)
{
	if (CheckAttribute(target, "Situation")) return false;
	if (CheckAttribute(target, "chr_ai.immortal") && sti(target.chr_ai.immortal) != 0) return false;
	if (CheckAttribute(target, "CrimeIntent.Dialog.AttackerIndex"))
	{
		if (sti(target.CrimeIntent.Dialog.AttackerIndex) != GetMainCharacterIndex()) return false;
		if (CheckAttribute(target, "CrimeIntent.Dialog.Day") && sti(target.CrimeIntent.Dialog.Day) != GetDataDay()) return false;
		return true;
	}
	if (!CheckAttribute(target, "Crime.PlayerIntent")) return false;
	if (CheckAttribute(target, "Crime.PlayerIntentDay") && sti(target.Crime.PlayerIntentDay) != GetDataDay()) return false;
	return true;
}

bool CrimeLand_HasExternalWitness(ref victim)
{
	int count = FindNearCharacters(victim, 15.0, -1.0, -1.0, 0.01, true, true);
	for (int i = 0; i < count; i++)
	{
		int witnessIndex = sti(chrFindNearCharacters[i].index);
		if (witnessIndex == GetMainCharacterIndex() || witnessIndex == sti(victim.index)) continue;
		ref witness = GetCharacter(witnessIndex);
		if (LAi_IsDead(witness)) continue;
		if (CheckAttribute(witness, "chr_ai.group"))
		{
			if (witness.chr_ai.group == "player") continue;
			if (witness.chr_ai.group == "player_own") continue;
		}
		return true;
	}
	return false;
}

void CrimeLand_RecordDeath(ref attack, ref victim, int severity)
{
	WdmMilitaryParticipationMurder(victim, sti(attack.index));
	if (sti(attack.index) != GetMainCharacterIndex() && !IsOfficer(attack) && !IsCompanion(attack)) return;
	if (CheckAttribute(victim, "Crime.ReportResolved")) return;
	victim.Crime.ReportResolved = true;
	victim.Killer.Index = attack.index;
	CrimeLand_CloseTarget(sti(victim.index));
	DeleteAttribute(victim, "Crime.PlayerIntent");
	DeleteAttribute(victim, "CrimeIntent.Dialog");

	int nation = -1;
	if (CheckAttribute(victim, "nation")) nation = sti(victim.nation);
	bool witnessed = CrimeLand_HasExternalWitness(victim);
	// The victim can raise a combat alarm alone; only another living NPC is evidence.
	if (witnessed)
	{
		Crime_ApplyPublicConsequences(nation, severity, true);
		return;
	}
	Crime_QueueCrewLeak(nation, severity);
}

void Crime_RecordNamedCreditorDeath(ref creditor, int killerIndex)
{
	if (killerIndex < 0) return;
	ref killer = GetCharacter(killerIndex);
	if (killerIndex != GetMainCharacterIndex() && !IsOfficer(killer) && !IsCompanion(killer)) return;
	CrimeLand_RecordDeath(killer, creditor, 3);
}

void CrimeLand_ResolveLocation(string locationId)
{
	if (!CheckAttribute(pchar, "Crime.Land.Targets")) return;
	aref targets;
	makearef(targets, pchar.Crime.Land.Targets);
	int count = GetAttributesNum(targets);
	for (int i = count - 1; i >= 0; i--)
	{
		aref item = GetAttributeN(targets, i);
		string targetKey = GetAttributeName(item);
		if (!CheckAttribute(item, "Location") || item.Location != locationId) continue;
		int targetIndex = sti(item.Index);
		if (targetIndex >= 0)
		{
			ref target = GetCharacter(targetIndex);
			if (!LAi_IsDead(target) && !CheckAttribute(target, "Crime.ReportResolved"))
			{
				target.Crime.ReportResolved = true;
				int nation = -1;
				if (CheckAttribute(target, "nation")) nation = sti(target.nation);
				Crime_ApplyPublicConsequences(nation, 1, true);
			}
			// A surviving victim has finished this report, not every future incident.
			if (!LAi_IsDead(target)) DeleteAttribute(target, "Crime.ReportResolved");
			DeleteAttribute(target, "Crime.PlayerIntent");
			DeleteAttribute(target, "CrimeIntent.Dialog");
		}
		DeleteAttribute(pchar, "Crime.Land.Targets." + targetKey);
	}
}

bool CrimeSea_IsNearAuthority()
{
	if (!CheckAttribute(pchar, "Ship.Pos.x")) return false;
	float px = stf(pchar.Ship.Pos.x);
	float pz = stf(pchar.Ship.Pos.z);
	if (bIsFortAtIsland && GetDistance2D(px, pz, fFort_x, fFort_z) < 1700.0) return true;

	int islandIndex = FindIsland(pchar.location);
	if (islandIndex < 0) return false;
	if (!CheckAttribute(&Islands[islandIndex], "reload")) return false;
	aref reloads;
	aref locator;
	makearef(reloads, Islands[islandIndex].reload);
	int count = GetAttributesNum(reloads);
	for (int i = 0; i < count; i++)
	{
		locator = GetAttributeN(reloads, i);
		if (!CheckAttribute(locator, "label") || !CheckAttribute(locator, "x") || !CheckAttribute(locator, "z")) continue;
		if (findsubstr(locator.label, "Port", 0) == -1) continue;
		if (GetDistance2D(px, pz, stf(locator.x), stf(locator.z)) < 2000.0) return true;
	}
	return false;
}

bool CrimeSea_ObserveFort(ref victim)
{
	if (!CheckAttribute(victim, "Ship.Pos.x") || !CheckAttribute(victim, "Ship.Pos.z")) return false;
	int nation = sti(victim.nation);
	string nationKey = NationShortName(nation);
	bool witnessed = false;
	bool relationsChanged = false;
	for (int slot = 0; slot < iNumForts; slot++)
	{
		int fortIndex = sti(Forts[slot].fortcmdridx);
		if (fortIndex < 0 || fortIndex >= TOTAL_CHARACTERS) continue;
		ref fort = GetCharacter(fortIndex);
		if (LAi_IsDead(fort) || !CheckAttribute(fort, "Fort.Mode") || sti(fort.Fort.Mode) != FORT_NORMAL) continue;
		int fortNation = sti(fort.nation);
		if (fortNation < 0 || fortNation >= MAX_NATIONS || fortNation == PIRATE) continue;
		if (fortNation != nation && GetNationRelation(fortNation, nation) != RELATION_FRIEND) continue;
		if (!CheckAttribute(&Forts[slot], "position.x") || !CheckAttribute(&Forts[slot], "position.z")) continue;
		// Use the fort's existing recognition zone, centered on the crime.
		if (GetDistance2D(stf(victim.Ship.Pos.x), stf(victim.Ship.Pos.z), stf(Forts[slot].position.x), stf(Forts[slot].position.z)) >=
			MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER_FORT * 1.5) continue;
		aref reporter;
		makearef(reporter, pchar.Crime.Sea.(nationKey).Authority.Reporter);
		bool identityKnown = CrimeSea_ReporterKnowsHero(fort);
		if (CheckAttribute(reporter, "IdentityKnown") && sti(reporter.IdentityKnown) != 0) identityKnown = true;
		CrimeSea_SetReporter(reporter, 1, identityKnown, sti(pchar.Crime.Sea.(nationKey).AttackFlagNation));
		witnessed = true;
		if (GetRelation(fortIndex, GetMainCharacterIndex()) != RELATION_ENEMY)
		{
			SetCharacterRelationBoth(fortIndex, GetMainCharacterIndex(), RELATION_ENEMY);
			relationsChanged = true;
		}
	}
	if (relationsChanged) UpdateRelations();
	return witnessed;
}

void CrimeSea_ReportAuthority(int nation)
{
	string nationKey = NationShortName(nation);
	if (!CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Authority.Reporter.IdentityKnown") ||
		sti(pchar.Crime.Sea.(nationKey).Authority.Reporter.IdentityKnown) == 0) return;
	int reportedSeverity = 0;
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".ReportedSeverity"))
		reportedSeverity = sti(pchar.Crime.Sea.(nationKey).ReportedSeverity);
	int severity = sti(pchar.Crime.Sea.(nationKey).Severity);
	if (severity <= reportedSeverity) return;
	Crime_ApplyPublicConsequencesDelta(nation, severity, true, reportedSeverity);
	pchar.Crime.Sea.(nationKey).ReportedSeverity = severity;
}

void CrimeSea_ScheduleResolution()
{
	if (CheckAttribute(pchar, "quest.CrimeSeaResolve")) return;
	pchar.quest.CrimeSeaResolve.win_condition.l1 = "ExitFromSea";
	pchar.quest.CrimeSeaResolve.function = "CrimeSea_ResolveQuest";
}

bool CrimeSea_ReporterKnowsHero(ref reporter)
{
	if (sti(pchar.nation) == GetBaseHeroNation()) return true;
	return CheckAttribute(reporter, "CrimeKnowsHero");
}

void CrimeSea_SetReporter(aref reporter, int state, bool identityKnown, int attackFlagNation)
{
	reporter.State = state;
	reporter.IdentityKnown = identityKnown;
	reporter.AttackFlagNation = attackFlagNation;
}

bool CrimeSea_IsLawfulPrize(ref victim)
{
	int nation = sti(victim.nation);
	if (nation == PIRATE) return true;
	if (GetNationRelation(GetBaseHeroNation(), nation) == RELATION_ENEMY) return true;
	if (isMainCharacterPatented())
	{
		int patentNation = sti(Items[sti(pchar.EquipedPatentId)].Nation);
		if (GetNationRelation(patentNation, nation) == RELATION_ENEMY) return true;
	}
	return false;
}

void CrimeSea_Begin(ref victim, ref groupCommander)
{
	int nation = sti(victim.nation);
	if (nation < 0 || nation >= MAX_NATIONS) return;
	// Open war and covered privateer prizes are no crime at all.
	if (CrimeSea_IsLawfulPrize(victim)) return;
	if (CheckAttribute(victim, "Situation")) return;

	string nationKey = NationShortName(nation);
	bool firstIncident = !CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Active");
	pchar.Crime.Sea.(nationKey).Active = true;
	pchar.Crime.Sea.(nationKey).Nation = nation;
	if (firstIncident)
	{
		pchar.Crime.Sea.(nationKey).Severity = 1;
		pchar.Crime.Sea.(nationKey).AttackFlagNation = pchar.nation;
	}

	string targetKey = "t" + victim.index;
	string groupKey = "g" + groupCommander.index;
	pchar.Crime.Sea.(nationKey).Groups.(groupKey) = 1;
	aref targetReporter;
	makearef(targetReporter, pchar.Crime.Sea.(nationKey).Targets.(targetKey));
	CrimeSea_SetReporter(targetReporter, 1, CrimeSea_ReporterKnowsHero(victim), sti(pchar.Crime.Sea.(nationKey).AttackFlagNation));
	if (CrimeSea_IsNearAuthority())
	{
		aref authorityReporter;
		makearef(authorityReporter, pchar.Crime.Sea.(nationKey).Authority.Reporter);
		bool identityKnown = sti(pchar.nation) == GetBaseHeroNation();
		if (CheckAttribute(authorityReporter, "IdentityKnown") && sti(authorityReporter.IdentityKnown) != 0) identityKnown = true;
		CrimeSea_SetReporter(authorityReporter, 1, identityKnown, sti(pchar.Crime.Sea.(nationKey).AttackFlagNation));
	}

	for (int i = 0; i < iNumShips; i++)
	{
		int witnessIndex = Ships[i];
		if (witnessIndex < 0 || witnessIndex == GetMainCharacterIndex() || witnessIndex == sti(victim.index)) continue;
		ref witness = GetCharacter(witnessIndex);
		if (LAi_IsDead(witness) || IsCompanion(witness)) continue;
		// Observation is centered on the incident (the victim), not on the
		// attacker: a third party near the victim saw the attack even when the
		// player fired from long range.
		if (Ship_GetDistance2D(victim, witness) > MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER) continue;
		string witnessKey = "w" + witnessIndex;
		aref witnessReporter;
		makearef(witnessReporter, pchar.Crime.Sea.(nationKey).Witnesses.(witnessKey));
		CrimeSea_SetReporter(witnessReporter, 1, CrimeSea_ReporterKnowsHero(witness), sti(pchar.Crime.Sea.(nationKey).AttackFlagNation));
	}
	if (CrimeSea_ObserveFort(victim)) CrimeSea_ReportAuthority(nation);
	CrimeSea_ScheduleResolution();
}

void CrimeSea_AmbientAttack(ref groupCommander, ref victim)
{
	if (CheckAttribute(victim, "Coastal_Captain")) return;
	if (victim.id == "MQPirate")
	{
		Ship_NationAgressive(groupCommander, victim);
		return;
	}
	if (CheckAttribute(victim, "ShipEnemyDisable") || CheckAttribute(victim, "AlwaysFriend")) return;
	SetCharacterRelationBoth(sti(victim.index), GetMainCharacterIndex(), RELATION_ENEMY);
	SetCharacterRelationBoth(sti(groupCommander.index), GetMainCharacterIndex(), RELATION_ENEMY);
	for (int i = 0; i < MAX_SHIP_GROUPS; i++) AIGroups[i].TempTask = false;
	CrimeSea_Begin(victim, groupCommander);
}

void CrimeSea_HandleUntrackedEnemy(ref groupCommander, ref victim)
{
	// Quest protection keeps the exact vanilla no-op: no hostility, no report.
	if (CheckAttribute(victim, "Coastal_Captain")) return;
	if (CheckAttribute(victim, "ShipEnemyDisable") || CheckAttribute(victim, "AlwaysFriend")) return;
	// Mayor-quest pirate keeps its vanilla quest reroute, which punishes nothing itself.
	if (victim.id == "MQPirate")
	{
		Ship_NationAgressive(groupCommander, victim);
		return;
	}
	// Tactical hostility is immediate but stays local: no reputation, hunter,
	// patent, flag or nation-relation change happens here.
	SetCharacterRelationBoth(sti(victim.index), GetMainCharacterIndex(), RELATION_ENEMY);
	SetCharacterRelationBoth(sti(groupCommander.index), GetMainCharacterIndex(), RELATION_ENEMY);
	if (CheckAttribute(victim, "SeaAI.Group.Name"))
		Group_SetEnemyToCharacter(victim.SeaAI.Group.Name, GetMainCharacterIndex());
	for (int i = 0; i < MAX_SHIP_GROUPS; i++) AIGroups[i].TempTask = false;
	// Lawful war and covered privateer prizes are no crime at all.
	if (CrimeSea_IsLawfulPrize(victim)) return;
	// Quest-involved ships keep local hostility only; their quests own outcomes.
	if (CheckAttribute(victim, "Situation")) return;
	// Unlawful victim the encounter pre-marked hostile: open one deferred
	// incident so a surviving report decides exactly once.
	CrimeSea_Begin(victim, groupCommander);
}

ref CrimeSea_GetGroupCommander(ref victim)
{
	if (CheckAttribute(victim, "SeaAI.Group.Name"))
	{
		int commanderIndex = Group_GetGroupCommanderIndex(victim.SeaAI.Group.Name);
		if (commanderIndex >= 0) return GetCharacter(commanderIndex);
	}
	return victim;
}

void CrimeSea_PreparePlayerBallHit(ref victim)
{
	if (DebugAI_ProtectRelations()) return;
	ref groupCommander = CrimeSea_GetGroupCommander(victim);
	if (CrimeSea_IsTrackedAmbient(groupCommander, victim))
	{
		// A newly hit escort joins the existing incident before damage is applied.
		CrimeSea_Begin(victim, groupCommander);
		return;
	}
	if (GetRelation(sti(victim.index), GetMainCharacterIndex()) == RELATION_ENEMY ||
		GetRelation(sti(groupCommander.index), GetMainCharacterIndex()) == RELATION_ENEMY)
	{
		// Pre-marked hostility stays tactical: local fight now, one deferred
		// incident for unlawful victims, quest routing where it applies.
		CrimeSea_HandleUntrackedEnemy(groupCommander, victim);
		return;
	}
	CrimeSea_AmbientAttack(groupCommander, victim);
	if (!CrimeSea_IsTrackedShip(victim)) return;
	if (CheckAttribute(victim, "SeaAI.Group.Name"))
		Group_SetEnemyToCharacter(victim.SeaAI.Group.Name, GetMainCharacterIndex());
}

bool CrimeSea_IsTrackedShip(ref ship)
{
	string shipKey = "t" + ship.index;
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation == PIRATE) continue;
		string nationKey = NationShortName(nation);
		if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Targets." + shipKey)) return true;
	}
	return false;
}

bool CrimeSea_IsTrackedAmbient(ref groupCommander, ref ship)
{
	if (CrimeSea_IsTrackedShip(ship)) return true;
	string groupKey = "g" + groupCommander.index;
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation == PIRATE) continue;
		string nationKey = NationShortName(nation);
		if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Groups." + groupKey)) return true;
	}
	return false;
}

bool CrimeSea_CanReleaseActor(ref actor)
{
	if (!CheckAttribute(actor, "index") || !CheckAttribute(actor, "id")) return false;
	int index = sti(actor.index);
	if (index < 0 || index >= TOTAL_CHARACTERS) return false;
	// These callbacks/passenger owners still address the original character slot.
	if (CheckAttribute(pchar, "GenQuest.Survive_In_SeaOfficerIdx") && sti(pchar.GenQuest.Survive_In_SeaOfficerIdx) == index) return false;
	if (CheckAttribute(pchar, "GenQuest.Survive_In_SeaPrisonerIdx") && sti(pchar.GenQuest.Survive_In_SeaPrisonerIdx) == index) return false;
	if (CheckAttribute(pchar, "CustodyCombat.CaptorIndex") && sti(pchar.CustodyCombat.CaptorIndex) == index) return false;
	if (CheckAttribute(actor, "prisoned") && sti(actor.prisoned)) return false;
	for (int passenger = 0; passenger < GetPassengersQuantity(pchar); passenger++)
	{
		if (GetPassenger(pchar, passenger) == index) return false;
	}
	string survivorKey = "s" + index;
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation == PIRATE) continue;
		string nationKey = NationShortName(nation);
		// A reporter state is not an acknowledgement that its native boat is gone.
		if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Survivors." + survivorKey)) return false;
	}
	return true;
}

void CrimeSea_ArchiveActorReporter(aref incident, string listName, string actorKey, ref actor)
{
	if (!CheckAttribute(incident, listName + "." + actorKey)) return;
	int nextId = 1;
	if (CheckAttribute(incident, "NextArchivedReporter")) nextId = sti(incident.NextArchivedReporter) + 1;
	incident.NextArchivedReporter = nextId;
	string archivedKey = "r" + nextId;
	aref source, archived;
	makearef(source, incident.(listName).(actorKey));
	makearef(archived, incident.(listName).(archivedKey));
	CopyAttributes(archived, source);
	// Old saves may store just the numeric reporter value rather than State.
	if (!CheckAttribute(source, "State")) archived.State = sti(GetAttributeValue(source));
	archived.ActorIndex = actor.index;
	archived.ActorId = actor.id;
	if (CheckAttribute(actor, "trafficFleetID")) archived.FleetID = actor.trafficFleetID;
	if (CheckAttribute(actor, "trafficRosterSlot")) archived.RosterSlot = actor.trafficRosterSlot;
	DeleteAttribute(incident, listName + "." + actorKey);
}

void CrimeSea_ReleaseActor(ref actor)
{
	// Caller releases the whole group after native borrowers acknowledge detach,
	// then invokes this before any character reset or index reuse.
	if (!CrimeSea_CanReleaseActor(actor)) return;
	string targetKey = "t" + actor.index;
	string witnessKey = "w" + actor.index;
	string groupKey = "g" + actor.index;
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation == PIRATE) continue;
		string nationKey = NationShortName(nation);
		if (!CheckAttribute(pchar, "Crime.Sea." + nationKey)) continue;
		aref incident;
		makearef(incident, pchar.Crime.Sea.(nationKey));
		CrimeSea_ArchiveActorReporter(incident, "Targets", targetKey, actor);
		CrimeSea_ArchiveActorReporter(incident, "Witnesses", witnessKey, actor);
		DeleteAttribute(incident, "Groups." + groupKey);
	}
}

void CrimeSea_MarkShipUnavailable(int shipIndex)
{
	string targetKey = "t" + shipIndex;
	string witnessKey = "w" + shipIndex;
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation == PIRATE) continue;
		string nationKey = NationShortName(nation);
		if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Targets." + targetKey))
			pchar.Crime.Sea.(nationKey).Targets.(targetKey).State = 0;
		if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Witnesses." + witnessKey))
			pchar.Crime.Sea.(nationKey).Witnesses.(witnessKey).State = 0;
	}
}

bool CrimeSea_IsPlayerKiller(int killerIndex)
{
	if (killerIndex == GetMainCharacterIndex()) return true;
	if (killerIndex < 0) return false;
	return IsCompanion(GetCharacter(killerIndex));
}

void CrimeSea_RecordShipDead(ref dead, int killerIndex)
{
	WdmFleetSeaMarkGone(dead);
	bool tracked = CrimeSea_IsTrackedShip(dead);
	CrimeSea_MarkShipUnavailable(sti(dead.index));
	if (!tracked || !CrimeSea_IsPlayerKiller(killerIndex)) return;
	string nationKey = NationShortName(sti(dead.nation));
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Active"))
	{
		if (sti(pchar.Crime.Sea.(nationKey).Severity) < 2) pchar.Crime.Sea.(nationKey).Severity = 2;
		if (CrimeSea_ObserveFort(dead)) CrimeSea_ReportAuthority(sti(dead.nation));
	}
}

void CrimeSea_RecordSurvivor(ref dead)
{
	if (!CrimeSea_IsTrackedShip(dead)) return;
	string nationKey = NationShortName(sti(dead.nation));
	string targetKey = "t" + dead.index;
	string survivorKey = "s" + dead.index;
	aref survivorReporter;
	makearef(survivorReporter, pchar.Crime.Sea.(nationKey).Survivors.(survivorKey));
	bool identityKnown = false;
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Targets." + targetKey + ".IdentityKnown"))
		identityKnown = sti(pchar.Crime.Sea.(nationKey).Targets.(targetKey).IdentityKnown) != 0;
	int attackFlagNation = sti(pchar.Crime.Sea.(nationKey).AttackFlagNation);
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Targets." + targetKey + ".AttackFlagNation"))
		attackFlagNation = sti(pchar.Crime.Sea.(nationKey).Targets.(targetKey).AttackFlagNation);
	CrimeSea_SetReporter(survivorReporter, 1, identityKnown, attackFlagNation);
}

void CrimeSea_RecordSurvivorPickup(int survivorIndex, bool pickedByPlayer)
{
	string survivorKey = "s" + survivorIndex;
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation == PIRATE) continue;
		string nationKey = NationShortName(nation);
		if (!CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Survivors." + survivorKey)) continue;
		if (pickedByPlayer) pchar.Crime.Sea.(nationKey).Survivors.(survivorKey).State = 2;
		else pchar.Crime.Sea.(nationKey).Survivors.(survivorKey).State = 3;
	}
}

void CrimeSea_RecordShipTaken(ref taken, int killerIndex, bool released)
{
	WdmFleetSeaMarkGone(taken);
	bool tracked = CrimeSea_IsTrackedShip(taken);
	CrimeSea_MarkShipUnavailable(sti(taken.index));
	if (!tracked || !CrimeSea_IsPlayerKiller(killerIndex)) return;
	string nationKey = NationShortName(sti(taken.nation));
	if (!CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Active")) return;
	if (sti(pchar.Crime.Sea.(nationKey).Severity) < 2) pchar.Crime.Sea.(nationKey).Severity = 2;
	if (released)
	{
		string targetKey = "t" + taken.index;
		pchar.Crime.Sea.(nationKey).Targets.(targetKey).State = 3;
	}
	if (CrimeSea_ObserveFort(taken)) CrimeSea_ReportAuthority(sti(taken.nation));
}

void CrimeSea_ReportCaptainFate(ref captain, int fate)
{
	// Per-fate captive-captain reporting, called by the ransack/governor
	// dialogue layer when a prisoner leaves player hands: 1 = handed to
	// authorities, 2 = freed where he can talk, 3 = enslaved, 4 = executed,
	// 5 = hired into the crew. Only fates 1 and 2 report, exactly once per
	// captain; silent fates record nothing. A freed or delivered captain met
	// the player face to face, so his identity is always known.
	if (CheckAttribute(captain, "Crime.FateReported")) return;
	if (fate != 1 && fate != 2) return;
	if (!CheckAttribute(captain, "nation")) return;
	// Quest-involved captains keep their hand-authored outcomes; the shared
	// sea-crime path stays out of them, mirroring the ambient protections.
	if (CheckAttribute(captain, "Coastal_Captain")) return;
	if (CheckAttribute(captain, "Situation")) return;
	if (CheckAttribute(captain, "ShipEnemyDisable") || CheckAttribute(captain, "AlwaysFriend")) return;
	if (captain.id == "MQPirate") return;
	// Lawful prizes and pirates are no crime: handing them over reports nothing.
	if (CrimeSea_IsLawfulPrize(captain)) return;
	int nation = sti(captain.nation);
	if (nation < 0 || nation >= MAX_NATIONS || nation == PIRATE) return;
	captain.Crime.FateReported = true;
	Crime_ApplyPublicConsequences(nation, 2, true);
}

int CrimeSea_GetReporterState(aref list)
{
	int result = 0;
	int count = GetAttributesNum(list);
	for (int i = 0; i < count; i++)
	{
		aref item = GetAttributeN(list, i);
		int state = 0;
		if (CheckAttribute(item, "State")) state = sti(item.State);
		else state = sti(GetAttributeValue(item));
		if (state != 1 && state != 3) continue;
		result = 1;
		if (CheckAttribute(item, "IdentityKnown") && sti(item.IdentityKnown) != 0) return 2;
	}
	return result;
}

void CrimeSea_RecordFlagReport(int nation, int severity, int attackFlagNation)
{
	string nationKey = NationShortName(nation);
	int count = 0;
	if (CheckAttribute(pchar, "Crime.FlagReports." + nationKey + ".Count")) count = sti(pchar.Crime.FlagReports.(nationKey).Count);
	pchar.Crime.FlagReports.(nationKey).Count = count + 1;
	pchar.Crime.FlagReports.(nationKey).Severity = severity;
	pchar.Crime.FlagReports.(nationKey).AttackFlagNation = attackFlagNation;
}

void CrimeSea_ResolveDirect(int nation)
{
	string nationKey = NationShortName(nation);
	if (!CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Active")) return;
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".DirectResolved")) return;
	int severity = sti(pchar.Crime.Sea.(nationKey).Severity);
	int reportState = 0;
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Authority.Reporter"))
	{
		aref authorityReporter;
		makearef(authorityReporter, pchar.Crime.Sea.(nationKey).Authority);
		reportState = CrimeSea_GetReporterState(authorityReporter);
	}
	aref reporters;
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Targets"))
	{
		makearef(reporters, pchar.Crime.Sea.(nationKey).Targets);
		int targetState = CrimeSea_GetReporterState(reporters);
		if (targetState > reportState) reportState = targetState;
	}
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Witnesses"))
	{
		makearef(reporters, pchar.Crime.Sea.(nationKey).Witnesses);
		int witnessState = CrimeSea_GetReporterState(reporters);
		if (witnessState > reportState) reportState = witnessState;
	}
	if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".Survivors"))
	{
		makearef(reporters, pchar.Crime.Sea.(nationKey).Survivors);
		int survivorState = CrimeSea_GetReporterState(reporters);
		if (survivorState > reportState) reportState = survivorState;
	}

	pchar.Crime.Sea.(nationKey).DirectResolved = true;
	if (reportState == 2)
	{
		int reportedSeverity = 0;
		if (CheckAttribute(pchar, "Crime.Sea." + nationKey + ".ReportedSeverity"))
			reportedSeverity = sti(pchar.Crime.Sea.(nationKey).ReportedSeverity);
		Crime_ApplyPublicConsequencesDelta(nation, severity, true, reportedSeverity);
		DeleteAttribute(pchar, "Crime.Sea." + nationKey);
		return;
	}
	if (reportState == 1)
		CrimeSea_RecordFlagReport(nation, severity, sti(pchar.Crime.Sea.(nationKey).AttackFlagNation));
	Crime_QueueCrewLeak(nation, severity);
	DeleteAttribute(pchar, "Crime.Sea." + nationKey);
}

void CrimeSea_ResolveQuest(string qname)
{
	for (int nation = 0; nation < MAX_NATIONS; nation++)
	{
		if (nation != PIRATE) CrimeSea_ResolveDirect(nation);
	}
}

// boal 030804 -->
void Ship_NationAgressivePatent(ref rCharacter)
{
	// патент отнимаем всегда, когда палим по другу патента
    ref rMainCharacter = GetMainCharacter();

    if (isMainCharacterPatented())
    {
        if (sti(rCharacter.nation) != PIRATE && GetNationRelation(sti(Items[sti(rMainCharacter.EquipedPatentId)].Nation), sti(rCharacter.nation)) != RELATION_ENEMY)
        {
        	TakeItemFromCharacter(rMainCharacter, "patent_" + NationShortName(sti(Items[sti(rMainCharacter.EquipedPatentId)].Nation)));
        	ChangeCharacterHunterScore(rMainCharacter, NationShortName(sti(Items[sti(rMainCharacter.EquipedPatentId)].Nation)) + "hunter", 40);
        	Items[sti(rMainCharacter.EquipedPatentId)].TitulCur = 1; // текущ звание сбросим
        	Items[sti(rMainCharacter.EquipedPatentId)].TitulCurNext = 0; // счетчик звание сбросим
        	RemoveCharacterEquip(rMainCharacter, "patent");// Удаляем патент из экипировки
        	rCharacter.CheckNationBounty = true;
        }
    }
    else
    {// без патента
    	if (sti(rCharacter.nation) != PIRATE && !CheckAttribute(rCharacter, "CheckNationBounty"))   // ещё не наказывал
    	{
    		if (GetNationRelation(GetBaseHeroNation(), sti(rCharacter.nation)) != RELATION_ENEMY)
    		{
				rCharacter.CheckNationBounty = true;
				ChangeCharacterHunterScore(rMainCharacter, NationShortName(sti(rCharacter.nation)) + "hunter", 1 + rand(2));
			}
    	}
    }
}
void Ship_NationAgressive(ref rMainGroupCharacter, ref rCharacter)// ком группы и в кого попали
{    // используется на суше при атаке города
    ref rMainCharacter = GetMainCharacter();
    
    if (CheckAttribute(rCharacter, "Coastal_Captain")) return;  // есть флаг есть, то нет ругани, это таможенник и квестовый

	//--> eddy. квест мэра на пирата
	if (rCharacter.id == "MQPirate" && sti(rCharacter.nation) != PIRATE)
	{
		rCharacter.nation = PIRATE;
		Ship_FlagRefresh(characterFromId("MQPirate")); //флаг на лету
		//Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), nMainCharacterIndex); //сваливает
      	Pchar.quest.DestroyPirate_PirateIsOut.win_condition.l1 = "ExitFromSea";
		Pchar.quest.DestroyPirate_PirateIsOut.win_condition = "DestroyPirate_PirateIsOut";
	}
	//<-- eddy. квест мэра на пирата
	else
	{
		if (CheckAttribute(rCharacter, "ShipEnemyDisable") || CheckAttribute(rCharacter, "AlwaysFriend"))  return; // флаг не обижаться на выстрелы
	    if( sti(rMainCharacter.nation) == sti(rCharacter.nation) && sti(rMainCharacter.nation) != PIRATE)
	    {
            SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
            rMainCharacter.nation = PIRATE;
			DoQuestCheckDelay(NationShortName(PIRATE) + "_flag_rise", 0.1); // применение нац отношений флага
	        // Ship_FlagRefresh(PChar); //флаг на лету
	        //SetNationToOfficers(PIRATE);
	        ChangeCharacterReputation(rMainCharacter, -10);
	    }
	    Ship_NationAgressivePatent(rCharacter); // патент отнимаем всегда, когда палим по другу патента
	    // clear group temporary task status
		for (int i=0; i<MAX_SHIP_GROUPS; i++) { AIGroups[i].TempTask = false; } // новая хрень к3

	    SetNationRelation2MainCharacter(sti(rMainGroupCharacter.nation), RELATION_ENEMY);
	    SetCharacterRelationBoth(sti(rMainGroupCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
	    // boal 04.04.04 -->
	    if (sti(rMainGroupCharacter.nation) != PIRATE)
	    {
	    	ChangeCharacterHunterScore(rMainCharacter, NationShortName(sti(rMainGroupCharacter.nation)) + "hunter", 5);
	    }
    }
    // boal 04.04.04 <--
}
// boal 030804 <--
void Ship_FireAction()
{
	aref rCharacter = GetEventData();				// we attack this character
	aref rMainGroupCharacter = GetEventData();		// commander character for rCharacter
	int iRelation = GetEventData();
	if (DebugAI_ProtectRelations()) return;
	
	if (LAi_IsDead(rCharacter)) return; // fix - нефиг палить в труп!
	// A shot is not a hit; keep the surrender and its protections intact.
	if (CheckAttribute(rCharacter, "Surrendered")) return;

	
	// if companion - decrease reputation
	if (IsCompanion(rCharacter))
	{
		if (CheckAttribute(rCharacter, "CompanionEnemyEnable") && sti(rCharacter.CompanionEnemyEnable))
		{
			SeaAI_SetCompanionEnemy(rCharacter);
			// disconnect companion from our group and set it enemy to us
		}
		return;
	}
	else
	{
	    if (CheckAttribute(rCharacter, "ShipEnemyDisable") )  return; // флаг не обижаться на выстрелы
	    // убрал || CheckAttribute(rCharacter, "AlwaysFriend") тк если по отпущенному торговцу палить, то должен обижаться
	    DeleteAttribute(rCharacter, "AlwaysFriend");
	}
			
	if (iRelation != RELATION_ENEMY)
	{
		if (WdmMilitaryEffectiveRelation(nMainCharacterIndex, sti(rCharacter.index)) == RELATION_FRIEND) return;
		CrimeSea_AmbientAttack(rMainGroupCharacter, rCharacter);

		// making whole group as enemy to us
		if (CheckAttribute(rMainGroupCharacter, "SeaAI.Group.Name"))
		{
			Group_SetEnemyToCharacter(rMainGroupCharacter.SeaAI.Group.Name, nMainCharacterIndex);
		}
		/* // наследие К3, в ВМЛ только мешает
		if (CheckAttribute(&rCharacter, "relation.UseOtherCharacter"))
		{
			if (sti(rCharacter.relation.UseOtherCharacter) >= 0)
			{
				SetCharacterRelationBoth(nMainCharacterIndex, sti(rCharacter.relation.UseOtherCharacter), RELATION_ENEMY);
			}
		}*/
	}
	else
	{
		// No instant public consequences on any hit: tactical hostility now, and
		// one deferred incident for unlawful victims behind a surviving report.
		if (CrimeSea_IsTrackedAmbient(rMainGroupCharacter, rCharacter))
			CrimeSea_Begin(rCharacter, rMainGroupCharacter);
		else CrimeSea_HandleUntrackedEnemy(rMainGroupCharacter, rCharacter);
	}
	DoQuestCheckDelay("NationUpdate", 0.3);
	//UpdateRelations();
	RefreshBattleInterface();
	
	//eddy. корабли с залоченным таском не менять
	if (CheckAttribute(rCharacter, "ShipTaskLock")) return;
	//eddy
	int i;
	string sGroupID, sGroupType;
	ref rGroup;

	// clear group temporary task status
	for (i=0; i<MAX_SHIP_GROUPS; i++) { AIGroups[i].TempTask = false; }

	// looking for enemy war/trade ships around
	for (i=0; i<iNumShips; i++)
	{
		ref rShipCharacter = GetCharacter(Ships[i]);

		if (SeaAI_GetRelation(GetMainCharacterIndex(), Ships[i]) != RELATION_ENEMY) { continue; }

		sGroupID = Ship_GetGroupID(rShipCharacter);
		sGroupType = Group_GetType(sGroupID);
		rGroup = Group_GetGroupByID(sGroupID);

		float fDistance = Ship_GetDistance2D(GetMainCharacter(), rShipCharacter);

		//вообще неясно, для чего это, если ниже всё одно атака групп
		/*if (!sti(rGroup.TempTask) && fDistance < 2000.0)	// if distance < 2 km
		{
			switch (sGroupType)
			{
				case "trade":
					Group_SetTaskRunaway(sGroupID, PLAYER_GROUP);
				break;
				case "war":
					Group_SetTaskAttack(sGroupID, PLAYER_GROUP);
				break;
				case "pirate":
					Group_SetTaskAttack(sGroupID, PLAYER_GROUP);
				break;
			}
		}*/
	}

	// if fort - return
	int iShipType = sti(rCharacter.Ship.Type);
	iShipType = sti(RealShips[iShipType].basetype);
	if (ShipsTypes[iShipType].name == "Fort") 
	{ 
		return; 
	}
	
	sGroupID = Ship_GetGroupID(rMainGroupCharacter);

	Group_SetTaskAttack(PLAYER_GROUP, sGroupID);
}

float Ship_ProjectileCannonDamageMultiply()
{
	// Native flight/save state owns the launched gun, even after a gun swap.
	int cannonType = sti(AIBalls.CurrentBallCannonType);
	if (cannonType < 0 || cannonType >= CANNON_TYPES_QUANTITY) return 0.0;
	ref cannon = GetCannonByType(cannonType);
	if (!CheckAttribute(cannon, "DamageMultiply")) return 0.0;
	return stf(cannon.DamageMultiply);
}

float Ship_MastProjectileDamageScale(ref character)
{
	// Existing authored max HP owns ship robustness; current hull damage does
	// not weaken an intact mast or change the units of saved normalized damage.
	float maximum = GetCharacterShipHP(character);
	ref starter = GetShipByType(SHIP_LUGGER);
	if (maximum <= 0.0) return 0.0;
	return Ship_ProjectileCannonDamageMultiply() * stf(starter.HP) / maximum;
}

float Ship_MastDamage()
{
	int iDamageType = GetEventData();
	int iMastNum = GetEventData();
	float x = GetEventData();
	float y = GetEventData();
	float z = GetEventData();
	float fDamage = GetEventData();
	aref rCharacter = GetEventData();
	float fMastDamageBefore = fDamage;
	
	if(LAi_IsImmortal(rCharacter)) return 0.0;

	switch (iDamageType)
	{
		case SHIP_MAST_TOUCH_ISLAND:
			if(CheckAttribute(rCharacter, "AlwaysSandbankManeuver")) return 0.0;
			fDamage = fDamage + 0.25;
		break;
		case SHIP_MAST_TOUCH_SHIP:
			aref rCollideCharacter = GetEventData();
			float fContactDamage = GetEventData();
			fDamage = fDamage + Clampf(fContactDamage);
		break;
		case SHIP_MAST_TOUCH_BALL:
			int iBallType = sti(AIBalls.CurrentBallType);
			float mastDose = 0.0;
			switch (iBallType)
			{
				case GOOD_BALLS:
					mastDose = 0.1;
				break;
				case GOOD_GRAPES:
					mastDose = 0.01;
				break;
				case GOOD_KNIPPELS:
					mastDose = 0.25;
				break;
				case GOOD_BOMBS:
					mastDose = 0.18;
				break;
				case GOOD_AIRBURST:
					mastDose = 0.22;
				break;
				case GOOD_DARTS:
					mastDose = 0.025;
				break;
			}
			fDamage = fDamage + mastDose * Ship_MastProjectileDamageScale(rCharacter);
		break;
	}


	//float fAccuracy = stf(rCharacter.TmpSkill.Accuracy);

	//fDamage = fDamage * (1.0 + (0.3 * fAccuracy));

	fDamage = Clampf(fDamage);

	// if mast fall - play sound. The damage is clamped to 0..1 above and the
	// engine drops the mast at 1.0 (SHIP::MastFall), so the old ">= 3.0" test
	// could never pass. Fire once, on the hit that actually breaks the mast.
	if (fDamage >= 1.0 && fMastDamageBefore < 1.0)
	{
		Play3DSound("mast_fall", x, y, z);
		rCharacter.ship.sp = CalculateShipSP(rCharacter);  // рефрешим паруса от модели
		rCharacter.Tmp.SpeedRecall = 0; // чтоб пересчитался манёвр
		RefreshBattleInterface();
	}

	return fDamage;
	//procMastFall
}

float Ship_GetSailState(ref rCharacter)
{
	float fSailState = 1.0;
	SendMessage(rCharacter, "le", MSG_SHIP_GET_SAIL_STATE, &fSailState);
	return fSailState;
}
// boal 27.09.05 -->
void Ship_SetExplosion(ref rCharacter, ref	rShipObject)
{
    int i = 0;
    // fire ship
	//int iNumFirePlaces = rand(2);
	//SendMessage(rShipObject, "le", MSG_SHIP_GET_NUM_FIRE_PLACES, &iNumFirePlaces);
	//for (i=0; i<=iNumFirePlaces; i++)
	//{
		//PostEvent(SHIP_ACTIVATE_FIRE_PLACE, rand(300), "ialsfl", rShipObject, rCharacter, i, "ship_onfire", 3, -1);
	//}
	//PostEvent(SHIP_ACTIVATE_FIRE_PLACE, 100, "ialsfl", rShipObject, rCharacter, i, "ship_onfire", 3, -1);  // даёт вылет
	PostEvent(SHIP_BRANDER_DETONATE, 800, "l", sti(rCharacter.index));
    Play3DSound("BlastFort", stf(rCharacter.Ship.Pos.x), stf(rCharacter.Ship.Pos.y), stf(rCharacter.Ship.Pos.z));
	Ship_SetTaskNone(SECONDARY_TASK, sti(rCharacter.index));
}
// boal <--

// --->>> Методы установки тасков
void Ship_SetSailState(int iCharacterIndex, float fSailState)
{
	SendMessage(&AISea, "laf", AI_MESSAGE_SHIP_SET_SAIL_STATE, &Characters[iCharacterIndex], fSailState);
}

void Ship_SetTaskNone(int iTaskPriority, int iCharacterIndex)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_NONE;
}

void Ship_SetTaskAbordage(int iTaskPriority, int iCharacterIndex, int iCharacterIndexAbordageTo)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_ABORDAGE;
	rCharacter.SeaAI.Task.Target = iCharacterIndexAbordageTo;
	SendMessage(&AISea, "lllaa", AI_MESSAGE_SHIP_SET_TASK, AITASK_ABORDAGE, iTaskPriority, &Characters[iCharacterIndex], &Characters[iCharacterIndexAbordageTo]);
}

void Ship_SetTaskBrander(int iTaskPriority, int iCharacterIndex, int iCharacterIndexBranderTo)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
    if (GreatRecipe_IsBeard(rCharacter)) return;
	rCharacter.SeaAI.Task = AITASK_BRANDER;
	rCharacter.SeaAI.Task.Target = iCharacterIndexBranderTo;
	SendMessage(&AISea, "lllaa", AI_MESSAGE_SHIP_SET_TASK, AITASK_BRANDER, iTaskPriority, &Characters[iCharacterIndex], &Characters[iCharacterIndexBranderTo]);
}

void Ship_SetTaskMove(int iTaskPriority, int iCharacterIndex, float x, float z)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_MOVE;
	//rCharacter.SeaAI.Task.Target = "";
	rCharacter.SeaAI.Task.Pos.x = x;
	rCharacter.SeaAI.Task.Pos.z = z;
	SendMessage(&AISea, "lllaff", AI_MESSAGE_SHIP_SET_TASK, AITASK_MOVE, iTaskPriority, &Characters[iCharacterIndex], x, z);
}

void Ship_SetTaskRunaway(int iTaskPriority, int iCharacterIndex, int iFromIndex)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_RUNAWAY;
	rCharacter.SeaAI.Task.Target = iFromIndex;	
	SendMessage(&AISea, "llla", AI_MESSAGE_SHIP_SET_TASK, AITASK_RUNAWAY, iTaskPriority, &Characters[iCharacterIndex]);	
//	Ship_SetSailState(sti(rCharacter.index), 0.5);	
}

void Ship_SetTaskAttack(int iTaskPriority, int iCharacterIndex, int iCharacterIndexVictim)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_ATTACK;
	rCharacter.SeaAI.Task.Target = iCharacterIndexVictim;
	SendMessage(&AISea, "lllaa", AI_MESSAGE_SHIP_SET_TASK, AITASK_ATTACK, iTaskPriority, &Characters[iCharacterIndex], &Characters[iCharacterIndexVictim]);
}

void Ship_SetTaskSailTo(int iTaskPriority, int iCharacterIndex, int iCharacterIndexSailTo)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_MOVE;
	rCharacter.SeaAI.Task.Target = iCharacterIndexSailTo;
	SendMessage(&AISea, "lllaa", AI_MESSAGE_SHIP_SET_TASK, AITASK_MOVE, iTaskPriority, &Characters[iCharacterIndex], &Characters[iCharacterIndexSailTo]);
}

void Ship_SetTaskDrift(int iTaskPriority, int iCharacterIndex)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_DRIFT;
	//rCharacter.SeaAI.Task.Target = "";
	SendMessage(&AISea, "llla", AI_MESSAGE_SHIP_SET_TASK, AITASK_DRIFT, iTaskPriority, &Characters[iCharacterIndex]);
}

void Ship_SetTaskDefendGroup(int iTaskPriority, int iCharacterIndex, string sDefendGroup)
{
	SendMessage(&AISea, "lllas", AI_MESSAGE_SHIP_SET_TASK, AITASK_DEFEND_GROUP, iTaskPriority, &Characters[iCharacterIndex], sDefendGroup);
}

void Ship_SetTaskDefend(int iTaskPriority, int iCharacterIndex, int iCharacterIndex2Defend)
{
	ref rCharacter = GetCharacter(iCharacterIndex);
	rCharacter.SeaAI.Task = AITASK_DEFEND;
	rCharacter.SeaAI.Task.Target = iCharacterIndex2Defend;
	SendMessage(&AISea, "lllaa", AI_MESSAGE_SHIP_SET_TASK, AITASK_DEFEND, iTaskPriority, &Characters[iCharacterIndex], &Characters[iCharacterIndex2Defend]);
}
// Методы установки тасков <<<---

void Ship_DoFire()
{
	if (CheckAttribute(&Sea, "Phonk.MissileView.Control.active") && sti(Sea.Phonk.MissileView.Control.active) && CheckAttribute(&Sea, "Phonk.MissileView.Control.manual") && sti(Sea.Phonk.MissileView.Control.manual)) return;
	if (SeaPhonk_IsActive() && CheckAttribute(&Sea, "Phonk.Weapon"))
	{
		int weapon = sti(Sea.Phonk.Weapon);
		if (weapon == 6 || weapon == 7 || weapon == 8) return;
	}
	int bCameraOutside = SeaCameras_isCameraOutside();
	SendMessage(&AISea, "lal", AI_MESSAGE_CANNON_FIRE, &Characters[nMainCharacterIndex], bCameraOutside);
}

bool Ship_CanRepeatFire()
{
	return bSeaActive && !bAbordageStarted && !bSeaReloadStarted && !dialogRun &&
		(!CheckAttribute(&Sea, "Phonk.MissileView.Control.active") || !sti(Sea.Phonk.MissileView.Control.active) || !CheckAttribute(&Sea, "Phonk.MissileView.Control.manual") || !sti(Sea.Phonk.MissileView.Control.manual)) &&
		!sti(InterfaceStates.Launched) && !CheckAttribute(pchar, "pause") && !IsEntity(&worldMap);
}

void Ship_StartLoad()
{
	aref rCharacter = GetEventData();
	aref refBaseShip = GetEventData();
	if(rCharacter.id != "0" && sti(rCharacter.ship.type) != SHIP_NOTUSED)
	{
		// Use the ship being mounted, not the captain's current type: they
		// differ while a changed ship is being restored.
		SetTextureForShip(refBaseShip, rCharacter);
	}
}

void Ship_EndLoad()
{
	SetTexturePath(0, "");
}

void Ship_SetTrackSettings(ref rCharacter)
{
	ref rShip = GetRealShip(GetCharacterShipType(rCharacter));

	rCharacter.Ship.Track.Enable = rShip.Track.Enable;
	if (!sti(rShip.Track.Enable)) return;

	rCharacter.Ship.Track.TrackDistance = 1.0;
	rCharacter.Ship.Track.WaveHeight2 = 0.9;
	rCharacter.Ship.Track.WaveHeight1 = 0.2;

	rCharacter.Ship.Track1.Texture = "ships\trailShip.tga";
	rCharacter.Ship.Track1.TrackWidthSteps = 12.0;

	rCharacter.Ship.Track2.Texture = "ships\trailKeel.tga";
	rCharacter.Ship.Track2.TrackWidthSteps = 4.0;

	rCharacter.Ship.Track1.ZStart = rShip.Track1.ZStart;
	rCharacter.Ship.Track1.LifeTime = rShip.Track1.LifeTime;
	rCharacter.Ship.Track1.Width = rShip.Track1.Width;
	rCharacter.Ship.Track1.Speed = rShip.Track1.Speed;

	rCharacter.Ship.Track2.ZStart = rShip.Track2.ZStart;
	rCharacter.Ship.Track2.LifeTime = rShip.Track2.LifeTime;
	rCharacter.Ship.Track2.Width = rShip.Track2.Width;
	rCharacter.Ship.Track2.Speed = rShip.Track2.Speed;
}

void Ship_SetLightsOff(ref rCharacter, float fTime, bool bLights, bool bFlares, bool bNow)
{
	SendMessage(rCharacter, "lflll", MSG_SHIP_SETLIGHTSOFF, fTime, bLights, bFlares, bNow);
	rCharacter.Ship.Lights = 0; //fix
}

void Ship_SetLightsAndFlares(ref rCharacter)
{
	int enabled = sti(sea.lights);
	if (CheckAttribute(rCharacter, "Ship.LanternOverride"))
		enabled = sti(rCharacter.Ship.LanternOverride);
	if(enabled == 1)
	{
		rCharacter.Ship.Flares = 1;
		rCharacter.Ship.Lights = 1;
	}
	else
	{
		rCharacter.Ship.Flares = 0;
		rCharacter.Ship.Lights = 0;
	}
}

void Ship_Add2Sea(int iCharacterIndex, bool bFromCoast, string sFantomType, bool isOffline)
{
	ref		rCharacter = GetCharacter(iCharacterIndex);

	DeleteAttribute(rCharacter, "ship.cannons.chance_for_explode"); //to_do у нас не юзается

	aref	arCharacter; makearef(arCharacter, Characters[sti(rCharacter.index)]);
	
	int iShipType = sti(rCharacter.Ship.Type);

	if(iShipType == SHIP_NOTUSED)
	{
		return;
	}

	int iRealShip = sti(RealShips[iShipType].basetype);

	if(!CheckAttribute(&RealShips[iShipType], "name"))
	{
		Trace("Ship_Add2Sea() : SHIP " + iShipType + ", have no name!   NPCid = "+ rCharacter.id);
		if (MOD_BETTATESTMODE == "On") Log_Info("Ship_Add2Sea ERROR : SHIP " + iShipType + ", have no name!   NPCid = "+ rCharacter.id);
		return;
	}
	if (iRealShip >= SHIP_TYPES_QUANTITY)
	{
		Trace("Character.id = " + rCharacter.id + ", have invalid ship type = " + iShipType + ", and try load to sea");
		return;
	}
	// boal -->
	// 22.04.05 сброс всех отношений
    if (!CheckAttribute(rCharacter, "AlwaysEnemy") && !CheckAttribute(rCharacter, "AlwaysFriend")) // у врагов не трем
    {
    	DelCharacterRelation(iCharacterIndex);
    }
    else
    {
		if (CheckAttribute(rCharacter, "AlwaysFriend"))
		{
			SetCharacterRelationBoth(iCharacterIndex, GetMainCharacterIndex(), RELATION_FRIEND);
		}
		if (CheckAttribute(rCharacter, "AlwaysEnemy"))
		{
			SetCharacterRelationBoth(iCharacterIndex, GetMainCharacterIndex(), RELATION_ENEMY);
		}
    }
    DeleteAttribute(rCharacter, "Ship_SetTaskAbordage"); // boal
    DeleteAttribute(rCharacter, "Killer.status"); // boal 09.06.05 SUPER FIX
    DeleteAttribute(rCharacter, "CheckFlagYet"); // флаг распознования врага
    DeleteAttribute(rCharacter, "CheckNationBounty"); // Проверка НЗГ за нацию друга базе
    DeleteAttribute(rCharacter, "ShipCannonChargeType"); // флаг офов, чем пулять постоянно, ставится игроком командами, до след приказа Атака или конца снарядов
    DeleteAttribute(rCharacter, "Tmp.CompanionChargeReload");
    
	if (CheckAttribute(rCharacter, "DontCheckFlag"))
	{
	    rCharacter.CheckFlagYet = true;
	}
    rCharacter.TmpSkillRecall = "0"; //boal 25.05.04 оптимизация расчёта, когда == 0 считаем скилы
    rCharacter.Tmp.SpeedRecall = 0; // оптимизация скорости и маневра
    rCharacter.Tmp.fShipSpeed  = 1; // начальная инициация
	rCharacter.Tmp.fWatchFort  = rand(15); // оптимизация оглядок на форт
	rCharacter.Tmp.fWatchFort.Qty = 15;
    // boal <--
	if (iCharacterIndex >= FANTOM_CHARACTERS)
	{
		SetBaseShipData(rCharacter);
		Ship_SetFantomData(rCharacter);
		Fantom_SetUpgrade(rCharacter, sFantomType);		
        Fantom_SetCannons(rCharacter, sFantomType);
		Fantom_SetBalls(rCharacter, sFantomType);
		Fantom_SetGoods(rCharacter, sFantomType);
		SaveCurrentNpcQuestDateParam(rCharacter, "Add2SeaTime"); //фантомы помнят время входа в море
	}
	WdmFleetSeaRestoreShip(rCharacter);
    AcceptWindCatcherPerk(rCharacter); // применение перка ловец ветра, тут работает, а не где был в к3 boal 02/08/06
	//rCharacter.TmpPerks.Turn = false;

	CharacterUpdateShipFromBaseShip(iCharacterIndex);

	rCharacter.Ship.Ang.y = 0.0;

	Ship_ClearImpulseStrength(rCharacter);
	Ship_SetLightsAndFlares(rCharacter);
	Ship_SetTrackSettings(rCharacter);

	aref baseship;
	ref refBaseShip;
	
	makearef(baseship,rCharacter.ship);
	int nShipType = GetCharacterShipType(rCharacter);
	refBaseShip = GetRealShip(nShipType);
	
	rCharacter.Tmp.BortsReloaded.Event = false;
	rCharacter.Tmp.BortsReloaded.cannonl = false;
	rCharacter.Tmp.BortsReloaded.cannonr = false;
    rCharacter.BOAL_ReadyCharge = "1"; // в начале всегда заряжен ядрами, пусть и палит ими
    
	rCharacter.Features.GeraldSails = true;
	rCharacter.Ship.LastBallCharacter = -1;
	rCharacter.Ship.WindDotShip = 1.0;
	rCharacter.Ship.Speed.z = 0.0;
	rCharacter.Ship.Speed.y = 0.0;
	rCharacter.Ship.Speed.x = 0.0;
	
	//  убрать это, когда будет в ядре работать
	rCharacter.Ship.BoxSize.x = 1.0;  // должно считаться в ядре :( не работает
	rCharacter.Ship.BoxSize.y = 1.0;
	rCharacter.Ship.BoxSize.z = 2.0;
	
	rCharacter.Ship.Strand = false;
	rCharacter.Ship.Stopped = false;
	rCharacter.Ship.POS.Mode = SHIP_SAIL;
	rCharacter.Ship.SeaAI.Init.AbordageDistance = 30.0;
	// boal -->
	ref	rCannon = GetCannonByType(sti(rCharacter.Ship.Cannons.Type));
	float range = 550;
	if (CheckAttribute(rCannon, "FireRange")) range = stf(rCannon.FireRange);
	rCharacter.Ship.SeaAI.Init.AttackDistance = range  / (1.4 + frandSmall(2.0)); // это очень важный параметр, он определяет дистанцию АИ, на которой будет стараться держаться корабль
	rCharacter.Ship.SeaAI.Init.AttackDistance.qtyTryChangeCannon = 0; //счетчик попыток смены боеприпасов при полном боезапаса, для фикса неубегаек
	// boal <--
	rCharacter.Ship.SeaAI.Init.FollowDistance = makefloat(180.0 + rand(120)); // было 300, делаю рандом для разнообразия поведения компаньонов и следования в группе

	rCharacter.Ship.Sounds = "";
	
	if (bFromCoast == false) { rCharacter.Ship.Speed.z = 1.0; }

	// create ship
	Event("eSwitchPerks", "l", iCharacterIndex);											// Perks
	//Event(SHIP_UPDATE_PARAMETERS, "lf", iCharacterIndex, stf(rCharacter.Ship.Speed.z));		// Parameters
	
	//ugeen --> жесть !! у энкаунтеров не снят атрибут Ship.Sink <-- 3 часа трахался из-за этой ошибки :(  <-- из-за неё некорректно работал мод флагов
	if(CheckAttribute(rCharacter,"Ship.Sink")) {trace("ShipSink rCharacter.id = " + rCharacter.id); DeleteAttribute(rCharacter,"Ship.Sink");}
	
	CreateEntity(&Characters[iCharacterIndex], "Ship");
	if (!IsEntity(rCharacter)) return;
	
    Event(SHIP_UPDATE_PARAMETERS, "lf", iCharacterIndex, stf(rCharacter.Ship.Speed.z));		// Parameters      после создания корабля
    		
	aref arChar, arShip;
	makearef(arChar, characters[iCharacterIndex]);
	makearef(arShip, RealShips[iShipType]);

	Ship_CreateStaticSounds(rCharacter);

	//SendMessage(&AISea, "liaa", AI_MESSAGE_ADD_SHIP, &Characters[iCharacterIndex], &Characters[iCharacterIndex], &RealShips[iShipType]);
	SendMessage(&AISea, "liaa", AI_MESSAGE_ADD_SHIP, &Characters[iCharacterIndex], arChar, arShip);

	if(isOffline) ReloadProgressUpdate();
	
	Ship_EnsureListCapacity();
	Ships[iNumShips] = iCharacterIndex;
	iNumShips++;
}

void Ship_RecreateStaticSounds()
{
	for (int i=0; i<iNumShips; i++) { Ship_CreateStaticSounds(&Characters[Ships[i]]); }
}

void Ship_ReleaseStaticSounds(aref sounds)
{
    if (CheckAttribute(sounds, "WaterID") && Sound_IsVoice(sti(sounds.WaterID)))
    {
        ReleaseSound(sti(sounds.WaterID));
        sounds.WaterID = -1;
    }
    if (CheckAttribute(sounds, "SailsID") && Sound_IsVoice(sti(sounds.SailsID)))
    {
        ReleaseSound(sti(sounds.SailsID));
        sounds.SailsID = -1;
    }
    if (CheckAttribute(sounds, "TurnID") && Sound_IsVoice(sti(sounds.TurnID)))
    {
        ReleaseSound(sti(sounds.TurnID));
        sounds.TurnID = -1;
    }
}

void Ship_CreateStaticSounds(ref rCharacter)
{
    if (!CheckAttribute(rCharacter, "Ship.Pos.x")) return; // fix
	if (GetCharacterShipType(rCharacter) == SHIP_NOTUSED) return; // может уже не быть
	
    ref refBaseShip = GetRealShip(GetCharacterShipType(rCharacter));
	// create water sound
	float fX = stf(rCharacter.Ship.Pos.x);
	float fY = stf(rCharacter.Ship.Pos.y);
	float fZ = stf(rCharacter.Ship.Pos.z);
	rCharacter.Ship.Sounds.WaterID.x = 0.0;
	rCharacter.Ship.Sounds.WaterID.y = 0.0;
	rCharacter.Ship.Sounds.WaterID.z = 0.12;
	rCharacter.Ship.Sounds.WaterID = Play3DSoundComplex("ship_water_" + refBaseShip.Soundtype, fX, fY, fZ, true, false);
	if (sti(rCharacter.Ship.Sounds.WaterID) > 0) { Sound_SetVolume(sti(rCharacter.Ship.Sounds.WaterID), 0.0); }
	rCharacter.Ship.Sounds.WaterSpeed = 30.0;

	// create sails sound
	rCharacter.Ship.Sounds.SailsID.x = 0.0;
	rCharacter.Ship.Sounds.SailsID.y = 0.5;
	rCharacter.Ship.Sounds.SailsID.z = 0.0;
	rCharacter.Ship.Sounds.SailsID = Play3DSoundComplex("sails_up_" + refBaseShip.Soundtype, fX, fY, fZ, true, false);
	if (sti(rCharacter.Ship.Sounds.SailsID) > 0) { Sound_SetVolume(sti(rCharacter.Ship.Sounds.SailsID), 0.0); }
	rCharacter.Ship.Sounds.SailsMove = 0.0;

	// create turn sound
	rCharacter.Ship.Sounds.TurnID.x = 0.0;
	rCharacter.Ship.Sounds.TurnID.y = 0.0;
	rCharacter.Ship.Sounds.TurnID.z = 0.0;
	rCharacter.Ship.Sounds.TurnID = Play3DSoundComplex("ship_turn_" + refBaseShip.Soundtype, fX, fY, fZ, true, false);
	if (sti(rCharacter.Ship.Sounds.TurnID) > 0) { Sound_SetVolume(sti(rCharacter.Ship.Sounds.TurnID), 0.0); }
	rCharacter.Ship.Sounds.TurnSpeed = 0.05;
}

void Ship_PlaySound3DComplex(ref rCharacter, string sSoundID, float fVolume, float fX, float fY, float fZ)
{
	//return;
	float x = stf(rCharacter.Ship.Pos.x);
	float y = stf(rCharacter.Ship.Pos.y);
	float z = stf(rCharacter.Ship.Pos.z);

	float aY = stf(rCharacter.Ship.Ang.y);

    if (!CheckAttribute(rCharacter, "Ship.BoxSize.x")) return; // fix габаритов
     
	float x1 = fX * stf(rCharacter.Ship.BoxSize.x) / 2.0;
	float z1 = fZ * stf(rCharacter.Ship.BoxSize.z) / 2.0;
	RotateAroundY(&x1, &z1, cos(aY), sin(aY));

	InitSound();
	int iSoundID = Sound_CacheSailingDetail(sSoundID, x + x1, y + fY * stf(rCharacter.Ship.BoxSize.y) / 2.0, z + z1);
	// Assign the local gain before starting; the storm alias is otherwise louder for the initial attack.
	if (Sound_IsVoice(iSoundID))
	{
		Sound_SetVolume(iSoundID, fVolume);
		Sound_ResumeTrack(iSoundID, 60);
	}
}

void Ship_PlaySound3D(ref rCharacter, string sSoundID, float fVolume)
{
	float x = stf(rCharacter.Ship.Pos.x);
	float y = stf(rCharacter.Ship.Pos.y);
	float z = stf(rCharacter.Ship.Pos.z);

	int iSoundID = Play3DSound(sSoundID, x, y, z);
	if (iSoundID > 0) { Sound_SetVolume(iSoundID, fVolume); }
}

void Ship_OnBortReloaded()
{
	aref aCharacter = GetEventData();
	string sBort = GetEventData();

	// The pending fallback is only a reload guard; native readiness ends it.
	DeleteAttribute(aCharacter, "Tmp.CompanionChargeReload");

	if (!bSeaLoaded || bAbordageStarted) { return; }  // fix
	if (sti(aCharacter.index) != nMainCharacterIndex) { return; } // fix
	if (sBort != "cannonl" && sBort != "cannonr") { return; }
	// Silence repetitive "Готов к залпу" voiceover during instant reload / phonk mode
	if (CheckAttribute(aCharacter, "DebugCheats.InstantCannonReload") && sti(aCharacter.DebugCheats.InstantCannonReload) != 0) return;
	if (SeaPhonk_IsActive()) return;

	if (!sti(aCharacter.Tmp.BortsReloaded.Event))
	{
		aCharacter.Tmp.BortsReloaded.Event = true;
		iBortReloadGeneration++;
		PostEvent("Ship_BortReloadEvent", 300, "al", aCharacter, iBortReloadGeneration);
	}
	if (sBort == "cannonl") { aCharacter.Tmp.BortsReloaded.cannonl = true; }
	if (sBort == "cannonr") { aCharacter.Tmp.BortsReloaded.cannonr = true; }
}

void Ship_BortReloadEvent()
{
	aref aCharacter = GetEventData();
	int generation = GetEventData();
	if (generation != iBortReloadGeneration) return;
	if (!bSeaLoaded || bAbordageStarted || sti(aCharacter.index) != nMainCharacterIndex)
	{
		Ship_ClearBortsReloadedEvent(aCharacter);
		return;
	}
	if (!sti(aCharacter.Tmp.BortsReloaded.Event)) return;
	// Keep one pending bit per side and wait for the actual utterance to end.
	// The similarly named bortreloaded_all alias is an anchor sound, not speech.
	if (iBortReloadSoundID != -1 && SendMessage(Sound, "ll", MSG_SOUND_IS_PLAYING, iBortReloadSoundID))
	{
		PostEvent("Ship_BortReloadEvent", 100, "al", aCharacter, generation);
		return;
	}
	if (sti(aCharacter.Tmp.BortsReloaded.cannonl))
	{
		aCharacter.Tmp.BortsReloaded.cannonl = false;
		iBortReloadSoundID = PlaySound("BortReload_cannonl");
	}
	else
	{
		if (sti(aCharacter.Tmp.BortsReloaded.cannonr))
		{
			aCharacter.Tmp.BortsReloaded.cannonr = false;
			iBortReloadSoundID = PlaySound("BortReload_cannonr");
		}
		else
		{
			Ship_ClearBortsReloadedEvent(aCharacter);
			return;
		}
	}
	PostEvent("Ship_BortReloadEvent", 100, "al", aCharacter, generation);
}

void Ship_ClearBortsReloadedEvent(aref aCharacter)
{
	if (CheckAttribute(aCharacter, "index"))
	{
		if (sti(aCharacter.index) == nMainCharacterIndex) iBortReloadGeneration++;
	}
	aCharacter.Tmp.BortsReloaded.Event = false;
	aCharacter.Tmp.BortsReloaded.cannonl = false; 
	aCharacter.Tmp.BortsReloaded.cannonr = false; 
}

void Ship_ChangeChargeEvent() // нигде не используется???
{
	string	sBallName;
	
	ref rCharacter = GetCharacter(GetEventData());

	SendMessage(&AISea, "la", AI_MESSAGE_CANNON_RELOAD, rCharacter);
	sBallName = GetEventData();
	rCharacter.Ship.Cannons.Charge = sBallName;
	Cannon_RecalculateParameters(sti(rCharacter.index));

	//fix if (bSeaLoaded) { Ship_PlaySound3D(rCharacter, "reloadstart_" + sBallName, 1.0); }

	Ship_ClearBortsReloadedEvent(rCharacter);
}

void Ship_ChangeCharge(ref rCharacter, int iNewChargeType)
{
	bool phonkAmmo = SeaPhonk_HasUnlimitedAmmo(rCharacter);
    if (!phonkAmmo && CheckAttribute(rCharacter, "Ship.GreatRecipeAirburstOnly")) iNewChargeType = GOOD_AIRBURST;
	SendMessage(&AISea, "la", AI_MESSAGE_CANNON_RELOAD, rCharacter); // must be first line in this function
	if (phonkAmmo) Sea.Phonk.Weapon = 0;
	DeleteAttribute(rCharacter, "Tmp.CompanionChargeReload");

	ref rGood = GetGoodByType(iNewChargeType);
	rCharacter.Ship.Cannons.Charge = rGood.name;
	rCharacter.Ship.Cannons.Charge.Type = iNewChargeType;

	Cannon_RecalculateParameters(sti(rCharacter.index));
	rCharacter.BOAL_ReadyCharge = "1"; // чтоб пока не стрельнул не выпендривал (нужно для приказа компаньону)

	Ship_ClearBortsReloadedEvent(rCharacter);
}

void Ship_OnCreate()
{
	ref rCharacter = GetCharacter(GetEventData());
	
	rCharacter.Ship.Speed.z = 0.0;
	rCharacter.Ship.Speed.y = 0.0;
	rCharacter.Ship.Speed.x = 0.0;
}

// A monotonically increasing epoch survives saves with the main character.
int Ship_SurrenderEpoch()
{
	if (!CheckAttribute(pchar, "SurrenderEpoch")) pchar.SurrenderEpoch = 1;
	return sti(pchar.SurrenderEpoch);
}

void Ship_MarkSurrender(ref character)
{
	pchar.SurrenderEpoch = Ship_SurrenderEpoch() + 1;
	character.SurrenderHitEpoch = sti(pchar.SurrenderEpoch);
	DeleteAttribute(character, "SurrenderHits");
	DeleteAttribute(character, "SurrenderBetrayalEpoch");
}

bool Ship_SurrenderHit(ref character, int attacker, int launchEpoch)
{
	// Only the player's own fire breaks a surrender. AI companions never target a
	// surrendered (neutral) hull, so their hits on it are stray grape/airburst/bomb
	// splash aimed at a neighbouring enemy; counting them turned the ship hostile
	// again and cost the player morale and reputation for something they did not do.
	if (attacker != GetMainCharacterIndex()) return false;
	if (attacker < 0 || attacker >= TOTAL_CHARACTERS || !IsCompanion(GetCharacter(attacker))) return false;
	if (LAi_IsDead(character) || LAi_IsImmortal(character) || SeaPhonk_ProtectsShip(character) || CheckAttribute(character, "Coastal_Captain") ||
		CheckAttribute(character, "ShipEnemyDisable") || CheckAttribute(character, "DontRansackCaptain") ||
		CheckAttribute(character, "relation.UseOtherCharacter")) return false;
	if (!CheckAttribute(character, "Surrendered") || !CheckAttribute(character, "SurrenderHitEpoch"))
	{
		return attacker == GetMainCharacterIndex() && CheckAttribute(character, "SurrenderBetrayalEpoch") &&
			launchEpoch >= sti(character.SurrenderBetrayalEpoch);
	}
	if (launchEpoch < sti(character.SurrenderHitEpoch)) return false;
	bool seaSurrender = CheckAttribute(character, "SeaSurrender");
	if (!seaSurrender && CheckAttribute(character, "ShipTaskLock")) return false;
	int hits = 0;
	if (CheckAttribute(character, "SurrenderHits")) hits = sti(character.SurrenderHits);
	character.SurrenderHits = hits + 1;
	if (sti(character.SurrenderHits) < 2) return false;
	character.SurrenderBetrayalEpoch = sti(character.SurrenderHitEpoch);
	if (seaSurrender)
	{
		DeleteAttribute(character, "SeaSurrender");
		DeleteAttribute(character, "ShipTaskLock");
	}
	DeleteAttribute(character, "Surrendered");
	DeleteAttribute(character, "SurrenderHits");
	DeleteAttribute(character, "SurrenderHitEpoch");
	DeleteAttribute(character, "AlwaysFriend");
	character.NoSurrender = true;
	if (!seaSurrender)
	{
		for (int slot = 0; slot < COMPANION_MAX; slot++)
		{
			int companion = GetCompanionIndex(pchar, slot);
			if (companion >= 0) SetCharacterRelationBoth(companion, sti(character.index), RELATION_ENEMY);
		}
		UpdateRelations();
	}
	Ship_SetTaskAttack(PRIMARY_TASK, sti(character.index), nMainCharacterIndex);
	Ship_SetTaskAttack(SECONDARY_TASK, sti(character.index), nMainCharacterIndex);
	Ship_SetSailState(sti(character.index), 1.0);
	Ship_FlagRefresh(character);
	PostEvent("BI_CallUpdateShip", 1, "l", sti(character.index));
	Log_SetStringToLog("Вероломство! Сдавшийся корабль снова вступил в бой!");
	pchar.ship.crew.morale = makeint(stf(pchar.ship.crew.morale) - 15);
	if (sti(pchar.ship.crew.morale) < MORALE_MIN) pchar.ship.crew.morale = MORALE_MIN;
	ChangeCharacterReputation(pchar, -5.0);
	return attacker == GetMainCharacterIndex();
}

void Ship_SurrenderBetrayalSunk(ref victim)
{
	if (DebugAI_ProtectRelations()) return;
	int victimIndex = sti(victim.index);
	int player = GetMainCharacterIndex();
	bool changed = false;
	for (int i = 0; i < iNumShips; i++)
	{
		int index = Ships[i];
		if (index < 0 || index >= TOTAL_CHARACTERS || index == victimIndex || index == player) continue;
		ref ally = GetCharacter(index);
		if (LAi_IsDead(ally) || LAi_IsImmortal(ally) || IsCompanion(ally) || SeaPhonk_ProtectsShip(ally)) continue;
		if (CheckAttribute(ally, "Coastal_Captain") || CheckAttribute(ally, "ShipEnemyDisable") ||
			CheckAttribute(ally, "AlwaysFriend") || CheckAttribute(ally, "DontRansackCaptain") ||
			CheckAttribute(ally, "relation.UseOtherCharacter")) continue;
		if (CheckAttribute(ally, "ShipTaskLock") && !CheckAttribute(ally, "SeaSurrender")) continue;
		if (GetRelation(victimIndex, index) != RELATION_FRIEND || GetRelation(player, index) == RELATION_FRIEND ||
			WdmMilitaryEffectiveRelation(player, index) == RELATION_FRIEND) continue;
		if (!CheckAttribute(ally, "NoSurrender"))
		{
			ally.NoSurrender = true;
			ally.SurrenderBetrayalNoSurrender = true;
		}
		if (CheckAttribute(ally, "SeaSurrender"))
		{
			DeleteAttribute(ally, "SeaSurrender");
			DeleteAttribute(ally, "Surrendered");
			DeleteAttribute(ally, "SurrenderHits");
			DeleteAttribute(ally, "SurrenderHitEpoch");
			DeleteAttribute(ally, "ShipTaskLock");
			Ship_FlagRefresh(ally);
			PostEvent("BI_CallUpdateShip", 1, "l", index);
		}
		SetCharacterRelationBoth(index, player, RELATION_ENEMY);
		Ship_SetTaskAttack(PRIMARY_TASK, index, player);
		Ship_SetTaskAttack(SECONDARY_TASK, index, player);
		Ship_SetSailState(index, 1.0);
		changed = true;
	}
	if (changed) UpdateRelations();
}

// Keep sea surrender separate from the released-captain white-flag marker.
bool Ship_CheckSeaSurrender(ref rCharacter)
{
	if (IsCompanion(rCharacter)) return false;
	if (CheckAttribute(rCharacter, "Surrendered") && !CheckAttribute(rCharacter, "SurrenderHitEpoch")) Ship_MarkSurrender(rCharacter);
	if (!CheckAttribute(rCharacter, "SeaSurrender"))
	{
		if (CheckAttribute(rCharacter, "Surrendered") || CheckAttribute(rCharacter, "NoSurrender")) return false;
		if (CheckAttribute(rCharacter, "DontRansackCaptain") || CheckAttribute(rCharacter, "ShipTaskLock")) return false;
		if (CheckAttribute(rCharacter, "AlwaysFriend") || CheckAttribute(rCharacter, "ShipEnemyDisable")) return false;
		if (CheckAttribute(rCharacter, "SinkTenPercent") || CheckAttribute(rCharacter, "relation.UseOtherCharacter")) return false;
		if (!Character_IsAbordageEnable(rCharacter)) return false;
		int nativeRelation = RELATION_NEUTRAL;
		SendMessage(&AISea, "laae", AI_MESSAGE_GET_RELATION, &rCharacter, &Characters[nMainCharacterIndex], &nativeRelation);
		if (nativeRelation != RELATION_ENEMY) return false;
		if (GetCharacterShipClass(rCharacter) <= 1) return false;
		if (GetHullPercent(rCharacter) >= 25.0 && GetCrewQuantity(rCharacter) >= makeint(GetMinCrewQuantity(rCharacter) * 1.25)) return false;
		// Deck zero evaluates at sea without inheriting a previous fort boarding.
		if (!CheckForSurrender(GetMainCharacter(), rCharacter, 0)) return false;
		// Native relations read this as the captor commander index.
		rCharacter.SeaSurrender = nMainCharacterIndex;
		rCharacter.Surrendered = true;
		Ship_MarkSurrender(rCharacter);
		rCharacter.ShipTaskLock = true;
		Ship_FlagRefresh(rCharacter);
        PostEvent("BI_CallUpdateShip", 1, "l", sti(rCharacter.index));
		PostEvent(SHIP_CHECK_RELOAD_ENABLE, 1);
		Log_SetStringToLog("Корабль '" + rCharacter.Ship.Name + "' выбросил белый флаг и лёг в дрейф!");
	}
	// A secondary attack/runaway task takes precedence over primary drift.
	Ship_SetTaskDrift(PRIMARY_TASK, sti(rCharacter.index));
	Ship_SetTaskDrift(SECONDARY_TASK, sti(rCharacter.index));
	Ship_SetSailState(sti(rCharacter.index), 0.0);
	// The native per-ship overlay leaves the fleet relation matrix unchanged.
	return true;
}

// Native cannon models publish one damage entry per gun, without the legacy
// fcannon/cannonf alias ambiguity. At least one intact bort must be reloadable.
int Ship_GetCompanionAmmoMinimum(ref rCharacter)
{
	if (!CheckAttribute(rCharacter, "Ship.Cannons.Borts")) return 0;
	aref borts, bort, damages;
	makearef(borts, rCharacter.Ship.Cannons.Borts);
	int minimum = 0;
	for (int i = 0; i < GetAttributesNum(borts); i++)
	{
		bort = GetAttributeN(borts, i);
		if (!CheckAttribute(bort, "damages")) continue;
		makearef(damages, bort.damages);
		int intact = 0;
		for (int j = 0; j < GetAttributesNum(damages); j++)
		{
			if (stf(GetAttributeValue(GetAttributeN(damages, j))) < 1.0) intact++;
		}
		if (intact > 0 && (minimum == 0 || intact < minimum)) minimum = intact;
	}
	return minimum;
}

bool Ship_CompanionKeepCharge(ref rCharacter)
{
	// Cargo is consumed at load time, not at fire time. Keep a fallback reload
	// until native readiness or broadside fire, even with zero spare rounds.
	if (CheckAttribute(rCharacter, "Tmp.CompanionChargeReload"))
	{
		if (sti(rCharacter.Tmp.CompanionChargeReload) == sti(rCharacter.Ship.Cannons.Charge.Type) &&
			CheckAttribute(rCharacter, "BOAL_ReadyCharge") && rCharacter.BOAL_ReadyCharge == "1") return true;
		DeleteAttribute(rCharacter, "Tmp.CompanionChargeReload");
	}
	aref borts, bort, damages;
	makearef(borts, rCharacter.Ship.Cannons.Borts);
	for (int i = 0; i < GetAttributesNum(borts); i++)
	{
		bort = GetAttributeN(borts, i);
		if (!CheckAttribute(bort, "damages") || !CheckAttribute(bort, "ChargeRatio")) continue;
		if (stf(bort.ChargeRatio) <= 0.8) continue;
		makearef(damages, bort.damages);
		for (int j = 0; j < GetAttributesNum(damages); j++)
		{
			if (stf(GetAttributeValue(GetAttributeN(damages, j))) < 1.0) return true;
		}
	}
	return false;
}

int Ship_SelectCompanionCharge(ref rCharacter, float distance)
{
	int current = sti(rCharacter.Ship.Cannons.Charge.Type);
	int minimum = Ship_GetCompanionAmmoMinimum(rCharacter);
	if (minimum <= 0 || sti(rCharacter.Ship.Cannons.Type) == CANNON_TYPE_NONECANNON) return current;
	if (Ship_CompanionKeepCharge(rCharacter)) return current;
	// No ammunition substitution can supply missing powder.
	if (GetCargoGoods(rCharacter, GOOD_POWDER) < minimum) return current;
	bool balls = GetCargoGoods(rCharacter, GOOD_BALLS) >= minimum;
	bool bombs = GetCargoGoods(rCharacter, GOOD_BOMBS) >= minimum;
	bool knippels = GetCargoGoods(rCharacter, GOOD_KNIPPELS) >= minimum;
	bool grapes = GetCargoGoods(rCharacter, GOOD_GRAPES) >= minimum;
	int selected = current;
	if (CheckAttribute(rCharacter, "ShipCannonChargeType"))
	{
		selected = sti(rCharacter.ShipCannonChargeType);
		if (GetCargoGoods(rCharacter, selected) < minimum)
		{
			DeleteAttribute(rCharacter, "ShipCannonChargeType");
			selected = current;
		}
	}
	if (!CheckAttribute(rCharacter, "ShipCannonChargeType"))
	{
		if (GetCargoGoods(rCharacter, current) < minimum ||
			(CheckAttribute(rCharacter, "BOAL_ReadyCharge") && rCharacter.BOAL_ReadyCharge == "0"))
		{
			selected = Ship_FindOtherBallType(rCharacter, distance, balls, bombs, grapes, knippels);
			// Tactical range preferences must not strand the ship with dry guns.
			if (selected < 0)
			{
				if (bombs) selected = GOOD_BOMBS;
				else if (balls) selected = GOOD_BALLS;
				else if (knippels) selected = GOOD_KNIPPELS;
				else if (grapes) selected = GOOD_GRAPES;
			}
		}
		else
		{
			ref cannon = GetCannonByType(sti(rCharacter.Ship.Cannons.Type));
			float range = 550.0;
			if (CheckAttribute(cannon, "FireRange")) range = stf(cannon.FireRange);
			if (distance > range * 0.9 && balls) selected = GOOD_BALLS;
			if (distance > range && GetCargoGoods(rCharacter, GOOD_DARTS) >= minimum) selected = GOOD_DARTS;
		}
	}
	if (selected >= 0)
	{
		if (selected != current)
		{
			Ship_ChangeCharge(rCharacter, selected);
			rCharacter.Tmp.CompanionChargeReload = selected;
		}
		rCharacter.BOAL_ReadyCharge = "1";
	}
	return selected;
}

void Ship_CheckSituation()
{
	ref		rShip;
	aref	rSituation;
	
	aref	rCharacter = GetEventData();
	aref	rShipObject = GetEventData();
	
	if (sti(rCharacter.index) == nMainCharacterIndex) { return; }
	if (LAi_IsDead(rCharacter) || sti(rCharacter.ship.type) == SHIP_NOTUSED) { return; }  // super fix boal
	if (Ship_CheckSeaSurrender(rCharacter)) return;
	
	//Log_Testinfo("Ship_CheckSituation " + rCharacter.id);
	
	if (!CheckAttribute(rCharacter, "SeaAI.Task"))
	{
		trace("Character " + rCharacter.id  + " without task");
		rCharacter.SeaAI.Task = AITASK_NONE;
	}

	rShip = GetRealShip(sti(rCharacter.Ship.Type));
	makearef(rSituation, rCharacter.SeaAI.Update.Situation);

	float	fMinEnemyDistance = stf(rSituation.MinEnemyDistance);
	float	fDistance;
	// boal fix AI fMinEnemyDistance - не сбрасывается :( 23.05.05
	if (sti(rCharacter.Ship.LastBallCharacter) != -1 && LAi_IsDead(GetCharacter(sti(rCharacter.Ship.LastBallCharacter))))
	{
        rCharacter.Ship.LastBallCharacter = -1;
	}
	if (CheckAttribute(rCharacter, "SeaAI.Task.Target"))
	{
		if (rCharacter.SeaAI.Task.Target != "" && LAi_IsDead(GetCharacter(sti(rCharacter.SeaAI.Task.Target))))
	    {
	        rCharacter.SeaAI.Task.Target = "";
	    }
	    /*if (rCharacter.SeaAI.Task == AITASK_ABORDAGE && rCharacter.SeaAI.Task.Target == "")
	    {
	        Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), nMainCharacterIndex);  // это фикс зависшего абордажа
	    } */
    }
	// <--
	// boal проверка на абордаж не главного героя 27.01.2004 -->
    ///////////////////////////////////////////////////////////////////////////////////////////////////////////
    // check ships for abordage
    if (Ship_AutoAbordage(rCharacter, fMinEnemyDistance)) { return; }
    ///////////////////////////////////////////////////////////////////////////////////////////////////////////////
    
	// Warship 08.07.09 Запрет спуска парусов
	if(CheckAttribute(rCharacter, "CanDropSails") && !sti(rCharacter.CanDropSails)) //  && Ship_GetSailState(rCharacter) < 1.0 // Так работает через раз
	{
		Ship_SetSailState(sti(rCharacter.index), 1.0);
	}
	
	if (CheckAttribute(rCharacter, "Ship.GreatRecipeAirburstOnly")) rCharacter.ShipCannonChargeType = GOOD_AIRBURST;
	bool bIsCompanion = IsCompanion(rCharacter);
	int iNewBallType = sti(rCharacter.Ship.Cannons.Charge.Type);
	int iShipCannonsNum = GetCannonsNum(rCharacter);
	bool fleetOwnsCharge = !bIsCompanion && CheckAttribute(rCharacter, "Tmp.FleetChargeOwner");
	if (bIsCompanion)
	{
		iNewBallType = Ship_SelectCompanionCharge(rCharacter, fMinEnemyDistance);
	}
	else if (fleetOwnsCharge)
	{
		// WdmFleetSeaCheckSituation chose this ship's charge on the previous pass
		// and will choose again below. Two pickers disagreeing reloaded every gun
		// each tick, so traffic warships never fired in mid/long range bands.
		DeleteAttribute(rCharacter, "Tmp.FleetChargeOwner");
	}
	else
	{
		// check for enought quantity of balls 
		int iCurrentBallType = sti(rCharacter.Ship.Cannons.Charge.Type);
		bool bBalls, bKnippels, bBombs, bGrapes;
		bBalls = true; bKnippels = true; bBombs = true; bGrapes = true;
		// boal -->
		if (CheckAttribute(rCharacter, "ShipCannonChargeType")) // офам приказ, чем палить всё время
		{
		    if (GetCargoGoods(rCharacter, sti(rCharacter.ShipCannonChargeType))    < iShipCannonsNum)
		    {
		        DeleteAttribute(rCharacter, "ShipCannonChargeType"); // следующий проход решит на что менять заряд
		    }
		}
		else
		{
	        if (GetCargoGoods(rCharacter,GOOD_BALLS)    < iShipCannonsNum) { bBalls    = false; }
			if (GetCargoGoods(rCharacter,GOOD_BOMBS)    < iShipCannonsNum) { bBombs    = false; }
			if (GetCargoGoods(rCharacter,GOOD_KNIPPELS) < iShipCannonsNum) { bKnippels = false; }
			if (GetCargoGoods(rCharacter,GOOD_GRAPES)   < iShipCannonsNum) { bGrapes   = false; }

			iNewBallType = iCurrentBallType;
			if( !CheckAttribute(rCharacter,"BOAL_ReadyCharge"))
		    {
		        rCharacter.BOAL_ReadyCharge = "1";
		    }
		    if (rCharacter.BOAL_ReadyCharge == "0")
		    {
		        iNewBallType = Ship_FindOtherBallType(rCharacter, fMinEnemyDistance, bBalls, bBombs, bGrapes, bKnippels);
		        rCharacter.BOAL_ReadyCharge = "1";
		    	if (iNewBallType >= 0 && iNewBallType != iCurrentBallType)
			    {
			   	   Ship_ChangeCharge(rCharacter, iNewBallType);
			    }
		    }
		    else
		    {
		        ref rCannon = GetCannonByType(sti(rCharacter.Ship.Cannons.Type));
			    float range = 550.0;
			    if(CheckAttribute(rCannon, "FireRange")) range = stf(rCannon.FireRange);
			    if ((fMinEnemyDistance > (range*0.9)) &&
                    (bBalls || GetCargoGoods(rCharacter, GOOD_DARTS) >= iShipCannonsNum)) // из зоны ушли
		        {
		           if (bBalls) iNewBallType = GOOD_BALLS;
		           if (fMinEnemyDistance > range && GetCargoGoods(rCharacter, GOOD_DARTS) >= iShipCannonsNum)
		               iNewBallType = GOOD_DARTS;
		           if (iNewBallType != iCurrentBallType)
		           {
		               Ship_ChangeCharge(rCharacter, iNewBallType);
		           }
		        }
                else if (iCurrentBallType == GOOD_DARTS && fMinEnemyDistance <= range*0.9)
                {
                    iNewBallType = Ship_FindOtherBallType(rCharacter, fMinEnemyDistance, bBalls, bBombs, bGrapes, bKnippels);
                    if (iNewBallType >= 0 && iNewBallType != iCurrentBallType) Ship_ChangeCharge(rCharacter, iNewBallType);
                }
		    }
	    }
	}
	
	// check some tasks
	if (CheckAttribute(rCharacter, "SeaAI.Task") && CheckAttribute(rCharacter, "SeaAI.Task.Target"))
	{
		switch (sti(rCharacter.SeaAI.Task))
		{
			// boal potc -->
			case AITASK_BRANDER:
				if (sti(rCharacter.index) != GetMainCharacterIndex() && sti(rCharacter.SeaAI.Task.Target) == GetMainCharacterIndex() &&
					CheckAttribute(pchar, "DebugInvisibleAI") && sti(pchar.DebugInvisibleAI)) break;
				ref rCharacter2Brander = GetCharacter(sti(rCharacter.SeaAI.Task.Target));
				ref rBaseShip = GetRealShip(sti(rCharacter.Ship.Type));
				float fBranderDistance = 45.0 + (7.0 - stf(rBaseShip.Class)) * 15.0; // просьба масс
				fDistance = Ship_GetDistance2D(rCharacter, rCharacter2Brander); // boal 21.01.2004
				if (fBranderDistance > fDistance)
				{
					// fire ship
					Ship_SetExplosion(rCharacter, rShipObject); //boal 27.09.05
					Log_Info("" + XI_ConvertString(rBaseShip.BaseName) + " '" + rCharacter.Ship.Name + "' " + GetShipSexWord(rBaseShip.BaseName, "взорвал", "взорвала") + " крюйт камеру.");
					return;
				}
				//Trace("test1 rCharacter2Brander = " + rCharacter2Brander.index);
			break;
			case AITASK_ATTACK:
				//to_del log
				//Log_SetStringToLog("Дистанция: " + Ship_GetDistance2D(rCharacter, &characters[sti(rCharacter.SeaAI.Task.Target)]) + "   Атаки: " + rCharacter.Ship.SeaAI.Init.AttackDistance);
				//-->> если есть цель для Атаки, то оптимизируем оптимальное расстояние для стрельбы	
				//только при полном боекомплекте на первом такте ожидания
				if (CheckAttribute(rCharacter, "Sea_AI.cannon.charge.lasttime") && sti(rCharacter.Sea_AI.cannon.charge.lasttime) == 1) 
				{
					if (sti(rCharacter.Ship.SeaAI.Init.AttackDistance.qtyTryChangeCannon) == 2 || sti(rCharacter.Ship.SeaAI.Init.AttackDistance.qtyTryChangeCannon) == 5)
					{
						rCharacter.Ship.SeaAI.Init.AttackDistance = 50; //отрезаем неубегаек
						Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.SeaAI.Task.Target));
					}
					else
					{
						float fAttackDist = Ship_GetDistance2D(rCharacter, &characters[sti(rCharacter.SeaAI.Task.Target)]);
						if (fAttackDist < 500)
						{
							rCharacter.Ship.SeaAI.Init.AttackDistance = fAttackDist;
							Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.SeaAI.Task.Target));
						}	
					}
				}
			break;
            // абордаж сам отработает
		}
	}
	// boal AI компа -->
    if (!bIsCompanion) //fix 171204 boal Не нужно наших с толку сбивать
    {
        string sGroupID = Ship_GetGroupID(rCharacter);
		if (CheckAttribute(rCharacter, "trafficFleetID"))
		{
			// This picker reloads too; it must not undo the fleet picker either.
			if (fleetOwnsCharge) iNewBallType = sti(rCharacter.Ship.Cannons.Charge.Type);
			else iNewBallType = Ship_SelectCompanionCharge(rCharacter, fMinEnemyDistance);
		}
		if (WdmFleetSeaCheckSituation(rCharacter)) return;
        
		if (CheckAttribute(rCharacter, "SeaAI.Task.Target"))
		{
	        if (iNewBallType < 0 || iShipCannonsNum < (sti(rShip.CannonsQuantity) / 10))
			{
				// maybe we can abordage???
				Ship_SetTaskRunaway(SECONDARY_TASK,sti(rCharacter.index), sti(rCharacter.SeaAI.Task.Target));
				return;
			}
		}
		if (GetNationRelation2MainCharacter(sti(rCharacter.nation)) == RELATION_ENEMY) // враг Гл героя
	    {
			// 08.10.23 Rosarak. fix на случай, если есть проблема от неудалённого SinkTenPercent или другой пакости
			if(rCharacter.relation.(nMainCharacterIndex) != RELATION_ENEMY && !CheckAttribute(rCharacter, "AlwaysFriend") && rCharacter.id != "MQPirate")
			SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
            
			if (CheckAttribute(rCharacter, "AlwaysFriend"))
	        {
	            SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_FRIEND);
	        }
	        else
	        {
				//--> eddy. анализим форт. проверяем наличие форта, враждебность и залоченный таск
				if (CheckAttribute(rCharacter, "WatchFort") && bIsFortAtIsland && GetRelation(sti(rCharacter.index), iFortCommander) == RELATION_ENEMY && !CheckAttribute(rCharacter, "ShipTaskLock"))
				{
					if (sti(rCharacter.Tmp.fWatchFort) >= sti(rCharacter.Tmp.fWatchFort.Qty))
					{					
						rCharacter.Tmp.fWatchFort = 0; //сброс счетчика оптимизации
						//проверяем расстояние до форта и наличие флага 'следить за фортом'
						if (GetDistance2D(stf(rCharacter.Ship.Pos.x), stf(rCharacter.Ship.Pos.z), fFort_x, fFort_z) < 1000)
						{
							Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), iFortCommander);
							rCharacter.Tmp.fWatchFort.Qty = 200; //не лочим таск, но увеличиваем паузу срабатывания
							//Log_SetStringToLog("Я ("+rCharacter.id+") ухожу от форта."); 
						}
					}
					else
					{
						rCharacter.Tmp.fWatchFort = sti(rCharacter.Tmp.fWatchFort) + 1;
					}
				}
				//<-- анализим форт
				if (!CheckAttribute(rCharacter, "SinkTenPercent")) // это не ЧЖ и не идущие на абордаж пираты
	            {
					int   SailsPercent    = sti(rCharacter.Ship.SP);
			        float HPPercent       = GetHullPercent(rCharacter);
			        int   CrewQuantity    = sti(rCharacter.Ship.Crew.Quantity);
			        int   MinCrewQuantity = GetMinCrewQuantity(rCharacter);
					int   iCharactersNum1, iCharactersNum2;

					if (GetRelation(sti(rCharacter.index), GetMainCharacterIndex()) != RELATION_ENEMY)
					{
						SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
				        Group_SetTaskAttack(sGroupID, PLAYER_GROUP);
				        UpdateRelations();
				        DoQuestCheckDelay("NationUpdate", 0.9);
			        }
                    if (sti(rCharacter.Ship.LastBallCharacter) != -1 && !CheckAttribute(rCharacter, "Ship_SetTaskAbordage") && !CheckAttribute(rCharacter, "ShipTaskLock")) // нет приказа на абордаж
                    {
						if (!CheckAttribute(rCharacter, "SeaAI.Task") || sti(rCharacter.SeaAI.Task) == AITASK_NONE)
				        {
							//кэп без таска, такое маловероятно. но тем не менее...
							if (CheckAttribute(rCharacter, "AnalizeShips"))
							{									
								//проверим, стоит ли атаковать
								if (stf(rCharacter.ship.hp) < (stf(characters[sti(rCharacter.Ship.LastBallCharacter)].ship.hp) / 2))
								{
									Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
								}
								else
								{
									Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
								}							
							}
							else
							{	//кэп без атрибута проверки кораблей - всегда в атаке
								Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
							}									        
						}
				        else
				        {
							if ((SailsPercent > 50) && (HPPercent > 30) && sti(rCharacter.SeaAI.Task) != AITASK_RUNAWAY) // не убегает уже
					        {
								//корабль в хорошем состоянии, таск не ранэвей. здесь тоже проверим при наличии атрибута анализа кораблей
								if (CheckAttribute(rCharacter, "AnalizeShips"))
								{									
									// Warship fix Должно быть здесь
										iCharactersNum1 =  Group_GetLiveCharactersNum(rCharacter.SeaAI.Group.Name);
										iCharactersNum2 =  Group_GetLiveCharactersNum(characters[sti(rCharacter.Ship.LastBallCharacter)].SeaAI.Group.Name);	
									
									if(stf(rCharacter.ship.hp) < (stf(characters[sti(rCharacter.Ship.LastBallCharacter)].ship.hp) / 2))
									{
										if ((iCharactersNum1 / iCharactersNum2) >= 2.2) 
										{
											Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
										}
										else
										{
											Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
										}
									}
									else
									{	//если есть шанс победить, то проверяем ещё и количественное соотношение групп. не лезть на крупные эскадры
										if((iCharactersNum2 / iCharactersNum1) >= 2.0 && sti(RealShips[sti(rCharacter.ship.type)].Class) > sti(RealShips[sti(characters[sti(rCharacter.Ship.LastBallCharacter)].ship.type)].Class))
										{
											Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
										}
										else
										{
											Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
										}
									}
								}
								else
								{	//кэп без атрибута проверки кораблей - всегда в атаке
									Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
								}
					        }  
					        else
					        {
						        // смертники!!!
						        if (HPPercent < 15)
						        {
						            if (rand(20) == 1)// очень часто плохо - убивает все вокруг
						            {
						                Ship_SetTaskBrander(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
						            }
						        }
						        else
						        {
						        	if ((HPPercent < 30) || (CrewQuantity <= (2*MinCrewQuantity)))// убрано, по тестам Дира || SailsPercent < 35)
							        {
							            Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
							        }
									else
									{	//eddy. здесь смотрим Runaway. проверяем атрибут анализа шипов и анализим, стоит ли атаковать
										if (CheckAttribute(rCharacter, "AnalizeShips") && stf(rCharacter.ship.hp) > (stf(characters[sti(rCharacter.Ship.LastBallCharacter)].ship.hp) / 2))
										{
											//может только что ушёл от форта? 
											if (sti(rCharacter.Tmp.fWatchFort.Qty) == 200)
											{
												//тогда Runaway меняем за один такт до проверки форта
												if (sti(rCharacter.Tmp.fWatchFort) >= 199)
												{
													if (sti(rCharacter.Ship.LastBallCharacter) == iFortCommander)
													{	//только не на форткоммандера, комикадзе не делаем
														Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
													}
													else
													{
														Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
													}
												}
											}
											else
											{	//форт тут ни при чём
												if (sti(rCharacter.Ship.LastBallCharacter) == iFortCommander)
												{	//только не на форткоммандера, комикадзе не делаем
													Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
												}
												else
												{
													iCharactersNum1 =  Group_GetLiveCharactersNum(rCharacter.SeaAI.Group.Name);
													iCharactersNum2 =  Group_GetLiveCharactersNum(characters[sti(rCharacter.Ship.LastBallCharacter)].SeaAI.Group.Name);	
													if ((iCharactersNum2 / iCharactersNum1) >= 2.0 && sti(RealShips[sti(rCharacter.ship.type)].Class) > sti(RealShips[sti(characters[sti(rCharacter.Ship.LastBallCharacter)].ship.type)].Class))
													{
														Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
													}
													else
													{
														Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rCharacter.Ship.LastBallCharacter));
													}
												}
											}		
										}
									}
						        }
					        }
				        }
			        }
			        else
			        {   
						// если плывет мимо и нет rCharacter.Ship.LastBallCharacter (никто по нему не стрелял)
                        if (!CheckAttribute(rCharacter, "ShipTaskLock"))
						{
				            if (!CheckAttribute(rCharacter, "SeaAI.Task.Target") || sti(rCharacter.SeaAI.Task.Target) == -1)
					        {
								if (CheckAttribute(rCharacter, "SeaAI.Task") && sti(rCharacter.SeaAI.Task) != AITASK_RUNAWAY)
								{
									//праздношатающийся кэп, проверяем атрибут анализа шипов. если атрибут есть и противник крут - валим.
									if (CheckAttribute(rCharacter, "AnalizeShips") && stf(rCharacter.ship.hp) < (stf(pchar.ship.hp) / 2))
							        {									
										iCharactersNum1 =  Group_GetLiveCharactersNum(rCharacter.SeaAI.Group.Name);
										iCharactersNum2 =  Group_GetLiveCharactersNum(characters[GetMainCharacterIndex()].SeaAI.Group.Name);	
										if ((iCharactersNum1 / iCharactersNum2) >= 2.2) 
										{
											Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex()));
										}
										else
										{
											Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
										}		
									}
									else
									{	//если есть шанс победить - атакуем
										Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
										{
											Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
										}
										else
										{
											Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
										}
									}
								}
								else
								{	//eddy. а то ранэвей у нас как залоченный таск
						        	if (CheckAttribute(rCharacter, "AnalizeShips") && (HPPercent > 60) && (SailsPercent > 70) && stf(rCharacter.ship.hp) > (stf(pchar.ship.hp) / 2))
							        {
							            Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
							        }
								}
					        }
				        }
			        }
		        }
		        else
		        {	// --> в целях экономии ресурсов АИ квест жемчужников суем сюда на обработку
					if (CheckAttribute(rCharacter, "PearlTartane") && sti(rCharacter.PearlTartane))
					{
						if (Ship_GetDistance2D(GetMainCharacter(), rCharacter) < 16)
						{
							PlaySound("Important_item");
							int SmallPearlQty = rand(250) + 100;
							int BigPearlQty = rand(150) + 50;
							TakeNItems(pchar, "jewelry12", SmallPearlQty);
							TakeNItems(pchar, "jewelry11", BigPearlQty);
							Log_SetStringToLog("Ловцы жемчуга на тартане " + rCharacter.ship.name + " отдали вам " + SmallPearlQty + " малых и " + BigPearlQty + " больших жемчужин.");
							rCharacter.PearlTartane = false; //уже ограбили
							pchar.questTemp.Sharp.PearlAreal.SmallPearlQty = sti(pchar.questTemp.Sharp.PearlAreal.SmallPearlQty) + SmallPearlQty;
							pchar.questTemp.Sharp.PearlAreal.BigPearlQty = sti(pchar.questTemp.Sharp.PearlAreal.BigPearlQty) + BigPearlQty;
							pchar.questTemp.Sharp = "SeaPearl_success"; //флаг успешное нападение
						}
					}
					// <-- в целях экономии ресурсов АИ квест жемчужников суем сюда на обработку
					else
					{
						if (!CheckAttribute(rCharacter, "PearlTartane"))
						{
							Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
						}
					}
		        }
	        }
	    }
	    else
	    {
	        int prevMainRel = GetRelation(GetMainCharacterIndex(), sti(rCharacter.index));
	        // далее насильственное установление враждебности для определённых НПС
	        // boal 030804 узнал на днях, что можно это всё делать оин раз и оно ПОМНИТ!!!  но тогда нужно ИД проверять, тк перекрываем выше
	        if (CheckAttribute(rCharacter, "AlwaysEnemy"))
	        {
	            SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
	            Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), GetMainCharacterIndex());
	        }
	        else
	        {
                if (CheckAttribute(rCharacter, "AlwaysFriend"))
		        {
		            SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_FRIEND);
		        }
		        else
		        {
					// фикс отношений
			        if (sti(rCharacter.nation) != PIRATE || bBettaTestMode)//boal 030804 нужно чтоб при тесте флаг с пиратами мирил
			        {
	                    if (GetRelation(sti(rCharacter.index), GetMainCharacterIndex()) != RELATION_ENEMY)
	                    {
	                        SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), GetNationRelation2MainCharacter(sti(rCharacter.nation)));
	                    }
						// проверка на ложный флаг -->
						if (!CheckAttribute(rCharacter, "CheckFlagYet"))
						{
	                        if (!CheckAttribute(rCharacter, "CheckFlagDate") || GetNpcQuestPastDayParam(rCharacter, "CheckFlagDate") > 1)
	                        {
								if (Ship_GetDistance2D(GetMainCharacter(), rCharacter) < MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER)
							    {
							        rCharacter.CheckFlagYet = true; // все, проверил
							        Ship_CheckFlagEnemy(rCharacter);
							        SaveCurrentNpcQuestDateParam(rCharacter, "CheckFlagDate");
							    }
						    }
						}
						// проверка на ложный флаг <--
						// --> eddy. квест мэра. АИ разыскиваемого пирата
						if (rCharacter.id == "MQPirate")
						{
							//попытка обстрела до разговора, если ГГ слаб
							if (Ship_GetDistance2D(GetMainCharacter(), rCharacter) < 150 && !CheckAttribute(pchar, "GenQuest.DestroyPirate.WasFirstDeside"))
							{
								pchar.GenQuest.DestroyPirate.WasFirstDeside = true; //кэп принял решение об атаке сразу
								bool fight, shipHealth, shipClass, shipCrew, bFort;
								fight = false;
								bFort = false;
								shipHealth = false;
								shipClass = false;
								shipCrew = false;
								aref arReloadLoc, arFort;
								makearef(arReloadLoc, Islands[FindIsland(pchar.location)].reload);
								string  sLabel;
								int iQty = GetAttributesNum(arReloadLoc);
								//Log_TestInfo("Sea.MaxSeaHeight " + Sea.MaxSeaHeight);
								if (bIsFortAtIsland) //т.к. пират, то форт враждебен всегда, не проверяем
								{
									if (GetDistance2D(stf(rCharacter.Ship.Pos.x), stf(rCharacter.Ship.Pos.z), fFort_x, fFort_z) < 1000)
									{
										bFort = true; //форт рядом!!
									}
								}
								//смотрим состояние парусов и корпуса (0..1)
								if ((GetCurrentShipHP(pchar) / GetCharacterShipHP(pchar)) < 0.5 || (sti(pchar.ship.sp) / GetCharacterShipSP(pchar) < 0.4))
								{
									shipHealth = true;
								}
								//смотрим класс корабля
								if ((sti(RealShips[sti(rCharacter.ship.type)].Class) - sti(RealShips[sti(pchar.ship.type)].Class)) <= 1)
								{
									shipClass = true;
								}
								//смотрим кол-во команды на судне, мораль и опыт солдат
								if ((GetCrewQuantity(pchar) / GetMaxCrewQuantity(pchar)) < 0.4 || GetCrewExp(pchar, "Soldiers") < 20 || GetCharacterCrewMorale(pchar) < 20)
								{
									if ((GetCrewQuantity(pchar) / GetCrewQuantity(rCharacter)) < 1.34) shipCrew = true;
								}
								//анализим наши шансы с учетом компаньонов ГГ
								iQty = GetCompanionQuantity(pchar);
								if (iQty == 1)
								{
									if (shipHealth || shipClass || shipCrew) fight = true;
								}
								if (iQty == 2)
								{
									if (shipClass && shipCrew || shipHealth) fight = true;
								}
								if (iQty == 3)
								{
									if (shipClass && shipCrew && shipHealth) fight = true;
								}
								if (fight && !bFort) //есть причина напасть, но не рядом с фортом
								{
	                                if (sti(rCharacter.nation) != PIRATE)
									{
										rCharacter.nation = PIRATE;
										Ship_NationAgressivePatent(rCharacter);
										Ship_FlagRefresh(characterFromId("MQPirate")); //флаг на лету
									}
									Ship_SetTaskAbordage(SECONDARY_TASK, sti(rCharacter.index), nMainCharacterIndex);
								}
								pchar.GenQuest.DestroyPirate.shipState = shipCrew + shipClass + shipHealth; //в диалоге нужно чтобы не считать дважды
								pchar.GenQuest.DestroyPirate.fortPlace = bFort; //в зоне ли форта, для диалога на палубе
								Log_QuestInfo("Оценка команды (нет-да/0-1): " + shipCrew);
								Log_QuestInfo("Оценка корабля (нет-да/0-1): " + shipClass);
								Log_QuestInfo("Оценка состояния корабля (нет-да/0-1): " + shipHealth);
								Log_QuestInfo("В зоне попадания форта (нет-да/0-1): " + bFort);
							}
							//попытка абордажа, если ГГ подошёл на близкое расстояние. это для хитрых геймеров :)
							if (Ship_GetDistance2D(GetMainCharacter(), rCharacter) < 30 && CheckAttribute(pchar, "GenQuest.DestroyPirate.WasFirstDeside") && !CheckAttribute(pchar, "GenQuest.DestroyPirate.FastAbordage"))
							{
								pchar.GenQuest.DestroyPirate.FastAbordage = true; //проверили абордаж
								if ((GetCrewQuantity(pchar) / GetCrewQuantity(rCharacter)) < 1.6) //один критерий, остальные не важны
								{
	                                if (sti(rCharacter.nation) != PIRATE)
									{
										rCharacter.nation = PIRATE;
										Ship_NationAgressivePatent(rCharacter);
										Ship_FlagRefresh(characterFromId("MQPirate")); //флаг на лету
									}
									Ship_SetTaskAbordage(SECONDARY_TASK, sti(rCharacter.index), nMainCharacterIndex);
								}
								else
								{
									Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), nMainCharacterIndex); //сваливаем
								}
							}
						}
						// <-- eddy. квест мэра
			        }
			        else
			        {
			            if (CheckAttribute(rCharacter, "IslandShips"))
			            {
			                if (GetRelation(sti(rCharacter.index), GetMainCharacterIndex()) != RELATION_ENEMY)
			                    SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), GetNationRelation2MainCharacter(sti(rCharacter.nation)));
			            }
			            else
			            {
			                SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);//на море пираты нападают всегда
			            }
			        }
		        }
	        }
	        // fix на нападение при условии, что нация дружеская, а с НПС мы всё равно враждуем <--

	        if (GetRelation(GetMainCharacterIndex(), sti(rCharacter.index)) == RELATION_ENEMY)
	        {
	            if (prevMainRel != RELATION_ENEMY || !CheckAttribute(rCharacter, "SeaAI.Task") || sti(rCharacter.SeaAI.Task) != AITASK_ATTACK)
	                Group_SetTaskAttack(sGroupID, PLAYER_GROUP);
	            if (prevMainRel != RELATION_ENEMY)
	                UpdateRelations();
	        }
	        //UpdateRelations();  // to_do это тонкое место, это тормоз, но рефрешить нужно
	    }
	    // AI компа <--
    }
    /*else // наши компаньоны
    {
        // boal fix 23.05.05
    	if (rMyCharacter.SystemInfo.NoneOfEnimy == true)
    	{
            fMinEnemyDistance = 1000.0;
    	}
        rCharacter.SystemInfo.GlobalMinEnemyDistance    = fMinEnemyDistance;  
    } */
    // boal фикс выхода на карту
}

// проверка флага НПС у ГГ, мож он пират?
void Ship_CheckFlagEnemy(ref rCharacter)
{
	DeleteAttribute(rCharacter, "CrimeKnowsHero");
	ref     mChar = GetMainCharacter();
	int     iCompan, iClass;
	float   fSneak;
	int     i, cn;
	ref     chref;
	bool    bViewFlag = false;
	int     iNationToChange = sti(mChar.nation);  // было

	if (sti(rCharacter.nation) == PIRATE) return;
    iCompan = GetCompanionQuantity(mChar);
    iClass  = 7;
	// поиск мин.  те старшего класса
	for (i=0; i<COMPANION_MAX; i++)
	{
		cn = GetCompanionIndex(GetMainCharacter(), i);
		if (cn>=0)
		{
			chref = GetCharacter(cn);
            if (GetCharacterShipClass(chref) < iClass) iClass = GetCharacterShipClass(chref);
		}
	}
    if (GetNationRelation(GetBaseHeroNation(), sti(rCharacter.nation)) == RELATION_ENEMY && GetDaysContinueNationLicence(sti(rCharacter.nation)) == -1) // проверка грамот
    {
        // to_do ch.CheckLicence    = true; // Проверять наличие торговой лицензии при распознании,нужно фортам и сторожевикам
		iNationToChange = GetBaseHeroNation();
        bViewFlag       = true;
    }
    if (!bViewFlag)
    {
        if (ChangeCharacterHunterScore(mChar, NationShortName(sti(rCharacter.nation)) + "hunter", 0) > (8 + rand( (iClass-1)*(6-iCompan) ) ))
        {
            bViewFlag       = true;
            iNationToChange = PIRATE;
        }
    }
    if (bViewFlag)
    {  // смотрим флаг у ГГ и узнаем в нём...

		fSneak  = stf(mChar.TmpSkill.Sneak); // 0.01..1.0
		int rep = sti(abs(REPUTATION_NEUTRAL - sti(mChar.reputation)) * 0.75);
		if ((rand(100) + rand(20) + rand(rep)) > (fSneak * 10 * iClass * (6-iCompan)))
		{
			/*mChar.nation = iNationToChange;  // to_do ролик флага сделать
			Ship_FlagRefresh(PChar); //флаг на лету
	        SetNationToOfficers(iNationToChange);
	        SetNationRelation2MainCharacter(sti(rCharacter.nation), RELATION_ENEMY);
	        */
			Log_Info("Сойти за друга не удалось - "+ NationNamePeople(sti(rCharacter.nation)) + " распознали в нас врага.");
			rCharacter.CrimeKnowsHero = true;
			SetCharacterRelationBoth(sti(rCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
			DoQuestCheckDelay(NationShortName(iNationToChange) + "_flag_rise", 0.1); // применение нац отношений флага
			if (sti(pchar.questTemp.stels.sea) != GetDataDay())
			{
				AddCharacterExpToSkill(mChar, SKILL_SNEAK, 50);
				pchar.questTemp.stels.sea = GetDataDay();
			}
		}
		else
		{ // не узнал
			if (sti(pchar.questTemp.stels.sea) != GetDataDay())
			{
				AddCharacterExpToSkill(mChar, SKILL_SNEAK, (iCompan * 200 / iClass));
		    ChangeCrewExp(mChar, "Sailors", 0.5);
				pchar.questTemp.stels.sea = GetDataDay();
			}
		}
	}
}

void Ship_ActivateFirePlace()
{
	aref	arShipObject = GetEventData();
	aref	arCharacter = GetEventData();
	int		iFirePlaceIndex = GetEventData();
	string	sSoundName = GetEventData();
	float	fFireTime = GetEventData();
	int		iBallCharacterIndex = GetEventData();

	//aref	arPos; makearef(arPos, arCharacter.Ship.Pos);
	//Log_TestInfo("iFirePlaceIndex " + iFirePlaceIndex);
	if (!bAbordageStarted) // fix
	{
		SendMessage(arShipObject, "llsssfl", MSG_SHIP_ACTIVATE_FIRE_PLACE, iFirePlaceIndex, "ship_smoke", "ship_fire", sSoundName, fFireTime, iBallCharacterIndex);
	}
}

void Ship_BranderDetonate()
{
	ref		rCharacter = GetCharacter(GetEventData());

	ref		rBranderBaseShip = GetRealShip(sti(rCharacter.Ship.Type));
 	float	fBranderDistance = 1.9 * (45.0 + (7.0 - stf(rBranderBaseShip.Class)) * 15.0); //fix
	//float	fMaxDamage = 1000.0 + (7.0 - stf(rBranderBaseShip.Class)) * 700.0;  //fix
	float   fMaxDamage = 1000.0 + MakeFloat(GetCargoGoods(rCharacter, GOOD_POWDER)) * 4;

	aref	arShipObjects[64];
	int		iBranderNumShips = 1;
	
	if(CheckAttribute(rCharacter,"Situation") && rCharacter.situation == "Explosion" ) // ситуация со взрывом
	{
		fMaxDamage = 1000.0 + MakeFloat(GetCargoGoods(rCharacter, GOOD_POWDER)) * 3;
		if(GetCargoGoods(rCharacter, GOOD_POWDER) < 300) { fMaxDamage += 400.0; }	
		ref mc = GetMainCharacter();
		int iDiffClass = sti(RealShips[sti(mc.Ship.Type)].Class) - sti(RealShips[sti(rCharacter.Ship.Type)].Class);
		if(iDiffClass > 0) fMaxDamage += iDiffClass * 500.0;
	}	
	if (!FindEntity(&arShipObjects[0], "ship")) { return; }// can't be
	while (FindEntityNext(&arShipObjects[iBranderNumShips])) { iBranderNumShips++; }
	
	// enumerate ship and do damage
	for (int i=0; i<iBranderNumShips; i++)
	{
		int iCharacterIndex = -1;
		SendMessage(arShipObjects[i], "le", MSG_SHIP_GET_CHARACTER_INDEX, &iCharacterIndex);
		if (iCharacterIndex == sti(rCharacter.index)) { continue; }
		ref rOtherCharacter = GetCharacter(iCharacterIndex);
		ref	rOtherBaseShip = GetRealShip(sti(rOtherCharacter.Ship.Type));
		float fDistance = Ship_GetDistance2D(rCharacter, rOtherCharacter);
		if (fDistance > fBranderDistance) { continue; }
		float fDamageMultiply = Bring2Range(1.0, 0.0, 10.0, fBranderDistance, fDistance);
		Ship_ApplyHullHitpoints(rOtherCharacter, fMaxDamage * fDamageMultiply, KILL_BY_SPY, sti(rCharacter.index));
		// fire random fire places
		//int iNumFirePlaces = 0;
		//SendMessage(&arShipObjects[i], "le", MSG_SHIP_GET_NUM_FIRE_PLACES, &iNumFirePlaces);

		// add move impulse to ship
		float x = stf(rOtherCharacter.Ship.Pos.x) - stf(rCharacter.Ship.Pos.x);
		float z = stf(rOtherCharacter.Ship.Pos.z) - stf(rCharacter.Ship.Pos.z);
		float fLen = stf(rOtherBaseShip.Class) * fDamageMultiply * (1.0 / sqrt(x * x + z * z));
		SendMessage(&arShipObjects[i], "llffffff", MSG_SHIP_ADD_MOVE_IMPULSE, false, x * fLen, 0.0, z * fLen, 0.0, 0.0, 0.0);
	}
	// A critical hit can sink the ship and also queue this powder detonation
	// (Ship_SetExplosion, 800 ms later). ShipDeadWithPresentation marks the hull
	// with Ship.Sink; a second ShipDead overwrote the real killer with KILL_BY_SPY/-1
	// and repeated the death log, SHIP_DEAD, crime records and game over.
	Ship_Detonate(rCharacter, true, !CheckAttribute(rCharacter, "Ship.Sink"));
}

float Ship_GetDistance2D(ref rCharacter1, ref rCharacter2)
{
	if (CheckAttribute(rCharacter1, "Ship.Pos.x") && CheckAttribute(rCharacter2, "Ship.Pos.x")) // fix boal
	{
		return GetDistance2D(stf(rCharacter1.Ship.Pos.x), stf(rCharacter1.Ship.Pos.z), stf(rCharacter2.Ship.Pos.x), stf(rCharacter2.Ship.Pos.z));
	}   
	else
	{
		return 1000.0;
	}
}

int Ship_FindOtherBallType(ref rCharacter, float fMinEnemyDistance, bool bBalls, bool bBombs, bool bGrapes, bool bKnippels)
{
	int iCannonType = sti(rCharacter.Ship.Cannons.Type);
	if(iCannonType == CANNON_TYPE_NONECANNON) return -1;
	ref	rCannon = GetCannonByType(iCannonType);
	float range = 550.0;
	if(CheckAttribute(rCannon, "FireRange")) range = stf(rCannon.FireRange);
	int dartMinimum = Ship_GetCompanionAmmoMinimum(rCharacter);
	if (dartMinimum < 1) dartMinimum = 1;
	bool darts = GetCargoGoods(rCharacter, GOOD_DARTS) >= dartMinimum;
	if (darts && fMinEnemyDistance > range) return GOOD_DARTS;
	if (checkAttribute(rCharacter, "SeaAI.task.target") && rCharacter.SeaAI.task.target != "") //fix
	{
		int enemy = sti(rCharacter.SeaAI.task.target);
		ref rBaseShip = GetRealShip(GetCharacterShipType(rCharacter));

		int iType = -1;
		float fRangeModifier = 1.0;

		if ( bBalls) //(fMinEnemyDistance <= range) && //если дистанция больше, то тем более на ядра
		{
			iType = GOOD_BALLS;
		}

		if ( (fMinEnemyDistance <= (range * 0.6)) && bKnippels) 
		{
			if (sti(characters[enemy].ship.sp) > 30 && ShipSailState(enemy) >= 0.5)  // супер баг акелловцев  ShipSailState - 0 нет паруса 1 боевой 2 - полный
			{
				iType = GOOD_KNIPPELS;
			}
			fRangeModifier = 0.8;
		}

		if ( (fMinEnemyDistance <= (range * 0.5)) && bBombs)
		{
			iType = GOOD_BOMBS;
			fRangeModifier = 0.6;
		}

		if ((fMinEnemyDistance <= (range * 0.2)) && bGrapes)
		{
			if (sti(characters[enemy].ship.crew.quantity) > sti(rBaseShip.MinCrew) && GetHullPercent(characters[enemy]) < 50)	// проаерка на прочность корпуса, чтоб по целому кораблю картечью не лупил ZhilyaevDm
			{
				iType = GOOD_GRAPES;  
			}
			fRangeModifier = 0.3;
		}

		rCharacter.Ship.SeaAI.Init.AttackDistance = range * fRangeModifier / (1.4 + frandSmall(3.0));

		return iType;
	}
	
	if (bBalls) return GOOD_BALLS;
	if (bBombs) return GOOD_BOMBS;
	if (bKnippels) return GOOD_KNIPPELS;
	if (bGrapes) return GOOD_GRAPES;
	if (darts) return GOOD_DARTS;
	
	return -1;
}

// event: indicate that ball is not enough for fire for main character
void Ship_NotEnoughBalls()
{
	bNotEnoughBalls = GetEventData();
	if (Cannon_HasUnlimitedAmmo(pchar))
	{
		bNotEnoughBalls = false;
		return;
	}
	// boal -->
	if (!bNotEnoughBalls)
	{
	    if (GetCargoGoods(pchar, GOOD_POWDER) < 1)
	    {
	        bNotEnoughBalls = true;
	    }
	}
	// boal <--

}

int Ship_GetCurrentBallsNum()
{
	aref aCharacter = GetEventData();
	// Native batteries count model-mounted guns, which can differ from ship metadata.
	if (Cannon_HasUnlimitedAmmo(aCharacter)) return 2147483647;
	return GetCargoGoods(aCharacter,sti(aCharacter.Ship.Cannons.Charge.Type));
}

float Ship_FireIgnitionChance(int attackerIndex, int ballType, bool critical)
{
	// Callers roll once; hot shot adds its independent chance to a critical.
	bool heated = ballType == GOOD_BALLS && CheckAttribute(AIBalls, "CurrentBallHeated") && sti(AIBalls.CurrentBallHeated);
	// Combine the existing critical with hot-shot admission in one roll/fire site.
	if (heated)
	{
		if (critical) return 0.60;
		return 0.20;
	}
	if (!critical)
	{
		if (ballType == GOOD_BOMBS) return 0.005;
		return 0.0;
	}
	return 0.50;
}

void Ship_SailDamage()
{
	float x, y, z;
	int iCharacterIndex = GetEventData();
	x = GetEventData();
	y = GetEventData();
	z = GetEventData();
	int iBallOwner = GetEventData();

	string sSound = "ball2sail"; // any charge without its own sound (darts)
	int	iBallType = sti(AIBalls.CurrentBallType);
	switch (iBallType)
	{
		case GOOD_BALLS:	sSound = "ball2sail";	break;
		case GOOD_GRAPES:	sSound = "grapes2sail";	break;
		case GOOD_KNIPPELS:	sSound = "knippel2sail";	break;
		case GOOD_BOMBS:	sSound = "ball2sail"; break;
		case GOOD_AIRBURST: sSound = "ball2sail"; break;
	}

	Play3DSound(sSound, x, y, z);
	if (rand(100) < 15) { Play3DSound("fly_ball_misc", x, y, z); }
	if (iCharacterIndex >= 0 && (iBallType == GOOD_BOMBS || (iBallType == GOOD_BALLS && CheckAttribute(AIBalls, "CurrentBallHeated") && sti(AIBalls.CurrentBallHeated))))
	{
		ref burningShip = GetCharacter(iCharacterIndex);
		float chance = Ship_FireIgnitionChance(iBallOwner, iBallType, false);
		if (!LAi_IsImmortal(burningShip) && !LAi_IsDead(burningShip) && frnd() < chance)
			SendMessage(burningShip, "lffffll", MSG_SHIP_FIRE_IGNITE, x, y, z, 0.58, iBallOwner, 1);
	}
}

float Ship_ContactMaterialFraction(ref target, float hullBefore, float rawDamage, int owner)
{
    if (SeaPhonk_ProtectsShip(target)) return 0.0;
    return 1.0;
}

float Ship_Ship2IslandCollision()
{
	float	fPower, fSlide, x, y, z;
	int		iOurCharacterIndex, iEnemyCharacterIndex, iTouchPoint;

	iOurCharacterIndex = GetEventData();
	iEnemyCharacterIndex = GetEventData();
	fPower = abs(GetEventData());
	fSlide = abs(GetEventData());
	iTouchPoint = GetEventData();
	x = GetEventData();
	y = GetEventData();
	z = GetEventData();

	ref rOurCharacter = GetCharacter(iOurCharacterIndex);

    if (!CheckAttribute(rOurCharacter, "AlwaysSandbankManeuver"))  //boal
    {
		float fHP = (1.0 - fSlide) * fPower * 3.0;
		float hullBefore = Ship_GetHP(rOurCharacter);
		Ship_ApplyCollisionHitpoints(rOurCharacter, fHP, KILL_BY_ISLAND, -1);

		if (fPower > 1.0) { Play3DSound("coll_ship2rock", x, y, z); }
		return Ship_ContactMaterialFraction(rOurCharacter, hullBefore, fHP, -1);
	}
	return 0.0;
}

float Ship_GetAttackHP(int iCharacterIndex, float fDistance)
{
	float fAttackHP = 0.0;
	if (bSeaActive)
	{
		SendMessage(&AISea, "lafe", AI_MESSAGE_SHIP_GET_ATTACK_HP, &Characters[iCharacterIndex], fDistance, &fAttackHP);
	}
	return fAttackHP;
}

float Ship_GetHP(ref rCharacter) 
{ 
	return stf(rCharacter.Ship.HP); 
}

float Ship_Ship2ShipCollision()
{
	int		iOurCharacterIndex, iEnemyCharacterIndex, iTouchPoint;
	float	fPower, fSlide, x, y, z;
	
	iOurCharacterIndex = GetEventData();   // кого
	iEnemyCharacterIndex = GetEventData();  // кто
	fPower = abs(GetEventData());
	fSlide = abs(GetEventData());
	iTouchPoint = GetEventData();
	x = GetEventData();
	y = GetEventData();
	z = GetEventData();
	
	ref rOurCharacter = GetCharacter(iOurCharacterIndex);

	float fHP = (1.0 - fSlide) * fPower * 10.0;
	float hullBefore = Ship_GetHP(rOurCharacter);
	// TOUCH emits this only for damaging-speed contacts; act before ShipDead.
	if (iEnemyCharacterIndex == GetMainCharacterIndex() && !IsCompanion(rOurCharacter) &&
		!bSeaReloadStarted && fHP > 0.0 && !LAi_IsDead(rOurCharacter) && !LAi_IsImmortal(rOurCharacter) &&
		!SeaPhonk_ProtectsShip(rOurCharacter) && CheckAttribute(rOurCharacter, "Ship.HP") &&
		!CheckAttribute(rOurCharacter, "Coastal_Captain") && !CheckAttribute(rOurCharacter, "ShipEnemyDisable") &&
		!CheckAttribute(rOurCharacter, "AlwaysFriend"))
	{
		float ramDamage = SeaPhonk_CollisionDamage(rOurCharacter, fHP * Ship_HullDamageMultiplier(rOurCharacter, iEnemyCharacterIndex));
		if (ramDamage > 0.0)
		{
			ref ramCommander = CrimeSea_GetGroupCommander(rOurCharacter);
			bool needsHostility = GetRelation(sti(rOurCharacter.index), GetMainCharacterIndex()) != RELATION_ENEMY ||
				GetRelation(sti(ramCommander.index), GetMainCharacterIndex()) != RELATION_ENEMY;
			int ramGroup = -1;
			if (CheckAttribute(rOurCharacter, "SeaAI.Group.Name")) ramGroup = Group_FindGroup(rOurCharacter.SeaAI.Group.Name);
			if (ramGroup >= 0)
			{
				int groupSize = Group_GetCharactersNumR(&AIGroups[ramGroup]);
				for (int slot = 0; slot < groupSize; slot++)
				{
					int member = Group_GetCharacterIndexR(&AIGroups[ramGroup], slot);
					if (member < 0) break;
					if (GetRelation(member, GetMainCharacterIndex()) != RELATION_ENEMY) { needsHostility = true; break; }
				}
			}
			bool incidentCandidate = false;
			if (!needsHostility)
				incidentCandidate = !CrimeSea_IsLawfulPrize(rOurCharacter) && !CheckAttribute(rOurCharacter, "Situation");
			if (needsHostility || incidentCandidate)
			{
				// The current nation is the usual incident owner; retain the canonical
				// cross-nation lookup when the ship has changed flags or is untracked.
				int ramNation = sti(rOurCharacter.nation);
				bool ramTracked = false;
				if (ramNation >= 0 && ramNation < MAX_NATIONS && ramNation != PIRATE)
					ramTracked = CheckAttribute(pchar, "Crime.Sea." + NationShortName(ramNation) + ".Targets.t" + rOurCharacter.index);
				if (!ramTracked) ramTracked = CrimeSea_IsTrackedShip(rOurCharacter);
				if (!DebugAI_ProtectRelations() && (needsHostility || !ramTracked))
				{
					bool participationWarning = false;
					if (GetNationRelation2MainCharacter(ramNation) != RELATION_ENEMY)
						participationWarning = WdmMilitaryParticipationHit(rOurCharacter, Crime_HasPlayerIntent(rOurCharacter));
					if (!participationWarning)
					{
						if (!ramTracked) CrimeSea_PreparePlayerBallHit(rOurCharacter);
						if (needsHostility && rOurCharacter.id != "MQPirate")
						{
							SetCharacterRelationBoth(sti(rOurCharacter.index), GetMainCharacterIndex(), RELATION_ENEMY);
							SetCharacterRelationBoth(sti(ramCommander.index), GetMainCharacterIndex(), RELATION_ENEMY);
							if (ramGroup >= 0) Group_SetEnemyToCharacter(rOurCharacter.SeaAI.Group.Name, GetMainCharacterIndex());
							UpdateRelations();
						}
					}
				}
			}
		}
	}
	//Trace("Ship->Ship touch: idx = " + iOurCharacterIndex + ", fpower = " + fPower + ", fHP = " + fHP + ", fSlide = " + fSlide);
	Ship_ApplyCollisionHitpoints(rOurCharacter, fHP, KILL_BY_TOUCH, iEnemyCharacterIndex);
	if (fPower>1.0) { Play3DSound("coll_ship2ship", x, y, z); }
	// Return the accepted fraction to TOUCH before it publishes physical cuts.
	// Other ships retain their ordinary material response and all death guards.
	return Ship_ContactMaterialFraction(rOurCharacter, hullBefore, fHP, iEnemyCharacterIndex);
}

float Ship_AmmoCrewLoss(ref rCharacter, float percent)
{
    float crew = stf(rCharacter.Ship.Crew.Quantity);
    if (crew <= 0.0 || percent <= 0.0) return 0.0;
    if (percent > 100.0) percent = 100.0;
    return crew * percent / 100.0;
}

void Ship_ApplyCrewHitpoints(ref rOurCharacter, float fCrewHP)
{         // че-то распук метод "неподецки" - переделал 29.07.06 boal
	if (LAi_IsImmortal(rOurCharacter)) 
	{ 
		return; 
	}

	ref rBaseShip = GetRealShip(GetCharacterShipType(rOurCharacter));
	float fMultiply = 1.0 - (0.75 * stf(rOurCharacter.TmpSkill.Defence)); // было 0.05 - что полная хрень, тк скил 0..1

	if(CheckOfficersPerk(rOurCharacter, "Doctor2"))
	{
		fMultiply = fMultiply * 0.8;
	}
	else
	{
		if(CheckOfficersPerk(rOurCharacter, "Doctor1"))
		{
			fMultiply = fMultiply * 0.9;
		}
	}
	float fDamage = fCrewHP * fMultiply; 

	float fNewCrewQuantity = stf(rOurCharacter.Ship.Crew.Quantity) - fDamage;
	float f5Percent = stf(rBaseShip.MinCrew) * 0.25; // boal fix неубиваемые 25% команды- было 0.05;
	// boal  check skill -->
	if (fNewCrewQuantity >= f5Percent && IsCompanion(rOurCharacter))
	{
       AddCharacterExpToSkill(rOurCharacter, "Defence", makefloat(fCrewHP / 2 + 0.5));
       ChangeCrewExp(rOurCharacter, "Soldiers",  (fCrewHP / stf(rBaseShip.OptCrew))); // to_do может быть много
    }
    // boal <--
	
	if (fNewCrewQuantity < f5Percent) { fNewCrewQuantity = f5Percent; }
	if (fNewCrewQuantity < 0.0) { fNewCrewQuantity = 0.0; }
	
	if (sti(rOurCharacter.index) == GetMainCharacterIndex() && stf(rBaseShip.MinCrew) > fNewCrewQuantity && stf(rBaseShip.MinCrew) <= stf(rOurCharacter.Ship.Crew.Quantity))
    {  // переход на мин команду
        PlaySound("CrewDamage");
    }
	// boal fix утопленников   -->
	if (stf(rOurCharacter.Ship.Crew.Quantity) > fNewCrewQuantity)
	{   // на случай косяков со знаком fCrewHP
		if (sti(rOurCharacter.index) == GetMainCharacterIndex() || IsCompanion(rOurCharacter))
		{
			Statistic_AddValue(GetMainCharacter(), "Sailors_dead", stf(rOurCharacter.Ship.Crew.Quantity) - fNewCrewQuantity);
		}
		rOurCharacter.Ship.Crew.Quantity = fNewCrewQuantity;
	}
	if (stf(rOurCharacter.Ship.Crew.Quantity) < 0.0) { rOurCharacter.Ship.Crew.Quantity = 0.0; }
	// boal fix утопленников   <--
}

void Ship_ApplyHullHitpoints(ref rOurCharacter, float fHP, int iKillStatus, int iKillerCharacterIndex)
{
	Ship_ApplyHullHitpointsInternal(rOurCharacter, fHP, iKillStatus, iKillerCharacterIndex, false, false, false, false);
}

void Ship_ApplyProjectileHullHitpoints(ref target, float damage, int owner, bool betrayal)
{
	Ship_ApplyHullHitpointsInternal(target, damage, KILL_BY_BALL, owner, false, false, betrayal, true);
}

void Ship_ApplyCollisionHitpoints(ref rOurCharacter, float fHP, int iKillStatus, int iKillerCharacterIndex)
{
	Ship_ApplyHullHitpointsInternal(rOurCharacter, fHP, iKillStatus, iKillerCharacterIndex, true, false, false, false);
}

void Ship_ApplyStructuralHullFailure(ref rOurCharacter, int iKillStatus, int iKillerCharacterIndex)
{
	Ship_ApplyHullHitpointsInternal(rOurCharacter, stf(rOurCharacter.Ship.HP), iKillStatus, iKillerCharacterIndex, false, true, false, false);
}

void Ship_ApplyProjectileStructuralHullFailure(ref target, int owner, bool betrayal)
{
	Ship_ApplyHullHitpointsInternal(target, stf(target.Ship.HP), KILL_BY_BALL, owner, false, true, betrayal, true);
}

float Ship_HullDamageMultiplier(ref rOurCharacter, int iKillerCharacterIndex)
{
	float fMinus = 0.0;
	float fPlus = 0.0;
	if (iKillerCharacterIndex >= 0)
	{
		if (sti(Characters[iKillerCharacterIndex].TmpPerks.HullDamageUp)) fPlus = 0.15;
		if (sti(Characters[iKillerCharacterIndex].TmpPerks.CannonProfessional)) fPlus = 0.3;
	}
	if (sti(rOurCharacter.TmpPerks.BasicBattleState)) fMinus = 0.15;
	if (sti(rOurCharacter.TmpPerks.AdvancedBattleState)) fMinus = 0.25;
	if (sti(rOurCharacter.TmpPerks.ShipDefenseProfessional)) fMinus = 0.35;
	return 1.0 + fPlus - fMinus;
}

void Ship_ApplyHullHitpointsInternal(ref rOurCharacter, float fHP, int iKillStatus, int iKillerCharacterIndex, bool collision, bool structuralFailure, bool surrenderBetrayal, bool wreckFlash)
{
	if (LAi_IsImmortal(rOurCharacter) || SeaPhonk_ProtectsShip(rOurCharacter)) { return; }

	float fCurHP;
	//float fAccuracy = 0.0;
	
    if (bSeaReloadStarted) { return; }
	if (fHP <= 0.0) { return; }
	if (LAi_IsDead(rOurCharacter) || !CheckAttribute(rOurCharacter, "Ship.HP")) { return; }   // fix
	
	/*if (iKillerCharacterIndex >= 0)
	{
		if (!CheckAttribute(&Characters[iKillerCharacterIndex], "TmpPerks"))
		{
			Trace("Error iKillerCharacterIndex = " + iKillerCharacterIndex);
		}

		if(sti(characters[iKillerCharacterIndex].TmpPerks.Gunner) == 1) { fHP = fHP * 0.95; }
		
		
	} */
	/*if (bNoDamage2Us)
	{
		if (sti(rOurCharacter.index) == nMainCharacterIndex) { return; }
		if (FindFellowTravellers(pchar, rOurCharacter) == FELLOWTRAVEL_COMPANION) { return; }
	}*/

	//float fMultiply = (1.0 + (0.3 * fAccuracy));

	/*if (iSeaDamage == 1 && sti(rOurCharacter.index) == nMainCharacterIndex)
	{ 
		fMultiply = fMultiply * 0.5; 
	} */
	//fCurHP = stf(rOurCharacter.Ship.HP) - fHP * fMultiply * (1.0 + fPlus - fMinus);
	float damage = stf(rOurCharacter.Ship.HP);
	if (!structuralFailure) damage = fHP * Ship_HullDamageMultiplier(rOurCharacter, iKillerCharacterIndex);
	if (collision && !structuralFailure) damage = SeaPhonk_CollisionDamage(rOurCharacter, damage);
	fCurHP = stf(rOurCharacter.Ship.HP) - damage;
	WdmMilitaryNavalContribution(rOurCharacter, iKillerCharacterIndex, stf(rOurCharacter.Ship.HP), fCurHP);
	if (fCurHP <= 0.0)
	{
		fCurHP = 0.0;
		if (WdmHarbourAshore() && IsCompanion(rOurCharacter)) rOurCharacter.Ship.HP = 0.0;
		if (GreatRecipe_ClaimHullDefeat(rOurCharacter)) return;
		if (surrenderBetrayal) Ship_SurrenderBetrayalSunk(rOurCharacter);
		ShipDeadWithPresentation(sti(rOurCharacter.index), iKillStatus, iKillerCharacterIndex, wreckFlash);
		if (sti(rOurCharacter.Ship.Type) == SHIP_NOTUSED) return;
	}
	
    if(fCurHP > sti(RealShips[sti(rOurCharacter.ship.type)].HP))
	{
		fCurHP = RealShips[sti(rOurCharacter.ship.type)].HP;
	}
	rOurCharacter.Ship.HP = fCurHP;
}


void Ship_AddCharacterExp(ref rCharacter, int iExpQuantity)
{
	if(IsCompanion(rCharacter) == true || rCharacter.id == pchar.id)
	{
		AddPartyExp(pchar, iExpQuantity);
	}
	
	if (sti(rCharacter.index) == nMainCharacterIndex)
	{
		fSeaExp = fSeaExp + iExpQuantity;
	}
}


void ShipDead(int iDeadCharacterIndex, int iKillStatus, int iKillerCharacterIndex)
{
	ShipDeadWithPresentation(iDeadCharacterIndex, iKillStatus, iKillerCharacterIndex, false);
}

void ShipDeadWithPresentation(int iDeadCharacterIndex, int iKillStatus, int iKillerCharacterIndex, bool wreckFlash)
{
    ref rDead, rKillerCharacter, rBaseShip, rKillerBaseShip, sld;
    rDead = GetCharacter(iDeadCharacterIndex);
    if (SeaPhonk_ProtectsShip(rDead)) return;
    if (GreatRecipe_ClaimDeath(iDeadCharacterIndex)) return;
	if (WdmHarbourClaimLoss(iDeadCharacterIndex, "native")) return;
	if (!CheckAttribute(rDead, "Ship.Type")) // fix
    {
        if (MOD_BETTATESTMODE == "On") Log_Info("Error: ShipDead Нет корабля у iDeadCharacterIndex = "+iDeadCharacterIndex);
        return;
    }
    bool bDeadCompanion = IsCompanion(rDead);
	rDead.Killer.Status = iKillStatus;
	rDead.Killer.Index = iKillerCharacterIndex;
	DeleteAttribute(rDead, "CrewDebtShipEscaped");
	WdmMilitaryNavalContribution(rDead, iKillerCharacterIndex, stf(rDead.Ship.HP), 0.0);
	CrimeSea_RecordShipDead(rDead, iKillerCharacterIndex);
	rBaseShip = GetRealShip(sti(rDead.Ship.Type));

	if (iKillerCharacterIndex != -1)
	{
		rKillerCharacter = GetCharacter(iKillerCharacterIndex);
		rKillerBaseShip = GetRealShip(sti(rKillerCharacter.Ship.Type));
		// boal  check skill -->
		if (!bDeadCompanion && iKillStatus != KILL_BY_SPY)
        {
			switch (iKillStatus)
		    {
			    case KILL_BY_TOUCH:
	                AddCharacterExpToSkill(rKillerCharacter, "Sailing", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 90);
	                ChangeCrewExp(rKillerCharacter, "Sailors", 1);
	                // boal statistic info 17.12.2003 -->
	                Statistic_AddValue(rKillerCharacter, "KillShip_" + rBaseShip.Class, 1);
	                // boal statistic info 17.12.2003 <--
			    break;
			    case KILL_BY_BALL:
			        AddCharacterExpToSkill(rKillerCharacter, "Accuracy", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 35);
			        AddCharacterExpToSkill(rKillerCharacter, "Sailing", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 65);
			        AddCharacterExpToSkill(rKillerCharacter, "Cannons", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 40);
			        ChangeCrewExp(rKillerCharacter, "Sailors", 1);
			        ChangeCrewExp(rKillerCharacter, "Cannoners", 2);
			        // boal statistic info 17.12.2003 -->
	                Statistic_AddValue(rKillerCharacter, "KillShip_" + rBaseShip.Class, 1);
	                // boal statistic info 17.12.2003 <--
	                //homo 25/06/07 только враг и 1/4
        			if (rand(4) == 2 && GetRelation(sti(rDead.Index), sti(Pchar.Index))== RELATION_ENEMY)
                    {
                        //обычный
                        if(!CheckAttribute(rDead, "DontRansackCaptain") || rDead.DontRansackCaptain == false)
                        {
                            CrimeSea_RecordSurvivor(rDead);
                            AISeaGoods_AddGood(rDead, "enemy_boat", "lo_boat", 1000.0, 1); //homo 25/06/07 спасается на шлюпке
                        }
                    }
                    //homo
			    break;
			    case KILL_BY_ABORDAGE:
			        AddCharacterExpToSkill(rKillerCharacter, "Grappling", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 110);
			        AddCharacterExpToSkill(rKillerCharacter, "Sailing", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 70);
			        AddCharacterExpToSkill(rKillerCharacter, SKILL_FORTUNE, stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 10);
			        AddCharacterExpToSkill(rKillerCharacter, "Defence", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 60);
			        ChangeCrewExp(rKillerCharacter, "Sailors", 0.5);
					// в лаи_бординг ChangeCrewExp(rKillerCharacter, "Soldiers", 4);
			        // boal statistic info 17.12.2003 -->
	                Statistic_AddValue(rKillerCharacter, "KillAbordShip_" + rBaseShip.Class, 1);
	                // boal statistic info 17.12.2003 <--
			    break;
		    }
			if (iKillStatus != KILL_BY_SELF)
			{
		        AddCharacterExpToSkill(rKillerCharacter, SKILL_FORTUNE, stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 20);
		        AddCharacterExpToSkill(rKillerCharacter, "Leadership", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 25);

	            // статистка по нации
		    	Statistic_AddValue(rKillerCharacter, NationShortName(sti(rDead.nation))+"_KillShip", 1);
		    	if (!CrimeSea_IsTrackedShip(rDead) && !CrimeSea_IsLawfulPrize(rDead) && rand(8) < 3 && sti(rDead.nation) != PIRATE)  // legacy enemy/quest outcome
		    	{
					ChangeCharacterHunterScore(rKillerCharacter, NationShortName(sti(rDead.nation)) + "hunter", 1+rand(1));
				}
			}
        }
        // boal 04.04.04 <--
	}

	//int iQuantity = GetCompanionQuantity(pchar);
	
	float fX = stf(rDead.Ship.Pos.x);
	float fY = stf(rDead.Ship.Pos.y);
	float fZ = stf(rDead.Ship.Pos.z);

	rDead.Ship.HP = 0;
	rDead.Killer.Status = iKillStatus;
	rDead.Killer.Index = iKillerCharacterIndex;
		
	LAi_SetCurHP(rDead, 0.0);
		
	if (CheckAttribute(rDead, "curshipnum")) 
	{
		DeleteAttribute(rDead, "curshipnum");
	}

	int iExp = 0;
	if (iKillerCharacterIndex != -1) 
	{ 
		iExp = 2 * MakeInt(stf(rBaseShip.HP) * stf(rKillerBaseShip.Class) / stf(rBaseShip.Class)); 
	}

	bool bCompanion = false;
	if (iKillerCharacterIndex != -1) 
	{ 
		bCompanion = IsCompanion(rKillerCharacter); 
	}

 	if (bCompanion && bDeadCompanion)
	{
		iExp = 0;
		// boal -->
		if (iKillerCharacterIndex == GetMainCharacterIndex())
		{
			ChangeCharacterReputation(pchar, -15);
		}
		// boal <--
	}      
    
	bool bRealKill = false;
	switch (iKillStatus)
	{
		case KILL_BY_TOUCH:
			if (iKillerCharacterIndex != -1) { bRealKill = true; }
		break;
		case KILL_BY_BALL:
			bRealKill = true;
		break;
		case KILL_BY_ABORDAGE:
			bRealKill = true;
		break;
	}

	// Ship sunk log
	if (iDeadCharacterIndex != nMainCharacterIndex)
	{
		string sSunkString;
		string sSunkShipType = XI_ConvertString(rBaseShip.BaseName);
		string sKillShipType = "";
		string sKillShipName = "";
		if (iKillerCharacterIndex != -1)
		{
		    sKillShipType = XI_ConvertString(rKillerBaseShip.BaseName);
		    sKillShipName = "" + rKillerCharacter.Ship.Name;
		}
		if (bCompanion && !bDeadCompanion && bRealKill)
		{
            sSunkString = sSunkShipType + " '" + rDead.Ship.Name + "' " + GetShipSexWord(rBaseShip.BaseName, "был потоплен ", "была потоплена ") + GetFullName(rKillerCharacter);
        }
        else
        {
            if (sKillShipName == "")
            {
            	sSunkString = sSunkShipType + " '" + rDead.Ship.Name + "' " + GetShipSexWord(rBaseShip.BaseName, "был потоплен.", "была потоплена.");
            }
            else
            {
				sSunkString = sSunkShipType + " '" + rDead.Ship.Name + "' " +GetShipSexWord(rBaseShip.BaseName, "был потоплен ", "была потоплена ") + sKillShipType + " '" + sKillShipName + "'";
			}
        }
		Log_SetStringToLog(sSunkString);
	}

	// The existing wreck effect scales its footprint and burst count by
	// hull and ship class. Never trigger a second death from the effect.
	bool incidentalBurst = rand(10) >= 6;
	if (iKillStatus == KILL_BY_BALL && (wreckFlash || incidentalBurst || SeaPhonk_HasUnlimitedAmmo(rDead)))
	{
		Ship_Detonate(rDead, true, false);
	}

	// set attributes for sinking effect
	rDead.Ship.Sink = "";
	aref aSink; makearef(aSink, rDead.Ship.Sink);
	
/*	
	aSink.Speed.y = 0.35;	// speed of sink y
	aSink.Speed.x = 0.017 * (frnd() * 2.0 - 1.0);	// speed sink angle rotate around x
	aSink.Speed.z = 0.017 * (frnd() * 2.0 - 1.0);	// speed sink angle rotate around z
*/
	// корабль тонет  - немного добавим драматизьму :-)
	aSink.Speed.y = 0.25 + (frnd() * 0.05);	// speed of sink y
	aSink.Speed.x = 0.021 * (frnd() * 2.0 - 1.0);	// speed sink angle rotate around x
	aSink.Speed.z = 0.04 * (frnd() * 2.0 - 1.0);	// speed sink angle rotate around z
	if (CheckAttribute(rDead, "Ship.TsunamiCapsizeBeam"))
	{
		aSink.Speed.x = 0.0;
		aSink.Speed.z = 0.10;
		if (stf(rDead.Ship.TsunamiCapsizeBeam) < 0.0) aSink.Speed.z = -0.10;
	}

	if(rDead.id == "GhostCapt" && iKillerCharacterIndex == nMainCharacterIndex && !CheckAttribute(pchar, "GenQuest.GhostShip.LastBattle") && !CheckAttribute(pchar, "GenQuest.GhostShip.Prize"))
	{
		pchar.GenQuest.GhostShip.Prize = true;
		InterfaceStates.Buttons.Save.enable = false;
		DoQuestCheckDelay("GhostCapt_OfferPrize", 1.5); // Ван-дер-Декена в студию !!!
	}
	
	if (iDeadCharacterIndex == nMainCharacterIndex)
	{ 
		SeaCameras_SetDieCamera();
		FadeOutMusic(2);
		//PlayStereoOGG("music_ship_dead");
		// убил ЛГ
		if (iKillerCharacterIndex != -1 && rKillerCharacter.id == "GhostCapt")
		{
		    DoQuestCheckDelay("Survive_In_Sea", 9.0);
		}
		else
		{
			InterfaceStates.Buttons.Save.enable = false;
			PostEvent(GAME_OVER_EVENT, 15000);
		}
	}
    // спасем офицеров boal 07/02/05
	else
	{
        if (bDeadCompanion && CheckOfficersPerk(rDead, "ShipEscape") && GetRemovable(rDead)) // выживаем
        {
            //homo 22/06/07
            rDead.CrewDebtShipEscaped = true;
            AISeaGoods_AddGood(rDead, "boat", "lo_boat", 1000.0, 1);
            RemoveCharacterCompanion(pchar, rDead);
            Log_Info(GetFullName(rDead) + " спасся на шлюпке.");
        }
        else
        {
            if (bDeadCompanion) CrewDebt_OnCharacterDeath(rDead);
        }
	}
	// спасем офицеров boal 07/02/05
	if (CheckAttribute(rDead, "Ship.Sounds"))
	{
		aref deadSounds;
		makearef(deadSounds, rDead.Ship.Sounds);
		Ship_ReleaseStaticSounds(deadSounds);
	}
	Play3DSound("ship_sink", fX, fY, fZ);

	// Message to AI
	SendMessage(&AISea, "la", AI_MESSAGE_CHARACTER_DEAD, rDead);
	// Keep the capsize marker until the synchronous native sink pose captures it.
	if (CheckAttribute(rDead, "Ship.TsunamiCapsizeBeam")) DeleteAttribute(rDead, "Ship.TsunamiCapsizeBeam");

	// Event
	Event(SHIP_DEAD, "l", iDeadCharacterIndex);
}

// boal -->
void ShipTaken(int iDeadCharacterIndex, int iKillStatus, int iKillerCharacterIndex)
{
    GreatRecipe_ClaimBoarding(iDeadCharacterIndex);
    if (iDeadCharacterIndex == nMainCharacterIndex && GreatRecipe_Phase() == "capturing") return;
	ref rDead, rKillerCharacter, rMainCharacter, rBaseShip, rKillerBaseShip;

	rDead = GetCharacter(iDeadCharacterIndex);
	rDead.Killer.Index = iKillerCharacterIndex;
	CrimeSea_RecordShipTaken(rDead, iKillerCharacterIndex, false);
	rBaseShip = GetRealShip(sti(rDead.Ship.Type));
	rMainCharacter = GetMainCharacter();

	bool bCompanion = false;
	bool bDeadCompanion = IsCompanion(rDead);

    if (!GreatRecipe_AllianceKeepCaptain(rDead)) LAi_SetCurHP(rDead, 0.0); // умер
	rDead.Killer.Status = iKillStatus;
	rDead.Killer.Index = iKillerCharacterIndex;
    if (iKillerCharacterIndex != -1 && !bDeadCompanion)
	{
		rKillerCharacter = GetCharacter(iKillerCharacterIndex);
		rKillerBaseShip = GetRealShip(sti(rKillerCharacter.Ship.Type));
		bCompanion = IsCompanion(rKillerCharacter);
		// boal  check skill -->
        AddCharacterExpToSkill(rKillerCharacter, SKILL_FORTUNE, stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 20);
        AddCharacterExpToSkill(rKillerCharacter, "Leadership", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 25);
        AddCharacterExpToSkill(rKillerCharacter, "Grappling", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 120);
		AddCharacterExpToSkill(rKillerCharacter, "Sailing", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 70);
		AddCharacterExpToSkill(rKillerCharacter, "Commerce", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 30);
		AddCharacterExpToSkill(rKillerCharacter, "Repair", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 60);
		AddCharacterExpToSkill(rKillerCharacter, "Defence", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 60);
        // boal <--
        // boal statistic info 17.12.2003 -->
        Statistic_AddValue(rKillerCharacter, "AbordShip_" + rBaseShip.Class, 1);
        Statistic_AddValue(rKillerCharacter, NationShortName(sti(rDead.nation))+"_AbordShip", 1);
        // boal statistic info 17.12.2003 <--
        
        ChangeCrewExp(rKillerCharacter, "Sailors", 0.5);
		// в лаи_бординг ChangeCrewExp(rKillerCharacter, "Soldiers", 5); // to_do перенести на форму захвата
	}
	if (iDeadCharacterIndex != GetMainCharacterIndex())
	{
		string sSunkShipType = XI_ConvertString(rBaseShip.BaseName);
		string sKillShipType = XI_ConvertString(rKillerBaseShip.BaseName);

		if(bCompanion && !bDeadCompanion)
		{
            Log_SetStringToLog(sSunkShipType + " '" + rDead.Ship.Name + "' " + "был захвачен!");
        }
	}
    if (!CrimeSea_IsTrackedShip(rDead) && !CrimeSea_IsLawfulPrize(rDead) && rand(8) < 3 && !bDeadCompanion && sti(rDead.nation) != PIRATE)  // legacy untracked unlawful outcome
    {
        ChangeCharacterHunterScore(rKillerCharacter, NationShortName(sti(rDead.nation)) + "hunter", 1+rand(1));
    }
}
// захваченный корабль, отпущен
void ShipTakenFree(int iDeadCharacterIndex, int iKillStatus, int iKillerCharacterIndex)
{
    GreatRecipe_AllianceReleaseCaptain(GetCharacter(iDeadCharacterIndex));
    GreatRecipe_ClaimBoarding(iDeadCharacterIndex);
	ref rDead, rKillerCharacter, rMainCharacter, rBaseShip, rKillerBaseShip;

	rDead = GetCharacter(iDeadCharacterIndex);
	rDead.Killer.Index = iKillerCharacterIndex;
	CrimeSea_RecordShipTaken(rDead, iKillerCharacterIndex, true);
	rBaseShip = GetRealShip(sti(rDead.Ship.Type));
	rMainCharacter = GetMainCharacter();

    if (!GreatRecipe_AllianceKeepCaptain(rDead)) LAi_SetCurHP(rDead, 0.0); // умер
	rDead.Killer.Status = iKillStatus;
	rDead.Killer.Index = iKillerCharacterIndex;
    if (iKillerCharacterIndex != -1)
	{
		rKillerCharacter = GetCharacter(iKillerCharacterIndex);
		rKillerBaseShip = GetRealShip(sti(rKillerCharacter.Ship.Type));
		
        AddCharacterExpToSkill(rKillerCharacter, "Leadership", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 50);
        AddCharacterExpToSkill(rKillerCharacter, "Grappling", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 120);
		AddCharacterExpToSkill(rKillerCharacter, "Sailing", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 80);
		AddCharacterExpToSkill(rKillerCharacter, SKILL_FORTUNE, stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 70);
		AddCharacterExpToSkill(rKillerCharacter, "Repair", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 10);
		AddCharacterExpToSkill(rKillerCharacter, "Defence", stf(rKillerBaseShip.Class) / stf(rBaseShip.Class) * 10);
        
		Statistic_AddValue(rKillerCharacter, "AbordShipFree_" + rBaseShip.Class, 1);  // эту статистику пока нигде не видно to_do
        Statistic_AddValue(rKillerCharacter, NationShortName(sti(rDead.nation))+"_AbordShipFree", 1);
        Statistic_AddValue(rKillerCharacter, "AbordShipFree", 1); // отпущено
        
        ChangeCrewExp(rKillerCharacter, "Sailors", 0.5);
		// в лаи_бординг ChangeCrewExp(rKillerCharacter, "Soldiers", 5); // to_do перенести на форму захвата
		if(!CheckAttribute(rDead,"Situation"))
		{
			ChangeCharacterReputation(rKillerCharacter, 2); // хорошее дело
			OfficersReaction("good");
		}	
	}
	if (iDeadCharacterIndex != GetMainCharacterIndex() && !CheckAttribute(rDead,"Situation"))
	{
		string sSunkShipType = XI_ConvertString(rBaseShip.BaseName);
		string sKillShipType = XI_ConvertString(rKillerBaseShip.BaseName);

        Log_SetStringToLog(sSunkShipType + " '" + rDead.Ship.Name + "' " + "был захвачен, но отпущен после грабежа.");
	}
    if (!CrimeSea_IsTrackedShip(rDead) && !CrimeSea_IsLawfulPrize(rDead) && rand(20) < 3 && sti(rDead.nation) != PIRATE)  // legacy enemy/quest outcome
    {
        ChangeCharacterHunterScore(rKillerCharacter, NationShortName(sti(rDead.nation)) + "hunter", 1+rand(1));
    }
}
// boal <--

void Ship_PlayVictory(string sSound, int iSoundTime)
{
	if (!SeaPhonk_Music(SEA_PHONK_TRACK))
	{
		StopSound(musicID, 0);
		PlayStereoOgg(sSound);
	}
	iVicSoundTime = iSoundTime;
}
  /// странные методы ??? не было их в ПКМ и всё было гут
void Ship_VicSoundTime()
{
	if (bAbordageStarted || sti(InterfaceStates.Launched)) { return; }

	if (iVicSoundTime > 0)
	{
		iVicSoundTime = iVicSoundTime - iRealDeltaTime;
		if (iVicSoundTime <= 0)
		{
			bUpdatePosMode = true;
		}
	}
}

void Ship_SailHitEvent()
{
}

void Ship_HullHitEvent()
{
	float	fHP;

	int		iBallType = sti(AIBalls.CurrentBallType);

	aref	rShipObject = GetEventData();

	int		iBallCharacterIndex = GetEventData();
	int		iOurCharacterIndex = GetEventData();

	ref		rBallCharacter = GetCharacter(iBallCharacterIndex);	// кто пуляет
	ref		rOurCharacter = GetCharacter(iOurCharacterIndex);   // по кому

	rOurCharacter.Ship.LastBallCharacter = iBallCharacterIndex;

	float	x = GetEventData();
	float	y = GetEventData();
	float	z = GetEventData();

	int		iFirePlaceIndex = GetEventData();   
	float	fFirePlaceDistance = GetEventData();

	bool	bDead = LAi_IsDead(rOurCharacter) && CheckAttribute(rBallCharacter, "Ship.Cannons.Type");  // boal fix

	bool	bSeriousBoom = false;
    bool    isOurCompanion   = IsCompanion(rOurCharacter);
    float   fTmpCannonDamage = 0;
    
    if (bDead) return; // фикс, не нужно обсчитывать труп
	bool surrenderBetrayal = false;
	if (CheckAttribute(AIBalls, "CurrentSurrenderEpoch"))
		surrenderBetrayal = Ship_SurrenderHit(rOurCharacter, iBallCharacterIndex, sti(AIBalls.CurrentSurrenderEpoch));
	// Cannon damage multiply
	float fCannonDamageMultiply = Ship_ProjectileCannonDamageMultiply();
	bool airburst = iBallType == GOOD_AIRBURST && CheckAttribute(AIBalls, "CurrentAirburstDetonated") && sti(AIBalls.CurrentAirburstDetonated) == 1;
	if (airburst) fCannonDamageMultiply *= Ball_AirburstPower(stf(AIBalls.CurrentAirburstDistance));
	bool bombBlast = iBallType == GOOD_BOMBS && CheckAttribute(AIBalls, "CurrentBombBlastDistance") && stf(AIBalls.CurrentBombBlastDistance) >= 0.0;
	if (bombBlast) fCannonDamageMultiply *= Ball_BombBlastPower(stf(AIBalls.CurrentBombBlastDistance));

	ref rBall = GetGoodByType(iBallType);
	float explosiveShare = 0.0;
	if (CheckAttribute(rBall, "ExplosiveShare")) explosiveShare = stf(rBall.ExplosiveShare);
	float speedRatio = 1.0;
	if (CheckAttribute(AIBalls, "CurrentBallSpeedRatio") && stf(AIBalls.CurrentBallSpeedRatio) > 0.0)
		speedRatio = stf(AIBalls.CurrentBallSpeedRatio);
	float ballPen = 0.0;
	if (CheckAttribute(AIBalls, "CurrentBallPenetration"))
		ballPen = stf(AIBalls.CurrentBallPenetration);
	int shipClass = 4;
	if (CheckAttribute(rOurCharacter, "Ship.Type"))
	{
		ref rOurShipType = GetRealShip(sti(rOurCharacter.Ship.Type));
		if (CheckAttribute(rOurShipType, "Class")) shipClass = sti(rOurShipType.Class);
	}
	if (shipClass < 1) shipClass = 1;
	if (shipClass > 7) shipClass = 7;
	float armorThreshold = 1050.0 - 135.0 * (shipClass - 1);
	float penFactor = speedRatio * speedRatio;
	if (ballPen > 0.0 && armorThreshold > 0.0)
	{
		float penRatio = ballPen / armorThreshold;
		if (penRatio >= 1.0)
		{
			float penExcess = penRatio - 1.0;
			penFactor = 1.0 + 0.18 * (penExcess / (1.0 + penExcess));
		}
		else
			penFactor = Clampf(pow(penRatio, 1.3));
		if (penFactor < 0.22) penFactor = 0.22;
	}
	float fHullDamageScale = (1.0 - explosiveShare) * penFactor + explosiveShare;
	if (airburst) fHullDamageScale = 1.0;
	float fDistanceDamageMultiply = fHullDamageScale;

    if (sti(rBallCharacter.TmpPerks.CriticalShoot) && rand(19)==10) { bSeriousBoom = true; }		// +5%
	if (sti(rBallCharacter.TmpPerks.CannonProfessional) && rand(9)==4) { bSeriousBoom = true; }		// +10%
	
	// An unarmed or low direct hit has ordinary-bomb damage, not blast damage.
	if (iBallType == GOOD_AIRBURST && !airburst) rBall = GetGoodByType(GOOD_BOMBS);
	switch (iBallType)
	{
		case GOOD_BALLS:
			if (rand(85) == 17) { bSeriousBoom = true; }  // boal 35
			Play3DSound("ball2bort", x, y, z);
		break;
		case GOOD_GRAPES:
			bSeriousBoom = false;
			if (rand(3) == 0) Play3DSound("grapes2bort", x, y, z);
		break;
		case GOOD_KNIPPELS:
			bSeriousBoom = false;
			Play3DSound("naval_hull_chain", x, y, z);
		break;
		case GOOD_DARTS:
			bSeriousBoom = false;
			Play3DSound("ball2bort", x, y, z);
		break;
		case GOOD_BOMBS:
			if (rand(50) == 10) { bSeriousBoom = true; }  // boal 20
			if (!bombBlast) Play3DSound("bomb2bort", x, y, z);
		break;
		case GOOD_AIRBURST:
			// One radial hit per shell/ship; perks cannot multiply it into a magazine explosion.
			bSeriousBoom = false;
			if (!airburst) Play3DSound("bomb2bort", x, y, z);
		break;
	}
	// A weak near miss cannot turn into an unscaled magazine explosion.
	if (bombBlast) bSeriousBoom = false;
	fTmpCannonDamage = fCannonDamageMultiply * stf(rBall.DamageHull);
	// Legacy "blast" spawns blurry 2D brown splinter sprites; use clean smoke only while 3D hull chips own wood debris.
	if (iBallType == GOOD_BOMBS)
	{
		if (rand(2) == 1) Ball_CreateNavalEffect("blast_inv", x, y, z, 0.0, 0.0, 0.0, 0, 9);
	}
	else if (iBallType == GOOD_AIRBURST)
	{
		// Airborne bursts must not spawn wood at a rigging-only witness.
		if (CheckAttribute(AIBalls, "CurrentAirburstHullValid") && sti(AIBalls.CurrentAirburstHullValid) && rand(5) == 0)
			Ball_CreateNavalEffect("blast_inv", stf(AIBalls.CurrentAirburstHullX), stf(AIBalls.CurrentAirburstHullY), stf(AIBalls.CurrentAirburstHullZ), 0.0, 0.0, 0.0, 0, 9);
	}
	else if (iBallType != GOOD_GRAPES && iBallType != GOOD_DARTS)
	{
		if (rand(5) == 0) Ball_CreateNavalEffect("blast_inv", x, y, z, 0.0, 0.0, 0.0, 0, 9);
	}

    if (sti(rOurCharacter.TmpPerks.ShipDefenseProfessional) && rand(1000) < 700) { bSeriousBoom = false; }				// no seriouse boom

	// --->>>	ZhilyaevDm
				// Модификатор урона по команде корабля от процента прочности корпуса
				// Чем сильнее повреждения, тем больше урон. Если корпус полностью целый, урон минимален.
/*	aref	arCharShip; makearef(arCharShip, rOurCharacter.Ship);
	ref		rShip = GetRealShip(sti(arCharShip.Type));

	float fCrewDamageMultiply = 0.0;
	float fCrewHullProtection = (stf(arCharShip.HP) / stf(rShip.HP));
	
	fCrewDamageMultiply = Bring2Range(0.35, 1.0, 0.35, 0.8, (1 - fCrewHullProtection));	*/
	// evganat - убрал формулу Жиляева, добавил новую функцию
	float fCrewDamage = stf(rBall.DamageCrew) * fCannonDamageMultiply * AIShip_isPerksUse(rBallCharacter.TmpPerks.CrewDamageUp, 1.0, 1.15) * GetCrewDamageReduction(rOurCharacter);
	// Airburst fragments reach exposed crew; hull armour still protects direct hits.
	if (airburst) fCrewDamage = stf(rBall.DamageCrew) * fCannonDamageMultiply * AIShip_isPerksUse(rBallCharacter.TmpPerks.CrewDamageUp, 1.0, 1.15);
	fCrewDamage = Ship_AmmoCrewLoss(rOurCharacter, fCrewDamage);
	// <<<---	ZhilyaevDm

	// Establish evidence and group hostility before a lethal hit can run ShipDead.
	int prevRelationToPlayer = RELATION_ENEMY;
	if (iBallCharacterIndex == GetMainCharacterIndex() &&
		GetNationRelation2MainCharacter(sti(rOurCharacter.nation)) != RELATION_ENEMY &&
		!isOurCompanion && !CheckAttribute(rOurCharacter, "Coastal_Captain"))
	{
		prevRelationToPlayer = GetRelation(GetMainCharacterIndex(), sti(rOurCharacter.index));
		if (!WdmMilitaryParticipationHit(rOurCharacter, Crime_HasPlayerIntent(rOurCharacter)))
			CrimeSea_PreparePlayerBallHit(rOurCharacter);
	}

	if (bSeriousBoom)
	{
		float criticalHull = 8.0 + frnd() * 4.0;
		float criticalCrew = 7.0;
		if (iBallType == GOOD_BOMBS)
		{
			criticalHull = 1.6 + frnd() * 0.8;
			criticalCrew = 2.0;
		}
		fCrewDamage *= criticalCrew;
		fHP = fDistanceDamageMultiply * fCannonDamageMultiply * stf(rBall.DamageHull) * criticalHull;
		Ship_ApplyProjectileHullHitpoints(rOurCharacter, fHP, iBallCharacterIndex, surrenderBetrayal);

		if (iBallCharacterIndex == nMainCharacterIndex)
		{
			Log_SetStringToLog(LanguageConvertString(iSeaSectionLang, "Ship_critical"));
		}
		/*int iFlow = rand(100);  // to_do
		if(iFlow < 10)
		{
			if(sti(rOurCharacter.index) == nMainCharacterIndex)
			{
				Log_SetStringToLog(LanguageConvertString(iSeaSectionLang, "Ship_flow"));
			}
			rOurCharacter.ship.flow = iFlow;
		}
		*/
		// boal  check skill -->
		if (!isOurCompanion && IsCompanion(rBallCharacter))
		{
            AddCharacterExpToSkill(rBallCharacter, "Accuracy", 15);
            AddCharacterExpToSkill(rBallCharacter, SKILL_FORTUNE, 15);
            AddCharacterExpToSkill(rBallCharacter, "Leadership", 2);
            AddCharacterExpToSkill(rBallCharacter, "Sailing", 15);
            AddCharacterExpToSkill(rBallCharacter, "Cannons", 15);
            ChangeCrewExp(rBallCharacter, "Sailors", 0.05);
			ChangeCrewExp(rBallCharacter, "Cannoners", 0.5);
        }
        // boal <--
	}
	else
	{ 
		fHP = fDistanceDamageMultiply * fCannonDamageMultiply * stf(rBall.DamageHull);
		Ship_ApplyHullHitpointsInternal(rOurCharacter, fHP, KILL_BY_BALL, iBallCharacterIndex, false, false, surrenderBetrayal, false);
		// boal  check skill -->
		if (!isOurCompanion && IsCompanion(rBallCharacter))
		{
            AddCharacterExpToSkill(rBallCharacter, "Accuracy", 2.5);
            AddCharacterExpToSkill(rBallCharacter, "Sailing", 1);
            AddCharacterExpToSkill(rBallCharacter, "Cannons", 1);
            ChangeCrewExp(rBallCharacter, "Cannoners", 0.01);
        }
        // boal <--
	}
	float crewBefore = stf(rOurCharacter.Ship.Crew.Quantity);
	Ship_ApplyCrewHitpoints(rOurCharacter, fCrewDamage);
	float crewLossFraction = 0.0;
	if (crewBefore > 0.0)
		crewLossFraction = Clampf((crewBefore - stf(rOurCharacter.Ship.Crew.Quantity)) / crewBefore);
	Ship_DeckCrewImpact(rOurCharacter, iBallType, airburst, x, y, z, crewLossFraction);

	if (!LAi_IsImmortal(rOurCharacter) && !LAi_IsDead(rOurCharacter))
	{
		float ignitionChance = Ship_FireIgnitionChance(iBallCharacterIndex, iBallType, bSeriousBoom);
		bool hullFirePoint = airburst && CheckAttribute(AIBalls, "CurrentAirburstHullValid") && sti(AIBalls.CurrentAirburstHullValid) == 1;
		if (hullFirePoint)
		{
			hullFirePoint = CheckAttribute(AIBalls, "CurrentAirburstHullDistance") && CheckAttribute(AIBalls, "CurrentAirburstHullX") && CheckAttribute(AIBalls, "CurrentAirburstHullY") && CheckAttribute(AIBalls, "CurrentAirburstHullZ");
			if (hullFirePoint)
			{
				float hullFireDistance = stf(AIBalls.CurrentAirburstHullDistance);
				hullFirePoint = hullFireDistance >= 0.0 && hullFireDistance <= 2.0;
			}
		}
		// One radial hit owns one roll; cloth/cosmetic fragments cannot repeat it.
		if (airburst && !bSeriousBoom && hullFirePoint)
			ignitionChance = Ship_FireIgnitionChance(iBallCharacterIndex, GOOD_BOMBS, false);
		if (ignitionChance > 0.0 && frnd() < ignitionChance)
		{
			float ignitionHeat = 0.60;
			if (iBallType == GOOD_BOMBS) ignitionHeat = 0.76;
			float fireX = x;
			float fireY = y;
			float fireZ = z;
			if (hullFirePoint)
			{
				fireX = stf(AIBalls.CurrentAirburstHullX);
				fireY = stf(AIBalls.CurrentAirburstHullY);
				fireZ = stf(AIBalls.CurrentAirburstHullZ);
			}
			SendMessage(rShipObject, "lffffll", MSG_SHIP_FIRE_IGNITE, fireX, fireY, fireZ, ignitionHeat, iBallCharacterIndex, 0);
		}
	}

	if (bSeriousBoom == true)
	{
		if (!CheckAttribute(rOurCharacter, "Ship.Sink") && (rOurCharacter.id == pchar.id || rand(2) == 1))
		{
			Ship_Serious_Boom(x, y, z);
		}
		if (iBallType == GOOD_BOMBS) fTmpCannonDamage *= 1.5;
		else fTmpCannonDamage *= 6.0;
		//boal 27.09.05 -->
		if (iBallType != GOOD_BOMBS && (GetCargoGoods(rOurCharacter, GOOD_POWDER) / 20.0) > (GetCargoMaxSpace(rOurCharacter) * 0.25) && rand(1) == 1)
		{
			Ship_SetExplosion(rOurCharacter, rShipObject);
			Log_Info("На корабле " + rOurCharacter.Ship.Name + " сдетонировал весь пороховой запас.");
		}
		//boal 27.09.05 <--
	}
    SendMessage(&AISea, "laffff", AI_MESSAGE_CANNONS_BOOM_CHECK, rOurCharacter, fTmpCannonDamage, x, y, z);  // fix перенес с проверкой на труп
	// boal 290704 раз в минуту проверяем обиду на гл героя, если жухлит через жёлтый прицел -->
	//Log_Info(rOurCharacter.id);
	//Log_Info(" LastBallCharacter = "+rOurCharacter.Ship.LastBallCharacter);
	if (sti(rOurCharacter.Ship.LastBallCharacter) == GetMainCharacterIndex() && GetNationRelation2MainCharacter(sti(rOurCharacter.nation)) != RELATION_ENEMY)
    {
        if (!isOurCompanion && !CheckAttribute(rOurCharacter, "Coastal_Captain")) // по своим можно палить таможня пофиг
        {
            // Yellow-reticle aggression was handled before hull damage; only refresh
            // relations/BI when this hit actually changed hostility, not on every ball.
            if (prevRelationToPlayer != RELATION_ENEMY && !CheckAttribute(pchar, "PostEventQuest.questDelay.NationUpdate"))
                DoQuestCheckDelay("NationUpdate", 0.7);
        }
    }
    // boal 290704 раз в минуту проверяем обиду на гл героя, если жухлит через жёлтый прицел <--
}

void Ship_DeckCrewImpact(ref rCharacter, int ammo, bool airburst, float x, float y, float z, float crewLossFraction)
{
	if (!bSeaActive || bSeaReloadStarted || bAbordageStarted || sti(InterfaceStates.Launched)) return;
	if (LAi_IsImmortal(rCharacter)) return;
	// Presentation only: Ship_ApplyCrewHitpoints remains the sole casualty owner.
	float radius = 5.0;
	float lethalRadius = 1.2;
	float impulse = 10.0;
	if (ammo == GOOD_GRAPES) { radius = 4.0; lethalRadius = 1.2; impulse = 2.0; }
	if (ammo == GOOD_KNIPPELS) { lethalRadius = 1.5; impulse = 12.0; }
	if (ammo == GOOD_BOMBS || ammo == GOOD_AIRBURST)
	{
		radius = 9.0; lethalRadius = 3.2; impulse = 18.0;
		if (airburst) { radius = 10.0; lethalRadius = 4.0; impulse = 16.0; }
	}
	SendMessage(&Sailors, "lafffffff", MSG_PEOPLES_ON_SHIP_HULLHIT, rCharacter,
		x, y, z, radius, lethalRadius, impulse, crewLossFraction);
}

float Ship_GetTotalFireTime(ref rCharacter)
{
	int iRepairSkill = MakeInt(stf(rCharacter.TmpSkill.Repair) * 10.0); 
	return MakeFloat(5 + 3 * (10 - iRepairSkill));
}

void Ship_FireDamage()
{
	// Drain historical queued events. Native spatial fire owns all new damage;
	// restarting this independent DOT would charge every old/new fire twice.
	int iOurCharacterIndex = GetEventData();
	int iBallCharacterIndex = GetEventData();
	int iFirePlaceIndex = GetEventData();
	float fTotalFireTime = GetEventData();
}

void Ship_FireContext()
{
	aref rCharacter = GetEventData();
	rCharacter.Ship.FireState.enabled = false;
	if (!bSeaActive || bSeaReloadStarted || bAbordageStarted || sti(InterfaceStates.Launched)) return;
	if (LAi_IsDead(rCharacter) || LAi_IsImmortal(rCharacter) || GetCharacterShipType(rCharacter) == SHIP_NOTUSED) return;
	float optimal = GetOptCrewQuantity(rCharacter);
	float crewCount = GetCrewQuantity(rCharacter);
	float crewRatio = 0.0;
	if (optimal > 0.0) crewRatio = crewCount / optimal;
	rCharacter.Ship.FireState.crewCount = crewCount;
	rCharacter.Ship.FireState.crewRatio = crewRatio;
	rCharacter.Ship.FireState.morale = GetCharacterCrewMorale(rCharacter) / MORALE_NORMAL;
	rCharacter.Ship.FireState.repair = stf(rCharacter.TmpSkill.Repair);
	// Active repair parties already have their own duration/material lifecycle.
	if (CheckOfficersPerk(rCharacter, "LightRepair") || CheckOfficersPerk(rCharacter, "InstantRepair")) rCharacter.Ship.FireState.repair = 1.0;
	rCharacter.Ship.FireState.rain = Whr_NativeValue(2);
	rCharacter.Ship.FireState.windSpeed = Whr_NativeValue(1);
	rCharacter.Ship.FireState.windAngle = Whr_NativeValue(0);
	rCharacter.Ship.FireState.enabled = true;
}

void Ship_FireStep()
{
	aref rCharacter = GetEventData();
	float hullFraction = GetEventData();
	float crewFraction = GetEventData();
	int killer = GetEventData();
	if (!bSeaActive || bSeaReloadStarted || bAbordageStarted || sti(InterfaceStates.Launched)) return;
	if (LAi_IsDead(rCharacter) || LAi_IsImmortal(rCharacter) || GetCharacterShipType(rCharacter) == SHIP_NOTUSED) return;
	if (crewFraction > 0.0)
	{
		Ship_ApplyCrewHitpoints(rCharacter, GetCrewQuantity(rCharacter) * crewFraction);
	}
	ref baseShip = GetRealShip(GetCharacterShipType(rCharacter));
	if (hullFraction > 0.0) Ship_ApplyHullHitpoints(rCharacter, stf(baseShip.HP) * hullFraction, KILL_BY_BALL, killer);
}

void Ship_BoomWithReport(float x, float y, float z, string report)
{
	CreateBlast(x,y,z);
	CreateParticleSystem("ShipExplode", x, y, z, 0.0, 0.0, 0.0, 0);
	Play3DSound(report, x, y, z);
}

void Ship_Serious_Boom(float x, float y, float z)
{
	Ship_BoomWithReport(x, y, z, "ship_explosion");
}

void Ship_SetFantomData(ref rFantom)
{
	ref		rBaseShip;

	rBaseShip = GetRealShip(sti(rFantom.Ship.Type));

	int iOptCrew = sti(rBaseShip.OptCrew);

	int iBaseHP = sti(rBaseShip.HP);
	int iCapacity = sti(rBaseShip.Capacity);

	rFantom.ship.Crew.Quantity = iOptCrew - rand(makeint(iOptCrew / 3)) + makeint(iOptCrew / 5); //отп команды +-20%
	
	rFantom.Ship.HP = iBaseHP;
	if (rand(3) == 2) 
	{ 
		rFantom.Ship.HP = iBaseHP - rand(makeint(iBaseHP / 8));
	}
	if (CheckAttribute(rFantom, "Ship.Masts")) { DeleteAttribute(rFantom, "Ship.Masts"); }
	Ship_ResetHullDamage(rFantom);
	if (CheckAttribute(rFantom, "Ship.Sails")) { DeleteAttribute(rFantom, "Ship.Sails"); }

}

void CharacterUpdateShipFromBaseShip(int iCharacterIndex)
{
	ref rCharacter, rBaseShip;
	
	rCharacter = GetCharacter(iCharacterIndex);
	rBaseShip = GetRealShip(sti(rCharacter.Ship.Type));

	if (!CheckAttribute(rCharacter,"Ship.Crew.Quantity")) 
	{ 
		rCharacter.ship.Crew.Quantity = rBaseShip.MaxCrew; 
	}

	if (!CheckAttribute(rCharacter,"Ship.HP")) 
	{ 
		rCharacter.Ship.HP = rBaseShip.HP; 
	}
	if (!CheckAttribute(rCharacter,"Ship.SP")) 
	{ 
		rCharacter.Ship.SP = rBaseShip.SP; 
	}

	if (!CheckAttribute(rCharacter,"Ship.Cannons.Charge.Type")) 
	{ 
		rCharacter.Ship.Cannons.Charge.Type = GOOD_BOMBS; 
	}
	
	//Trace("Init cindex = " + iCharacterIndex + ", ship HP = " + rCharacter.Ship.HP + ", id = " + rCharacter.id + ", idx = " + rCharacter.index);
	if (!CheckAttribute(rCharacter,"Ship.Cannons.Type")) 
	{ 
		rCharacter.Ship.Cannons.Type = CANNON_TYPE_CULVERINE_LBS12; 
	}

	rCharacter.Ship.Cannons.Borts = "";
}

float Ship_CalcGrapplingPerk(ref rCharacter)
{
	aref	arTmpPerks; 
	makearef(arTmpPerks, rCharacter.TmpPerks);

	float fGrapplingPerk = AIShip_isPerksUse(rCharacter.TmpPerks.LongRangeGrappling, 1.0, 1.15); 
	return AIShip_isPerksUse(rCharacter.TmpPerks.GrapplingProfessional, fGrapplingPerk, 1.25);

	return fGrapplingPerk;
}

float Ship_CalcMaxAbordageDistance(float fGrappling, float fGrapplingPerk)
{
	return fGrapplingPerk * Bring2Range(15.0, 40.0, 0.0, 1.0, fGrappling);
}

float Ship_CalcMaxAbordageAngle(float fGrappling)
{
	return Bring2Range(0.70, 0.45, 0.0, 1.0, fGrappling);
}

float Ship_CalcMaxAbordageSpeed(float fGrappling)
{
	return Bring2Range(3.0, 5.0, 0.0, 1.0, fGrappling);
}

void Ship_CheckEnemiesAroundMainCharacter()
{
}

float Ship_TravelAmmoDamage(ref captain)
{
	int guns = GetCannonsNum(captain);
	int cannonType = GetCaracterShipCannonsType(captain);
	if (guns <= 0 || cannonType < 0 || cannonType >= CANNON_TYPES_QUANTITY) return 0.0;
	ref cannon = GetCannonByType(cannonType);
	if (!CheckAttribute(cannon, "DamageMultiply")) return 0.0;
	int ammunition[6];
	ammunition[0] = GOOD_BALLS; ammunition[1] = GOOD_BOMBS;
	ammunition[2] = GOOD_KNIPPELS; ammunition[3] = GOOD_GRAPES;
	ammunition[4] = GOOD_AIRBURST; ammunition[5] = GOOD_DARTS;
	float damage = 0.0;
	int rounds = 0;
	for (int kind = 0; kind < 6; kind++)
	{
		int quantity = GetCargoGoods(captain, ammunition[kind]);
		if (quantity <= 0) continue;
		ref shot = GetGoodByType(ammunition[kind]);
		// An airburst need not detonate; its ordinary direct-hit damage is reliable.
		if (ammunition[kind] == GOOD_AIRBURST) shot = GetGoodByType(GOOD_BOMBS);
		if (!CheckAttribute(shot, "DamageHull")) continue;
		rounds = rounds + quantity;
		damage = damage + quantity * stf(shot.DamageHull);
	}
	int powder = GetCargoGoods(captain, GOOD_POWDER);
	if (rounds > 0) damage = damage * WdmTrafficFraction(makefloat(powder) / rounds);
	if (CheckAttribute(captain, "Ship.Cannons.Charge.Type"))
	{
		int loadedType = sti(captain.Ship.Cannons.Charge.Type);
		for (int loadedKind = 0; loadedKind < 6; loadedKind++)
		{
			if (loadedType != ammunition[loadedKind]) continue;
			if (loadedType == GOOD_AIRBURST) loadedType = GOOD_BOMBS;
			ref loadedShot = GetGoodByType(loadedType);
			if (CheckAttribute(loadedShot, "DamageHull"))
				damage = damage + WdmTrafficLoadedCannons(captain) * stf(loadedShot.DamageHull);
			break;
		}
	}
	// Half the nominal hull damage budgets misses/range; no critical hits or perks.
	return 0.5 * damage * stf(cannon.DamageMultiply);
}

bool Ship_TravelThreatBlocks()
{
	bSeaTravelSuperiority = false;
	// The VM treats a one-element declaration as a scalar, not an array.
	int party[2];
	SetArraySize(&party, COMPANION_MAX);
	int members = 0;
	float ourPower = 0.0;
	float ammunitionDamage = 0.0;
	for (int slot = 0; slot < COMPANION_MAX; slot++)
	{
		int index = GetCompanionIndex(pchar, slot);
		if (index < 0 || index >= TOTAL_CHARACTERS) continue;
		ref captain = &Characters[index];
		if (!IsEntity(captain) || !WdmFleetSeaAlive(captain) ||
			!CheckAttribute(captain, "Ship.Pos.x") || !CheckAttribute(captain, "Ship.Pos.z")) continue;
		party[members] = index;
		members++;
		ourPower = ourPower + WdmTrafficCharacterPower(captain);
		ammunitionDamage = ammunitionDamage + Ship_TravelAmmoDamage(captain);
	}
	float enemyPower = 0.0;
	float enemyHP = 0.0;
	float weakestHP = 1000000000.0;
	bool threatened = false;
	bool disabledMember = false;
	for (int ship = 0; ship < iNumShips; ship++)
	{
		int enemyIndex = Ships[ship];
		if (enemyIndex < 0 || enemyIndex >= TOTAL_CHARACTERS) continue;
		ref enemy = &Characters[enemyIndex];
		if (!IsEntity(enemy) || !WdmFleetSeaAlive(enemy) || CheckAttribute(enemy, "SeaSurrender") || CheckAttribute(enemy, "Surrendered") ||
			!CheckAttribute(enemy, "Ship.Pos.x") || !CheckAttribute(enemy, "Ship.Pos.z")) continue;
		bool nearby = false;
		for (int member = 0; member < members; member++)
		{
			ref friendly = &Characters[party[member]];
			if (GetRelation(party[member], enemyIndex) != RELATION_ENEMY ||
				Ship_GetDistance2D(friendly, enemy) >= MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER) continue;
			nearby = true;
			float hp = Ship_GetHP(friendly);
			if (hp < weakestHP) weakestHP = hp;
			if (!CheckAttribute(friendly, "Ship.Crew.Quantity") ||
				stf(friendly.Ship.Crew.Quantity) < GetMinCrewQuantity(friendly) ||
				!CheckAttribute(friendly, "Ship.SP") || stf(friendly.Ship.SP) <= 0.0) disabledMember = true;
		}
		if (!nearby) continue;
		threatened = true;
		enemyPower = enemyPower + WdmTrafficCharacterPower(enemy);
		enemyHP = enemyHP + Ship_GetHP(enemy);
	}
	if (!threatened) return false;
	if (disabledMember || ourPower <= 0.0 || ourPower < 2.0 * enemyPower ||
		ammunitionDamage < 1.5 * enemyHP) return true;
	// Concentrated return fire must leave even the weakest threatened hull a reserve.
	float expectedLoss = enemyHP * enemyPower / ourPower;
	if (expectedLoss > 0.5 * weakestHP) return true;
	bSeaTravelSuperiority = true;
	return false;
}

void Ship_CheckMainCharacter()
{
	aref	arUpdate;
	ref		rIsland;
	int		i, iRelation;
	float	x, z, fBestDistance, fDistance;
	float	fMinEnemyDistance = 1000000.0;
	float	fMinFortAbordDistance = 1000000.0; // для работы доплыть до при разбитом форте
	float	fortDistance = 1000000.0; //для разделения дистанций выхода на карту кораблей и фортов
	bool	bAbordageStartNow = false;
	int		iAbordageStartNowCharacter = -1;

	PostEvent(SHIP_CHECK_RELOAD_ENABLE, 1000);

	ref rCharacter = pchar;

	// if abordage launched, return
	if (bAbordageStarted) { return; }

	// if interface launched, return
	if (sti(InterfaceStates.Launched)) { return; }

	// if main character is dead - skip
	if (LAi_IsDead(rCharacter)) { return; }

	iStormLockSeconds = iStormLockSeconds - 1;
	if (iStormLockSeconds < 0) { iStormLockSeconds = 0; }

	bAbordageFortCanBe = false;
	bAbordageShipCanBe = false;
	bCanEnterToLand = false;
	bDisableSailTo = false;
	sIslandLocator = "";
	sIslandID = "";

	makearef(arUpdate, rCharacter.SeaAI.Update);

	if (!CheckAttribute(arUpdate, "Ships")) { return; }
	if (!CheckAttribute(arUpdate, "Forts")) { return; }
    // boal время в море идет!!! -->
    locTmpTime = locTmpTime + 0.5;  // можно засунуть проверку locDisableUpdateTime, если нужно выключить
    if (locTmpTime > 9)
	{
		/*if (bDisableMapEnter)
		{
			if (locTmpTime > 29)
			{
				CalcLocalTime(6);
    			BattleInterface.textinfo.Date.text = XI_convertString("Date:")+GetQuestBookData();
			}
		}
		else
		{ */
		    CalcLocalTime(2);
      		BattleInterface.textinfo.Date.text = XI_convertString("Date:")+GetQuestBookData();
		//}
	}
	// boal время в море идет!!! <--
	
	x = stf(rCharacter.Ship.Pos.x);
	z = stf(rCharacter.Ship.Pos.z);

	float fOurHP = Ship_GetHP(rCharacter);
	float fOurFencing = stf(rCharacter.TmpSkill.Fencing);
	float fOurGrappling = stf(rCharacter.TmpSkill.Grappling);
	float fOurCrewFencing = (0.1 + fOurFencing * stf(rCharacter.Ship.Crew.Quantity));

	float fOurBoxSizeX = stf(rCharacter.Ship.BoxSize.x) / 2.0;

	bool bGrapplingProfessional = sti(rCharacter.TmpPerks.GrapplingProfessional);

	// max abordage parameters for our player
	float fOurGrapplingPerk = Ship_CalcGrapplingPerk(rCharacter);

	float fOurMaxAbordageDistance = Ship_CalcMaxAbordageDistance(fOurGrappling, fOurGrapplingPerk);
	float fOurMaxAbordageAngle = Ship_CalcMaxAbordageAngle(fOurGrappling); 
	float fOurMaxAbordageSpeed = Ship_CalcMaxAbordageSpeed(fOurGrappling);

	string sPlayerLocation = rCharacter.location;
	string sPlayerLocator = rCharacter.location.locator;

	// find island
	int iIslandIndex = FindIsland(sPlayerLocation);
	if (iIslandIndex >= 0)
	{
		rIsland = GetIslandByIndex(iIslandIndex);
	}

	aref aShips, aForts;
	makearef(aShips, arUpdate.Ships);
	makearef(aForts, arUpdate.Forts);

	// check forts for abordage
	int iFortsNum = GetAttributesNum(aForts);
	fBestDistance = 10000000.0;
	for (i=0; i<iFortsNum; i++)
	{
		aref aFort = GetAttributeN(aForts, i);
		iRelation = sti(aFort.relation);

		ref rFortCharacter = GetCharacter(sti(aFort.idx)); 
		if (LAi_IsDead(rFortCharacter)) { continue; }
		int iFortMode = sti(rFortCharacter.Fort.Mode);
		aref aRLoc = FindIslandReloadLocator(rFortCharacter.location, rFortCharacter.location.locator);
		if (!CheckAttribute(aRLoc, "Radius")) { continue; }  // fix
		float fRadius = stf(aRLoc.Radius);
		fDistance = stf(aFort.Distance);
		switch (iFortMode)
		{
			case FORT_NORMAL:
				if (iRelation == RELATION_ENEMY)
				{
					if (fortDistance > fDistance) { fortDistance = fDistance; }
				}
				else
				{
					// единоразовое узнавание врага
					// проверка на ложный флаг -->
					if (!CheckAttribute(rFortCharacter, "CheckFlagYet"))
					{
                        if (!CheckAttribute(rFortCharacter, "CheckFlagDate") || GetNpcQuestPastDayParam(rFortCharacter, "CheckFlagDate") > 1)
                        { // второй раз подряд уже не смотрим, на выход их порта
							if (fDistance < (MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER_FORT * 1.5))
						    {
						        rFortCharacter.CheckFlagYet = true; // все, проверил
						        Ship_CheckFlagEnemy(rFortCharacter);
						        SaveCurrentNpcQuestDateParam(rFortCharacter, "CheckFlagDate");
						    }
					    }
					}
					// проверка на ложный флаг <--
				}
			break;
			case FORT_DEAD:
                if (iRelation == RELATION_FRIEND) { continue; }
				if (fDistance > fRadius) { continue; }
				if (fBestDistance > fDistance)
				{
					fBestDistance = fDistance;

					bCanEnterToLand = true;

					sIslandID = rIsland.id;
					makearef(arIslandReload, rIsland.reload);
					sIslandLocator = aRLoc.GoAfterBoard.location;
				}
			break;
			case FORT_ABORDAGE:
                if (iRelation == RELATION_FRIEND) { continue; }
				if (iRelation == RELATION_ENEMY)
				{
					//if (fMinEnemyDistance > fDistance) { fMinEnemyDistance = fDistance; }
					if (fMinFortAbordDistance > fDistance) { fMinFortAbordDistance = fDistance; } //fix входа в порт
				}
				if (fDistance > fRadius) { continue; }
				if (!Character_IsAbordageEnable(rFortCharacter) || bDisableMapEnter)  { continue; } // bDisableMapEnter - значит враги рядом, нефиг брать форт под пушками кораблей boal
				
				if (fBestDistance > fDistance)
				{
					fBestDistance = fDistance;

					bAbordageFortCanBe = true;
					sAbordageLocator = rFortCharacter.location.locator;
					iAbordageFortEnemyCharacter = sti(rFortCharacter.index);
				}
			break;
		}
	}

	// check ships for abordage
	int iShipsNum = GetAttributesNum(aShips);
	fBestDistance = 10000000.0;
	for (i=0; i<iShipsNum; i++)
	{
		aref aShip = GetAttributeN(aShips, i);

		ref rShipCharacter = GetCharacter(sti(aShip.idx)); 
		fDistance = stf(aShip.Distance);		// distance between player ship and this ship
		iRelation = sti(aShip.relation);
		
		if (LAi_IsDead(rShipCharacter)) 
		{ 
			continue; 
		}
		bool isSeaSurrender = CheckAttribute(rShipCharacter, "SeaSurrender") || CheckAttribute(rShipCharacter, "Surrendered");
		if (iRelation != RELATION_ENEMY && !isSeaSurrender)
		{
			continue;
		}
		if (!isSeaSurrender && fMinEnemyDistance > fDistance)
		{
			fMinEnemyDistance = fDistance;
		}

		if (!Character_IsAbordageEnable(rShipCharacter)) 
		{ 
			continue; 
		}
		// AIAbordage refuses a second boarding of the same hull ("abordage_twice").
		// Released captains keep "Surrendered" on a friendly ship, which made the
		// Board command light up next to it only to show the refusal on click.
		if (CheckAttribute(rShipCharacter, "abordage_twice"))
		{
			continue;
		}

		float fAng = stf(aShip.d_ay);						// it's dot.ay between ships
		float fRelativeSpeed = stf(aShip.RelativeSpeed);	// it's relative speed about player ship
		float fEnemyBoxSizeX = stf(rShipCharacter.Ship.BoxSize.x) / 2.0;

		bool bOurAngleTest = abs(fAng) > fOurMaxAbordageAngle && fRelativeSpeed < fOurMaxAbordageSpeed;
		float fAbordageDistance = fDistance - fEnemyBoxSizeX - fOurBoxSizeX;

		// test our ship with enemy
		if (bGrapplingProfessional || bOurAngleTest)
		{
			if (fAbordageDistance < fOurMaxAbordageDistance && fBestDistance > fDistance)
			{
				// abordage enable
				fBestDistance = fDistance;
				bAbordageShipCanBe = true;
				iAbordageShipEnemyCharacter = sti(rShipCharacter.index);
			}
		}

		// A surrendered crew can be captured but cannot initiate boarding.
		if (isSeaSurrender) continue;
		// test enemy ship with our
		float fEnemyGrappling = stf(rShipCharacter.TmpSkill.Grappling);

		// max abordage parameters for our player
		float fEnemyGrapplingPerk = Ship_CalcGrapplingPerk(rShipCharacter);

		float fEnemyMaxAbordageDistance = Ship_CalcMaxAbordageDistance(fEnemyGrappling, fEnemyGrapplingPerk);
		float fEnemyMaxAbordageAngle = Ship_CalcMaxAbordageAngle(fEnemyGrappling); 
		float fEnemyMaxAbordageSpeed = Ship_CalcMaxAbordageSpeed(fEnemyGrappling);

		bool bEnemyAngleTest = abs(fAng) > fEnemyMaxAbordageAngle && fRelativeSpeed < fEnemyMaxAbordageSpeed;
		if (bEnemyAngleTest)
		{
			if (fAbordageDistance < fEnemyMaxAbordageDistance)
			{
				// maybe other character want abordage us?
				float fEnemyFencing = stf(rCharacter.TmpSkill.Fencing); 
				float fEnemyCrewFencing = (0.1 + fEnemyFencing * stf(rShipCharacter.Ship.Crew.Quantity));
				float fRatio = fEnemyCrewFencing / fOurCrewFencing;
				if (sti(rShipCharacter.nation) == PIRATE) 
				{ 
					fRatio = fRatio * 1.6; 
				}
				if (fRatio > 1.2)
				{
					iAbordageStartNowCharacter = sti(rShipCharacter.index);
					bAbordageStartNow = true;
					break;
				}
			}
		}
	}

	// check reload to locations possibility
	if (iIslandIndex >= 0 && fMinEnemyDistance > MIN_ENEMY_DISTANCE_TO_DISABLE_ENTER_2_LOCATION)
	{
		if (Island_isReloadEnableGlobal(sPlayerLocation))
		{
			aref arReload;
			makearef(arReload, rIsland.Reload);
			object reloadFrame;
			Sea_RegionFrame(rIsland.id, &reloadFrame);

			int iNumLocators = GetAttributesNum(arReload);
			for (int j=0; j<iNumLocators; j++)
			{
				aref arLocator;
				arLocator = GetAttributeN(arReload, j);
				string sLocatorName = GetAttributeName(arLocator);
				if (Island_isReloadFort(sPlayerLocation, arLocator.name)) { continue; }
				if (!Island_isReloadEnableLocal(sPlayerLocation, arLocator.name)) { continue; }
				if(!CheckAttribute(rIsland, "reload." + sLocatorName + ".x") || !CheckAttribute(rIsland, "reload." + sLocatorName + ".z"))
				{
					continue;
				}

				float localX = stf(rIsland.reload.(sLocatorName).x);
				float localZ = stf(rIsland.reload.(sLocatorName).z);
				float x1 = Sea_FramePointX(&reloadFrame, localX, localZ);
				float z1 = Sea_FramePointZ(&reloadFrame, localX, localZ);
				/*if (checkAttribute(rIsland, "reload."+sLocatorName+".wdmisland"))
				{
					wdmCurrentIsland = rIsland.reload.(sLocatorName).wdmisland;
				}*/
				float r = stf(rIsland.reload.(sLocatorName).radius);
				if (sqrt(sqr(x1 - x) + sqr(z1 - z)) < r)
				{
					bCanEnterToLand = true;
					sIslandID = rIsland.id;
					makearef(arIslandReload, rIsland.reload);
					sIslandLocator = rIsland.reload.(sLocatorName).name;
					pchar.NearestLandLocatorInRadius = rIsland.reload.(sLocatorName).go;	// evganat - пасха
					break;
				}
				else	// evganat - пасха
					pchar.NearestLandLocatorInRadius = "";
			}
		}
	}

	// disable any abordage if storm
	if (Whr_IsStorm())
	{
		bAbordageStartNow = false;
		bAbordageFortCanBe = false;
		bAbordageShipCanBe = false;
	}

	// Enter 2 map enable/disable
	// Peoples on ship mode update
	int iPrevShipPOSMode = sti(rCharacter.Ship.POS.Mode);
	rCharacter.Ship.POS.Mode = SHIP_SAIL;

	bDisableMapEnter = false;
	if (Ship_TravelThreatBlocks())
	{
		bCanEnterToLand = false;
		bDisableMapEnter = true;

		rCharacter.Ship.POS.Mode = SHIP_WAR;
	}
	if (fortDistance < MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER_FORT)
	{
		bCanEnterToLand = false;
		bDisableMapEnter = true;
		rCharacter.Ship.POS.Mode = SHIP_WAR;
	}
    // boal fix входа в порт -->
    if (fMinFortAbordDistance < MIN_ENEMY_DISTANCE_TO_DISABLE_ENTER_2_LOCATION)
    {
        bCanEnterToLand = false;
    }
    // boal <--
	bool tsunamiEncounterActive = false;
    if (bSeaTsunamiEncounter)
    {
        if (IsEntity(&Sea) && CheckAttribute(&Sea, "Tsunami.Active"))
            tsunamiEncounterActive = sti(Sea.Tsunami.Active);
        if (!tsunamiEncounterActive) bSeaTsunamiEncounter = false;
        else if (CheckAttribute(&Sea, "Tsunami.PlayerPassed") && sti(Sea.Tsunami.PlayerPassed))
            tsunamiEncounterActive = false;
    }
	bSeaStormMapOnlyLock = iStormLockSeconds > 0 && !bDisableMapEnter && !tsunamiEncounterActive;
	if (iStormLockSeconds || tsunamiEncounterActive)
	{
		bDisableMapEnter = true;
		bCanEnterToLand = false;
		bDisableSailTo = true;

		rCharacter.Ship.POS.Mode = SHIP_STORM;
	}

	// new music
	bool bMakeCurrentUpdate = bUpdatePosMode;
	if( iVicSoundTime<=0 && sti(rCharacter.Ship.POS.Mode) != iPrevShipPOSMode ) {
		bMakeCurrentUpdate = true;
	}
	if( bMakeCurrentUpdate )
	{
		KZ|MusicEventsOff();
		switch (sti(rCharacter.Ship.POS.Mode))
		{
			case SHIP_SAIL:
				if (!Whr_IsStorm()) 
				{ 
					seaAlarmed = false;
					if (iPrevShipPOSMode == SHIP_WAR)
					{
						if (!CustomMusicDir || KZ|Random("Action\Battle\Victory") == "")
							Ship_PlayVictory("music_ship_victory", 12500);
					}
					else
					{
						if (Whr_IsDay())
						{
							if (!CustomMusicDir || KZ|Random("&Sea\Day,Sea") == "")
								SetMusic("music_sea_day");
						}
						else
						{
							if (!CustomMusicDir || KZ|Random("&Sea\Night,Sea") == "")
								SetMusic("music_sea_night");
						}
					}
				}
				else
				{
					if (!CustomMusicDir || KZ|Random("Sea\Storm\End") == "")
						PlayStereoOGG("music_End_storm");
				}
			break;
			case SHIP_WAR:
				seaAlarmed = true;
				if (!CustomMusicDir || KZ|Random("&Action\Battle,Action") == "")
					SetMusic("music_sea_battle");
			break;
		}

		bUpdatePosMode = false;
	}

	// if quest disable enter 2 map
	if (bQuestDisableMapEnter) { bDisableMapEnter = true; }

	// Start abordage automatically
	if (bAbordageStartNow) 
	{ 
		ref rTargetCharacter = GetCharacter(iAbordageStartNowCharacter);
		if(GetRelation(sti(rCharacter.index), iAbordageStartNowCharacter) == RELATION_ENEMY)
		{
			if(LAi_IsDead(rCharacter) == false && LAi_IsDead(rTargetCharacter) == false)
			{
				iAbordageShipEnemyCharacter = iAbordageStartNowCharacter;
				Sea_AbordageLoad(SHIP_ABORDAGE, false); 
			}
		}
	}
}

void Ship_OnStrand()
{
	ref rCharacter = GetCharacter(GetEventData());
	bool bNewStrand = GetEventData();
	
	bool bPrevStrand = sti(rCharacter.Ship.Strand);
	if (bPrevStrand == bNewStrand) return;

	rCharacter.Ship.Strand = bNewStrand;

	// Ground support is not repeated impact. The contact event owns the
	// one-shot at the point of impact; resting on the shore has no loop.
	DeleteAttribute(rCharacter, "Ship.Strand.SndID");
}

// At most one delayed accent per sinking ship, in addition to the initial burst.
void Ship_DetonateSmall()
{
    ref rCharacter = GetCharacter(GetEventData());
    if (!bSeaActive || bSeaReloadStarted || bAbordageStarted || sti(InterfaceStates.Launched)) return;
    if (!CheckAttribute(rCharacter, "Ship.Sink.Speed.y") ||
        CheckAttribute(rCharacter, "Ship.Sink.AftershockSpent")) return;

    // Consume even if already underwater. Ship.Sink is cleared when the hull
    // is mounted again, so this is not a persistent character-level flag.
    rCharacter.Ship.Sink.AftershockSpent = true;
    if (!CheckAttribute(rCharacter, "Ship.Pos.y")) return;
    aref arCharShip; makearef(arCharShip, rCharacter.Ship);
    float x = stf(arCharShip.Pos.x);
    float y = stf(arCharShip.Pos.y);
    float z = stf(arCharShip.Pos.z);
    if (y <= -3.0) return;

    float x1 = (frnd() - 0.5) * stf(arCharShip.BoxSize.x);
    float z1 = (frnd() - 0.5) * stf(arCharShip.BoxSize.z);
    RotateAroundY(&x1, &z1, cos(stf(arCharShip.Ang.y)), sin(stf(arCharShip.Ang.y)));
    float y1 = 1.0 + y + frnd() * 3.0;
    Ship_BoomWithReport(x1 + x, y1, z1 + z, "ship_wreck_aftershock");
    CreateParticleSystem("blast_inv", x1 + x, y1, z1 + z, 0.0, 0.0, 0.0, 0);
}

void Ship_Turn180(ref rCharacter)
{
	//rCharacter.TmpPerks.Turn = true;
	//rCharacter.TmpPerks.Turn.Angle = PI;
	rCharacter.Tmp.SpeedRecall = 0; // чтоб пересчитался манёвр
}

// Big Boom on ship
void Ship_Detonate(ref rCharacter, bool bMakeSmallBoom, bool bMakeDead)
{
	if (!CheckAttribute(rCharacter, "Ship.Pos.x")) 
	{
		Trace("Ship_Detonate: Can't find Ship.Pos in character with id: " + rCharacter.id);
		return;
	}
	aref	arCharShip; makearef(arCharShip, rCharacter.Ship);
	
	float x = stf(arCharShip.Pos.x);
	float y = stf(arCharShip.Pos.y);
	float z = stf(arCharShip.Pos.z);

	int iMinBoom = MakeInt(Bring2Range(6.0, 2.0, 1.0, 7.0, stf(GetCharacterShipClass(rCharacter))));

	float bx = arCharShip.BoxSize.x;
	float by = arCharShip.BoxSize.y;
	float bz = arCharShip.BoxSize.z;

	float fCos = cos(stf(arCharShip.Ang.y));
	float fSin = sin(stf(arCharShip.Ang.y));

	bool isBoomAlready = false;
	int iMax = iMinBoom + rand(2); //fix
	for (int i=0; i<iMax; i++)
	{
		float x1, y1, z1;
		x1 = (frnd() - 0.5) * bx;
		z1 = (frnd() - 0.5) * bz;

		RotateAroundY(&x1, &z1, fCos, fSin);
		
		y1 = 1.0 + y + frnd() * 3.0;
		if(isBoomAlready == false)
		{
			Ship_Serious_Boom(x1 + x, y1, z1 + z);
		}
		isBoomAlready = true;
		CreateParticleSystem("blast_inv", x1 + x, y1, z1 + z, 0.0, 0.0, 0.0, 0);
	}
	if (bMakeDead) { ShipDead(sti(rCharacter.Index), KILL_BY_SPY, -1); }

	if (bMakeSmallBoom) { PostEvent(SHIP_DETONATE_SMALL, 600 + rand(1000), "l", sti(rCharacter.index)); } 
}

float AIShip_isPerksUse(string sPerk, float fOff, float fOn)
{
	if (sti(sPerk)) { return fOn; }
	return fOff;
}

float Ship_StormHandlingLoad(float beam, float sail, float skill, float hull)
{
    return (0.20 + 0.80*Clampf(beam)) * (0.30 + 0.70*Clampf(sail)*Clampf(sail)) *
        (1.0 - 0.65*Clampf(skill)) * (1.0 + 1.5*(1.0-Clampf(hull)));
}

float Ship_StormConditionFloor(float defence, float stormPerk, float maximum)
{
    return 0.20 + (maximum-0.20)*0.50*(Clampf(defence/0.35)+Clampf(stormPerk));
}

float Ship_StormWearDamage(float damage, float current, float floor)
{
    if (damage <= 0.0 || current <= floor) return 0.0;
    // Leave a rounding margin for the existing hull/sail damage adapters.
    return damage * Clampf(((current-floor)*0.9999)/damage);
}

// EVENT, calculate dynamic parameters for ship, one per second
void Ship_UpdateParameters()
{
	int		iCharacterIndex = GetEventData();
	ref		rCharacter = GetCharacter(iCharacterIndex);
	float	fSailState = GetEventData();
	
	bool	bDead = LAi_IsDead(rCharacter);
	//Log_Testinfo("Ship_UpdateParameters " + rCharacter.id);
	
	if(sti(rCharacter.ship.type) == SHIP_NOTUSED || bDead)   // super fix boal
	{
		return;
	}
    // рудимент bool	bStrand = sti(rCharacter.Ship.Strand);
	aref	arTmpPerks; makearef(arTmpPerks, rCharacter.TmpPerks);

	// update temporary skill storage
	Ship_UpdateTmpSkills(rCharacter);
	if (iCharacterIndex == nMainCharacterIndex) Whr_UpdateWeatherPosition();

	Cannon_RecalculateParameters(sti(rCharacter.index));

	// some of ship parameters
	aref	arCharShip; makearef(arCharShip, rCharacter.Ship);
	ref		rShip = GetRealShip(sti(arCharShip.Type));
	float fShipSpeedScale = 1.0;
	if (iArcadeSails == 1) fShipSpeedScale = 2.5;
	// The propulsion floor and MaxSpeedZ use the same engine speed units.
	rCharacter.Tmp.fShipSpeedIdeal = fShipSpeedScale * stf(rShip.SpeedRate);
	// TEMP-DIAG(sailing-floor): remove after 0.8-speed diagnosis.
	if (!CheckAttribute(rCharacter, "Tmp.FloorDiagIdeal") || stf(rCharacter.Tmp.FloorDiagIdeal) != stf(rCharacter.Tmp.fShipSpeedIdeal))
	{
		rCharacter.Tmp.FloorDiagIdeal = stf(rCharacter.Tmp.fShipSpeedIdeal);
		Trace("FLOORDIAG script char=" + rCharacter.id + " ideal=" + stf(rCharacter.Tmp.fShipSpeedIdeal));
	}

    float fShipSpeed, fShipTurnRate;
    
	// boal кэш оптимизация -->
	if (!CheckAttribute(rCharacter, "Tmp.SpeedRecall") || sti(rCharacter.Tmp.SpeedRecall) <= 0)
	{
		fShipSpeed    = FindShipSpeed(rCharacter);
		fShipTurnRate = FindShipTurnRate(rCharacter);
		
		rCharacter.Tmp.SpeedRecall   = 8 + rand(5);
		rCharacter.Tmp.fShipSpeed    = fShipSpeed;
		rCharacter.Tmp.fShipTurnRate = fShipTurnRate;
	}
	else
	{
		fShipSpeed    = stf(rCharacter.Tmp.fShipSpeed);
		fShipTurnRate = stf(rCharacter.Tmp.fShipTurnRate);
		
		rCharacter.Tmp.SpeedRecall   = sti(rCharacter.Tmp.SpeedRecall) - 1;
	}
    // boal кэш оптимизация <--
    
	// wind power
	float	fWindPower = Whr_GetWindSpeed() / WIND_NORMAL_POWER;	
	float	fWindDotShip = GetDotProduct(Whr_GetWindAngle(), stf(arCharShip.Ang.y));		// Wind.ay | Ship.ay
    // boal -->
	fShipSpeed = (fShipSpeed * fWindPower);  // boal крейсерская скорость до уменьшений при данном ветре.
	arCharShip.MaxSpeedZ = fShipSpeed; 
	//Log_info("1 = " + arCharShip.MaxSpeedZ);
	arCharShip.MaxSpeedZ = Sea_ApplyMaxSpeedZ(arCharShip, fWindDotShip); // учет парусов в др месте
	//Log_info("2 = " + arCharShip.MaxSpeedZ);
	// boal <--
	//  поднимем выше и закэшируем float fShipTurnRate = FindShipTurnRate(rCharacter);
	
	float fMaxSpeedY = stf(rShip.TurnRate) / Sea_TurnRateMagicNumber(); //boal

	float fTRFromSailState = 1.0;
	switch (MakeInt(fSailState * 2.0))
	{
		case 0: fTRFromSailState = 0.05; break;
		case 1: fTRFromSailState = 1.0; break;
		case 2: fTRFromSailState = 0.68; break;
	}
	// boal зависимость от скорости на манёвр -->
    float	fTRFromSpeed = 1.0;
    float fCurrentSpeedZ = stf(rCharacter.Ship.Speed.z);
	if (iCharacterIndex == GetMainCharacterIndex())
	{
        if (MOD_SKILL_ENEMY_RATE > 2) // халява и юнга - послабление)
        {
            if (iArcadeSails == 1)
        	{
               fTRFromSpeed = 1.0 - 0.5 * (1.0 - Clampf(fCurrentSpeedZ / fShipSpeed));
    		}
    		else
    		{
    		    fTRFromSpeed = 1.0 - 0.86 * (1.0 - Clampf(fCurrentSpeedZ / fShipSpeed));
    		}
        }
	}
	else
	{
		if (iArcadeSails == 1)
    	{
           fTRFromSpeed = 1.0 - (0.51 - MOD_SKILL_ENEMY_RATE*0.01) * (1.0 - Clampf(fCurrentSpeedZ / fShipSpeed));
		}
		else
		{
		    fTRFromSpeed = 1.0 - (0.87 - MOD_SKILL_ENEMY_RATE*0.01) * (1.0 - Clampf(fCurrentSpeedZ / fShipSpeed));
		}
	}
	// boal зависимость от скорости на манёвр <--
    if (fTRFromSpeed < 0.35) { fTRFromSpeed = 0.35; }
    float fTRResult = fMaxSpeedY * fShipTurnRate * fTRFromSailState * fTRFromSpeed;
    float fCurSP = stf(rCharacter.ship.sp);
    if (fCurSP <= 0.0)
    {
        fTRResult = fTRResult * 0.20;
    }
    else
    {
        if (fCurSP < 25.0)
        {
            float fSpRatio = fCurSP / 25.0;
            fTRResult = fTRResult * (0.20 + 0.80 * fSpRatio);
        }
    }
	// ===============
	// boal далее я всё закоментил, тк мешало работать коду от скорости, да и вообще сомнительно это для маневра.
	// VANO :: update fTRResult using rotate with wind direction
	//float fRotateSide = stf(arCharShip.speed.y);
	/*float fPrevWindDotShip = stf(arCharShip.WindDotShip);
	bool bShipTurnToWind = fWindDotShip >= fPrevWindDotShip;
	float fWindTurnMultiply = 1.0;
	if (bShipTurnToWind) 
		{ fWindTurnMultiply = Bring2Range(1.5, 1.0, 0.0, 1.0, abs(fWindDotShip)); }
	else 
		{ fWindTurnMultiply = Bring2Range(0.5, 1.0, 0.0, 1.0, abs(fWindDotShip)); }

	arCharShip.WindDotShip = fWindDotShip;
	//Trace("fWindTurnMultiply = " + fWindTurnMultiply);
	// ===============

	fTRResult = fWindTurnMultiply * Bring2Range(0.01, 1.0, 0.00001, 1.0, fTRResult);
	*/
	fTRResult = Bring2Range(0.02, 0.95, 0.00001, 1.0, fTRResult);
	arCharShip.MaxSpeedY =	fTRResult;

    // Apply arcade mode
	arCharShip.MaxSpeedZ = fShipSpeedScale * stf(arCharShip.MaxSpeedZ);
	if (iArcadeSails == 1)
	{
		arCharShip.MaxSpeedY = (2.0 * stf(arCharShip.MaxSpeedY));
	}
	//Log_Info("MaxSpeedY = "  + arCharShip.MaxSpeedY);
	// calculate immersion
	float	fLoad = Clampf(GetCargoLoad(rCharacter) / stf(rShip.Capacity));
	arCharShip.Immersion = (stf(rShip.SubSeaDependWeight) * fLoad); // это уровень погружения от веса

	// do damage if ship hull < 10%, sinking
	float fBaseSailHP = stf(rShip.SP);
	float fBaseShipHP = stf(rShip.HP);
	float fCurHP = stf(arCharShip.HP);
	if(fBaseShipHP < fCurHP)
	{
		fBaseShipHP = fCurHP;
	}
	if (bSeaActive && (fCurHP / fBaseShipHP < 0.09999))
	{
        float fLightRepair = AIShip_isPerksUse(arTmpPerks.LightRepair, 1.0, 0.0);
        // это спец атрибут по убиванию этой функции
        if (CheckAttribute(rCharacter, "SinkTenPercent") && !sti(rCharacter.SinkTenPercent)) { fLightRepair = 0.0; }
		float fSinkDamage = fLightRepair * (fBaseShipHP / 100.0) * 0.08;
		if (CheckAttribute(rCharacter, "Ship.LastBallCharacter")) 
		{ 
			Ship_ApplyHullHitpoints(rCharacter, fSinkDamage, KILL_BY_BALL, sti(rCharacter.Ship.LastBallCharacter));
		}
		else
		{
			Ship_ApplyHullHitpoints(rCharacter, fSinkDamage, KILL_BY_TOUCH, -1);
		}
		/*if(!CheckAttribute(rCharacter, "ship.flow")) // to_do
		{
			rCharacter.ship.flow = 0;
		}
		rCharacter.ship.flow = sti(rCharacter.ship.flow) + 1;
		*/
		if (iCharacterIndex == nMainCharacterIndex) 
		{ 
            // boal -->
			if(!IsPerkIntoList("sink"))
        	{
				if (rand(1) == 0)
				{
					PlaySound("Abandon_1");
				}
				else
				{
					PlaySound("Abandon_2");
				}
			}
			// boal <--
			AddPerkToActiveList("sink"); 
		}
	}
	else
	{
		if (iCharacterIndex == nMainCharacterIndex) { DelPerkFromActiveList("sink"); }
	}

	float fStormProfessional = AIShip_isPerksUse(arTmpPerks.StormProfessional, 1.0, 0.7);

    // boal fix defence ship in storm 11.05.05 -->
    if (CheckAttribute(rCharacter, "DontHitInStorm"))
    {
		fStormProfessional = 0;
	}
	// boal fix defence ship in storm 11.05.05 <--
	if (bSeaActive && !bAbordageStarted && IsEntity(&Sea))
	{
		float fTsunamiImpact = 0.0;
		float fTsunamiDamageFraction = 0.0;
		int iTsunamiCapsize = 0;
		float fTsunamiBeam = 0.0;
		SendMessage(&Sea, "laeeee", MSG_SEA_TSUNAMI_CONTACT, rCharacter, &fTsunamiImpact, &fTsunamiDamageFraction, &iTsunamiCapsize, &fTsunamiBeam);
		if (iTsunamiCapsize && fStormProfessional > 0.0 && !LAi_IsImmortal(rCharacter))
		{
			rCharacter.Ship.TsunamiCapsizeBeam = fTsunamiBeam;
			ShipDead(iCharacterIndex, KILL_BY_TOUCH, -1);
			DeleteAttribute(rCharacter, "Ship.TsunamiCapsizeBeam");
		}
		else
		{
			Ship_ApplyHullHitpoints(rCharacter, fBaseShipHP * Clampf(fTsunamiDamageFraction) * Clampf(fTsunamiImpact) * fStormProfessional, KILL_BY_TOUCH, -1);
		}
		if (LAi_IsDead(rCharacter)) return;
	}
	// do damage if storm or tornado
	if (bStorm && bSeaActive && !bAbordageStarted && IsEntity(&Sea))
	{
		float fWindAttack = 1.0 - abs(fWindDotShip);
		float fWaveAmplitude = 0.0;
		SendMessage(&Sea,"le",1464336400,&fWaveAmplitude);
		float fWeatherLoad = Clampf(Whr_NativeValue(3)) * Clampf((Whr_GetWindSpeed()-12.0)/23.0) * Clampf(fWaveAmplitude/5.0);
		float fHullCondition = Clampf(stf(arCharShip.HP)/fBaseShipHP);
		float fSails = Clampf(fSailState);
		float fHandlingLoad = Ship_StormHandlingLoad(fWindAttack,fSails,Clampf(stf(rCharacter.TmpSkill.Sailing)),fHullCondition);
		float fStormDefence = 0.0;
		if (sti(arTmpPerks.BasicBattleState)) fStormDefence = 0.15;
		if (sti(arTmpPerks.AdvancedBattleState)) fStormDefence = 0.25;
		if (sti(arTmpPerks.ShipDefenseProfessional)) fStormDefence = 0.35;
		float fHullFloor = Ship_StormConditionFloor(fStormDefence,stf(arTmpPerks.StormProfessional),0.80);
		float fSailFloor = Ship_StormConditionFloor(fStormDefence,stf(arTmpPerks.StormProfessional),0.70);
		// Protection and storm sailing bound ordinary wear; time cannot sink the ship.
		// Actual wind, waves and handling still determine how quickly wear accumulates.
		float fGustChance = fWeatherLoad * (0.02 + 0.10*fHandlingLoad);
		float fDamageHP = 0.0;
		if (fStormProfessional > 0.0 && frnd() < fGustChance)
		{
			fDamageHP = fBaseShipHP * fWeatherLoad * fStormProfessional * (0.004 + 0.010*fHandlingLoad);
			fDamageHP = Ship_StormWearDamage(fDamageHP,stf(arCharShip.HP),fHullFloor*fBaseShipHP);
			if (fDamageHP > 0.0) Ship_ApplyHullHitpoints(rCharacter,fDamageHP,KILL_BY_TOUCH,-1);
			float fSailCondition = Clampf(GetSailPercent(rCharacter)/100.0);
			float fDamageSP = fBaseSailHP * fWeatherLoad * fStormProfessional * fSails*fSails *
				(0.003 + 0.015*fHandlingLoad) * (1.0 + (1.0-fSailCondition));
			// MakeSailDmg amplifies damage for upgraded sails; cap its final debit.
			float fSailDamageScale = 1.0;
			if (CheckAttribute(rCharacter,"upgrades.sails")) fSailDamageScale += 0.05*(sti(rCharacter.upgrades.sails)-1);
			fDamageSP = Ship_StormWearDamage(fDamageSP*fSailDamageScale,stf(arCharShip.SP),fSailFloor*fBaseSailHP)/fSailDamageScale;
			if (fDamageSP > 0.0) MakeSailDmg(iCharacterIndex,fDamageSP);
		}

		// experience
		float fExp = (1.0 - fWindAttack) * (fBaseShipHP / 100.0) * 1.1 / (8 - GetCharacterShipClass(rCharacter));
		fExp = fExp / 10;
  		if (!bDead)
        {
            Ship_AddCharacterExp(rCharacter, MakeInt(fExp));
			// boal -->
            if (IsCompanion(rCharacter))
            {
               AddCharacterExpToSkill(rCharacter, "Sailing", fExp);
               ChangeCrewExp(rCharacter, "Sailors", 0.5);
            }
            // boal <--
        }

		// rotate impulse
  		float fRotate = stf(rCharacter.Ship.Tornado.Rotate.y) + (frnd() * 0.08 - 0.04);  //fix boal
		if (fRotate > 0.01)
		{
			fRotate = 0.01;
		}
		if (fRotate < -0.01)
		{
			fRotate = -0.01;
		}

		rCharacter.Ship.Tornado.Rotate.y = fRotate;  //fix boal
		arCharShip.Impulse.Rotate.y = fRotate;
	}

	if (bTornado && bSeaActive)
	{
		float fTornadoDistance = GetDistance2D(stf(Tornado.x), stf(Tornado.z), stf(arCharShip.Pos.x), stf(arCharShip.Pos.z));
		float fTornadoDamageMultiply = fStormProfessional * Bring2Range(1.0, 0.0, 0.0, 100.0, fTornadoDistance);

		// hull damage
		Ship_ApplyHullHitpoints(rCharacter, fTornadoDamageMultiply * (fBaseShipHP / 100.0) * 8.5, KILL_BY_TOUCH, -1);

		// sails damage
		switch (MakeInt(fSailState * 2.0))
		{
			case 0: 
				MakeSailDmg(iCharacterIndex, fTornadoDamageMultiply * (fBaseSailHP / 100.0) * 1.5);
			break;
			case 1: 
				MakeSailDmg(iCharacterIndex, fTornadoDamageMultiply * (fBaseSailHP / 100.0) * 4.5); 
			break;
			case 2: 
				MakeSailDmg(iCharacterIndex, fTornadoDamageMultiply * (fBaseSailHP / 100.0) * 8.5); 
			break;
		}
	}
	
	// Expirience log section
	if (iCharacterIndex == nMainCharacterIndex && bSeaActive)
	{
		fSeaExpTimer = fSeaExpTimer + 1.0;
		if (fSeaExpTimer >= 15.0 && bStorm)
		{
			if (!bDead)
			{ 
				//Ship_PrintExp(MakeInt(fSeaExp));
			}

			fSeaExpTimer = 0.0;
			fSeaExp = 0.0;
		}
	}

	// Recalculate Cargo Load if need
	if (CheckAttribute(rCharacter, "Ship.Cargo.RecalculateCargoLoad") && sti(rCharacter.Ship.Cargo.RecalculateCargoLoad))
	{
		if (rand(5) == 1)  // оптимизация, сильные тормоза
		{
			RecalculateCargoLoad(rCharacter);
			rCharacter.Ship.Cargo.RecalculateCargoLoad = 0;
		}
	}
    //  to_do не было в ПКМ -->
	if (bSeaLoaded && CheckAttribute(rCharacter, "SeaAI.Task.Target"))
	{
		if(sti(rCharacter.SeaAI.Task.Target) > 0)
		{
			ref rTargetCharacter = GetCharacter(sti(rCharacter.SeaAI.Task.Target));
			bool bSkipTarget = false;
			if(!CheckAttribute(rTargetCharacter, "location"))
			{
				bSkipTarget = true;
			}
			if(rTargetCharacter.location == "none")
			{
				bSkipTarget = true;
			}
			if(rTargetCharacter.location != rCharacter.location)
			{
				bSkipTarget = true;
			}
			if (!bSkipTarget)
			{
				float fDistance = Ship_GetDistance2D(rCharacter, rTargetCharacter);
				float fEnemyLeadership = stf(rTargetCharacter.TmpSkill.Leadership); 
				float fEnemyFencing = stf(rTargetCharacter.TmpSkill.Fencing); 
				float fEnemyCrewFencing = (0.1 + fEnemyLeadership + fEnemyFencing * stf(rCharacter.Ship.Crew.Quantity));
				float fOurLeadership = stf(rCharacter.TmpSkill.Leadership); 
				float fOurFencing = stf(rCharacter.TmpSkill.Fencing);
				float fOurCrewFencing = (0.1 + fOurLeadership + fOurFencing * stf(rTargetCharacter.Ship.Crew.Quantity));
				float fRatio = fEnemyCrewFencing / fOurCrewFencing;
				if (sti(rCharacter.nation) == PIRATE) 
				{ 
					fRatio = fRatio * 1.6; 
				}
				if (sti(rCharacter.rank) > sti(rTargetCharacter.rank)) 
				{ 
					fRatio = fRatio * 1.2; 
				}
				
				if (fRatio > 1.2 && CheckAttribute(rCharacter, "Tmp.fShipSpeed") && CheckAttribute(rTargetCharacter, "Tmp.fShipSpeed") && stf(rCharacter.Tmp.fShipSpeed) > (stf(rTargetCharacter.Tmp.fShipSpeed) / 1.5))
				{
					//ref rTargetCharacter = GetCharacter(sti(rCharacter.SeaAI.Task.Target));
					if(GetRelation(sti(rCharacter.index), sti(rTargetCharacter.index)) == RELATION_ENEMY)
					{
						Ship_SetTaskAbordage(SECONDARY_TASK, sti(rCharacter.index), sti(rTargetCharacter.index)); // fix PRIMARY_TASK
						rCharacter.Ship_SetTaskAbordage = true; // запомним, чтоб не сбивать
					}
				}
				else
				{
					DeleteAttribute(rCharacter, "Ship_SetTaskAbordage");
				}

				if (sti(rCharacter.SeaAI.Task) == AITASK_RUNAWAY)
				{
					/*Ship_SetSailState(sti(rCharacter.index), 1);

					//проверяем дистанцию и дальность стрельбы орудий противника
					//проверяем нашу скорость и скорость противника
					//делаем чек на лидершип
					//проверяем мораль команды
					//если набираем 2 или больше очков - выкидываем груз за борт.
					//выключаем фонари.
					Ship_SetLightsOff(rCharacter, 15.0, true, true, false);

					ref rCannon = GetCannonByType(sti(rTargetCharacter.Ship.Cannons.Type));
					float TargetRange = stf(rCannon.FireRange);
					int isDropGoods = 0;

					if(fDistance <= TargetRange)
					{
						isDropGoods = isDropGoods + 1;
					}
					
					float fOurSpeed = FindShipSpeed(rCharacter);
					float fEnemySpeed = FindShipSpeed(rTargetCharacter);

					if(fOurSpeed <= fEnemySpeed)
					{
						isDropGoods = isDropGoods + 1;
					}

					if(fOurLeadership < rand(12))
					{
						isDropGoods = isDropGoods + 1;
					}

					float fOurMorale = GetCharacterCrewMorale(rCharacter);
					if(fOurMorale < rand(99))
					{
						isDropGoods = isDropGoods + 1;
					}

					if(isDropGoods > 2)
					*/
					// бешенная оптимизация, если кто-то убегает -->
					Ship_SetSailState(sti(rCharacter.index), 1);  // to_do нужно проверять, может довольно одного раза или в ядре будет дурить
					if (sti(rCharacter.Ship.Lights) == 1)
					{
						Ship_SetLightsOff(rCharacter, 15.0, true, true, false);
					}
					if (sti(rCharacter.Ship.SP) > 50 && rand(100) > 80)  // не выкидывать, если не убежать, а то нет смысла брать приз
					{
						PostEvent(SHIP_DROP_GOOD, 1000, "a", rCharacter);
					}
					// сброс мины 09.07.07 boal -->
					if (sti(rCharacter.Ship.SP) < 60 && GetCargoGoods(rCharacter, GOOD_POWDER) >= MINE_POWDER*2 && rand(39) == 5)
					{
						SetMineFree(rCharacter, 1); 
					}
					// сброс мины <--
					// бешенная оптимизация, если кто-то убегает <--
				}
		        else
		        {
					if (sti(rCharacter.SeaAI.Task) == AITASK_ABORDAGE)
					{
						if (GetRelation(sti(rCharacter.index), sti(rTargetCharacter.index)) == RELATION_ENEMY)
						{
							if(LAi_IsDead(rCharacter) == false && LAi_IsDead(rTargetCharacter) == false)
							{
								if (sti(rTargetCharacter.index) == nMainCharacterIndex)
								{
									float fCharacterGrappling = stf(rCharacter.TmpSkill.Grappling);
									float fCharacterGrapplingPerk  = Ship_CalcGrapplingPerk(rCharacter);
									float fCharacterDistance = Ship_CalcMaxAbordageDistance(fCharacterGrappling, fCharacterGrapplingPerk);
									float fCharacterAngle = Ship_CalcMaxAbordageAngle(fCharacterGrappling);
									float fCharacterSpeed = Ship_CalcMaxAbordageSpeed(fCharacterGrappling);
		
									float fAng = 0.0;
									float fRelativeSpeed = stf(arCharShip.Speed.z);
		
									aref	arUpdate;
									makearef(arUpdate, rCharacter.SeaAI.Update);
									aref aShips;
									makearef(aShips, arUpdate.Ships);
									int iShipsNum = GetAttributesNum(aShips);
									for (int i=0; i<iShipsNum; i++)
									{
										aref aShip = GetAttributeN(aShips, i);
										ref rShipCharacter = GetCharacter(sti(aShip.idx)); 
										if(rShipCharacter.id == rTargetCharacter.id)
										{
											fRelativeSpeed = stf(aShip.RelativeSpeed);
											fAng = stf(aShip.d_ay);
										}
									}
									float fEnemyBoxSizeX = stf(rTargetCharacter.Ship.BoxSize.x) / 2.0;
									float fCharacterBoxSizeX = stf(rCharacter.Ship.BoxSize.x) / 2.0;
									float fAbordageDistance = fDistance - fEnemyBoxSizeX - fCharacterBoxSizeX;
							
									if (fAbordageDistance < fCharacterDistance && fAng < fCharacterAngle && fRelativeSpeed < fCharacterSpeed)
									{
										/*if (sti(rTargetCharacter.index) != nMainCharacterIndex)
										{
											CalculateAbordage(rCharacter);
										}
										else  */ // код К3 пошёл лесом, тк иначе случаи захвата очень редки
										//if (sti(rTargetCharacter.index) == nMainCharacterIndex)
										//{
										if (fRatio > 1.2)
										{
											iAbordageShipEnemyCharacter = sti(rCharacter.index);
											Sea_AbordageLoad(SHIP_ABORDAGE, false);
										}
										else
										{
											if (stf(rCharacter.ship.hp) > (stf(rTargetCharacter.ship.hp) / 2) || GetCrewQuantity(rCharacter) > GetCrewQuantity(rTargetCharacter)) //boal fix
											{
												Ship_SetTaskAttack(SECONDARY_TASK, sti(rCharacter.index), sti(rTargetCharacter.index));   //fix
											}
											else
											{
												Ship_SetTaskRunaway(SECONDARY_TASK,sti(rCharacter.index), sti(rCharacter.SeaAI.Task.Target));  //fix
											}
										}
										//}
									}
								} // if ГГ
							}
						}
					}
				} // else
			}
		}
	}
	// The local sailing mix already owns the player's spaced deck details.
	// Keep the legacy fallback if the mix could not initialize; neighboring
	// ships contribute occasional, quiet details instead of a wall of loops.
	if (iCharacterIndex == nMainCharacterIndex && Sound_IsVoice(SoundSailingWindID)) return;
	if (fSailState > 0.25 && rand(95) <= fSailState * 5.0)
		Ship_PlaySound3DComplex(rCharacter, "sails_ambient", fSailState * 0.23, 0.0, 0.0, 0.5);
	if (rand(10) == 1)
		Ship_PlaySound3DComplex(rCharacter, "squeak_sea"+sSeaSoundPostfix, 0.30, frnd() * 1.2 - 0.6, 0.0, frnd() * 1.6 - 0.8);
}

void Ship_SailsMoveSound()
{
	aref arCharacter = GetEventData();
	bool bMove = GetEventData();

	// update sounds :: SAILS - moving
	if (CheckAttribute(arCharacter, "Ship.Sounds") && sti(arCharacter.Ship.Sounds.SailsID) > 0) 
		{ Sound_SetVolume(sti(arCharacter.Ship.Sounds.SailsID), 0.75 * bMove); }
}

void Ship_PrintExp(int iExp)
{
	if (iExp <= 0) { return; }

	object oRes;
	string sExpQuantity = iExp;
	string sExpString = LanguageConvertString(iSeaSectionLang, "sea_exp_add");

	Event(PARSE_STRING, "asls", &oRes, sExpString, 1, sExpQuantity);

	Log_SetStringToLog(oRes.Str);
}

void Ship_TornadoDamage()
{
	float fTime = GetEventData();
	
	Tornado.x = GetEventData();
	Tornado.z = GetEventData();
}

void Ship_UpdateTmpSkills(ref rCharacter)
{
	///// с оптимизацией
	if (!CheckAttribute(rCharacter, "TmpSkillRecall") || sti(rCharacter.TmpSkillRecall) <= 0)
    {
        rCharacter.TmpSkill = "";

    	aref aTmpSkill; makearef(aTmpSkill, rCharacter.TmpSkill);

    	// calc skills for speed optimization
    	//aTmpSkill.Commerce = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_COMMERCE)) / SKILL_MAX;
    	aTmpSkill.Leadership = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_LEADERSHIP)) / SKILL_MAX;
    	aTmpSkill.Sneak     = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_SNEAK)) / SKILL_MAX;
    	aTmpSkill.Defence   = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_DEFENCE)) / SKILL_MAX;
    	aTmpSkill.Grappling = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_GRAPPLING)) / SKILL_MAX;
    	aTmpSkill.Sailing   = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_SAILING)) / SKILL_MAX;
    	aTmpSkill.Repair    = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_REPAIR)) / SKILL_MAX;
    	aTmpSkill.Fencing   = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_FENCING)) / SKILL_MAX;
    	aTmpSkill.Accuracy  = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_ACCURACY)) / SKILL_MAX;
    	aTmpSkill.Cannons   = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_CANNONS)) / SKILL_MAX;

        if (sti(rCharacter.index) == GetMainCharacterIndex())
        {
            if (SeaCameras.Camera == "SeaDeckCamera")
        	{
        		aTmpSkill.Accuracy = Clampf(stf(aTmpSkill.Accuracy) + 0.15); // было 0.4
        	}
        	//rCharacter.SystemInfo.GlobalMinEnemyDistance = stf(rCharacter.SystemInfo.LastMainMinEnemyDistance); // fix выхода на карту
        	if (rand(10) == 3)//boal fix отношений, редко обновляется дял профилактики
        	{
        	    DoQuestCheckDelay("NationUpdate", 1.0);
        	}
    	}
    	rCharacter.TmpSkillRecall = 25 + rand(49); // разное время - размазанный пересчет, а то все скопом всё равно //"60"; // считаем раз в минуту
    	// анализ погони
		if (GetNpcQuestPastTimeParam(rCharacter, "Add2SeaTime") > 55) // 2 дня Только у фантомов есть признак, остальные 0
		{
		    if (CheckAttribute(rCharacter, "SeaAI.Task") && rCharacter.SeaAI.Task != AITASK_RUNAWAY) // че б не было, всё равно может гнать за ГГ
	        {
	        	Ship_SetTaskRunaway(SECONDARY_TASK, sti(rCharacter.index), sti(pchar.index));
	        }
		}
	}
	else
	{
        rCharacter.TmpSkillRecall = sti(rCharacter.TmpSkillRecall) - 1;

        if (sti(rCharacter.index) == GetMainCharacterIndex())
    	{
            rCharacter.TmpSkill.Accuracy  = MakeFloat(GetSummonSkillFromName(rCharacter, SKILL_ACCURACY)) / SKILL_MAX;
            if (SeaCameras.Camera == "SeaDeckCamera")
            {
                rCharacter.TmpSkill.Accuracy = Clampf(stf(rCharacter.TmpSkill.Accuracy) + 0.15);
            }
    	}
	}
}

void Ship_UpdatePerks()
{
	int iCharacterIndex = GetEventData();
	ref rCharacter = GetCharacter(iCharacterIndex);

	//Trace("Ship_UpdatePerks: rCharacter.id = " + rCharacter.id);
	if (sti(rCharacter.ship.type) == SHIP_NOTUSED) return; // fix для смены корабля
	rCharacter.TmpPerks = "";
	aref aTmpPerks; makearef(aTmpPerks, rCharacter.TmpPerks);

	// calc perks for speed optimization
	//if (!CheckAttribute(rCharacter, "TmpPerks.Turn")) {	rCharacter.TmpPerks.Turn = 0; }
      // to_do
	aTmpPerks.StormProfessional	  	    = CheckOfficersPerk(rCharacter, "StormProfessional");
    aTmpPerks.FastReload				= CheckOfficersPerk(rCharacter, "FastReload");
	aTmpPerks.ImmediateReload			= CheckOfficersPerk(rCharacter, "ImmediateReload");
	aTmpPerks.HullDamageUp			 	= CheckOfficersPerk(rCharacter, "HullDamageUp");
	aTmpPerks.CrewDamageUp				= CheckOfficersPerk(rCharacter, "CrewDamageUp");
	aTmpPerks.CriticalShoot				= CheckOfficersPerk(rCharacter, "CriticalShoot");
	aTmpPerks.LongRangeShoot			= CheckOfficersPerk(rCharacter, "LongRangeShoot");
	aTmpPerks.CannonProfessional		= CheckOfficersPerk(rCharacter, "CannonProfessional");
	aTmpPerks.RakingFire			= CheckOfficersPerk(rCharacter, "RakingFire");
	aTmpPerks.HeatedShot			= CheckOfficersPerk(rCharacter, "HeatedShot");
	aTmpPerks.LongRangeGrappling		= CheckOfficersPerk(rCharacter, "LongRangeGrappling");
	aTmpPerks.GrapplingProfessional		= CheckOfficersPerk(rCharacter, "GrapplingProfessional");
	aTmpPerks.BasicBattleState			= CheckOfficersPerk(rCharacter, "BasicBattleState");
	aTmpPerks.AdvancedBattleState		= CheckOfficersPerk(rCharacter, "AdvancedBattleState");
	aTmpPerks.ShipDefenseProfessional	= CheckOfficersPerk(rCharacter, "ShipDefenseProfessional");
	aTmpPerks.ShipSpeedUp				= CheckOfficersPerk(rCharacter, "ShipSpeedUp");
	aTmpPerks.ShipTurnRateUp			= CheckOfficersPerk(rCharacter, "ShipTurnRateUp");
	aTmpPerks.SailingProfessional		= CheckOfficersPerk(rCharacter, "SailingProfessional");
	aTmpPerks.LightRepair				= CheckOfficersPerk(rCharacter, "LightRepair");
	// update main character if rCharacter is companion   - это было, но зачем?? (boal)
	if (iCharacterIndex != nMainCharacterIndex && IsCompanion(rCharacter))
	{
		Event("eSwitchPerks", "l", nMainCharacterIndex);
	}
}

void Ship_Lightning()
{
	if (!bSeaActive) { return; }

	float x = GetEventData();
	float y = GetEventData();
	float z = GetEventData();

	for (int i=0; i<iNumShips; i++)
	{
		ref rCharacter = GetCharacter(Ships[i]);
		aref arShipChar; makearef(arShipChar, rCharacter.Ship);

		float sx = stf(arShipChar.Pos.x);
		float sy = stf(arShipChar.Pos.y);
		float sz = stf(arShipChar.Pos.z);
		float bx = stf(arShipChar.BoxSize.x);
		float by = stf(arShipChar.BoxSize.y);
		float bz = stf(arShipChar.BoxSize.z);
		float fDist = GetDistance2D(x, z, sx, sz);
		float fMinLightningDist = 20.0 + bz / 1.5;
		if (fDist < fMinLightningDist)
		{
			int iMinBoom = MakeInt(Bring2Range(5.0, 2.0, 1.0, 7.0, stf(GetCharacterShipClass(rCharacter))));
			float fCos = cos(stf(arShipChar.Ang.y));
			float fSin = sin(stf(arShipChar.Ang.y));
			int iMax = iMinBoom + rand(2);
			for (int k=0; k<iMax; k++)
			{
				float dx = 0.6 * bx * (frnd() - 0.5);
				float dz = 0.7 * bz * (frnd() - 0.5);
				RotateAroundY(&dx, &dz, fCos, fSin);
				Ship_Serious_Boom(sx + dx, sy + 0.1 * by * frnd(), sz + dz);
			}

			Ship_ApplyHullHitpoints(rCharacter, iMinBoom * 40.0, KILL_BY_TOUCH, -1);
			Ship_ApplyCrewHitpoints(rCharacter, MakeFloat(rand(3)));

			int iNumFirePlaces = 0;
			SendMessage(rCharacter, "le", MSG_SHIP_GET_NUM_FIRE_PLACES, &iNumFirePlaces);
			
			float fFirePlaces = Bring2Range(1.0, 0.1, 0.0, fMinLightningDist, fDist);

			float fCurr = 0.0;
			float fTest = (1.0 - fFirePlaces) * iNumFirePlaces;
			for (int j=0; j<iNumFirePlaces; j++)
			{
				fCurr = fCurr + 1.0;
				if (fCurr < fTest) { continue; }
	
				fCurr = 0.0;
				int iRandStartTime = rand(10000);
				float fTotalFireTime = Ship_GetTotalFireTime(rCharacter);

				PostEvent(SHIP_ACTIVATE_FIRE_PLACE, iRandStartTime, "ialsfl", rCharacter, rCharacter, j, "ship_onfire", fTotalFireTime, -1);
			}
		}
	}
}

// Create a new ship for character  to_do del нигде не юзается
void Ship_CreateForCharacter(ref rCharacter, int iShipType, string sShipName)
{
	DeleteAttribute(rCharacter, "Ship");

	rCharacter.Ship.Type = iShipType;
	rCharacter.Ship.Name = sShipName;

	rCharacter.Ship.Cannons.Borts = "";
	rCharacter.Ship.Cannons.Charge.Type = GOOD_BOMBS;
	rCharacter.Ship.Ang.y = 0.0;
	rCharacter.Ship.Pos.x = 0.0;
	rCharacter.Ship.Pos.y = 0.0;
	rCharacter.Ship.Pos.z = 0.0;
	rCharacter.Ship.Speed.z = 0.0;

	SetBaseShipData(rCharacter);
}

void Ship_ClearImpulseStrength(ref rCharacter)
{
	aref arImpulse; makearef(arImpulse, rCharacter.Ship.Impulse);
	arImpulse.Rotate.x = 0.0;
	arImpulse.Rotate.y = 0.0;
	arImpulse.Rotate.z = 0.0;
	arImpulse.Speed.x = 0.0;
	arImpulse.Speed.y = 0.0;
	arImpulse.Speed.z = 0.0;

	rCharacter.Ship.Tornado.Rotate.y = 0.0;  // fix boal
}

void Ship_PrepareShipForLocation(ref rCharacter)
{
	Ship_ClearImpulseStrength(rCharacter);
}

//  далее новые методы, не было в ПКМ
void Ship_LoadShip()
{
	int iCharacterIndex = GetEventData();
	
	ref rCharacter = GetCharacter(iCharacterIndex);
	
	//Dev_Trace("Ship_LoadShip = " + iCharacterIndex + " id = " + rCharacter.id + " ship.type = " + rCharacter.ship.type + " IsDead = " + LAi_IsDead(rCharacter));

	//if (sti(rCharacter.ship.type) != SHIP_NOTUSED && !LAi_IsDead(rCharacter))
	if (sti(rCharacter.ship.type) != SHIP_NOTUSED)
	{
		Event("eSwitchPerks", "l", iCharacterIndex);
		Ship_EnsureListCapacity();
		Ships[iNumShips] = iCharacterIndex;
		Event(SHIP_UPDATE_PARAMETERS, "lf", iCharacterIndex, stf(rCharacter.Ship.Speed.z));		// Parameters      после создания корабля
		iNumShips++;
	}
}

void Ship_LoadShipActivateFirePlace()
{
	int iOurCharacterIndex = GetEventData();
	int iBallCharacterIndex = GetEventData();
	int iFirePlaceIndex = GetEventData();
	float fTotalFireTime = GetEventData();

	Dev_Trace("iBallCharacterIndex = " + iBallCharacterIndex);
	int iStartTime = 500;

	// The native Load path migrates saved active anchors once into FireState.
}

void SetTextureForShip(aref refBaseShip, aref rCharacter)
{
	if(!CheckAttribute(refBaseShip, "name"))
	{
		trace("SetTextureForShip(): ship " + refBaseShip.basetype + " have no name! NPCid = "+ rCharacter.id);
		if (MOD_BETTATESTMODE == "On") Log_Info("SetTextureForShip(): ship " + refBaseShip.basetype + " have no name! NPCid = "+ rCharacter.id);
		return;
	}

	string sPath = "ships\" + refBaseShip.name + "\";
	
	if(CheckAttribute(refBaseShip, "ship.Upgrades.hull"))  // boal 16/07/06 просто разные корпуса, без НПС
	{
		sPath = sPath + "hull" + refBaseShip.ship.upgrades.hull + "\";
	}
	
	SetTexturePath(0, sPath);
}

void DropGoodsToSea()
{
	aref rCharacter = GetEventData();

	ref rGood;
	string sGood;

	for (int i=GOOD_MEDICAMENT; i<GOOD_CULVERINE_32; i++)
	{
		sGood = Goods[i].name;

		if(CheckAttribute(rCharacter, "Ship.Cargo.Goods."+sGood))
		{
			int	iQuantity = sti(rCharacter.Ship.Cargo.Goods.(sGood));
			
			if(CheckAttribute(rCharacter, "Ship.Cargo.Goods."+sGood+".Lock")) continue; // залоченные товары не выкидывать !!!!! <-- ugeen fix
			
			if (iQuantity < 1 && rand(1) == 1) continue; 
			iQuantity = makeint(iQuantity/2 + rand(makeint(iQuantity/3)));   // выкидываем не все и не всегда, а то под ноль
			
			if (iQuantity < 1) continue; 
			
			RemoveCharacterGoods(rCharacter, i, iQuantity);

			iQuantity = iQuantity / sti(Goods[i].Units);

			if (iQuantity <= 1) 
			{ 
				continue; 
			}

			rCharacter.Ship.Cargo.Goods.(sGood) = 0;
            rCharacter.Ship.Cargo.RecalculateCargoLoad = true; // boal fix оптимизация
			//RecalculateCargoLoad(rCharacter);
            rCharacter.Tmp.SpeedRecall = 0; // чтоб пересчитались скорость и манёвр
            
			if (CheckAttribute(&Goods[i], "Swim")) 
			{ 
				int iSwimQuantity = makeint(iQuantity/3 + rand(makeint(iQuantity/3)) + rand(makeint(iQuantity/3)));

				if(iSwimQuantity < 1)
				{
					iSwimQuantity = 1;
				}
				float fTime = stf(Goods[i].Swim.Time);
				string sModel = Goods[i].Swim.Model;

				//trace ("sModel is " + sModel);

				fTime = fTime + (frnd() - 0.5) * fTime / 2.0;

				AISeaGoods_AddGood(rCharacter, sGood, sModel, fTime * 60.0, iSwimQuantity);
			}
			return;
		}
	}
}

int Ship_GetRunAwayPoint()
{
	aref arChar = GetEventData();
	float fX = GetEventData();
	float fZ = GetEventData();

	float fRadius = 10000.0;
	float fWindAngle = Whr_GetWindAngle();

	arChar.SeaAI.WindAngle = fWindAngle;
	arChar.SeaAI.RunAwayPnt.x = stf(arChar.Ship.Pos.x) + fRadius * sin(fWindAngle);
	arChar.SeaAI.RunAwayPnt.z = stf(arChar.Ship.Pos.z) + fRadius * cos(fWindAngle);

	return 0;
}

// boal -->
string GetShipSexWord(string _type, string _man, string _woman)
{
    if (_type == "Tartane" || _type == "Schooner" || _type == "Caravel" )
    {
        return _woman;
    }
    else
    {
        return _man;
    }
}
// boal 08.08.06 метод пересчета орудий на корабле  - доработал ядро
void Ship_ResearchCannons(ref aCharacter)
{
	if (bSeaLoaded)
	{
		SendMessage(&AISea, "la", AI_MESSAGE_RESEARCH_CANNONS, aCharacter);
		RefreshBattleInterface();
		Ship_ChangeCharge(aCharacter, sti(aCharacter.Ship.Cannons.Charge.Type));
	}
}
// boal 20.08.06 перерисовка флага -->
void Ship_FlagRefresh(ref rCharacter)
{
    if (bSeaLoaded)
	{
		SendMessage(rCharacter, "l", MSG_SHIP_FLAG_REFRESH);
	}
}

void EmptyFantom_DropGoodsToSea(ref rChar, int iFantomType)
{
	float fTime;
	string sGood, sModel;
	int iQty;
	if (iFantomType == ENCOUNTER_TYPE_BARREL && CheckAttribute(rChar, "GreatRecipeBarrel"))
    { GreatRecipe_SpawnBarrel(rChar, true); iFantomType = -1; }
	if(iFantomType == ENCOUNTER_TYPE_BARREL)
	{	
		int irand = drand(100);
		if(irand > 92) // делаем бум
		{
			AISeaGoods_AddGood_Special(rChar, "powder1", "barrel_treasure", 1500.0, 1); // нарвались на беспризорную мину
		}
		else
		{
			if(irand < 40) 
			{
				for (int i=GOOD_MEDICAMENT; i<GOOD_GOLD; i++)
				{
					sGood = Goods[i].name;
					if (rand(3) > 1) continue; 
					if (CheckAttribute(&Goods[i], "Swim")) 
					{
						iQty = rand(15) + 5; 
						fTime = stf(Goods[i].Swim.Time);
						sModel = Goods[i].Swim.Model;
						fTime = fTime + (frnd() - 0.5) * fTime / 2.0;

						AISeaGoods_AddGood_Special(rChar, sGood, sModel, fTime * 60.0, iQty);
					}	
				}
			}		
			AISeaGoods_AddGood_Special(rChar, "barrel_treasure", "barrel_treasure", 1500.0, 1);			
		}	
	}
	if(iFantomType == ENCOUNTER_TYPE_BOAT)
	{
		AISeaGoods_AddGood_Special(rChar, "unknown_boat", "lo_boat", 1500.0, 1);
	}
	SendMessage(&AISea, "la", AI_MESSAGE_CHARACTER_DEAD, rChar);
	SendMessage(&AISea, "la", AI_MESSAGE_CHARACTER_DEAD, rChar);
}

// evganat - выделил сокращение урона по команде в отдельную функцию
float GetCrewDamageReduction(ref chr)
{
	int iClass = GetCharacterShipClass(chr);
	float curHP = GetHullPercent(chr);
	float kDmg = 1.0;
	float lLim = 0.0;
	float rLim = 100.0;
	float kLim = 1.0;
	switch(iClass)
	{
		case 6:	lLim = 70.0;	rLim = 90.0;	kLim = 0.85;	break;
		case 5:	lLim = 65.0;	rLim = 85.0;	kLim = 0.75;	break;
		case 4:	lLim = 60.0;	rLim = 85.0;	kLim = 0.65;	break;
		case 3:	lLim = 55.0;	rLim = 80.0;	kLim = 0.55;	break;
		case 2:	lLim = 45.0;	rLim = 80.0;	kLim = 0.45;	break;
		case 1:	lLim = 35.0;	rLim = 75.0;	kLim = 0.35;	break;
	}
	kDmg = Bring2Range(1.0, kLim, lLim, rLim, curHP);
	return kDmg;
}
