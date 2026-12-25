// Трекер заданий: выбранное в журнале задание показывает, куда идти.
//
// Место каждого этапа записано в RESOURCE\INI\texts\russian\QuestTargets.txt:
//   КВЕСТ.ЗАПИСЬ {вариант|вариант|...}   первый подходящий вариант побеждает, {-} идти некуда
//   КВЕСТ {название}
// Что там делать, записано в QuestHints.txt: КВЕСТ.ЗАПИСЬ {<условие> текст|текст}, условия те же,
// @<поле> и [атрибут] подставляют в текст данные записи и героя, {-} задание закончено
// Варианты: npc: loc: city:ГОРОД/МЕСТО island: ship:, перед ними условие "атрибут=значение?"
// (без "=" атрибут просто есть, с "!" впереди его нет). В [] подставляются атрибуты героя,
// [~ПЕРСОНАЖ.атрибут], [@поле записи] и [#] начало имени записи журнала.

object objQuestMarker;
object QT; // куда вести: kind, location, npc, island, x, z, place
object QT_NameCache;
int QT_Generation = 0;
string QT_Scene = "";
string QT_RouteKey = "";
string QT_Notice = "";      // только что полученное задание, о котором сообщаем поверх отслеживаемого
int QT_NoticeTicks = 0;
int QT_RouteDoor = -1;
int QT_RouteQueue[MAX_LOCATIONS];
int QT_RouteFirst[MAX_LOCATIONS];
int QT_ExitQueue[MAX_LOCATIONS];
bool QT_ExitSeen[MAX_LOCATIONS];

// --------------------------------------------------------------------------- выбор задания
string QT_Tracked()
{
	if (!CheckAttribute(pchar, "QuestTrack.id")) return "";
	string id = pchar.QuestTrack.id;
	if (id == "" || !CheckAttribute(pchar, "QuestInfo." + id)) return "";
	if (CheckAttribute(pchar, "QuestInfo." + id + ".Complete") && sti(pchar.QuestInfo.(id).Complete)) return "";
	return id;
}

void QT_Track(string id)
{
	DeleteAttribute(pchar, "QuestTrack");
	pchar.QuestTrack.id = id;
	QT_RouteKey = "";
	QT_Refresh();
}

// Игрок сам снял отметку: новые задания больше не включаем за него, пока не выберет снова
void QT_Untrack()
{
	DeleteAttribute(pchar, "QuestTrack");
	pchar.QuestTrack.off = true;
	QT_Refresh();
}

bool QT_CanTrack(string id)
{
	if (!CheckAttribute(pchar, "QuestInfo." + id)) return false;
	if (CheckAttribute(pchar, "QuestInfo." + id + ".InfoType")) return false;
	return !sti(pchar.QuestInfo.(id).Complete);
}

// Новая запись в журнале: ведём по ней, если герой ещё ничего не отслеживает
void QT_OnRecord(string id)
{
	string cur = QT_Tracked();
	if (cur == id)
	{
		QT_Refresh();
		return;
	}
	if (!QT_CanTrack(id)) return;
	if (cur == "" && !CheckAttribute(pchar, "QuestTrack.off") && QT_Resolve(id))
	{
		QT_Track(id);
		return;
	}
	if (QT_Hint(id) == "") return;
	QT_Notice = id;
	QT_NoticeTicks = 17; // около двенадцати секунд
	QT_Refresh();
}

void QT_OnClose(string id)
{
	if (QT_Notice == id) QT_Notice = "";
	if (CheckAttribute(pchar, "QuestTrack.id") && pchar.QuestTrack.id == id)
	{
		DeleteAttribute(pchar, "QuestTrack");
		QT_Refresh();
	}
}

// --------------------------------------------------------------------------- разбор записи
string QT_Cut(string s, int from, int to)
{
	if (from > to || from < 0 || to >= strlen(s)) return "";
	return strcut(s, from, to);
}

string QT_Lang(string file, string id)
{
	if (id == "") return "";
	int f = LanguageOpenFile(file);
	string s = LanguageConvertString(f, id);
	LanguageCloseFile(f);
	return s;
}

bool QT_SameName(string name, string id)
{
	if (XI_ConvertString(id) == name) return true;
	if (XI_ConvertString(id + "Gen") == name) return true;
	if (XI_ConvertString(id + "Dat") == name) return true;
	return XI_ConvertString(id + "Acc") == name;
}

// Имя города, острова или бухты в любом падеже -> идентификатор
string QT_FindName(string name)
{
	int i;
	string id;
	if (name == "") return "";
	if (CheckAttribute(&QT_NameCache, "name") && QT_NameCache.name == name) return QT_NameCache.id;
	string found = "";
	for (i = 0; i < MAX_COLONIES && found == ""; i++)
	{
		id = Colonies[i].id;
		if (id == "") continue;
		if (QT_SameName(name, "Colony" + id) || GetCityName(id) == name) found = id;
	}
	for (i = 0; i < MAX_ISLANDS && found == ""; i++)
	{
		id = Islands[i].id;
		if (id != "" && QT_SameName(name, id)) found = id;
	}
	for (i = 1; i <= 65 && found == ""; i++)
	{
		if (QT_SameName(name, "Shore" + i) || QT_Lang("LocLables.txt", "Shore" + i) == name) found = "Shore" + i;
	}
	for (i = 1; i <= 11 && found == ""; i++)
	{
		if (QT_SameName(name, "Mayak" + i) || QT_Lang("LocLables.txt", "Mayak" + i) == name) found = "Mayak" + i;
	}
	i = findSubStr(name, ",", 0);
	if (found == "" && i > 0) return QT_FindName(QT_Cut(name, 0, i - 1)); // "Город, что на острове"
	QT_NameCache.name = name;
	QT_NameCache.id = found;
	return found;
}

string QT_Value(string token, string id, string refQuest, string user)
{
	string s, name;
	int n;
	if (token == "#") return QT_Cut(id, 0, strlen(id) - strlen(refQuest) - 1);
	s = QT_Cut(token, 0, 0);
	if (s == "@") return QT_FindName(QT_Field(QT_Cut(token, 1, strlen(token) - 1), user));
	if (s == "~")
	{
		n = findSubStr(token, ".", 0);
		if (n < 0) return "";
		int idx = GetCharacterIndex(QT_Cut(token, 1, n - 1));
		name = QT_Cut(token, n + 1, strlen(token) - 1);
		if (idx < 0 || !CheckAttribute(&Characters[idx], name)) return "";
		return Characters[idx].(name);
	}
	if (!CheckAttribute(pchar, token)) return "";
	return pchar.(token);
}

string QT_Field(string field, string user)
{
	string pattern = "@<" + field + ">";
	int from = findSubStr(user, pattern, 0);
	if (from < 0) return "";
	from = from + strlen(pattern);
	int to = findSubStr(user, "@<", from);
	if (to < 0) to = strlen(user);
	return QT_Cut(user, from, to - 1);
}

string QT_Substitute(string s, string id, string refQuest, string user)
{
	string head, tail, value;
	int a = findSubStr(s, "[", 0);
	while (a >= 0)
	{
		int b = findSubStr(s, "]", a);
		if (b < 0) return "";
		value = QT_Value(QT_Cut(s, a + 1, b - 1), id, refQuest, user);
		if (value == "") return "";
		head = QT_Cut(s, 0, a - 1);
		tail = QT_Cut(s, b + 1, strlen(s) - 1);
		s = head + value + tail;
		a = findSubStr(s, "[", 0);
	}
	return s;
}

bool QT_Condition(string cond)
{
	bool want = true;
	if (QT_Cut(cond, 0, 0) == "!")
	{
		want = false;
		cond = QT_Cut(cond, 1, strlen(cond) - 1);
	}
	int eq = findSubStr(cond, "=", 0);
	if (eq < 0) return CheckAttribute(pchar, cond) == want;
	string path = QT_Cut(cond, 0, eq - 1);
	string value = QT_Cut(cond, eq + 1, strlen(cond) - 1);
	if (!CheckAttribute(pchar, path)) return !want;
	bool same = pchar.(path) == value;
	return same == want;
}

bool QT_SetLocation(string loc)
{
	if (loc == "" || loc == "none") return false;
	if (FindLocation(loc) >= 0)
	{
		QT.kind = "location";
		QT.location = loc;
		return true;
	}
	if (FindIsland(loc) >= 0)
	{
		QT.kind = "island";
		QT.island = loc;
		return true;
	}
	return false;
}

bool QT_SetCity(string city, string place)
{
	if (place == "exit") place = "ExitTown";
	if (place != "" && QT_SetLocation(city + "_" + place)) return true;
	if (QT_SetLocation(city + "_town")) return true;
	int col = FindColony(city);
	if (col >= 0 && QT_SetLocation(Colonies[col].from_sea)) return true;
	return QT_SetLocation(city); // имя поля могло оказаться бухтой или островом
}

bool QT_SetCharacter(string id)
{
	int idx = GetCharacterIndex(id);
	if (idx < 0) return false;
	ref ch = &Characters[idx];
	if (LAi_IsDead(ch) || !CheckAttribute(ch, "location")) return false;
	string loc = ch.location;
	// Дома с общими интерьерами есть в каждом городе: ведём в тот, где живёт персонаж
	if (findSubStr(loc, "Common", 0) == 0 && CheckAttribute(ch, "city") && ch.city != QT_City(pchar.location))
	{
		if (!QT_SetLocation(ch.city + "_town")) return false;
	}
	else
	{
		if (!QT_SetLocation(loc)) return false;
	}
	QT.npc = idx;
	return true;
}

// Квестовый корабль: в море он сам, на карте его кораблик
bool QT_SetShip(string id)
{
	int idx = GetCharacterIndex(id);
	if (idx < 0 || LAi_IsDead(&Characters[idx])) return false;
	if (bSeaActive && IsEntity(&Characters[idx]) && CheckAttribute(&Characters[idx], "Ship.Pos.x"))
	{
		QT.kind = "point";
		QT.x = Characters[idx].Ship.Pos.x;
		QT.z = Characters[idx].Ship.Pos.z;
		QT.npc = idx;
		return true;
	}
	if (!CheckAttribute(&worldMap, "encounters")) return false;
	aref encs, enc;
	makearef(encs, worldMap.encounters);
	int n = GetAttributesNum(encs);
	for (int i = 0; i < n; i++)
	{
		enc = GetAttributeN(encs, i);
		if (!CheckAttribute(enc, "quest.chrID") || enc.quest.chrID != id) continue;
		if (CheckAttribute(enc, "needDelete") || !CheckAttribute(enc, "x")) continue;
		QT.kind = "map";
		QT.x = enc.x;
		QT.z = enc.z;
		QT.npc = idx;
		return true;
	}
	return false;
}

bool QT_Try(string atom, string id, string refQuest, string user)
{
	int q = findSubStr(atom, "?", 0);
	if (q >= 0)
	{
		if (!QT_Condition(QT_Cut(atom, 0, q - 1))) return false;
		atom = QT_Cut(atom, q + 1, strlen(atom) - 1);
	}
	int c = findSubStr(atom, ":", 0);
	if (c < 0) return false;
	string kind = QT_Cut(atom, 0, c - 1);
	string value = QT_Substitute(QT_Cut(atom, c + 1, strlen(atom) - 1), id, refQuest, user);
	if (value == "") return false;
	switch (kind)
	{
		case "npc": return QT_SetCharacter(value); break;
		case "loc": return QT_SetLocation(value); break;
		case "island": return QT_SetLocation(value); break;
		case "ship": return QT_SetShip(value); break;
		case "city":
			int s = findSubStr(value, "/", 0);
			if (s < 0) return QT_SetCity(value, "");
			return QT_SetCity(QT_Cut(value, 0, s - 1), QT_Cut(value, s + 1, strlen(value) - 1));
		break;
	}
	return false;
}

// Последняя запись задания: квест, номер текста и данные для подстановки
bool QT_LastRecord(string id, ref sRef, ref sText, ref user)
{
	string sDate;
	if (!CheckAttribute(pchar, "QuestInfo." + id + ".Text")) return false;
	aref list, rec;
	makearef(list, pchar.QuestInfo.(id).Text);
	int n = GetAttributesNum(list);
	if (n <= 0) return false;
	rec = GetAttributeN(list, n - 1);
	GetDateAndText(GetAttributeValue(rec), &sDate, sText, sRef);
	if (sRef == "") sRef = id;
	user = "";
	if (CheckAttribute(rec, "UserData")) user = rec.UserData;
	return true;
}

// Подставляет в текст поля записи @<поле> и атрибуты героя [путь]
string QT_Fill(string s, string user)
{
	int a, b;
	string value;
	a = findSubStr(s, "@<", 0);
	while (a >= 0)
	{
		b = findSubStr(s, ">", a);
		if (b < 0) return s;
		value = QT_Field(QT_Cut(s, a + 2, b - 1), user);
		s = QT_Cut(s, 0, a - 1) + value + QT_Cut(s, b + 1, strlen(s) - 1);
		a = findSubStr(s, "@<", 0);
	}
	a = findSubStr(s, "[", 0);
	while (a >= 0)
	{
		b = findSubStr(s, "]", a);
		if (b < 0) return s;
		string path = QT_Cut(s, a + 1, b - 1);
		value = "?";
		if (CheckAttribute(pchar, path)) value = pchar.(path);
		s = QT_Cut(s, 0, a - 1) + value + QT_Cut(s, b + 1, strlen(s) - 1);
		a = findSubStr(s, "[", 0);
	}
	return s;
}

// Что делать на этом шаге; пусто, если подсказки нет
string QT_Hint(string id)
{
	string sRef, sText, user, all, part;
	int bar, close;
	if (!QT_LastRecord(id, &sRef, &sText, &user)) return "";
	all = QT_Lang("QuestHints.txt", sRef + "." + sText);
	if (all == "-") return "";
	while (all != "")
	{
		bar = findSubStr(all, "|", 0);
		part = all;
		if (bar >= 0)
		{
			part = QT_Cut(all, 0, bar - 1);
			all = QT_Cut(all, bar + 1, strlen(all) - 1);
		}
		else all = "";
		if (QT_Cut(part, 0, 0) != "<") return QT_Fill(part, user);
		close = findSubStr(part, ">", 0);
		if (close < 0) return "";
		if (QT_Condition(QT_Cut(part, 1, close - 1))) return QT_Fill(QT_Cut(part, close + 1, strlen(part) - 1), user);
	}
	return "";
}

// Куда ведёт последняя запись задания. Заполняет QT, false: идти некуда или место неизвестно
bool QT_Resolve(string id)
{
	string sText, sRef, user, targets;
	DeleteAttribute(&QT, "");
	QT.kind = "";
	QT.npc = -1;
	if (!QT_LastRecord(id, &sRef, &sText, &user)) return false;
	targets = QT_Lang("QuestTargets.txt", sRef + "." + sText);
	if (targets == "-") return false;
	while (targets != "")
	{
		int bar = findSubStr(targets, "|", 0);
		string atom = targets;
		if (bar >= 0)
		{
			atom = QT_Cut(targets, 0, bar - 1);
			targets = QT_Cut(targets, bar + 1, strlen(targets) - 1);
		}
		else targets = "";
		if (QT_Try(atom, id, sRef, user)) return true;
	}
	return false;
}

// --------------------------------------------------------------------------- подписи
string QT_City(string loc)
{
	int i = FindLocation(loc);
	if (i < 0 || !CheckAttribute(&Locations[i], "fastreload")) return "";
	return Locations[i].fastreload;
}

string QT_PlaceName(string loc)
{
	int i = FindLocation(loc);
	if (i < 0) return "";
	string label = "";
	string city = "";
	if (CheckAttribute(&Locations[i], "id.label")) label = QT_Lang("LocLables.txt", Locations[i].id.label);
	if (QT_City(loc) != "") city = GetCityName(QT_City(loc));
	if (city == "" && CheckAttribute(&Locations[i], "islandId")) city = QT_Lang("LocLables.txt", Locations[i].islandId);
	if (CheckAttribute(&Locations[i], "type") && Locations[i].type == "town" && city != "") return city;
	if (label == "") return city;
	if (city == "") return label;
	return city + ", " + label;
}

string QT_TargetName()
{
	string s = "";
	switch (QT.kind)
	{
		case "location": s = QT_PlaceName(QT.location); break;
		case "island": s = "остров " + XI_ConvertString(QT.island); break;
		case "map": s = "корабль в море"; break;
		case "point": s = "корабль рядом"; break;
	}
	if (sti(QT.npc) >= 0)
	{
		string name = GetFullName(&Characters[sti(QT.npc)]);
		if (name != "" && s != "") s = name + ": " + s;
	}
	return s;
}

string QT_Title(string id)
{
	string sRef = id;
	string user = "";
	if (CheckAttribute(pchar, "QuestInfo." + id + ".LogName")) sRef = pchar.QuestInfo.(id).LogName;
	if (CheckAttribute(pchar, "QuestInfo." + id + ".UserData")) user = pchar.QuestInfo.(id).UserData;
	string title = QT_Lang("QuestTargets.txt", sRef);
	if (title == "") return "Задание";
	title = QT_Fill(title, user);
	int last = strlen(title) - 1;
	if (QT_Cut(title, last, last) == ".") title = QT_Cut(title, 0, last - 1);
	return title;
}

// --------------------------------------------------------------------------- дорога
// Номер выхода из текущей локации, ведущего к цели; -1 дороги по суше нет
int QT_Route(int from, int to, bool closed)
{
	int i, n, cur, next, head, tail;
	aref reloads, rld;
	for (i = 0; i < nLocationsNum; i++) QT_RouteFirst[i] = -1;
	head = 0;
	tail = 1;
	QT_RouteQueue[0] = from;
	QT_RouteFirst[from] = 0;
	while (head < tail)
	{
		cur = QT_RouteQueue[head];
		head++;
		// общий интерьер помнит только последний город: насквозь через него не ходим
		if (cur != from && findSubStr(Locations[cur].id, "Common", 0) == 0) continue;
		if (!CheckAttribute(&Locations[cur], "reload")) continue;
		makearef(reloads, Locations[cur].reload);
		n = GetAttributesNum(reloads);
		for (i = 0; i < n; i++)
		{
			rld = GetAttributeN(reloads, i);
			if (!CheckAttribute(rld, "go") || rld.go == "") continue;
			if (!closed && CheckAttribute(rld, "disable") && rld.disable != "0" && rld.disable != "") continue;
			if (cur == from && !QT_HasLocator(from, rld)) continue;
			next = FindLocation(rld.go);
			if (next < 0 || QT_RouteFirst[next] >= 0) continue;
			QT_RouteFirst[next] = QT_RouteFirst[cur];
			if (cur == from) QT_RouteFirst[next] = i;
			if (next == to) return QT_RouteFirst[next];
			QT_RouteQueue[tail] = next;
			tail++;
		}
	}
	return -1;
}

bool QT_HasLocator(int loc, aref rld)
{
	if (!CheckAttribute(rld, "name")) return false;
	return CheckAttribute(&Locations[loc], "locators.reload." + rld.name + ".x");
}

// Выход к морю из локации: номер перехода на остров
int QT_SeaDoor(int loc)
{
	if (loc < 0 || !CheckAttribute(&Locations[loc], "reload")) return -1;
	aref reloads, rld;
	makearef(reloads, Locations[loc].reload);
	int n = GetAttributesNum(reloads);
	for (int i = 0; i < n; i++)
	{
		rld = GetAttributeN(reloads, i);
		if (CheckAttribute(rld, "go") && FindIsland(rld.go) >= 0) return i;
	}
	return -1;
}

// Ближайшая к цели стоянка: порт или бухта, откуда к ней идти пешком
int QT_NearestHarbour(int target)
{
	int i, n, cur, next, head, tail;
	aref reloads, rld;
	for (i = 0; i < nLocationsNum; i++) QT_ExitSeen[i] = false;
	head = 0;
	tail = 1;
	QT_ExitQueue[0] = target;
	QT_ExitSeen[target] = true;
	while (head < tail)
	{
		cur = QT_ExitQueue[head];
		head++;
		if (QT_SeaDoor(cur) >= 0) return cur;
		if (cur != target && findSubStr(Locations[cur].id, "Common", 0) == 0) continue;
		if (!CheckAttribute(&Locations[cur], "reload")) continue;
		makearef(reloads, Locations[cur].reload);
		n = GetAttributesNum(reloads);
		for (i = 0; i < n; i++)
		{
			rld = GetAttributeN(reloads, i);
			if (!CheckAttribute(rld, "go") || rld.go == "") continue;
			next = FindLocation(rld.go);
			if (next < 0 || QT_ExitSeen[next]) continue;
			QT_ExitSeen[next] = true;
			QT_ExitQueue[tail] = next;
			tail++;
		}
	}
	return -1;
}

// --------------------------------------------------------------------------- метка
void QT_Point(float x, float y, float z)
{
	objQuestMarker.active = 1;
	objQuestMarker.x = x;
	objQuestMarker.y = y;
	objQuestMarker.z = z;
}

void QT_PointDoor(int loc, int door)
{
	aref reloads, rld;
	makearef(reloads, Locations[loc].reload);
	rld = GetAttributeN(reloads, door);
	string name = rld.name;
	if (!CheckAttribute(&Locations[loc], "locators.reload." + name + ".x")) return;
	QT_Point(stf(Locations[loc].locators.reload.(name).x), stf(Locations[loc].locators.reload.(name).y) + 1.9,
		stf(Locations[loc].locators.reload.(name).z));
}

string QT_Land()
{
	int cur = FindLocation(pchar.location);
	if (cur < 0) return "";
	if (QT.kind == "island" && CheckAttribute(&Locations[cur], "islandId") && Locations[cur].islandId == QT.island) return "вы на острове";
	string goal = pchar.location.from_sea;
	if (QT.kind == "location") goal = QT.location;
	string key = pchar.location + "|" + goal;
	if (QT.kind == "location" && pchar.location == QT.location)
	{
		if (sti(QT.npc) >= 0 && IsEntity(&Characters[sti(QT.npc)]))
		{
			float x, y, z;
			GetCharacterPos(&Characters[sti(QT.npc)], &x, &y, &z);
			QT_Point(x, y + 2.1, z);
			objQuestMarker.npc = QT.npc;
			return "";
		}
		return "вы на месте";
	}
	if (key != QT_RouteKey && key + "|sea" != QT_RouteKey)
	{
		QT_RouteKey = key;
		QT_RouteDoor = -1;
		int to = FindLocation(goal);
		if (to >= 0 && to != cur)
		{
			QT_RouteDoor = QT_Route(cur, to, false);
			if (QT_RouteDoor < 0) QT_RouteDoor = QT_Route(cur, to, true);
		}
		if (QT_RouteDoor < 0)
		{
			// по суше не дойти: на корабль
			QT_RouteKey = key + "|sea";
			to = FindLocation(pchar.location.from_sea);
			if (to == cur || to < 0) QT_RouteDoor = QT_SeaDoor(cur);
			else
			{
				QT_RouteDoor = QT_Route(cur, to, false);
				if (QT_RouteDoor < 0) QT_RouteDoor = QT_Route(cur, to, true);
			}
		}
	}
	return "";
}

// Точка назначения на карте архипелага: стоянка, остров или сам корабль
bool QT_MapPoint(ref x, ref z)
{
	string label = "";
	string island = "";
	QT.harbour = "";
	if (QT.kind == "map")
	{
		x = stf(QT.x);
		z = stf(QT.z);
		return true;
	}
	if (QT.kind == "location")
	{
		int loc = FindLocation(QT.location);
		int harbour = QT_NearestHarbour(loc);
		if (harbour >= 0)
		{
			label = Locations[harbour].id;
			QT.harbour = label;
			aref reloads, rld;
			makearef(reloads, Locations[harbour].reload);
			rld = GetAttributeN(reloads, QT_SeaDoor(harbour));
			island = rld.go;
		}
		else
		{
			if (CheckAttribute(&Locations[loc], "islandId")) island = Locations[loc].islandId;
		}
	}
	if (QT.kind == "island") island = QT.island;
	QT.island = island;
	if (label != "" && CheckAttribute(&worldMap, "labels." + label + ".position.x"))
	{
		x = stf(worldMap.labels.(label).position.x);
		z = stf(worldMap.labels.(label).position.z);
		return true;
	}
	if (label != "" && CheckAttribute(&worldMap, "islands." + island + "." + label + ".position.x"))
	{
		x = stf(worldMap.islands.(island).(label).position.x);
		z = stf(worldMap.islands.(island).(label).position.z);
		return true;
	}
	if (island != "" && CheckAttribute(&worldMap, "islands." + island + ".position.x"))
	{
		x = stf(worldMap.islands.(island).position.x);
		z = stf(worldMap.islands.(island).position.z);
		return true;
	}
	return false;
}

// Стоянку называем, только если она не в самом городе назначения
string QT_HarbourHint()
{
	if (QT.kind != "location" || QT.harbour == "" || QT.harbour == QT.location) return "";
	if (QT_City(QT.location) != "" && QT_City(QT.harbour) == QT_City(QT.location)) return "";
	return "стоянка: " + QT_PlaceName(QT.harbour);
}

string QT_Sea()
{
	float x, z;
	if (QT.kind == "point")
	{
		QT_Point(stf(QT.x), 25.0, stf(QT.z));
		return "";
	}
	if (!QT_MapPoint(&x, &z)) return "";
	x = Sea_LocalX(x, z);
	float mapX = x;
	QT_MapPoint(&x, &z);
	z = Sea_LocalZ(x, z);
	x = mapX;
	int isl = FindIsland(QT.island);
	if (isl >= 0 && QT.harbour != "" && CheckAttribute(&AISea, "worldFrame.regions.count"))
	{
		// точное место стоянки, если этот остров входит в загруженное море
		for (int r = 0; r < sti(AISea.worldFrame.regions.count); r++)
		{
			string key = "r" + r;
			if (AISea.worldFrame.regions.(key).id != QT.island) continue;
			aref reloads, rld;
			makearef(reloads, Islands[isl].reload);
			int n = GetAttributesNum(reloads);
			for (int i = 0; i < n; i++)
			{
				rld = GetAttributeN(reloads, i);
				if (!CheckAttribute(rld, "go") || !CheckAttribute(rld, "name") || rld.go != QT.harbour) continue;
				string name = rld.name;
				if (!CheckAttribute(&Islands[isl], "reload." + name + ".x")) continue;
				x = Sea_RegionX(QT.island, stf(Islands[isl].reload.(name).x), stf(Islands[isl].reload.(name).z));
				z = Sea_RegionZ(QT.island, stf(Islands[isl].reload.(name).x), stf(Islands[isl].reload.(name).z));
				break;
			}
			break;
		}
	}
	QT_Point(x, 25.0, z);
	return QT_HarbourHint();
}

string QT_Map()
{
	float x, z;
	if (!QT_MapPoint(&x, &z)) return "";
	QT_Point(x, 0.0, z);
	return QT_HarbourHint();
}

// Новое или обновлённое задание, которое не отслеживается: на несколько секунд вместо подписи
void QT_ShowNotice()
{
	if (QT_Notice == "" || !QT_CanTrack(QT_Notice)) return;
	string head = "Обновлено: ";
	aref list;
	makearef(list, pchar.QuestInfo.(QT_Notice).Text);
	if (GetAttributesNum(list) == 1) head = "Новое задание: ";
	objQuestMarker.title = head + QT_Title(QT_Notice);
	objQuestMarker.hint = QT_Hint(QT_Notice);
	objQuestMarker.place = "отслеживать: правая кнопка мыши в журнале";
	if (QT_Resolve(QT_Notice)) objQuestMarker.place = QT_TargetName() + " (" + objQuestMarker.place + ")";
}

void QT_Refresh()
{
	if (!IsEntity(&objQuestMarker)) return;
	string id = QT_Tracked();
	string hint = "";
	objQuestMarker.active = 0;
	objQuestMarker.npc = -1;
	objQuestMarker.title = "";
	objQuestMarker.place = "";
	objQuestMarker.hint = "";
	if (id != "")
	{
		objQuestMarker.hint = QT_Hint(id);
		objQuestMarker.title = QT_Title(id);
		if (QT_Resolve(id))
		{
			switch (QT_Scene)
			{
				case "land": hint = QT_Land(); break;
				case "sea": hint = QT_Sea(); break;
				case "map": hint = QT_Map(); break;
			}
			objQuestMarker.place = QT_TargetName();
			if (QT_Scene == "land" && hint == "" && sti(objQuestMarker.npc) < 0 && QT_RouteDoor >= 0)
			{
				QT_PointDoor(FindLocation(pchar.location), QT_RouteDoor);
				if (findSubStr(QT_RouteKey, "|sea", 0) >= 0) hint = "сначала на корабль";
			}
			if (hint != "") objQuestMarker.place = objQuestMarker.place + " (" + hint + ")";
		}
		else
		{
			if (objQuestMarker.hint == "") objQuestMarker.place = "точное место не известно, подробности в журнале";
		}
	}
	QT_ShowNotice();
	// в рукопашной подсказка не заслоняет противников
	if (QT_Scene == "land" && LAi_IsFightMode(pchar)) objQuestMarker.hint = "";
	SendMessage(&objQuestMarker, "s", "update");
}

void QT_Start(string scene)
{
	QT_Stop();
	if (bAbordageStarted) return;
	QT_Scene = scene;
	// Лишнее открытие держит файлы в памяти: метка обновляется чаще раза в секунду
	LanguageOpenFile("QuestTargets.txt");
	LanguageOpenFile("QuestHints.txt");
	LanguageOpenFile("LocLables.txt");
	QT_RouteKey = "";
	QT_RouteDoor = -1;
	DeleteAttribute(&objQuestMarker, "");
	CreateEntity(&objQuestMarker, "QuestMarker");
	if (!IsEntity(&objQuestMarker)) return;
	if (scene == "sea") LayerAddObject(SEA_REALIZE, &objQuestMarker, -1);
	else LayerAddObject(REALIZE, &objQuestMarker, -1);
	objQuestMarker.metres = "м";
	objQuestMarker.kilometres = "км";
	objQuestMarker.distance = scene != "map";
	SetEventHandler(EVENT_DIALOG_START, "QT_Hide", 0);
	SetEventHandler(EVENT_DIALOG_EXIT, "QT_Show", 0);
	SetEventHandler("QT_Tick", "QT_Tick", 0);
	QT_Generation++;
	PostEvent("QT_Tick", 700, "l", QT_Generation);
	QT_Refresh();
	if (dialogRun) QT_Hide();
}

void QT_Stop()
{
	DelEventHandler(EVENT_DIALOG_START, "QT_Hide");
	DelEventHandler(EVENT_DIALOG_EXIT, "QT_Show");
	DelEventHandler("QT_Tick", "QT_Tick");
	if (IsEntity(&objQuestMarker)) DeleteClass(&objQuestMarker);
	QT_Scene = "";
}

void QT_Tick()
{
	int generation = GetEventData();
	if (generation != QT_Generation || QT_Scene == "") return;
	if (QT_Notice != "" && !dialogRun)
	{
		QT_NoticeTicks--;
		if (QT_NoticeTicks <= 0) QT_Notice = "";
	}
	if (QT_Tracked() != "" || sti(objQuestMarker.active) || objQuestMarker.title != "") QT_Refresh();
	PostEvent("QT_Tick", 700, "l", QT_Generation);
}

void QT_Hide()
{
	if (IsEntity(&objQuestMarker)) SendMessage(&objQuestMarker, "sl", "show", 0);
}

void QT_Show()
{
	if (!IsEntity(&objQuestMarker)) return;
	SendMessage(&objQuestMarker, "sl", "show", 1);
	QT_Refresh();
}
