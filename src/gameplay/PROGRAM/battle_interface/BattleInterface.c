#include "storm-engine\battle_interface\msg_control.h"
#include "storm-engine\sea_ai\script_defines.h"
#include "battle_interface\landinterface.c"
#include "battle_interface\ispyglass.c"
#include "battle_interface\reload_tables.c"
#include "battle_interface\utils.c"
#include "battle_interface\ActivePerksShow.c"
#include "battle_interface\WmInterface.c"

#define BI_ICONS_SHIPS_TEXTURE_NAME "battle_interface\icons.tga"

#define BI_ICONS_ST_NONE		0
#define BI_ICONS_ST_MYSHIPS		1
#define BI_ICONS_ST_COMMAND		2
#define BI_ICONS_ST_TARGETING		3

#define BI_ICONS_TEXTURE_COMMAND	0
#define BI_ICONS_TEXTURE_SHIP1		1
#define BI_ICONS_TEXTURE_ABILITY	2

#define FLAG_CMN		0	// общие флаги
#define FLAG_SHP		1	// адмиральские флаги
#define FLAG_FRT		2	// флаги для фортов и городских администраций
#define FLAG_MER		3	// торговые флаги
#define FLAG_WHT		4	// белые флаги
#define FLAG_QST		5	// квестовые флаги
#define FLAG_PER		6	// персональные флаги
#define	FLAG_PIR		7	// пиратские флаги

int bi_icons_ShowType;
int bi_icons_CommandMode;

int bi_idxSelectedPicture;

object BattleInterface;

bool bDisableSailTo = false;

bool bDisableMapEnter = false;

bool bReloadCanBe = false;
bool bMapEnter = false;
bool bSailTo=false;
bool bAttack=false;
bool bAbordage = false;
bool bDefend=false;

//speak interface
//bool bCanSpeak = false;
//bool bCanSneak = false;

bool bEnableIslandSailTo = false;

int BI_intRetValue;
int BI_phonkFlagVisual;
int BI_retComValue;
int BI_ChargeState[7];
float BI_g_fRetVal;

int BI_intNRetValue[8];

object BI_objRetValue;
object objShipPointer;
// boal -->
bool boal_soundOn = true;
// boal <--

int CurrentShip = 0;
int CurrentFlag = 0;
int ShipFlagsQuantity = -1;

#event_handler("evntRandomSailDmg","ProcessRandomSailDmg");
//#event_handler("NextDay","ProcessDayRepair");
#event_handler("GetSailTextureData","procGetSailTextureData");
#event_handler("EventMastFall","procMastFall");
#event_handler("evntGetSmallFlagData","procGetSmallFlagData");

#event_handler(SHIP_CREATE,"BI_CreateShip");
#event_handler("GetRiggingData","procGetRiggingData");
#event_handler("GetPhonkFlagVisual","procGetPhonkFlagVisual");

ref procGetPhonkFlagVisual()
{
	aref character = GetEventData();
	BI_phonkFlagVisual = 0;
	if (!CheckAttribute(character, "index")) return &BI_phonkFlagVisual;
	int index = sti(character.index);
	if (index < 0) return &BI_phonkFlagVisual;
	if (index == nMainCharacterIndex) BI_phonkFlagVisual = 1;
	for (int slot = 0; BI_phonkFlagVisual == 0 && slot < COMPANION_MAX; slot++)
	{
		if (GetCompanionIndex(&Characters[nMainCharacterIndex], slot) == index) BI_phonkFlagVisual = 1;
	}
	if (BI_phonkFlagVisual == 0 && IsEntity(&AISea))
	{
		int relation = RELATION_NEUTRAL;
		SendMessage(&AISea, "laae", AI_MESSAGE_GET_RELATION, &Characters[nMainCharacterIndex], &character, &relation);
		switch (relation)
		{
			case RELATION_FRIEND: BI_phonkFlagVisual = 4; break;
			case RELATION_ENEMY: BI_phonkFlagVisual = 2; break;
			case RELATION_NEUTRAL: BI_phonkFlagVisual = 3; break;
		}
	}
	return &BI_phonkFlagVisual;
}

void InitBattleInterface()
{
    SeaPhonk_InitControls();
    Darts_InitControls();
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.hk_charge5"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "hk_charge5", CI_GetKeyCode("KEY_5"), 0, true);
        MapControlToGroup("hk_charge5", "Sailing1Pers");
        MapControlToGroup("hk_charge5", "BattleInterfaceControls");
    }
    BI_MastRepairCancel();
	BI_InitializeCommands();
	bi_icons_CommandMode = 0;
	BattleInterface.comstate = 0;
	BattleInterface.SelCharacter = -1;
	bi_idxSelectedPicture = -1;
	BattleInterface.boardRadius = 50;
	BattleInterface.freeDistance = MIN_ENEMY_DISTANCE_TO_DISABLE_MAP_ENTER;

	SetParameterData();
		
	BattleInterface.blindSpeed = 0.003;
	BattleInterface.MaxWind = 30.0;
	BattleInterface.MaxShipSpeed = 20.0;
	if (iArcadeSails == 1) 
	{
		BattleInterface.ShipSpeedScaler = (1.0 / 2.5);
	} 
	else 
	{
		BattleInterface.ShipSpeedScaler = (1.0 / 1.0);
	}
	BattleInterface.ShowNavigator = InterfaceStates.BattleShow.Navigator;
	BattleInterface.ShowCommands = InterfaceStates.BattleShow.Command;
	BattleInterface.MainChrIndex = nMainCharacterIndex;
	CreateEntity(&BattleInterface,"battle_interface");
	DeleteAttribute(&BattleInterface,"CommandTextures");
	DeleteAttribute(&BattleInterface,"CommandShowParam");
	LayerAddObject(SEA_EXECUTE,&BattleInterface,-1);
	LayerAddObject(SEA_REALIZE,&BattleInterface,-1);
	
	SetEventHandler(SHIP_DELETE,"BI_DeleteShip",0);
	SetEventHandler(SHIP_DEAD,"BI_DeadShip",0);

	SetEventHandler("BI_CommandEndChecking","BI_CommandEndChecking",0);
	SetEventHandler("BI_LaunchCommand","BI_LaunchCommand",0);
	SetEventHandler("BI_GetChargeQuantity","BI_GetChargeQuantity",0);
	SetEventHandler("BI_SetPossibleCommands","BI_SetPossibleCommands",0);
	SetEventHandler("GetCurrentCharge","GetCurrentCharge",0);
	SetEventHandler("evntGetCharacterShipClass","biGetCharacterShipClass",0);
	SetEventHandler(BI_EVENT_SET_VISIBLE,"BI_CommandVisible",0);
	SetEventHandler(BI_EVENT_SET_SEA_STATE,"BI_SetSeaState",0);
	SetEventHandler(BI_EVENT_GET_DATA,"BI_GetData",0);
	SetEventHandler(BI_EVENT_CHECK_SHIPSTATE_SHOW,"BI_GetSSShow",0);
	SetEventHandler("evntGetLandData","BI_GetLandData",0);
	SetEventHandler(BI_EVENT_GET_FORT_RELATION,"BI_GetFortRelation",0);
	SetEventHandler(EVENT_CHANGE_COMPANIONS,"RefreshBattleInterface",0);
	SetEventHandler("BI_CallUpdateShip","BI_UpdateShip",0);
	SetEventHandler("frame","BI_Frame",1);
	SetEventHandler("evntPerkAgainUsable","BI_PerkAgainUsable",0);
	SetEventHandler("evntSetUsingAbility","procSetUsingAbility",0);
	SetEventHandler("evntCheckEnableLocator","procCheckEnableLocator",0);
	SetEventHandler("evntCheckEnableShip","procCheckEnableShip",0);
	SetEventHandler("evntGetSRollSpeed","procGetSRollSpeed",0);
	SetEventHandler("DoSailHole","ProcessSailDamage",0);
	SetEventHandler("DoLaserSailDamage","ProcessLaserSailDamage",0);
	SetEventHandler("evntBISelectShip","procBISelectShip",0);

	procLoadIntoNew(); // Проинитим таблицу активных перков
	SetEventHandler("Control Activation","BI_ProcessControlPress",0);

	CreateILogAndActions(LOG_FOR_SEA);
	Log_SetActiveAction("Nothing");
	ResetTimeScale(); // boal
	QT_Start("sea");
}

ref BI_GetFortRelation()
{
	BI_intRetValue = BI_RELATION_NEUTRAL;
	aref arLoc = GetEventData();
	int chrIdx = Fort_FindCharacter(AISea.Island,"reload",arLoc.name);
	if(chrIdx>=0)
	{
		switch( SeaAI_GetRelation(chrIdx,nMainCharacterIndex) )
		{
		case RELATION_FRIEND:	BI_intRetValue = BI_RELATION_FRIEND;	break;
		case RELATION_NEUTRAL:	BI_intRetValue = BI_RELATION_NEUTRAL;	break;
		case RELATION_ENEMY:	BI_intRetValue = BI_RELATION_ENEMY;		break;
		}
	}
	/*string sColony = arLoc.colonyname;
	if (BI_intRetValue == BI_RELATION_ENEMY || CheckForDeclineLoadToColony(sColony) == 1)
	{
		bCanSneak = true;
	}      */
	return &BI_intRetValue;
}

ref BI_GetSSShow()
{
	BI_intRetValue = false;
	int charIdx = GetEventData();
	switch( GetCharacterEquipByGroup(pchar, SPYGLASS_ITEM_TYPE) )
	{
	case CHEAP_SPYGLASS:	BI_intRetValue = false;	break;
	case COMMON_SPYGLASS:	BI_intRetValue = true;	break;
	case GOOD_SPYGLASS:		BI_intRetValue = true;	break;
	case SUPERIOR_SPYGLASS:	BI_intRetValue = true;	break;
	}
	return &BI_intRetValue;
}

void BI_CommandVisible()
{
	int visibleFlag = GetEventData();
	SendMessage(&BattleInterface,"ll",BI_SET_VISIBLE,visibleFlag);
}

int bi_nReloadTarget=-1;
bool biold_bCanEnterToLand = false;
bool biold_bAbordageShipCanBe = false;
bool biold_bAbordageFortCanBe = false;
bool biold_bReloadCanBe = false;
bool biold_bMapEnter = false;
bool bOldNotEnoughBalls = false;

void BI_Frame()
{
	bool bYesUpdateCommand = false;
	if(bNotEnoughBalls!=bOldNotEnoughBalls)
	{
		bOldNotEnoughBalls = bNotEnoughBalls;
		if(bNotEnoughBalls)
		{
			SendMessage(&BattleInterface,"ll",BI_MSG_NOT_ENOUGH_BALLS_FLAG,true);
		}
		else
		{
			SendMessage(&BattleInterface,"ll",BI_MSG_NOT_ENOUGH_BALLS_FLAG,false);
		}
	}

	if(biold_bAbordageShipCanBe!=bAbordageShipCanBe)
	{
		bYesUpdateCommand = true;
		biold_bAbordageShipCanBe = bAbordageShipCanBe;
	}
	if(biold_bAbordageFortCanBe!=bAbordageFortCanBe)
	{
		bYesUpdateCommand = true;
		biold_bAbordageFortCanBe = bAbordageFortCanBe;
	}
	if(biold_bCanEnterToLand!=bCanEnterToLand)
	{
		bYesUpdateCommand = true;
		biold_bCanEnterToLand = bCanEnterToLand;
	}
	if(biold_bReloadCanBe!=bReloadCanBe)
	{
		bYesUpdateCommand = true;
		biold_bReloadCanBe = bReloadCanBe;
	}
	if(biold_bMapEnter!=bMapEnter)
	{
		bYesUpdateCommand = true;
		biold_bMapEnter = bMapEnter;
	}

	if(bYesUpdateCommand)
	{
		BI_SetCommandMode(-1,-1,-1,-1);
	}

	if(bAbordageShipCanBe)
	{
		Log_SetActiveAction("Board");
		// boal -->
		if (boal_soundOn)
		{
		    boal_soundOn = false;
            PlaySound("Boarding_0");
		}
		// boal <--
		return;
	}
	if(bAbordageFortCanBe)
	{
		Log_SetActiveAction("LandTroops");
		// boal -->
		if (boal_soundOn)
		{
		    boal_soundOn = false;
            PlaySound("Abandon_0");
		}
		// boal <--
		return;
	}
	if(bReloadCanBe)
	{
		Log_SetActiveAction("Reload");
		return;
	}
	if(bCanEnterToLand)
	{
		Log_SetActiveAction("Moor");
		// boal -->
		if (boal_soundOn)
		{
		    boal_soundOn = false;
            PlaySound("AnchorDrop");
		}
		// boal <--
		return;
	}
	// boal -->
	boal_soundOn = true;
	// boal <--
	if(bMapEnter)
	{
		Log_SetActiveAction("Map");
		return;
	}
	Log_SetActiveAction("Nothing");
}

void StartBattleInterface()
{
	bi_nReloadTarget = -1;
	bi_icons_ShowType = BI_ICONS_ST_MYSHIPS;
	BI_SetCommandMode(BI_COMMODE_MY_SHIP_SELECT,-1,-1,-1);
	BI_SetIslandData();
	InterfaceSpyGlassInit(false);
	objShipPointer.textures.friend = "battle_interface\Frendly.tga";
	objShipPointer.textures.enemy = "battle_interface\Enemy.tga";
	CreateEntity(&objShipPointer,"shippointer");
	LayerAddObject(SEA_EXECUTE,&objShipPointer,222222);
	LayerAddObject(SEA_REALIZE,&objShipPointer,-1);
}

void RefreshBattleInterface()
{
	BI_SetCommandMode(0,-1,-1,-1);
	SendMessage(&BattleInterface,"l",BI_MSG_REFRESH);
	BI_SetCommandMode(BI_COMMODE_MY_SHIP_SELECT,-1,-1,-1);
}

void DeleteBattleInterface()
{
	QT_Stop();
    BI_MastRepairCancel();
    ResetTimeScale(); // boal
    
	Log_SetActiveAction("Nothing");
	InterfaceSpyGlassRelease();

    DeleteClass(&BattleInterface);
	DeleteClass(&objShipPointer);
	
	DelEventHandler(SHIP_DELETE, "BI_DeleteShip");
	DelEventHandler(SHIP_DEAD,"BI_DeadShip");
	DelEventHandler("BI_CommandEndChecking", "BI_CommandEndChecking");
	DelEventHandler("BI_LaunchCommand", "BI_LaunchCommand");
	DelEventHandler("BI_GetChargeQuantity","BI_GetChargeQuantity");
	DelEventHandler("BI_SetPossibleCommands","BI_SetPossibleCommands");
	DelEventHandler("GetCurrentCharge","GetCurrentCharge");
	DelEventHandler("evntGetCharacterShipClass","biGetCharacterShipClass");
	DelEventHandler(BI_EVENT_SET_VISIBLE,"BI_CommandVisible");
	DelEventHandler(BI_EVENT_SET_SEA_STATE,"BI_SetSeaState");
	DelEventHandler(BI_EVENT_GET_DATA,"BI_GetData");
	DelEventHandler(BI_EVENT_CHECK_SHIPSTATE_SHOW,"BI_GetSSShow");
	DelEventHandler("evntGetLandData","BI_GetLandData");
	DelEventHandler(BI_EVENT_GET_FORT_RELATION,"BI_GetFortRelation");
	DelEventHandler(EVENT_CHANGE_COMPANIONS,"RefreshBattleInterface");
	DelEventHandler("BI_CallUpdateShip","BI_UpdateShip");
	DelEventHandler("frame","BI_Frame");
	DelEventHandler("evntPerkAgainUsable","BI_PerkAgainUsable");
	DelEventHandler("evntSetUsingAbility","procSetUsingAbility");
	DelEventHandler("evntCheckEnableLocator","procCheckEnableLocator");
	DelEventHandler("evntCheckEnableShip","procCheckEnableShip");
	DelEventHandler("evntGetSRollSpeed","procGetSRollSpeed");
	DelEventHandler("Control Activation","BI_ProcessControlPress");
	DelEventHandler("DoSailHole","ProcessSailDamage");
	DelEventHandler("DoLaserSailDamage","ProcessLaserSailDamage");
	DelEventHandler("evntBISelectShip","procBISelectShip");

	// был сброс времени, выше поднял

	//DeleteClass(&BattleInterface);
	//DeleteClass(&objShipPointer);
}

ref BI_CommandEndChecking()
{
	BI_retComValue = 0;
	string comName = GetEventData();

	switch(comName)
	{
	// каюта
    case "BI_Cabin":
		BI_retComValue = 0;
		break;
    case "BI_Lanterns":
        BI_retComValue = 0;
        break;
	// выслать шлюпку для разговора --
	case "BI_Boat":
		BI_retComValue = BI_COMMODE_NEUTRAL_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT;
        BattleInterface.Commands.Boat.EffectRadius = DistanceToShipTalk;
		//--> eddy. снижаем радиус базара если взят квест мэра
		if (CheckAttribute(pchar, "GenQuest.DestroyPirate"))
		{
			BattleInterface.Commands.Boat.EffectRadius = 150;
		}
		//<-- eddy. снижаем радиус базара если взят квест мэра
		break;
	case "BI_MilitaryParley":
		BI_retComValue = 0;
		break;
	case "cancel":
		BI_retComValue = -1;
		break;
	case "BI_Moor":
		BI_retComValue = 0;
		break;
	case "BI_PortStore":
		BI_retComValue = 0;
		break;
	case "BI_PortShipyard":
		BI_retComValue = 0;
		break;
	case "BI_SailTo":
		int iIsland = FindIsland(pchar.location);
		if(iIsland > 0 && !sti(Islands[iIsland].reload_enable))
		{
			bEnableIslandSailTo	= false;
		}
		if(bEnableIslandSailTo) {
			BI_retComValue = BI_COMMODE_MY_SHIP_SELECT+BI_COMMODE_NEUTRAL_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT+BI_COMMODE_ENEMY_SHIP_SELECT+BI_COMMODE_FRIEND_FORT_SELECT+BI_COMMODE_NEUTRAL_FORT_SELECT+BI_COMMODE_ENEMY_FORT_SELECT+BI_COMMODE_DISEASED_TOWN+BI_COMMODE_NOTDISEASED_TOWN+BI_COMMODE_LAND_SELECT; //+BI_COMMODE_ALLLOCATOR_SELECT;
		} else {
			BI_retComValue = BI_COMMODE_MY_SHIP_SELECT+BI_COMMODE_NEUTRAL_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT+BI_COMMODE_ENEMY_SHIP_SELECT;//+BI_COMMODE_ALLLOCATOR_SELECT;
		}
		if (bBettaTestMode)
		{
		    BattleInterface.Commands.SailTo.EffectRadius	= 900000;
		}
  		else
  		{
			BattleInterface.Commands.SailTo.EffectRadius	= 5000; //boal

			//zagolski. наличие карт и радиус доплыть
			//BattleInterface.Commands.SailTo.EffectRadius = 3000 + 350*GetCharacterSPECIAL(pchar, "Perception");
			/*
			if (CheckMainHeroMap("map_barbados") && Islands[iIsland].id == "Barbados") 				break;
			if (CheckMainHeroMap("map_jam") && Islands[iIsland].id == "Jamaica") 					break;
			if (CheckMainHeroMap("map_puerto") && Islands[iIsland].id == "PuertoRico") 				break;

			bool bCubaAll = (Islands[iIsland].id == "Cuba1") || (Islands[iIsland].id == "Cuba2");
			if (CheckMainHeroMap("map_cuba") && bCubaAll) 								break;

			if (CheckMainHeroMap("map_Curacao") && Islands[iIsland].id == "Curacao") 				break;
			if (CheckMainHeroMap("map_TORTUGA") && Islands[iIsland].id == "Tortuga") 				break;
			if (CheckMainHeroMap("map_sm") && Islands[iIsland].id == "SentMartin") 					break;
			if (CheckMainHeroMap("map_trinidad") && Islands[iIsland].id == "Trinidad") 				break;
			if (CheckMainHeroMap("map_nevis") && Islands[iIsland].id == "Nevis") 					break;
			if (CheckMainHeroMap("map_antigua") && Islands[iIsland].id == "Antigua") 				break;
			if (CheckMainHeroMap("map_guad") && Islands[iIsland].id == "Guadeloupe") 				break;
			if (CheckMainHeroMap("map_martiniqua") && Islands[iIsland].id == "Martinique") 				break;

			bool bHispAll = (Islands[iIsland].id == "Hispaniola1") || (Islands[iIsland].id == "Hispaniola2");
			if (CheckMainHeroMap("map_hisp") && bHispAll) 								break;

			if (!CheckMainHeroMap("map_bermudas") && Islands[iIsland].id == "Bermudes") 				break;
			if (CheckMainHeroMap("map_dominica") && Islands[iIsland].id == "Dominica") 				break;
			if (CheckMainHeroMap("map_terks") && Islands[iIsland].id == "Terks") 					break;
			if (CheckMainHeroMap("map_cayman") && Islands[iIsland].id == "Caiman") 					break;
			if (CheckMainHeroMap("map_beliz") && Islands[iIsland].id == "Beliz") 					break;
			if (CheckMainHeroMap("map_santa") && Islands[iIsland].id == "SantaCatalina") 				break;

			bool bMain1 = (Islands[iIsland].id == "Cartahena") || (Islands[iIsland].id == "PortoBello");
			if (CheckMainHeroMap("map_maine_1") && bMain1) 								break;

			bool bMain2 = (Islands[iIsland].id == "Maracaibo") || (Islands[iIsland].id == "Cumana") || (Islands[iIsland].id == "Caracas");
			if (CheckMainHeroMap("map_maine_2") && bMain2) 								break;

			BattleInterface.Commands.SailTo.EffectRadius = (3000 + 300*GetCharacterSPECIAL(pchar, "Perception"))/4;
			*/
		}
		break;
	case "BI_Board":
		BI_retComValue = 0;
		break;
	case "BI_LandTroops":
		BI_retComValue = 0;
		break;
	case "BI_Map":
		BI_retComValue = 0;
		break;
	case "BI_Attack":
		BI_retComValue = BI_COMMODE_ENEMY_SHIP_SELECT+BI_COMMODE_ENEMY_FORT_SELECT+BI_COMMODE_ALLLOCATOR_SELECT;
        BattleInterface.Commands.Attack.EffectRadius	= 2000; //boal
		break;
	case "BI_Abordage":
		BI_retComValue = BI_COMMODE_ENEMY_SHIP_SELECT;
		BattleInterface.Commands.Abordage.EffectRadius	= 2000; //boal
		break;
	case "BI_Defend":
		BI_retComValue = BI_COMMODE_MY_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT+BI_COMMODE_FRIEND_FORT_SELECT+BI_COMMODE_ALLLOCATOR_SELECT;
		BattleInterface.Commands.Defend.EffectRadius	= 2000; //boal
		break;
	case "BI_SailAway":
		BI_retComValue = 0;
		break;
	case "BI_HeaveToDrift":
		BI_retComValue = 0;
		break;
	case "BI_Reload":
		BI_retComValue = 0;
		break;
	case "BI_Charge":
		BI_retComValue = BI_COMMODE_CANNON_CHARGE;
		break;
	case "BI_Speed":
		BI_retComValue = BI_COMMODE_USER_ICONS;
		break;
	case "BI_CompanionCommand":
		BI_retComValue = BI_COMMODE_MY_SHIP_SELECT+BI_COMMODE_ALLLOCATOR_SELECT;
		break;
		
	case "BI_Brander":
		BI_retComValue = BI_COMMODE_ENEMY_SHIP_SELECT+BI_COMMODE_ALLLOCATOR_SELECT;
		break;
	case "BI_ImmediateReload":
		BI_retComValue = 0;
		break;
	case "BI_LightRepair":
		BI_retComValue = 0;
		break;
	case "BI_InstantRepair":
		BI_retComValue = 0;
		break;
	case "BI_Turn180":
		BI_retComValue = 0;
		break;
		
	case "BI_Ability":
		BI_retComValue = BI_COMMODE_ABILITY_ICONS;
		break;

	case "BI_ImmDeath":
		BI_retComValue = BI_COMMODE_NEUTRAL_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT+BI_COMMODE_ENEMY_SHIP_SELECT+BI_COMMODE_FRIEND_FORT_SELECT+BI_COMMODE_NEUTRAL_FORT_SELECT+BI_COMMODE_ENEMY_FORT_SELECT;
		BattleInterface.Commands.ImmediateDeath.EffectRadius	= 900000;
	break;

	case "BI_InstantBoarding":
		BI_retComValue = BI_COMMODE_NEUTRAL_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT+BI_COMMODE_ENEMY_SHIP_SELECT;
	break;

	//speak interface
	/*case "BI_Speak":
		BI_retComValue = BI_COMMODE_NEUTRAL_SHIP_SELECT+BI_COMMODE_FRIEND_SHIP_SELECT+BI_COMMODE_ENEMY_SHIP_SELECT;
		BattleInterface.Commands.Speak.EffectRadius	= 300;
	break;*/
	
	/*case "BI_Sneak":
		BI_retComValue = BI_COMMODE_ENEMY_TOWN;
		BattleInterface.Commands.Sneak.EffectRadius	= 1000; //boal
	break;
	*/
	}

	return &BI_retComValue;
}

void BI_LaunchCommand()
{
	bool bOk;
	int charIdx = GetEventData();
	string commandName = GetEventData();
	int targetNum = GetEventData();
	string locName = GetEventData();
	ref chRef = GetCharacter(charIdx);
	if( LAi_IsDead(chRef) ) return;

	aref arFader;
	if( GetEntity(arFader,"fader") ) {return;}

	if(targetNum==-1 && locName=="cancel") {
		SendMessage(&BattleInterface,"ls",MSG_BATTLE_LAND_MAKE_COMMAND,"cancel");
		return;
	}
	if(commandName=="cancel") {
		SendMessage(&BattleInterface,"ls",MSG_BATTLE_LAND_MAKE_COMMAND,"cancel");
		return;
	}

	string alternativeCommand;
	if( CheckAttribute( &BattleInterface, "AbilityIcons."+commandName+".quest" ) )
	{
		alternativeCommand = commandName;
		commandName = "BI_UseItemAbilitie";
	}

	switch(commandName)
	{
    case "BI_FireMode":
        if (charIdx == GetMainCharacterIndex()) BI_ToggleFireMode();
        break;
    case "BI_MastRepair":
        BI_MastRepairOpen();
        break;
    case "BI_FireFighting":
        if (charIdx == GetMainCharacterIndex()) BI_ToggleFireFighting();
        break;
	case "BI_MilitaryParley":
		WdmMilitaryParleyCommand();
		break;
    case "BI_Cabin":
        Sea_CabinStartNow();
		break;
    case "BI_Lanterns":
        if (charIdx == GetMainCharacterIndex()) BI_ToggleLanterns();
        break;
	case "BI_Boat":
		// Warship 09.07.09 Мэри Селест
		// Второй раз на неё выслать шлюпку низя
		if(Characters[targetNum].id != "MaryCelesteCapitan" || PChar.QuestTemp.MaryCeleste != "OnDeck")
		{
			Sea_DeckBoatLoad(targetNum);
		}
		else
		{
			PlaySound("knock");
		}
    break;
	case "BI_Charge":
		int chargeType=GOOD_BALLS;
		switch(targetNum)
		{
		case 1:
			//Log_SetStringToLog("Cannonballs");
			PlaySound("ChargeBalls");
			chargeType=GOOD_BALLS;
			break;
		case 2:
			//Log_SetStringToLog("Grapes");
			LaunchInfoMessage(2); // сообщение о картечи
			PlaySound("ChargeGrapes");
			chargeType=GOOD_GRAPES;
			break;
		case 3:
			//Log_SetStringToLog("Knippels");
			PlaySound("ChargeKnippels");
			chargeType=GOOD_KNIPPELS;
			break;
		case 4:
			//Log_SetStringToLog("Bombs");
			PlaySound("ChargeBombs");
			chargeType=GOOD_BOMBS;
			break;
		case 5:
			PlaySound("ChargeBalls");
			chargeType=GOOD_DARTS;
			break;
		case 6:
			PlaySound("ChargeBombs");
			chargeType=GOOD_AIRBURST;
			break;
		}
		Ship_ChangeCharge(chRef, chargeType);
		// исходим из того, что приказы через команды дают токо ГГ и его офам, офы выбирают какой снаряд, поэтому команду запоминаем для них
		chRef.ShipCannonChargeType = chargeType;
		break;
	case "BI_Map":
		if (bMapEnter)  // boal не помню уже зачем, в ВМЛ было
        {
            //pchar.location = "";
			Sea_MapLoad();
        }
        else
        {
            Log_SetStringToLog("Выход на карту закрыт.");
        }
		break;
	case "BI_Moor":
		Sea_LandLoad();
		break;
	case "BI_PortStore":
		if (charIdx == GetMainCharacterIndex()) SeaPortService_Start(0);
		break;
	case "BI_PortShipyard":
		if (charIdx == GetMainCharacterIndex()) SeaPortService_Start(1);
		break;
	case "BI_Board":
		Sea_AbordageLoad(SHIP_ABORDAGE,true);
		break;
	case "BI_LandTroops":
		Sea_AbordageLoad(FORT_ABORDAGE,true);
		break;
	case "BI_SailAway":
		if (CheckAttribute(&characters[charIdx], "SeaAI.Task.Target"))  //fix
		{
			Ship_SetTaskRunAway(SECONDARY_TASK, charIdx, sti(characters[charIdx].SeaAI.Task.Target));
		}
		else
		{
			Ship_SetTaskRunAway(SECONDARY_TASK, charIdx, GetMainCharacterIndex()); // boal fix если вдруг нет, то от ГГ удаляться
		}
	break;
	case "BI_HeaveToDrift":
		Ship_SetTaskDrift(SECONDARY_TASK,charIdx);
		break;
	case "BI_Defend":
		Ship_SetTaskDefend(SECONDARY_TASK,charIdx,GetTargChrIndex(targetNum,locName));
		DeleteAttribute(chRef, "ShipCannonChargeType"); // флаг офов, чем пулять постоянно, ставится игроком командами, до след приказа Атака или конца снарядов
		break;
	case "BI_Attack":
		Ship_SetTaskAttack(SECONDARY_TASK,charIdx,GetTargChrIndex(targetNum,locName));
		DeleteAttribute(chRef, "ShipCannonChargeType"); // флаг офов, чем пулять постоянно, ставится игроком командами, до след приказа Атака или конца снарядов
	break;
	case "BI_Abordage":
		Ship_SetTaskAbordage(SECONDARY_TASK,charIdx,GetTargChrIndex(targetNum,locName));
	break;
	case "BI_Reload":
		if(bi_nReloadTarget!=-1)
		{
			LaunchTransferMain(chRef, GetCharacter(bi_nReloadTarget), "Transfer");
		}
		break;
	case "BI_SailTo":
		/*if(targetNum==-1)
		{ // приплыть в локатор с именем locName
			if( !IsEntity(&SailToFader) ) {SeaAI_SailToLocator(locName);}
		}
		else
		{ // догнать перса с индексом targetNum
			if( !IsEntity(&SailToFader) ) {SeaAI_SailToCharacter(targetNum);}
		} */
		// boal 09.02.2004 -->
	    if (bDisableMapEnter && !bBettaTestMode)
	    {
           PlaySound("knock");
	       break;
	    }
	    if (!CheckEnemyCompanionDistance2GoAway(false) && !bBettaTestMode)  // компаньон в беде
	    {
           PlaySound("knock");
	       break;
	    }
	    // boal 09.02.2004 <--
		if (targetNum == -1)
		{ // приплыть в локатор с именем locName
            bOk = true;

			if (MOD_SKILL_ENEMY_RATE >= 2 || bBettaTestMode)
            {
                targetNum = Fort_FindCharacter(AISea.Island,"reload",locName);
                if (targetNum == -1)
                {
                    // тут нужна проверка на город-враг ищем форт по порту
                    targetNum = Fort_FindCharacterByPort(AISea.Island, locName);
                }
            }
			if (targetNum >= 0)
			{
				if (GetNationRelation2MainCharacter(sti(Characters[targetNum].nation)) == RELATION_ENEMY && !CheckAttribute(&Characters[targetNum], "CanBeSailTo"))
				{
                  	if (sti(Characters[targetNum].Fort.Mode) == FORT_NORMAL)
					{
						bOk = false;
					}
				}
			}
			if (bOk)
   			{
    			if( !IsEntity(&SailToFader) ) {trace("SailToLocator : " + locName); SeaAI_SailToLocator(locName); }
			}
			else
			{
                PlaySound("knock");
			}
		}
		else
		{ // догнать перса с индексом targetNum
		    // boal плывем только к друзьям или спец персам (потопить пирата) -->
            if ((GetNationRelation2MainCharacter(sti(Characters[targetNum].nation)) != RELATION_ENEMY && SeaAI_GetRelation(targetNum, GetMainCharacterIndex()) != RELATION_ENEMY) || CheckAttribute(&Characters[targetNum], "CanBeSailTo"))
            {
			    if( !IsEntity(&SailToFader) ) {SeaAI_SailToCharacter(targetNum); }
			}
			else
			{
                PlaySound("knock");
			}
			// boal плывем только к друзьям или спец персам (потопить пирата) <--
		}
		break;
	case "BI_Speed":
		switch(locName)
		{
		case "sail_none":
			Ship_SetSailState(charIdx,0.0);
		break;
		case "sail_midi":
			Ship_SetSailState(charIdx,0.5);
		break;
		case "sail_fast":
			Ship_SetSailState(charIdx,1.0);
		break;
		}
		break;
	case "BI_CompanionCommand":
		BI_SetSpecCommandMode(BI_COMMODE_COMMAND_SELECT,-1,-1,targetNum,1);
		return;
		break;
	case "BI_ImmDeath":
		if(targetNum==-1)
		{ // смерть форта
			targetNum = Fort_FindCharacter(AISea.Island,"reload",locName);
			if(targetNum>=0)
			{
				Fort_SetAbordageMode(pchar, GetCharacter(targetNum));
			}
		}
		else
		{
			ShipDead(targetNum,KILL_BY_BALL,nMainCharacterIndex);
		}
		break;

	case "BI_InstantBoarding":
  		ActivateCharacterPerk(GetCharacter(charIdx),"InstantBoarding");
		CharacterPerkOff(GetCharacter(charIdx),"InstantBoarding");
		if( CheckSuccesfullBoard(GetCharacter(charIdx),GetCharacter(targetNum)) ) {
			Sea_AbordageStartNow(SHIP_ABORDAGE,targetNum,true,true);
		} else {
			Log_SetStringToLog( XI_ConvertString("failed to board") );
			Event("BI_LaunchCommand","lsls", charIdx, "BI_SailTo", targetNum, locName);
			return;
		}
		break;

	case "BI_Brander":
		//ActivateCharacterPerk(pchar,"Brander"); - многоразовый приказ
		Ship_SetTaskBrander(SECONDARY_TASK, charIdx, targetNum);
		break;
	case "BI_ImmediateReload":
		ActivateCharacterPerk(GetCharacter(charIdx),"ImmediateReload");
		break;
	case "BI_LightRepair":
		ActivateCharacterPerk(GetCharacter(charIdx),"LightRepair");
		ActivateSpecRepair(GetCharacter(charIdx),0);
		break;
	case "BI_InstantRepair":
		ActivateCharacterPerk(GetCharacter(charIdx),"InstantRepair");
		ActivateSpecRepair(GetCharacter(charIdx),1);
		break;
	case "BI_Turn180":
		ActivateCharacterPerk(GetCharacter(charIdx),"Turn180");
		Ship_Turn180(GetCharacter(charIdx));
		break;

	// items abilities
	case "BI_UseItemAbilitie":
		CompleteQuestName( BattleInterface.AbilityIcons.(alternativeCommand).quest, "");
	break;
	
	/*case "BI_Ability":
  		Event("evntSetUsingAbility","l", charIdx);
	break;*/
	}

	//BI_SetCommandMode(BI_COMMODE_MY_SHIP_SELECT,-1,-1,-1);
	BI_SetSpecCommandMode(BI_COMMODE_MY_SHIP_SELECT,-1,-1,-1, 0);
}

void BI_SetIslandData()
{
    if( !CheckAttribute(AISea,"Island"))
	{
		trace("BI_SetIslandData - has bug");
		return; // boal 26.03.04 fix
	}
	int isln = FindIsland(AISea.Island);
	if(isln==-1) return;

	ref atmp;
	atmp = GetIslandByIndex(isln);
	SendMessage(&BattleInterface,"la",BI_MSG_SET_ISLAND,atmp);
}

void BI_UpdateShip()
{
	int charIndex = GetEventData();
	AddShipToInterface(charIndex);
}

void BI_CreateShip()
{
	int charIndex = GetEventData();
	if(charIndex>=0) ClearActiveChrPerks(GetCharacter(charIndex));
	if( IsEntity(&BattleInterface) ) {
		AddShipToInterface(charIndex);
	}
}

void AddShipToInterface(int charIndex)
{
	if(charIndex==-1)
	{
		Trace("ERROR: Invalid character index for create ship");
		return;
	}
	ref chRef = GetCharacter(charIndex);
	int st = GetCharacterShipType(chRef);
	if( st==SHIP_NOTUSED )
	{
		Trace("WARNING!!! Character id = "+chRef.id+" hav`t ship.");
		return;
	}
	ref shipRef = GetRealShip(st);
	
	ref mainChRef = GetMainCharacter(); 
	int idx, i;
	
	if(CheckAttribute(chRef,"curshipnum")) 
	{
		idx = sti(chRef.curshipnum);
	}
	else
	{
		for(i = 0; i < GetArraySize(&Ships); i++)
		{
			if(Ships[i] == charIndex)
			{
				idx = i;
				chRef.curshipnum = i;
			}
		}
	}
	if (idx < 0) 
	{
		for(i = 0; i < 4; i++)
		{
			if (GetCompanionIndex(mainChRef, i) >= 0 && GetRemovable(GetCharacter(GetCompanionIndex(mainChRef, i))))
			{
				if (GetCompanionIndex(mainChRef, i) == charIndex) 
				{
					idx = i;
					chRef.curshipnum = i;
				}
			}
		}
	}
		
	int myShip = false;
	int shipRelation = BI_RELATION_NEUTRAL;
	switch( SeaAI_GetRelation(charIndex,nMainCharacterIndex) )
	{
	case RELATION_FRIEND:
		shipRelation = BI_RELATION_FRIEND;
		break;
	case RELATION_ENEMY:
		shipRelation = BI_RELATION_ENEMY;
		break;
	}

	for(i=0; i<COMPANION_MAX; i++)
	{
		if(GetCompanionIndex(pchar,i) == charIndex)
		{
			myShip = true;
		}
	}


	if( CharacterIsDead(chRef) )
	{
		if( !CheckAttribute(chRef,"ship.shipsink") || sti(chRef.ship.shipsink)==false )
			return;
	}

	/*if (myShip != true)
	{
		bCanSpeak = true;
	}*/
	//заглушка, убирающая интерфейс разговоров в море.
	//кому из аддонщиков будет интересно привести систему разговоров в норм - раскоментарьте
	//а у нас поставили сроки жесткие, програмеры в отпуске, и я банально не успеваю все оттестить
	//и поправить, ибо некоторые баги програмерские
	//для изьятия заглушки удалите нах следующую строчку
	//bCanSpeak = false;

	SendMessage(&BattleInterface,"llaall",BI_IN_CREATE_SHIP,charIndex,chRef,shipRef,myShip,shipRelation);
}

void BI_DeleteShip()
{
	int charIndex = GetEventData();
	if(charIndex==-1)
	{
		Trace("ERROR: Invalid character index");
		return;
	}
	if( IsCompanion(GetCharacter(charIndex)) )
	{
		RemoveCharacterCompanion(pchar,GetCharacter(charIndex));
	}
	DeleteAttribute(GetCharacter(charIndex),"ship.shipsink");
	DeleteAttribute(GetCharacter(charIndex),"curshipnum");
	RefreshBattleInterface();
}

void BI_DeadShip()
{
	int charIndex = GetEventData();
	if(charIndex==-1)
	{
		Trace("ERROR: Invalid character index");
		return;
	}
	if( IsCompanion(GetCharacter(charIndex)) )
	{
		// Hokkins: скроем весь интерфейс, если у ГГ нет компаньонов.
		if(GetCompanionQuantity(pchar) > 1)
		{
			RemoveCharacterCompanion(pchar,GetCharacter(charIndex));
		}
		else
		{
			ChangeShowIntarface();
		}
		if(CharacterIsDead(pchar) && GetCompanionQuantity(pchar) > 1) // Hokkins: так же скрываем интерфейс, если наш корабль потопили, но в эскадре есть корабли.
		{
			ChangeShowIntarface();
		}
	}
	Characters[charIndex].ship.shipsink = true;
	RefreshBattleInterface();
}

void BI_SetCommandMode(int commode, int texNum, int picNum, int chIdx)
{
	bi_icons_CommandMode = commode;
	SendMessage(&BattleInterface,"llllll",BI_IN_SET_COMMAND_MODE,commode,texNum,picNum,chIdx,-1);
}

void BI_SetSpecCommandMode(int commode, int texNum, int picNum, int chIdx, int comState)
{
	bi_icons_CommandMode = commode;
	SendMessage(&BattleInterface,"llllll",BI_IN_SET_COMMAND_MODE,commode,texNum,picNum,chIdx,comState);
}

void BI_SetPossibleCommands()
{
	int chIdx = GetEventData();
	int mainIdx = sti(pchar.index);

	if( chIdx<0 || CharacterIsDead(GetCharacter(chIdx)) )
	{
		aref aroot,arcur;
		makearef(aroot,BattleInterface.Commands);
		int q = GetAttributesNum(aroot);
		for(int i=0; i<q; i++)
		{
			arcur = GetAttributeN(aroot,i);
			arcur.enable = false;
		}
		//BattleInterface.Commands.Cancel.enable = true;
		return;
	}

	// для главного персонажа
	if(mainIdx==chIdx)
	{
		//speak interface
		BattleInterface.Commands.ImmediateDeath.enable	= bBettaTestMode; // boal cheat
		BattleInterface.Commands.InstantBoarding.enable	= bBettaTestMode; // boal cheat
		//BattleInterface.Commands.Speak.enable			= bCanSpeak;
		//BattleInterface.Commands.Sneak.enable			= bCanSneak;
		
		BattleInterface.Commands.Moor.enable			= bCanEnterToLand;
		BattleInterface.Commands.Board.enable			= bAbordageShipCanBe;
		BattleInterface.Commands.SailAway.enable		= false;
		BattleInterface.Commands.HeaveToDrift.enable	= false;
		BattleInterface.Commands.Charge.enable			= CheckAttribute(pchar,"Ship.Cannons.Charge.Type");
		BattleInterface.Commands.LandTroops.enable		= bAbordageFortCanBe;
		BattleInterface.Commands.Attack.enable			= false;
		BattleInterface.Commands.Defend.enable			= false;
		BattleInterface.Commands.Reload.enable			= bReloadCanBe;
		BattleInterface.Commands.Abordage.enable		= false;
		BattleInterface.Commands.SailTo.enable			= !bDisableSailTo && bSailTo;
		/*if( !bEnableIslandSailTo && iArcadeSailTo != 1)
		{
			BattleInterface.Commands.SailTo.enable		= false;
		}*/
		BattleInterface.Commands.Map.enable				= bMapEnter;
		BattleInterface.Commands.Speed.enable			= true;
		//BattleInterface.Commands.CCommand.enable		= GetCompanionQuantity(pchar)>1;
		//BattleInterface.Commands.Ability.enable			= true;
		//  проверка на 7 класс
		if (sti(RealShips[sti(pchar.Ship.Type)].BaseType) > SHIP_WAR_TARTANE)
        {
            BattleInterface.Commands.Cabin.enable		= true;
        }
        BattleInterface.Commands.Boat.enable           = true;
	}
	// для спутников
	else
	{
		BattleInterface.Commands.Moor.enable			= false;
		BattleInterface.Commands.Board.enable			= false;
		BattleInterface.Commands.SailAway.enable		= true;
		BattleInterface.Commands.HeaveToDrift.enable	= true;
		BattleInterface.Commands.Charge.enable			= CheckAttribute(GetCharacter(chIdx), "Ship.Cannons.Charge.Type"); // 1.2.4
		BattleInterface.Commands.LandTroops.enable		= false;
		BattleInterface.Commands.Attack.enable			= bAttack;
		BattleInterface.Commands.Abordage.enable		= bAbordage;
		BattleInterface.Commands.Defend.enable			= bDefend;
		BattleInterface.Commands.Reload.enable			= false;
		BattleInterface.Commands.SailTo.enable			= false;
		BattleInterface.Commands.Map.enable				= false;
		BattleInterface.Commands.Speed.enable			= false;
		//BattleInterface.Commands.CCommand.enable		= false;
		//BattleInterface.Commands.Ability.enable			= true;
		//BattleInterface.Commands.Speak.enable			= false;
		//BattleInterface.Commands.Sneak.enable			= false;
		BattleInterface.Commands.ImmediateDeath.enable  = false; // boal
		BattleInterface.Commands.InstantBoarding.enable  = false; // boal
		BattleInterface.Commands.Cabin.enable			= false;
        BattleInterface.Commands.Boat.enable			= false; //boal
	}
    WdmMilitaryParleyCommandRefresh(mainIdx, chIdx);
    Event("evntSetUsingAbility","l", chIdx);
    BI_MastRepairRefresh(mainIdx, chIdx);
    BI_FireModeRefresh(mainIdx, chIdx);
    BI_FireFightingRefresh(mainIdx, chIdx);
    BI_LanternsRefresh(mainIdx, chIdx);
    SeaPortService_Refresh(mainIdx, chIdx);
}

bool BI_LanternsLit()
{
    return CheckAttribute(pchar, "Ship.Lights") && sti(pchar.Ship.Lights) != 0;
}

void BI_LanternsRefresh(int mainIndex, int selectedIndex)
{
    BattleInterface.Commands.Lanterns.enable = selectedIndex == mainIndex &&
        bSeaActive && !bAbordageStarted && !LAi_IsDead(pchar);
    if (BI_LanternsLit())
        BattleInterface.Commands.Lanterns.note = "Погасить корабельные огни";
    else
        BattleInterface.Commands.Lanterns.note = "Зажечь корабельные огни";
}

void BI_ToggleLanterns()
{
    if (!bSeaActive || bAbordageStarted || LAi_IsDead(pchar)) return;
    bool turnOn = !BI_LanternsLit();
    if (turnOn == sti(Sea.Lights))
        DeleteAttribute(pchar, "Ship.LanternOverride");
    else
        pchar.Ship.LanternOverride = turnOn;
    Ship_SetLightsAndFlares(pchar);
    SendMessage(pchar, "ll", MSG_SHIP_LIGHTSRESET, sti(pchar.Ship.Lights));
    BI_LanternsRefresh(GetMainCharacterIndex(), GetMainCharacterIndex());
    RefreshBattleInterface();
}

void BI_FireFightingRefresh(int mainIndex, int selectedIndex)
{
    bool priority = CheckAttribute(pchar, "Ship.FireState.priority") &&
        sti(pchar.Ship.FireState.priority) == 1;
    bool burning = CheckAttribute(pchar, "Ship.FireState.active") &&
        stf(pchar.Ship.FireState.active) > 0.0;
    BattleInterface.Commands.FireFighting.enable = selectedIndex == mainIndex &&
        bSeaActive && !bAbordageStarted && !LAi_IsDead(pchar) && (burning || priority);
    if (priority)
        BattleInterface.Commands.FireFighting.note = "Вернуть расчёты к пушкам";
    else
        BattleInterface.Commands.FireFighting.note = "Тушить пожар: меньше людей у пушек";
}

void BI_ToggleFireFighting()
{
    if (!bSeaActive || bAbordageStarted || LAi_IsDead(pchar)) return;
    bool priority = CheckAttribute(pchar, "Ship.FireState.priority") &&
        sti(pchar.Ship.FireState.priority) == 1;
    if (!priority && (!CheckAttribute(pchar, "Ship.FireState.active") ||
        stf(pchar.Ship.FireState.active) <= 0.0)) return;
    pchar.Ship.FireState.priority = !priority;
    BI_FireFightingRefresh(GetMainCharacterIndex(), GetMainCharacterIndex());
    RefreshBattleInterface();
}

void BI_FireModeRefresh(int mainIndex, int selectedIndex)
{
    if (!CheckAttribute(pchar, "Ship.Cannons.FireMode")) pchar.Ship.Cannons.FireMode = 0;
    BattleInterface.Commands.FireMode.enable = selectedIndex == mainIndex &&
        CheckAttribute(pchar, "Ship.Cannons.Charge.Type") &&
        GetCaracterShipCannonsType(pchar) != CANNON_TYPE_NONECANNON;
    if (sti(pchar.Ship.Cannons.FireMode) == 1)
    {
        BattleInterface.Commands.FireMode.note = "Огонь: по одной";
        BattleInterface.Commands.FireMode.picNum = 0;
        BattleInterface.Commands.FireMode.selPicNum = 1;
    }
    else
    {
        BattleInterface.Commands.FireMode.note = "Огонь: залпом";
        BattleInterface.Commands.FireMode.picNum = 2;
        BattleInterface.Commands.FireMode.selPicNum = 3;
    }
}

void BI_ToggleFireMode()
{
    if (!CheckAttribute(pchar, "Ship.Cannons.Charge.Type") ||
        GetCaracterShipCannonsType(pchar) == CANNON_TYPE_NONECANNON) return;
    if (CheckAttribute(pchar, "Ship.Cannons.FireMode") && sti(pchar.Ship.Cannons.FireMode) == 1)
        pchar.Ship.Cannons.FireMode = 0;
    else
        pchar.Ship.Cannons.FireMode = 1;
    BI_FireModeRefresh(GetMainCharacterIndex(), GetMainCharacterIndex());
    RefreshBattleInterface();
}

void BI_InitializeCommands()
{
	int idLngFile = LanguageOpenFile("commands_name.txt");

	DeleteAttribute(&BattleInterface,"Commands");
	DeleteAttribute(&BattleInterface,"AbilityIcons");

	BattleInterface.Commands.Cancel.enable			= false;
	BattleInterface.Commands.Cancel.picNum			= 1;
	BattleInterface.Commands.Cancel.selPicNum		= 0;
	BattleInterface.Commands.Cancel.texNum			= 2;
	BattleInterface.Commands.Cancel.event			= "Cancel";
	BattleInterface.Commands.Cancel.note			= LanguageConvertString(idLngFile, "sea_Cancel");

	BattleInterface.Commands.Moor.enable			= false;
	BattleInterface.Commands.Moor.picNum			= 29;
	BattleInterface.Commands.Moor.selPicNum			= 13;
	BattleInterface.Commands.Moor.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Moor.event				= "BI_Moor";
	BattleInterface.Commands.Moor.note				= LanguageConvertString(idLngFile, "sea_Moor");
	BattleInterface.Commands.PortStore.enable = false;
	BattleInterface.Commands.PortStore.picNum = 16;
	BattleInterface.Commands.PortStore.selPicNum = 0;
	BattleInterface.Commands.PortStore.texNum = 7;
	BattleInterface.Commands.PortStore.event = "BI_PortStore";
	BattleInterface.Commands.PortStore.note = LanguageConvertString(idLngFile, "go_store");
	BattleInterface.Commands.PortShipyard.enable = false;
	BattleInterface.Commands.PortShipyard.picNum = 17;
	BattleInterface.Commands.PortShipyard.selPicNum = 1;
	BattleInterface.Commands.PortShipyard.texNum = 7;
	BattleInterface.Commands.PortShipyard.event = "BI_PortShipyard";
	BattleInterface.Commands.PortShipyard.note = LanguageConvertString(idLngFile, "go_shipyard");
	//
	BattleInterface.Commands.SailTo.enable			= false;
	BattleInterface.Commands.SailTo.picNum			= 16;
	BattleInterface.Commands.SailTo.selPicNum		= 0;
	BattleInterface.Commands.SailTo.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.SailTo.event			= "BI_SailTo";
	BattleInterface.Commands.SailTo.note			= LanguageConvertString(idLngFile, "sea_SailTo");
	//
	BattleInterface.Commands.Board.enable			= false;
	BattleInterface.Commands.Board.picNum			= 30;
	BattleInterface.Commands.Board.selPicNum		= 14;
	BattleInterface.Commands.Board.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Board.event			= "BI_Board";
	BattleInterface.Commands.Board.note				= LanguageConvertString(idLngFile, "sea_Board");
	//
	BattleInterface.Commands.LandTroops.enable		= false;
	BattleInterface.Commands.LandTroops.picNum		= 42;
	BattleInterface.Commands.LandTroops.selPicNum	= 45;
	BattleInterface.Commands.LandTroops.texNum		= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.LandTroops.event		= "BI_LandTroops";
	BattleInterface.Commands.LandTroops.note		= LanguageConvertString(idLngFile, "sea_LandTroops");
	//
	BattleInterface.Commands.Map.enable				= false;
	BattleInterface.Commands.Map.picNum				= 28;
	BattleInterface.Commands.Map.selPicNum			= 12;
	BattleInterface.Commands.Map.texNum				= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Map.event				= "BI_Map";
	BattleInterface.Commands.Map.note				= LanguageConvertString(idLngFile, "sea_Map");
	//
	BattleInterface.Commands.Attack.enable			= false;
	BattleInterface.Commands.Attack.picNum			= 49;
	BattleInterface.Commands.Attack.selPicNum		= 33;
	BattleInterface.Commands.Attack.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Attack.event			= "BI_Attack";
	BattleInterface.Commands.Attack.note			= LanguageConvertString(idLngFile, "sea_Attack");
	//
	BattleInterface.Commands.Abordage.enable		= false;
	BattleInterface.Commands.Abordage.picNum		= 30;
	BattleInterface.Commands.Abordage.selPicNum		= 14;
	BattleInterface.Commands.Abordage.texNum		= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Abordage.event			= "BI_Abordage";
	BattleInterface.Commands.Abordage.note			= LanguageConvertString(idLngFile, "sea_Abordage");
	//
	BattleInterface.Commands.Defend.enable			= false;
	BattleInterface.Commands.Defend.picNum			= 51;
	BattleInterface.Commands.Defend.selPicNum		= 35;
	BattleInterface.Commands.Defend.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Defend.event			= "BI_Defend";
	BattleInterface.Commands.Defend.note			= LanguageConvertString(idLngFile, "sea_Defend");
	//
	BattleInterface.Commands.SailAway.enable		= false;
	BattleInterface.Commands.SailAway.picNum		= 50;
	BattleInterface.Commands.SailAway.selPicNum		= 34;
	BattleInterface.Commands.SailAway.texNum		= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.SailAway.event			= "BI_SailAway";
	BattleInterface.Commands.SailAway.note			= LanguageConvertString(idLngFile, "sea_SailAway");
	//
	BattleInterface.Commands.HeaveToDrift.enable	= false;
	BattleInterface.Commands.HeaveToDrift.picNum	= 25;
	BattleInterface.Commands.HeaveToDrift.selPicNum	= 9;
	BattleInterface.Commands.HeaveToDrift.texNum	= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.HeaveToDrift.event		= "BI_HeaveToDrift";
	BattleInterface.Commands.HeaveToDrift.note		= LanguageConvertString(idLngFile, "sea_HeaveToDrift");
	//
	BattleInterface.Commands.Reload.enable			= false;
	BattleInterface.Commands.Reload.picNum			= 48;
	BattleInterface.Commands.Reload.selPicNum		= 32;
	BattleInterface.Commands.Reload.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Reload.event			= "BI_Reload";
	BattleInterface.Commands.Reload.note			= LanguageConvertString(idLngFile, "sea_Reload");
	//
	BattleInterface.Commands.Charge.enable			= false;
	BattleInterface.Commands.Charge.picNum			= 17;
	BattleInterface.Commands.Charge.selPicNum		= 1;
	BattleInterface.Commands.Charge.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Charge.event			= "BI_Charge";
	BattleInterface.Commands.Charge.note			= LanguageConvertString(idLngFile, "sea_Charge");

    BattleInterface.Commands.FireMode.enable = false;
    BattleInterface.Commands.FireMode.picNum = 2;
    BattleInterface.Commands.FireMode.selPicNum = 3;
    BattleInterface.Commands.FireMode.texNum = 6;
    BattleInterface.Commands.FireMode.event = "BI_FireMode";
    BI_FireModeRefresh(GetMainCharacterIndex(), -1);
	//
	BattleInterface.Commands.Speed.enable			= false;
	BattleInterface.Commands.Speed.picNum			= 22;
	BattleInterface.Commands.Speed.selPicNum		= 6;
	BattleInterface.Commands.Speed.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Speed.event			= "BI_Speed";
	BattleInterface.Commands.Speed.note				= LanguageConvertString(idLngFile, "sea_Speed");
	//
	/*BattleInterface.Commands.CCommand.enable		= false;
	BattleInterface.Commands.CCommand.picNum		= 22;
	BattleInterface.Commands.CCommand.selPicNum		= 30;
	BattleInterface.Commands.CCommand.texNum		= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.CCommand.event			= "BI_CompanionCommand";
	BattleInterface.Commands.CCommand.note			= LanguageConvertString(idLngFile, "sea_CCommand");*/
	//
	BattleInterface.Commands.Ability.enable			= false;
	BattleInterface.Commands.Ability.picNum			= 27;
	BattleInterface.Commands.Ability.selPicNum		= 11;
	BattleInterface.Commands.Ability.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Ability.event			= "BI_Ability";
	BattleInterface.Commands.Ability.note			= LanguageConvertString(idLngFile, "sea_Ability");
	//
	
	BattleInterface.Commands.Boat.enable	= false;
	BattleInterface.Commands.Boat.picNum	= 26;
	BattleInterface.Commands.Boat.selPicNum	= 10;
	BattleInterface.Commands.Boat.texNum	= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Boat.event	= "BI_Boat";
	BattleInterface.Commands.Boat.note	= "Выслать шлюпку";
	BattleInterface.Commands.MilitaryParley.enable = false;
	BattleInterface.Commands.MilitaryParley.picNum = BattleInterface.Commands.Boat.picNum;
	BattleInterface.Commands.MilitaryParley.selPicNum = BattleInterface.Commands.Boat.selPicNum;
	BattleInterface.Commands.MilitaryParley.texNum = BattleInterface.Commands.Boat.texNum;
	BattleInterface.Commands.MilitaryParley.event = "BI_MilitaryParley";
	BattleInterface.Commands.MilitaryParley.note = "Запросить переговоры";
	
	BattleInterface.Commands.Cabin.enable	= false;
	BattleInterface.Commands.Cabin.picNum	= 27;
	BattleInterface.Commands.Cabin.selPicNum	= 11;
	BattleInterface.Commands.Cabin.texNum	= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Cabin.event	= "BI_Cabin";
	BattleInterface.Commands.Cabin.note	    = "Каюта";

    BattleInterface.Commands.Lanterns.enable = false;
    BattleInterface.Commands.Lanterns.picNum = 76;
    BattleInterface.Commands.Lanterns.selPicNum = 77;
    BattleInterface.Commands.Lanterns.texNum = BI_ICONS_TEXTURE_COMMAND;
    BattleInterface.Commands.Lanterns.event = "BI_Lanterns";
    BI_LanternsRefresh(GetMainCharacterIndex(), -1);
	
	BattleInterface.Commands.ImmediateDeath.enable	= false;
	BattleInterface.Commands.ImmediateDeath.picNum	= 43;    // это чит
	BattleInterface.Commands.ImmediateDeath.selPicNum	= 43;
	BattleInterface.Commands.ImmediateDeath.texNum	= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.ImmediateDeath.event	= "BI_ImmDeath";
	BattleInterface.Commands.ImmediateDeath.note	= LanguageConvertString(idLngFile, "sea_ImmediateDeath");

	BattleInterface.Commands.Brander.enable			= false;
	BattleInterface.Commands.Brander.picNum			= 52;
	BattleInterface.Commands.Brander.selPicNum		= 36;
	BattleInterface.Commands.Brander.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Brander.event			= "BI_Brander";
    BattleInterface.Commands.Brander.note	= GetConvertStr("Brander", "AbilityDescribe.txt");
    
	BattleInterface.Commands.ImmediateReload.enable			= false;
	BattleInterface.Commands.ImmediateReload.picNum			= 53;
	BattleInterface.Commands.ImmediateReload.selPicNum		= 37;
	BattleInterface.Commands.ImmediateReload.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.ImmediateReload.event			= "BI_ImmediateReload";
    BattleInterface.Commands.ImmediateReload.note	= GetConvertStr("ImmediateReload", "AbilityDescribe.txt");
    
	BattleInterface.Commands.InstantBoarding.enable			= false;
	BattleInterface.Commands.InstantBoarding.picNum			= 30;   // это чит
	BattleInterface.Commands.InstantBoarding.selPicNum		= 14;
	BattleInterface.Commands.InstantBoarding.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.InstantBoarding.event			= "BI_InstantBoarding";
    BattleInterface.Commands.InstantBoarding.note	= GetConvertStr("InstantBoarding", "AbilityDescribe.txt");
    
    BattleInterface.Commands.MastRepair.enable = false;
    BattleInterface.Commands.MastRepair.picNum = 0;
    BattleInterface.Commands.MastRepair.selPicNum = 1;
    BattleInterface.Commands.MastRepair.texNum = 5;
    BattleInterface.Commands.MastRepair.event = "BI_MastRepair";
    BattleInterface.Commands.MastRepair.note = "Ремонт мачт";

    BattleInterface.Commands.FireFighting.enable = false;
    BattleInterface.Commands.FireFighting.picNum = 54;
    BattleInterface.Commands.FireFighting.selPicNum = 38;
    BattleInterface.Commands.FireFighting.texNum = BI_ICONS_TEXTURE_COMMAND;
    BattleInterface.Commands.FireFighting.event = "BI_FireFighting";
    BI_FireFightingRefresh(GetMainCharacterIndex(), -1);

	BattleInterface.Commands.LightRepair.enable			= false;
	BattleInterface.Commands.LightRepair.picNum			= 54;
	BattleInterface.Commands.LightRepair.selPicNum		= 38;
	BattleInterface.Commands.LightRepair.texNum			= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.LightRepair.event			= "BI_LightRepair";
	BattleInterface.Commands.LightRepair.note	= GetConvertStr("LightRepair", "AbilityDescribe.txt");
	
	BattleInterface.Commands.InstantRepair.enable		= false;
	BattleInterface.Commands.InstantRepair.picNum		= 55;
	BattleInterface.Commands.InstantRepair.selPicNum	= 39;
	BattleInterface.Commands.InstantRepair.texNum		= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.InstantRepair.event		= "BI_InstantRepair";
	BattleInterface.Commands.InstantRepair.note	= GetConvertStr("InstantRepair", "AbilityDescribe.txt");
	
	BattleInterface.Commands.Turn180.enable				= false;
	BattleInterface.Commands.Turn180.picNum				= 56;
	BattleInterface.Commands.Turn180.selPicNum			= 40;
	BattleInterface.Commands.Turn180.texNum				= BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.Commands.Turn180.event				= "BI_Turn180";
	BattleInterface.Commands.Turn180.note	= GetConvertStr("Turn180", "AbilityDescribe.txt");
	
	LanguageCloseFile(idLngFile);
}

ref BI_GetChargeQuantity()
{
	if (GetArraySize(&BI_ChargeState) < 7) SetArraySize(&BI_ChargeState, 7);
	int chIdx = GetEventData();
	ref chr = GetCharacter(chIdx);
	BI_ChargeState[0] = 6;
	BI_ChargeState[1] = GetCargoGoods(chr,GOOD_BALLS);
	BI_ChargeState[2] = GetCargoGoods(chr,GOOD_GRAPES);
	BI_ChargeState[3] = GetCargoGoods(chr,GOOD_KNIPPELS);
	BI_ChargeState[4] = GetCargoGoods(chr,GOOD_BOMBS);
	BI_ChargeState[5] = GetCargoGoods(chr,GOOD_DARTS);
	BI_ChargeState[6] = GetCargoGoods(chr,GOOD_AIRBURST);
	if (Cannon_HasUnlimitedAmmo(chr))
	{
		for (int i = 1; i <= BI_ChargeState[0]; i++) BI_ChargeState[i] = GetCannonsNum(chr);
	}

	return &BI_ChargeState;
}

ref GetCurrentCharge()
{
	BI_intNRetValue[0] = -1;
	BattleInterface.textinfo.NuclearMenuTitle.text = "";
	BattleInterface.textinfo.NuclearMenuMode.text = "";
	BattleInterface.textinfo.NuclearMenuPower.text = "";

	if( CheckAttribute(pchar,"Ship.Cannons.Charge.Type") )
	{
		switch(sti(pchar.Ship.Cannons.Charge.Type))
		{
		//korsar328: 1.12.2018 допишем в каждый кейс порох чтобы его значение менялось при выстреле, иначе будет лажа ---->
		case GOOD_BALLS:
			BI_intNRetValue[0] = 32;
			BattleInterface.textinfo.Ammo.text = XI_convertString("Balls") + ": " + sti(pchar.ship.cargo.goods.balls);
			BattleInterface.textinfo.Powder.text = XI_convertString("Powder") + ": " + sti(pchar.ship.cargo.goods.powder);
			break;
		case GOOD_GRAPES:
			BI_intNRetValue[0] = 35;
			BattleInterface.textinfo.Ammo.text = XI_convertString("Grapes") + ": " + sti(pchar.ship.cargo.goods.grapes);
			BattleInterface.textinfo.Powder.text = XI_convertString("Powder") + ": " + sti(pchar.ship.cargo.goods.powder);
			break;
		case GOOD_KNIPPELS:
			BI_intNRetValue[0] = 34;
			BattleInterface.textinfo.Ammo.text = XI_convertString("Knippels") + ": " + sti(pchar.ship.cargo.goods.knippels);
			BattleInterface.textinfo.Powder.text = XI_convertString("Powder") + ": " + sti(pchar.ship.cargo.goods.powder);
			break;
		case GOOD_BOMBS:
			BI_intNRetValue[0] = 33;
			BattleInterface.textinfo.Ammo.text = XI_convertString("Bombs") + ": " + sti(pchar.ship.cargo.goods.bombs);
			BattleInterface.textinfo.Powder.text = XI_convertString("Powder") + ": " + sti(pchar.ship.cargo.goods.powder);
		break;
		case GOOD_AIRBURST:
			BI_intNRetValue[0] = 40;
			BattleInterface.textinfo.Ammo.text = XI_convertString("Airburst") + ": " + GetCargoGoods(pchar, GOOD_AIRBURST);
			BattleInterface.textinfo.Powder.text = XI_convertString("Powder") + ": " + sti(pchar.ship.cargo.goods.powder);
		break;
		case GOOD_DARTS:
			BI_intNRetValue[0] = 43;
			BattleInterface.textinfo.Ammo.text = XI_convertString("Darts") + ": " + GetCargoGoods(pchar, GOOD_DARTS);
			BattleInterface.textinfo.Powder.text = XI_convertString("Powder") + ": " + sti(pchar.ship.cargo.goods.powder);
		break;
		// korsar328: <----
		}
	}

	if (SeaPhonk_IsActive())
	{
		BattleInterface.textinfo.Powder.text = "";
		if (CheckAttribute(&Sea, "Phonk.Weapon") && sti(Sea.Phonk.Weapon) == 7)
		{
			BI_intNRetValue[0] = -7;
			string missileName = SeaPhonk_MissileName(sti(Sea.Phonk.MissileType));
			if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && (sti(Sea.Phonk.MissileWarhead) == 1 || sti(Sea.Phonk.MissileWarhead) == 3))
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (осколочно-фугасная)";
			else if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && sti(Sea.Phonk.MissileWarhead) == 4)
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (зажигательная)";
			else if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && sti(Sea.Phonk.MissileWarhead) == PHONK_WARHEAD_THERMOBARIC)
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (термобарическая)";
			else if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && sti(Sea.Phonk.MissileWarhead) == PHONK_WARHEAD_TANDEM)
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (" + XI_ConvertString("PhonkFocusedImpactLower") + ")";
			else if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && sti(Sea.Phonk.MissileWarhead) == PHONK_WARHEAD_KINETIC)
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (кинетический лом)";
			else if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && sti(Sea.Phonk.MissileWarhead) == 2)
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (кассетная)";
			else if (CheckAttribute(&Sea,"Phonk.MissileWarhead") && sti(Sea.Phonk.MissileWarhead) == 5)
				BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (случайная)";
			else BattleInterface.textinfo.Ammo.text = "7: " + missileName + " (ядерная)";
			if (CheckAttribute(&Sea, "Phonk.NuclearRapid") && sti(Sea.Phonk.NuclearRapid))
				BattleInterface.textinfo.Powder.text = "Интервал: " + FloatToString(stf(Sea.Phonk.NuclearInterval), 1) + " с";
			else if (CheckAttribute(&Sea, "Phonk.NuclearChargeTier") && sti(Sea.Phonk.NuclearChargeTier) > 0)
				BattleInterface.textinfo.Powder.text = "Мощность: x" + sti(Sea.Phonk.NuclearChargeTier);
			else if (CheckAttribute(&Sea, "Phonk.NuclearReload"))
				BattleInterface.textinfo.Powder.text = "Перезарядка: " + FloatToString(stf(Sea.Phonk.NuclearReload), 1) + " с";
		}
		else if (CheckAttribute(&Sea, "Phonk.Weapon") && sti(Sea.Phonk.Weapon) == 6)
		{
			BI_intNRetValue[0] = -6;
			BattleInterface.textinfo.Ammo.text = "8: Боевой лазер";
			int laserRange = 3000;
			if (CheckAttribute(&Sea, "Phonk.MissileRange") && sti(Sea.Phonk.MissileRange) > 0)
				laserRange = sti(Sea.Phonk.MissileRange);
			if (CheckAttribute(&Sea, "Phonk.LaserContact") && sti(Sea.Phonk.LaserContact) != 0)
				BattleInterface.textinfo.Powder.text = "Излучение: распил цели";
			else if (CheckAttribute(&Sea, "Phonk.LaserActive") && sti(Sea.Phonk.LaserActive) != 0)
				BattleInterface.textinfo.Powder.text = "Излучение (" + laserRange + " м)";
			else
				BattleInterface.textinfo.Powder.text = "Дальность: " + laserRange + " м  [ЛКМ: луч]";
		}
		else if (CheckAttribute(&Sea, "Phonk.Weapon") && sti(Sea.Phonk.Weapon) == 8)
		{
			BI_intNRetValue[0] = -8;
			BattleInterface.textinfo.Ammo.text = "0: Гарпун";
			int harpoonCount = 0;
			if (CheckAttribute(&Sea, "Phonk.HarpoonCount")) harpoonCount = sti(Sea.Phonk.HarpoonCount);
			if (harpoonCount > 0)
				BattleInterface.textinfo.Powder.text = "Тросов: " + harpoonCount + "  [V: тянуть, C: сброс]";
			else
				BattleInterface.textinfo.Powder.text = "Готов к выстрелу";
		}
		else if (CheckAttribute(pchar, "Ship.Cannons.Charge.Type"))
		{
			ref phonkGood = GetGoodByType(sti(pchar.Ship.Cannons.Charge.Type));
			BattleInterface.textinfo.Ammo.text = XI_convertString(phonkGood.name) + ": без ограничений";
		}
	}

	float fState = Ship_GetSailState(pchar);
	if( fState < 0.33 ) {
		BI_intNRetValue[1] = 20;
	} else {
		if( fState < 0.66 ) {
			BI_intNRetValue[1] = 19;
		} else {
			BI_intNRetValue[1] = 18;
		}
	}

	BI_intNRetValue[2] = 61;

	return &BI_intNRetValue;
}

ref biGetCharacterShipClass()
{
	int nChrIdx = GetEventData();
	BI_intRetValue = 1;
	if( nChrIdx>=0 && nChrIdx<TOTAL_CHARACTERS ) {
		BI_intRetValue = GetCharacterShipClass( &Characters[nChrIdx] );
	}
	return &BI_intRetValue;
}

void BI_SetSeaState()
{
	bool bTmp;
	bSailTo = GetEventData();
	bTmp = GetEventData();
	bMapEnter = GetEventData();
	bAttack = GetEventData();
	bAbordage = bAttack;

	bDefend = GetEventData();
	bReloadCanBe = GetEventData();
	bi_nReloadTarget = GetEventData();
	// Native bMap only checks hostile proximity; the fleet policy may clear it.
	if (bSeaTravelSuperiority && !bDisableMapEnter) bMapEnter = true;
	bEnableIslandSailTo = bMapEnter;
	if(bDisableMapEnter)	bMapEnter = false;

	// boal хрен вам убираем - нужное это делов в игре bReloadCanBe = 0;//убираем перегруз товара кроме как через меню.
}

void SetShipPictureDataByShipTypeName(string sType)
{
	switch(sType)
	{
		// 7-й КЛАСС	(6 кораблей)	
	case "Barkas":				BI_intNRetValue[0] = 0+0*16;	BI_intNRetValue[1] = 0+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Баркас
	case "Tartane":				BI_intNRetValue[0] = 2+0*16;	BI_intNRetValue[1] = 2+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тартана
	case "Liuto":				BI_intNRetValue[0] = 4+0*16;	BI_intNRetValue[1] = 4+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Леудо		
	case "WarTartane":			BI_intNRetValue[0] = 6+0*16;	BI_intNRetValue[1] = 6+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Дау
    case "Feluca":				BI_intNRetValue[0] = 8+0*16;	BI_intNRetValue[1] = 8+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Фелюка
	case "Bilancetta":			BI_intNRetValue[0] = 10+0*16;	BI_intNRetValue[1] = 10+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тартана
	// 6-й КЛАСС	(5 кораблей)
    case "Lugger":				BI_intNRetValue[0] = 12+0*16;	BI_intNRetValue[1] = 12+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Люггер
	case "Lugger_w":			BI_intNRetValue[0] = 14+0*16;	BI_intNRetValue[1] = 14+0*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тяж. Люггер
	case "Sloop":				BI_intNRetValue[0] = 0+1*16;	BI_intNRetValue[1] = 0+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	//  Шлюп
	case "Sloop_w":				BI_intNRetValue[0] = 2+1*16;	BI_intNRetValue[1] = 2+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Воен. Шлюп
	case "Cutter":				BI_intNRetValue[0] = 4+1*16;	BI_intNRetValue[1] = 4+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Куттер
	// 5-й КЛАСС	(5 кораблей)
	case "Schooner":			BI_intNRetValue[0] = 6+1*16;	BI_intNRetValue[1] = 6+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Шхуна
	case "Schooner_w":			BI_intNRetValue[0] = 8+1*16;	BI_intNRetValue[1] = 8+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Воен. Шхуна
	case "Barque":				BI_intNRetValue[0] = 10+1*16;	BI_intNRetValue[1] = 10+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Барк
	case "Barque_w":			BI_intNRetValue[0] = 12+1*16;	BI_intNRetValue[1] = 12+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Усил. Барк
	case "Xebek_l":				BI_intNRetValue[0] = 14+1*16;	BI_intNRetValue[1] = 14+1*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Щебека
	// 4-й КЛАСС	(9 кораблей)
	case "Barkentine":			BI_intNRetValue[0] = 0+2*16;	BI_intNRetValue[1] = 0+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Баркентина
	case "Brigantine":			BI_intNRetValue[0] = 2+2*16;	BI_intNRetValue[1] = 2+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// ВБригантина
	case "Shnyava":				BI_intNRetValue[0] = 4+2*16;	BI_intNRetValue[1] = 4+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Шнява
	case "Fleut":				BI_intNRetValue[0] = 6+2*16;	BI_intNRetValue[1] = 6+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Флейт
	case "Brig_l":				BI_intNRetValue[0] = 8+2*16;	BI_intNRetValue[1] = 8+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Бриг
	case "Brig":				BI_intNRetValue[0] = 10+2*16;	BI_intNRetValue[1] = 10+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Бриг
	case "Caravel":				BI_intNRetValue[0] = 12+2*16;	BI_intNRetValue[1] = 12+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тор. Каравелла
	case "Caravel_w":			BI_intNRetValue[0] = 14+2*16;	BI_intNRetValue[1] = 14+2*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Воен.Каравелла
	case "Galeon_l":			BI_intNRetValue[0] = 0+3*16;	BI_intNRetValue[1] = 0+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Галеон
	// 3-й КЛАСС	(6 кораблей)
	case "Pinnace":				BI_intNRetValue[0] = 2+3*16;	BI_intNRetValue[1] = 2+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Пинас
	case "Caracca":				BI_intNRetValue[0] = 4+3*16;	BI_intNRetValue[1] = 4+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Каракка
	case "Corvette_l":			BI_intNRetValue[0] = 6+3*16;	BI_intNRetValue[1] = 6+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Корвет
	case "Corvette":			BI_intNRetValue[0] = 8+3*16;	BI_intNRetValue[1] = 8+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Корвет
	case "Polacre":				BI_intNRetValue[0] = 10+3*16;	BI_intNRetValue[1] = 10+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Полакр
	case "Galeon":				BI_intNRetValue[0] = 12+3*16;	BI_intNRetValue[1] = 12+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Галеон
	// 2-й КЛАСС	(4 кораблей)
	case "EastIndiaMan":		BI_intNRetValue[0] = 14+3*16;	BI_intNRetValue[1] = 14+3*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Ост-индец
	case "Galeon_h":			BI_intNRetValue[0] = 0+4*16;	BI_intNRetValue[1] = 0+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тяж. Галеон
	case "Frigate":				BI_intNRetValue[0] = 2+4*16;	BI_intNRetValue[1] = 2+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Фрегат
	case "Frigate_h":			BI_intNRetValue[0] = 4+4*16;	BI_intNRetValue[1] = 4+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тяж. Фрегат
	// 1-й КЛАСС	(4 кораблей)
	case "Lineship":			BI_intNRetValue[0] = 6+4*16;	BI_intNRetValue[1] = 6+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Военный
	case "Warship":				BI_intNRetValue[0] = 8+4*16;	BI_intNRetValue[1] = 8+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Линейный
	case "Battleship":			BI_intNRetValue[0] = 10+4*16;	BI_intNRetValue[1] = 10+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Боевой
	case "Manowar":				BI_intNRetValue[0] = 12+4*16;	BI_intNRetValue[1] = 12+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Мановар
	// Квестовые Корабли	(4 кораблей)
	case "SoleyRu":				BI_intNRetValue[0] = 14+4*16;	BI_intNRetValue[1] = 14+4*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Кор. Мановар Солей Руаяль
	case "Santisima":			BI_intNRetValue[0] = 0+5*16;	BI_intNRetValue[1] = 0+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Бы	стрый мановар
	case "BrigQeen":			BI_intNRetValue[0] = 2+5*16;	BI_intNRetValue[1] = 2+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Быстрая Бригантина Стрела
	case "BrigSW":				BI_intNRetValue[0] = 4+5*16;	BI_intNRetValue[1] = 4+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тяж. Бриг Морской Волк
	case "XebekVML":			BI_intNRetValue[0] = 6+5*16;	BI_intNRetValue[1] = 6+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Щебека Синяя Птица
	case "Corvette_quest":		BI_intNRetValue[0] = 8+5*16;	BI_intNRetValue[1] = 8+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тяж. Корвет Пес Войны
	case "Corvette_quest_o":	BI_intNRetValue[0] = 10+5*16;	BI_intNRetValue[1] = 10+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Корвет Пес Войны
	case "ArabellaShip":		BI_intNRetValue[0] = 12+5*16;	BI_intNRetValue[1] = 12+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Фрегат Арабелла - Синко Льягас
	case "FrigateQueen":		BI_intNRetValue[0] = 14+5*16;	BI_intNRetValue[1] = 14+5*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Быстрый Фрегат Королева
	case "Flyingdutchman":		BI_intNRetValue[0] = 0+6*16;	BI_intNRetValue[1] = 0+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Прокл. Корабль Призрак
	case "Flyingdutchman_o":	BI_intNRetValue[0] = 2+6*16;	BI_intNRetValue[1] = 2+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Летучий Голландец
	case "LuggerQuest":			BI_intNRetValue[0] = 4+6*16;	BI_intNRetValue[1] = 4+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Курьерский Люггер 
	case "Polacre_q":			BI_intNRetValue[0] = 6+6*16;	BI_intNRetValue[1] = 6+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Тяж. Полакр Призрак Тени
	//case "ArabellaShip_o":	BI_intNRetValue[0] = 8+6*16;	BI_intNRetValue[1] = 8+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Лег. Фрегат Арабелла - Синко Льягас
	case "Veinard":				BI_intNRetValue[0] = 10+6*16;	BI_intNRetValue[1] = 10+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Быстрый Шлюп - Вейнард
	case "Frigate_M":			BI_intNRetValue[0] = 12+6*16;	BI_intNRetValue[1] = 12+6*16 + 1;	BI_intNRetValue[2] = BI_ICONS_TEXTURE_SHIP1;	break;	// Быстрый Шлюп - Вейнард
	}
	BI_intNRetValue[3] = false;
}

void SetShipPictureDataByShipType(int st)
{
	if(st>=0 && st<SHIP_TYPES_QUANTITY)
	{
		SetShipPictureDataByShipTypeName( ShipsTypes[st].name );
	}
}

ref BI_GetData()
{
	int dataType = GetEventData();
	int chrIdx;
	ref chRef;

	switch(dataType)
	{
	// Получаем номер картинки корабля
	case BIDT_SHIPPICTURE:
		chRef = GetCharacter(GetEventData());
		if( CharacterIsDead(chRef) )
		{
			BI_intNRetValue[0] = 65;
			BI_intNRetValue[1] = 64; // выбранная черепушка
			BI_intNRetValue[2] = BI_ICONS_TEXTURE_COMMAND;
			BI_intNRetValue[3] = true;
			break;
		}
		int st = sti(chRef.Ship.Type);
		if (!CheckAttribute(&RealShips[st], "basetype")) Log_TestInfo("BIDT_SHIPPICTURE нет basetype у корабля НПС ID=" + chRef.id);
		st = sti(RealShips[st].basetype);
		SetShipPictureDataByShipType( st );
		break;

	case BIDT_GERALD_DATA:
		{
			chrIdx = GetEventData();
			if(chrIdx<0) break;
			chRef = GetCharacter(chrIdx);
			BI_intNRetValue[0] = 8;
			switch( SeaAI_GetRelation(chrIdx,nMainCharacterIndex) )
			{
				case RELATION_FRIEND:	
					BI_intNRetValue[1] = 7; 
				break;
				case RELATION_NEUTRAL:	
					BI_intNRetValue[1] = -1; 
				break;
				case RELATION_ENEMY:	
					BI_intNRetValue[1] = 6; 
				break;
			}
			BI_intNRetValue[2] = 8;
			switch( sti(chRef.nation) )
			{
				//case SMUGGLER:
				//	BI_intNRetValue[3] = 1;
				//break;
				case ENGLAND:		
					BI_intNRetValue[3] = 3; 
				break;
				case FRANCE:		
					BI_intNRetValue[3] = 2; 
				break;
				case SPAIN:			
					BI_intNRetValue[3] = 0; 
				break;
				case HOLLAND:		
					BI_intNRetValue[3] = 4; 
				break;
				case PIRATE:		
					BI_intNRetValue[3] = 5; 
				break;
			}

		}
		break;
	}
	return &BI_intNRetValue;
}

void SetParameterData()
{
	float fHtRatio = stf(Render.screen_y) / screenscaling;
	
	int idLngFile = LanguageOpenFile("commands_name.txt");
	
	BattleInterface.CommandTextures.list.t0.name = "battle_interface\list_icons.tga.tx";
	BattleInterface.CommandTextures.list.t0.xsize = 16;
	BattleInterface.CommandTextures.list.t0.ysize = 8;

	BattleInterface.CommandTextures.list.t1.name = "battle_interface\ship_icons1.tga";
	BattleInterface.CommandTextures.list.t1.xsize = 16;
	BattleInterface.CommandTextures.list.t1.ysize = 16;

	BattleInterface.CommandTextures.list.t2.name = "battle_interface\cancel.tga.tx";
	BattleInterface.CommandTextures.list.t2.xsize = 2;
	BattleInterface.CommandTextures.list.t2.ysize = 1;

	BattleInterface.CommandTextures.list.t3.name = "battle_interface\small_nations.tga.tx";
	BattleInterface.CommandTextures.list.t3.xsize = 8;
	BattleInterface.CommandTextures.list.t3.ysize = 1;

	BattleInterface.CommandTextures.list.t4.name = "battle_interface\LandCommands.tga.tx";
	BattleInterface.CommandTextures.list.t4.xsize = 16;
	BattleInterface.CommandTextures.list.t4.ysize = 4;

    BattleInterface.CommandTextures.list.t5.name = "battle_interface\mast_repair.tga.tx";
    BattleInterface.CommandTextures.list.t5.xsize = 2;
    BattleInterface.CommandTextures.list.t5.ysize = 1;

    BattleInterface.CommandTextures.list.t6.name = "battle_interface\fire_mode.tga.tx";
    BattleInterface.CommandTextures.list.t6.xsize = 2;
    BattleInterface.CommandTextures.list.t6.ysize = 2;

    BattleInterface.CommandTextures.list.t7.name = "battle_interface\LandTarget_SLB.tga.tx";
    BattleInterface.CommandTextures.list.t7.xsize = 16;
    BattleInterface.CommandTextures.list.t7.ysize = 2;

	BattleInterface.charge.charge1.picNum = 19; // balls
	BattleInterface.charge.charge1.selPicNum = 3;
	BattleInterface.charge.charge2.picNum = 18; // grapes
	BattleInterface.charge.charge2.selPicNum = 2;
	BattleInterface.charge.charge3.picNum = 21; // "Knippels"
	BattleInterface.charge.charge3.selPicNum = 5;
	BattleInterface.charge.charge4.picNum = 20; // bombs
	BattleInterface.charge.charge4.selPicNum = 4;
	BattleInterface.charge.charge5.picNum = 74;
	BattleInterface.charge.charge5.selPicNum = 75;
	BattleInterface.charge.charge5.note = XI_convertString("Darts");
	BattleInterface.charge.charge6.picNum = 72;
	BattleInterface.charge.charge6.selPicNum = 73;
	BattleInterface.charge.charge6.note = XI_convertString("Airburst");

	BattleInterface.CommandTextures.ChargeTexNum = 0;
	BattleInterface.CommandTextures.CommandTexNum = 0;

	BattleInterface.CommandShowParam.maxShowQuantity = 10;
	BattleInterface.CommandShowParam.iconDistance = makeint(4 * fHtRatio);
	BattleInterface.CommandShowParam.iconWidth = RecalculateHIcon(makeint(64 * fHtRatio));
	BattleInterface.CommandShowParam.iconHeight = RecalculateVIcon(makeint(64 * fHtRatio));
	BattleInterface.CommandShowParam.leftIconsOffset = sti(showWindow.left)+RecalculateHIcon(makeint(16 * fHtRatio));
	BattleInterface.CommandShowParam.downIconsOffset = sti(showWindow.bottom)-RecalculateVIcon(makeint(80 * fHtRatio));
	BattleInterface.CommandShowParam.buttonWidth = RecalculateHIcon(makeint(8 * fHtRatio));
	BattleInterface.CommandShowParam.buttonHeight = RecalculateVIcon(makeint(64 * fHtRatio));
	BattleInterface.CommandShowParam.buttonOffset = RecalculateHIcon(makeint(4 * fHtRatio));
	BattleInterface.CommandShowParam.buttonTexture = "battle_interface\lr_buttons.tga";
	BattleInterface.CommandShowParam.shipStateWidth = RecalculateHIcon(makeint(64 * fHtRatio));
	BattleInterface.CommandShowParam.shipStateHeight = RecalculateVIcon(makeint(16 * fHtRatio));
	BattleInterface.CommandShowParam.shipStateTexture = "battle_interface\indicators.tga";
	BattleInterface.CommandShowParam.shipStateOffset = RecalculateVIcon(0);
	BattleInterface.CommandShowParam.GeraldWidth = RecalculateHIcon(makeint(32 * fHtRatio));
	BattleInterface.CommandShowParam.GeraldHeight = RecalculateVIcon(makeint(32 * fHtRatio));
	BattleInterface.CommandShowParam.commandFont = "bold_numbers";
	BattleInterface.CommandShowParam.printXOffset = RecalculateHIcon(makeint(32 * fHtRatio));
	BattleInterface.CommandShowParam.printYOffset = RecalculateVIcon(makeint(-26 * fHtRatio));
	BattleInterface.CommandShowParam.commandNoteFont = "interface_normal";
	BattleInterface.CommandShowParam.noteXOffset = RecalculateHIcon(0);
	BattleInterface.CommandShowParam.noteYOffset = RecalculateVIcon(makeint(-30 * fHtRatio));
	BattleInterface.CommandShowParam.argbTFactorColor = argb(256,64,64,64);

	BattleInterface.UserIcons.ui1.enable = true;
	BattleInterface.UserIcons.ui1.pic = 25;
	BattleInterface.UserIcons.ui1.selpic = 9;
	BattleInterface.UserIcons.ui1.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui1.name = "sail_none";
	//----------------------------------------------
	BattleInterface.UserIcons.ui2.enable = true;
	BattleInterface.UserIcons.ui2.pic = 24;
	BattleInterface.UserIcons.ui2.selpic = 8;
	BattleInterface.UserIcons.ui2.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui2.name = "sail_midi";
	//----------------------------------------------
	BattleInterface.UserIcons.ui3.enable = true;
	BattleInterface.UserIcons.ui3.pic = 23;
	BattleInterface.UserIcons.ui3.selpic = 7;
	BattleInterface.UserIcons.ui3.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui3.name = "sail_fast";
	//----------------------------------------------
	BattleInterface.UserIcons.ui4.enable = true;
	BattleInterface.UserIcons.ui4.selpic = 96;
	BattleInterface.UserIcons.ui4.pic = 112;
	BattleInterface.UserIcons.ui4.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui4.name = "dir_n";
	BattleInterface.UserIcons.ui4.note = LanguageConvertString(idLngFile, "sea_SailN");

	BattleInterface.UserIcons.ui5.enable = true;
	BattleInterface.UserIcons.ui5.selpic = 97;
	BattleInterface.UserIcons.ui5.pic = 113;
	BattleInterface.UserIcons.ui5.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui5.name = "dir_ne";
	BattleInterface.UserIcons.ui5.note = LanguageConvertString(idLngFile, "sea_SailNE");

	BattleInterface.UserIcons.ui6.enable = true;
	BattleInterface.UserIcons.ui6.selpic = 98;
	BattleInterface.UserIcons.ui6.pic = 114;
	BattleInterface.UserIcons.ui6.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui6.name = "dir_e";
	BattleInterface.UserIcons.ui6.note = LanguageConvertString(idLngFile, "sea_SailE");

	BattleInterface.UserIcons.ui7.enable = true;
	BattleInterface.UserIcons.ui7.selpic = 99;
	BattleInterface.UserIcons.ui7.pic = 115;
	BattleInterface.UserIcons.ui7.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui7.name = "dir_se";
	BattleInterface.UserIcons.ui7.note = LanguageConvertString(idLngFile, "sea_SailSE");

	BattleInterface.UserIcons.ui8.enable = true;
	BattleInterface.UserIcons.ui8.selpic = 100;
	BattleInterface.UserIcons.ui8.pic = 116;
	BattleInterface.UserIcons.ui8.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui8.name = "dir_s";
	BattleInterface.UserIcons.ui8.note = LanguageConvertString(idLngFile, "sea_SailS");

	BattleInterface.UserIcons.ui9.enable = true;
	BattleInterface.UserIcons.ui9.selpic = 101;
	BattleInterface.UserIcons.ui9.pic = 117;
	BattleInterface.UserIcons.ui9.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui9.name = "dir_sw";
	BattleInterface.UserIcons.ui9.note = LanguageConvertString(idLngFile, "sea_SailSW");

    BattleInterface.UserIcons.ui10.enable = true;
	BattleInterface.UserIcons.ui10.selpic = 102;
	BattleInterface.UserIcons.ui10.pic = 118;
	BattleInterface.UserIcons.ui10.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui10.name = "dir_w";
	BattleInterface.UserIcons.ui10.note = LanguageConvertString(idLngFile, "sea_SailW");

	BattleInterface.UserIcons.ui11.enable = true;
	BattleInterface.UserIcons.ui11.selpic = 103;
	BattleInterface.UserIcons.ui11.pic = 119;
	BattleInterface.UserIcons.ui11.tex = BI_ICONS_TEXTURE_COMMAND;
	BattleInterface.UserIcons.ui11.name = "dir_nw";
	BattleInterface.UserIcons.ui11.note = LanguageConvertString(idLngFile, "sea_SailNW");






	BattleInterface.MessageIcons.IconWidth = RecalculateHIcon(makeint(64 * fHtRatio));
	BattleInterface.MessageIcons.IconHeight = RecalculateVIcon(makeint(24 * fHtRatio));
	BattleInterface.MessageIcons.IconDist = RecalculateVIcon(2);
	BattleInterface.MessageIcons.IconBottom = sti(showWindow.bottom)-RecalculateVIcon(makeint((80+20) * fHtRatio));
	BattleInterface.MessageIcons.IconMaxQuantity = 4;
	BattleInterface.MessageIcons.BlendTime = 3.0;
	BattleInterface.MessageIcons.FallSpeed = 22.0;
	BattleInterface.MessageIcons.argbHighBlind = argb(255,128,128,128);
	BattleInterface.MessageIcons.argbLowBlind = argb(255,68,68,68);
	BattleInterface.MessageIcons.BlindUpTime = 0.5;
	BattleInterface.MessageIcons.BlindDownTime = 1.0;
	BattleInterface.MessageIcons.texture = "battle_interface\MessageIcons.tga.tx";
	BattleInterface.MessageIcons.TexHSize = 2;
	BattleInterface.MessageIcons.TexVSize = 2;

	BattleInterface.navigation.aspectRatio				= showWindow.aspectRatio;
	BattleInterface.navigation.navigatorWidth			= RecalculateHIcon(makeint(256 * fHtRatio));
	BattleInterface.navigation.navigatorHeight			= RecalculateVIcon(makeint(256 * fHtRatio));
	BattleInterface.navigation.rightPos					= sti(showWindow.right) + RecalculateHIcon(makeint(24 * fHtRatio));
	BattleInterface.navigation.topPos					= sti(showWindow.top) - RecalculateVIcon(makeint(24 * fHtRatio));
	BattleInterface.navigation.speedShowFont			= "interface_normal";
	BattleInterface.navigation.speedOutYOffset			= RecalculateVIcon(makeint(196 * fHtRatio));
	BattleInterface.navigation.shipSpeedXOffset			= RecalculateHIcon(makeint(30 * fHtRatio));
	BattleInterface.navigation.windSpeedXOffset			= RecalculateHIcon(makeint(-30 * fHtRatio));
	BattleInterface.navigation.fontScale				= 1.0 * fHtRatio;
	BattleInterface.navigation.windWidth				= makeint(32 * fHtRatio);
	BattleInterface.navigation.windHeight				= makeint(128 * fHtRatio);

    BattleInterface.navigation.compasTexture			= "battle_interface\compass.tga.tx";
    BattleInterface.navigation.cannonsTexture			= "battle_interface\indicators_cannons_reload.tga.tx";
    BattleInterface.navigation.emptyTexture				= "battle_interface\indicators_dark_and_center_ship.tga.tx";
    BattleInterface.navigation.windTexture				= "battle_interface\wind_pointer.tga.tx";

	BattleInterface.navigation.leftChargeBegAngle		= 214;
	BattleInterface.navigation.leftChargeEndAngle		= 326;
	BattleInterface.navigation.rightChargeBegAngle		= 146;
	BattleInterface.navigation.rightChargeEndAngle		= 34;
	BattleInterface.navigation.forwardChargeBegAngle	= 343;
	BattleInterface.navigation.forwardChargeEndAngle	= 378;
	BattleInterface.navigation.backwardChargeBegAngle	= 198;
	BattleInterface.navigation.backwardChargeEndAngle	= 162;
	BattleInterface.navigation.mapRadius				= makeint(55 * fHtRatio);
	BattleInterface.navigation.horizontRadius			= 400;
	BattleInterface.navigation.minScale					= 0.5;
	BattleInterface.navigation.maxScale					= 4;
	BattleInterface.navigation.curScale					= 2;
	BattleInterface.navigation.scaleStep				= 0.1;
	BattleInterface.navigation.argbReadyCannonColor		= argb(255,220,190,60);
	BattleInterface.navigation.argbChargeCannonColor	= argb(255,255,240,100);
	BattleInterface.navigation.argbDamageCannonColor	= argb(255,130,130,130);
	BattleInterface.navigation.argbSeaColor				= argb(255,10,30,80);
	BattleInterface.navigation.argbFireZoneColor		= argb(60,250,250,250);
	BattleInterface.navigation.argbEnemyShipColor		= argb(255,255,0,0);
	BattleInterface.navigation.argbFrendShipColor		= argb(255,0,255,0);
	BattleInterface.navigation.argbNeutralShipColor		= argb(255,128,128,128);
	//BattleInterface.navigation.argbNeutralShipColor		= argb(255,128,128,128);
	BattleInterface.navigation.argbDeadShipColor		= argb(255,0,0,255);
	BattleInterface.navigation.argbBackMaxColor			= argb(255,0,0,128);
	BattleInterface.navigation.argbBackMinColor			= argb(0,0,0,128);
	BattleInterface.navigation.shipShowRadius			= 8.0;

	BattleInterface.navigation.chargeTexture			= "battle_interface\list_icon2.tga";
	BattleInterface.navigation.chargeTextureGreed		= "8,8";
	BattleInterface.navigation.chargePos				= "0,"+RecalculateVIcon(makeint(270* fHtRatio));
	BattleInterface.navigation.chargePictureSize		= RecalculateHIcon(makeint(48* fHtRatio))+","+RecalculateVIcon(makeint(48* fHtRatio));
	//
	BattleInterface.navigation.sailstateTexture			= "battle_interface\list_icon2.tga";
	BattleInterface.navigation.sailstateTextureGreed	= "8,8";
	BattleInterface.navigation.sailstatePos				= RecalculateHIcon(makeint(30* fHtRatio))+","+RecalculateVIcon(makeint(170* fHtRatio));
	BattleInterface.navigation.sailstatePictureSize		= RecalculateHIcon(makeint(48* fHtRatio))+","+RecalculateVIcon(makeint(48* fHtRatio));
	//
	BattleInterface.navigation.windStateTexture			= "battle_interface\list_icon2.tga";
	BattleInterface.navigation.windTextureGreed			= "8,8";
	BattleInterface.navigation.windPos					= RecalculateHIcon(makeint(-30* fHtRatio))+","+RecalculateVIcon(makeint(170* fHtRatio));
	BattleInterface.navigation.windPictureSize			= RecalculateHIcon(makeint(48* fHtRatio))+","+RecalculateVIcon(makeint(48* fHtRatio));

	BattleInterface.textinfo.Date.font = "interface_normal";
	BattleInterface.textinfo.Date.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.Date.pos.x = sti(showWindow.right) - RecalculateHIcon(makeint(104* fHtRatio));
	BattleInterface.textinfo.Date.pos.y = RecalculateVIcon(makeint(200* fHtRatio));
	BattleInterface.textinfo.Date.text = XI_convertString("Date:")+GetQuestBookData();//GetDataDay()+" "+XI_ConvertString("target_month_" + GetDataMonth())+" "+GetDataYear();
	BattleInterface.textinfo.Date.refreshable = true;

	BattleInterface.textinfo.Location.font = "interface_normal";
	BattleInterface.textinfo.Location.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.Location.pos.x = sti(showWindow.right) - RecalculateHIcon(makeint(104* fHtRatio));
	BattleInterface.textinfo.Location.pos.y = RecalculateVIcon(makeint(218* fHtRatio));
	BattleInterface.textinfo.Location.text = XI_convertString("Open Sea");

	BattleInterface.textinfo.Speed.font = "interface_normal";
	BattleInterface.textinfo.Speed.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.Speed.color = argb(255,255,255,255);
	//BattleInterface.textinfo.Speed.shadow = false;
	BattleInterface.textinfo.Speed.pos.x = sti(showWindow.right) - RecalculateHIcon(makeint(104* fHtRatio));
	BattleInterface.textinfo.Speed.pos.y = RecalculateVIcon(makeint(315* fHtRatio));
	BattleInterface.textinfo.Speed.text = XI_convertString("Speed");

	BattleInterface.textinfo.Ammo.font = "interface_normal";
	BattleInterface.textinfo.Ammo.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.Ammo.color = argb(255,255,255,255);
	//BattleInterface.textinfo.Ammo.shadow = false;
	BattleInterface.textinfo.Ammo.pos.x = sti(showWindow.right) - RecalculateHIcon(makeint(104* fHtRatio));
	BattleInterface.textinfo.Ammo.pos.y = RecalculateVIcon(makeint(399* fHtRatio));
	BattleInterface.textinfo.Ammo.text = XI_convertString("Ammunition");
	BattleInterface.textinfo.Ammo.refreshable = true;

    // Captain Beltrop - отображение количества пороха, 06.07.20
	BattleInterface.textinfo.Powder.font = "interface_normal";
	BattleInterface.textinfo.Powder.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.Powder.color = argb(255,255,255,255);
	BattleInterface.textinfo.Powder.pos.x = sti(showWindow.right) - RecalculateHIcon(makeint(104* fHtRatio));
	BattleInterface.textinfo.Powder.pos.y = RecalculateVIcon(makeint(413* fHtRatio));
	BattleInterface.textinfo.Powder.text = XI_convertString("Ammunition");
	BattleInterface.textinfo.Powder.refreshable = true;

	BattleInterface.textinfo.NuclearMenuTitle.font = "interface_normal";
	BattleInterface.textinfo.NuclearMenuTitle.scale = 1.0 * fHtRatio;
	BattleInterface.textinfo.NuclearMenuTitle.pos.x = sti(showWindow.right) / 2;
	BattleInterface.textinfo.NuclearMenuTitle.pos.y = RecalculateVIcon(makeint(95 * fHtRatio));
	BattleInterface.textinfo.NuclearMenuTitle.text = "";
	BattleInterface.textinfo.NuclearMenuTitle.refreshable = true;
	BattleInterface.textinfo.NuclearMenuMode.font = "interface_normal";
	BattleInterface.textinfo.NuclearMenuMode.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.NuclearMenuMode.pos.x = sti(showWindow.right) / 2;
	BattleInterface.textinfo.NuclearMenuMode.pos.y = RecalculateVIcon(makeint(120 * fHtRatio));
	BattleInterface.textinfo.NuclearMenuMode.text = "";
	BattleInterface.textinfo.NuclearMenuMode.refreshable = true;
	BattleInterface.textinfo.NuclearMenuPower.font = "interface_normal";
	BattleInterface.textinfo.NuclearMenuPower.scale = 0.9 * fHtRatio;
	BattleInterface.textinfo.NuclearMenuPower.pos.x = sti(showWindow.right) / 2;
	BattleInterface.textinfo.NuclearMenuPower.pos.y = RecalculateVIcon(makeint(142 * fHtRatio));
	BattleInterface.textinfo.NuclearMenuPower.text = "";
	BattleInterface.textinfo.NuclearMenuPower.refreshable = true;
	BattleInterface.textinfo.Rangefinder.font = "interface_normal";
	BattleInterface.textinfo.Rangefinder.scale = 0.8 * fHtRatio;
	BattleInterface.textinfo.Rangefinder.pos.x = sti(showWindow.right) / 2;
	BattleInterface.textinfo.Rangefinder.pos.y = sti(showWindow.bottom) / 2 + RecalculateVIcon(makeint(28 * fHtRatio));
	BattleInterface.textinfo.Rangefinder.text = "";
	BattleInterface.textinfo.RangefinderMark.font = "interface_normal";
	BattleInterface.textinfo.RangefinderMark.scale = 0.8 * fHtRatio;
	BattleInterface.textinfo.RangefinderMark.pos.x = sti(showWindow.right) / 2;
	BattleInterface.textinfo.RangefinderMark.pos.y = sti(showWindow.bottom) / 2 - RecalculateVIcon(makeint(8 * fHtRatio));
	BattleInterface.textinfo.RangefinderMark.text = "";
	
	BattleInterface.LineInfo.speed.color = argb(255,0,0,0);
	BattleInterface.LineInfo.speed.begin.x = sti(showWindow.right) - RecalculateHIcon(makeint(168* fHtRatio));
	BattleInterface.LineInfo.speed.begin.y = RecalculateVIcon(makeint(344* fHtRatio));
	BattleInterface.LineInfo.speed.end.x = RecalculateHIcon(makeint(128* fHtRatio));
	BattleInterface.LineInfo.speed.end.y = 0;

	BattleInterface.LineInfo.Ammo.color = argb(255,0,0,0);
	BattleInterface.LineInfo.Ammo.begin.x = sti(showWindow.right) - RecalculateHIcon(makeint(168* fHtRatio));
	BattleInterface.LineInfo.Ammo.begin.y = RecalculateVIcon(makeint(434* fHtRatio));
	BattleInterface.LineInfo.Ammo.end.x = RecalculateHIcon(makeint(128* fHtRatio));
	BattleInterface.LineInfo.Ammo.end.y = 0;

	if( CheckAttribute(&InterfaceStates,"ShowBattleMode") ) {
		BattleInterface.battleborder.used = InterfaceStates.ShowBattleMode;
	} else {
		BattleInterface.battleborder.used = false;
	}
	BattleInterface.battleborder.color1 = argb(255,255,255,255);
	BattleInterface.battleborder.color2 = argb(155,255,255,255);
	BattleInterface.battleborder.extpos = "0,0," + ShowWindow.right + "," + ShowWindow.bottom;
	BattleInterface.battleborder.intpos1 =
		RecalculateHIcon(20) + "," +
		RecalculateVIcon(20) + "," +
		(sti(ShowWindow.right)-RecalculateHIcon(20)) + "," +
		(sti(ShowWindow.bottom)-RecalculateVIcon(20));
	BattleInterface.battleborder.intpos2 =
		RecalculateHIcon(10) + "," +
		RecalculateVIcon(10) + "," +
		(sti(ShowWindow.right)-RecalculateHIcon(10)) + "," +
		(sti(ShowWindow.bottom)-RecalculateVIcon(10));
	BattleInterface.battleborder.speed = 1.5;
	BattleInterface.battleborder.texture = "battle_interface\battleborder.tga.tx";

	BattleInterface.ShipIcon.sailorfontid			= "interface_normal";
	BattleInterface.ShipIcon.sailorfontcolor		= argb(255,255,255,255);
    BattleInterface.ShipIcon.sailorfontscale		= 1.1 * fHtRatio;
    BattleInterface.ShipIcon.sailorfontoffset       = RecalculateHIcon(makeint(-14* fHtRatio))+","+RecalculateVIcon(makeint(18* fHtRatio));

	BattleInterface.ShipIcon.shipnamefontid			= "interface_normal";
	BattleInterface.ShipIcon.shipnamefontcolor		= argb(255,255,255,255);
	BattleInterface.ShipIcon.shipnamefontscale		= 1.1 * fHtRatio;
    BattleInterface.ShipIcon.shipnamefontoffset       = RecalculateHIcon(makeint(-14* fHtRatio))+","+RecalculateVIcon(makeint(40* fHtRatio));

	BattleInterface.ShipIcon.backtexturename		= "battle_interface\ShipBackIcon.tga.tx";
	BattleInterface.ShipIcon.backcolor				= argb(255,128,128,128);
	BattleInterface.ShipIcon.backuv					= "0.0,0.0,1.0,1.0";
	BattleInterface.ShipIcon.backoffset				= RecalculateHIcon(makeint(-2* fHtRatio))+","+RecalculateVIcon(makeint(-2* fHtRatio));
    BattleInterface.ShipIcon.backiconsize			= RecalculateHIcon(makeint(128* fHtRatio))+","+RecalculateVIcon(makeint(128* fHtRatio));

	BattleInterface.ShipIcon.shipstatetexturename	= "battle_interface\ShipState.tga.tx";
	BattleInterface.ShipIcon.shipstatecolor			= argb(255,128,128,128);
	BattleInterface.ShipIcon.shiphpuv				= "0.0,0.109,0.5,0.6875";
	BattleInterface.ShipIcon.shipspuv				= "0.5,0.109,1.0,0.6875";

    BattleInterface.ShipIcon.shiphpoffset			= RecalculateHIcon(makeint(-32* fHtRatio))+","+RecalculateVIcon(makeint(-13* fHtRatio));
    BattleInterface.ShipIcon.shipspoffset			= RecalculateHIcon(makeint(32* fHtRatio))+","+RecalculateVIcon(makeint(-13* fHtRatio));
	
    BattleInterface.ShipIcon.shiphpiconsize			= RecalculateHIcon(makeint(64* fHtRatio))+","+RecalculateVIcon(makeint(74* fHtRatio));
    BattleInterface.ShipIcon.shipspiconsize			= RecalculateHIcon(makeint(64* fHtRatio))+","+RecalculateVIcon(makeint(74* fHtRatio));

	BattleInterface.ShipIcon.shipclasstexturename	= "battle_interface\ShipClass.tga.tx";
	BattleInterface.ShipIcon.shipclasscolor			= argb(255,128,128,128);
	BattleInterface.ShipIcon.shipclassuv			= "0.0,0.0,1.0,1.0";

    BattleInterface.ShipIcon.shipclassoffset		= RecalculateHIcon(makeint(-14* fHtRatio))+","+RecalculateVIcon(makeint(-52* fHtRatio));

    BattleInterface.ShipIcon.shipclassiconsize		= RecalculateHIcon(makeint(64* fHtRatio))+","+RecalculateVIcon(makeint(16* fHtRatio));

	BattleInterface.ShipIcon.gunchargeprogress		= "0.0625, 0.211, 0.359, 0.5, 0.633, 0.781, 0.983"; 

	BattleInterface.ShipIcon.shiptexturename		= "battle_interface\ship_icons2.tga.tx";
	BattleInterface.ShipIcon.shipcolor				= argb(255,128,128,128);

	BattleInterface.ShipIcon.shipoffset				= RecalculateHIcon(makeint(-14* fHtRatio))+","+RecalculateVIcon(makeint(-12* fHtRatio));
	BattleInterface.ShipIcon.shipiconsize			= RecalculateHIcon(makeint(64* fHtRatio))+","+RecalculateVIcon(makeint(64* fHtRatio));
    BattleInterface.ShipIcon.commandlistverticaloffset = makeint(-40 * fHtRatio);
	
    BattleInterface.ShipIcon.iconoffset1 = RecalculateHIcon(makeint(70* fHtRatio))+","+RecalculateVIcon(makeint(70* fHtRatio));
	BattleInterface.ShipIcon.iconoffset2 = RecalculateHIcon(makeint(70* fHtRatio))+","+RecalculateVIcon(makeint(198* fHtRatio));
	BattleInterface.ShipIcon.iconoffset3 = RecalculateHIcon(makeint(70* fHtRatio))+","+RecalculateVIcon(makeint(326* fHtRatio));
	BattleInterface.ShipIcon.iconoffset4 = RecalculateHIcon(makeint(70* fHtRatio))+","+RecalculateVIcon(makeint(454* fHtRatio));
	BattleInterface.ShipIcon.iconoffset5 = RecalculateHIcon(makeint(70* fHtRatio))+","+RecalculateVIcon(makeint(582* fHtRatio));
	BattleInterface.ShipIcon.iconoffset6 = RecalculateHIcon(makeint(70* fHtRatio))+","+RecalculateVIcon(makeint(710* fHtRatio));	//ZhilyaevDm 6й корабль

	BattleInterface.CommandList.CommandMaxIconQuantity = 12;
	BattleInterface.CommandList.CommandIconSpace = 1;
	BattleInterface.CommandList.CommandIconLeft = makeint(108 * fHtRatio);
	BattleInterface.CommandList.CommandIconWidth = RecalculateHIcon(makeint(48 * fHtRatio));
	BattleInterface.CommandList.CommandIconHeight = RecalculateVIcon(makeint(48 * fHtRatio));

	BattleInterface.CommandList.CommandNoteFont = "interface_normal";
	BattleInterface.CommandList.CommandNoteColor = argb(255,255,255,255);
	BattleInterface.CommandList.CommandNoteScale = 1.0 * fHtRatio;
	BattleInterface.CommandList.CommandNoteOffset = RecalculateHIcon(0) + "," + RecalculateVIcon(makeint(-42 * fHtRatio));

	BattleInterface.CommandList.UDArrow_Texture = "battle_interface\arrowly.tga.tx";
	BattleInterface.CommandList.UDArrow_UV_Up = "0.0,1.0,1.0,0.0";
	BattleInterface.CommandList.UDArrow_UV_Down = "0.0,0.0,1.0,1.0";
	BattleInterface.CommandList.UDArrow_Size = RecalculateHIcon(makeint(-32 * fHtRatio)) + "," + RecalculateVIcon(makeint(32 * fHtRatio));
	BattleInterface.CommandList.UDArrow_Offset_Up = RecalculateHIcon(makeint(-41 * fHtRatio)) + "," + RecalculateVIcon(makeint(-30 * fHtRatio));
	BattleInterface.CommandList.UDArrow_Offset_Down = RecalculateHIcon(makeint(-41 * fHtRatio)) + "," + RecalculateVIcon(makeint(46 * fHtRatio));

	BattleInterface.ShipInfoImages.RelationTexture = "battle_interface\ship_arrows1.tga.tx";
	BattleInterface.ShipInfoImages.RelationOffset.x = 0.0;
	BattleInterface.ShipInfoImages.RelationOffset.y = 0.3;
	BattleInterface.ShipInfoImages.RelationOffset.z = 0.0;
	BattleInterface.ShipInfoImages.RelationSize = "0.75,0.5";
	BattleInterface.ShipInfoImages.RelationUV1 = "0.0,0.0,0.25,1.0"; // friend
	BattleInterface.ShipInfoImages.RelationUV2 = "0.25,0.0,0.5,1.0"; // enemy
	BattleInterface.ShipInfoImages.RelationUV3 = "0.5,0.0,0.75,1.0"; // neutral

	BattleInterface.ShipInfoImages.ProgressTexture = "battle_interface\indicators.tga.tx";
	BattleInterface.ShipInfoImages.ProgressSize = "2.0,0.1";
	//
	BattleInterface.ShipInfoImages.ProgressBackOffset.x = 0.0;
	BattleInterface.ShipInfoImages.ProgressBackOffset.y = 0.65;
	BattleInterface.ShipInfoImages.ProgressBackOffset.z = 0.0;
	BattleInterface.ShipInfoImages.ProgressBackSize = "2.0,0.3";
	BattleInterface.ShipInfoImages.ProgressBackUV = "0.0,0.5,1.0,1.0";
	//
	BattleInterface.ShipInfoImages.HullOffset.x = 0.0;
	BattleInterface.ShipInfoImages.HullOffset.y = 0.75;
	BattleInterface.ShipInfoImages.HullOffset.z = 0.0;
	BattleInterface.ShipInfoImages.HullUV = "0.0,0.333,1.0,0.5";
	//
	BattleInterface.ShipInfoImages.SailOffset.x = 0.0;
	BattleInterface.ShipInfoImages.SailOffset.y = 0.65;
	BattleInterface.ShipInfoImages.SailOffset.z = 0.0;
	BattleInterface.ShipInfoImages.SailUV = "0.0,0.167,1.0,0.333";
	//
	BattleInterface.ShipInfoImages.CrewOffset.x = 0.0;
	BattleInterface.ShipInfoImages.CrewOffset.y = 0.55;
	BattleInterface.ShipInfoImages.CrewOffset.z = 0.0;
	BattleInterface.ShipInfoImages.CrewUV = "0.0,0.0,1.0,0.166";

	BattleInterface.ShifInfoVisible = InterfaceStates.enabledshipmarks;
	
	LanguageCloseFile(idLngFile);
}

void BI_SettleSailDamage(ref chref, aref arSail, int holeCount, int holeData, int maxHoleCount, float sailPower, float sailDmg)
{
	arSail.hc = holeCount;
	arSail.hd = holeData;
	arSail.mhc = maxHoleCount;
	arSail.sp = sailPower;
	arSail.dmg = sailDmg;
	chref.ship.SP = CalculateShipSP(chref);
}

ref ProcessLaserSailDamage()
{
	int attacker = GetEventData();
	int chrIdx = GetEventData();
	string nodeName = GetEventData();
	int groupNum = GetEventData();
	int cell = GetEventData();
	int holeCount = GetEventData();
	int holeData = GetEventData();
	int maximum = GetEventData();
	float power = GetEventData();
	float seconds = GetEventData();
	BI_g_fRetVal = 0.0;
	if (chrIdx < 0 || chrIdx >= TOTAL_CHARACTERS || attacker < -1 || attacker >= TOTAL_CHARACTERS ||
		maximum < 1 || maximum > 12 || cell < 0 || cell >= maximum || seconds <= 0.0 || power <= 0.0)
		return &BI_g_fRetVal;
	ref target = GetCharacter(chrIdx);
	if (!bSeaActive || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0 ||
		LAi_IsImmortal(target) || SeaPhonk_ProtectsShip(target)) return &BI_g_fRetVal;
	string groupName = ""+groupNum;
	aref arSail;
	makearef(arSail,target.ship.sails.(nodeName).(groupName));
	int bit = 1;
	for (int i=0; i<cell; i++) bit = bit*2;
	int shifted = makeint(holeData/bit);
	if (shifted != makeint(shifted/2)*2) return &BI_g_fRetVal;
	float maximumDamage = GetCharacterShipSP(target)*power;
	if (maximumDamage <= 0.0) return &BI_g_fRetVal;
	float damage = 0.0;
	if (CheckAttribute(arSail,"dmg")) damage = stf(arSail.dmg);
	float nextHoleDamage = GetNeedDmgFromHole(holeCount+1,maximumDamage,maximum);
	// One contacted cell burns in 0.2 seconds; excess time cannot damage uncontacted cells.
	float nextDamage = damage + maximumDamage/maximum*5.0*seconds;
	if (nextDamage > nextHoleDamage) nextDamage = nextHoleDamage;
	if (nextDamage < damage) nextDamage = damage;
	if (nextDamage > maximumDamage) nextDamage = maximumDamage;
	if (nextDamage <= damage && nextDamage < nextHoleDamage) return &BI_g_fRetVal;
	if (nextDamage >= nextHoleDamage)
	{
		holeData = holeData + bit;
		holeCount++;
	}
	BI_SettleSailDamage(target,arSail,holeCount,holeData,maximum,power,nextDamage);
	// A positive encoded mask distinguishes accepted sub-hole heat from rejection.
	BI_g_fRetVal = holeData+1;
	return &BI_g_fRetVal;
}

ref ProcessSailDamage()
{
	// от кого удар
	int shootIdx = GetEventData();
	// перс
	int chrIdx = GetEventData();

	string sMastName = GetEventData();
	// координаты паруса
	string reyName = GetEventData();
	int groupNum = GetEventData();
	// данные о дырках
	int holeCount = GetEventData();
	int holeData = GetEventData();
	int maxHoleCount = GetEventData();
	// мощность паруса
	float sailPower = GetEventData();

	ref chref = GetCharacter(chrIdx);
	string groupName = ""+groupNum;
	aref arSail;
	makearef(arSail,chref.ship.sails.(reyName).(groupName));
	
	if (LAi_IsImmortal(chref)) 
	{ 
		BI_g_fRetVal = 0.0;
		return &BI_g_fRetVal;
	}

	float sailDmg = 0.0;
	float sailDmgMax = GetCharacterShipSP(chref) * sailPower;
	if (CheckAttribute(arSail,"dmg")) { sailDmg = stf(arSail.dmg); }

	if(sMastName=="*")
	{
		sailDmg = sailDmg + GetRigDamage(shootIdx,sti(AIBalls.CurrentBallType),chref);
		if(sailDmg>sailDmgMax)	{ sailDmg = sailDmgMax; }
		int needHole = GetNeedHoleFromDmg(sailDmg,sailDmgMax,maxHoleCount);
		if(holeCount!=needHole)
		{
			if(holeCount<needHole)
			{
				holeData = RandomHole2Sail(chrIdx,reyName,groupNum, maxHoleCount, holeData, needHole-holeCount);
				holeCount = needHole;
			}
			else
			{
				if (sti(AIBalls.CurrentBallType) == GOOD_AIRBURST && sti(AIBalls.CurrentAirburstDetonated))
				{
					// Native contact holes must not impose a damage floor on a weak burst.
					holeData = DeleteOneSailHole(chrIdx, groupName, reyName, holeData, holeCount-needHole);
					holeCount = needHole;
				}
				else
				{
					float holeDmg = GetNeedDmgFromHole(holeCount,sailDmgMax,maxHoleCount);
					if (holeDmg > sailDmg) { sailDmg = holeDmg; }
				}
			}
		}
	}
	else
	{
		if(sMastName!="#")	{ arSail.mastFall = sMastName; }
		sailDmg = sailDmgMax;
	}
	
	/*if (sailDmg < 0.5)
	{
		Log_SetStringtoLog("MUST DIE!!! " + sailDmg);
	}*/

	BI_SettleSailDamage(chref,arSail,holeCount,holeData,maxHoleCount,sailPower,sailDmg);
	BI_g_fRetVal = sailDmg;
	return &BI_g_fRetVal;
}

// перенес из ВМЛ 25/09/06
void ProcessDayRepair()
{
	int i, cn;
	float matQ, tmpf, repPercent;
	ref chref;
	ref mchar = GetMainCharacter();
	// boal 21.01.2004 на лету в море не чиним, тк идут дни прям в море -->
	if (bSeaActive == false || mchar.location == mchar.SystemInfo.CabinType) // спим в каюте
	{
		for (i=0; i<COMPANION_MAX; i++)
		{
			cn = GetCompanionIndex(mchar,i);
			if(cn==-1) continue;
			chref = GetCharacter(cn);
	
			// расчёт починки корпуса
			if (GetHullPercent(chref)<100.0 )
			{
				repPercent = GetHullRPD(chref);
				matQ = repPercent*GetHullPPP(chref);
				tmpf = GetRepairGoods(true,chref);
				if (tmpf > 0)
				{
					if (tmpf < matQ)	{ repPercent = tmpf/GetHullPPP(chref); }  
					repPercent = ProcessHullRepair(chref, repPercent);
					matQ = repPercent*GetHullPPP(chref);
					RemoveRepairGoods(true,chref,matQ);
					// boal  check skill -->
		            AddCharacterExpToSkill(chref, "Repair", matQ / 3.0);
		            // boal <--
	            }
			}
	
			// расчёт починки парусов
			if (GetSailPercent(chref)<100.0 )
			{
				repPercent = GetSailRPD(chref);
				matQ = repPercent*GetSailSPP(chref);
				tmpf = GetRepairGoods(false,chref);
				if (tmpf > 0)
				{
					if (tmpf < matQ)	{ repPercent = tmpf/GetSailSPP(chref); }
					repPercent = ProcessSailRepair(chref,repPercent);
					matQ = repPercent*GetSailSPP(chref);
					RemoveRepairGoods(false,chref,matQ);
					// boal  check skill -->
		            AddCharacterExpToSkill(chref, "Repair", matQ / 4.0);
		            // boal <--
	            }
			}
		}
	}
	// boal 21.01.2004 <--
}

ref procGetSailTextureData()
{
	int st,i,sq;
	ref shref;
	aref arEmbl,arSail;
	string attrName;

	int chrIdx = GetEventData();

	DeleteAttribute(&BI_objRetValue,"");
    if (chrIdx>=0)
	{
		st = GetCharacterShipType(GetCharacter(chrIdx));
		if (st != SHIP_NOTUSED)
		{
			string sUpgrade = "common";
		
			shref = GetRealShip(st); 
		
			int iUpgrade = sti(shref.ship.upgrades.sails);  
			switch(iUpgrade)
			{
				case 1:
					sUpgrade = "common";
				break;
				case 2: 
					sUpgrade = "pat";
				break;
				case 3:
					sUpgrade = "silk";
				break;
			}
			
		
			string nationFileName = "ships\parus_" + sUpgrade + ".tga";
			string tmpStr;
		
			BI_objRetValue.normalTex = nationFileName;
			BI_objRetValue.geraldTex = "";//"ships\gerald\chuckskull.tga";
			BI_objRetValue.sailscolor = argb(255,255,255,255);  // белый парус
		
			//BI_objRetValue.geraldTexPointer = 0; // (IDirect3DTexture8*)
			
			//if (CheckAttribute(&characters[chrIdx], "ShipSails.SailsColor"))
			if (CheckAttribute(shref, "ShipSails.SailsColor")) // 1.2.3 цвет теперь атрибут корабля, а не НПС
			{
				BI_objRetValue.sailscolor = sti(shref.ShipSails.SailsColor);
			}
			//if( CheckAttribute(&characters[chrIdx],"ShipSails.gerald_name") ) // не наследуется при обмене кораблей, потому не в  ship.
			if( CheckAttribute(shref,"ShipSails.gerald_name") ) // 1.2.3 герб теперь атрибут корабля, а не НПС
			{
				BI_objRetValue.geraldTex = "Ships\Gerald\" + shref.ShipSails.gerald_name;
			}
			/*
			switch(sti(Characters[chrIdx].nation))  // Не работает это :(
			{
				case ENGLAND:	
					nationFileName = "ships\parus_" + sUpgrade + "_england.tga";		
				break;
				case FRANCE:	
					nationFileName = "ships\parus_" + sUpgrade + "_france.tga";		
				break;
				case SPAIN:		
					nationFileName = "ships\parus_" + sUpgrade + "_spain.tga";	
				break;
				case PIRATE:
					nationFileName = "ships\parus_" + sUpgrade + "_pirate.tga";
					//BI_objRetValue.normalTex = "ships\sail_Pirates.tga";
				break;
				case HOLLAND:	
					nationFileName = "ships\parus_" + sUpgrade + "_holland.tga";	
				break;
			}
			*/
			
			BI_objRetValue.maxSP = shref.sp;
			// boal -->
			if (CheckAttribute(shref, "EmblemedSails.normalTex")) // заднанный в типе парус
		    {
		        BI_objRetValue.normalTex = shref.EmblemedSails.normalTex;
		        nationFileName           = shref.EmblemedSails.normalTex;
		    }
			if( CheckAttribute(&Characters[chrIdx],"Features.GeraldSails") && sti(Characters[chrIdx].Features.GeraldSails)==true) 
			{
				makearef(arEmbl,shref.GeraldSails);
			} else {
				makearef(arEmbl,shref.EmblemedSails);
			} 
			/*if (CheckAttribute(shref, "GeraldSails"))
		    {
		        makearef(arEmbl, shref.GeraldSails);  */
				// boal <--
			sq = GetAttributesNum(arEmbl);
			for(i=0; i<sq; i++)
			{
				arSail = GetAttributeN(arEmbl,i);
				attrName = GetAttributeName(arSail);
				tmpStr = GetAttributeValue(arSail);
				if( CheckAttribute(arSail,"hscale") ) {
					BI_objRetValue.(attrName).hscale = arSail.hscale;
				}
				if( CheckAttribute(arSail,"vscale") ) {
					BI_objRetValue.(attrName).vscale = arSail.vscale;
				}
				if(tmpStr=="1") {
					//BI_objRetValue.(attrName).Gerald = nationFileName;  
					BI_objRetValue.(attrName) = nationFileName;
				} else {
					BI_objRetValue.(attrName).Gerald = tmpStr;
				}
				//BI_objRetValue.(attrName).Gerald = "ships\chuckskull.tga"; // текстура герба (если не указана, то берётся BI_objRetValue.geraldTex или BI_objRetValue.geraldTexPointer)
				//BI_objRetValue.(attrName).hscale = 0.5; // масштаб в размере паруса (0.5 - герб занимает половину паруса)
				//BI_objRetValue.(attrName).vscale = 0.5; // если нет vscale, то используется = scale
			}
			//}
		}
	}

	return &BI_objRetValue;
}

ref procGetRiggingData()
{
	int i,n,s;

	string datName = GetEventData();
	i = GetEventData();
	n = GetEventData();
	s = GetEventData();	// isSpecial Flag ??	
	
	if(datName == "GetShipFlagTexNum")
	{
		aref rCharacter = GetEventData();

		switch(n)
		{
			case HOLLAND: 	BI_intNRetValue[0] = 0; break;						
			case ENGLAND: 	BI_intNRetValue[0] = 1; break;
			case FRANCE: 	BI_intNRetValue[0] = 2; break;
			case SPAIN: 	BI_intNRetValue[0] = 3; break;
			
			case PIRATE: 	
					BI_intNRetValue[0] = GetPirateFlag(rCharacter); 
					BI_intNRetValue[1] = FLAG_PIR; 		
			break;			
		}
		if(n != PIRATE)
		{
			if(s == 1)	BI_intNRetValue[1] = GetShipFlagTextureNum(rCharacter); 	
			else 		BI_intNRetValue[1] = FLAG_CMN; 
		}			
	}
	
	if(datName == "GetTownFlagTexNum")
	{				
		switch(n)
		{
			case HOLLAND: 	BI_intNRetValue[0] = 0; break;						
			case ENGLAND: 	BI_intNRetValue[0] = 1; break;
			case FRANCE: 	BI_intNRetValue[0] = 2; break;
			case SPAIN: 	BI_intNRetValue[0] = 3; break;						
			case PIRATE: 	
				BI_intNRetValue[0] = 0; 		
				BI_intNRetValue[1] = FLAG_PIR; 		
			break;
		}		
		if(n != PIRATE)
		{	
			if(s == 1) BI_intNRetValue[1] = FLAG_FRT; 
			else	   BI_intNRetValue[1] = FLAG_FRT; 	// приходится вот так вот изгаляться, тк не все модели тулом читаются :( 
		}				
	}	
	return &BI_intNRetValue;
}

// --> ugeen
void SetTownFlag(ref loc, object mdl)
{
	if (!CheckAttribute(loc, "townsack")) return;
	int iNation = GetCityNation(loc.townsack);
	if(iNation == PIRATE) 
	{	
		SendMessage(&Flag, "lil", MSG_FLAG_INIT_TOWN, &mdl, iNation);
		return;
	}
	SendMessage(&Flag, "lil", MSG_FLAG_INIT_TOWN, &mdl, iNation);
}

void SetFortFlag(ref rModel)
{
	if (!CheckAttribute(rModel, "fortcmdridx")) return;
	int idx = sti(rModel.fortcmdridx);
	if (idx < 0) return;
	ref chr = GetCharacter(idx);
	int iNation = sti(chr.nation);
	if(iNation == PIRATE) 
	{		
		SendMessage(&Flag, "lil", MSG_FLAG_INIT_TOWN, &rModel, iNation);
		return;
	}		
	SendMessage(&Flag, "lil", MSG_FLAG_INIT_TOWN, &rModel, iNation);	
}

int GetPirateFlag(ref chr)
{
	if(!CheckAttribute(chr,"id")) return 0;
	if(CheckAttribute(chr, "Flags.Pirate")) 
	{
		return sti(chr.Flags.Pirate);
	}	
	string sGroup = GetGroupIDFromCharacter(chr);
	if(sGroup == "") return 0;
	ref cmdr = Group_GetGroupCommander(sGroup);
	if (!CheckAttribute(cmdr, "Flags.Pirate")) 
	{
		cmdr.Flags.Pirate = rand(2);
	}	
	return sti(cmdr.Flags.Pirate); 
}

bool IsShipCommander(ref chr)
{
	string sGroup = GetGroupIDFromCharacter(chr);
	if(sGroup == "") return 0;
	ref cmdr = Group_GetGroupCommander(sGroup);
	if(chr.id == cmdr.id) return true;
	return false;
}

bool IsShipMerchant(ref chr)
{
	if (CheckAttribute(chr, "RealEncounterType") && 
	    CheckAttribute(chr, "Ship.Mode") && 
		chr.Ship.Mode == "trade") return true;
	return false;
}

int GetShipFlagTextureNum(ref chr)
{
	if(!CheckAttribute(chr,"id")) return 0;	
	int iNation = sti(chr.nation);
	
	if(CheckAttribute(chr, "Surrendered")) return FLAG_WHT;
	if(iNation == PIRATE) return FLAG_PIR;
	else
	{		
		//если сдался - выбрасывает белый флаг
		if(CheckAttribute(chr,"surrendered")) return FLAG_WHT;			
		else
		{		
			if(IsCompanion(chr) || IsMainCharacter(chr) || chr.id == "BoatChar") // ГГ , компаньоны, шлюпка у берега
			{
				if(iNation != PIRATE) return FLAG_PER;								
				else				  return FLAG_PIR; 	
			}			
			else
			{			
				// командующие эскадрами
				if(IsShipCommander(chr)) return FLAG_SHP;								
				else
				{
					// купчишки
					if(IsShipMerchant(chr)) return FLAG_MER;								
					// все прочие .. военные патрули, эскорты и т.п.
					else 					return FLAG_FRT;									
				}				
			}			
		}					
	}		
	return FLAG_CMN;
}
// <-- ugeen

void procBISelectShip()
{
	int chrIdx = GetEventData();
	int isMyChr = GetEventData();

	if(chrIdx==nMainCharacterIndex)	chrIdx = -1;

	float fShSpeed = 0.005;
	float fShAmp = 1.0;
	float fShW = 1.0;
	float fShH = 1.0;
	float fTop = 5.0;

	SendMessage(&objShipPointer,"lllfffff",MSG_SP_CHANGESHIP,chrIdx,isMyChr,fShSpeed,fShAmp,fShW,fShH,fTop);
}

ref procGetSmallFlagData()
{
	int chrIdx = GetEventData();
	BI_intNRetValue[0] = 3;
	BI_intNRetValue[1] = 0;
	if( chrIdx >= 0 ) {
		int iNation = sti(Characters[chrIdx].nation);
		switch( iNation )
		{
		case ENGLAND: BI_intNRetValue[1]=3; break;
		case FRANCE: BI_intNRetValue[1]=2; break;
		case SPAIN: BI_intNRetValue[1]=0; break;
		case HOLLAND: BI_intNRetValue[1]=4; break;
		case PIRATE: BI_intNRetValue[1]=5; break;
		//case SMUGGLER: BI_intNRetValue[1]=1; break;
		}

		BI_intNRetValue[2] = 7;
		switch( SeaAI_GetRelation(chrIdx,nMainCharacterIndex) )
		{
			case RELATION_FRIEND:	BI_intNRetValue[2] = 7; break;
			case RELATION_NEUTRAL:	BI_intNRetValue[2] = 7; break;
			case RELATION_ENEMY:	BI_intNRetValue[2] = 6; break;
		}
	}
	return &BI_intNRetValue;
}

void procMastFall()
{
	int chrIdx = GetEventData();
	string mastName = GetEventData();
	int bFirstFall = GetEventData();

	if(chrIdx<0) return;
	int mastNum = strcut(mastName,4,strlen(mastName)-1);

	//trace("For character "+chrIdx+" fall Mast name "+mastName+" has index "+mastNum);
	SendMessage(&Sailors, "lal", MSG_PEOPLES_ON_SHIP_MASTFALL, GetCharacter(chrIdx), mastNum);
}

bool CheckInstantRepairCondition(ref chref)
{
//boal -->
    if (CheckOfficersPerk(chref,"InstantRepair") || MOD_SKILL_ENEMY_RATE >= 10) return false;  // уже в деле
    if (!GetOfficersPerkUsing(chref,"InstantRepair")) return false;  // можно включить?
//boal <--

	float chrShipHP = GetHullPercent(chref);
	float chrShipSP = GetSailPercent(chref);

	bool bYesHPRepair = chrShipHP < InstantRepairRATE;// boal 23.01.2004
	bool bYesSPRepair = chrShipSP < InstantRepairRATE; // boal 23.01.2004

	if( bYesHPRepair )	{ bYesHPRepair = GetCargoGoods(chref,GOOD_PLANKS)>0; }
	if( bYesSPRepair )	{ bYesSPRepair = GetCargoGoods(chref,GOOD_SAILCLOTH)>0; }

	return bYesHPRepair || bYesSPRepair;
}

void BI_PerkAgainUsable()
{
	BI_SetCommandMode(-1,-1,-1,-1);
}

float GetRepairGoods(bool bIsHull, ref chref)
{
	float fGoodsQ = 0.0;

	if( bIsHull )
	{
		if (FleetService_IsShip(chref)) fGoodsQ = SquadReserve_Goods(chref, GOOD_PLANKS, false);
		else fGoodsQ = GetCargoGoods(chref,GOOD_PLANKS);
		if( CheckAttribute(chref,"RepairMaterials.forHull") )   // погрешность округления списания колва досок за процент
		{	
			fGoodsQ += stf(chref.RepairMaterials.forHull);
		}
	}
	else
	{
		if (FleetService_IsShip(chref)) fGoodsQ = SquadReserve_Goods(chref, GOOD_SAILCLOTH, false);
		else fGoodsQ = GetCargoGoods(chref,GOOD_SAILCLOTH);
		if( CheckAttribute(chref,"RepairMaterials.forSails") )
		{	
			fGoodsQ += stf(chref.RepairMaterials.forSails);
		}
	}

	return fGoodsQ;
}

void RemoveRepairGoods(bool bIsHull, ref chref, float matQ)
{
	if (matQ <= 0.0) return;
	if (FleetService_IsShip(chref))
	{
		int goodID = GOOD_SAILCLOTH;
		string credit = "forSails";
		if (bIsHull)
		{
			goodID = GOOD_PLANKS;
			credit = "forHull";
		}
		float remainder = 0.0;
		if (CheckAttribute(chref, "RepairMaterials." + credit)) remainder = stf(chref.RepairMaterials.(credit));
		if (matQ > remainder)
		{
			float needed = matQ - remainder;
			int quantity = makeint(needed);
			if (quantity < needed) quantity++;
			int available = SquadReserve_Goods(chref, goodID, false);
			if (quantity > available) quantity = available;
			SquadReserve_Remove(chref, goodID, quantity, false);
			remainder += quantity;
		}
		remainder -= matQ;
		if (remainder > 0.0) chref.RepairMaterials.(credit) = remainder;
		else DeleteAttribute(chref, "RepairMaterials." + credit);
		return;
	}
	int nGoodsQ = 0;
	float fGoodsQ = GetRepairGoods(bIsHull,chref);

	if( bIsHull )
	{
		if(fGoodsQ<=matQ)	{ DeleteAttribute(chref,"RepairMaterials.forHull"); }
		else
		{
			fGoodsQ -= matQ;
			nGoodsQ = makeint(fGoodsQ);
			chref.RepairMaterials.forHull = fGoodsQ - nGoodsQ;
		}
		SetCharacterGoods(chref,GOOD_PLANKS,nGoodsQ);
	}
	else
	{
		if(fGoodsQ<=matQ)	{ DeleteAttribute(chref,"RepairMaterials.forSails"); }
		else
		{
			fGoodsQ -= matQ;
			nGoodsQ = makeint(fGoodsQ);
			chref.RepairMaterials.forSails = fGoodsQ - nGoodsQ;
		}
		SetCharacterGoods(chref,GOOD_SAILCLOTH,nGoodsQ);
	}

}

float GetRigDamage(int shootIdx, int iBallType, ref damage_chr)
{
	ref rBall = GetGoodByType(iBallType);
	float explosiveShare = 0.0;
	if (CheckAttribute(rBall, "ExplosiveShare")) explosiveShare = stf(rBall.ExplosiveShare);
	float speedRatio = 1.0;
	if (CheckAttribute(AIBalls, "CurrentBallSpeedRatio") && stf(AIBalls.CurrentBallSpeedRatio) > 0.0)
		speedRatio = stf(AIBalls.CurrentBallSpeedRatio);
	float fDistanceDamageMultiply = explosiveShare + (1.0 - explosiveShare) * 1.15 * speedRatio * speedRatio;
	if (iBallType == GOOD_AIRBURST && sti(AIBalls.CurrentAirburstDetonated))
		fDistanceDamageMultiply = Ball_AirburstPower(stf(AIBalls.CurrentAirburstDistance));
	float fDmgRig = fDistanceDamageMultiply * stf(rBall.DamageRig);
	//float fDmgRig = stf(rBall.DamageRig);
    if (shootIdx>=0 )
	{
		ref shoot_chr = GetCharacter(shootIdx);
		if (CheckOfficersPerk(shoot_chr,"CannonProfessional") )	{ fDmgRig *= 1.3; }
		else
		{
			if( CheckOfficersPerk(shoot_chr,"SailsDamageUp") )	{ fDmgRig *= 1.15; }
		}
	}

	if (CheckOfficersPerk(damage_chr,"ShipDefenseProfessional") )	{ fDmgRig *= 0.65; } // fix
	else
	{
		if (CheckOfficersPerk(damage_chr,"AdvancedBattleState") )	{ fDmgRig *= 0.75; } // fix
		else
		{
			if (CheckOfficersPerk(damage_chr,"BasicBattleState") )	{ fDmgRig *= 0.85; } // fix
		}
	}
	return Ship_SailHitDamageToSP(damage_chr, fDmgRig);
}

void MakeSailDmg(int chrIdx, float dmg)
{
	object objSail;
	if( !GetEntity(&objSail,"sail") )
	{
		return;
	}
	int iSailsUpgrade = 1;
	if(!CheckAttribute(&characters[chrIdx], "upgrades.sails"))
	{
		characters[chrIdx].upgrades.sails = 1;
	}
	//убираем 1 вариант апгрейда (паруса по умолчанию))
	iSailsUpgrade = sti(characters[chrIdx].upgrades.sails) - 1;
	dmg = dmg + ((dmg/100)*iSailsUpgrade*5);
	SendMessage(&objSail,"lslf", MSG_SAIL_SCRIPT_PROCESSING,"RandomSailsDmg", chrIdx,dmg);
}

ref ProcessRandomSailDmg()
{
	BI_g_fRetVal = 0.0;
	//"lslfflll"
	int chrIdx = GetEventData();
	string nodeName = GetEventData();
	int grNum = GetEventData();
	float fDmg = GetEventData();
	float fSPow = GetEventData();
	int hc_new = GetEventData();
	int mhc = GetEventData();
	int hdat_new = GetEventData();

	if(chrIdx<0) return &BI_g_fRetVal;
	ref chref = GetCharacter(chrIdx);
	if(LAi_IsImmortal(chref)) return &BI_g_fRetVal;

	aref arSail;
	string groupName = ""+grNum;
	makearef(arSail,chref.ship.sails.(nodeName).(groupName));

	int hc_old = 0;
	if( CheckAttribute(arSail,"hc") )	hc_old = sti(arSail.hc);
	float fDmg_old = 0.0;
	if( CheckAttribute(arSail,"dmg") )	fDmg_old = stf(arSail.dmg);

	int itmp = hc_new;
	float sailDmgMax = GetCharacterShipSP(chref) * fSPow;

	float fTopDmg = sailDmgMax;
	if(itmp<mhc)	fTopDmg = GetNeedDmgFromHole(itmp+1,sailDmgMax,mhc) - 0.0001;
	if(fTopDmg>fDmg_old+fDmg)	fTopDmg = fDmg_old+fDmg;

	fDmg = fTopDmg-fDmg_old;
	if(fDmg<=0.0)	return &BI_g_fRetVal;
	chref.ship.SP = stf(chref.ship.SP)-fDmg;

	itmp = GetNeedHoleFromDmg(fTopDmg,sailDmgMax,mhc);
	if(itmp>hc_old)
	{
		BI_g_fRetVal = fDmg;
		arSail.hc = hc_new;
		arSail.hd = hdat_new;
	}
	else
	{
		BI_g_fRetVal = -fDmg;
		if( !CheckAttribute(arSail,"hc") )	arSail.hc = 0;
		if( !CheckAttribute(arSail,"hd") )	arSail.hd = 0;
	}

	arSail.mhc = mhc;
	arSail.sp = fSPow;
	arSail.dmg = fTopDmg;

	return &BI_g_fRetVal;
}

void procSetUsingAbility()
{
	//Log_Info("procSetUsingAbility");
	int q;
	int chIdx = GetEventData();
	int mainIdx = sti(pchar.index);
	aref aroot,arcur;
	string tmpStr;

	if( chIdx<0 || CharacterIsDead(GetCharacter(chIdx)) )
	{
		makearef(aroot,BattleInterface.AbilityIcons);
		q = GetAttributesNum(aroot);
		for(int i=0; i<q; i++)
		{
			arcur = GetAttributeN(aroot,i);
			arcur.enable = false;
		}
		return;
	}

	// для главного персонажа
	if(mainIdx==chIdx)
	{
		BattleInterface.Commands.Brander.enable			= false;
		//BattleInterface.AbilityIcons.Troopers.enable		= false;

        //if (bBettaTestMode) BattleInterface.AbilityIcons.InstantBoarding.enable	= bAttack;
		////////////////////////////////////////////
		BattleInterface.Commands.ImmediateReload.enable	= false; //GetCharacterPerkUsing
        if (!CheckOfficersPerk(pchar, "ImmediateReload") && GetOfficersPerkUsing(pchar, "ImmediateReload"))
        {
            BattleInterface.Commands.ImmediateReload.enable = true;
        }
		BattleInterface.Commands.LightRepair.enable		= false;
		if (!CheckOfficersPerk(pchar, "LightRepair") && GetOfficersPerkUsing(pchar,"LightRepair"))
		{
            float maxRepPchar = BI_SlowRepairLimit(pchar);
            if(GetHullPercent(pchar)<maxRepPchar || GetSailPercent(pchar)<maxRepPchar)
			{
                BattleInterface.Commands.LightRepair.enable = true;
			}
		}
		BattleInterface.Commands.InstantRepair.enable	= CheckInstantRepairCondition(pchar);
		BattleInterface.Commands.Turn180.enable = false;
		if (!CheckOfficersPerk(pchar, "Turn180") && GetOfficersPerkUsing(pchar, "Turn180"))
        {
			BattleInterface.Commands.Turn180.enable = true;
        }
		// Set items abilities
		q = FindQuestUsableItem(&arcur,0);
		while( q>0 )
		{
			tmpStr = arcur.id;
			if( GetCharacterItem(pchar,arcur.id)>0 )
			{
				BattleInterface.AbilityIcons.(tmpStr).enable	= true;
				BattleInterface.AbilityIcons.(tmpStr).picNum	= arcur.quest.pic;
				BattleInterface.AbilityIcons.(tmpStr).texNum	= 9;
				BattleInterface.AbilityIcons.(tmpStr).event		= arcur.id;
				BattleInterface.AbilityIcons.(tmpStr).quest		= arcur.quest;
			}
			else
			{
				BattleInterface.AbilityIcons.(tmpStr).enable	= false;
			}
			q = FindQuestUsableItem(&arcur,q+1);
		}
	}

	else
	{
		BattleInterface.Commands.Brander.enable			= false;
		if(bAttack && GetRemovable(GetCharacter(chIdx)) && GetOfficersPerkUsing(pchar,"Brander"))
		{
			BattleInterface.Commands.Brander.enable		= true;
		}
		//BattleInterface.AbilityIcons.Troopers.enable		= GetCharacterPerkUsing(pchar,"Troopers");

		BattleInterface.Commands.InstantRepair.enable	= false;
		BattleInterface.Commands.InstantRepair.enable	= CheckInstantRepairCondition(GetCharacter(chIdx));
		BattleInterface.Commands.ImmediateReload.enable	= GetCharacterPerkUsing(GetCharacter(chIdx), "ImmediateReload");//false;
		BattleInterface.Commands.InstantBoarding.enable	= false;
		BattleInterface.Commands.LightRepair.enable		= false;
		if (GetCharacterPerkUsing(GetCharacter(chIdx),"LightRepair"))
		{
            ref chOfficer = GetCharacter(chIdx);
            float maxRepOff = BI_SlowRepairLimit(chOfficer);
            if(GetHullPercent(chOfficer)<maxRepOff || GetSailPercent(chOfficer)<maxRepOff)
			{
                BattleInterface.Commands.LightRepair.enable = true;
			}
		}
		BattleInterface.Commands.Turn180.enable			= GetCharacterPerkUsing(GetCharacter(chIdx), "Turn180");//false;
	}
}

ref procCheckEnableLocator()
{
	BI_intRetValue = true;

	string comName = GetEventData();
	aref arLoc = GetEventData();

	if(comName=="BI_SailTo")
	{
		if( CheckAttribute(&AISea,"Island") && CheckAttribute(arLoc,"name") )
		{
			BI_intRetValue = Island_isGotoEnableLocal(AISea.Island,arLoc.name);
		}
	}

	return &BI_intRetValue;
}

ref procCheckEnableShip()
{
	BI_intRetValue = true;

	string comName = GetEventData();
	int cn = GetEventData();

	ref rCommander;

	if(cn>=0)
	{
		switch(comName)
		{
		case "BI_InstantBoarding":
			BI_intRetValue = true;
		break;
		
		/*case "BI_Speak":
			BI_intRetValue = true;
		break;*/
		}
	}

	return &BI_intRetValue;
}

void BI_ProcessControlPress()
{
	string ControlName = GetEventData();
	if( sti(InterfaceStates.Launched) != 0 ) {return;}

	switch(ControlName)
	{
		case "hk_charge1":
			PlaySound("ChargeBalls");
			Ship_ChangeCharge(pchar, GOOD_BALLS);
		break;
	
		case "hk_charge2":
			LaunchInfoMessage(2); // сообщение о картечи
			PlaySound("ChargeGrapes");
			Ship_ChangeCharge(pchar, GOOD_GRAPES);
		break;
	
		case "hk_charge3":
			PlaySound("ChargeKnippels");
			Ship_ChangeCharge(pchar, GOOD_KNIPPELS);
		break;
	
		case "hk_charge4":
			PlaySound("ChargeBombs");
			Ship_ChangeCharge(pchar, GOOD_BOMBS);
		break;
		case "hk_charge5":
			PlaySound("ChargeBalls");
			Ship_ChangeCharge(pchar, GOOD_DARTS);
		break;
		case "hk_charge6":
			PlaySound("ChargeBombs");
			Ship_ChangeCharge(pchar, GOOD_AIRBURST);
		break;
		
		case "BICommandsActivate": 
			PlaySound("OK"); // boal даёшь звуки!
		break;
	}
}

ref procGetSRollSpeed()
{
	int chrIdx = GetEventData();
	BI_g_fRetVal = 0.0;
	if(chrIdx>=0) BI_g_fRetVal = GetRSRollSpeed(GetCharacter(chrIdx));
	return &BI_g_fRetVal;
}
// скорость подъема паруса
float GetRSRollSpeed(ref chref)
{
	int iShip = sti(chref.ship.type);
	if( iShip<0 || iShip>=REAL_SHIPS_QUANTITY ) {return 0.0;}
	
	float fRollSpeed = 0.5 + 0.05 * makefloat( GetSummonSkillFromNameToOld(chref,SKILL_SAILING) ); //fix skill
	int crewQ = GetCrewQuantity(chref);
	//int crewMin = sti(RealShips[iShip].MinCrew);
	if (!CheckAttribute(&RealShips[iShip], "MaxCrew"))
	{
		Log_TestInfo("GetRSRollSpeed нет MaxCrew у корабля НПС ID=" + chref.id);
		return 0.0;
	}
 	int crewMax = sti(RealShips[iShip].MaxCrew);
 	int crewOpt = sti(RealShips[iShip].OptCrew);//boal
 	if (crewMax < crewQ) crewQ  = crewMax; // boal
	//if(crewQ < crewMin) fRollSpeed *= makefloat(crewQ)/makefloat(2*crewMin);
	//fRollSpeed = fRollSpeed * (0.5 + makefloat(crewQ)/makefloat(2*crewMax)); // уменьшение скорости разворота от команды
	//fRollSpeed = fRollSpeed * makefloat(crewQ)/makefloat(crewMax);
	// опыт матросов 
	float  fExp;
	
	if (crewOpt <= 0) crewOpt = 0; // fix для профилактики деления на ноль
	
	fExp = 0.05 + stf(GetCrewExp(chref, "Sailors") * crewQ) / stf(crewOpt * GetCrewExpRate());
	if (fExp > 1) fExp = 1;
	fRollSpeed = fRollSpeed * fExp;
	// мораль
	float  fMorale = stf(stf(GetCharacterCrewMorale(chref)) / MORALE_MAX);
	fRollSpeed = fRollSpeed * (0.7 + fMorale / 2.0);

	if (iArcadeSails != 1)
	{
		fRollSpeed = fRollSpeed / 2.5;
	}
	if(CheckOfficersPerk(chref, "SailsMan"))
	{
		fRollSpeed = fRollSpeed * 1.1; // 10%
	}
	return fRollSpeed;
}

ref BI_GetLandData()
{
	int iTmp;
	string attrName;
	aref arLoc, arIsl, arList;
	arLoc = GetEventData();

	BI_intNRetValue[0] = 0;
	BI_intNRetValue[1] = BI_RELATION_NEUTRAL;
	BI_intNRetValue[2] = -1;
	BI_intNRetValue[3] = -1;
	BI_intNRetValue[4] = -1;
	BI_intNRetValue[5] = -1;
	BI_intNRetValue[6] = 0;

	if( CheckAttribute(arLoc,"fort.model") )
	{
		BI_intNRetValue[0] = 1; // тип форт
		int chrIdx = Fort_FindCharacter(AISea.Island,"reload",arLoc.name);
		if(chrIdx>=0)
		{
			switch( SeaAI_GetRelation(chrIdx,nMainCharacterIndex) )
			{
			case RELATION_FRIEND:	BI_intNRetValue[1] = BI_RELATION_FRIEND; break;
			case RELATION_NEUTRAL:	BI_intNRetValue[1] = BI_RELATION_NEUTRAL; break;
			case RELATION_ENEMY:	BI_intNRetValue[1] = BI_RELATION_ENEMY; break;
			}
			BI_intNRetValue[5] = chrIdx;
		}
	}
	else
	{
		if( CheckAttribute(arLoc,"istown") && arLoc.istown=="1" )
		{
			iTmp = FindLocation( arLoc.go );
			if( iTmp>=0 ) {
				iTmp = FindColony( Locations[iTmp].fastreload );
				if( iTmp>=0 ) {
					BI_intNRetValue[0] = 2; // тип город
					switch( GetNationRelation2MainCharacter(sti(Colonies[iTmp].nation)) )
					{
					case RELATION_FRIEND:	BI_intNRetValue[1] = BI_RELATION_FRIEND; break;
					case RELATION_NEUTRAL:	BI_intNRetValue[1] = BI_RELATION_NEUTRAL; break;
					case RELATION_ENEMY:	BI_intNRetValue[1] = BI_RELATION_ENEMY; break;
					}
					BI_intNRetValue[6] = sti(Colonies[iTmp].disease);
				}
			}
		}
		else
		{// не форт, не город - бухта!
			BI_intNRetValue[0] = 3; // тип бухта
		}
	}
	/*if( CheckAttribute(arLoc,"tex") && CheckAttribute(arLoc,"pic") )
	{
		makearef( arIsl, Islands[FindIsland(AISea.Island)] );
		attrName = "InterfaceTextures." + arLoc.tex;
		if( CheckAttribute(arIsl,attrName) )
		{
			BI_intNRetValue[2] = AddTextureToList( &BattleInterface, arIsl.(attrName), sti(arIsl.(attrName).h)*2, sti(arIsl.(attrName).v) );
			BI_intNRetValue[3] = sti(arLoc.pic);
			BI_intNRetValue[4] = sti(arLoc.pic) + sti(arIsl.(attrName).h);
		}
	}*/

	int g_LocLngFileID = LanguageOpenFile("LocLables.txt");
	if( CheckAttribute(arLoc,"label") ) {
		arLoc.labelLoc = LanguageConvertString(g_LocLngFileID,arLoc.label);
		if( arLoc.labelLoc == "" ) {
			Trace("Warning! Language: string <"+arLoc.label+"> hav`t translation into file <LocLables.txt>");
		}
	}
	LanguageCloseFile(g_LocLngFileID);

	if( BI_intNRetValue[2]<0 || BI_intNRetValue[3]<0 )
	{
		BI_intNRetValue[2] = 0;//AddTextureToList( &BattleInterface, "battle_interface\cicons_locators.tga", 8, 1 );
		switch (BI_intNRetValue[0])
		{
			case 1: // форт
				BI_intNRetValue[3] = 62;
				BI_intNRetValue[4] = 46;
			break;
			case 2: // город
				BI_intNRetValue[3] = 63;
				BI_intNRetValue[4] = 47;
            break;
            case 3: // бухта
				BI_intNRetValue[3] = 31;
				BI_intNRetValue[4] = 15;
            break;
		}
	}

	return &BI_intNRetValue;
}

int GetTargChrIndex(int targNum, string locName)
{
	if(targNum==-1) {
		return Fort_FindCharacter(AISea.Island,"reload",locName);
	} else {
		return targNum;
	}
}

bool CheckSuccesfullBoard(ref rBoarderChr, ref rSieger)
{
	if (bBettaTestMode) return true;
	if (LAi_IsDead(rSieger)) return false;  // fix
	// skill = 1 -> k = 0.5; skill = 10 -> k = 2.0
	float k = 0.333 + GetSummonSkillFromNameToOld(rBoarderChr, SKILL_SNEAK)*0.167;

	// skill = 1 -> limit = 0.45 -> 0.2^0.5 (20%);   skill = 10 -> limit = 0.81 -> 0.9^2 (90%)
	float topLimit = 0.41 + GetSummonSkillFromNameToOld(rBoarderChr, SKILL_GRAPPLING)*0.04;

	if( pow(rand(1000)/1000.0, k) < topLimit ) return true;
	return false;
}

// НОВОЕ ГПК патч 1.2.3
// рандомный герб на парус
void SetRandGeraldSail(ref chr, int nation)
{
	string ret = "";
	int    st = GetCharacterShipType(chr);
	ref    shref;
	
	// 1.2.3 переделка на герб привязан к кораблю, то есть при обмене сохранится
	if (st != SHIP_NOTUSED)
	{
		shref = GetRealShip(st); 
		switch (nation)
		{
		    case ENGLAND:
		        ret = "eng_" + (1 + rand(4));
		    break;
	
	        case FRANCE:
	            ret = "fra_" + (1 + rand(5));
	        break;
	
	        case SPAIN:
	            ret = "spa_" + (1 + rand(4));
	        break;
	
	        case HOLLAND:
	            ret = "hol_" + (1 + rand(3));
	        break;
	
	        case PIRATE:
	            ret = "pir_" + (1 + rand(5));
	        break;
		}
		shref.ShipSails.Gerald_Name = ret + ".tga.tx";
	}		
}

void SetSailsColor(ref chr, int col)
{
	int    st = GetCharacterShipType(chr);
	ref    shref;
	
	if (st != SHIP_NOTUSED)
	{
		shref = GetRealShip(st); 
		
		shref.SailsColorIdx   = col;
		shref.ShipSails.SailsColor = SailsColors[col].color;
	}		
}

// Warship 04.06.09 Проверка, можно ли на паруса корабля персонажа поставить герб
bool CanSetSailsGerald(ref _char)
{
	int shipClass = GetCharacterShipClass(_char); // Если корабля нет, вернёт 7 (лодка)
	
	if(shipClass > 4) // Проверка на класс корабля > 4
	{
		return false;
	}

	return true;
}

// Emergency main-mast repair. Ship.Masts is the existing persisted damage owner.
object BI_MastRepairQuote;
#event_handler("BI_MastRepairCommit", "BI_MastRepairCommit");

bool BI_MastRepairSafe()
{
    return bSeaActive && !bSeaReloadStarted && !bDeckBoatStarted &&
        !bDisableMapEnter && !bStorm && !bTornado && !LAi_IsDead(pchar) &&
        CheckEnemyCompanionDistance2GoAway(false) && GetCrewQuantity(pchar) > 0;
}

int BI_MastRepairMainNumber(string name)
{
    if (strlen(name) < 5 || strcut(name, 0, 3) != "mast") return 0;
    return sti(strcut(name, 4, strlen(name) - 1));
}

int BI_MastRepairHours(ref captain)
{
    float skill = GetSummonSkillFromName(captain, SKILL_REPAIR) / 100.0;
    if (skill < 0.0) skill = 0.0;
    if (skill > 1.0) skill = 1.0;
    float crew = GetCrewQuantity(captain) / makefloat(GetOptCrewQuantity(captain));
    if (crew < 0.0) crew = 0.0;
    if (crew > 1.0) crew = 1.0;
    int learned = 0;
    int available = 0;
    aref perks, perk;
    makearef(perks, ChrPerksList.list);
    for (int i = 0; i < GetAttributesNum(perks); i++)
    {
        perk = GetAttributeN(perks, i);
        if (!CheckAttribute(perk, "OfficerType") || perk.OfficerType != "carpenter") continue;
        available++;
        if (CheckOfficersPerk(captain, GetAttributeName(perk))) learned++;
    }
    float mastery = 1.0;
    if (available > 0) mastery = learned / makefloat(available);
    float efficiency = skill * (0.5 + 0.5 * mastery) * (0.5 + 0.5 * crew);
    float duration = 72.0 - 64.0 * efficiency;
    int hours = makeint(duration);
    if (hours < duration) hours++;
    return hours;
}

// Same quote owner for menu eligibility, confirmation and commit-time validation.
bool BI_MastRepairPlan(ref captain, ref plan)
{
    DeleteAttribute(plan, "");
    if (!CheckAttribute(captain, "Ship.Masts") || GetOptCrewQuantity(captain) <= 0) return false;
    aref masts, mast;
    makearef(masts, captain.Ship.Masts);
    int total = 0;
    int standing = 0;
    string damage = "";
    for (int i = 0; i < GetAttributesNum(masts); i++)
    {
        mast = GetAttributeN(masts, i);
        int number = BI_MastRepairMainNumber(GetAttributeName(mast));
        damage += GetAttributeName(mast) + ":" + GetAttributeValue(mast) + ";";
        if (number <= 0 || number >= 100) continue;
        total++;
        if (stf(GetAttributeValue(mast)) < 1.0) standing++;
    }
    int limit = total * 3 / 5;
    int count = limit - standing;
    if (count <= 0) return false;
    float perMast = 100.0 * GetHullPPP(captain) / total;
    if (perMast <= 0.0) return false;
    int affordable = makeint(GetRepairGoods(true, captain) / perMast);
    if (count > affordable) count = affordable;
    if (count <= 0) return false;
    plan.captain = captain.index;
    plan.ship = captain.Ship.Type;
    plan.damage = damage;
    plan.count = count;
    plan.total = total;
    plan.standing = standing;
    plan.materials = count * perMast;
    plan.hours = BI_MastRepairHours(captain);
    return true;
}

void BI_MastRepairRefresh(int mainIndex, int selectedIndex)
{
    object plan;
    BattleInterface.Commands.MastRepair.enable = selectedIndex == mainIndex &&
        BI_MastRepairSafe() && BI_MastRepairPlan(pchar, &plan);
}

string BI_MastRepairText()
{
    float credit = 0.0;
    if (CheckAttribute(pchar, "RepairMaterials.forHull")) credit = stf(pchar.RepairMaterials.forHull);
    float needed = stf(BI_MastRepairQuote.materials) - credit;
    if (needed < 0.0) needed = 0.0;
    int boards = makeint(needed);
    if (boards < needed) boards++;
    int hours = sti(BI_MastRepairQuote.hours);
    string time = hours + " ч.";
    if (hours == 72) time = "3 дня";
    return "Поднять мачты: " + BI_MastRepairQuote.count + " (будет " +
        (sti(BI_MastRepairQuote.standing) + sti(BI_MastRepairQuote.count)) + " из " +
        BI_MastRepairQuote.total + ")." + NewStr() + "Доски: " + boards + ". Время: " + time +
        NewStr() + "Время будет пропущено. В море доступно до 60% мачт.";
}

void BI_MastRepairCancel()
{
    DeleteAttribute(&BI_MastRepairQuote, "");
}

void BI_MastRepairOpen()
{
    if (sti(InterfaceStates.Launched)) return;
    BI_MastRepairCancel();
    if (!BI_MastRepairSafe() || !BI_MastRepairPlan(pchar, &BI_MastRepairQuote)) return;
    LaunchLeaveBattleScreen();
    if (!sti(InterfaceStates.Launched)) BI_MastRepairCancel();
}

void BI_MastRepairAccept()
{
    if (!CheckAttribute(&BI_MastRepairQuote, "captain")) return;
    BI_MastRepairQuote.accepted = true;
    PostEvent("BI_MastRepairCommit", 100);
}

void BI_MastRepairRestore(ref captain, int count)
{
    object repaired;
    aref masts, mast, part;
    makearef(masts, captain.Ship.Masts);
    for (int i = 0; i < GetAttributesNum(masts) && count > 0; i++)
    {
        mast = GetAttributeN(masts, i);
        int number = BI_MastRepairMainNumber(GetAttributeName(mast));
        if (number <= 0 || number >= 100 || stf(GetAttributeValue(mast)) < 1.0) continue;
        for (int j = 0; j < GetAttributesNum(masts); j++)
        {
            part = GetAttributeN(masts, j);
            int child = BI_MastRepairMainNumber(GetAttributeName(part));
            if (child == number || child / 100 == number)
            {
                string name = GetAttributeName(part);
                masts.(name) = 0.0;
                repaired.(name) = true;
            }
        }
        count--;
    }
    // Rehang only the rig belonging to the raised masts; other sail damage stays.
    aref sails, yard, sail;
    makearef(sails, captain.Ship.Sails);
    for (i = 0; i < GetAttributesNum(sails); i++)
    {
        yard = GetAttributeN(sails, i);
        for (j = 0; j < GetAttributesNum(yard); j++)
        {
            sail = GetAttributeN(yard, j);
            if (!CheckAttribute(sail, "mastFall")) continue;
            if (!CheckAttribute(&repaired, sail.mastFall)) continue;
            sail.dmg = 0.0;
            sail.hc = 0;
            sail.hd = 0;
            DeleteAttribute(sail, "mastFall");
        }
    }
    captain.Ship.SP = CalculateShipSP(captain);
}

void BI_MastRepairCommit()
{
    if (!CheckAttribute(&BI_MastRepairQuote, "accepted")) return;
    object quoted;
    CopyAttributes(&quoted, &BI_MastRepairQuote);
    BI_MastRepairCancel();
    object current;
    if (sti(InterfaceStates.Launched) || !BI_MastRepairSafe() ||
        !BI_MastRepairPlan(pchar, &current)) return;
    if (quoted.captain != current.captain || quoted.ship != current.ship ||
        quoted.damage != current.damage || quoted.count != current.count ||
        stf(quoted.materials) != stf(current.materials) || quoted.hours != current.hours)
    {
        Log_SetStringToLog("Условия ремонта изменились. Откройте ремонт мачт ещё раз.");
        return;
    }
    object before;
    aref ship;
    makearef(ship, pchar.Ship);
    CopyAttributes(&before, ship);
    BI_MastRepairRestore(pchar, sti(quoted.count));
    int restored = SendMessage(pchar, "l", MSG_SHIP_REPAIR_MASTS);
    if (restored != sti(quoted.count))
    {
        aref saved, target;
        makearef(saved, before.Masts);
        makearef(target, pchar.Ship.Masts);
        CopyAttributes(target, saved);
        DeleteAttribute(pchar, "Ship.Sails");
        if (CheckAttribute(&before, "Sails"))
        {
            makearef(saved, before.Sails);
            makearef(target, pchar.Ship.Sails);
            CopyAttributes(target, saved);
        }
        pchar.Ship.SP = before.SP;
        Log_SetStringToLog("Не удалось поднять мачты. Доски и время сохранены.");
        return;
    }
    RemoveRepairGoods(true, pchar, stf(quoted.materials));
    WaitDate("", 0, 0, 0, sti(quoted.hours), 0);
    Sea_ReconcileCabinSleepEnvironment();
    RefreshBattleInterface();
    Log_SetStringToLog("Мачты подняты: " + restored + ". Ремонт занял " + quoted.hours + " ч.");
}
