/*
** world.inl -- the playground: factions, the map's places, officers, patrols, contracts and shops.
** Included by ops.cpp inside namespace Ops, after the Commando's own code.
**
** GDI is the game's GoodGuy house, Nod its BadGuy house, civilians Neutral. The player (a skirmish house) owns only
** the Commando and what he buys or takes. At the start he picks a side: that side's base becomes home (shops, the
** contract board) and the other side's officers are the targets. Kill them all, the general last, to win.
*/

// ---------------------------------------------------------------- map data
enum AreaKind { AREA_BASE, AREA_VILLAGE, AREA_OUTPOST, AREA_FIELD, AREA_RUINS, AREA_LAB, AREA_KINDS };
static char const * const AreaKindName[AREA_KINDS] = {"base", "village", "outpost", "field", "ruins", "lab"};

struct Area {
	char Name[32];
	CELL Cell;
	int Kind;
	HousesType Owner;			// who holds it: GDI, Nod, or HOUSE_NEUTRAL
};
enum { MAX_AREAS = 24, MAX_PLACEMENTS = 400 };
static Area Areas[MAX_AREAS];
static int AreaCount;

struct Placement {
	HousesType House;
	char Type[12];
	CELL Cell;
	char Role;					// G guard, S parked, I informant, T contract target, C civilian
};
static Placement Placements[MAX_PLACEMENTS];
static int PlacementCount;

static TARGET Informants[16];
static int InformantCount;
static HousesType Side = HOUSE_NONE, Foe = HOUSE_NONE;
static CELL SideStart[2];		// GDI, Nod

static HouseClass * House_Of(HousesType h) { HouseClass * p = h != HOUSE_NONE ? HouseClass::As_Pointer(h) : NULL; return p; }
static char const * Side_Name(HousesType h) { return h == HOUSE_GOOD ? "GDI" : (h == HOUSE_BAD ? "Nod" : "civilian"); }
static int Side_Index(HousesType h) { return h == HOUSE_BAD ? 1 : 0; }

static char * Next_Field(char *& s)
{
	while (*s == ' ') s++;
	char * start = s;
	while (*s && *s != ',') s++;
	if (*s) *s++ = 0;
	return start;
}

static void Read_World(char const * ini)
{
	AreaCount = PlacementCount = 0;
	Campaign = Ini_Int(ini, "Factions", 0) != 0;
	SideStart[0] = (CELL)Ini_Int(ini, "StartGDI", 0);
	SideStart[1] = (CELL)Ini_Int(ini, "StartNod", 0);
	char line[128], key[8];
	for (int i = 1; i <= MAX_AREAS; i++) {				// [OpsAreas] N=Name,X,Y,kind,owner
		sprintf(key, "%d", i);
		WWGetPrivateProfileString("OpsAreas", key, "", line, sizeof(line), (char *)ini);
		if (!line[0]) break;
		char * s = line;
		Area & a = Areas[AreaCount];
		strncpy(a.Name, Next_Field(s), sizeof(a.Name) - 1);
		a.Name[sizeof(a.Name) - 1] = 0;
		int x = atoi(Next_Field(s)), y = atoi(Next_Field(s));
		a.Cell = XY_Cell(x, y);
		char * kind = Next_Field(s);
		a.Kind = AREA_VILLAGE;
		for (int k = 0; k < AREA_KINDS; k++) if (!_stricmp(kind, AreaKindName[k])) a.Kind = k;
		char * owner = Next_Field(s);
		a.Owner = *owner ? HouseTypeClass::From_Name(owner) : HOUSE_NEUTRAL;
		if (a.Owner == HOUSE_NONE) a.Owner = HOUSE_NEUTRAL;
		AreaCount++;
	}
	for (int i = 1; i <= MAX_PLACEMENTS; i++) {			// [OpsObjects] N=House,TYPE,X,Y,role
		sprintf(key, "%d", i);
		WWGetPrivateProfileString("OpsObjects", key, "", line, sizeof(line), (char *)ini);
		if (!line[0]) break;
		char * s = line;
		Placement & p = Placements[PlacementCount];
		p.House = HouseTypeClass::From_Name(Next_Field(s));
		strncpy(p.Type, Next_Field(s), sizeof(p.Type) - 1);
		p.Type[sizeof(p.Type) - 1] = 0;
		int x = atoi(Next_Field(s)), y = atoi(Next_Field(s));
		p.Cell = XY_Cell(x, y);
		char * role = Next_Field(s);
		p.Role = *role ? (char)toupper(*role) : 'G';
		if (p.House != HOUSE_NONE) PlacementCount++;
	}
}

// Put one object of any kind (building, soldier, vehicle, aircraft) on the map. NULL if it would not fit.
static TechnoClass * Put(HousesType house, char const * name, CELL cell, MissionType mission)
{
	if (House_Of(house) == NULL) return NULL;
	StructType st = BuildingTypeClass::From_Name(name);
	if (st != STRUCT_NONE) {
		BuildingClass * b = new BuildingClass(st, house);
		if (b == NULL) return NULL;
		if (!b->Unlimbo(Cell_Coord(cell))) { delete b; return NULL; }
		return b;
	}
	TechnoClass * t = NULL;
	InfantryType it = InfantryTypeClass::From_Name(name);
	UnitType ut = UnitTypeClass::From_Name(name);
	AircraftType at = AircraftTypeClass::From_Name(name);
	if (it != INFANTRY_NONE) t = new InfantryClass(it, house);
	else if (ut != UNIT_NONE) t = new UnitClass(ut, house);
	else if (at != AIRCRAFT_NONE) t = new AircraftClass(at, house);
	if (t == NULL) return NULL;
	if (at != AIRCRAFT_NONE && it == INFANTRY_NONE && ut == UNIT_NONE) {
		((AircraftClass *)t)->Altitude = 0;				// parked on the ground, waiting for a pilot
		mission = MISSION_SLEEP;
		// The spot itself if it is free, otherwise the closest free one: the Commando may be standing on it.
		bool down = false;
		for (int r = 0; r <= 4 && !down; r++) for (int dy = -r; dy <= r && !down; dy++) for (int dx = -r; dx <= r && !down; dx++) {
			if (max(abs(dx), abs(dy)) != r) continue;
			int x = Cell_X(cell) + dx, y = Cell_Y(cell) + dy;
			if (x < Map.MapCellX || y < Map.MapCellY || x >= Map.MapCellX + Map.MapCellWidth || y >= Map.MapCellY + Map.MapCellHeight) continue;
			down = t->Unlimbo(Cell_Coord(XY_Cell(x, y)), DIR_N);
		}
		if (!down) { delete t; return NULL; }
	} else if (!Scan_Place_Object(t, cell)) { delete t; return NULL; }
	t->Assign_Mission(mission);
	t->Commence();
	return t;
}

static int Cell_Distance(CELL a, CELL b) { return Distance(Cell_Coord(a), Cell_Coord(b)) / 256; }

static char const * Compass(COORDINATE from, COORDINATE to)
{
	static char const * const name[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
	return name[(((int)Direction256(from, to) + 16) & 0xFF) / 32];
}

// ---------------------------------------------------------------- officers
struct Officer {
	char Name[40];
	TARGET Who;
	int Area;
	bool Known;				// his whereabouts are known: a contract or a tip
	bool Dead;
	bool General;
};
enum { MAX_OFFICERS = 8 };
static Officer Officers[MAX_OFFICERS];
static int OfficerCount, OfficersDead;
static bool Won;

static char const * const Ranks[] = {"Lieutenant", "Captain", "Major", "Colonel", "Commander"};
static char const * const Surnames[] = {"Vance", "Okafor", "Marsh", "Kessler", "Ibarra", "Strand", "Volkov", "Achebe", "Reyes", "Thorne",
	"Hollis", "Nakamura", "Draper", "Sokolov", "Mbeki", "Larsen", "Quaid", "Petrov", "Calloway", "Duarte"};


static InfantryType Soldier_Type(HousesType h)
{
	static InfantryType const gdi[] = {INFANTRY_E1, INFANTRY_E1, INFANTRY_E2, INFANTRY_E3};
	static InfantryType const nod[] = {INFANTRY_E1, INFANTRY_E1, INFANTRY_E3, INFANTRY_E4};
	return h == HOUSE_BAD ? nod[Roll(0, 3)] : gdi[Roll(0, 3)];
}

static UnitType Escort_Vehicle(HousesType h)
{
	static UnitType const gdi[] = {UNIT_JEEP, UNIT_APC, UNIT_MTANK};
	static UnitType const nod[] = {UNIT_BUGGY, UNIT_BIKE, UNIT_LTANK};
	return h == HOUSE_BAD ? nod[Roll(0, 2)] : gdi[Roll(0, 2)];
}

// Officers look like any other soldier of their side; a red flag over them marks them out. It follows them about and
// goes when they die.
static void Mark_Officer(TechnoClass * t)
{
	AnimClass * flag = new AnimClass(ANIM_FLAG, t->Center_Coord(), 0, 1, true);
	if (flag == NULL) return;
	flag->Set_Owner(HOUSE_BAD);				// Nod's colour: red
	flag->Attach_To(t);
}

// Whether a live officer still carries his flag (one fading out at its end does not count).
static bool Has_Flag(TechnoClass const * t)
{
	ObjectTypeClass const * flag = &AnimTypeClass::As_Reference(ANIM_FLAG);
	for (int i = 0; i < Anims.Count(); i++) {
		AnimClass * a = Anims.Ptr(i);
		if (a->IsActive && a->Object == t && &a->Class_Of() == flag) return true;
	}
	return false;
}

static void Keep_Flags(void);

static CELL Near(CELL c, int spread)
{
	return XY_Cell(max(Map.MapCellX + 1, min(Map.MapCellX + Map.MapCellWidth - 2, Cell_X(c) + Roll(-spread, spread))),
		max(Map.MapCellY + 1, min(Map.MapCellY + Map.MapCellHeight - 2, Cell_Y(c) + Roll(-spread, spread))));
}

static void Guard_Squad(HousesType h, CELL at, int soldiers, int vehicle_chance)
{
	for (int i = 0; i < soldiers; i++) Put(h, InfantryTypeClass::As_Reference(Soldier_Type(h)).IniName, Near(at, 2), MISSION_GUARD);
	if (Roll(1, 100) <= vehicle_chance) Put(h, UnitTypeClass::As_Reference(Escort_Vehicle(h)).IniName, Near(at, 3), MISSION_GUARD);
}

static int Base_Area(HousesType h)
{
	for (int i = 0; i < AreaCount; i++) if (Areas[i].Kind == AREA_BASE && Areas[i].Owner == h) return i;
	return -1;
}

// The foe's officers: one in each of several random places, with bodyguards; the general in their base.
static void Make_Officers(void)
{
	OfficerCount = OfficersDead = 0;
	int count = Tune.Officers;
	int pool[MAX_AREAS], n = 0;
	for (int i = 0; i < AreaCount; i++) if (Areas[i].Kind != AREA_BASE) pool[n++] = i;
	bool used_name[sizeof(Surnames) / sizeof(Surnames[0])] = {false};
	for (int k = 0; k < count && n > 0 && OfficerCount < MAX_OFFICERS - 1; k++) {
		int pick = Roll(0, n - 1);
		int area = pool[pick];
		pool[pick] = pool[--n];
		Officer & o = Officers[OfficerCount];
		int s;
		do { s = Roll(0, sizeof(Surnames) / sizeof(Surnames[0]) - 1); } while (used_name[s]);
		used_name[s] = true;
		sprintf(o.Name, "%s %s", Ranks[Roll(0, 4)], Surnames[s]);
		o.Area = area;
		o.Known = o.Dead = o.General = false;
		CELL at = Near(Areas[area].Cell, 1);
		TechnoClass * t = Put(Foe, InfantryTypeClass::As_Reference(Soldier_Type(Foe)).IniName, at, MISSION_GUARD);
		if (t == NULL) continue;
		Mark_Officer(t);
		o.Who = t->As_Target();
		Guard_Squad(Foe, at, Roll(3, 5), 45);
		OfficerCount++;
	}
	int base = Base_Area(Foe);
	if (base >= 0) {
		Officer & g = Officers[OfficerCount];
		int s = Roll(0, sizeof(Surnames) / sizeof(Surnames[0]) - 1);
		sprintf(g.Name, "General %s", Surnames[s]);
		g.Area = base;
		g.Known = true;					// everyone knows where the general sits
		g.Dead = false;
		g.General = true;
		TechnoClass * t = Put(Foe, InfantryTypeClass::As_Reference(Soldier_Type(Foe)).IniName, Near(Areas[base].Cell, 1), MISSION_GUARD);
		if (t != NULL) {
			Mark_Officer(t);
			g.Who = t->As_Target();
			Guard_Squad(Foe, Areas[base].Cell, 4, 100);
			OfficerCount++;
		}
	}
}

// Every second: any live officer who has lost his flag (the game drops attached animations now and then) gets a new one.
static void Keep_Flags(void)
{
	for (int i = 0; i < OfficerCount; i++) {
		if (Officers[i].Dead) continue;
		TechnoClass * t = Alive(Officers[i].Who);
		if (t != NULL && !t->IsInLimbo && !Has_Flag(t)) Mark_Officer(t);
	}
}

static int Officer_Of(TARGET who)
{
	for (int i = 0; i < OfficerCount; i++) if (Officers[i].Who == who) return i;
	return -1;
}

// ---------------------------------------------------------------- patrols
enum { MAX_PATROL = 24 };
static TARGET Patrol[2][MAX_PATROL];
static long NextPatrol;

static int Patrol_Count(int side)
{
	int n = 0;
	for (int i = 0; i < MAX_PATROL; i++) {
		if (Alive(Patrol[side][i]) == NULL) Patrol[side][i] = TARGET_NONE;
		else n++;
	}
	return n;
}

// Every so often each side sends a squad from its base to somewhere on the map, and idle patrols move on.
static void Patrols(void)
{
	if (Frame < NextPatrol) return;
	NextPatrol = Frame + Tune.PatrolEvery;
	for (int side = 0; side < 2; side++) {
		HousesType h = side == 0 ? HOUSE_GOOD : HOUSE_BAD;
		int base = Base_Area(h);
		if (base < 0 || House_Of(h) == NULL) continue;
		if (Patrol_Count(side) + 4 <= Tune.PatrolCap) {
			int squad = Roll(3, 4);
			for (int k = 0; k < squad; k++) {
				TechnoClass * t = Put(h, InfantryTypeClass::As_Reference(Soldier_Type(h)).IniName, Near(Areas[base].Cell, 3), MISSION_GUARD);
				if (t == NULL) continue;
				for (int i = 0; i < MAX_PATROL; i++) if (Patrol[side][i] == TARGET_NONE) { Patrol[side][i] = t->As_Target(); break; }
			}
		}
		// Send the idle ones to a random place.
		int dest = Roll(0, AreaCount - 1);
		for (int i = 0; i < MAX_PATROL; i++) {
			FootClass * f = (FootClass *)Alive(Patrol[side][i]);
			if (f == NULL || f->TarCom != TARGET_NONE || f->Mission == MISSION_MOVE) continue;
			if (f->Mission != MISSION_GUARD && f->Mission != MISSION_GUARD_AREA) continue;
			f->Assign_Destination(::As_Target(Near(Areas[dest].Cell, 2)));
			f->Assign_Mission(MISSION_MOVE);
			f->Commence();
		}
	}
}

// ---------------------------------------------------------------- contracts
enum ContractKind { JOB_NONE, JOB_KILL, JOB_DESTROY, JOB_CLEAR };
enum { MAX_SQUAD = 6 };
struct Contract {
	int Kind;
	int Officer;					// JOB_KILL
	TARGET Target;					// JOB_DESTROY
	TARGET Squad[MAX_SQUAD];		// JOB_CLEAR
	int Area;
	int Reward;
	char Text[72];
};
enum { MAX_OFFERS = 3, MAX_JOBS = 3 };
static Contract Offers[MAX_OFFERS];
static Contract Jobs[MAX_JOBS];
static long NextPing;

static bool Officer_Free(int i)
{
	if (Officers[i].Dead || Officers[i].General) return false;
	for (int k = 0; k < MAX_OFFERS; k++) if (Offers[k].Kind == JOB_KILL && Offers[k].Officer == i) return false;
	for (int k = 0; k < MAX_JOBS; k++) if (Jobs[k].Kind == JOB_KILL && Jobs[k].Officer == i) return false;
	return true;
}

static bool Target_Free(TARGET t)
{
	for (int k = 0; k < MAX_OFFERS; k++) if (Offers[k].Kind == JOB_DESTROY && Offers[k].Target == t) return false;
	for (int k = 0; k < MAX_JOBS; k++) if (Jobs[k].Kind == JOB_DESTROY && Jobs[k].Target == t) return false;
	return true;
}

static void Roll_Offer(Contract & c)
{
	memset(&c, 0, sizeof(c));
	for (int tries = 0; tries < 12 && c.Kind == JOB_NONE; tries++) {
		int kind = Roll(1, 3);
		if (kind == JOB_KILL) {
			int free[MAX_OFFICERS], n = 0;
			for (int i = 0; i < OfficerCount; i++) if (Officer_Free(i)) free[n++] = i;
			if (n == 0) continue;
			int i = free[Roll(0, n - 1)];
			c.Kind = JOB_KILL;
			c.Officer = i;
			c.Area = Officers[i].Area;
			c.Reward = Roll(25, 40) * 100;
			sprintf(c.Text, "Kill %s at %s", Officers[i].Name, Areas[c.Area].Name);
		} else if (kind == JOB_DESTROY) {
			// A foe structure outside their main base.
			TARGET pick = TARGET_NONE;
			int seen = 0;
			for (int i = 0; i < Buildings.Count(); i++) {
				BuildingClass * b = Buildings.Ptr(i);
				if (b->House->Class->House != Foe || b->IsInLimbo || !Target_Free(b->As_Target())) continue;
				int base = Base_Area(Foe);
				if (base >= 0 && Cell_Distance(Coord_Cell(b->Center_Coord()), Areas[base].Cell) < 10) continue;
				if (Roll(0, seen++) == 0) pick = b->As_Target();
			}
			if (pick == TARGET_NONE) continue;
			BuildingClass * b = As_Building(pick);
			c.Kind = JOB_DESTROY;
			c.Target = pick;
			c.Area = -1;
			int best = 1 << 30;
			for (int i = 0; i < AreaCount; i++) {
				int d = Cell_Distance(Areas[i].Cell, Coord_Cell(b->Center_Coord()));
				if (d < best) { best = d; c.Area = i; }
			}
			c.Reward = Roll(12, 20) * 100;
			sprintf(c.Text, "Destroy the %s %s%s%s", Side_Name(Foe), Text_String(b->Class->Full_Name()), c.Area >= 0 ? " at " : "", c.Area >= 0 ? Areas[c.Area].Name : "");
		} else {
			int pool[MAX_AREAS], n = 0;
			for (int i = 0; i < AreaCount; i++) if (Areas[i].Kind != AREA_BASE) pool[n++] = i;
			if (n == 0) continue;
			c.Kind = JOB_CLEAR;
			c.Area = pool[Roll(0, n - 1)];
			c.Reward = Roll(8, 14) * 100;
			sprintf(c.Text, "Wipe out the %s squad at %s", Side_Name(Foe), Areas[c.Area].Name);
		}
	}
}

static void Ping(COORDINATE where)
{
	HouseClass * p = Player();
	if (p != NULL && where != 0) On_Ping(p, where);
}

// A ping only where the player has seen the ground: nothing on the radar inside the fog.
static void Ping_Seen(COORDINATE where)
{
	HouseClass * p = Player();
	if (p != NULL && where != 0 && Map[Coord_Cell(where)].Is_Mapped(p)) On_Ping(p, where);
}

static bool Accept(Contract const & offer)
{
	int slot = -1;
	for (int k = 0; k < MAX_JOBS; k++) if (Jobs[k].Kind == JOB_NONE) { slot = k; break; }
	if (slot < 0) { Tell("You already have three contracts. Finish one first.", 3); return false; }
	Contract & j = Jobs[slot];
	j = offer;
	if (j.Kind == JOB_KILL) Officers[j.Officer].Known = true;
	if (j.Kind == JOB_CLEAR) {							// the squad is put there now
		for (int i = 0; i < MAX_SQUAD; i++) j.Squad[i] = TARGET_NONE;
		int n = Roll(4, MAX_SQUAD);
		for (int i = 0; i < n; i++) {
			TechnoClass * t = Put(Foe, InfantryTypeClass::As_Reference(Soldier_Type(Foe)).IniName, Near(Areas[j.Area].Cell, 2), MISSION_GUARD);
			if (t != NULL) j.Squad[i] = t->As_Target();
		}
	}
	char text[128];
	sprintf(text, "Contract accepted: %s. $%d on completion.", j.Text, j.Reward);
	Tell(text, 5);
	if (j.Area >= 0) Ping_Seen(Cell_Coord(Areas[j.Area].Cell));
	return true;
}

static COORDINATE Job_Where(Contract const & j)
{
	if (j.Kind == JOB_KILL) { TechnoClass * t = Alive(Officers[j.Officer].Who); if (t) return t->Center_Coord(); }
	if (j.Kind == JOB_DESTROY) { TechnoClass * t = Alive(j.Target); if (t) return t->Center_Coord(); }
	if (j.Kind == JOB_CLEAR) for (int i = 0; i < MAX_SQUAD; i++) { TechnoClass * t = Alive(j.Squad[i]); if (t) return t->Center_Coord(); }
	return j.Area >= 0 ? Cell_Coord(Areas[j.Area].Cell) : 0;
}

static bool Job_Done(Contract const & j)
{
	switch (j.Kind) {
		case JOB_KILL: return Officers[j.Officer].Dead;
		case JOB_DESTROY: return Alive(j.Target) == NULL;
		case JOB_CLEAR: for (int i = 0; i < MAX_SQUAD; i++) if (Alive(j.Squad[i]) != NULL) return false; return true;
	}
	return false;
}


enum { OfficerBonus = 1000 };
static int IntelFound;						// for the tests

static void Officers_And_Jobs(HouseClass * player)
{
	for (int i = 0; i < OfficerCount; i++) {
		Officer & o = Officers[i];
		if (o.Dead || Alive(o.Who) != NULL) continue;
		o.Dead = true;
		OfficersDead++;
		char text[128];
		player->Refund_Money(OfficerBonus);
		Earned += OfficerBonus;
		Change_Standing(4);
		sprintf(text, "%s is dead. +$%d. %d of %d %s officers eliminated.", o.Name, OfficerBonus, OfficersDead, OfficerCount, Side_Name(Foe));
		Tell(text, 5);
		// He had papers on him: where the next one hides.
		for (int n = 0; n < OfficerCount; n++) {
			Officer & next = Officers[n];
			if (next.Known || next.Dead || Alive(next.Who) == NULL) continue;
			next.Known = true;
			IntelFound++;
			TechnoClass * t = Alive(next.Who);
			sprintf(text, "Intel on the body: %s is at %s.", next.Name, Areas[next.Area].Name);
			Tell(text, 6);
			Ping(t->Center_Coord());
			break;
		}
	}
	for (int k = 0; k < MAX_JOBS; k++) {
		Contract & j = Jobs[k];
		if (j.Kind == JOB_NONE || !Job_Done(j)) continue;
		player->Refund_Money(j.Reward);
		Earned += j.Reward;
		ContractsDone++;
		Change_Standing(8);
		char text[128];
		sprintf(text, "Contract complete: %s. +$%d", j.Text, j.Reward);
		Tell(text, 5);
		Speak(VOX_ACCOMPLISHED, player);
		j.Kind = JOB_NONE;
	}
	for (int k = 0; k < MAX_OFFERS; k++) {			// offers whose target is gone are replaced
		if (Offers[k].Kind == JOB_NONE || Job_Done(Offers[k])) Roll_Offer(Offers[k]);
	}
	if (!Won && OfficerCount > 0 && OfficersDead >= OfficerCount) {
		Won = true;
		char text[128];
		sprintf(text, "Every %s officer is dead. The war is yours. You win!", Side_Name(Foe));
		Tell(text, 12);
		Speak(VOX_ACCOMPLISHED, player);
	}
	// Remind where the jobs are now and then.
	if (Frame >= NextPing) {
		NextPing = Frame + 8 * Second;
		for (int k = 0; k < MAX_JOBS; k++) if (Jobs[k].Kind != JOB_NONE) { COORDINATE w = Job_Where(Jobs[k]); if (w) Ping_Seen(w); }
	}
}

// ---------------------------------------------------------------- side choice and the start
static void Place_World(void)
{
	for (int i = 0; i < PlacementCount; i++) {
		Placement const & p = Placements[i];
		MissionType m = MISSION_GUARD;
		if (p.Role == 'S') m = MISSION_SLEEP;
		HouseClass * player = Player();
		HousesType owner = p.Role == 'P' ? (player != NULL ? player->Class->House : HOUSE_NONE) : p.House;	// the radar post is his
		TechnoClass * t = Put(owner, p.Type, p.Cell, m);
		if (t != NULL && p.Role == 'I' && InformantCount < 16) Informants[InformantCount++] = t->As_Target();
	}
	HouseClass * gdi = House_Of(HOUSE_GOOD), * nod = House_Of(HOUSE_BAD);
	if (gdi && nod) { gdi->Make_Enemy(HOUSE_BAD); nod->Make_Enemy(HOUSE_GOOD); }
	if (gdi) gdi->Credits = 0;
	if (nod) nod->Credits = 0;
}

static void War_Start(void);			// war.inl

static void Choose_Side(HousesType side)
{
	HouseClass * player = Player();
	if (player == NULL || Side != HOUSE_NONE) return;
	Side = side;
	Foe = side == HOUSE_GOOD ? HOUSE_BAD : HOUSE_GOOD;
	HouseClass * friends = House_Of(Side), * foes = House_Of(Foe);
	if (friends) { player->Make_Ally(Side); friends->Make_Ally(player->Class->House); }
	if (foes) { player->Make_Enemy(Foe); foes->Make_Enemy(player->Class->House); }
	StartCell = SideStart[Side_Index(Side)];
	Owned = 1 << GUN_PISTOL;					// the rest are bought
	CurGun = GUN_PISTOL;
	Make_Officers();
	War_Start();
	for (int k = 0; k < MAX_OFFERS; k++) Roll_Offer(Offers[k]);
	NextPatrol = Frame + 20 * Second;
	NextPing = Frame + 20 * Second;
	Spawn_Hero(player);
	React_Start();
	char text[192];
	sprintf(text, "You fight for %s. Take contracts at the communications centre, buy at the barracks and factories. Kill all %d %s officers.",
		Side_Name(Side), OfficerCount, Side_Name(Foe));
	Tell(text, 14);
}
