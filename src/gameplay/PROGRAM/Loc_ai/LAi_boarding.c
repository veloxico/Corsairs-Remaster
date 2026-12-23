// логика абордажа, переработка boal 28.04.06
// многопалубный абордаж, Jason
#define BRDLT_SHIP	0
#define BRDLT_FORT	1

#define BRDLT_MAXCREW 60

#define LOCINITBRD_DEFAULTLOCATION "BOARDING_U_H_CS_T12"
#define LOCINITBRD_DEFAULTLOCATION_FORT "Any_fort_1"

#define MAX_GROUP_SIZE   24

bool   IsFort = false; 
int    boarding_location = -1;
int    Boarding_ReloadDeck = -1; // deck whose onward transition is already open
int    boarding_location_type = -1;
object boarding_fader;
// Bound only after this boarding enemy's cabin has actually loaded and filled.
object boarding_loot;


int   boarding_player_crew = 0;
int   boarding_officers    = 0;
float boarding_player_base_crew    = 0.0; //boal
float boarding_player_crew_per_chr = 1.0;
int   boarding_player_crew_start   = 0; //sd

int   boarding_enemy_crew = 0;
float boarding_enemy_base_crew    = 0.0;
float boarding_enemy_crew_per_chr = 1.0;
int   boarding_enemy_crew_start   = 0; //sd

ref    boarding_enemy;
object boarding_adr[4];
float  boarding_exp = 0;
float  boarding_player_hp = 40;
float  boarding_enemy_hp = 40;
int    boarding_echr_index = -1;
int    boarding_erank = 10;
bool   LAi_boarding_process = false;
bool   Surrendered = false; // сдача в плен

int inside_ecrew_1, inside_ecrew_2;

//Процес абордажа
bool LAi_IsBoardingProcess()
{
	return LAi_boarding_process;
}

//Получить картинку для перехода в абордаж
string LAi_GetBoardingImage(ref echr, bool isMCAttack)
{
	ref mchr = GetMainCharacter();
	string deckID = "";
	isMCAttack   = true;// boal 110804 fix всегда герой
	if(isMCAttack)
	{
		deckID = GetShipLocationID(echr);
	}else{
		deckID = GetShipLocationID(mchr);
	}
	int locID = -1;
	if(deckID != "")
	{
		locID = FindLocation(deckID);
		if(locID < 0)
		{
			Trace("Boarding: ship location not found <" + deckID + ">, set default");
			deckID = "";
		}
	}
	if(locID >= 0)
	{
		if(CheckAttribute(&Locations[locID], "image"))
		{
			if(Locations[locID].image != "")
			{
				return GetRandomLoadingPic(Locations[locID].image);
			}
		}
	}
	return "loading\battle_" + rand(2) + ".tga";
}


int Boarding_CabinLootMode()
{
	if (!CheckAttribute(pchar, "BoardingLootMode")) return 0;
	int mode = sti(pchar.BoardingLootMode);
	if (mode < 0 || mode > 2) return 0;
	return mode;
}

void Boarding_SetCabinLootMode(int mode)
{
	if (mode < 0 || mode > 2) return;
	pchar.BoardingLootMode = mode;
	if (!Boarding_CabinLootReady() || !CheckAttribute(&boarding_loot, "cleared") || CheckAttribute(&boarding_loot, "done")) return;
	Boarding_InspectCabinLoot();
	DeleteAttribute(&boarding_loot, "offered");
	// Apply after the thoughts dialogue closes, never inside another dialogue.
	PostEvent("Boarding_CabinLootDialog", 500);
}

bool Boarding_CabinLootReady()
{
	if (!LAi_boarding_process || boarding_location_type != BRDLT_SHIP) return false;
	if (!CheckAttribute(&boarding_loot, "location")) return false;
	if (sti(boarding_loot.location) != boarding_location || boarding_location < 0) return false;
	if (pchar.location != Locations[boarding_location].id) return false;
	if (!IsEntity(&Locations[boarding_location])) return false;
	if (!CheckAttribute(&Locations[boarding_location], "CabinType")) return false;
	if (sti(boarding_loot.enemy) != sti(boarding_enemy.index)) return false;
	return boarding_loot.enemyId == boarding_enemy.id;
}

bool Boarding_IsProtectedLoot(string itemID)
{
	aref item;
	if (Items_FindItem(itemID, &item) < 0) return true;
	if (CheckAttribute(item, "quest") || CheckAttribute(item, "unique")) return true;
	if (CheckAttribute(item, "gold") || IsQuestUsedItem(itemID)) return true;
	if (CheckAttribute(item, "ItemType"))
	{
		if (item.ItemType == "QUESTITEMS" || item.ItemType == "MAP" || item.ItemType == "BOOK") return true;
	}
	// Missing rarity is unknown, not permission to sweep a unique reward.
	if (!CheckAttribute(item, "rare")) return true;
	return stf(item.rare) < 0.01;
}

bool Boarding_HasProtectedCabinLoot()
{
	if (!Boarding_CabinLootReady()) return true;
	aref boxLocator, items;
	ref cabin = &Locations[boarding_location];
	for (int box = 1; box < MAX_HANDLED_BOXES; box++)
	{
		string name = "box" + box;
		// Match Box_OnLoadLocation: stale attributes without a locator are not loot.
		if (!FindLocator(cabin.id, name, &boxLocator, true)) break;
		if (!CheckAttribute(cabin, name + ".items")) continue;
		makearef(items, cabin.(name).items);
		for (int i = 0; i < GetAttributesNum(items); i++)
		{
			aref entry = GetAttributeN(items, i);
			if (sti(GetAttributeValue(entry)) <= 0) continue;
			if (Boarding_IsProtectedLoot(GetAttributeName(entry))) return true;
		}
	}
	return false;
}

bool Boarding_StoreCabinItem(aref source, aref destination, string itemID, int quantity)
{
	int previous = GetCharacterItem(destination, itemID);
	int total = previous + quantity;
	if (quantity <= 0 || total <= previous) return false;
	// Chest storage keeps exact IDs/counts: no inventory limits, unique suppression
	// or gold conversion. Normal pickup effects run when the player takes an item.
	destination.items.(itemID) = total;
	if (GetCharacterItem(destination, itemID) != total) return false;
	DeleteAttribute(source, "items." + itemID);
	return true;
}

int Boarding_TransferCabinLoot()
{
	if (!Boarding_CabinLootReady() || !CheckAttribute(&boarding_loot, "cleared")) return 0;
	int destination = FindLocation(Get_My_Cabin());
	if (destination < 0 || destination == boarding_location) return 0;
	ref cabin = &Locations[boarding_location];
	ref chest = &Locations[destination];
	aref boxLocator, source, items;
	int transferred = 0;
	for (int box = 1; box < MAX_HANDLED_BOXES; box++)
	{
		string name = "box" + box;
		if (!FindLocator(cabin.id, name, &boxLocator, true)) break;
		if (!CheckAttribute(cabin, name)) continue;
		makearef(source, cabin.(name));
		if (CheckAttribute(source, "money") && sti(source.money) > 0)
		{
			int money = sti(source.money);
			int previousMoney = 0;
			if (CheckAttribute(chest, "box1.money")) previousMoney = sti(chest.box1.money);
			int totalMoney = previousMoney + money;
			if (totalMoney > previousMoney)
			{
				chest.box1.money = totalMoney;
				if (sti(chest.box1.money) == totalMoney)
				{
					source.money = 0;
					transferred += money;
				}
			}
		}
		if (!CheckAttribute(source, "items")) continue;
		makearef(items, source.items);
		for (int i = GetAttributesNum(items) - 1; i >= 0; i--)
		{
			aref entry = GetAttributeN(items, i);
			string itemID = GetAttributeName(entry);
			int quantity = sti(GetAttributeValue(entry));
			if (quantity <= 0) continue;
			aref destinationBox;
			makearef(destinationBox, chest.box1);
			if (Boarding_StoreCabinItem(source, destinationBox, itemID, quantity))
				transferred += quantity;
		}
	}
	return transferred;
}

// A location phantom delivers the order even when no officer joined boarding.
#event_handler("Boarding_CabinLootDialog", "Boarding_ShowCabinLootDialog");
void Boarding_ShowCabinLootDialog()
{
	if (!Boarding_CabinLootReady() || !CheckAttribute(&boarding_loot, "cleared")) return;
	if (CheckAttribute(&boarding_loot, "done") || CheckAttribute(&boarding_loot, "offered")) return;
	int mode = Boarding_CabinLootMode();
	if (mode == 2) return;
	if (mode == 1)
	{
		Boarding_FinishCabinLoot();
		return;
	}
	ref mate;
	if (CheckAttribute(&boarding_loot, "speaker"))
	{
		mate = &Characters[sti(boarding_loot.speaker)];
		if (!IsEntity(mate) || LAi_IsDead(mate)) DeleteAttribute(&boarding_loot, "speaker");
	}
	if (!CheckAttribute(&boarding_loot, "speaker"))
	{
		string animation;
		string model = LAi_GetBoardingModel(pchar, &animation);
		mate = LAi_CreateFantomCharacterEx(model, animation, "rld", Locations[boarding_location].boarding.Loc.Capt);
		if (!IsEntity(mate))
		{
			Boarding_FinishCabinLoot();
			return;
		}
		mate.AboardFantom = true;
		mate.BoardingLootMate = true;
		LAi_SetImmortal(mate, true);
		LAi_group_MoveCharacter(mate, LAI_GROUP_PLAYER);
		boarding_loot.speaker = mate.index;
	}
	boarding_loot.offered = true;
	// Suspend reload only during the conversation; its exit restores the control.
	DelEventHandler("Control Activation", "LAi_ActivateReload");
	mate.Dialog.Filename = "Enc_Officer_dialog.c";
	mate.Dialog.CurrentNode = "BoardingLoot";
	mate.Dialog.TempNode = "BoardingLoot";
	dialogDisable = false;
	SendMessage(&pchar, "lsl", MSG_CHARACTER_EX_MSG, "ChangeFightMode", 0);
	LAi_SetActorType(mate);
	LAi_ActorDialogNow(mate, pchar, "", -1);
}

void Boarding_InspectCabinLoot()
{
	if (!Boarding_CabinLootReady()) return;
	if (CheckAttribute(&boarding_loot, "speaker"))
	{
		ref mate = &Characters[sti(boarding_loot.speaker)];
		if (CheckAttribute(mate, "BoardingLootMate"))
		{
			LogoffCharacter(mate);
			mate.location = "none";
		}
		DeleteAttribute(&boarding_loot, "speaker");
	}
	SetEventHandler("Control Activation", "LAi_ActivateReload", 1);
}

bool Boarding_PreserveCabinLoot()
{
	if (!Boarding_CabinLootReady() || !CheckAttribute(&boarding_loot, "cleared")) return false;
	int destination = FindLocation(Get_My_Cabin());
	// A ship without its own cabin has nowhere to keep them: leaving is safe
	// once the player has taken every protected item from the chests.
	if (destination < 0 || destination == boarding_location) return !Boarding_HasProtectedCabinLoot();
	ref cabin = &Locations[boarding_location];
	aref destinationBox, boxLocator, source, items;
	makearef(destinationBox, Locations[destination].box1);
	for (int box = 1; box < MAX_HANDLED_BOXES; box++)
	{
		string name = "box" + box;
		if (!FindLocator(cabin.id, name, &boxLocator, true)) break;
		if (!CheckAttribute(cabin, name + ".items")) continue;
		makearef(source, cabin.(name));
		makearef(items, source.items);
		for (int i = GetAttributesNum(items) - 1; i >= 0; i--)
		{
			aref entry = GetAttributeN(items, i);
			string itemID = GetAttributeName(entry);
			int quantity = sti(GetAttributeValue(entry));
			if (quantity <= 0 || !Boarding_IsProtectedLoot(itemID)) continue;
			if (!Boarding_StoreCabinItem(source, destinationBox, itemID, quantity)) return false;
		}
	}
	CheckAndSetOverloadMode(pchar);
	RefreshEquippedMaps(pchar);
	return !Boarding_HasProtectedCabinLoot();
}

void Boarding_FinishCabinLoot()
{
	if (!Boarding_CabinLootReady() || !CheckAttribute(&boarding_loot, "cleared")) return;
	Boarding_TransferCabinLoot();
	if (!Boarding_PreserveCabinLoot()) return;
	boarding_loot.done = true;
	DelEventHandler("Control Activation", "LAi_ActivateReload");
	Log_SetActiveAction("Nothing");
	LAi_ReloadBoarding();
}

bool Boarding_StartSurrenderCabin(ref enemy)
{
	if (boarding_location_type != BRDLT_SHIP || GetCharacterShipClass(enemy) == 7) return false;
	string cabinID = GetShipCabinID(enemy);
	int cabin = FindLocation(cabinID);
	if (cabin < 0) return false;
	if (!CheckAttribute(&Locations[cabin], "CabinType")) return false;
	boarding_enemy = enemy;
	boarding_adr[0].location = pchar.location;
	boarding_adr[0].group = pchar.location.group;
	boarding_adr[0].locator = pchar.location.locator;
	boarding_loot.immediate = true;
	boarding_loot.peaceful = true;
	LAi_boarding_process = true;
	LAi_LoadLocation(cabinID, BRDLT_SHIP);
	if (Boarding_CabinLootReady())
	{
		CreateEntity(&boarding_fader, "fader");
		SendMessage(&boarding_fader, "lfl", FADER_IN, RELOAD_TIME_FADE_IN, true);
		return true;
	}
	// Loading failure retains the original capture path and player address.
	pchar.location = boarding_adr[0].location;
	pchar.location.group = boarding_adr[0].group;
	pchar.location.locator = boarding_adr[0].locator;
	boarding_location = -1;
	LAi_boarding_process = false;
	DeleteAttribute(&boarding_loot, "");
	return false;
}

//Начать абордаж с главным персонажем
void LAi_StartBoarding(int locType, ref echr, bool isMCAttack)
{
    SendMessage(&Particles,"l", PS_CLEAR_CAPTURED); // повторное удаление партиклов, фикс огней в море.
	//ResetSoundScheme();
	ResetSound(); // new
	PauseAllSounds();
	
	bQuestCheckProcessFreeze = true;//fix
	DeleteAttribute(&boarding_loot, "");
	Boarding_ReloadDeck = -1;
	
	EmptyAbordageCharacters();
	
	// NK -->
	if(locType == BRDLT_FORT)
    {
        isMCAttack = true;
        IsFort = true;
    }
	else
    {
        IsFort = false;
    }
    // NK <--
	//Установим обработчик на убийство группы
	SetEventHandler("LAi_event_GroupKill", "LAi_BoardingGroupKill", 1);
	//Настроим интерфейс
	DeleteBattleInterface();
	InitBattleLandInterface();
	//StartBattleLandInterface();
	//Сохраним индекс врага
	boarding_echr_index = sti(echr.index);
	//Параметры сражающихся сторон
	ref mchr = GetMainCharacter();
	LAi_LockFightMode(mchr, false);
	SendMessage(&mchr, "lsl", MSG_CHARACTER_EX_MSG, "SetFightWOWeapon", false);
	int mclass = GetCharacterShipClass(mchr);
	int mcrew = GetCrewQuantity(mchr);
	
	// Saving enemy captain rank for future use in CalculateAppropriateSkills (Gray 12.02.2005)
	mchr.EnemyRank = echr.rank
	
	DeleteAttribute(pchar, "abordage_active");
	// boal учет оружия 21.01.2004 -->
	Log_TestInfo("Наших до оружия " + mcrew);
	mcrew = GetWeaponCrew(mchr, mcrew);
	
	// boal 21.01.2004 <--
	int eclass = GetCharacterShipClass(echr);
	int ecrew = GetCrewQuantity(echr);
	int ecrewBak;

    Log_TestInfo("Наших с оружием " + mcrew + " Врагов " + ecrew);
    
    boarding_location_type = locType;
	// Сдача в плен -->
	bool ok = (TestRansackCaptain) && (boarding_location_type != BRDLT_FORT);
    if (!CheckAttribute(echr, "DontRansackCaptain") && !CheckAttribute(echr, "NoSurrender")) //квестовые не сдаются
    {
    	if (CheckAttribute(echr, "SeaSurrender") || CheckForSurrender(mchr, echr, 1) || ok) // 1 - это учет первый раз, до битвы на палубе
    	{
			if (CheckAttribute(echr, "SeaSurrender"))
			{
				DeleteAttribute(echr, "SeaSurrender");
				DeleteAttribute(echr, "Surrendered");
				DeleteAttribute(echr, "SurrenderHitEpoch");
				DeleteAttribute(echr, "SurrenderHits");
				DeleteAttribute(echr, "ShipTaskLock");
				Ship_FlagRefresh(echr);
			}
    		echr.ship.crew.morale = 5;// после захвата у них мораль такая

    		if (mclass < eclass)
			{
				AddCrewMorale(mchr, ( 3 + 2*rand(eclass-mclass)));
			} 
			else
			{
				AddCrewMorale(mchr, 3);
			}
			SendMessage(&Particles,"l", PS_CLEAR_CAPTURED); // повторное удаление партиклов, фикс огней в море.
            //Следующей локации нет
			DelEventHandler("LAi_event_GroupKill", "LAi_BoardingGroupKill");
			boarding_location = -1;
			
			// Saved value is not needed anymore... (Gray 14.02.2005)
			DeleteAttribute(GetMainCharacter(), "EnemyRank");
		    bQuestCheckProcessFreeze = false;//fix
		    
			//Настроим интерфейс
			Log_SetActiveAction("Nothing");
			EndBattleLandInterface();
            //Выгружаемся в интерфейс
            
			ChangeCrewExp(pchar, "Soldiers", 1);			
			if (Boarding_StartSurrenderCabin(echr)) return;
			LaunchRansackMain(pchar, echr, "crew"); 				
			// на деле параметры LaunchRansackMain не важны совсем - все определеятеся от реалий - жив кэп и сколько у него матросов - их и обрабатываем
			// но они используются в сообщениях  crew - это сдался сразу
    		LAi_boarding_process = false;  
			Event(SHIP_CAPTURED, "l", sti(echr.index));
    		return;
    	}
	}
	// Сдача в плен <--
	
	// --> ugeen  Мушкетный залп из ККС, перенес ZhilyaevDm	28.02.23
	float 	mShipClassCoeff, eShipClassCoeff;
	int   	mCrewShot = 0;
	int	  	eCrewShot = 0;
	float	mDamage, eDamage;
	float   mCoeff = 0.0;
	bool	bOk = false;

	if (CheckOfficersPerk(mchr, "MusketsShoot") && !IsFort) // для ГГ
	{
		bOk = true;
		int OffQty = GetOfficersQuantity(mchr);
		if (OffQty < 0) OffQty = 1;

		mShipClassCoeff = (eclass - mclass) * 0.15; // считаем коэффицент классности для ГГ
		mCrewShot = makeint(mcrew / 4);				// количество стрелков ГГ

		mCoeff = 0.5 + 0.1 * OffQty;
		// это базовая величина потенциального урона, который может нанести команда протагониста.
		mDamage = mcrew * mCoeff / 4 + rand(makeint(mcrew * (1 - mCoeff) / 4));

		mDamage = mDamage * (1 + mShipClassCoeff);
		if (mDamage > ecrew * 0.75) mDamage = ecrew * 0.75;

		ecrewBak = makeint(mDamage);
		ecrew = ecrew - ecrewBak;

		Log_SetStringToLog("Мушкетным залпом убито " + ecrewBak + " человек команды противника.");
	}
	if (CheckOfficersPerk(echr, "MusketsShoot") && !IsFort) // для противника
	{
		bOk = true;
		
		eShipClassCoeff = (mclass - eclass) * 0.15; 				// считаем коэффицент классности для противника
		eCrewShot = makeint(ecrew / 4);								// количество стрелков противника
		eDamage = ecrew * 0.2 + rand(makeint(ecrew / 20)); 			// базовая величина потенциального урона, который может нанести противник

		eDamage = eDamage * (1 + eShipClassCoeff);
		if (eDamage > mcrew * 0.75) eDamage = mcrew * 0.75;

		ecrewBak = makeint(eDamage);
		mcrew = mcrew - ecrewBak;

		Log_SetStringToLog("Мушкетным залпом убито " + ecrewBak + " человек нашей команды.");
		Statistic_AddValue(mchr, "DeadCrewBoard", ecrewBak);
		Statistic_AddValue(mchr, "Sailors_dead", ecrewBak);
	}
	if (bOk)
	{
		//PlaySound("MushketShot");	//в ккс другие звуки на залпе потом пожно будет добавить, пока так
		 
		if(mclass <=2 || eclass <= 2) PlaySound("MusketFire1");
		else
		{
			if(rand(2) > 1) PlaySound("MusketFire3");
			else 			PlaySound("MusketFire2");
		}
		
	}
	// MusketsShoot <--

	
	// MusketsShoot --> 

	/* // оригинальный код
	float tmpDefence;
    if (CheckOfficersPerk(mchr, "MusketsShoot") && !IsFort)
    {
        tmpDefence   = MakeFloat(GetSummonSkillFromName(echr, SKILL_DEFENCE)) / SKILL_MAX;
        ecrewBak = makeint(ecrew * 0.25);
		if (ecrewBak > mcrew) ecrewBak = mcrew;
		ecrewBak = makeint(ecrewBak * (2.1 - tmpDefence) / 2.0);
        ecrew = ecrew - ecrewBak;
        Log_SetStringToLog("Мушкетным залпом убито " + ecrewBak + " человек команды противника.");
        PlaySound("MushketShot");
    }
	if (CheckCharacterPerk(echr, "MusketsShoot") && !IsFort)
    {
        tmpDefence   = MakeFloat(GetSummonSkillFromName(mchr, SKILL_DEFENCE)) / SKILL_MAX;
        ecrewBak = makeint(mcrew * 0.25);
		if (ecrewBak > ecrew) ecrewBak = ecrew;
		ecrewBak = makeint(ecrewBak * (2.1 - tmpDefence) / 2.0);
        mcrew = mcrew - ecrewBak;
        Log_SetStringToLog("Мушкетным залпом убито " + ecrewBak + " человек нашей команды.");
        Statistic_AddValue(mchr, "DeadCrewBoard", ecrewBak);
		Statistic_AddValue(mchr, "Sailors_dead", ecrewBak);
        PlaySound("MushketShot");
    }
	*/
    // MusketsShoot <--
    
	if(ecrew < 0) ecrew = 0;
	if(mcrew < 0) mcrew = 0;
	boarding_erank = sti(echr.rank);

	// база для расчёта
	boarding_enemy_base_crew = ecrew;
	boarding_player_base_crew = mcrew;
	
	//Количество хитпойнтов для бонуса - учет опыта солдат
	GetBoardingHP(mchr, echr, &boarding_player_hp, &boarding_enemy_hp);
	
	//Определяем цепь локаций для абордажа
	boarding_location = -1;

	string deckID = "";
	isMCAttack   = true;// boal 110804 fix всегда герой
	if(isMCAttack)
	{
		deckID = GetShipLocationID(echr);
	}else{
		deckID = GetShipLocationID(mchr);
	}
	int locID = -1;
	if(deckID != "")
	{
		locID = FindLocation(deckID);
		if(locID < 0)
		{
			Trace("Boarding: ship location not found <" + deckID + ">, set default");
			deckID = "";
		}
	}
	if(deckID == "")
	{
		if(locType == BRDLT_FORT)
		{
			deckID = LOCINITBRD_DEFAULTLOCATION_FORT;
		}else{
			deckID = LOCINITBRD_DEFAULTLOCATION;
		}
		locID = FindLocation(deckID);
	}
	if (locID < 0)
	{   // исключительная ситуация
		Trace("Boarding: ship location not found <" + deckID + ">, no start boarding");
		// Saved value is not needed anymore... (Gray 14.02.2005)
		DeleteAttribute(GetMainCharacter(), "EnemyRank");
	    bQuestCheckProcessFreeze = false;//fix
		    
		if(boarding_location_type == BRDLT_SHIP)
		{
            ChangeCrewExp(pchar, "Soldiers", 1);
            SendMessage(&Particles,"l", PS_CLEAR_CAPTURED); // повторное удаление партиклов, фикс огней в море.
			LaunchRansackMain(GetMainCharacter(), echr, "captain");	  // на деле параметры LaunchRansackMain не важны совсем - все определеятеся от реалий
            LAi_boarding_process = false;
			Event(SHIP_CAPTURED, "l", sti(echr.index)); // to_do can be harmfull
		}
		else
		{
			if (boarding_location_type == BRDLT_FORT)
			{
                ChangeCrewExp(pchar, "Soldiers", 1);
                SendMessage(&Particles,"l", PS_CLEAR_CAPTURED); // повторное удаление партиклов, фикс огней в море.
				Event(FORT_CAPTURED, "l", sti(echr.index));
				echr.Ship.Crew.Quantity = 10 + rand(350); // рабы (остатки выживших)
                LaunchFortCapture(echr);
                LAi_boarding_process = false;
			}else{
				Trace("Boarding: unknow boarding location type");
			}
		}
		return;
	}

	pchar.abordage = 0;
	//Определяем размеры команд
	boarding_enemy = echr;
	//Максимальное количество человек на корабле
	int maxcrew = MAX_GROUP_SIZE;
	
    if(CheckAttribute(&Locations[locID], "boarding.locatorNum"))
	{
		maxcrew = sti(Locations[locID].boarding.locatorNum);
	}
    //  модифицируем от класса корабля тут
    int iMaxcrew  = func_min(mclass, eclass); // класс 1 - сама круть 7 - хрень
    switch (iMaxcrew)
    {
        case 7:
			iMaxcrew = 8;
		break;
		case 6:
			iMaxcrew = 10;
		break;
		case 5:
			iMaxcrew = 12;
		break;
		case 4:
			iMaxcrew = 14;
		break;
		case 3:
			iMaxcrew = 16;
		break;
		case 2:
			iMaxcrew = 22;
		break;
		case 1:
			iMaxcrew = 24;
		break;
    }
    if (iMaxcrew < maxcrew) maxcrew = iMaxcrew;
    
	if (boarding_location_type == BRDLT_SHIP && eclass != 7)  // на тартане каюты нет
	{
    	boarding_enemy.ShipCabinLocationId = GetShipCabinID(echr);
	}

	// boal check -->
	if(maxcrew > BRDLT_MAXCREW)
	{
	    maxcrew = BRDLT_MAXCREW;
	}
	// boal check <--

	//Отношение сторон

	// fort -->
	// boal 21.01.2004 -->
	int cn, j, compCrew;
    ref officer;
    if(IsFort)
    {
        mcrew = mcrew + GetTroopersCrewQuantity(GetMainCharacter()); // если нет перка, то нолик
        boarding_player_base_crew = mcrew;// учет всех кораблей
        //Максимальное количество человек
        Log_TestInfo("Итого: До расчёта mcrew = "+mcrew+ " ecrew = "+ ecrew + " boarding_enemy_hp = "+ boarding_enemy_hp + " boarding_player_hp = "+boarding_player_hp);
    }
    // boal 21.01.2004 <--
    // fort <--
	
	float rel;
	if(mcrew > ecrew)
	{
        // нам бонуc boal
        boarding_player_hp = boarding_player_hp + GetBoarding_player_hp_Bonus(mcrew, ecrew);
		if (boarding_player_hp > 1000) boarding_player_hp = 1000;
		
        if(mcrew > maxcrew)
		{
			rel = makefloat(mcrew) / makefloat(maxcrew);
			mcrew = maxcrew;
			ecrew = MakeInt(ecrew / rel + 0.5);
		}
	}
	else
	{
		// boal 30.01.2004 -->
		boarding_enemy_hp = boarding_enemy_hp + GetBoarding_enemy_hp_Bonus(mcrew, ecrew);
		if (boarding_enemy_hp > 1500) boarding_enemy_hp = 1500;
		// boal 30.01.2004 <--
        if(ecrew > maxcrew)
		{       
			rel = makefloat(ecrew) / makefloat(maxcrew);
			ecrew = maxcrew;
			mcrew = MakeInt(mcrew/rel + 0.5);
		}
	}
	if(mcrew < 1) mcrew = 1;
	if(ecrew < 1) ecrew = 1;
	
    Log_TestInfo("После приведения mcrew = "+mcrew+ " ecrew = "+ ecrew + " boarding_enemy_hp = "+ boarding_enemy_hp + " boarding_player_hp = "+boarding_player_hp);
	
	//boarding_enemy_crew_start  = ecrew;
	
	//Jason: устанавливаем число тушек по разным палубам
	// верхнюю палубу оставляем без изменений по количеству, но срезаем 15% HP у воинов противника, на нижних палубах будут добавочные враги, но это компенсация за разделенность сил противника относительно сил героя
	inside_ecrew_1 = makeint(ecrew*0.3+0.5); // 30% - инсайд первого прохода
	inside_ecrew_2 = makeint(ecrew*0.2+0.5); // 20% - инсайд второго прохода
	if (inside_ecrew_1 < 1) inside_ecrew_1 = 1;
	if (inside_ecrew_2 < 1) inside_ecrew_2 = 1;
	if(IsFort) // на двор и бастион - поровну, по рез. тестов будем решать пропорции
	{
		inside_ecrew_1 = ecrew*0.3+0.5; // 30% - инсайд первого прохода
		inside_ecrew_2 = ecrew*0.3+0.5; // 30% - инсайд второго прохода
		ecrew = ecrew*0.6+0.5;
	}
	
	//ecrew = ecrew*0.7+1;
	
	boarding_enemy_crew        = ecrew;
	boarding_enemy_crew_start  = ecrew;
	boarding_player_crew       = mcrew;
	boarding_player_crew_start = mcrew;
	//Количество офицеров
	boarding_officers = 0;
	int passq;
	for(int i = 1; i < 4; i++)
	{
		passq = GetOfficersIndex(pchar, i);
		if (passq >= 0)
		{
            // boal 05.09.03 offecer need to go to abordage -->
		    // to_do if(makeint(Characters[GetOfficersIndex(GetMainCharacter(), i)].AbordageMode) == 0) continue;	// не берем
			// boal 05.09.03 offecer need to go to abordage <--
			boarding_officers = boarding_officers + 1;   
			LAi_SetOfficerType(&characters[passq]);
		}
	}
  
    //boarding_player_crew_per_chr = (curplayercrew + boarding_officers)/(mcrew + boarding_officers);
    boarding_player_crew_per_chr = makefloat(boarding_player_base_crew / makefloat(mcrew)); //приведение типа
	// START MOD Code by Stone-D : 30/07/2003
	boarding_enemy_crew_per_chr = makefloat(boarding_enemy_base_crew / makefloat(ecrew)); // Stone-D : For calculating final crew numbers
	// END MOD Code by Stone-D : 30/07/2003

	//Выставим игроку и офицерам максимальную жизнь и запомним адреса
	LAi_SetCurHPMax(mchr);
	boarding_adr[0].location = mchr.location;
	boarding_adr[0].group    = mchr.location.group;
	boarding_adr[0].locator  = mchr.location.locator;
	for(i = 1; i < 4; i++)
	{
		int idx = GetOfficersIndex(GetMainCharacter(), i);
		if(idx < 0)
		{
			boarding_adr[i].location = "";
			boarding_adr[i].group    = "";
			boarding_adr[i].locator  = "";
			continue;
		}
		LAi_SetCurHPMax(&Characters[idx]);
		boarding_adr[i].location = Characters[idx].location;
		boarding_adr[i].group    = Characters[idx].location.group;
		boarding_adr[i].locator  = Characters[idx].location.locator;
	}
	//Стартуем
	LAi_boarding_process = true;
	LAi_LoadLocation(deckID, locType);
	CreateEntity(&boarding_fader, "fader");
	SendMessage(&boarding_fader, "lfl", FADER_IN, RELOAD_TIME_FADE_IN, true);
}

//Загрузить локацию абордажа
void LAi_LoadLocation(string locationID, int locType)
{
	DeleteAttribute(&boarding_loot, "location");
	DeleteAttribute(&boarding_loot, "speaker");
	DeleteAttribute(&boarding_loot, "cleared");
	DeleteAttribute(&boarding_loot, "done");
//	Log_TestInfo("LoadLocation()");
	ReloadProgressStart();
	//Ищем локацию
	int locIndex = FindLocation(locationID);
	Log_SetActiveAction("Nothing");
    Dead_Char_num = 0; // boal dead body
	if(locIndex >= 0)
	{
		//Устанавливаем главного персонажа
		ref mchr = GetMainCharacter();
		mchr.location = locationID;
		mchr.location.group = "rld";
		// boal random place to star battle 28/11/03 -->
		int locNum[20];
		int locI;
		int maxLocators = 2;
		
		if (CheckAttribute(&Locations[locIndex], "boarding.locatorNum"))
		{
			maxLocators = sti(Locations[locIndex].boarding.locatorNum);
		}
		locI = 0;
		locNum[locI] = rand(maxLocators-1);
		string sLocType = "loc";
		// определение стороны на палубе
		if (CheckAttribute(&Locations[locIndex], "UpDeckType"))
		{
		    sLocType = ChooseShipUpDeck(mchr, boarding_enemy);
		}

		mchr.location.locator = sLocType + locNum[locI];
		// для каюты перекрыть
		if (CheckAttribute(&Locations[locIndex], "CabinType") && CheckAttribute(&Locations[locIndex], "boarding.Loc.Hero"))
		{
		    mchr.location.locator = Locations[locIndex].boarding.Loc.Hero;
		}
		bool   okLoc;
		int iLoc, j;
		// boal random place to star battle 28/11/03 <--
		if (!CheckAttribute(&Locations[locIndex], "CabinType"))
		{ // не грузим офов, если каюту
	        //Устанавливаем офицеров, если такие есть
	        int logined = 1;
			for(int i = 1; i < 4; i++)
			{
				int idx = GetOfficersIndex(mchr, i);
				if(idx < 0) continue;
				//Log_TestInfo("Load Off " + Characters[idx].id);
				if (logined > maxLocators) break;
				if (CheckAttribute(&characters[idx],"AboardRestriction")) continue;

	            // boal 05.09.03 offecer need to go to abordage -->
//			    if(makeint(Characters[idx].AbordageMode) == 0) continue;	// не берем
				// boal 05.09.03 offecer need to go to abordage <--
				DeleteAttribute(&Characters[idx], "location");
				//Characters[idx].location = locationID;
				// boal чтоб грузились в фортах -->
				Characters[idx].location.loadcapture = true;
			    // boal чтоб грузились в фортах <--
				//Characters[idx].location.group = "rld";
				// boal random place to star battle 28/11/03 -->
				iLoc = rand(3);

				okLoc = false;
				while (!okLoc)
				{
				    for(j = 0; j <=locI; j++)
				    {
				        if (locNum[j] == iLoc)
				        {
				            iLoc = rand(3);
				            okLoc = false;
				            break;
				        }
				        okLoc = true;
				    }
				}
				locI++;
			    locNum[locI] = iLoc;
				//Characters[idx].location.locator = sLocType + locNum[locI];
				// boal random place to star battle 28/11/03 <--
				ChangeCharacterAddressGroup(&Characters[idx], locationID, "rld", sLocType + locNum[locI]);
				logined = logined + 1;
			}
		}
		//Перегружаемся в локацию
		boarding_location = locIndex;
				
		if(LoadLocation(&Locations[boarding_location]))
		{
			//работа с сундуком в каюте boal -->
			if (CheckAttribute(&Locations[boarding_location], "CabinType"))
			{
				FillAboardCabinBox(&Locations[boarding_location], boarding_enemy);
				boarding_loot.location = boarding_location;
				boarding_loot.enemy = boarding_enemy.index;
				boarding_loot.enemyId = boarding_enemy.id;
			}  
			if (CheckAttribute(&boarding_loot, "peaceful") && Boarding_CabinLootReady())
			{
				dialogDisable = false;
				boarding_loot.cleared = true;
				SendMessage(&mchr, "lsl", MSG_CHARACTER_EX_MSG, "ChangeFightMode", 0);
				SetEventHandler("Control Activation", "LAi_ActivateReload", 1);
				PostEvent("Boarding_CabinLootDialog", 500);
				ReloadProgressEnd();
				PostEvent("LoadSceneSound", 500);
				return;
			}
			//Расставляем персонажей
			LAi_SetBoardingActors(locationID);
			// boal <--
			//Вытащим саблю
			SendMessage(&mchr, "lsl", MSG_CHARACTER_EX_MSG, "SetFightMode", 1);
			//Запретим диалог
			dialogDisable = true;
		}else{
			Trace("Boarding: Boarding location not loaded, current loc <" + locationID + ">");
		}
	}else{
		Trace("Boarding: Boarding location not found, current loc <" + locationID + ">");
	}
	ReloadProgressEnd();
	PostEvent("LoadSceneSound", 500);
}

//Перегрузиться в следующую локации
void LAi_ReloadBoarding()
{
//	Log_TestInfo("ReloadBoarding()");
	//Разрешим диалоги
	dialogDisable = false;
	//Проверим предыдущую локацию
	if(boarding_location < 0)
	{
		Trace("Boarding: No loaded current boarding location");
		LAi_boarding_process = false;
		return;
	}
	if (Boarding_CabinLootReady() && !CheckAttribute(&boarding_loot, "done"))
	{
		boarding_loot.cleared = true;
		if (!Boarding_PreserveCabinLoot())
		{
			int ownCabin = FindLocation(Get_My_Cabin());
			if (ownCabin < 0 || ownCabin == boarding_location) Log_Info("На нашем корабле нет каюты, ценные трофеи некуда перенести. Заберите их из сундуков, затем выходите.");
			else Log_Info("Не удалось перенести трофеи в наш рундук. Заберите их из сундуков перед выходом.");
			SetEventHandler("Control Activation", "LAi_ActivateReload", 1);
			return;
		}
		boarding_loot.done = true;
	}
	//Установить хендлеры для обработки
	SetEventHandler("FaderEvent_StartFade", "LAi_ReloadStartFade", 0);
	SetEventHandler("FaderEvent_EndFade", "LAi_ReloadEndFade", 0);
	//Создаём фейдер и запускаем
	CreateEntity(&boarding_fader, "fader");
	string nextDeck = Locations[boarding_location].boarding.nextdeck;
	if (nextDeck != "")
	{
		//SendMessage(&boarding_fader, "ls", FADER_PICTURE0, "interfaces\card_desk.tga");
		if(CheckAttribute(&Locations[FindLocation(nextDeck)], "image"))
		{
			SendMessage(&boarding_fader, "ls", FADER_PICTURE0, GetRandomLoadingPic(Locations[FindLocation(nextDeck)].image));
		}
	}
	float fadeOutTime = RELOAD_TIME_FADE_OUT;
	SendMessage(&boarding_fader, "lfl", FADER_OUT, fadeOutTime, false);
	SendMessage(&boarding_fader, "l", FADER_STARTFRAME);
}

void LAi_ReloadStartFade()
{
	//Выгружаем локацию
	KZ|MusicEventsOff();
	CustomMusicReset = true;
	
	if (LAi_boarding_process && HasSubStr(CustomMusicContinuous, "b"))
	{
		CustomMusicReset = false; // KZ > непрерывная музыка в процессе абордажа
		ResetSoundScheme();
	}
	
	if (CustomMusicReset)
		ResetSound();
	
	if (!SendMessage(Sound, "ll", MSG_SOUND_IS_PLAYING, musicID))
	{
		if (CustomMusicDir && KZ|Check("&Action\Boarding,Action"))
			KZ|Random("&Action\Boarding,Action");
		else
			SetMusic("music_abordage");
	}
	
	SendMessage(&Particles,"l", PS_CLEAR_CAPTURED);
	DelEventHandler("FaderEvent_StartFade", "LAi_ReloadStartFade");
	if(boarding_location >= 0) UnloadLocation(&Locations[boarding_location]);
}

void LAi_ReloadEndFade()
{        
	bool bCaptanSurrender = CheckAttribute(&boarding_loot, "surrender");
	//Загружаем следующую локацию
	DelEventHandler("FaderEvent_EndFade", "LAi_ReloadEndFade");
	SendMessage(&boarding_fader, "lfl", FADER_IN, RELOAD_TIME_FADE_IN, true);
	// Immediate sea surrender has no battle casualties to recompute.
	if (CheckAttribute(&boarding_loot, "immediate"))
	{
		ref surrenderHero = GetMainCharacter();
		surrenderHero.location = boarding_adr[0].location;
		surrenderHero.location.group = boarding_adr[0].group;
		surrenderHero.location.locator = boarding_adr[0].locator;
		boarding_location = -1;
		LAi_boarding_process = false;
		EndBattleLandInterface();
		DeleteAttribute(&boarding_loot, "");
		LaunchRansackMain(surrenderHero, boarding_enemy, "crew");
		Event(SHIP_CAPTURED, "l", sti(boarding_enemy.index));
		return;
	}
	//Определим возможность продолжения перегрузок
	bool canReload = true;
	// Jason: во всех инсайдах и добавочных локациях форта число расчётных тушек х2, по рез.тестов возможно, будет дифференциация по типам инсайдов.
	if(CheckAttribute(&Locations[boarding_location], "UpDeckType"))
	{
		boarding_enemy_crew = inside_ecrew_1*2; // увеличиваем внутри число тушек вдвое
	}
	else boarding_enemy_crew = inside_ecrew_2*2; // увеличиваем внутри число тушек вдвое
	
	if(IsFort)
    {
		if(CheckAttribute(&Locations[boarding_location], "insidenext")) boarding_enemy_crew = inside_ecrew_2*2;
		else boarding_enemy_crew = inside_ecrew_1*2;
	}
	//if(boarding_enemy_crew <= 0) canReload = false;
	if(!CheckAttribute(&Locations[boarding_location], "boarding.nextdeck")) canReload = false;
	if(Locations[boarding_location].boarding.nextdeck == "") canReload = false;
	
 	if(canReload) //Jason Продолжаем абордаж
	{
		Trace("Boarding: go to inside location");
		LAi_LoadLocation(Locations[boarding_location].boarding.nextdeck, -1); 
	}
    else
    {
		if (CheckAttribute(boarding_enemy, "ShipCabinLocationId"))
		{
            if (!CheckAttribute(boarding_enemy, "DontRansackCaptain") && !CheckAttribute(boarding_enemy, "NoSurrender")) //квестовые не сдаются
	        {
	            Surrendered = (Surrendered) || (TestRansackCaptain);
	    		if (Surrendered && (boarding_location_type == BRDLT_SHIP))
	    		{
	    		    bCaptanSurrender = true;    // это уже не первая палуба точно, значит потери были
	   			}
	    	}
            if (bCaptanSurrender)
            {
                // Enter the surrendered ship's cabin without spawning its captain.
                boarding_loot.peaceful = true;
                boarding_loot.surrender = true;
                LAi_LoadLocation(boarding_enemy.ShipCabinLocationId, -1);
                DeleteAttribute(boarding_enemy, "ShipCabinLocationId");
                if (Boarding_CabinLootReady()) return;
                DeleteAttribute(&boarding_loot, "peaceful");
                DeleteAttribute(&boarding_loot, "surrender");
            }
    		if (!bCaptanSurrender)
    		{
				boarding_enemy_crew = 1;
				if(CheckAttribute(&Locations[FindLocation(boarding_enemy.ShipCabinLocationId)], "image"))
				{
					//SendMessage(&boarding_fader, "ls", FADER_PICTURE0, "interfaces\card_desk.tga");
					SendMessage(&boarding_fader, "ls", FADER_PICTURE0, GetRandomLoadingPic(Locations[FindLocation(boarding_enemy.ShipCabinLocationId)].image));
				}
				LAi_LoadLocation(boarding_enemy.ShipCabinLocationId, -1);
				DeleteAttribute(boarding_enemy, "ShipCabinLocationId"); // чтоб не зациклилось
				return;
			}
		}
		ResetSound();
		PauseAllSounds();
  		if (CheckAttribute(pchar, "GenQuest.QuestAboardCaptanSurrender")) // квестовая сдача в плен кэпа
		{
		    DeleteAttribute(pchar, "GenQuest.QuestAboardCaptanSurrender"); // разово
		    bCaptanSurrender = true;
		}
		SendMessage(&Particles,"l", PS_CLEAR_CAPTURED); // повторное удаление партиклов, фикс огней в море.
		//Следующей локации нет
		DelEventHandler("LAi_event_GroupKill", "LAi_BoardingGroupKill");
		boarding_location = -1;
		//Пересчитываем команду игрока

		float crew = boarding_player_crew * boarding_player_crew_per_chr; // ВЫЖИВШИЕ офицеры - это не мартросы не должны влиять
		// boal 22.01.2004 -->
		ref mchar       = GetMainCharacter();
		float fDefenceSkill = 0.9 + MakeFloat(GetSummonSkillFromName(mchar, SKILL_DEFENCE)) / SKILL_MAX;
		int deadCrew    = makeint((boarding_player_base_crew - crew) / fDefenceSkill + 0.3); // бонус выжившим
		int deadCrewWOMedic = makeint(boarding_player_base_crew - crew); // без бонуса
		float leaderSkill = GetSummonSkillFromNameToOld(mchar, SKILL_LEADERSHIP);
		int iTemp;
		if (leaderSkill < 1) leaderSkill = 1; //fix
		
		// расчёт медицины -->
		iTemp = deadCrewWOMedic - deadCrew;
		if(CheckShipSituationDaily_GenQuest(pchar) > 1) 
		{
			if(iTemp > 0) 
			{
				deadCrew += deadCrewWOMedic; // если эпидемия - матросы не лечатся, лекарство не потребляется
			}	
		}	
		else
		{
			if (iTemp > 0)
			{
				if (GetCargoGoods(mchar, GOOD_MEDICAMENT) < iTemp)
				{
					deadCrewWOMedic = iTemp - GetCargoGoods(mchar, GOOD_MEDICAMENT); // умерли от ран
					RemoveCharacterGoodsSelf(mchar, GOOD_MEDICAMENT, GetCargoGoods(mchar, GOOD_MEDICAMENT)); // все нулим
					deadCrew += deadCrewWOMedic; // трупов больше
					Log_Info("Из-за нехватки медикаментов от ран умерли " + deadCrewWOMedic + " матросов");
				}
				else
				{
					RemoveCharacterGoodsSelf(mchar, GOOD_MEDICAMENT, iTemp);
					if (GetCargoGoods(mchar, GOOD_MEDICAMENT) < 16)
					{
						Log_Info("На корабле " + mchar.Ship.Name + " осталось мало медикаментов");
					}
				}
			}
		}
		// расчёт медицины <--
		// Saved value is not needed anymore... (Gray 14.02.2005)
		DeleteAttribute(mchar, "EnemyRank");
        bQuestCheckProcessFreeze = false;//fix
        
		RemoveCharacterGoodsSelf(mchar, GOOD_WEAPON, deadCrew);
		
		crew = boarding_player_base_crew - deadCrew; // выжившие с бонусом
		Statistic_AddValue(mchar, "Sailors_dead", deadCrew);
		Statistic_AddValue(mchar, "DeadCrewBoard", deadCrew);
		
		AddCharacterExpToSkill(mchar, "Defence", makeint(deadCrew / 3 + 0.5)); //качаем защиту
        AddCharacterExpToSkill(mchar, "Grappling", makeint(deadCrew / 3 + 0.5));
                	
		// после боя падает мораль
		if (deadCrew > makeint(crew+0.3)) // погибло больше, чем выжило
		{
      		AddCrewMorale(mchar, sti(-20 / leaderSkill));
		}
		else
		{  //растет, если потерь мало
			AddCrewMorale(mchar, sti(leaderSkill));
		}

		// boal 22.01.2004 <--
		SetCrewQuantityOverMax(GetMainCharacter(), MakeInt(crew + 0.3)); // десант весь ГГ как перегруз команды
		Log_TestInfo("----- в конце стало " + crew +" матросов ---");
		//Пересчитываем команду соперника
		crew = 0;// какие ещё люди? все трупы! boarding_enemy_base_crew*(0.1 + rand(20)*0.01);
		if (boarding_echr_index >= 0)
		{
			SetCrewQuantity(&Characters[boarding_echr_index], MakeInt(crew + 0.3));
			boarding_echr_index = -1;
		}

		//Начислим опыт
		//AddCharacterExp(GetMainCharacter(), MakeInt(boarding_exp));
                
		//Настроим интерфейс
		Log_SetActiveAction("Nothing");
		EndBattleLandInterface();
		//Востановим адреса
		ref mchr = GetMainCharacter();
		mchr.location         = boarding_adr[0].location;
		mchr.location.group   = boarding_adr[0].group;
		mchr.location.locator = boarding_adr[0].locator;
		
		for(int i = 1; i < 4; i++)
		{
			int idx = GetOfficersIndex(GetMainCharacter(), i);
			if(idx < 0) continue;
			Characters[idx].location         = boarding_adr[i].location;
			Characters[idx].location.group   = boarding_adr[i].group;
			Characters[idx].location.locator = boarding_adr[i].locator;
		}
		//Выгружаемся в интерфейс
		LAi_boarding_process = false;
		// START MOD Code by Stone-D : 27/07/2003
        if (bCaptanSurrender)
        {
			ChangeCrewExp(pchar, "Soldiers", 4);
			LAi_SetCurHPMax(boarding_enemy);  // нужно, чтоб был живой!!!
			SetCrewQuantity(boarding_enemy, MakeInt(boarding_enemy_base_crew*(rand(20)*0.01))); // раз кэп живой, то можно раненых воскресить
			LaunchRansackMain(pchar, boarding_enemy, "captain"); //капитан в плен
			LAi_boarding_process = false;
			Event(SHIP_CAPTURED, "l", sti(boarding_enemy.index));
			return;
		}
		// END MOD Code by Stone-D : 27/07/2003
		if(boarding_location_type == BRDLT_SHIP)
		{       
		    ChangeCrewExp(pchar, "Soldiers", 5);
		    // нельзя это делать до формы, критерий будет "" LAi_SetCurHP(boarding_enemy, 0.0); // умер, чтоб на форме обмена не жил
			LaunchRansackMain(pchar, boarding_enemy, ""); //не сдался
			LAi_boarding_process = false;	 
			Event(SHIP_CAPTURED, "l", sti(boarding_enemy.index));
			return;
		}
		if(boarding_location_type == BRDLT_FORT)
		{
            ChangeCrewExp(pchar, "Soldiers", 7);
			Event(FORT_CAPTURED, "l", sti(boarding_enemy.index));
			boarding_enemy.Ship.Crew.Quantity = 10 + rand(350); // рабы (остатки выживших)
			LaunchFortCapture(boarding_enemy);
			LAi_boarding_process = false;
			return;
		}
		Trace("Boarding: unknow boarding location type");
		Log_TestInfo("Boarding - unknown boarding location type : " + boarding_location_type);
	}
}

//Разрешить перегрузку на следующую палубу
#event_handler("LAi_event_boarding_EnableReload", "LAi_EnableReload");
void LAi_EnableReload()
{
    //Log_Testinfo("LAi_BoardingGroupKill boardM = " + boardM);
	if (boardM == 1)
	{
	//	Trace("Выключить шума абордажа");
		//ResetSound();
		ResetSoundScheme(); //надо гасить только Scheme, иначе партиклы звука на кострах, факелах, и прочем - не пашут
		//StopSound(abordageSoundID, 0);
		SetSoundScheme("deck"); // обычная схема
		//SetMusic("music_bitva");
		boardM = -1;
		//Log_Testinfo("Выключить шума абордажа " + abordageSoundID);
	}
	Surrendered = CheckForSurrender(GetMainCharacter(), boarding_enemy, 2); // проверка сдачи в плен, перед каютой 2 - второй учет метода

	SetEventHandler("Control Activation","LAi_ActivateReload",1);
	Boarding_ReloadDeck = boarding_location;
	if (boarding_location_type != BRDLT_SHIP) Log_SetActiveAction("Reload"); // belamour убрать замок во время абордажа корабля
	// The ship transition has no lock icon: say that the way on is open.
	if (!Boarding_CabinLootReady()) Log_Info("Путь открыт: уберите оружие (E) и щёлкните левой кнопкой мыши.");
	//Уберём саблю
	ref mchr = GetMainCharacter();
	SendMessage(&mchr, "lsl", MSG_CHARACTER_EX_MSG, "ChangeFightMode", 0);
	
	// sd -->
	Log_TestInfo("Start boarding_enemy_crew_start: " + boarding_enemy_crew_start + " boarding_enemy_crew: " + boarding_enemy_crew);
	Log_TestInfo("Start boarding_player_crew_start: " + boarding_player_crew_start + " boarding_player_crew: " + boarding_player_crew);
	// sd <--
	
	//Вернём выживших обратно в кучу
	for(int i = 0; i < LAi_numloginedcharacters; i++)
	{
		int index = LAi_loginedcharacters[i];
		if(index >= 0)
		{
			if(index != GetMainCharacterIndex())
			{
				ref chr = &Characters[index];
				if(!LAi_IsDead(chr) && !IsOfficer(chr) && chr.model.animation != "mushketer") // boal && sd не нужны офицеры для матросов
				{
					if(chr.chr_ai.group == LAI_GROUP_PLAYER && !CheckAttribute(chr, "BoardingLootMate"))
					{
						boarding_player_crew = boarding_player_crew + 1;
						//LAi_tmpl_stay_InitTemplate(chr);  // 05.02.08 требует локаторов ГОТО, что б не ходили за ГГ матросы толпой - нихрена это не работает, всё равно ходят !
						//LAi_SetStayType(chr); // а вот так не ходят !!  <-- ugeen
						LAi_SetHuberStayType(chr); //нефиг им стоять, все-равно мешаются ! пущай расходятся по палубе
				}
				}
				/*
				// Fix избытка команды ! - убираем, глючный
				if(chr.model.animation == "mushketer" && !IsOfficer(chr)) //мушкетеров убираем с палубы
				{
                    ChangeCharacterAddress(chr, "none", "");
				}
				*/
			}
		}
	}
	// Jason: перебираем классы кораблей и определяем следующую палубу
	int eclass = sti(GetCharacterShipClass(boarding_enemy)); // класс корабля противника
	if (CheckAttribute(&Locations[boarding_location], "UpDeckType"))
	{
		switch (eclass)
		{
			case 1: Locations[boarding_location].boarding.nextdeck = "Boarding_GunDeck"; break;
			case 2: Locations[boarding_location].boarding.nextdeck = "Boarding_GunDeck"; break;
			case 3: Locations[boarding_location].boarding.nextdeck = "Boarding_Campus"; break;
			case 4: Locations[boarding_location].boarding.nextdeck = "Boarding_Campus"; break;
			case 5: Locations[boarding_location].boarding.nextdeck = "Boarding_Cargohold"; break;
			case 6: Locations[boarding_location].boarding.nextdeck = "Boarding_Cargohold"; break;
			case 7: Locations[boarding_location].boarding.nextdeck = ""; break;
		}
	}
	if (IsFort && Locations[boarding_location].boarding.nextdeck == "Boarding_bastion")
	{
		Locations[boarding_location].boarding.nextdeck = "Boarding_bastion"+(drand(1)+1);
	}
	// END MOD Code by Stone-D : 01/08/2003 -->
	Log_TestInfo("New boarding_player_crew: " + boarding_player_crew);
	Log_TestInfo("Next Location: " + Locations[boarding_location].boarding.nextdeck);
	Log_TestInfo("Enemy ship class: " + eclass);
	if (Boarding_CabinLootReady())
	{
		boarding_loot.cleared = true;
		PostEvent("Boarding_CabinLootDialog", 500);
	}
	// END MOD Code by Stone-D : 01/08/2003 <--
}

//Активация перегрузки на следующую палубу
void LAi_ActivateReload()
{
	string controlName = GetEventData();
	if(controlName != "ChrAction") return;
	if (Boarding_CabinLootReady())
	{
		// The same click opens chests and searches bodies. Keep those actions local.
		if (dialogRun || sti(InterfaceStates.Launched) || LAi_IsFightMode(pchar)) return;
		if (CheckAttribute(pchar, "boxname")) return;
		if (CheckAttribute(pchar, "activeItem") && pchar.activeItem != "") return;
		if (Dead_FindCloseBody() >= 0) return;
	}
	DelEventHandler("Control Activation", "LAi_ActivateReload");
	Log_SetActiveAction("Nothing");
	LAi_ReloadBoarding();
}

// F11 rescue for a stuck boarding deck: report and remove the enemies still
// standing here, then let the ordinary group-kill path open the way on.
string Boarding_DebugOpenPath()
{
	if (!LAi_boarding_process || boarding_location < 0) return "Сейчас не идёт абордаж.";
	if (pchar.location != Locations[boarding_location].id) return "Герой не на палубе абордажа.";
	float x, y, z, x1, y1, z1;
	GetCharacterPos(pchar, &x, &y, &z);
	int alive = 0;
	string report = "";
	int i, idx;
	ref chr;
	for (i = 0; i < LAi_numloginedcharacters; i++)
	{
		idx = LAi_loginedcharacters[i];
		if (idx < 0 || idx == GetMainCharacterIndex()) continue;
		chr = &Characters[idx];
		if (LAi_IsDead(chr) || !CheckAttribute(chr, "chr_ai.group")) continue;
		if (chr.chr_ai.group != LAI_GROUP_BRDENEMY) continue;
		alive++;
		if (alive <= 6 && GetCharacterPos(chr, &x1, &y1, &z1))
		{
			report = report + "; " + chr.model + ": " + makeint(sqrt(sqr(x1 - x) + sqr(z1 - z)) + 0.5) + " м, высота " + makeint(y1 - y) + " м";
		}
		LAi_SetImmortal(chr, false);
		LAi_KillCharacter(chr);
	}
	// No more reinforcements on this deck; the next deck recomputes its own.
	boarding_enemy_crew = 0;
	if (alive > 0)
	{
		Log_Info("Добиты оставшиеся враги: " + alive + ". Через 5 секунд путь откроется.");
		return "Оставалось врагов: " + alive + report + ". Все добиты. Через 5 секунд путь откроется: уберите оружие (E) и щёлкните левой кнопкой мыши.";
	}
	if (Boarding_ReloadDeck == boarding_location) return "Живых врагов нет, путь уже открыт: уберите оружие (E) и щёлкните левой кнопкой мыши.";
	DelEventHandler("Control Activation", "LAi_ActivateReload");
	LAi_EnableReload();
	return "Живых врагов не было, но переход не открылся. Открыт принудительно: уберите оружие (E) и щёлкните левой кнопкой мыши.";
}

//Расставить персонажей для боя
void LAi_SetBoardingActors(string locID)
{
    int    limit, i, iQty;
	ref    chr;
	string model, ani, sTemp;
	int    xhp;
	int    locIndex = FindLocation(locID);
	int    mclass = GetCharacterShipClass(GetMainCharacter());
	int    eclass = GetCharacterShipClass(boarding_enemy);
	int    iNation = sti(boarding_enemy.nation); 
	ref    mchr = GetMainCharacter(); // boal star with new loc always
    int    locMChar;
    
	limit = MAX_GROUP_SIZE;
	// локаторов разное число на моделях :( Переделал все на инфу из кода boal 01.01.05  +1 всегда для ГГ
	chr = &Locations[locIndex];
	
	if(CheckAttribute(chr, "boarding.locatorNum")) limit = sti(chr.boarding.locatorNum);

	Log_TestInfo("Location: " + locID + " Limit: " + limit);
	Log_TestInfo("Player: " + boarding_player_crew + " х " + boarding_player_crew_per_chr + " Enemy: " + boarding_enemy_crew + " х " + boarding_enemy_crew_per_chr);

	//Установим союзников из команды
	// boal прежде всего ставим офицеров, коротых в фотре почему-то нет -->
	/*if (IsFort) // boal 21.01.05 не прошло и года... починил в другом месте - правильно
	{
        for(i = 1; i < 4; i++)
		{
			int idx = GetOfficersIndex(mchr, i);
			if(idx < 0) continue;
            // boal 05.09.03 offecer need to go to abordage -->
		    if(makeint(Characters[idx].AbordageMode) == 0) continue;	// не берем
		    // грузим сами насильно уже в сущ локацию
		    chr = &Characters[idx];
		    PlaceCharacter(chr, mchr.location.group, mchr.location);
		}
	} */
	// boal прежде всего ставим офицеров, коротых в форте почему-то нет <--
    string sLocType = "loc";
	// определение стороны на палубе
	if (CheckAttribute(&Locations[locIndex], "UpDeckType"))
	{
	    sLocType = ChooseShipUpDeck(mchr, boarding_enemy);
	}
	if (!CheckAttribute(&Locations[locIndex], "CabinType"))
	{ // не грузим матросов в каюту
		for(i = LAi_numloginedcharacters; i < limit; i++)
		{
			if(boarding_player_crew <= 0) break;
			model = LAi_GetBoardingModel(mchr, &ani);
			// boal star with new loc always  -->
			if (mchr.location.locator == (sLocType + i))
			{ // искодим из того, что наша локация всегда < 4 офицеры пусть накладываются а матросик идет к противнику
	           locMChar = rand(3);
	           while (mchr.location.locator == (sLocType + locMChar))
	           {
	               locMChar = rand(3);
	           }
		       chr = LAi_CreateFantomCharacterEx(model, ani, "rld", sLocType+locMChar);// 0-всегда свободен, если офицеров нет, а i != 0, тк мы точно есть
			}
			else
			{
			   chr = LAi_CreateFantomCharacterEx(model, ani, "rld", sLocType + i);
			}
			// boal star with new loc always  <--

			LAi_group_MoveCharacter(chr, LAI_GROUP_PLAYER);

			boarding_player_crew = boarding_player_crew - 1;
			// boal расчёт как у нормальных фантомов -->
			//LAi_SetAdjustFencingSkill(chr, 3.0, 6.0);
			//LAi_AdjustFencingSkill(chr);

			// boal <--
			if (!IsFort)
			{
	            SetFantomParamAbordOur(chr);
			}
			else
			{
			    SetFantomParamFortOur(chr);
			}
			SetNewModelToChar(chr); //иначе сабли не те, что реально
			chr.AboardFantom = true;
			AddCharHP(chr, boarding_player_hp); // влияение опыта и морали в НР
			/*if (!bNewFantomGenerator)
	        {
				xhp = GetBoarding_player_hp(boarding_player_hp);
				LAi_SetHP(chr, xhp, xhp);
			}*/
		}
		//ставим своих мушкетеров -->
		if (CheckOfficersPerk(mchr, "MusketsShoot") && CheckAttribute(&Locations[locIndex], "UpDeckType") && !CheckAttribute(boarding_enemy, "GenQuest.CrewSkelMode"))
		{
			if (!IsFort) iQty = 2;
			else iQty = 3;
			for(i=1; i<=iQty; i++)
			{
				if (LAi_CheckLocatorFree("rld", sLocType+"mush"+i))
				{			
					model = LAi_GetBoardingMushketerModel(mchr);
					chr = GetCharacter(NPC_GenerateCharacter("GenChar_", model, "man", "mushketer", 5, sti(mchr.nation), 0, false));
					chr.id = "GenChar_" + chr.index;
					chr.AboardFantom = true;
					if (!IsFort) chr.MusketerDistance = 0;
					LAi_SetWarriorType(chr);
					LAi_group_MoveCharacter(chr, LAI_GROUP_PLAYER);
					ChangeCharacterAddressGroup(chr, locID, "rld", sLocType+"mush"+i);
				}
				if (!IsFort) SetMushketerParamAbordOur(chr);
				else SetMushketerParamFortOur(chr);
				AddCharHP(chr, boarding_player_hp); // влияение опыта и морали в НР
			}
		}
		//<-- ставим своих мушкетеров
	}
	//Установим врагов
	if (sLocType == "loc")
	{
	    sLocType = "aloc";
	}
	else
	{
	    sLocType = "loc";
	}
	trace("sLocType = " + sLocType);
	arrayNPCModelHow = 0;
	for(i = 0; i < limit; i++) // <= тк loc0 .. loc4 = 5
	{
		if(boarding_enemy_crew <= 0) break;
		
		//ВРЕМЕННАЯ ЗАТЫЧКА -->
		if(!IsFort) model = LAi_GetBoardingModel(boarding_enemy, &ani);
		else
		{
			ani = "man";
			switch(iNation)
			{
				case ENGLAND:	model = "sold_eng_"+(rand(7)+1);	break;
				case FRANCE:	model = "sold_fra_"+(rand(7)+1);	break;
				case SPAIN: 	model = "sold_spa_"+(rand(7)+1);	break;
				case HOLLAND:	model = "sold_hol_"+(rand(7)+1);	break;
				case PIRATE:	model = "pirate_"  +(rand(7)+1);	break;
			}
		}
		//<-- ВРЕМЕННАЯ ЗАТЫЧКА
		
		if (i == 0 && CheckAttribute(&Locations[locIndex], "boarding.Loc.Capt")) //локатор каюты
		{
		    chr = LAi_CreateFantomCharacterEx(model, ani, "rld", Locations[locIndex].boarding.Loc.Capt);
		}
		else
		{
			chr = LAi_CreateFantomCharacterEx(model, ani, "rld", sLocType + i);
		}
		
		//ВРЕМЕННАЯ ЗАТЫЧКА -->
		if(IsFort)
		{
			chr.nation = iNation;
			if (iNation == PIRATE)
				SetNPCModelUniq(chr, "pirate", MAN);
			else 
				SetNPCModelUniq(chr, "army_sold", MAN);
		}
		//<-- ВРЕМЕННАЯ ЗАТЫЧКА
		
		LAi_group_MoveCharacter(chr, LAI_GROUP_BRDENEMY);
		
		boarding_enemy_crew = boarding_enemy_crew - 1;
		// boal расчёт как у нормальных фантомов -->
		//LAi_SetAdjustFencingSkill(chr, 2.0, 6.0);
		//LAi_AdjustFencingSkill(chr);
		
		if (!IsFort)
		{
            SetFantomParamAbordEnemy(chr);
		}
		else
		{
            SetFantomParamFortEnemy(chr);
			//xhp = GetBoarding_enemy_hp(LAi_GetCharacterMaxHP(chr));
		}
		// капитана в рубку!!! boal
		if (i == 0 && CheckAttribute(&Locations[locIndex], "CabinType"))
		{
			ChangeAttributesFromCharacter(chr, boarding_enemy, true);
			chr.CaptanId = boarding_enemy.id; // иначе у фантома свой ИД   // to_do поправить опечатку
			boarding_enemy.CaptanId = boarding_enemy.id;
			chr.SuperShooter = true; // супер стрелок (вероятность пальбы выше, от сложности, если ещё и пистоль есть)
			if (boarding_enemy.sex == "man") chr.greeting = "CapSinkShip";
			SetCharacterPerk(chr, "Energaiser"); // скрытый перк даёт 1.5 к приросту энергии, дается ГГ и боссам уровней
			if (CheckAttribute(chr,"Situation"))
			{
				if(bSeaCanGenerateShipSituation) SetQuestAboardCabinDialogSituation(chr);
				else DeleteAttribute(chr,"Situation");
			}
			else
			{
				CaptainComission_GenerateSituation(chr);
				SetQuestAboardCabinDialog(chr); /// проверка на минНр
			}	
			// если это место отработало, то кэп либо убит, либо по квестам сдаётся в плен
			// 1.2.3 эффект кирасы
			//if (CheckCharacterPerk(chr, "Ciras"))
			//{
		    xhp = makeint((MOD_SKILL_ENEMY_RATE*2+sti(chr.rank))/10.0);

		    if (xhp > 0)
		    {
		        if (xhp >= 5) xhp = 5;
		        // путаница с 3  и 4 кирасами (меняем)
		        if (xhp == 3)
				{
					xhp = 4;
				}
				else
				{
				    if (xhp == 4) xhp = 3;
				}
				model = "cirass" + xhp;
				chr.cirassId  = Items_FindItemIdx(model);
				Log_TestInfo("На капитане кираса " + model);
		    }
			//}
		}
		SetNewModelToChar(chr); //иначе сабли не те, что реально
		chr.AboardFantom = true;
		AddCharHP(chr, boarding_enemy_hp); // влияение опыта и морали в НР
		
		// Jason: на палубе уменьшаем хитпоинты вражеским тушкам до 85% от расчётного
		if (CheckAttribute(&Locations[locIndex], "UpDeckType"))
		{
			int ihp = LAi_GetCharacterHP(chr)*0.85+0.5;
			LAi_SetHP(chr, ihp, ihp);
		}
		// Jason: в инсайдах уменьшаем хитпоинты вражеским тушкам, т.к. возросло вдвое их количество
		if (CheckAttribute(&Locations[locIndex], "InsideDeckType") || CheckAttribute(&Locations[locIndex], "AddFortType"))
		{
			ihp = LAi_GetCharacterHP(chr)/1.5;
			LAi_SetHP(chr, ihp, ihp);
		}
        GreatRecipe_BoardingFighter(chr, boarding_enemy);
        GreatRecipe_AllianceArmCaptain(chr, boarding_enemy);
	}
	//ставим вражеских мушкетеров -->
	if (CheckCharacterPerk(boarding_enemy, "MusketsShoot") || IsFort)
	{
		if (CheckAttribute(&Locations[locIndex], "UpDeckType") && !CheckAttribute(boarding_enemy, "GenQuest.CrewSkelMode"))
		{
			if (!IsFort) iQty = 2;
			else iQty = 3;	
			for(i=1; i<=iQty; i++)
			{
				if (LAi_CheckLocatorFree("rld", sLocType+"mush"+i))
				{
					if (IsFort) model = NationShortName(iNation)+"_mush_"+(rand(3)+1); //ВРЕМЕННАЯ ЗАТЫЧКА
					else model = LAi_GetBoardingMushketerModel(boarding_enemy);		
					chr = GetCharacter(NPC_GenerateCharacter("GenChar_", model, "man", "mushketer", 5, sti(boarding_enemy.nation), 0, false));
					chr.id = "GenChar_" + chr.index;
					chr.AboardFantom = true;
					chr.MusketerDistance = 0;
					LAi_SetWarriorType(chr);
					LAi_group_MoveCharacter(chr, LAI_GROUP_BRDENEMY);
					ChangeCharacterAddressGroup(chr, locID, "rld", sLocType+"mush"+i);
					boarding_enemy_crew = boarding_enemy_crew - 1;
				}
				if (!IsFort) SetMushketerParamAbordEnemy(chr);
				else SetMushketerParamFortEnemy(chr);
				AddCharHP(chr, boarding_enemy_hp); // влияение опыта и морали в НР
                GreatRecipe_BoardingFighter(chr, boarding_enemy);
			}			
		}
	}
	//<-- ставим вражеских мушкетеров
	//Заставим драться эти 2 группы
	LAi_group_FightGroupsEx(LAI_GROUP_PLAYER, LAI_GROUP_BRDENEMY, true, GetMainCharacterIndex(), -1, false, false);
	LAi_group_SetCheckEvent(LAI_GROUP_BRDENEMY);
}

//Убийство группы
void LAi_BoardingGroupKill()
{
	string group = GetEventData();
	if(group != LAI_GROUP_BRDENEMY) return;
	// отключим шум абордажа (который включается при аларме в sound.c)

	PostEvent("LAi_event_boarding_EnableReload", 5000);
}

//Моделька для абордажного персонажа
string LAi_GetBoardingModel(ref rCharacter, ref ani)
{
	ani = "man";
	int iNation = sti(rCharacter.nation);
	string atr;
	string model;
	
	int shClass = GetCharacterShipType(rCharacter); //beta
	if (shClass != SHIP_NOTUSED)
	{
		ref rBaseShip = GetRealShip(sti(rCharacter.Ship.Type));
		shClass = sti(rBaseShip.Class);
	}
	
	if (CheckAttribute(rCharacter, "GenQuest.CrewSkelMode"))
	{
		model = GetRandSkelModel();
		ani = "man";
		return model;
	}	

	if(sti(rCharacter.index) == GetMainCharacterIndex())
	{
		// boal 290904 форма солдат -->
		if (CheckAttribute(rCharacter, "GenQuest.CrewSkelMode"))
		{
			model = GetRandSkelModel();
			ani = "man";
			return model;
		}
		if (isMainCharacterPatented() && sti(Items[sti(rCharacter.EquipedPatentId)].TitulCur) > 1) //форма только со звания капитан
		{
			if(shClass == 1) atr = "boardingModel.enemy_elite";
			else atr = "boardingModel.enemy";
			iNation = sti(Items[sti(rCharacter.EquipedPatentId)].Nation);
		}
		else
		{
			atr = "boardingModel.player";
		}
		// boal 290904 форма солдат <--
	}
	else
	{	//boal -->
		if (CheckAttribute(rCharacter, "Ship.Mode") && rCharacter.Ship.Mode == "Trade")
		{
			atr = "boardingModel.merchant";
		}
		else
		{//boal <--
			if(shClass == 1) atr = "boardingModel.enemy_elite";
			else atr = "boardingModel.enemy";
		}
	}
	
	if (iNation < 0) iNation = PIRATE;
	//eddy. замаскировавшися пиратов тоже надо учитывать
	if (CheckAttribute(rCharacter, "Ship.Mode") && rCharacter.Ship.Mode == "Pirate" && !IsMainCharacter(rCharacter)) iNation = PIRATE;
	if (iNation == PIRATE && shClass < 3 && !IsMainCharacter(rCharacter)) atr = "boardingModel.enemy_elite"; //watch_type
	Nations[iNation].boardingModel.player = "";
	Nations[iNation].boardingModel.merchant = "";
	Nations[iNation].boardingModel.enemy = "";
	Nations[iNation].boardingModel.enemy_elite = "";
		
	aref models;
	makearef(models, Nations[iNation].(atr));
	int num = GetAttributesNum(models);
	if(num <= 0) return "";
	int i = rand(num - 1);
	atr = GetAttributeName(GetAttributeN(models, i));
	model = models.(atr);
	atr = atr + ".ani";
	if(CheckAttribute(models, atr))
	{
		if(models.(atr) != "")
		{
			ani = models.(atr);
		}
	}
	return model;
}

string LAi_GetBoardingMushketerModel(ref rCharacter)
{
	string model;
	int iNation = sti(rCharacter.nation);
	
	int shClass = GetCharacterShipType(rCharacter); //beta
	if (shClass != SHIP_NOTUSED)
	{
		ref rBaseShip = GetRealShip(sti(rCharacter.Ship.Type));
		shClass = sti(rBaseShip.Class);
	}
	
	if(sti(rCharacter.index) == GetMainCharacterIndex())
	{
        if (isMainCharacterPatented() && sti(Items[sti(rCharacter.EquipedPatentId)].TitulCur) > 1) //форма только со звания капитан
        {
            iNation = sti(Items[sti(rCharacter.EquipedPatentId)].Nation);
        }
        else return "mush_ctz_"+(rand(2)+4); //Матросы
	}
	else
    {
		if (CheckAttribute(rCharacter, "Ship.Mode") && rCharacter.Ship.Mode == "Trade")
		{
            return "mush_ctz_"+(rand(2)+1); //Контрики; to_do: купцам отдельно
        }
		else
        {
            iNation = sti(rCharacter.nation);
        }
	}
	
	if (iNation < 0) iNation = PIRATE;
	//eddy. замаскировавшися пиратов тоже надо учитывать
	if (CheckAttribute(rCharacter, "Ship.Mode") && rCharacter.Ship.Mode == "Pirate" && !IsMainCharacter(rCharacter)) iNation = PIRATE;
	if(iNation == PIRATE) //to_do: лучше через iTemp на номер модели
	{
		if(shClass < 3) model = "mush_ctz_" + (rand(2)+10); //Элитные наёмники
		else model = "mush_ctz_" + (rand(2)+7); //Пираты
	}
	else
	{
		if(shClass == 1) model = "navy_mush_" + NationShortName(iNation) + "_" + (rand(2)+4); //Ветераны
		else model = "navy_mush_" + NationShortName(iNation) + "_" + (rand(2)+1); //Флот
	}	
	return model;
}

// boal 03/08/06 полностью переписал метод Stone-D от 27/07/2003
bool CheckForSurrender(ref mchr, ref echr, int _deck)
{
	if (CheckAttribute(echr, "NoSurrender")) return false;
    if(_deck != 0 && boarding_location_type == BRDLT_FORT) return false; // Deck zero is a sea-only evaluation.
    
    if (GetPrisonerQty() > PRISONER_MAX) return false; // очень много пленых
    
	if (sti(echr.rank) > (50 - MOD_SKILL_ENEMY_RATE)) return false; //max уровень кэпов

	if (!IsCharacterPerkOn(mchr,"SeaDogProfessional")) //скрытая фича-пасхалка
	{
		if (sti(mchr.rank) < (sti(echr.rank) - MOD_SKILL_ENEMY_RATE / 2))  return false; // 26/06/07 Проверка на ранг
	}
    
	int eclass = GetCharacterShipClass(echr);
	int mclass = GetCharacterShipClass(mchr);
	if (eclass == 1) return false; // 1 класс не сдаётся в принципе
	
	float fCrewRate = 0.5;  
	if (sti(echr.Nation) == PIRATE)
	{
		fCrewRate = 0.2;
	}
	else
	{
		if (CheckAttribute(echr, "Ship.Mode") && echr.Ship.Mode == "Trade") // торговцы склонны сдаться
		{
			fCrewRate = 0.9; 
		}
	}
	
	float mcrew = stf(GetWeaponCrew(mchr, GetCrewQuantity(mchr))); // честный учет с оружием
	float ecrew = stf(GetCrewQuantity(echr));
	
	float fRep    = abs(REPUTATION_NEUTRAL - sti(mchr.reputation)) / 50.0; // приведение к 0..1
	float emorale = stf(echr.ship.crew.morale) / MORALE_MAX; // 0..1  это рандом
	float mmorale = stf(mchr.ship.crew.morale) / MORALE_MAX; // 0..1
	float mskill  = (GetSummonSkillFromNameToOld(mchr, "Leadership") + GetSummonSkillFromNameToOld(mchr, "Grappling")) / 20.0;  // 0..10
	float eskill  = (GetCharacterSkillToOld(echr, "Leadership") + GetCharacterSkillToOld(echr, "Defence")) / 20.0;    // 0..10

    mcrew = mcrew * (mcrew * GetCrewExp(mchr, "Soldiers")) / (GetOptCrewQuantity(mchr) * GetCrewExpRate()); 
    ecrew = ecrew * (ecrew * GetCrewExp(echr, "Soldiers")) / (GetOptCrewQuantity(echr) * GetCrewExpRate());  // это рандом, а значит случайность
    mcrew = mcrew *(0.5 + mmorale);
    ecrew = ecrew *(0.5 + emorale); // рандом в  emorale - она ранд
    
    mcrew = mcrew * (0.2 + mskill)*(0.05 + fRep)*fCrewRate;
    ecrew = ecrew * (0.2 + eskill);
	// подсчет компаньонов у сторон  -->
    int mShip = GetCompanionQuantity(mchr);
    int eShip;
    string sGroupID = Ship_GetGroupID(echr);
    if (sGroupID != "")
    {
    	eShip = Group_GetLiveCharactersNum(sGroupID);
    }
    else
    {
    	eShip = 1;
    }
	// <--
	float fStep = 1;
	if (_deck == 2)
	{
		fStep = 1.4;
	}
    mcrew = mcrew * (1.0 + mclass / 20.0) * fStep; // влияние класса минимально, тк есть в экипаже
    ecrew = ecrew * (1.0 + eclass / 20.0);  // класс также влияет наоборот, даёт бонус мелким
    
    mcrew = mcrew * (1.0 + (mShip-1) / 5.0);
    ecrew = ecrew * (1.0 + (eShip-1) / 5.0);
    if (bBettaTestMode) // иначе плодил компил.лог в подзорку
    {
    	Log_Info("Surrender Hero = "+ mcrew + "    Enemy = " + ecrew + " eShipQty = " + eShip);
    }
    if (mcrew > ecrew)
	{
		return true; // Yay! Surrender!
	}
	return false; // не сдался
}

// boal 03/12/05 выбор локатора от корабля лок - маленькие, алок - большие-->
string ChooseShipUpDeck(ref _mchar, ref _enemy)
{
    string sLoc = "loc";
    
	if (GetCargoMaxSpace(_mchar) > GetCargoMaxSpace(_enemy))
	{
	    sLoc = "aloc";
	}
	
    return sLoc;
}
// boal 03/12/05 <--
