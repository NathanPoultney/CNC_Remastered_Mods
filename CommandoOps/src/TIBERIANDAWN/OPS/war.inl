/*
** war.inl -- GDI and Nod fight over the map whether or not the Commando is there. Included by ops.cpp inside
** namespace Ops, after react.inl.
**
** Garrisons: the soldiers standing at each place at the start are its garrison. While the Commando is far away, a
** place its side still holds gets one soldier back every so often, up to what it started with.
** Holding: a place is held while any of its garrison or the holder's buildings there are alive. Once they are all
** gone it is cleared; each side then sends a squad from the nearest place it holds, the first to get there with no
** enemy in the way takes it, and the new holder rebuilds its defences one at a time. Bases and villages are never
** taken.
** Battles: soldiers on the move stop to fight enemies they pass, and every shot between GDI and Nod draws idle
** soldiers of both sides from nearby into the fight.
*/
enum { HOLD_RADIUS = 6, REFILL_FAR = 24, BATTLE_REACH = 9, MAX_HELD = 10, MAX_RETAKE = 6 };

struct Hold {
	HousesType Holder;				// whose garrison stands here: GDI, Nod, or HOUSE_NONE once cleared
	int Size;						// the garrison it started with: the most it refills to
	TARGET Guards[MAX_HELD];
	bool Taken;						// once held, so worth retaking when cleared
};
static Hold Holds[MAX_AREAS];
struct Retake { int Area; TARGET Squad[MAX_RETAKE]; };
static Retake Retakes[2];			// GDI, Nod: the squad sent to take a cleared place, if any
static long NextRefill, NextHoldCheck, NextRetake, NextEngage, NextDraw;
static int Drawn, Refilled, Captures, Rebuilt, Cleared;		// for the tests
static TARGET ClashUnits[6];						// the soldiers the clash test sets walking at each other

static bool Warring(HousesType h) { return h == HOUSE_GOOD || h == HOUSE_BAD; }
static HousesType Other_Side(HousesType h) { return h == HOUSE_GOOD ? HOUSE_BAD : HOUSE_GOOD; }
static bool Contested(int area) { return Areas[area].Kind != AREA_BASE && Areas[area].Kind != AREA_VILLAGE; }

// A soldier or vehicle that can be ordered about: alive, on the map, not parked, not the Commando.
static FootClass * Npc(TechnoClass * t)
{
	if (t == NULL || t->What_Am_I() == RTTI_BUILDING || t->What_Am_I() == RTTI_AIRCRAFT || t == Hero) return NULL;
	if (!t->IsActive || t->IsInLimbo || t->Strength <= 0 || !Warring(t->House->Class->House)) return NULL;
	FootClass * f = (FootClass *)t;
	return f->Mission == MISSION_SLEEP ? NULL : f;
}

static int Guards_Alive(Hold & h)
{
	int n = 0;
	for (int i = 0; i < MAX_HELD; i++) {
		if (Alive(h.Guards[i]) == NULL) h.Guards[i] = TARGET_NONE;
		else n++;
	}
	return n;
}

static void Add_Guard(Hold & h, TechnoClass * t)
{
	for (int i = 0; i < MAX_HELD; i++) if (h.Guards[i] == TARGET_NONE) { h.Guards[i] = t->As_Target(); return; }
}

static bool Near_Area(int area, COORDINATE at, int cells) { return Distance(at, Cell_Coord(Areas[area].Cell)) <= cells * 256; }

// Any building of 'h' still standing at this place.
static bool Buildings_At(int area, HousesType h)
{
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->IsActive && !b->IsInLimbo && b->Strength > 0 && b->House->Class->House == h && Near_Area(area, b->Center_Coord(), HOLD_RADIUS)) return true;
	}
	return false;
}

// Soldiers and vehicles of each side at this place.
static void Count_At(int area, int count[2])
{
	count[0] = count[1] = 0;
	for (int i = 0; i < Infantry.Count() + Units.Count(); i++) {
		FootClass * f = Npc(i < Infantry.Count() ? (TechnoClass *)Infantry.Ptr(i) : (TechnoClass *)Units.Ptr(i - Infantry.Count()));
		if (f != NULL && Near_Area(area, f->Center_Coord(), HOLD_RADIUS)) count[Side_Index(f->House->Class->House)]++;
	}
}

static void Order_Move(FootClass * f, CELL to)
{
	f->Assign_Target(TARGET_NONE);
	f->Assign_Destination(::As_Target(to));
	f->Assign_Mission(MISSION_MOVE);
	f->Commence();
}

static void Order_Attack(FootClass * f, TechnoClass * enemy)
{
	f->Assign_Target(enemy->As_Target());
	f->Assign_Mission(MISSION_ATTACK);
	f->Commence();
}

static void War_Clear(void)
{
	memset(Holds, 0, sizeof(Holds));
	for (int a = 0; a < MAX_AREAS; a++) Holds[a].Holder = HOUSE_NONE;
	for (int s = 0; s < 2; s++) { Retakes[s].Area = -1; memset(Retakes[s].Squad, 0, sizeof(Retakes[s].Squad)); }
}

// At the start: whoever stands at each place is its garrison.
static void War_Start(void)
{
	War_Clear();
	for (int i = 0; i < Infantry.Count() + Units.Count(); i++) {
		FootClass * f = Npc(i < Infantry.Count() ? (TechnoClass *)Infantry.Ptr(i) : (TechnoClass *)Units.Ptr(i - Infantry.Count()));
		if (f == NULL) continue;
		int best = -1, bestd = HOLD_RADIUS * 256 + 1;
		for (int a = 0; a < AreaCount; a++) {
			int d = Distance(f->Center_Coord(), Cell_Coord(Areas[a].Cell));
			if (d < bestd) { bestd = d; best = a; }
		}
		if (best < 0) continue;
		Hold & h = Holds[best];
		HousesType side = f->House->Class->House;
		if (h.Holder == HOUSE_NONE) h.Holder = Warring(Areas[best].Owner) ? Areas[best].Owner : side;
		if (side != h.Holder || h.Size >= MAX_HELD) continue;
		Add_Guard(h, f);
		h.Size++;
	}
	for (int a = 0; a < AreaCount; a++) {
		Hold & h = Holds[a];
		if (h.Holder == HOUSE_NONE && Warring(Areas[a].Owner)) h.Holder = Areas[a].Owner;	// buildings only
		h.Taken = h.Holder != HOUSE_NONE;
		if (Contested(a) && Warring(h.Holder)) Areas[a].Owner = h.Holder;
	}
	NextRefill = Frame + Tune.RefillEvery;
	NextRetake = Frame + Tune.RetakeEvery;
	NextHoldCheck = NextEngage = NextDraw = 0;
}

static void Announce(int area, char const * text)
{
	Tell(text, 4);
	Ping(Cell_Coord(Areas[area].Cell));
}

// Places lose their holder when the last of its garrison and buildings there are gone.
static void Check_Holds(void)
{
	for (int a = 0; a < AreaCount; a++) {
		Hold & h = Holds[a];
		if (!Warring(h.Holder) || Areas[a].Kind == AREA_BASE) continue;
		if (Guards_Alive(h) > 0 || Buildings_At(a, h.Holder)) continue;
		HousesType lost = h.Holder;
		h.Holder = HOUSE_NONE;
		if (!Contested(a)) continue;
		Areas[a].Owner = HOUSE_NEUTRAL;
		Cleared++;
		char text[96];
		sprintf(text, "%s has lost the %s.", Side_Name(lost), Areas[a].Name);
		Announce(a, text);
	}
	// A retaking squad that gets there with no enemy about takes the place and becomes its garrison.
	for (int s = 0; s < 2; s++) {
		Retake & r = Retakes[s];
		if (r.Area < 0) continue;
		HousesType side = s == 0 ? HOUSE_GOOD : HOUSE_BAD;
		Hold & h = Holds[r.Area];
		bool any = false, there = false;
		for (int i = 0; i < MAX_RETAKE; i++) {
			TechnoClass * t = Alive(r.Squad[i]);
			if (t == NULL) { r.Squad[i] = TARGET_NONE; continue; }
			any = true;
			if (Near_Area(r.Area, t->Center_Coord(), 3)) there = true;
		}
		if (!any || (h.Holder != HOUSE_NONE && h.Holder != side)) { if (!any) r.Area = -1; continue; }
		if (h.Holder == side) { r.Area = -1; continue; }
		int count[2];
		Count_At(r.Area, count);
		if (!there || count[Side_Index(Other_Side(side))] > 0) continue;
		h.Holder = side;
		h.Taken = true;
		if (h.Size < 4) h.Size = 4;
		Areas[r.Area].Owner = side;
		for (int i = 0; i < MAX_RETAKE; i++) {
			FootClass * f = (FootClass *)Alive(r.Squad[i]);
			if (f == NULL) continue;
			Add_Guard(h, f);
			f->Assign_Mission(MISSION_GUARD);
			f->Commence();
		}
		Captures++;
		char text[96];
		sprintf(text, "%s has taken the %s.", Side_Name(side), Areas[r.Area].Name);
		Announce(r.Area, text);
		r.Area = -1;
	}
}

// The nearest place a side holds (not a village) to 'cell', to send soldiers from.
static int Nearest_Held(HousesType side, CELL cell)
{
	int pick = -1, best = 1 << 30;
	for (int a = 0; a < AreaCount; a++) {
		if (Holds[a].Holder != side || Areas[a].Kind == AREA_VILLAGE) continue;
		int d = Distance(Cell_Coord(Areas[a].Cell), Cell_Coord(cell));
		if (d > 0 && d < best) { best = d; pick = a; }
	}
	return pick >= 0 ? pick : Base_Area(side);
}

static bool Commando_Near(int area, int cells)
{
	return Hero_Alive() && Near_Area(area, Body()->Center_Coord(), cells);
}

// The other side's tower stands in for a lost one: GDI builds guard towers, Nod gun turrets.
static char const * Own_Version(char const * type, HousesType side)
{
	static char const * const pairs[][2] = {{"GTWR", "GUN"}, {"ATWR", "OBLI"}, {"PYLE", "HAND"}};
	for (int i = 0; i < 3; i++) {
		if (!_stricmp(type, pairs[i][0]) || !_stricmp(type, pairs[i][1])) return pairs[i][side == HOUSE_BAD ? 1 : 0];
	}
	return type;
}

static bool Is_Defence(char const * type)
{
	static char const * const kinds[] = {"GTWR", "GUN", "ATWR", "OBLI", "SAM"};
	for (int i = 0; i < (int)(sizeof(kinds) / sizeof(kinds[0])); i++) if (!_stricmp(type, kinds[i])) return true;
	return false;
}

// Slowly: garrisons get soldiers back, cleared places get a squad sent to take them, new holders rebuild towers.
static void Refill_And_Retake(void)
{
	if (Frame >= NextRefill) {
		NextRefill = Frame + Tune.RefillEvery;
		for (int a = 0; a < AreaCount; a++) {
			Hold & h = Holds[a];
			if (!Warring(h.Holder) || Commando_Near(a, REFILL_FAR)) continue;
			// Guards that wandered off after a fight go back.
			for (int i = 0; i < MAX_HELD; i++) {
				FootClass * f = Npc(Alive(h.Guards[i]));
				if (f != NULL && f->TarCom == TARGET_NONE && f->Mission == MISSION_GUARD && !Near_Area(a, f->Center_Coord(), HOLD_RADIUS)) Order_Move(f, Near(Areas[a].Cell, 2));
			}
			if (Guards_Alive(h) < h.Size) {
				TechnoClass * t = Put(h.Holder, InfantryTypeClass::As_Reference(Soldier_Type(h.Holder)).IniName, Near(Areas[a].Cell, 2), MISSION_GUARD);
				if (t != NULL) { Add_Guard(h, t); Refilled++; }
			}
			// One lost defence put back each time.
			if (!Contested(a)) continue;
			for (int p = 0; p < PlacementCount; p++) {
				Placement const & pl = Placements[p];
				if (!Is_Defence(pl.Type) || Cell_Distance(pl.Cell, Areas[a].Cell) > HOLD_RADIUS) continue;
				if (Map[pl.Cell].Cell_Building() != NULL) continue;
				if (Put(h.Holder, Own_Version(pl.Type, h.Holder), pl.Cell, MISSION_GUARD) != NULL) { Rebuilt++; break; }
			}
		}
	}
	if (Frame >= NextRetake) {
		NextRetake = Frame + Tune.RetakeEvery;
		for (int s = 0; s < 2; s++) {
			HousesType side = s == 0 ? HOUSE_GOOD : HOUSE_BAD;
			Retake & r = Retakes[s];
			if (r.Area < 0) {
				// The cleared place nearest to anything this side holds.
				int pick = -1, best = 1 << 30;
				for (int a = 0; a < AreaCount; a++) {
					if (!Contested(a) || !Holds[a].Taken || Holds[a].Holder != HOUSE_NONE) continue;
					int from = Nearest_Held(side, Areas[a].Cell);
					if (from < 0) continue;
					int d = Distance(Cell_Coord(Areas[a].Cell), Cell_Coord(Areas[from].Cell));
					if (d < best) { best = d; pick = a; }
				}
				if (pick < 0) continue;
				int from = Nearest_Held(side, Areas[pick].Cell);
				r.Area = pick;
				int n = 0;
				for (int k = 0; k < 4; k++) {
					TechnoClass * t = Put(side, InfantryTypeClass::As_Reference(Soldier_Type(side)).IniName, Near(Areas[from].Cell, 3), MISSION_GUARD);
					if (t != NULL) r.Squad[n++] = t->As_Target();
				}
				if (Roll(1, 100) <= 40) {
					TechnoClass * t = Put(side, UnitTypeClass::As_Reference(Escort_Vehicle(side)).IniName, Near(Areas[from].Cell, 3), MISSION_GUARD);
					if (t != NULL) r.Squad[n++] = t->As_Target();
				}
				char text[96];
				sprintf(text, "%s is sending a squad from the %s to take the %s.", Side_Name(side), Areas[from].Name, Areas[pick].Name);
				Tell(text, 3);
			}
			// On their way, again after any fight on the road.
			for (int i = 0; i < MAX_RETAKE && r.Area >= 0; i++) {
				FootClass * f = Npc(Alive(r.Squad[i]));
				if (f != NULL && f->TarCom == TARGET_NONE && f->Mission != MISSION_MOVE && f->Mission != MISSION_ATTACK && !Near_Area(r.Area, f->Center_Coord(), 2)) Order_Move(f, Near(Areas[r.Area].Cell, 1));
			}
		}
	}
}

// The nearest live enemy of 'f' (soldier, vehicle or building of the other side) within 'reach' leptons.
static TechnoClass * Nearest_Enemy(FootClass * f, int reach)
{
	HousesType foe = Other_Side(f->House->Class->House);
	TechnoClass * best = NULL;
	int bestd = reach + 1;
	auto look = [&](TechnoClass * t) {
		if (t == NULL || !t->IsActive || t->IsInLimbo || t->Strength <= 0 || t->House->Class->House != foe) return;
		int d = Distance(f->Center_Coord(), t->Center_Coord());
		if (d < bestd) { bestd = d; best = t; }
	};
	for (int i = 0; i < Infantry.Count(); i++) look(Infantry.Ptr(i));
	for (int i = 0; i < Units.Count(); i++) look(Units.Ptr(i));
	for (int i = 0; i < Buildings.Count(); i++) look(Buildings.Ptr(i));
	return best;
}

// Soldiers on the move fight what they run into instead of walking past it.
static void Engage_On_The_Move(void)
{
	if (Frame < NextEngage) return;
	NextEngage = Frame + Second / 2;
	for (int i = 0; i < Infantry.Count() + Units.Count(); i++) {
		FootClass * f = Npc(i < Infantry.Count() ? (TechnoClass *)Infantry.Ptr(i) : (TechnoClass *)Units.Ptr(i - Infantry.Count()));
		if (f == NULL || f->Mission != MISSION_MOVE || f->TarCom != TARGET_NONE || !f->Is_Weapon_Equipped()) continue;
		TechnoClass * e = Nearest_Enemy(f, f->Weapon_Range(0) + 256);
		if (e != NULL) Order_Attack(f, e);
	}
}

// A shot between GDI and Nod: idle soldiers of both sides nearby join in. Called for every shot fired.
static void War_Shot(TechnoClass const * shooter, TARGET target)
{
	if (!Enabled || !Campaign || Side == HOUSE_NONE || shooter == NULL || Frame < NextDraw) return;
	HousesType hs = shooter->House->Class->House;
	if (!Warring(hs)) return;
	TechnoClass * victim = Alive(target);
	if (victim == NULL || victim->House->Class->House != Other_Side(hs)) return;
	NextDraw = Frame + Second / 3;
	COORDINATE at = victim->Center_Coord();
	int joined[2] = {0, 0};
	for (int i = 0; i < Infantry.Count() + Units.Count(); i++) {
		FootClass * f = Npc(i < Infantry.Count() ? (TechnoClass *)Infantry.Ptr(i) : (TechnoClass *)Units.Ptr(i - Infantry.Count()));
		if (f == NULL || f == shooter || f == victim || f->TarCom != TARGET_NONE || !f->Is_Weapon_Equipped()) continue;
		if (f->Mission != MISSION_GUARD && f->Mission != MISSION_GUARD_AREA && f->Mission != MISSION_MOVE) continue;
		if (Distance(f->Center_Coord(), at) > BATTLE_REACH * 256) continue;
		TARGET me = f->As_Target();
		if (Is_Officer(me) || Alerted(me)) continue;			// officers keep out of it; the alerted are after the Commando
		int s = Side_Index(f->House->Class->House);
		if (joined[s] >= 4) continue;
		HousesType mine = f->House->Class->House;
		Order_Attack(f, mine == hs ? victim : (TechnoClass *)shooter);
		joined[s]++;
		Drawn++;
	}
}

static void War_AI(void)
{
	if (Frame >= NextHoldCheck) {
		NextHoldCheck = Frame + 2 * Second;
		Check_Holds();
	}
	Refill_And_Retake();
	Engage_On_The_Move();
}

static void War_Reset(void)
{
	War_Clear();
	NextRefill = NextHoldCheck = NextRetake = NextEngage = NextDraw = 0;
	Drawn = Refilled = Captures = Rebuilt = Cleared = 0;
}
