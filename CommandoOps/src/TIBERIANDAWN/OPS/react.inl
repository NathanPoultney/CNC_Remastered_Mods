/*
** react.inl -- the war fights back, and keeps score. Included by ops.cpp inside namespace Ops, after world.inl.
**
** Noise: gunfire and explosions draw the enemy. Soldiers in earshot look for cover (a free cell with a wall, tree or
** building between them and the noise) and hold there, then close in if the Commando stays out of their reach;
** vehicles come straight at him; officers run. A big enough fight brings a reinforcement squad from the nearest place
** the enemy holds.
** Standing: your side likes you more for every enemy and contract, and less for every one of its own you kill (and
** for civilians). Low standing raises shop prices; very low and your side turns on you. Bribes at an informant help.
** Most wanted: now and then a high-value target turns up for a few minutes. Kill him in time for a big bonus.
*/

// ---------------------------------------------------------------- noise and alerts
struct Alert { TARGET Who; CELL Cover; long Until; long Since; bool Officer; };
enum { MAX_ALERTS = 48 };
static Alert Alerts[MAX_ALERTS];
static long NextGunNoise, NextReinforce;
static int AlertedCount, ReinforceCount;		// for the tests

// Is this one of the Commando's enemies (not a civilian)?
static bool Hostile(TechnoClass const * t, HouseClass * player)
{
	if (t == NULL || t->House == player) return false;
	HousesType h = t->House->Class->House;
	return h != HOUSE_NEUTRAL && !player->Is_Ally(h);
}

static bool Is_Officer(TARGET who)
{
	for (int i = 0; i < OfficerCount; i++) if (Officers[i].Who == who) return true;
	return false;
}

static bool Alerted(TARGET who)
{
	for (int i = 0; i < MAX_ALERTS; i++) if (Alerts[i].Who == who && Alerts[i].Until > Frame) return true;
	return false;
}

// A cell within three of 'f' with something solid between it and the threat.
static CELL Find_Cover(FootClass * f, COORDINATE threat)
{
	CELL here = Coord_Cell(f->Center_Coord()), best = 0;
	int best_score = 1 << 30;
	for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) {
		CELL c = XY_Cell(Cell_X(here) + dx, Cell_Y(here) + dy);
		if (!Map.In_Radar(c) || Blocks(c)) continue;
		if (c != here && f->Can_Enter_Cell(c) != MOVE_OK) continue;
		CELL shield = Adjacent_Cell(c, Dir_Facing(Direction256(Cell_Coord(c), threat)));
		if (!Map.In_Radar(shield) || !Blocks(shield)) continue;
		int score = abs(dx) + abs(dy);
		if (score < best_score) { best_score = score; best = c; }
	}
	return best;
}

static void Alert_One(FootClass * f, COORDINATE source, TARGET body)
{
	int slot = -1;
	for (int i = 0; i < MAX_ALERTS; i++) if (Alerts[i].Until <= Frame) { slot = i; break; }
	if (slot < 0) return;
	Alert & a = Alerts[slot];
	a.Who = f->As_Target();
	a.Since = Frame;
	a.Until = Frame + 30 * Second;
	a.Cover = 0;
	a.Officer = Is_Officer(a.Who);
	AlertedCount++;
	f->Assign_Target(TARGET_NONE);
	if (a.Officer) {							// officers run for it
		DirType away = Direction256(source, f->Center_Coord());
		CELL run = Coord_Cell(Coord_Move(f->Center_Coord(), away, 6 * 256));
		if (!Map.In_Radar(run)) run = Coord_Cell(Coord_Move(f->Center_Coord(), (DirType)(away + 64), 6 * 256));
		if (Map.In_Radar(run)) { f->Assign_Destination(::As_Target(run)); f->Assign_Mission(MISSION_MOVE); f->Commence(); }
		a.Until = Frame + 10 * Second;
		return;
	}
	if (f->What_Am_I() == RTTI_INFANTRY) a.Cover = Find_Cover(f, source);
	if (a.Cover != 0) {
		f->Assign_Destination(::As_Target(a.Cover));
		f->Assign_Mission(MISSION_MOVE);
	} else {
		f->Assign_Target(body);
		f->Assign_Mission(MISSION_ATTACK);
	}
	f->Commence();
}

static void Reinforce(COORDINATE spot, HouseClass * player)
{
	if (Foe == HOUSE_NONE || !Hero_Alive()) return;
	COORDINATE me = Body()->Center_Coord();
	int pick = -1, best = 1 << 30;
	for (int i = 0; i < AreaCount; i++) {
		if (Areas[i].Owner != Foe) continue;
		int d = Distance(Cell_Coord(Areas[i].Cell), spot);
		if (Distance(Cell_Coord(Areas[i].Cell), me) < 10 * 256) continue;	// not on top of him
		if (d < best) { best = d; pick = i; }
	}
	if (pick < 0) pick = Base_Area(Foe);
	if (pick < 0) return;
	TARGET body = Body()->As_Target();
	for (int k = 0; k < 4; k++) {
		TechnoClass * t = Put(Foe, InfantryTypeClass::As_Reference(Soldier_Type(Foe)).IniName, Near(Areas[pick].Cell, 2), MISSION_ATTACK);
		if (t != NULL) { t->Assign_Target(body); ((FootClass *)t)->Assign_Mission(MISSION_ATTACK); ((FootClass *)t)->Commence(); }
	}
	if (Roll(1, 100) <= 40) {
		TechnoClass * t = Put(Foe, UnitTypeClass::As_Reference(Escort_Vehicle(Foe)).IniName, Near(Areas[pick].Cell, 3), MISSION_ATTACK);
		if (t != NULL) { t->Assign_Target(body); ((FootClass *)t)->Assign_Mission(MISSION_ATTACK); ((FootClass *)t)->Commence(); }
	}
	ReinforceCount++;
	char text[96];
	sprintf(text, "%s reinforcements are coming from %s!", Side_Name(Foe), Areas[pick].Name);
	Tell(text, 4);
	Ping(Cell_Coord(Areas[pick].Cell));
}

// Something loud happened here: enemies within 'cells' come to see.
static void Noise(COORDINATE at, int cells)
{
	if (!Campaign || Side == HOUSE_NONE || !Hero_Alive() || at == 0) return;
	HouseClass * player = Player();
	if (player == NULL) return;
	TARGET body = Body()->As_Target();
	int reach = cells * 256, count = 0;
	auto hear = [&](FootClass * f) {
		if (count >= 10 || f == Hero || f->IsInLimbo || f->Strength <= 0 || !Hostile(f, player)) return;
		if (f->Mission == MISSION_SLEEP || Alerted(f->As_Target())) return;	// parked vehicles have nobody in them
		if (Distance(f->Center_Coord(), at) > reach) return;
		Alert_One(f, at, body);
		count++;
	};
	for (int i = 0; i < Infantry.Count(); i++) hear(Infantry.Ptr(i));
	for (int i = 0; i < Units.Count(); i++) hear(Units.Ptr(i));
	if (count >= 3 && Frame >= NextReinforce) {
		NextReinforce = Frame + 60 * Second;
		Reinforce(at, player);
	}
}

// Gunfire is loud but constant: it alerts at most a few times a second.
static void Gun_Noise(COORDINATE at, int cells)
{
	if (Frame < NextGunNoise) return;
	NextGunNoise = Frame + Second / 3;
	Noise(at, cells);
}

static void Alerts_AI(void)
{
	if (Frame % 5) return;
	TechnoClass * body = Hero_Alive() ? Body() : NULL;
	for (int i = 0; i < MAX_ALERTS; i++) {
		Alert & a = Alerts[i];
		if (a.Until <= Frame) continue;
		FootClass * f = (FootClass *)Alive(a.Who);
		// Gone, or the game gave his place in its lists to somebody else: never set one of the Commando's own on him.
		if (f == NULL || !Hostile(f, Player())) { a.Until = 0; continue; }
		if (a.Officer) {
			if (Frame + Second >= a.Until) { f->Assign_Mission(MISSION_GUARD); f->Commence(); a.Until = 0; }
			continue;
		}
		if (a.Cover == 0 || body == NULL) continue;
		bool there = Coord_Cell(f->Center_Coord()) == a.Cover;
		if (there && f->Mission == MISSION_MOVE) { f->Assign_Mission(MISSION_GUARD); f->Commence(); }	// hold here and shoot
		// In cover a while, and still can't reach him: go after him.
		bool distant = Distance(f->Center_Coord(), body->Center_Coord()) > f->Weapon_Range(0);
		if (Frame - a.Since > 8 * Second && (distant || !there)) {
			f->Assign_Target(body->As_Target());
			f->Assign_Mission(MISSION_ATTACK);
			f->Commence();
			a.Cover = 0;
		}
	}
}

// ---------------------------------------------------------------- standing with your side
static int Standing = 60;			// 0-100
static bool Outcast;				// your side has turned on you
static unsigned SeenSide, SeenSideBuildings, SeenCivilians, SeenFoe;
static int CiviliansKilled;

static void Standing_Sync(HouseClass * p)
{
	if (Side == HOUSE_NONE) return;
	SeenSide = p->UnitsKilled[Side];
	SeenSideBuildings = p->BuildingsKilled[Side];
	SeenCivilians = p->UnitsKilled[HOUSE_NEUTRAL] + p->BuildingsKilled[HOUSE_NEUTRAL];
	SeenFoe = p->UnitsKilled[Foe] + p->BuildingsKilled[Foe];
}

static char const * Standing_Word(void)
{
	if (Outcast) return "hostile";
	if (Standing >= 60) return "trusted";
	if (Standing >= 40) return "wary: prices +25%";
	return "angry: prices +50%";
}

static int Price(int base) { return Standing >= 60 ? base : (Standing >= 40 ? base * 5 / 4 : base * 3 / 2); }

static void Change_Standing(int by)
{
	Standing = max(0, min(100, Standing + by));
}

// Accidents happen in a firefight: one costs little, and a better mood returns by itself, a point every 20 seconds up
// to where he started.
enum { OWN_SOLDIER = 3, OWN_BUILDING = 8, CIVILIAN = 2, START_STANDING = 60 };

static void Set_Outcast(HouseClass * p, bool out)
{
	HouseClass * side_house = House_Of(Side);
	if (side_house == NULL) return;
	Outcast = out;
	if (out) { p->Make_Enemy(Side); side_house->Make_Enemy(p->Class->House); }
	else { p->Make_Ally(Side); side_house->Make_Ally(p->Class->House); }
}

// He comes back from the dead in his side's base: they call it even, rather than shoot him again on the spot.
static void Forgive(HouseClass * p)
{
	if (Side == HOUSE_NONE || !Outcast) return;
	Standing = max(Standing, 40);
	Standing_Sync(p);
	Set_Outcast(p, false);
	// Anyone already after him stands down.
	for (int i = 0; i < Infantry.Count() + Units.Count() + Buildings.Count(); i++) {
		TechnoClass * t = i < Infantry.Count() ? (TechnoClass *)Infantry.Ptr(i) : (i < Infantry.Count() + Units.Count() ? (TechnoClass *)Units.Ptr(i - Infantry.Count()) : (TechnoClass *)Buildings.Ptr(i - Infantry.Count() - Units.Count()));
		TechnoClass * aim = t->House->Class->House == Side ? Alive(t->TarCom) : NULL;
		if (aim != NULL && aim->House == p) t->Assign_Target(TARGET_NONE);
	}
	char text[96];
	sprintf(text, "%s gives you one more chance. Standing %d (%s).", Side_Name(Side), Standing, Standing_Word());
	Tell(text, 6);
}

static void Standing_AI(HouseClass * p)
{
	if (Side == HOUSE_NONE) return;
	if (!Outcast && Standing < START_STANDING && Frame % (20 * Second) == 0) Standing++;
	unsigned side = p->UnitsKilled[Side], side_b = p->BuildingsKilled[Side];
	unsigned civ = p->UnitsKilled[HOUSE_NEUTRAL] + p->BuildingsKilled[HOUSE_NEUTRAL], foe = p->UnitsKilled[Foe] + p->BuildingsKilled[Foe];
	int before = Standing;
	if (side > SeenSide) Change_Standing(-OWN_SOLDIER * (int)(side - SeenSide));
	if (side_b > SeenSideBuildings) Change_Standing(-OWN_BUILDING * (int)(side_b - SeenSideBuildings));
	if (civ > SeenCivilians) { Change_Standing(-CIVILIAN * (int)(civ - SeenCivilians)); CiviliansKilled += civ - SeenCivilians; }
	if (foe > SeenFoe) Change_Standing((int)(foe - SeenFoe));
	Standing_Sync(p);
	if (Standing < before && !Outcast) {
		char text[128];
		sprintf(text, "%s didn't like that. Standing %d (%s).%s", Side_Name(Side), Standing, Standing_Word(), Standing < 32 ? " Any more and they turn on you!" : "");
		Tell(text, 3);
	}
	HouseClass * side_house = House_Of(Side);
	if (!Outcast && Standing < 20 && side_house != NULL) {
		Set_Outcast(p, true);
		char text[128];
		sprintf(text, "%s has had enough of you. Their troops shoot on sight and their shops are shut. Bribe an informant to make peace.", Side_Name(Side));
		Tell(text, 8);
	} else if (Outcast && Standing >= 40 && side_house != NULL) {
		Set_Outcast(p, false);
		char text[96];
		sprintf(text, "%s will work with you again.", Side_Name(Side));
		Tell(text, 5);
	}
}

// ---------------------------------------------------------------- most wanted
struct WantedTarget { TARGET Who; long Until; int Reward; int Area; char Name[48]; };
static WantedTarget Wanted;
static long NextWanted;
static int WantedPaid;				// for the tests

static void Post_Wanted(void)
{
	int pool[MAX_AREAS], n = 0;
	for (int i = 0; i < AreaCount; i++) if (Areas[i].Kind != AREA_BASE) pool[n++] = i;
	if (n == 0 || Foe == HOUSE_NONE) return;
	int area = pool[Roll(0, n - 1)];
	TechnoClass * t = Put(Foe, InfantryTypeClass::As_Reference(INFANTRY_E3).IniName, Near(Areas[area].Cell, 1), MISSION_GUARD);
	if (t == NULL) return;
	Guard_Squad(Foe, Areas[area].Cell, 4, 70);
	Wanted.Who = t->As_Target();
	Wanted.Until = Clock + 3 * 60 * Second;
	Wanted.Reward = Roll(40, 60) * 100;
	Wanted.Area = area;
	sprintf(Wanted.Name, "%s %s", Ranks[Roll(2, 4)], Surnames[Roll(0, sizeof(Surnames) / sizeof(Surnames[0]) - 1)]);
	char text[160];
	sprintf(text, "MOST WANTED: %s is at %s. $%d if he's dead within three minutes!", Wanted.Name, Areas[area].Name, Wanted.Reward);
	Tell(text, 8);
	Ping_Seen(t->Center_Coord());
}

static long WantedPinged = -1;
static void Wanted_AI(HouseClass * p)
{
	if (Wanted.Who == TARGET_NONE) {
		if (Clock >= NextWanted) {
			NextWanted = Clock + Roll(4 * 60, 6 * 60) * Second;
			Post_Wanted();
		}
		return;
	}
	TechnoClass * t = Alive(Wanted.Who);
	char text[128];
	if (t == NULL) {
		p->Refund_Money(Wanted.Reward);
		Earned += Wanted.Reward;
		WantedPaid++;
		Change_Standing(5);
		sprintf(text, "%s is dead. Most wanted bonus: +$%d", Wanted.Name, Wanted.Reward);
		Tell(text, 5);
		Speak(VOX_ACCOMPLISHED, p);
		Wanted.Who = TARGET_NONE;
	} else if (Clock >= Wanted.Until) {
		sprintf(text, "%s got away. The bonus is off.", Wanted.Name);
		Tell(text, 4);
		Wanted.Who = TARGET_NONE;
	} else if ((Wanted.Until - Clock) / (15 * Second) != WantedPinged) {		// a ping every 15 seconds
		WantedPinged = (Wanted.Until - Clock) / (15 * Second);
		Ping_Seen(t->Center_Coord());
	}
}

// ---------------------------------------------------------------- the start, once a side is chosen
static void React_Start(void)
{
	HouseClass * p = Player();
	Standing = 60;
	Outcast = false;
	CiviliansKilled = 0;
	if (p != NULL) Standing_Sync(p);
	memset(Alerts, 0, sizeof(Alerts));
	NextGunNoise = NextReinforce = 0;
	memset(&Wanted, 0, sizeof(Wanted));
	Wanted.Who = TARGET_NONE;
	NextWanted = Clock + 3 * 60 * Second;
	StartFrame = Clock;
}

static void React_Reset(void)
{
	memset(Alerts, 0, sizeof(Alerts));
	NextGunNoise = NextReinforce = 0;
	AlertedCount = ReinforceCount = 0;
	Standing = 60;
	Outcast = false;
	SeenSide = SeenSideBuildings = SeenCivilians = SeenFoe = 0;
	CiviliansKilled = 0;
	memset(&Wanted, 0, sizeof(Wanted));
	Wanted.Who = TARGET_NONE;
	NextWanted = 0;
	WantedPaid = 0;
	Earned = ContractsDone = 0;
	StartFrame = 0;
}
