// Local-sea mode: one transient scene flag drives ship physics, lighting and music.
string SEA_PHONK_TRACK = "MUSIC\\phonk-drive.mp3";

int SeaPhonk_PlayerDefenseType(int type)
{
    if (type < 0 || type > 3) return 0;
    if (type == 2) return 3;
    return type;
}

int SeaPhonk_SpawnDefenseType(int type)
{
    if (type < 0 || type > 4) return 2;
    if (type == 3) return 4;
    return type;
}

int SeaPhonk_DefensePerTarget(int count)
{
    if (count < 1) return 1;
    if (count > 8) return 8;
    return count;
}

string SeaPhonk_MissileName(int type)
{
    if (type == 0) return "Кинжал";
    if (type == 1) return "Калибр";
    if (type == 2) return "Шторм";
    if (type == 3) return "Случайная";
    if (type == 4) return "Орешник";
    if (type == 5) return "Пэтриот (ПВО)";
    if (type == 6) return "Панцирь (ПВО)";
    if (type == 7) return "Циркон";
    return "";
}

int SeaPhonk_NextMissileType(int type)
{
    if (type == 3) return 0;
    if (type == 0) return 7;
    if (type == 7) return 1;
    if (type == 1) return 2;
    if (type == 2) return 4;
    if (type == 4) return 5;
    if (type == 5) return 6;
    return 3;
}

int SeaPhonk_NextAttackMissileType(int type)
{
    if (type == 3) return 0;
    if (type == 0) return 7;
    if (type == 7) return 1;
    if (type == 1) return 2;
    if (type == 2) return 4;
    return 3;
}

// Presentation only; the existing saved/native profile ID remains unchanged.
string SeaPhonk_FocusedImpactLabel()
{
    return XI_ConvertString("PhonkFocusedImpact");
}

void SeaPhonk_DeckCameraControl(string name, string keyName, bool reevaluate)
{
    if (!reevaluate && CheckAttribute(&objControlsState, "keygroups.Sailing1Pers." + name)) return;
    int key = CI_GetKeyCode(keyName);
    aref group, item, groups;
    makearef(group, objControlsState.keygroups.Sailing1Pers);
    for (int i = 0; i < GetAttributesNum(group); i++)
    {
        item = GetAttributeN(group, i);
        if (GetAttributeName(item) != name && GetAttributeValue(item) == keyName) key = -1;
    }
    // The reverse map also contains controls in other, mutually exclusive
    // groups. Only an ungrouped control is active alongside the deck group.
    string path = "map.keys.key_" + CI_GetKeyCode(keyName);
    if (CheckAttribute(&objControlsState, path))
    {
        string other = objControlsState.(path);
        bool grouped = false;
        makearef(groups, objControlsState.keygroups);
        for (i = 0; i < GetAttributesNum(groups); i++)
        {
            group = GetAttributeN(groups, i);
            if (CheckAttribute(group, other)) grouped = true;
        }
        if (other != name && !grouped) key = -1;
    }
    int flags = 0;
    if (key < 0) flags = -1;
    CI_CreateAndSetControls("Sailing1Pers", name, key, flags, true);
}

void SeaPhonk_FlightControl(bool restore)
{
    string path = "keygroups.Sailing3Pers.Phonk_Jet";
    bool hasMain = CheckAttribute(&objControlsState, path);
    if (restore || !hasMain || objControlsState.(path) == "VK_CONTROL" || objControlsState.(path) == "vk_control")
    {
        if (!hasMain) path = "keygroups.Sailing1Pers.Phonk_Jet";
        if (!CheckAttribute(&objControlsState, path)) path = "keygroups.BattleInterfaceControls.Phonk_Jet";
        int key = CI_GetKeyCode("VK_SHIFT");
        int flags = 0;
        if (CheckAttribute(&objControlsState, path))
        {
            string name = objControlsState.(path);
            if (name == "VK_CONTROL" || name == "vk_control")
            {
                key = CI_GetKeyCode("VK_SHIFT");
            }
            else
            {
                key = -1; // Preserve deliberate unbinding as well as a custom key.
                if (name != "") key = CI_GetKeyCode(name);
                if (CheckAttribute(&objControlsState, path + ".state")) flags = sti(objControlsState.(path).state);
                if (key < 0 && flags == 0) flags = -1;
            }
        }
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_Jet", key, flags, true);
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing1Pers.Phonk_Jet") ||
        objControlsState.keygroups.Sailing1Pers.Phonk_Jet == "VK_CONTROL" ||
        objControlsState.keygroups.Sailing1Pers.Phonk_Jet == "vk_control")
        MapControlToGroup("Phonk_Jet", "Sailing1Pers");
    if (!CheckAttribute(&objControlsState, "keygroups.BattleInterfaceControls.Phonk_Jet") ||
        objControlsState.keygroups.BattleInterfaceControls.Phonk_Jet == "VK_CONTROL" ||
        objControlsState.keygroups.BattleInterfaceControls.Phonk_Jet == "vk_control")
        MapControlToGroup("Phonk_Jet", "BattleInterfaceControls");

    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_Submarine"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_Submarine", CI_GetKeyCode("VK_CONTROL"), 0, true);
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing1Pers.Phonk_Submarine"))
        MapControlToGroup("Phonk_Submarine", "Sailing1Pers");
    if (!CheckAttribute(&objControlsState, "keygroups.BattleInterfaceControls.Phonk_Submarine"))
        MapControlToGroup("Phonk_Submarine", "BattleInterfaceControls");
}

void SeaPhonk_InitControls()
{
    SeaPhonk_DeckCameraControl("Phonk_DeckCameraUp", "KEY_Z", false);
    SeaPhonk_DeckCameraControl("Phonk_DeckCameraDown", "KEY_X", false);
    SeaPhonk_FlightControl(false);
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_Nuclear") ||
        objControlsState.keygroups.Sailing3Pers.Phonk_Nuclear == "KEY_8" ||
        objControlsState.keygroups.Sailing3Pers.Phonk_Nuclear == "KEY_6")
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_Nuclear", CI_GetKeyCode("KEY_7"), 0, true);
        MapControlToGroup("Phonk_Nuclear", "Sailing1Pers");
        MapControlToGroup("Phonk_Nuclear", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_NuclearMenu"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_NuclearMenu", CI_GetKeyCode("KEY_K"), 0, true);
        MapControlToGroup("Phonk_NuclearMenu", "Sailing1Pers");
        MapControlToGroup("Phonk_NuclearMenu", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_NuclearMode"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_NuclearMode", CI_GetKeyCode("KEY_J"), 0, true);
        MapControlToGroup("Phonk_NuclearMode", "Sailing1Pers");
        MapControlToGroup("Phonk_NuclearMode", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_NuclearPower"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_NuclearPower", CI_GetKeyCode("KEY_L"), 0, true);
        MapControlToGroup("Phonk_NuclearPower", "Sailing1Pers");
        MapControlToGroup("Phonk_NuclearPower", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_Rangefinder"))
    {
        int key = CI_GetKeyCode("VK_A_POINT");
        if (CheckAttribute(&objControlsState, "map.keys.key_186")) key = -1;
        aref group, control;
        string groupName;
        for (int g = 0; g < 3; g++)
        {
            if (g == 0) groupName = "Sailing3Pers";
            if (g == 1) groupName = "Sailing1Pers";
            if (g == 2) groupName = "BattleInterfaceControls";
            makearef(group, objControlsState.keygroups.(groupName));
            for (int i = 0; i < GetAttributesNum(group); i++)
            {
                control = GetAttributeN(group, i);
                if (GetAttributeValue(control) == "VK_A_POINT") key = -1;
            }
        }
        int state = 0;
        if (key < 0) state = -1;
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_Rangefinder", key, state, true);
        MapControlToGroup("Phonk_Rangefinder", "Sailing1Pers");
        MapControlToGroup("Phonk_Rangefinder", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_NuclearInterval") ||
        objControlsState.keygroups.Sailing3Pers.Phonk_NuclearInterval == "KEY_I")
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_NuclearInterval", CI_GetKeyCode("KEY_U"), 0, true);
        MapControlToGroup("Phonk_NuclearInterval", "Sailing1Pers");
        MapControlToGroup("Phonk_NuclearInterval", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_Harpoon") ||
        objControlsState.keygroups.Sailing3Pers.Phonk_Harpoon == "KEY_9")
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_Harpoon", CI_GetKeyCode("KEY_0"), 0, true);
        MapControlToGroup("Phonk_Harpoon", "Sailing1Pers");
        MapControlToGroup("Phonk_Harpoon", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_Laser") ||
        objControlsState.keygroups.Sailing3Pers.Phonk_Laser == "KEY_9")
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_Laser", CI_GetKeyCode("KEY_8"), 0, true);
        MapControlToGroup("Phonk_Laser", "Sailing1Pers");
        MapControlToGroup("Phonk_Laser", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_HarpoonRelease"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_HarpoonRelease", CI_GetKeyCode("KEY_C"), 0, true);
        MapControlToGroup("Phonk_HarpoonRelease", "Sailing1Pers");
        MapControlToGroup("Phonk_HarpoonRelease", "BattleInterfaceControls");
    }
    if (!CheckAttribute(&objControlsState, "keygroups.Sailing3Pers.Phonk_HarpoonWinch"))
    {
        CI_CreateAndSetControls("Sailing3Pers", "Phonk_HarpoonWinch", CI_GetKeyCode("KEY_V"), 0, true);
        MapControlToGroup("Phonk_HarpoonWinch", "Sailing1Pers");
        MapControlToGroup("Phonk_HarpoonWinch", "BattleInterfaceControls");
    }
}

bool SeaPhonk_AppearanceActive(ref character)
{
    return CheckAttribute(character, "SeaPhonk.Appearance.Model") &&
        CheckAttribute(character, "SeaPhonk.Appearance.Animation");
}

bool SeaPhonk_IsRetiredModel(string model)
{
    return model == "Putin" || model == "Putin_mush";
}

// The substituted model is no longer shipped. A save that kept it without a
// usable snapshot gets the hero's own first costume instead of a missing file.
void SeaPhonk_ReplaceRetiredModel(ref character)
{
    if (!CheckAttribute(character, "HeroModel")) return;
    string own = GetSubStringByNum(character.HeroModel, 0);
    if (own == "" || SeaPhonk_IsRetiredModel(own)) return;
    if (CheckAttribute(character, "questTemp.LSC.immersions.model") &&
        SeaPhonk_IsRetiredModel(character.questTemp.LSC.immersions.model))
        character.questTemp.LSC.immersions.model = own;
    if (!CheckAttribute(character, "model") || !SeaPhonk_IsRetiredModel(character.model)) return;
    character.model = own;
    SetNewModelToChar(character);
}

void SeaPhonk_RestoreAppearance(ref character)
{
    SeaPhonk_RestoreSnapshot(character);
    SeaPhonk_ReplaceRetiredModel(character);
}

void SeaPhonk_RestoreSnapshot(ref character)
{
    if (!SeaPhonk_AppearanceActive(character)) return;
    // An incomplete or already corrupted snapshot cannot recover the original.
    if (character.SeaPhonk.Appearance.Model == "" || character.SeaPhonk.Appearance.Animation == "" ||
        SeaPhonk_IsRetiredModel(character.SeaPhonk.Appearance.Model)) return;
    if (character.model == "protocusto")
    {
        // Keep the diving suit sentinel; repair the model the quest restores on exit.
        if (!CheckAttribute(character, "questTemp.LSC.immersions.model") ||
            !CheckAttribute(character, "questTemp.LSC.immersions.animation")) return;
        if (!SeaPhonk_IsRetiredModel(character.questTemp.LSC.immersions.model)) return;
        character.questTemp.LSC.immersions.model = character.SeaPhonk.Appearance.Model;
        character.questTemp.LSC.immersions.animation = character.SeaPhonk.Appearance.Animation;
        DeleteAttribute(character, "SeaPhonk.Appearance");
        return;
    }
    // Another system may have already changed the model; retain the snapshot
    // until the substituted model is actually present and can be restored.
    if (!SeaPhonk_IsRetiredModel(character.model)) return;
    character.model = character.SeaPhonk.Appearance.Model;
    character.model.animation = character.SeaPhonk.Appearance.Animation;
    DeleteAttribute(character, "SeaPhonk.Appearance");
    SetNewModelToChar(character);
}

// Каюта и шлюпка на палубе ставят bAbordageStarted, но морская сцена (и Sea.Phonk)
// остаётся загруженной и заморожена. Это пауза режима, а не его выключение:
// раньше первый же кадр удалял Sea.Phonk без снимка, и после возврата из каюты
// ракеты, лазер и гарпун не работали, хотя меню показывало «ВКЛ».
bool SeaPhonk_IsPausedAboard()
{
    if (!bAbordageStarted || !bSeaActive || !IsEntity(&Sea) || IsEntity(&worldMap)) return false;
    return CheckAttribute(&Sea, "Phonk.Active") && sti(Sea.Phonk.Active) != 0;
}

bool SeaPhonk_IsActive()
{
    if (!bSeaActive || !IsEntity(&Sea) || IsEntity(&worldMap) || bAbordageStarted) return false;
    if (!CheckAttribute(&Sea, "Phonk.Active") || sti(Sea.Phonk.Active) == 0) return false;
    if (CheckAttribute(pchar, "Ship.HP") && stf(pchar.Ship.HP) <= 0.0) return false;
    return true;
}

bool SeaPhonk_ProtectsShip(aref character)
{
    return SeaPhonk_IsActive() && CheckAttribute(character, "index") &&
        sti(character.index) == GetMainCharacterIndex() && LAi_IsImmortal(character);
}

bool SeaPhonk_HasUnlimitedAmmo(aref character)
{
    // Keep virtual rounds virtual during death/sea teardown until Reset unloads.
    return CheckAttribute(&Sea, "Phonk.Active") && sti(Sea.Phonk.Active) != 0 &&
        CheckAttribute(character, "index") && sti(character.index) == GetMainCharacterIndex();
}

void SeaPhonk_SetActive(bool active)
{
    // Reload unloads synchronously, then loads on the next native Execute.
    // Return physical rounds before entry; discard virtual rounds before exit.
    if (bSeaLoaded && IsEntity(&AISea) && IsEntity(pchar) &&
        CheckAttribute(pchar, "Ship.Cannons.Charge.Type"))
        SendMessage(&AISea, "la", AI_MESSAGE_CANNON_RELOAD, pchar);
    Sea.Phonk.Active = active;
    if (active)
    {
        Sea.Phonk.AirDefenseType = 3;
        if (CheckAttribute(pchar, "SeaPhonk.AirDefenseType"))
            Sea.Phonk.AirDefenseType = SeaPhonk_PlayerDefenseType(sti(pchar.SeaPhonk.AirDefenseType));
        Sea.Phonk.AirDefensePerTarget = 3;
        if (CheckAttribute(pchar, "SeaPhonk.AirDefensePerTarget"))
            Sea.Phonk.AirDefensePerTarget = SeaPhonk_DefensePerTarget(sti(pchar.SeaPhonk.AirDefensePerTarget));
        if (!CheckAttribute(&Sea, "Phonk.AirDefenseRange")) Sea.Phonk.AirDefenseRange = 3000;
        if (!CheckAttribute(&Sea, "Phonk.AirDefenseInterval")) Sea.Phonk.AirDefenseInterval = 0.15;
        if (!CheckAttribute(&Sea, "Phonk.AirDefenseMax")) Sea.Phonk.AirDefenseMax = 12;
    }
    if (active)
    {
        Sea.Phonk.EnemyCannonsEnabled = 1;
        if (CheckAttribute(pchar, "SeaPhonk.Enemy.CannonsEnabled"))
            Sea.Phonk.EnemyCannonsEnabled = sti(pchar.SeaPhonk.Enemy.CannonsEnabled) != 0;
        Sea.Phonk.EnemyCannonRange = 0;
        if (CheckAttribute(pchar, "SeaPhonk.Enemy.CannonRange"))
            Sea.Phonk.EnemyCannonRange = sti(pchar.SeaPhonk.Enemy.CannonRange);
    }
    if (active && !CheckAttribute(&Sea, "Phonk.MissileType")) Sea.Phonk.MissileType = 3;
    if (active && !CheckAttribute(&Sea, "Phonk.MissileWarhead")) Sea.Phonk.MissileWarhead = 5;
    if (active && !CheckAttribute(&Sea, "Phonk.WarheadBalance")) Sea.Phonk.WarheadBalance = -1.0;
    if (active && sti(Sea.Phonk.MissileWarhead) == 3) Sea.Phonk.MissileWarhead = 1;
    if (IsEntity(pchar)) pchar.SeaPhonk.Active = active;
    if (!active)
    {
        Sea.Phonk.Submarine = 0;
        if (IsEntity(pchar)) pchar.SeaPhonk.Submarine = 0;
    }
    SeaPhonk_RestoreAppearance(pchar);
}

bool SeaPhonk_IsSubmarine()
{
    if (!SeaPhonk_IsActive()) return false;
    return CheckAttribute(&Sea, "Phonk.Submarine") && sti(Sea.Phonk.Submarine) != 0;
}

bool SeaPhonk_ToggleSubmarine()
{
    if (!bSeaActive || !IsEntity(&Sea) || IsEntity(&worldMap) || bAbordageStarted) return false;
    if (!SeaPhonk_IsActive() && !SeaPhonk_Toggle()) return false;
    bool next = !SeaPhonk_IsSubmarine();
    Sea.Phonk.Submarine = next;
    if (IsEntity(pchar)) pchar.SeaPhonk.Submarine = next;
    if (next) Log_SetStringToLog("Режим подлодки: ВКЛ (мышь/W — курс, Q — глубже, E — выше, Shift — взлёт, Ctrl — всплыть)");
    else Log_SetStringToLog("Режим подлодки: ВЫКЛ (всплытие)");
    return true;
}

bool SeaPhonk_IsMusicMuted()
{
    return !CheckAttribute(pchar, "PhonkMusicMuted") || sti(pchar.PhonkMusicMuted) != 0;
}

bool SeaPhonk_Music(string requested)
{
    if (!SeaPhonk_IsActive())
    {
        if (SeaPhonk_IsPausedAboard())
        {
            // Cabin music plays; the mode resumes with its track on return.
            SeaPhonk_StopMusic(200);
            Sea.Phonk.PausedAboard = true;
            return false;
        }
        // Retire our loop before ordinary scene/death music replaces musicID.
        if (musicName == SEA_PHONK_TRACK) SeaPhonk_Reset(false);
        return false;
    }
    if (SeaPhonk_IsMusicMuted()) return false;
    if (requested != SEA_PHONK_TRACK && requested != "") Sea.Phonk.ReturnMusic = requested;
    if (musicName == SEA_PHONK_TRACK && musicID >= 0 &&
        SendMessage(Sound, "ll", MSG_SOUND_IS_PLAYING, musicID)) return true;
    KZ|MusicEventsOff();
    InitSound();
    if (oldMusicID >= 0) StopSound(oldMusicID, 0);
    if (musicID >= 0) StopSound(musicID, 200);
    oldMusicID = -1;
    oldMusicName = musicName;
    musicName = SEA_PHONK_TRACK;
    musicID = SendMessage(Sound, "lslllllllf", MSG_SOUND_PLAY, SEA_PHONK_TRACK,
        SOUND_MP3_STEREO, VOLUME_MUSIC, false, true, false, 0, 200, 1.0);
    return true;
}

bool SeaPhonk_StopMusic(int fade)
{
    if (musicName != SEA_PHONK_TRACK) return false;
    if (musicID >= 0) StopSound(musicID, fade);
    musicID = -1;
    musicName = "";
    return true;
}

void SeaPhonk_ResumeOrdinaryMusic(string previous)
{
    if (!bSeaActive || !IsEntity(&Sea)) return;
    if (previous == "" || previous == SEA_PHONK_TRACK)
    {
        previous = "music_sea_day";
        if (Whr_IsNight()) previous = "music_sea_night";
    }
    SetMusic(previous);
}

void SeaPhonk_Reset(bool restoreMusic)
{
    SeaPhonkTest_Stop();
    string previous = "";
    if (CheckAttribute(&Sea, "Phonk.ReturnMusic")) previous = Sea.Phonk.ReturnMusic;
    bool keepMode = !restoreMusic && CheckAttribute(pchar, "SeaPhonk.Active") && sti(pchar.SeaPhonk.Active) != 0;
    // SeaPhonk_SetActive(false) zeroes pchar.SeaPhonk.Submarine, which
    // DeleteSeaEnvironment had just snapshotted: the dive was lost on every
    // cold sea transition (ashore and back). Keep it together with the mode.
    bool keepSubmarine = keepMode && CheckAttribute(pchar, "SeaPhonk.Submarine") && sti(pchar.SeaPhonk.Submarine) != 0;
    if (SeaPhonk_HasUnlimitedAmmo(pchar)) SeaPhonk_SetActive(false);
    if (keepMode) pchar.SeaPhonk.Active = true;
    if (keepSubmarine) pchar.SeaPhonk.Submarine = true;
    DeleteAttribute(&Sea, "Phonk");
    if (IsEntity(pchar) && CheckAttribute(pchar, "Ship.ReactiveFlight")) DeleteAttribute(pchar, "Ship.ReactiveFlight");
    DelEventHandler("frame", "SeaPhonk_Frame");
    DelEventHandler("SeaPhonk_LogSubmarine", "SeaPhonk_OnLogSubmarine");
    if (restoreMusic && IsEntity(pchar))
    {
        pchar.SeaPhonk.Active = false;
        pchar.SeaPhonk.Submarine = false;
    }
    if (!SeaPhonk_StopMusic(200)) return;
    if (restoreMusic) SeaPhonk_ResumeOrdinaryMusic(previous);
}

void SeaPhonk_ToggleMusic()
{
    // Character attributes survive sea teardown and use the existing SAVE codec.
    pchar.PhonkMusicMuted = !SeaPhonk_IsMusicMuted();
    if (!SeaPhonk_IsActive()) return;
    if (SeaPhonk_IsMusicMuted())
    {
        string previous = "";
        if (CheckAttribute(&Sea, "Phonk.ReturnMusic")) previous = Sea.Phonk.ReturnMusic;
        if (SeaPhonk_StopMusic(0)) SeaPhonk_ResumeOrdinaryMusic(previous);
    }
    else SeaPhonk_Music(musicName);
}

bool SeaPhonk_Toggle()
{
    if (IsEntity(&worldMap) || bAbordageStarted) return false;
    bool active = CheckAttribute(pchar, "SeaPhonk.Active") && sti(pchar.SeaPhonk.Active) != 0;
    SeaPhonk_RestoreAppearance(pchar);
    // The diving quest uses the suit model as its exit sentinel.
    if (pchar.model == "protocusto")
    {
        pchar.SeaPhonk.Active = !active;
        if (active) pchar.SeaPhonk.Submarine = false;
        return true;
    }
    if (active)
    {
        if (bSeaActive && IsEntity(&Sea)) SeaPhonk_Reset(true);
        pchar.SeaPhonk.Active = false;
        pchar.SeaPhonk.Submarine = false; // off ashore: the next voyage starts surfaced
        return true;
    }
    if (bSeaActive && CheckAttribute(pchar, "Ship.HP") && stf(pchar.Ship.HP) <= 0.0) return false;
    pchar.SeaPhonk.Active = true;
    if (!bSeaActive || !IsEntity(&Sea)) return true;
    // Register on entry as well: controls restored from an older save lack 6/7.
    SeaPhonk_InitControls();
    SeaPhonk_SetActive(true);
    Sea.Phonk.Weapon = 7;
    Sea.Phonk.ReturnMusic = musicName;
    SetEventHandler("frame", "SeaPhonk_Frame", 0);
    SetEventHandler("SeaPhonk_LogSubmarine", "SeaPhonk_OnLogSubmarine", 0);
    SeaPhonk_Music(SEA_PHONK_TRACK);
    return true;
}

void SeaPhonk_OnLogSubmarine()
{
    int on = GetEventData();
    if (on != 0) Log_SetStringToLog("Режим подлодки: ВКЛ (мышь/W — курс, Q — глубже, E — выше, Shift — взлёт, Ctrl — всплыть)");
    else Log_SetStringToLog("Режим подлодки: ВЫКЛ (всплытие)");
}

void SeaPhonk_StartPerfCapture()
{
    Sea.Phonk.PerfCapture = 5.0;
    Sea.Phonk.PerfCaptureDone = 0;
    SetEventHandler("frame", "SeaPhonk_PerfCaptureFrame", 0);
    Log_SetStringToLog("Запись профиля 5с (CPU + GPU)...");
}

void SeaPhonk_StartPerfStress()
{
    if (!SeaPhonk_IsActive()) SeaPhonk_Toggle();
    SeaAutopilot_SetMode(2);
    Sea.Phonk.PerfStress = 5.2;
    Sea.Phonk.PerfCapture = 5.0;
    Sea.Phonk.PerfCaptureDone = 0;
    SetEventHandler("frame", "SeaPhonk_PerfCaptureFrame", 0);
    Log_SetStringToLog("Стресс-стенд 5с: бой + волны + взрывы + профиль...");
}

void SeaPhonk_PerfCaptureFrame()
{
    if (CheckAttribute(&Sea, "Phonk.PerfCaptureDone") && sti(Sea.Phonk.PerfCaptureDone) != 0)
    {
        Sea.Phonk.PerfCaptureDone = 0;
        Sea.Phonk.PerfStress = 0.0;
        DelEventHandler("frame", "SeaPhonk_PerfCaptureFrame");
        Log_SetStringToLog("Профиль 5с снят -> Logs/perf-capture-latest.md");
    }
}

void SeaPhonk_SnapshotToCharacter()
{
    if (IsEntity(&SeaCameras) && CheckAttribute(&SeaCameras, "DartViewEnabled"))
        pchar.SeaCameras.DartViewEnabled = sti(SeaCameras.DartViewEnabled);
    if (!CheckAttribute(&Sea, "Phonk.Active") || sti(Sea.Phonk.Active) == 0) return;
    pchar.SeaPhonk.Active = 1;
    if (CheckAttribute(&Sea, "Phonk.Weapon")) pchar.SeaPhonk.Weapon = sti(Sea.Phonk.Weapon);
    if (CheckAttribute(&Sea, "Phonk.Submarine")) pchar.SeaPhonk.Submarine = sti(Sea.Phonk.Submarine);
    if (CheckAttribute(&Sea, "Phonk.Rangefinder")) pchar.SeaPhonk.Rangefinder = sti(Sea.Phonk.Rangefinder);
    if (CheckAttribute(&Sea, "Phonk.NuclearPower")) pchar.SeaPhonk.NuclearPower = stf(Sea.Phonk.NuclearPower);
    if (CheckAttribute(&Sea, "Phonk.NuclearInterval")) pchar.SeaPhonk.NuclearInterval = stf(Sea.Phonk.NuclearInterval);
    if (CheckAttribute(&Sea, "Phonk.NuclearMode")) pchar.SeaPhonk.NuclearMode = sti(Sea.Phonk.NuclearMode);
    if (CheckAttribute(&Sea, "Phonk.MissileType")) pchar.SeaPhonk.MissileType = sti(Sea.Phonk.MissileType);
    if (CheckAttribute(&Sea, "Phonk.MissileHoming")) pchar.SeaPhonk.MissileHoming = sti(Sea.Phonk.MissileHoming);
    if (CheckAttribute(&Sea, "Phonk.MissileWarhead")) pchar.SeaPhonk.MissileWarhead = sti(Sea.Phonk.MissileWarhead);
    if (CheckAttribute(&Sea, "Phonk.WarheadBalance")) pchar.SeaPhonk.WarheadBalance = stf(Sea.Phonk.WarheadBalance);
    if (CheckAttribute(&Sea, "Phonk.MissileRange")) pchar.SeaPhonk.MissileRange = sti(Sea.Phonk.MissileRange);
    if (CheckAttribute(&Sea, "Phonk.MissileViewEnabled")) pchar.SeaPhonk.MissileViewEnabled = sti(Sea.Phonk.MissileViewEnabled);
    if (CheckAttribute(&Sea, "Phonk.ClusterCount")) pchar.SeaPhonk.ClusterCount = sti(Sea.Phonk.ClusterCount);
    if (CheckAttribute(&Sea, "Phonk.NuclearWarheads")) pchar.SeaPhonk.NuclearWarheads = sti(Sea.Phonk.NuclearWarheads);
    if (CheckAttribute(&Sea, "Phonk.NuclearPowerLimit")) pchar.SeaPhonk.NuclearPowerLimit = sti(Sea.Phonk.NuclearPowerLimit);
    if (CheckAttribute(&Sea, "Phonk.AirDefenseEnabled")) pchar.SeaPhonk.AirDefenseEnabled = sti(Sea.Phonk.AirDefenseEnabled);
    if (CheckAttribute(&Sea, "Phonk.AirDefenseType")) pchar.SeaPhonk.AirDefenseType = SeaPhonk_PlayerDefenseType(sti(Sea.Phonk.AirDefenseType));
    if (CheckAttribute(&Sea, "Phonk.AirDefenseEconomy")) pchar.SeaPhonk.AirDefenseEconomy = sti(Sea.Phonk.AirDefenseEconomy);
    if (CheckAttribute(&Sea, "Phonk.AirDefenseRange")) pchar.SeaPhonk.AirDefenseRange = sti(Sea.Phonk.AirDefenseRange);
    if (CheckAttribute(&Sea, "Phonk.AirDefenseInterval")) pchar.SeaPhonk.AirDefenseInterval = stf(Sea.Phonk.AirDefenseInterval);
    if (CheckAttribute(&Sea, "Phonk.AirDefenseMax")) pchar.SeaPhonk.AirDefenseMax = sti(Sea.Phonk.AirDefenseMax);
    if (CheckAttribute(&Sea, "Phonk.AirDefensePerTarget")) pchar.SeaPhonk.AirDefensePerTarget = SeaPhonk_DefensePerTarget(sti(Sea.Phonk.AirDefensePerTarget));
    if (CheckAttribute(&Sea, "Phonk.EnemyCannonsEnabled")) pchar.SeaPhonk.Enemy.CannonsEnabled = sti(Sea.Phonk.EnemyCannonsEnabled) != 0;
    if (CheckAttribute(&Sea, "Phonk.EnemyCannonRange")) pchar.SeaPhonk.Enemy.CannonRange = sti(Sea.Phonk.EnemyCannonRange);
}

void SeaPhonk_SuspendForMap()
{
    SeaPhonk_SnapshotToCharacter();
    DelEventHandler("frame", "SeaPhonk_Frame");
    DelEventHandler("SeaPhonk_LogSubmarine", "SeaPhonk_OnLogSubmarine");
    SeaPhonk_StopMusic(200);
}

void SeaPhonk_RestoreFromCharacter()
{
    if (IsEntity(&SeaCameras) && CheckAttribute(pchar, "SeaCameras.DartViewEnabled"))
        SeaCameras.DartViewEnabled = sti(pchar.SeaCameras.DartViewEnabled);
    if (!CheckAttribute(pchar, "SeaPhonk.Active") || sti(pchar.SeaPhonk.Active) == 0)
    {
        SeaPhonk_Reset(false);
        return;
    }
    SeaPhonk_InitControls();
    SeaPhonk_SetActive(true);
    Sea.Phonk.Weapon = 7;
    if (CheckAttribute(pchar, "SeaPhonk.Weapon")) Sea.Phonk.Weapon = sti(pchar.SeaPhonk.Weapon);
    if (CheckAttribute(pchar, "SeaPhonk.Submarine")) Sea.Phonk.Submarine = sti(pchar.SeaPhonk.Submarine);
    if (CheckAttribute(pchar, "SeaPhonk.Rangefinder")) Sea.Phonk.Rangefinder = sti(pchar.SeaPhonk.Rangefinder);
    if (CheckAttribute(pchar, "SeaPhonk.NuclearPower")) Sea.Phonk.NuclearPower = stf(pchar.SeaPhonk.NuclearPower);
    if (CheckAttribute(pchar, "SeaPhonk.NuclearInterval")) Sea.Phonk.NuclearInterval = stf(pchar.SeaPhonk.NuclearInterval);
    if (CheckAttribute(pchar, "SeaPhonk.NuclearMode")) Sea.Phonk.NuclearMode = sti(pchar.SeaPhonk.NuclearMode);
    if (CheckAttribute(pchar, "SeaPhonk.MissileType")) Sea.Phonk.MissileType = sti(pchar.SeaPhonk.MissileType);
    if (CheckAttribute(pchar, "SeaPhonk.MissileHoming")) Sea.Phonk.MissileHoming = sti(pchar.SeaPhonk.MissileHoming);
    if (CheckAttribute(pchar, "SeaPhonk.MissileWarhead")) Sea.Phonk.MissileWarhead = sti(pchar.SeaPhonk.MissileWarhead);
    if (CheckAttribute(pchar, "SeaPhonk.WarheadBalance")) Sea.Phonk.WarheadBalance = stf(pchar.SeaPhonk.WarheadBalance);
    if (CheckAttribute(pchar, "SeaPhonk.MissileRange")) Sea.Phonk.MissileRange = sti(pchar.SeaPhonk.MissileRange);
    if (CheckAttribute(pchar, "SeaPhonk.MissileViewEnabled")) Sea.Phonk.MissileViewEnabled = sti(pchar.SeaPhonk.MissileViewEnabled);
    if (CheckAttribute(pchar, "SeaPhonk.ClusterCount")) Sea.Phonk.ClusterCount = sti(pchar.SeaPhonk.ClusterCount);
    if (CheckAttribute(pchar, "SeaPhonk.NuclearWarheads")) Sea.Phonk.NuclearWarheads = sti(pchar.SeaPhonk.NuclearWarheads);
    if (CheckAttribute(pchar, "SeaPhonk.NuclearPowerLimit")) Sea.Phonk.NuclearPowerLimit = sti(pchar.SeaPhonk.NuclearPowerLimit);
    if (CheckAttribute(pchar, "SeaPhonk.AirDefenseEnabled")) Sea.Phonk.AirDefenseEnabled = sti(pchar.SeaPhonk.AirDefenseEnabled);
    if (CheckAttribute(pchar, "SeaPhonk.AirDefenseType")) Sea.Phonk.AirDefenseType = SeaPhonk_PlayerDefenseType(sti(pchar.SeaPhonk.AirDefenseType));
    if (CheckAttribute(pchar, "SeaPhonk.AirDefenseEconomy")) Sea.Phonk.AirDefenseEconomy = sti(pchar.SeaPhonk.AirDefenseEconomy);
    if (CheckAttribute(pchar, "SeaPhonk.AirDefenseRange")) Sea.Phonk.AirDefenseRange = sti(pchar.SeaPhonk.AirDefenseRange);
    if (CheckAttribute(pchar, "SeaPhonk.AirDefenseInterval")) Sea.Phonk.AirDefenseInterval = stf(pchar.SeaPhonk.AirDefenseInterval);
    if (CheckAttribute(pchar, "SeaPhonk.AirDefenseMax")) Sea.Phonk.AirDefenseMax = sti(pchar.SeaPhonk.AirDefenseMax);
    if (CheckAttribute(pchar, "SeaPhonk.AirDefensePerTarget")) Sea.Phonk.AirDefensePerTarget = SeaPhonk_DefensePerTarget(sti(pchar.SeaPhonk.AirDefensePerTarget));
    if (CheckAttribute(pchar, "SeaPhonk.Enemy.CannonsEnabled")) Sea.Phonk.EnemyCannonsEnabled = sti(pchar.SeaPhonk.Enemy.CannonsEnabled) != 0;
    if (CheckAttribute(pchar, "SeaPhonk.Enemy.CannonRange")) Sea.Phonk.EnemyCannonRange = sti(pchar.SeaPhonk.Enemy.CannonRange);
    if (musicName != "" && musicName != SEA_PHONK_TRACK) Sea.Phonk.ReturnMusic = musicName;
    DelEventHandler("frame", "SeaPhonk_Frame");
    DelEventHandler("SeaPhonk_LogSubmarine", "SeaPhonk_OnLogSubmarine");
    SetEventHandler("frame", "SeaPhonk_Frame", 0);
    SetEventHandler("SeaPhonk_LogSubmarine", "SeaPhonk_OnLogSubmarine", 0);
    SeaPhonk_Music(SEA_PHONK_TRACK);
}

void SeaPhonk_Frame()
{
    if (bSeaResidentSuspended) return;
    if (SeaPhonk_IsPausedAboard() && !LAi_IsDead(pchar))
    {
        Sea.Phonk.PausedAboard = true;
        return;
    }
    if (!SeaPhonk_IsActive() || LAi_IsDead(pchar))
    {
        SeaPhonk_Reset(false);
        return;
    }
    if (CheckAttribute(&Sea, "Phonk.PausedAboard"))
    {
        DeleteAttribute(&Sea, "Phonk.PausedAboard");
        SeaPhonk_Music(SEA_PHONK_TRACK);
    }
    if (bSeaReloadStarted || !CheckAttribute(pchar, "Ship.HP")) return;
    // The core supplies scaled game seconds: paused menus advance neither hull
    // repair nor the contact episode. Ignore excess stall time, not real frames.
    float seconds = fHighPrecisionDeltaTime;
    if (seconds <= 0.0) return;
    if (seconds > 0.25) seconds = 0.25;
    float hp = stf(pchar.Ship.HP);
    float maximum = GetCharacterShipHP(pchar);
    if (hp <= 0.0 || maximum <= 0.0) return;
    hp = hp + maximum * 0.02 * seconds;
    if (hp > maximum) hp = maximum;
    pchar.Ship.HP = hp;
}

float SeaPhonk_CollisionDamage(ref character, float damage)
{
    if (SeaPhonk_ProtectsShip(character)) return 0.0;
    return damage;
}

bool SeaPhonk_ValidShip(aref target)
{
    if (!CheckAttribute(target, "index") || !CheckAttribute(target, "Ship.HP") ||
        !CheckAttribute(target, "Ship.Type")) return false;
    int index = sti(target.index);
    int type = sti(target.Ship.Type);
    return index >= 0 && index < TOTAL_CHARACTERS && type >= 0 && type < REAL_SHIPS_QUANTITY;
}

bool SeaPhonk_LiveShip(aref target)
{
    if (!SeaPhonk_ValidShip(target)) return false;
    return stf(target.Ship.HP) > 0.0 && !LAi_IsDead(target);
}

int SeaPhonk_HullCut()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    int fatal = GetEventData();
    int applyPartialDamage = GetEventData();
    return SeaPhonk_ApplyHullCut(target, owner, fraction, fatal, applyPartialDamage, false, 0, false);
}

int SeaPhonk_NuclearHullCut()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    int fatal = GetEventData();
    int applyPartialDamage = GetEventData();
    int launchEpoch = GetEventData();
    return SeaPhonk_ApplyHullCut(target, owner, fraction, fatal, applyPartialDamage, true, launchEpoch, false);
}

int SeaPhonk_InterceptNuclearHullCut()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    int fatal = GetEventData();
    int applyPartialDamage = GetEventData();
    int launchEpoch = GetEventData();
    return SeaPhonk_ApplyHullCut(target, owner, fraction, fatal, applyPartialDamage, true, launchEpoch, true);
}

int SeaPhonk_ApplyHullCut(ref target, int owner, float fraction, int fatal, int applyPartialDamage, bool nuclear, int launchEpoch, bool allowOwner)
{
    if (!bSeaActive || !IsEntity(&Sea) || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0) return 0;
    // Invalid, removed and already-dead ships settle a native reconciliation.
    if (owner < -1 || owner >= TOTAL_CHARACTERS || !SeaPhonk_LiveShip(target)) return 1;
    // An existing fatal cut reconciles only after protection is disabled.
    if (SeaPhonk_ProtectsShip(target)) return 0;
    int damageOwner = owner;
    if (sti(target.index) == owner) damageOwner = -1;
    bool betrayal = false;
    if (owner >= 0 && sti(target.index) != owner && !LAi_IsImmortal(target))
    {
        if (nuclear) betrayal = Ship_SurrenderHit(target, owner, launchEpoch);
        SeaPhonk_RecordMissileAttack(target, owner);
    }
    if (fatal > 0)
    {
        int cause = KILL_BY_TOUCH;
        if (owner == -1) cause = KILL_BY_ISLAND;
        if (applyPartialDamage > 0) cause = KILL_BY_BALL;
        if (nuclear && applyPartialDamage > 0) Ship_ApplyProjectileStructuralHullFailure(target, damageOwner, betrayal);
        else Ship_ApplyStructuralHullFailure(target, cause, owner);
        return 1;
    }
    // TOUCH already paid mechanical damage; restored cuts never replay it.
    if (applyPartialDamage <= 0 || (sti(target.index) == owner && !allowOwner)) return 1;
    float multiplier = Ship_HullDamageMultiplier(target, owner);
    if (multiplier <= 0.0) return 1;
    float maxHP = GetCharacterShipHP(target);
    float damage = maxHP * Clampf(fraction);
    float limit = stf(target.Ship.HP) * 0.5 / multiplier;
    float minFinish = maxHP * 0.06 / multiplier;
    if (limit < minFinish) limit = minFinish;
    if (damage > limit) damage = limit;
    if (!nuclear)
    {
        Ship_ApplyCrewHitpoints(target, Ship_AmmoCrewLoss(target, 16.0 * Clampf(fraction)));
    }
    if (nuclear) Ship_ApplyProjectileHullHitpoints(target, damage, damageOwner, betrayal);
    else Ship_ApplyHullHitpoints(target, damage, KILL_BY_BALL, owner);
    return 1;
}

float SeaPhonk_NuclearPower()
{
    return SeaTsunami_SampleSeverity();
}

void SeaPhonk_ClusterFlame()
{
    float x = GetEventData();
    float y = GetEventData();
    float z = GetEventData();
    int surface = GetEventData();
    // This existing visual event identifies a confirmed water contact. Use
    // the ordinary surface cue if the native cloud could not be presented.
    if (surface == 2)
    {
        Ball_CreateNavalEffect("splash_big", x, y, z, 0.0, 0.0, 0.0, 5, 2);
        return;
    }
    Ball_CreateNavalEffect("blast_inv", x, y, z, 0.0, 0.0, 0.0, 0, 10);
    // Ship fire is attached to the hull by the native fire system. A static
    // world-space emitter would hang in the air as the ship moves away.
    if (surface == 1)
    {
        Ball_CreateNavalEffect("large_smoke", x, y, z, 0.0, 0.0, 0.0, 0, 10);
    }
}

void SeaPhonk_MissilePuff()
{
    float x = GetEventData();
    float y = GetEventData();
    float z = GetEventData();
    // The native launch burst already supplies short-lived smoke. The ship
    // fire emitter has a ten-second particle lifetime and leaves a second,
    // stationary plume at the launch position.
}

void SeaPhonk_RecordMissileAttack(ref target, int owner)
{
    // Match cannon/ram hits: notify the encounter and mark the victim & group hostile
    // before damage can sink the ship (covers clusters, rockets, hull cuts, floods, coastal patrols).
    if (owner != GetMainCharacterIndex() || IsCompanion(target)) return;
    int targetRelation = GetRelation(sti(target.index), owner);
    ref commander = CrimeSea_GetGroupCommander(target);
    int commanderRelation = GetRelation(sti(commander.index), owner);
    if (!CheckAttribute(target, "Coastal_Captain") &&
        GetNationRelation2MainCharacter(sti(target.nation)) != RELATION_ENEMY)
    {
        if (WdmMilitaryParticipationHit(target, Crime_HasPlayerIntent(target))) return;
        bool tracked = CrimeSea_IsTrackedAmbient(commander, target);
        CrimeSea_PreparePlayerBallHit(target);
        if (tracked && targetRelation == RELATION_NEUTRAL &&
            GetRelation(sti(target.index), owner) == RELATION_NEUTRAL && !DebugAI_ProtectRelations())
        {
            CrimeSea_AmbientAttack(commander, target);
        }
    }
    if (!DebugAI_ProtectRelations() && (!CheckAttribute(target, "id") || target.id != "MQPirate"))
    {
        if (GetRelation(sti(target.index), owner) != RELATION_ENEMY)
            SetCharacterRelationBoth(sti(target.index), owner, RELATION_ENEMY);
        if (GetRelation(sti(commander.index), owner) != RELATION_ENEMY)
            SetCharacterRelationBoth(sti(commander.index), owner, RELATION_ENEMY);
        if (CheckAttribute(target, "SeaAI.Group.Name"))
            Group_SetEnemyToCharacter(target.SeaAI.Group.Name, owner);
    }
    // Script relations and the native sea-AI matrix are separate owners.
    if (GetRelation(sti(target.index), owner) != targetRelation ||
        GetRelation(sti(commander.index), owner) != commanderRelation) UpdateRelations();
}

void SeaPhonk_MissileAttack()
{
    aref target = GetEventData();
    int owner = GetEventData();
    int launchEpoch = GetEventData();
    if (!bSeaActive || !IsEntity(&Sea) || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0) return;
    if (owner < 0 || owner >= TOTAL_CHARACTERS || !SeaPhonk_LiveShip(target)) return;
    if (sti(target.index) == owner || SeaPhonk_ProtectsShip(target) || LAi_IsImmortal(target)) return;
    Ship_SurrenderHit(target, owner, launchEpoch);
    SeaPhonk_RecordMissileAttack(target, owner);
}

void SeaPhonk_ConventionalDamage()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float power = GetEventData();
    float bombMultiplier = GetEventData();
    int warhead = GetEventData();
    int launchEpoch = GetEventData();
    SeaPhonk_ApplyConventionalDamage(target, owner, power, bombMultiplier, warhead, launchEpoch, false);
}

void SeaPhonk_InterceptConventionalDamage()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float power = GetEventData();
    float bombMultiplier = GetEventData();
    int warhead = GetEventData();
    int launchEpoch = GetEventData();
    SeaPhonk_ApplyConventionalDamage(target, owner, power, bombMultiplier, warhead, launchEpoch, true);
}

void SeaPhonk_ApplyConventionalDamage(ref target, int owner, float power, float bombMultiplier, int warhead, int launchEpoch, bool allowOwner)
{
    if (!bSeaActive || !IsEntity(&Sea) || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0) return;
    if (owner < 0 || owner >= TOTAL_CHARACTERS || !SeaPhonk_LiveShip(target)) return;
    if ((sti(target.index) == owner && !allowOwner) || SeaPhonk_ProtectsShip(target) || LAi_IsImmortal(target)) return;
    if (power <= 0.0 || bombMultiplier <= 0.0) return;
    if (Ship_HullDamageMultiplier(target, owner) <= 0.0) return;
    bool surrenderBetrayal = false;
    if (sti(target.index) != owner) surrenderBetrayal = Ship_SurrenderHit(target, owner, launchEpoch);
    int damageOwner = owner;
    if (sti(target.index) == owner) damageOwner = -1;
    target.Ship.LastBallCharacter = damageOwner;
    if (sti(target.index) != owner) SeaPhonk_RecordMissileAttack(target, owner);
    // HE and legacy fragmentation both use the fragmentation crew effect.
    // Crew and rigging scale with blast falloff and configured warhead power.
    float crewPercent = 6.0;
    if (warhead == 1 || warhead == 3) crewPercent = 15.0;
    if (warhead == 4) crewPercent = 5.0;
    if (warhead == PHONK_WARHEAD_THERMOBARIC) crewPercent = 24.0;
    if (warhead == PHONK_WARHEAD_TANDEM) crewPercent = 18.0;
    if (warhead == PHONK_WARHEAD_KINETIC) crewPercent = 4.0;
    float effectPower = Clampf(power) * bombMultiplier / 48.0;
    Ship_ApplyCrewHitpoints(target, Ship_AmmoCrewLoss(target, crewPercent * effectPower));
    float sailDamage = Ship_SailHitDamageToSP(target, stf(Goods[GOOD_BOMBS].DamageRig) * bombMultiplier * Clampf(power));
    if (warhead == 1 || warhead == 3) sailDamage *= 1.35;
    if (warhead == 4) sailDamage *= 1.45;
    if (warhead == PHONK_WARHEAD_THERMOBARIC) sailDamage *= 1.15;
    if (warhead == PHONK_WARHEAD_TANDEM) sailDamage *= 0.35;
    if (warhead == PHONK_WARHEAD_KINETIC) sailDamage *= 0.20;
    if (sailDamage > 0.0) MakeSailDmg(sti(target.index), sailDamage);
    // GOOD_BOMBS owns the reference HP; ordinary hull perks and kill attribution
    // remain in Ship_ApplyHullHitpoints instead of being reproduced here.
    float hullDamage = stf(Goods[GOOD_BOMBS].DamageHull) * bombMultiplier * Clampf(power);
    if (warhead == 4) hullDamage *= 0.85;
    if (warhead == PHONK_WARHEAD_THERMOBARIC) hullDamage *= 1.05;
    if (warhead == PHONK_WARHEAD_TANDEM) hullDamage *= 1.30;
    if (warhead == PHONK_WARHEAD_KINETIC) hullDamage *= 1.55;
    Ship_ApplyProjectileHullHitpoints(target, hullDamage, damageOwner, surrenderBetrayal);
}

void SeaPhonk_FragmentHit()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float damage = GetEventData();
    if (!bSeaActive || !IsEntity(&Sea) || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0) return;
    if (owner < 0 || owner >= TOTAL_CHARACTERS || !SeaPhonk_LiveShip(target)) return;
    if (sti(target.index) == owner || SeaPhonk_ProtectsShip(target) || LAi_IsImmortal(target) || damage <= 0.0) return;
    if (Ship_HullDamageMultiplier(target, owner) <= 0.0) return;
    target.Ship.LastBallCharacter = owner;
    SeaPhonk_RecordMissileAttack(target, owner);
    Ship_ApplyHullHitpoints(target, damage, KILL_BY_BALL, owner);
}

int SeaPhonk_NuclearWave()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    return SeaPhonk_ApplyNuclearWave(target, owner, fraction, false, 0, false);
}

int SeaPhonk_InterceptNuclearWave()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    return SeaPhonk_ApplyNuclearWave(target, owner, fraction, false, 0, true);
}

int SeaPhonk_NuclearPressure()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    int launchEpoch = GetEventData();
    return SeaPhonk_ApplyNuclearWave(target, owner, fraction, true, launchEpoch, false);
}

int SeaPhonk_InterceptNuclearPressure()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    int launchEpoch = GetEventData();
    return SeaPhonk_ApplyNuclearWave(target, owner, fraction, true, launchEpoch, true);
}

int SeaPhonk_ApplyNuclearWave(ref target, int owner, float fraction, bool hasEpoch, int launchEpoch, bool allowOwner)
{
    if (!bSeaActive || !IsEntity(&Sea) || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0) return 0;
    if (owner < 0 || owner >= TOTAL_CHARACTERS || !SeaPhonk_ValidShip(target)) return 0;
    if ((sti(target.index) == owner && !allowOwner) || SeaPhonk_ProtectsShip(target) || LAi_IsImmortal(target)) return 0;
    // A wreck can still receive physical pressure and heat; it has no HP or
    // death/reward settlement left to debit.
    if (!SeaPhonk_LiveShip(target)) return 1;
    if (Ship_HullDamageMultiplier(target, owner) <= 0.0) return 0;
    // The inner blast already paid its HP. The travelling shell only pays
    // outer hull damage; native thermal fire retains the sole burning DOT.
    if (fraction > 0.0)
    {
        bool betrayal = false;
        if (hasEpoch && sti(target.index) != owner) betrayal = Ship_SurrenderHit(target, owner, launchEpoch);
        if (sti(target.index) != owner) SeaPhonk_RecordMissileAttack(target, owner);
        int damageOwner = owner;
        if (sti(target.index) == owner) damageOwner = -1;
        Ship_ApplyProjectileHullHitpoints(target, GetCharacterShipHP(target) * Clampf(fraction), damageOwner, betrayal);
    }
    // Damage can remove the entity/attributes; native reacquires its ID before
    // applying movement or ignition, so do not read this aref after the callback.
    return 1;
}

void SeaPhonk_Flood()
{
    aref target = GetEventData();
    int owner = GetEventData();
    float fraction = GetEventData();
    // Native seams own cumulative ingress and its save/load projection. The sea
    // handler survives mode exit; no new water enters during a paused frame.
    if (!bSeaActive || !IsEntity(&Sea) || bSeaReloadStarted || fHighPrecisionDeltaTime <= 0.0) return;
    if (owner < -1 || owner >= TOTAL_CHARACTERS || !SeaPhonk_LiveShip(target)) return;
    if (SeaPhonk_ProtectsShip(target)) return;
    if (owner >= 0 && sti(target.index) != owner && !LAi_IsImmortal(target))
        SeaPhonk_RecordMissileAttack(target, owner);
    float maximum = GetCharacterShipHP(target);
    if (maximum <= 0.0) return;
    fraction = Clampf(fraction);
    float damage = stf(target.Ship.HP) - maximum * (1.0 - fraction);
    float multiplier = Ship_HullDamageMultiplier(target, owner);
    if (fraction >= 1.0) damage = stf(target.Ship.HP) * 10.0 * multiplier;
    // Combat perks cannot leave hull above the physical flooding ceiling.
    Ship_ApplyHullHitpoints(target, damage / multiplier, KILL_BY_BALL, owner);
}
