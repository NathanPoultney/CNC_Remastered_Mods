/*
** Tiberium Bloom director.
**
** Between blooms the map is calm. During a bloom one or more blossom trees burst: Tiberium spreads from them quickly,
** creeping toward the nearest player building, the fields thicken, and the densest cells give birth to Visceroids.
*/
#include "../FUNCTION.H"
#include <math.h>
#include "bloom.h"
#include "../../hud/hud_api.h"

namespace Bloom {

enum {
	FIRST_CALM_SECONDS = 45,
	CALM_SECONDS = 30,
	BLOOM_SECONDS = 40,
	MAX_SOURCES = 4,
	MAX_VISCEROIDS = 25,
	SOURCE_REACH = 14,				// cells around a source that count as its field
	DENSE = 9,						// OverlayData at which a cell can give birth
};

enum Phase { PHASE_CALM, PHASE_BLOOM };

static struct State {
	bool Started;
	int Phase;
	int Bloom;						// blooms so far
	long PhaseEnd;
	int SourceCount;
	CELL Sources[MAX_SOURCES];
	long NextSpread, NextBirth;
	long Spread, Births;			// totals, for the test console
} Run;

static bool Enabled;
#ifdef BLOOM_TEST
static bool God;				// test builds: the player's things never fall below full health
#endif
static int const Second = TICKS_PER_SECOND;

bool Active(void) { return Enabled; }

static void Reset_Progress(void);

void Read_Scenario(char const * ini_buffer)
{
	memset(&Run, 0, sizeof(Run));
	Reset_Progress();
	char value[16] = "";
	if (ini_buffer != NULL) WWGetPrivateProfileString("TiberiumBloom", "Version", "", value, sizeof(value), (char *)ini_buffer);
	Enabled = GameToPlay == GAME_GLYPHX_MULTIPLAYER && value[0] != 0;
}

static HouseClass * Player(void)
{
	for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
		HouseClass * house = HouseClass::As_Pointer(h);
		if (house != NULL && house->IsActive && house->IsHuman && !house->IsDefeated) return house;
	}
	return NULL;
}

static void Tell(char const * text, float seconds)
{
	HouseClass * p = Player();
	if (p != NULL) Bloom_Message(p, text, seconds);
}

static bool Is_Tiberium(CELL cell)
{
	return Map.In_Radar(cell) && Map[cell].Land_Type() == LAND_TIBERIUM;
}

static bool Is_Blossom(CELL cell)
{
	TerrainClass * t = Map[cell].Cell_Terrain();
	return t != NULL && t->Class->IsTiberiumSpawn;
}

// Where the Tiberium is drawn to: the player building closest to a source.
static CELL Target_For(CELL from)
{
	CELL best = 0;
	int bestdist = 0x7FFFFFFF;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->IsInLimbo || !b->House->IsHuman) continue;
		int d = Distance(Cell_Coord(from), b->Center_Coord());
		if (d < bestdist) { bestdist = d; best = Coord_Cell(b->Center_Coord()); }
	}
	return best;
}

static int Cells_Apart(CELL a, CELL b) { return Distance(Cell_Coord(a), Cell_Coord(b)) / 256; }

static CELL Random_Near(CELL center, int reach)
{
	int x = Cell_X(center) + Random_Pick(-reach, reach);
	int y = Cell_Y(center) + Random_Pick(-reach, reach);
	if (x < Map.MapCellX || y < Map.MapCellY || x >= Map.MapCellX + Map.MapCellWidth || y >= Map.MapCellY + Map.MapCellHeight) return 0;
	return XY_Cell(x, y);
}

static bool Can_Take_Tiberium(CellClass * cell)
{
	if (cell == NULL || cell->Cell_Object() != NULL || cell->Land_Type() != LAND_CLEAR || cell->Overlay != OVERLAY_NONE) return false;
	switch (cell->TType) {
		case TEMPLATE_BRIDGE1: case TEMPLATE_BRIDGE2: case TEMPLATE_BRIDGE3: case TEMPLATE_BRIDGE4: return false;
		default: return true;
	}
}

static void Place_Tiberium(CellClass * cell, int density)
{
	new OverlayClass((OverlayType)Random_Pick(OVERLAY_TIBERIUM1, OVERLAY_TIBERIUM12), cell->Cell_Number());
	cell->OverlayData = density;
	cell->Redraw_Objects();
	Run.Spread++;
}

static bool Has_Room(CELL cell)
{
	for (FacingType f = FACING_N; f < FACING_COUNT; f++) if (Can_Take_Tiberium(Map[cell].Adjacent_Cell(f))) return true;
	return false;
}

// One step of spread from the edge of a source's field, usually toward the target.
static void Spread_From(CELL source, CELL target)
{
	CELL best = 0;
	int bestdist = 0x7FFFFFFF;
	for (int tries = 0; tries < 24; tries++) {
		CELL c = Random_Near(source, SOURCE_REACH);
		if (c == 0 || (!Is_Tiberium(c) && !Is_Blossom(c)) || !Has_Room(c)) continue;
		int d = target != 0 ? Cells_Apart(c, target) : Random_Pick(0, 100);
		if (Random_Pick(0, 9) < 3) d = Random_Pick(0, 1000);				// some growth goes its own way
		if (d < bestdist) { bestdist = d; best = c; }
	}
	if (best == 0) best = source;
	CellClass * from = &Map[best];
	CellClass * pick = NULL;
	int pickdist = 0x7FFFFFFF;
	FacingType offset = (FacingType)Random_Pick(FACING_N, FACING_NW);
	for (FacingType f = FACING_N; f < FACING_COUNT; f++) {
		CellClass * n = from->Adjacent_Cell((FacingType)((f + offset) & 7));
		if (!Can_Take_Tiberium(n)) continue;
		int d = target != 0 ? Cells_Apart(n->Cell_Number(), target) : 0;
		if (d < pickdist) { pickdist = d; pick = n; }
	}
	if (pick != NULL) Place_Tiberium(pick, Random_Pick(1, 3));
	// The field thickens as it spreads.
	for (int i = 0; i < 3; i++) {
		CELL c = Random_Near(source, SOURCE_REACH);
		if (c != 0 && Is_Tiberium(c) && Map[c].OverlayData < 11) {
			Map[c].OverlayData++;
			Map[c].Redraw_Objects();
		}
	}
}

static int Live_Visceroids(void);
static int Live_Visceroids_Count(void)
{
	int n = 0;
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		n += *u == UNIT_VICE && !u->IsInLimbo && u->House->Class->House == HOUSE_JP;
	}
	return n;
}

static bool Birth_Near(CELL source)
{
	if (Live_Visceroids() >= MAX_VISCEROIDS) return false;
	for (int tries = 0; tries < 30; tries++) {
		CELL c = Random_Near(source, SOURCE_REACH);
		if (c == 0 || !Is_Tiberium(c) || Map[c].OverlayData < DENSE || Map[c].Cell_Object() != NULL) continue;
		UnitClass * u = new UnitClass(UNIT_VICE, HOUSE_JP);
		if (u == NULL) return false;
		if (!u->Unlimbo(Cell_Coord(c), DIR_N)) { delete u; continue; }
		u->Assign_Mission(MISSION_HUNT);
		Map[c].OverlayData -= 3;			// a birth thins the field
		Run.Births++;
		return true;
	}
	return false;
}

static int Live_Visceroids(void) { return Live_Visceroids_Count(); }

static int Source_Count(void)
{
	return min(1 + Run.Bloom / 3, (int)MAX_SOURCES);
}

static void Begin_Bloom(void)
{
	Run.Bloom++;
	Run.Phase = PHASE_BLOOM;
	Run.PhaseEnd = Frame + (BLOOM_SECONDS + 5 * min(Run.Bloom, 8)) * Second;
	Run.SourceCount = 0;
	CELL trees[64];
	int count = 0;
	for (int i = 0; i < Terrains.Count() && count < (int)(sizeof(trees) / sizeof(trees[0])); i++) {
		TerrainClass * t = Terrains.Ptr(i);
		if (t->IsActive && !t->IsInLimbo && t->Class->IsTiberiumSpawn) trees[count++] = Coord_Cell(t->Center_Coord());
	}
	for (int i = 0; i < Source_Count() && count > 0; i++) {
		int pick = Random_Pick(0, count - 1);
		Run.Sources[Run.SourceCount++] = trees[pick];
		trees[pick] = trees[--count];
	}
	char text[64];
	sprintf(text, "Bloom %d: %d blossom tree%s burst.", Run.Bloom, Run.SourceCount, Run.SourceCount == 1 ? "" : "s");
	Tell(text, 8);
	for (int i = 0; i < Run.SourceCount; i++) {
		HouseClass * p = Player();
		if (p != NULL) On_Ping(p, Cell_Coord(Run.Sources[i]));
	}
}

/*
** ---------------------------------------------------------------- XP, upgrade cards and the Commander
**
** Killing Visceroids and clearing Tiberium earn XP. Each level offers three upgrade cards on the overlay, with the game
** paused until one is picked. The Commando is the Commander: he returns after dying, and his power scorches the ground.
*/
enum Rarity { COMMON, RARE, LEGENDARY };

struct CardDef { char const * Asset; char const * Name; char const * Effect; char const * Desc; int Rare; int MaxStacks; };

enum CardType {
	CARD_CASH, CARD_REPAIR, CARD_FIRE, CARD_ARMOR, CARD_SPEED, CARD_CHEAP, CARD_ROF, CARD_SCORCH, CARD_WARNING,
	CARD_THIN, CARD_BOUNTY, CARD_HERO_RETURN, CARD_HERO_POWER, CARD_PURGE, CARD_COUNT
};

static CardDef const Cards[CARD_COUNT] = {
	{"B_CASH", "War Chest", "Instant cash, more each bloom", "A lump sum paid at once. It grows with every bloom survived.", COMMON, 0},
	{"B_REPAIR", "Field Repairs", "Everything to full health", "Every building, vehicle and soldier you own is repaired at once.", COMMON, 0},
	{"B_FIRE", "Hot Loads", "+10% firepower", "Everything you own deals more damage for the rest of the run. Stacks.", COMMON, 5},
	{"B_ARMOR", "Plating", "8% less damage taken", "Everything you own shrugs off a little more. Stacks.", COMMON, 5},
	{"B_SPEED", "Overdrive", "+10% ground speed", "Vehicles and soldiers move faster. Stacks.", COMMON, 3},
	{"B_CHEAP", "Mass Production", "8% lower costs", "Everything you build costs less. Stacks.", COMMON, 3},
	{"B_ROF", "Autoloaders", "+10% rate of fire", "Every weapon you own fires faster. Stacks.", RARE, 3},
	{"B_SCORCH", "Scorched Earth", "Burns Tiberium near your base", "Every 20 seconds, Tiberium close to your buildings burns away. More reach with each stack.", COMMON, 3},
	{"B_WARN", "Early Warning", "+10 s between blooms", "The calm between blooms lasts longer. Stacks.", COMMON, 3},
	{"B_THIN", "Thin Fields", "Blooms spread 20% slower", "Blossom trees push out less Tiberium. Stacks.", RARE, 3},
	{"B_BOUNTY", "Visceroid Bounty", "$40 per Visceroid killed", "Every Visceroid you kill pays out. Stacks.", COMMON, 3},
	{"B_RETURN", "Quick Return", "Commander returns 20 s sooner", "Your Commando comes back faster after falling. Stacks.", COMMON, 2},
	{"B_SURGE", "Power Surge", "Commander power 25% sooner", "Scorch recharges faster. Stacks.", RARE, 2},
	{"B_PURGE", "Purge", "Every Visceroid dies, fields thin", "All Visceroids on the map die, and Tiberium near your base is cleared.", LEGENDARY, 0},
};

enum { REROLL_COST = 300, BANISH_COST = 750, VISCEROID_XP = 20, HERO_RESPAWN = 60, POWER_SECONDS = 45, SCORCH_REACH = 3 };

static struct Progress {
	int Level, XP, Queued;
	int Offer[3], OfferCount, OfferSerial, Rerolls, DraftNumber;
	int Stacks[CARD_COUNT];
	bool Banished[CARD_COUNT];
	TARGET Hero;
	long HeroBack, PowerReady, NextScorch;
	long TiberiumSeen;
	long Kills, Cleared;
} Pro;

static void Reset_Progress(void)
{
	memset(&Pro, 0, sizeof(Pro));
	Pro.Hero = TARGET_NONE;
}

static int XP_Needed(void) { return 80 + 30 * Pro.Level + 6 * Pro.Level * Pro.Level; }

static void Add_XP(int amount)
{
	Pro.XP += amount;
	while (Pro.XP >= XP_Needed()) {
		Pro.XP -= XP_Needed();
		Pro.Level++;
		Pro.Queued++;
	}
}

static long Count_Tiberium(void)
{
	long n = 0;
	for (int y = 0; y < Map.MapCellHeight; y++) for (int x = 0; x < Map.MapCellWidth; x++) n += Is_Tiberium(XY_Cell(Map.MapCellX + x, Map.MapCellY + y));
	return n;
}

static int Card_Weight(int c)
{
	CardDef const & d = Cards[c];
	if (Pro.Banished[c] || (d.MaxStacks != 0 && Pro.Stacks[c] >= d.MaxStacks)) return 0;
	return d.Rare == COMMON ? 10 : (d.Rare == RARE ? 3 : 1);
}

static bool Roll_Slot(int slot)
{
	int weights[CARD_COUNT], total = 0;
	for (int c = 0; c < CARD_COUNT; c++) {
		weights[c] = Card_Weight(c);
		for (int k = 0; k < Pro.OfferCount; k++) if (k != slot && Pro.Offer[k] == c) weights[c] = 0;
		if (slot < Pro.OfferCount && Pro.Offer[slot] == c) weights[c] = 0;
		total += weights[c];
	}
	if (total == 0) return false;
	int roll = Random_Pick(0, total - 1), c = 0;
	while (roll >= weights[c]) roll -= weights[c++];
	Pro.Offer[slot] = c;
	if (slot >= Pro.OfferCount) Pro.OfferCount = slot + 1;
	return true;
}

static void Deal(void)
{
	Pro.OfferCount = 0;
	Pro.OfferSerial++;
	for (int slot = 0; slot < 3; slot++) if (!Roll_Slot(slot)) break;
}

static int Reroll_Cost(void) { return REROLL_COST * (Pro.Rerolls + 1); }

static bool Reroll(void)
{
	HouseClass * h = Player();
	if (h == NULL || Pro.OfferCount == 0 || Pro.Rerolls >= 10 || h->Available_Money() < Reroll_Cost()) return false;
	h->Spend_Money(Reroll_Cost());
	Pro.Rerolls++;
	Deal();
	return true;
}

static bool Banish(int slot)
{
	HouseClass * h = Player();
	if (h == NULL || slot < 0 || slot >= Pro.OfferCount || h->Available_Money() < BANISH_COST) return false;
	h->Spend_Money(BANISH_COST);
	Pro.Banished[Pro.Offer[slot]] = true;
	Pro.OfferSerial++;
	if (!Roll_Slot(slot)) {
		for (int k = slot; k < Pro.OfferCount - 1; k++) Pro.Offer[k] = Pro.Offer[k + 1];
		Pro.OfferCount--;
	}
	return true;
}

static void Clear_Around(CELL center, int reach)
{
	for (int y = -reach; y <= reach; y++) for (int x = -reach; x <= reach; x++) {
		int cx = Cell_X(center) + x, cy = Cell_Y(center) + y;
		if (cx < Map.MapCellX || cy < Map.MapCellY || cx >= Map.MapCellX + Map.MapCellWidth || cy >= Map.MapCellY + Map.MapCellHeight) continue;
		CELL c = XY_Cell(cx, cy);
		if (Is_Tiberium(c)) { Map[c].Reduce_Tiberium(12); Map[c].Redraw_Objects(); }
	}
}

static void Refill(TechnoClass * t) { t->Strength = t->Techno_Type_Class()->MaxStrength; t->Mark(MARK_CHANGE); }

static void Apply_Card(int c)
{
	HouseClass * h = Player();
	if (h == NULL) return;
	Pro.Stacks[c]++;
	switch (c) {
		case CARD_CASH: h->Refund_Money(750 + 150 * Run.Bloom); break;
		case CARD_REPAIR:
			for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h) Refill(Buildings.Ptr(i));
			for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h) Refill(Units.Ptr(i));
			for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->House == h) Refill(Infantry.Ptr(i));
			break;
		case CARD_FIRE: h->FirepowerBias *= 1.10f; break;
		case CARD_ARMOR: h->ArmorBias *= 0.92f; break;
		case CARD_SPEED: h->GroundspeedBias *= 1.10f; break;
		case CARD_CHEAP: h->CostBias *= 0.92f; break;
		case CARD_ROF: h->ROFBias *= 0.90f; break;		// a lower delay between shots
		case CARD_PURGE:
			for (int i = Units.Count() - 1; i >= 0; i--) {
				UnitClass * u = Units.Ptr(i);
				if (*u == UNIT_VICE && u->House->Class->House == HOUSE_JP) { int d = 10000; u->Take_Damage(d, 0, WARHEAD_FIRE, NULL); }
			}
			for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h) Clear_Around(Coord_Cell(Buildings.Ptr(i)->Center_Coord()), 4);
			break;
	}
	char text[80];
	sprintf(text, "Upgrade: %s.", Cards[c].Name);
	Tell(text, 5);
}

static bool Pick(int slot)
{
	if (slot < 0 || slot >= Pro.OfferCount) return false;
	Apply_Card(Pro.Offer[slot]);
	Pro.OfferCount = 0;
	Pro.OfferSerial++;
	return true;
}

void On_Kill(TechnoClass * victim, TechnoClass * source)
{
	if (!Enabled || victim == NULL) return;
	if (victim->What_Am_I() == RTTI_UNIT && *(UnitClass *)victim == UNIT_VICE) {
		Pro.Kills++;
		Add_XP(VISCEROID_XP);
		HouseClass * h = Player();
		if (h != NULL && Pro.Stacks[CARD_BOUNTY] > 0) h->Refund_Money(40 * Pro.Stacks[CARD_BOUNTY]);
	}
	(void)source;
}

static BuildingClass * Yard(void)
{
	HouseClass * h = Player();
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->House == h && *b == STRUCT_CONST && !b->IsInLimbo) return b;
	}
	return NULL;
}

static int Power_Cooldown(void) { return POWER_SECONDS * 100 / (100 + 33 * Pro.Stacks[CARD_HERO_POWER]); }

static void Tick_Hero(void)
{
	// However he died, the Commando is gone once the game no longer knows him.
	if (Pro.Hero != TARGET_NONE && As_Techno(Pro.Hero) == NULL) {
		Pro.Hero = TARGET_NONE;
		Pro.HeroBack = Frame + max(10, HERO_RESPAWN - 20 * Pro.Stacks[CARD_HERO_RETURN]) * Second;
		Tell("Your Commando has fallen. He returns in a minute while you hold a Construction Yard.", 6);
	}
	if (Pro.Hero != TARGET_NONE || Frame < Pro.HeroBack) return;
	BuildingClass * yard = Yard();
	HouseClass * h = Player();
	if (yard == NULL || h == NULL) return;
	InfantryClass * hero = new InfantryClass(INFANTRY_RAMBO, h->Class->House);
	if (hero == NULL) return;
	if (!Scan_Place_Object(hero, Coord_Cell(yard->Center_Coord()))) { delete hero; Pro.HeroBack = Frame + 5 * Second; return; }
	Pro.Hero = hero->As_Target();
	Pro.PowerReady = Frame + 10 * Second;
	Tell("Your Commando is ready. Press ` to Scorch the ground around him.", 6);
}

// Scorch: the ground around the Commando burns clean and nearby Visceroids take heavy damage.
static bool Use_Power(void)
{
	TechnoClass * hero = As_Techno(Pro.Hero);
	if (hero == NULL || Frame < Pro.PowerReady) return false;
	CELL at = Coord_Cell(hero->Center_Coord());
	Clear_Around(at, SCORCH_REACH);
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (*u == UNIT_VICE && Cells_Apart(Coord_Cell(u->Center_Coord()), at) <= SCORCH_REACH + 1) { int d = 400; u->Take_Damage(d, 0, WARHEAD_FIRE, hero); }
	}
	new AnimClass(ANIM_NAPALM3, hero->Center_Coord());
	Pro.PowerReady = Frame + Power_Cooldown() * Second;
	return true;
}

static void Tick_Progress(void)
{
	if (Frame % Second == 0) {
		long now = Count_Tiberium();
		if (Pro.TiberiumSeen > now) { Pro.Cleared += Pro.TiberiumSeen - now; Add_XP((int)(Pro.TiberiumSeen - now)); }
		Pro.TiberiumSeen = now;
	}
	if (Pro.Stacks[CARD_SCORCH] > 0 && Frame >= Pro.NextScorch) {
		Pro.NextScorch = Frame + 20 * Second;
		HouseClass * h = Player();
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h) Clear_Around(Coord_Cell(Buildings.Ptr(i)->Center_Coord()), 1 + Pro.Stacks[CARD_SCORCH]);
	}
	if (Pro.OfferCount == 0 && Pro.Queued > 0) {
		Pro.Queued--;
		Pro.Rerolls = 0;
		Pro.DraftNumber++;
		Deal();
	}
	Tick_Hero();
}

/*
** ---------------------------------------------------------------- overlay
*/
static Hud_Update_Proc HudUpdate;
static Hud_Poll_Proc HudPoll;
static Hud_Alive_Proc HudAlive;
static bool HudTried;
#ifdef BLOOM_TEST
static bool TestHud;
static int TestPick = -1;
#endif

static void Hud_Load(void)
{
	if (HudTried) return;
	HudTried = true;
#ifndef BLOOM_TEST
	char path[MAX_PATH];
	HMODULE self = NULL;
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Hud_Load, &self)) return;
	DWORD n = GetModuleFileNameA(self, path, sizeof(path));
	char * leaf = n > 0 && n < sizeof(path) - 40 ? strrchr(path, '\\') : NULL;
	if (leaf == NULL) return;
	strcpy(leaf + 1, "BloomHud.dll");
	HMODULE hud = LoadLibraryA(path);
	if (hud == NULL) return;
	Hud_Start_Proc start = (Hud_Start_Proc)GetProcAddress(hud, "Hud_Start");
	HudUpdate = (Hud_Update_Proc)GetProcAddress(hud, "Hud_Update");
	HudPoll = (Hud_Poll_Proc)GetProcAddress(hud, "Hud_Poll");
	HudAlive = (Hud_Alive_Proc)GetProcAddress(hud, "Hud_Alive");
	strcpy(leaf + 1, "HUD");
	if (start == NULL || HudUpdate == NULL || HudPoll == NULL || HudAlive == NULL || !start(path)) HudAlive = NULL;
#endif
}

static bool Hud_Driving(void)
{
#ifdef BLOOM_TEST
	return Enabled && TestHud;
#else
	if (!Enabled) return false;
	Hud_Load();
	return HudAlive != NULL && HudAlive() != 0;
#endif
}

static int Poll(int serial)
{
#ifdef BLOOM_TEST
	int pick = TestPick;
	TestPick = -1;
	return pick;
#else
	return HudPoll(serial);
#endif
}

static char const * const Compass[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};

static int Direction_8(CELL from, CELL to)
{
	int dx = Cell_X(to) - Cell_X(from), dy = Cell_Y(to) - Cell_Y(from);
	if (dx == 0 && dy == 0) return 0;
	double a = atan2((double)dx, (double)-dy) * 4 / 3.14159265358979;		// 0 = north, clockwise
	return ((int)floor(a + 0.5) + 8) % 8;
}

static void Hud_Send(void)
{
	if (!Hud_Driving()) return;
	static HudView v;
	memset(&v, 0, sizeof(v));
	v.Size = sizeof(v);
	v.Wave = Run.Bloom;
	v.Ants = Live_Visceroids();
	v.Level = Pro.Level + 1;
	v.XP = Pro.XP;
	v.XPNeeded = XP_Needed();
	v.Countdown = Run.Phase == PHASE_CALM ? max(0L, (Run.PhaseEnd - Frame) / Second) : -1;
	BuildingClass * yard = Yard();
	if (Run.Phase == PHASE_BLOOM && yard != NULL && Run.SourceCount > 0) {
		sprintf(v.WaveNote, "Blooming from the %s", Compass[Direction_8(Coord_Cell(yard->Center_Coord()), Run.Sources[0])]);
	}
	long cells = (long)Map.MapCellWidth * Map.MapCellHeight;
	sprintf(v.Field, "Tiberium covers %ld%%", cells ? Pro.TiberiumSeen * 100 / cells : 0);
	strcpy(v.PowerName, "Scorch");
	v.PowerSeconds = Pro.Hero == TARGET_NONE ? -1 : max(0L, (Pro.PowerReady - Frame + Second - 1) / Second);
	v.AlertDir = -1;
	HouseClass * h = Player();
	if (h != NULL) v.Credits = h->Available_Money();
	if (Pro.OfferCount > 0) {
		v.OfferSerial = Pro.OfferSerial;
		v.CardCount = Pro.OfferCount;
		strcpy(v.Title, "CHOOSE AN UPGRADE");
		v.RerollCost = Pro.Rerolls < 10 ? Reroll_Cost() : 0;
		v.BanishCost = BANISH_COST;
		for (int i = 0; i < Pro.OfferCount; i++) {
			CardDef const & d = Cards[Pro.Offer[i]];
			HudCard & c = v.Cards[i];
			strncpy(c.Asset, d.Asset, sizeof(c.Asset) - 1);
			strncpy(c.Name, d.Name, sizeof(c.Name) - 1);
			strncpy(c.Effect, d.Effect, sizeof(c.Effect) - 1);
			strncpy(c.Desc, d.Desc, sizeof(c.Desc) - 1);
			c.Rarity = d.Rare;
		}
	}
	for (int c = 0; c < CARD_COUNT && v.BuffCount < 40; c++) {
		if (Pro.Stacks[c] == 0 || c == CARD_CASH || c == CARD_REPAIR || c == CARD_PURGE) continue;
		HudBuff & b = v.Buffs[v.BuffCount++];
		strncpy(b.Asset, Cards[c].Asset, sizeof(b.Asset) - 1);
		strncpy(b.Name, Cards[c].Name, sizeof(b.Name) - 1);
		strncpy(b.Effect, Cards[c].Effect, sizeof(b.Effect) - 1);
		strncpy(b.Desc, Cards[c].Desc, sizeof(b.Desc) - 1);
		b.Rarity = Cards[c].Rare;
		b.Stacks = Pro.Stacks[c];
	}
#ifndef BLOOM_TEST
	HudUpdate(&v);
#endif
}

// True while the game should stand still for a card choice. Called every frame, before the game logic.
bool Pause_Tick(void)
{
	if (!Enabled) return false;
	Hud_Send();
	if (!Hud_Driving()) {
		// No overlay: the first card is taken so the run never stalls.
		if (Pro.OfferCount > 0) Pick(0);
		return false;
	}
	if (Pro.OfferCount > 0) {
		int pick = Poll(Pro.OfferSerial);
		if (pick == HUD_REROLL) Reroll();
		else if (pick >= HUD_BANISH && pick < HUD_BANISH + 4) Banish(pick - HUD_BANISH);
		else if (pick >= 0 && pick < Pro.OfferCount) Pick(pick);
		Hud_Send();
		return Pro.OfferCount > 0;
	}
	if (Poll(HUD_POWER_SERIAL) == HUD_POWER) Use_Power();
	return false;
}

static void Start(void)
{
	Run.Started = true;
	Run.Phase = PHASE_CALM;
	Run.PhaseEnd = Frame + FIRST_CALM_SECONDS * Second;
	// The Visceroids are everyone's enemy.
	HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
	if (jp != NULL) {
		for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
			HouseClass * other = HouseClass::As_Pointer(h);
			if (other != NULL && other->IsActive) { jp->Make_Enemy(h); other->Make_Enemy(HOUSE_JP); }
		}
	}
	Tell("The blossom trees are stirring. The first bloom comes in 45 seconds.", 10);
}

void AI(void)
{
	if (!Enabled) return;
#ifdef BLOOM_TEST
	if (God) {
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House->IsHuman) Buildings.Ptr(i)->Strength = Buildings.Ptr(i)->Class->MaxStrength;
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House->IsHuman) Units.Ptr(i)->Strength = Units.Ptr(i)->Class->MaxStrength;
		for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->House->IsHuman) Infantry.Ptr(i)->Strength = Infantry.Ptr(i)->Class->MaxStrength;
	}
#endif
	if (!Run.Started) { Start(); return; }

	Tick_Progress();
	if (Run.Phase == PHASE_CALM) {
		if (Frame >= Run.PhaseEnd) Begin_Bloom();
		return;
	}

	// Blooming: a few spreads a second from each source, more with every bloom.
	int per_second = max(1, (1 + Run.Bloom / 2) * (10 - 2 * Pro.Stacks[CARD_THIN]) / 10);
	if (Frame >= Run.NextSpread) {
		Run.NextSpread = Frame + max(1, Second / per_second);
		for (int i = 0; i < Run.SourceCount; i++) Spread_From(Run.Sources[i], Target_For(Run.Sources[i]));
	}
	if (Frame >= Run.NextBirth) {
		Run.NextBirth = Frame + max(4, 12 - Run.Bloom) * Second;
		for (int i = 0; i < Run.SourceCount; i++) Birth_Near(Run.Sources[i]);
	}
	if (Frame >= Run.PhaseEnd) {
		Run.Phase = PHASE_CALM;
		Run.PhaseEnd = Frame + (CALM_SECONDS + 10 * Pro.Stacks[CARD_WARNING]) * Second;
		Tell("The bloom fades.", 6);
	}
}

// What the game draws for a Tiberium cell. Left as the stock frame: a glow sprite is planned instead.
int Tiberium_Shape(int cell, int shape)
{
	(void)cell;
	return shape;
}

}	// namespace Bloom

/*
** ---------------------------------------------------------------- test console (test builds only)
*/
#ifdef BLOOM_TEST
using namespace Bloom;

static long Mark;

static long Tiberium_Cells(void)
{
	long n = 0;
	for (int y = 0; y < Map.MapCellHeight; y++) for (int x = 0; x < Map.MapCellWidth; x++) n += Is_Tiberium(XY_Cell(Map.MapCellX + x, Map.MapCellY + y));
	return n;
}

// Average distance, in cells, from Tiberium near the sources to their targets.
static int Front_Distance(void)
{
	long total = 0, n = 0;
	for (int i = 0; i < Run.SourceCount; i++) {
		CELL target = Target_For(Run.Sources[i]);
		if (target == 0) continue;
		int best = 0x7FFF;
		for (int y = -SOURCE_REACH; y <= SOURCE_REACH; y++) for (int x = -SOURCE_REACH; x <= SOURCE_REACH; x++) {
			int cx = Cell_X(Run.Sources[i]) + x, cy = Cell_Y(Run.Sources[i]) + y;
			if (cx < 0 || cy < 0 || cx >= MAP_CELL_W || cy >= MAP_CELL_H) continue;
			CELL c = XY_Cell(cx, cy);
			if (Is_Tiberium(c)) best = min(best, Cells_Apart(c, target));
		}
		total += best; n++;
	}
	return n ? total / n : -1;
}

extern "C" __declspec(dllexport) int __cdecl BLOOM_Test_Command(const char * cmd, int a, int b, char * out, int size)
{
	out[0] = 0;
	if (!strcmp(cmd, "state")) {
		_snprintf(out, size, "active=%d bloom=%d phase=%d sources=%d tiberium=%ld spread=%ld births=%ld vice=%d front=%d player=%d",
			Enabled, Run.Bloom, Run.Phase, Run.SourceCount, Tiberium_Cells(), Run.Spread, Run.Births, Live_Visceroids(), Front_Distance(), Player() != NULL);
		return 1;
	}
	if (!strcmp(cmd, "hud")) { TestHud = a != 0; return 1; }
	if (!strcmp(cmd, "pick")) { TestPick = a; return 1; }
	if (!strcmp(cmd, "addxp")) { Add_XP(a); return 1; }
	if (!strcmp(cmd, "expect_level")) { _snprintf(out, size, "%d xp=%d/%d", Pro.Level, Pro.XP, XP_Needed()); return Pro.Level >= a; }
	if (!strcmp(cmd, "expect_offer")) { _snprintf(out, size, "%d serial=%d", Pro.OfferCount, Pro.OfferSerial); return Pro.OfferCount == a; }
	if (!strcmp(cmd, "expect_picked")) { int n = 0; for (int c = 0; c < CARD_COUNT; c++) n += Pro.Stacks[c]; _snprintf(out, size, "%d", n); return n >= a; }
	if (!strcmp(cmd, "give")) { Apply_Card(a); return 1; }
	if (!strcmp(cmd, "cash")) { HouseClass * h = Player(); if (h) h->Refund_Money(a); return h != NULL; }
	if (!strcmp(cmd, "expect_bias")) {			// a: 0 firepower, 1 armour, 2 speed, 3 cost, 4 rate of fire; b: expected x100
		HouseClass * h = Player();
		float f = h == NULL ? 0 : (a == 0 ? h->FirepowerBias : a == 1 ? h->ArmorBias : a == 2 ? h->GroundspeedBias : a == 3 ? h->CostBias : h->ROFBias);
		_snprintf(out, size, "%.3f", f);
		return (int)(f * 100 + 0.5f) == b;
	}
	if (!strcmp(cmd, "expect_hero")) { TechnoClass * t = As_Techno(Pro.Hero); _snprintf(out, size, "%d", t != NULL); return (t != NULL) == (a != 0); }
	if (!strcmp(cmd, "killhero")) { TechnoClass * t = As_Techno(Pro.Hero); if (t) { int d = 10000; t->Take_Damage(d, 0, WARHEAD_HE, NULL); } return t != NULL; }
	if (!strcmp(cmd, "power")) { TestPick = HUD_POWER; return 1; }
	if (!strcmp(cmd, "readypower")) { Pro.PowerReady = Frame; return 1; }
	if (!strcmp(cmd, "expect_power_used")) { _snprintf(out, size, "ready in %ld", Pro.PowerReady - Frame); return Pro.PowerReady > Frame + 10 * Second; }
	if (!strcmp(cmd, "spawnvice")) {			// a Visceroid b cells east of the Commando
		TechnoClass * t = As_Techno(Pro.Hero);
		if (t == NULL) return 0;
		UnitClass * u = new UnitClass(UNIT_VICE, HOUSE_JP);
		return u != NULL && Scan_Place_Object(u, XY_Cell(Cell_X(Coord_Cell(t->Center_Coord())) + b, Cell_Y(Coord_Cell(t->Center_Coord()))));
	}
	if (!strcmp(cmd, "expect_kills")) { _snprintf(out, size, "%ld", Pro.Kills); return Pro.Kills >= a; }
	if (!strcmp(cmd, "expect_cleared")) { _snprintf(out, size, "%ld", Pro.Cleared); return Pro.Cleared >= a; }
	if (!strcmp(cmd, "expect_paused")) { return Pause_Tick() == (a != 0); }
	if (!strcmp(cmd, "god")) { God = a != 0; return 1; }
	if (!strcmp(cmd, "deploy")) {			// the player's MCV becomes a Construction Yard where it stands
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (!u->House->IsHuman || *u != UNIT_MCV) continue;
			if (u->Try_To_Deploy()) return 1;
			// The normal deploy can be blocked where the MCV stands: put the yard down nearby instead.
			CELL at = Coord_Cell(u->Center_Coord());
			HousesType owner = u->House->Class->House;
			delete u;
			for (int r = 0; r < 8; r++) for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
				BuildingClass * b = new BuildingClass(STRUCT_CONST, owner);
				if (b == NULL) return 0;
				if (b->Unlimbo(Cell_Coord(XY_Cell(Cell_X(at) + dx, Cell_Y(at) + dy)))) return 1;
				delete b;
			}
			return 0;
		}
		return 0;
	}
	if (!strcmp(cmd, "expect_yard")) {
		int n = 0;
		for (int i = 0; i < Buildings.Count(); i++) n += Buildings.Ptr(i)->House->IsHuman && *Buildings.Ptr(i) == STRUCT_CONST;
		_snprintf(out, size, "%d", n);
		return n >= a;
	}
	if (!strcmp(cmd, "expect_active")) return Enabled == (a != 0);
	if (!strcmp(cmd, "bloom")) { Run.PhaseEnd = Frame; if (Run.Phase == PHASE_BLOOM) Run.Phase = PHASE_CALM; return 1; }
	if (!strcmp(cmd, "expect_phase")) { _snprintf(out, size, "%d", Run.Phase); return Run.Phase == a; }
	if (!strcmp(cmd, "expect_sources")) { _snprintf(out, size, "%d", Run.SourceCount); return Run.SourceCount >= a; }
	if (!strcmp(cmd, "mark")) { Mark = a == 1 ? Front_Distance() : Tiberium_Cells(); _snprintf(out, size, "%ld", Mark); return 1; }
	if (!strcmp(cmd, "expect_grew")) { long n = Tiberium_Cells(); _snprintf(out, size, "%ld -> %ld", Mark, n); return n >= Mark + a; }
	if (!strcmp(cmd, "expect_closer")) { int d = Front_Distance(); _snprintf(out, size, "%ld -> %d", Mark, d); return d >= 0 && d <= Mark - a; }
	if (!strcmp(cmd, "expect_vice_min")) { _snprintf(out, size, "%d births=%ld", Live_Visceroids(), Run.Births); return Live_Visceroids() >= a; }
	if (!strcmp(cmd, "expect_vice_max")) { _snprintf(out, size, "%d", Live_Visceroids()); return Live_Visceroids() <= a; }
	if (!strcmp(cmd, "expect_vice_hunting")) {
		int n = 0;
		for (int i = 0; i < Units.Count(); i++) { UnitClass * u = Units.Ptr(i); n += *u == UNIT_VICE && (u->Mission == MISSION_HUNT || u->Mission == MISSION_ATTACK); }
		_snprintf(out, size, "%d", n);
		return n >= a;
	}
	if (!strcmp(cmd, "expect_jp_enemy")) {
		HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
		HouseClass * p = Player();
		return jp != NULL && p != NULL && !jp->Is_Ally(p->Class->House) && !p->Is_Ally(HOUSE_JP);
	}
	return 0;
}
#endif
