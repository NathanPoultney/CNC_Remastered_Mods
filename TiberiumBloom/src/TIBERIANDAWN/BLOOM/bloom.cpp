/*
** Tiberium Bloom director.
**
** Between blooms the map is calm. During a bloom one or more blossom trees burst: Tiberium spreads from them quickly,
** creeping toward the nearest player building, the fields thicken, and the densest cells give birth to Visceroids.
*/
#include "../FUNCTION.H"
#include "../SidebarGlyphx.h"
#include <math.h>
#include "bloom.h"
#include "../../hud/hud_api.h"

namespace Bloom {

enum {
	WALL_BITE = 6,					// damage a blocked spread does to a wall; sandbags give way faster than concrete
	SPORE_SECONDS = 10, SPORE_REACH = 4,
	FIRST_CALM_SECONDS = 45,
	CALM_SECONDS = 30,
	BLOOM_SECONDS = 40,
	MAX_SOURCES = 4,
	MAX_VISCEROIDS = 25,
	SOURCE_REACH = 14,				// cells around a source that count as its field
	DENSE = 9,						// OverlayData at which a cell can give birth
	WP_GATE_LEFT = 24, WP_GATE_RIGHT = 25,	// only on the Fortress map, which is how the mod knows it
	INVADE_STEPS = 14,				// how far past the gate Tiberium runs wild; the fields further in stay tame
	FORTRESS_REACH = 24,			// there the fields grow toward one gate, so each reaches further
};

enum Phase { PHASE_CALM, PHASE_BLOOM };
static long const NOT_SET = 0x7FFFFFFF;		// Run.PhaseEnd until the start choices are made

// By difficulty: Recruit, Veteran, Nightmare.
static int const SpreadPercent[3] = {75, 100, 130};
static int const BirthPercent[3] = {150, 100, 70};		// time between births
static int const VisceroidCap[3] = {18, 25, 32};

static struct State {
	bool Started;
	int Phase;
	int Bloom;						// blooms so far
	long PhaseEnd;
	int SourceCount;
	CELL Sources[MAX_SOURCES];
	long NextSpread, NextBirth;
	long Spread, Births;			// totals, for the test console
	long WallBites, Spores, NextSpore;
	bool WallWarned;				// told the player this bloom that walls are being eaten
	int NextCount;					// Bloom Forecast: the trees picked for the coming bloom, 0 = not yet
	CELL Next[MAX_SOURCES];
} Run;

static bool Enabled;
static unsigned long RollState = 1;

// Inclusive. Separate from the game's own random numbers, so a Daily Run's blooms and cards depend only on the date.
static int Roll(int lo, int hi)
{
	RollState ^= RollState << 13; RollState ^= RollState >> 17; RollState ^= RollState << 5;
	return hi <= lo ? lo : lo + (int)(RollState % (unsigned long)(hi - lo + 1));
}
static void Seed_Rolls(unsigned long seed) { RollState = seed * 2654435761UL + 0x9E3779B9UL; if (RollState == 0) RollState = 1; Roll(0, 1); }
static int AIRemoved;			// opponents the lobby added, sent home
#ifdef BLOOM_TEST
static bool God;				// test builds: the player's things never fall below full health
static bool TestNoXP;			// scenarios that must not level up and stop for a draft
#endif
static int const Second = TICKS_PER_SECOND;

bool Active(void) { return Enabled; }

/*
** A saved game keeps the run in the spare room the game leaves at the end of its save file.
*/
enum { STATE_MAGIC = 0x4D4F4C42, STATE_VERSION = 2 };		// "BLOM"
struct StateHeader { unsigned long Magic, Version, RunSize, ProSize; };
static void Save_Extra(unsigned char * & at);
static bool Load_Extra(unsigned char const * & at);

static bool GateKnown;				// the Fortress map's distances are worked out; see Learn_Gate
static void Reset_Progress(void);
void Match_Ended(bool ended);

void Read_Scenario(char const * ini_buffer)
{
	memset(&Run, 0, sizeof(Run));
	GateKnown = false;
	Reset_Progress();
	unsigned long seed = timeGetTime();
#ifdef BLOOM_TEST
	if (const char * fixed = getenv("BLOOM_SEED")) seed = strtoul(fixed, NULL, 10);
#endif
	Seed_Rolls(seed);
	char value[16] = "";
	if (ini_buffer != NULL) WWGetPrivateProfileString("TiberiumBloom", "Version", "", value, sizeof(value), (char *)ini_buffer);
	Enabled = GameToPlay == GAME_GLYPHX_MULTIPLAYER && value[0] != 0;
	Match_Ended(false);
}

void Save_State(unsigned char * buffer, int size)
{
	if (!Enabled) return;
	Save_Extra(buffer);
	(void)size;
}

void Load_State(unsigned char const * buffer, int size)
{
	if (size < (int)sizeof(StateHeader)) return;
	if (!Load_Extra(buffer)) return;
	GateKnown = false;
	Enabled = true;
	Match_Ended(false);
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
	int x = Cell_X(center) + Roll(-reach, reach);
	int y = Cell_Y(center) + Roll(-reach, reach);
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
	new OverlayClass((OverlayType)Roll(OVERLAY_TIBERIUM1, OVERLAY_TIBERIUM12), cell->Cell_Number());
	cell->OverlayData = density;
	cell->Redraw_Objects();
	Run.Spread++;
}

static bool Firebreak(void);
static bool Near_Wall(CELL c, int reach);

/*
** ---------------------------------------------------------------- the Fortress map
**
** One cliff line with one gate in it: the base is behind it, every blossom tree in front. Tiberium and Visceroids are
** drawn to the gate first and to the base once through it. Both distances come from the terrain alone, so they are
** worked out again after loading a saved game.
*/
static short StepsOut[MAP_CELL_TOTAL], StepsIn[MAP_CELL_TOTAL];		// from the gate, in front of it and behind it; -1: no way

static bool Fortress(void) { return Waypoint[WP_GATE_LEFT] > 0 && Waypoint[WP_GATE_RIGHT] > 0; }

static bool Open_Ground(int cell)
{
	if (cell < 0 || cell >= MAP_CELL_TOTAL || !Map.In_Radar((CELL)cell)) return false;
	CellClass & c = Map[(CELL)cell];
	if (c.TType == TEMPLATE_NONE) return true;
	TemplateTypeClass const & t = TemplateTypeClass::As_Reference(c.TType);
	LandType land = t.Land;
	for (char const * alt = t.AltIcons; alt != NULL && *alt != -1; alt++) if (*alt == c.TIcon) land = t.AltLand;
	return land != LAND_ROCK && land != LAND_WATER;
}

// Walks outwards from the gate on one side of its row, never cutting a corner.
static void Flood_From_Gate(short * dist, int first)
{
	static CELL queue[MAP_CELL_TOTAL];
	static int const step[8] = {1, -1, MAP_CELL_W, -MAP_CELL_W, MAP_CELL_W + 1, MAP_CELL_W - 1, 1 - MAP_CELL_W, -1 - MAP_CELL_W};
	int head = 0, tail = 0;
	memset(dist, -1, sizeof(short) * MAP_CELL_TOTAL);
	for (int c = Waypoint[WP_GATE_LEFT]; c <= Waypoint[WP_GATE_RIGHT]; c++) {
		dist[c] = 0;
		if (Open_Ground(c + first)) { dist[c + first] = 1; queue[tail++] = (CELL)(c + first); }
	}
	while (head < tail) {
		int c = queue[head++];
		for (int i = 0; i < 8; i++) {
			int q = c + step[i];
			if (!Open_Ground(q) || dist[q] >= 0) continue;
			if (i >= 4 && (!Open_Ground(XY_Cell(Cell_X((CELL)q), Cell_Y((CELL)c))) || !Open_Ground(XY_Cell(Cell_X((CELL)c), Cell_Y((CELL)q))))) continue;
			dist[q] = (short)(dist[c] + 1);
			queue[tail++] = (CELL)q;
		}
	}
}

static void Learn_Gate(void)
{
	if (GateKnown) return;
	GateKnown = true;
	Flood_From_Gate(StepsIn, -MAP_CELL_W);
	Flood_From_Gate(StepsOut, MAP_CELL_W);
}

// On the base's side of the cliffs. Always false on a map without them.
static bool Behind_Gate(CELL c)
{
	if (!Fortress()) return false;
	Learn_Gate();
	return StepsIn[c] > 0;
}

// Tiberium here spreads and hatches. The fields at the back of the fortress never do.
static bool Wild(CELL c) { return !Behind_Gate(c) || StepsIn[c] <= INVADE_STEPS; }

// How far Tiberium at c still has to go: to the target, or round by the gate when the cliffs are in between.
static int Way_Left(CELL c, CELL target)
{
	if (Behind_Gate(target) && !Behind_Gate(c)) return StepsOut[c] >= 0 ? 100 + StepsOut[c] : 1000;
	return Cells_Apart(c, target);
}

static CELL Gate_Cell(int dx, int dy)				// from the middle of the gate; negative dy is inside
{
	CELL left = Waypoint[WP_GATE_LEFT], right = Waypoint[WP_GATE_RIGHT];
	return XY_Cell((Cell_X(left) + Cell_X(right)) / 2 + dx, Cell_Y(left) + dy);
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
	for (int tries = 0; tries < (Fortress() ? 60 : 24); tries++) {
		CELL c = Random_Near(source, Fortress() ? FORTRESS_REACH : SOURCE_REACH);
		if (c == 0 || (!Is_Tiberium(c) && !Is_Blossom(c)) || !Has_Room(c) || !Wild(c)) continue;
		int d = target != 0 ? Way_Left(c, target) : Roll(0, 100);
		if (Roll(0, 9) < 3) d = Roll(0, 1000);				// some growth goes its own way
		if (d < bestdist) { bestdist = d; best = c; }
	}
	if (best == 0) best = source;
	CellClass * from = &Map[best];
	CellClass * pick = NULL, * wall = NULL;
	int pickdist = 0x7FFFFFFF, walldist = 0x7FFFFFFF;
	FacingType offset = (FacingType)Roll(FACING_N, FACING_NW);
	for (FacingType f = FACING_N; f < FACING_COUNT; f++) {
		CellClass * n = from->Adjacent_Cell((FacingType)((f + offset) & 7));
		if (n == NULL) continue;
		int d = target != 0 ? Way_Left(n->Cell_Number(), target) : 0;
		if (n->Overlay != OVERLAY_NONE && OverlayTypeClass::As_Reference(n->Overlay).IsWall) {
			if (d < walldist) { walldist = d; wall = n; }
			continue;
		}
		if (Can_Take_Tiberium(n) && d < pickdist && Wild(n->Cell_Number())) { pickdist = d; pick = n; }
	}
	// A wall between the field and its target is eaten rather than walked around.
	if (wall != NULL && !Firebreak() && target != 0 && walldist < pickdist && walldist < Way_Left(from->Cell_Number(), target)) {
		wall->Reduce_Wall(WALL_BITE);
		Run.WallBites++;
		if (!Run.WallWarned) {
			Run.WallWarned = true;
			Tell("The Tiberium is eating through your walls.", 6);
		}
	} else if (pick != NULL) {
		Place_Tiberium(pick, Roll(1, 3));
	}
	// The field thickens as it spreads.
	for (int i = 0; i < 3; i++) {
		CELL c = Random_Near(source, SOURCE_REACH);
		if (c != 0 && Is_Tiberium(c) && Map[c].OverlayData < 11 && Wild(c)) {
			Map[c].OverlayData++;
			Map[c].Redraw_Objects();
		}
	}
}

static void Spore_From(CELL source, CELL target)
{
	if (target == 0) return;
	CELL front = 0;
	int best = 0x7FFFFFFF;
	for (int tries = 0; tries < 40; tries++) {
		CELL c = Random_Near(source, Fortress() ? FORTRESS_REACH : SOURCE_REACH);
		if (c == 0 || !Is_Tiberium(c) || Map[c].OverlayData < 4 || Behind_Gate(c)) continue;
		int d = Way_Left(c, target);
		if (d < best) { best = d; front = c; }
	}
	if (front == 0) return;
	for (int tries = 0; tries < 20; tries++) {
		CELL c = Random_Near(front, SPORE_REACH);
		if (c == 0 || Behind_Gate(c) || Way_Left(c, target) >= best || !Can_Take_Tiberium(&Map[c])) continue;		// spores never clear the cliffs
		if (Firebreak() && Near_Wall(c, 2)) continue;
		Place_Tiberium(&Map[c], 2);
		Run.Spores++;
		return;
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

static int Difficulty_Now(void);
static HousesType Hatch_Owner(CELL c);
static void Tame(UnitClass * u);

static bool Birth_Near(CELL source)
{
	if (Live_Visceroids() >= VisceroidCap[Difficulty_Now()]) return false;
	for (int tries = 0; tries < 30; tries++) {
		CELL c = Random_Near(source, SOURCE_REACH);
		if (c == 0 || !Is_Tiberium(c) || Map[c].OverlayData < DENSE || Map[c].Cell_Object() != NULL || !Wild(c)) continue;
		HousesType owner = Hatch_Owner(c);
		UnitClass * u = new UnitClass(UNIT_VICE, owner);
		if (u == NULL) return false;
		if (!u->Unlimbo(Cell_Coord(c), DIR_N)) { delete u; continue; }
		u->Assign_Mission(MISSION_HUNT);
		if (owner != HOUSE_JP) Tame(u);
		Map[c].OverlayData -= 3;			// a birth thins the field
		Run.Births++;
		return true;
	}
	return false;
}

static int Live_Visceroids(void) { return Live_Visceroids_Count(); }

static int Source_Count(int bloom)
{
	return min(1 + bloom / 3, (int)MAX_SOURCES);
}

// The blossom trees that burst in the given bloom.
static int Pick_Sources(int bloom, CELL * out)
{
	CELL trees[64];
	int count = 0, n = 0;
	for (int i = 0; i < Terrains.Count() && count < (int)(sizeof(trees) / sizeof(trees[0])); i++) {
		TerrainClass * t = Terrains.Ptr(i);
		if (t->IsActive && !t->IsInLimbo && t->Class->IsTiberiumSpawn) trees[count++] = Coord_Cell(t->Center_Coord());
	}
	for (int i = 0; i < Source_Count(bloom) && count > 0; i++) {
		int pick = Roll(0, count - 1);
		out[n++] = trees[pick];
		trees[pick] = trees[--count];
	}
	return n;
}

// Bloom Forecast: the coming bloom's trees are chosen early and marked on the radar.
static void Forecast(void)
{
	Run.NextCount = Pick_Sources(Run.Bloom + 1, Run.Next);
	HouseClass * p = Player();
	for (int i = 0; i < Run.NextCount; i++) if (p != NULL) On_Ping(p, Cell_Coord(Run.Next[i]));
	if (Run.NextCount > 0) {
		char text[96];
		sprintf(text, "Bloom Forecast: %d blossom tree%s will burst soon. They are marked on the radar.", Run.NextCount, Run.NextCount == 1 ? "" : "s");
		Tell(text, 8);
	}
}

static void Scale_Visceroids(void);
static void On_Bloom_Begins(void);

static void Market_Bloom_Begins(void);
static void Market_Start(void);

static void Begin_Bloom(void)
{
	Run.Bloom++;
	Run.Phase = PHASE_BLOOM;
	Market_Bloom_Begins();
	Run.WallWarned = false;
	Scale_Visceroids();
	On_Bloom_Begins();
	Run.PhaseEnd = Frame + (BLOOM_SECONDS + 5 * min(Run.Bloom, 8)) * Second;
	if (Run.NextCount > 0) {				// already forecast
		Run.SourceCount = Run.NextCount;
		memcpy(Run.Sources, Run.Next, sizeof(Run.Sources));
		Run.NextCount = 0;
	} else {
		Run.SourceCount = Pick_Sources(Run.Bloom, Run.Sources);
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
enum Rarity { COMMON, RARE, LEGENDARY, COMBO = 4 };		// the overlay's numbering; 3 is its curse colour

struct CardDef { char const * Asset; char const * Name; char const * Effect; char const * Desc; int Rare; int MaxStacks; };

enum CardType {
	CARD_CASH, CARD_REPAIR, CARD_FIRE, CARD_ARMOR, CARD_SPEED, CARD_CHEAP, CARD_ROF, CARD_SCORCH, CARD_WARNING,
	CARD_THIN, CARD_BOUNTY, CARD_HERO_RETURN, CARD_HERO_POWER, CARD_PURGE,
	CARD_ION, CARD_NUKE, CARD_AIRSTRIKE, CARD_REINFORCE, CARD_ARMOR_DROP, CARD_ENGINEERS, CARD_ROCKETS, CARD_FLAMERS,
	CARD_INCOME, CARD_OVERTIME, CARD_MARKSMAN, CARD_BODY_ARMOR, CARD_STIMS, CARD_LAST_STAND, CARD_FORTRESS, CARD_WAR_MACHINE,
	CARD_MEDICS, CARD_CLEANSE, CARD_WILDFIRE, CARD_PESTICIDE, CARD_ROOT_KILLER,
	CARD_FORECAST, CARD_SEED_VAULT, CARD_TAMING, CARD_INSIDER, CARD_DEFOLIANT, CARD_ENGINEERING, CARD_RECYCLER,
	CARD_INSURANCE, CARD_RAPID, CARD_SECOND_HERO, CARD_TOXIC, CARD_FIREBREAK, CARD_CHAIN, CARD_COUNT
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
	{"B_ION", "Ion Cannon", "One free shot, ready now", "A charged Ion Cannon joins your special weapons. Fire it wherever you like.", LEGENDARY, 0},
	{"B_NUKE", "Nuclear Strike", "One free launch, ready now", "A ready nuclear missile joins your special weapons. Aim it wherever you like.", LEGENDARY, 0},
	{"B_AIR", "Airstrike", "One A-10 bombing run", "A ready airstrike joins your special weapons. Point it at a field or a pack of Visceroids.", RARE, 0},
	{"B_REINF", "Reinforcements", "Six Minigunners at your yard", "A squad of six Minigunners arrives at your Construction Yard.", COMMON, 0},
	{"B_TANKS", "Armour Drop", "Two tanks for your side", "GDI gets a Mammoth and a Medium Tank, Nod a Flame Tank and a Light Tank.", RARE, 0},
	{"B_ENGINEERS", "Engineer Team", "Two Engineers at your yard", "Two Engineers arrive at your Construction Yard. Handy for a Sample run.", COMMON, 0},
	{"B_ROCKETS", "Rocket Squad", "Four Bazooka soldiers", "Four rocket soldiers arrive at your Construction Yard.", COMMON, 0},
	{"B_FLAMERS", "Flame Squad", "Four Flamethrowers", "Four Flamethrower soldiers arrive at your Construction Yard. Fire clears Tiberium.", COMMON, 0},
	{"B_INCOME", "War Bonds", "+$3 every second", "A steady income for the rest of the run. Stacks.", COMMON, 3},
	{"B_OVERTIME", "Refinery Overtime", "+15% harvest income", "Every load your harvesters bring in pays 15% more. Stacks.", RARE, 3},
	{"B_MARKSMAN", "Marksman", "Commander +25% damage", "Your Commando's shots hit harder. Stacks.", COMMON, 3},
	{"B_BODYARMOR", "Body Armour", "Commander 25% less damage", "Your Commando shrugs off more. Stacks.", COMMON, 2},
	{"B_STIMS", "Stimulants", "Commander heals 3% a second", "Your Commando slowly heals himself. Stacks.", COMMON, 2},
	{"B_LASTSTAND", "Last Stand", "Commander survives a fatal blow", "Once each life, a hit that would kill your Commando leaves him standing. Stacks.", RARE, 2},
	{"B_FORTRESS", "Fortress", "Buildings repair themselves", "Every building you own slowly repairs itself. Stacks.", RARE, 2},
	{"B_WARMACHINE", "War Machine", "Vehicles repair themselves", "Every vehicle you own slowly repairs itself. Stacks.", RARE, 2},
	{"B_MEDICS", "Field Medics", "Soldiers heal themselves", "Every soldier you own slowly heals. Stacks.", COMMON, 2},
	{"B_CLEANSE", "Cleansing Fire", "Dead Visceroids burn the ground", "Each Visceroid killed burns away the Tiberium around it. More reach with each stack.", RARE, 2},
	{"B_WILDFIRE", "Wildfire", "Scorch reaches 2 cells further", "Your Commando's Scorch burns a wider circle. Stacks.", COMMON, 2},
	{"B_PESTICIDE", "Pesticide", "Visceroids take 12% more damage", "Every Visceroid is easier to kill. Stacks.", COMMON, 3},
	{"B_ROOTKILL", "Root Killer", "Visceroids hatch 25% slower", "Blossom fields take longer to hatch each Visceroid. Stacks.", RARE, 2},
	{"B_FORECAST", "Bloom Forecast", "See which trees burst next", "15 seconds before each bloom, the blossom trees about to burst are marked on the radar.", COMMON, 1},
	{"B_SEEDVAULT", "Seed Vault", "Cleared tree fields pay double", "Clearing a blossom tree's whole field pays $250 more and twice the XP.", COMMON, 1},
	{"B_TAMING", "Visceroid Taming", "Some hatchlings fight for you", "A Visceroid hatching within 10 cells of your buildings has a 1 in 10 chance to fight for you for 30 seconds before it dies.", LEGENDARY, 1},
	{"B_INSIDER", "Insider Trading", "Earlier rumours, +25% dividends", "Market rumours reach you 10 seconds sooner, so a crash or boom follows 30 seconds after them. Dividends pay 25% more.", RARE, 1},
	{"B_DEFOLIANT", "Defoliant Run", "An A-10 sprays a line clean", "A ready airstrike joins your special weapons. Its A-10 also sprays defoliant along a 12-cell line where you aim, clearing the Tiberium under it.", RARE, 0},
	{"B_ENGCORPS", "Engineering Corps", "Defence levels cost 25% less", "Levelling up your guard towers and other defences costs a quarter less.", COMMON, 1},
	{"B_RECYCLER", "Recycler", "Scorch pays $2 a cell", "Every Tiberium cell your Commando's Scorch burns pays $2.", COMMON, 1},
	{"B_INSURANCE", "Mutation Insurance", "The next mutation never happens", "The next time the Tiberium would mutate, it does not. Used up when it blocks one.", LEGENDARY, 1},
	{"B_RAPID", "Rapid Response", "Building repairs are free", "Repairing your buildings costs nothing.", RARE, 1},
	{"B_SECONDCMD", "Second Commando", "Another Commando joins you", "A second Commando fights for the rest of the run and returns after falling, like the first. Only the first can Scorch.", LEGENDARY, 1},
	{"B_TOXIC", "Toxic Immunity", "Soldiers ignore Tiberium", "Your soldiers take no damage walking through Tiberium.", COMMON, 1},
	{"B_FIREBREAK", "Firebreak", "Walls hold the Tiberium back", "Tiberium can no longer eat your walls, and spores cannot land within 2 cells of a wall.", COMMON, 1},
	{"B_CHAIN", "Chain Reaction", "Visceroid blasts spare your side", "Every Visceroid bursts when it dies. The blasts never hurt your units and hit other Visceroids twice as hard. Needs Pesticide and Cleansing Fire.", COMBO, 1},
};

enum { MAX_TRACKED = 48, MAX_TREES = 24, MAX_BONDS = 3 };
struct Tracked { TARGET Target; int Heat; bool Hot; int Upgrade; long Weighted, Amount; CELL Cell; };	// refineries, silos and harvesters
enum { MAX_DEFENCES = 80, DEFENCE_TOP = 3 };
struct Defence { TARGET Target; CELL Cell; char Level; };		// defences above level 1; the cell guards against a reused slot

enum { REROLL_COST = 300, BANISH_COST = 750, VISCEROID_XP = 20, HERO_RESPAWN = 60, POWER_SECONDS = 45, SCORCH_REACH = 3 };

enum { STOCKS = 5 };
struct Stock { int Price, Held, Open; long Paid; };		// Open: the price when the last bloom began; Paid: cost of the shares held

static struct Progress {
	int Level, XP, Queued;
	int Offer[4], OfferCount, OfferSerial, Rerolls, DraftNumber;
	int Stacks[CARD_COUNT];
	bool Banished[CARD_COUNT];
	TARGET Hero;
	long HeroBack, PowerReady, NextScorch;
	long TiberiumSeen;
	long Kills, Cleared;
	int OfferKind, Setup, Difficulty;		// Setup: below 2 while the start screens are up, 2 playing
	float BaseArmor, BaseFire;				// the Visceroids' multipliers after difficulty
	unsigned long DailySeed;				// today's date for a Daily Run, else 0
	long SetupSince;						// when the run began waiting for the overlay
	bool Complex;							// Complex Economy
	Tracked Track[MAX_TRACKED];
	long CapacityBonus, Spilled;
	int Mutations;							// Mutation bits
	long NearBaseSeen, BountyPaid;
	int TreeCount;
	CELL Trees[MAX_TREES];
	int TreeField[MAX_TREES];
	int Contract, ContractTarget, ContractEndBloom, ContractsWon;
	long ContractStart;
	bool ContractBroken;
	int Bonds[MAX_BONDS];					// blooms left to pay on each bond
	bool Lab;
	int LastPurity;
	Stock Stocks[STOCKS];
	long MarketProfit;
	bool MarketOpen;
	int Shock;								// a rumoured crash (-) or boom (+) for company abs(Shock)-1
	long ShockAt;
	char News[96];
	int Mission, MissionStage, MissionDir, MissionLast, MissionsWon, MissionsLost, MissionSaved;		// stage: 1 waiting for you, 2 under way
	CELL MissionCell;
	long MissionEnd, MissionNext, MissionSince;
	int MissionEndBloom;
	TARGET MissionUnits[4];
	int RareDrafts;							// drafts still owed that offer only rare and legendary cards
	bool RareOpen;							// the draft on offer is one of them
	long Seconds;							// time survived since the start screens
	bool Over;								// beaten: the summary is up
	int OverRank;							// place in the best scores, 0 = not placed
	int LastStandUsed;						// Last Stands spent in the Commando's current life
	unsigned long LastHarvested;			// harvest income seen, for Refinery Overtime
	Defence Defences[MAX_DEFENCES];
	TARGET Hero2;							// Second Commando
	long Hero2Back;
	TARGET Tamed[4];						// Visceroid Taming: who fights for you, and until when
	long TamedEnd[4];
	bool Defoliant;							// Defoliant Run: the next airstrike sprays
	CELL DefoliantCell;						// where a spraying airstrike was aimed, 0 = none
	long DefoliantSince;
} Pro;

static void Reset_Progress(void)
{
	memset(&Pro, 0, sizeof(Pro));
	Pro.Hero = Pro.Hero2 = TARGET_NONE;
	for (int i = 0; i < 4; i++) Pro.Tamed[i] = TARGET_NONE;
	Pro.Difficulty = 1;
	for (int i = 0; i < MAX_TRACKED; i++) Pro.Track[i].Target = TARGET_NONE;
	for (int i = 0; i < MAX_DEFENCES; i++) Pro.Defences[i].Target = TARGET_NONE;
}

static int XPPercent_Of(int d);

static int XP_Needed(void) { return 80 + 30 * Pro.Level + 6 * Pro.Level * Pro.Level; }

static void Add_XP(int amount)
{
#ifdef BLOOM_TEST
	if (TestNoXP) return;
#endif
	Pro.XP += amount * XPPercent_Of(Pro.Difficulty) / 100;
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
	if (Pro.RareOpen && d.Rare == COMMON) return 0;
	HouseClass * h = Player();
	if (h != NULL && ((c == CARD_ION && h->IonCannon.Is_Present()) || (c == CARD_NUKE && h->NukeStrike.Is_Present()) || ((c == CARD_AIRSTRIKE || c == CARD_DEFOLIANT) && h->AirStrike.Is_Present()))) return 0;
	if ((c == CARD_AIRSTRIKE || c == CARD_DEFOLIANT) && Pro.Defoliant) return 0;
	if (c == CARD_INSURANCE && Pro.Mutations == 7) return 0;			// nothing left to mutate
	if (d.Rare == COMBO && (Pro.Stacks[CARD_PESTICIDE] == 0 || Pro.Stacks[CARD_CLEANSE] == 0)) return 0;
	return d.Rare == COMMON ? 10 : (d.Rare == LEGENDARY ? 1 : 3);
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
	int roll = Roll(0, total - 1), c = 0;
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
	if (Pro.OfferCount == 0 && Pro.RareOpen) {			// no rare cards left to offer: an ordinary draft instead
		Pro.RareOpen = false;
		for (int slot = 0; slot < 3; slot++) if (!Roll_Slot(slot)) break;
	}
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

// Burns the Tiberium in a square; returns how many cells had some.
static int Clear_Around(CELL center, int reach)
{
	int n = 0;
	for (int y = -reach; y <= reach; y++) for (int x = -reach; x <= reach; x++) {
		int cx = Cell_X(center) + x, cy = Cell_Y(center) + y;
		if (cx < Map.MapCellX || cy < Map.MapCellY || cx >= Map.MapCellX + Map.MapCellWidth || cy >= Map.MapCellY + Map.MapCellHeight) continue;
		CELL c = XY_Cell(cx, cy);
		if (Is_Tiberium(c)) { Map[c].Reduce_Tiberium(12); Map[c].Redraw_Objects(); n++; }
	}
	return n;
}

static void Refill(TechnoClass * t) { t->Strength = t->Techno_Type_Class()->MaxStrength; t->Mark(MARK_CHANGE); }

static BuildingClass * Yard(void);
static InfantryClass * Put_Soldier(InfantryType type, CELL at);
static void Put_Unit(TechnoClass * t, CELL around);
static void Scale_Visceroids(void);

// A one-time special weapon, charged and on the sidebar at once.
static void Grant_Special(HouseClass * h, SuperClass & weapon, SpecialWeaponType type)
{
	weapon.Enable(true, h == PlayerPtr, false);
	weapon.Forced_Charge(h == PlayerPtr);
	Sidebar_Glyphx_Add(RTTI_SPECIAL, type, h);
}

static void Drop_Soldiers(InfantryType type, int count)
{
	BuildingClass * yard = Yard();
	if (yard == NULL) return;
	CELL at = Coord_Cell(yard->Center_Coord());
	// The yard's surroundings fill up: look further out for room, a ring at a time.
	for (int i = 0; i < count; i++) {
		bool placed = false;
		for (int r = 0; r <= 6 && !placed; r++) for (int tries = 0; tries < 6 && !placed; tries++) {
			CELL c = r == 0 ? at : Random_Near(at, r);
			placed = c != 0 && Put_Soldier(type, c) != NULL;
		}
	}
}

static void Drop_Vehicle(UnitType type, HouseClass * h)
{
	BuildingClass * yard = Yard();
	if (yard == NULL) return;
	CELL at = Coord_Cell(yard->Center_Coord());
	for (int r = 0; r <= 6; r++) for (int tries = 0; tries < 6; tries++) {
		CELL c = r == 0 ? at : Random_Near(at, r);
		UnitClass * u = c ? new UnitClass(type, h->Class->House) : NULL;
		if (u == NULL) continue;
		if (Scan_Place_Object(u, c)) return;
		delete u;
	}
}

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
		case CARD_ION: Grant_Special(h, h->IonCannon, SPC_ION_CANNON); break;
		case CARD_NUKE: Grant_Special(h, h->NukeStrike, SPC_NUCLEAR_BOMB); break;
		case CARD_AIRSTRIKE: Grant_Special(h, h->AirStrike, SPC_AIR_STRIKE); break;
		case CARD_REINFORCE: Drop_Soldiers(INFANTRY_E1, 6); break;
		case CARD_ENGINEERS: Drop_Soldiers(INFANTRY_E7, 2); break;
		case CARD_ROCKETS: Drop_Soldiers(INFANTRY_E3, 4); break;
		case CARD_FLAMERS: Drop_Soldiers(INFANTRY_E4, 4); break;
		case CARD_ARMOR_DROP:
			if (h->ActLike == HOUSE_BAD) { Drop_Vehicle(UNIT_FTANK, h); Drop_Vehicle(UNIT_LTANK, h); }
			else { Drop_Vehicle(UNIT_HTANK, h); Drop_Vehicle(UNIT_MTANK, h); }
			break;
		case CARD_OVERTIME: Pro.LastHarvested = h->HarvestedCredits; break;
		case CARD_PESTICIDE: Scale_Visceroids(); break;
		case CARD_DEFOLIANT: Pro.Defoliant = true; Grant_Special(h, h->AirStrike, SPC_AIR_STRIKE); break;
		case CARD_SECOND_HERO: Pro.Hero2Back = Frame; break;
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

static bool Bursting;		// a Volatile Visceroid's death blast is going off
#ifdef BLOOM_TEST
static bool TestNoIgnore;	// scenarios check that the Visceroids would go for a harvester without Ignores
#endif

static bool Is_Visceroid(TechnoClass const * t)
{
	return t != NULL && t->What_Am_I() == RTTI_UNIT && *(UnitClass const *)t == UNIT_VICE && t->House->Class->House == HOUSE_JP;
}

// Visceroids never pick a harvester as a target and never hurt one, by attack, splash or death blast.
// attacker is NULL for damage with no source: only the Volatile blast counts then.
bool Ignores(TechnoClass const * attacker, ObjectClass const * object)
{
	if (!Enabled || object == NULL || object->What_Am_I() != RTTI_UNIT || *(UnitClass const *)object != UNIT_HARVESTER) return false;
#ifdef BLOOM_TEST
	if (TestNoIgnore) return false;
#endif
	return attacker == NULL ? Bursting : Is_Visceroid(attacker);
}

// Visceroid death blasts (Volatile Tiberium, Chain Reaction) go off on the next frame, so one can set off the next.
enum { MAX_BLASTS = 32, BLAST_DAMAGE = 60 };
static COORDINATE Blasts[MAX_BLASTS];
static int BlastCount;

static void Tick_Blasts(void)
{
	if (BlastCount == 0) return;
	COORDINATE now[MAX_BLASTS];
	int n = BlastCount;
	memcpy(now, Blasts, n * sizeof(COORDINATE));
	BlastCount = 0;
	for (int i = 0; i < n; i++) {
		bool was = Bursting;
		Bursting = true;
		if (Pro.Stacks[CARD_CHAIN] > 0) new AnimClass(ANIM_NAPALM1, now[i]);
		Explosion_Damage(now[i], BLAST_DAMAGE, NULL, WARHEAD_FIRE);
		Bursting = was;
	}
}

// Chain Reaction: a death blast spares the player's side and hits Visceroids twice as hard.
int Blast_Damage(TechnoClass const * target, TechnoClass const * source, int damage)
{
	if (!Enabled || !Bursting || source != NULL || damage <= 0 || Pro.Stacks[CARD_CHAIN] == 0) return damage;
	if (Is_Visceroid(target)) return damage * 2;
	return target->House == Player() ? 0 : damage;
}

void On_Kill(TechnoClass * victim, TechnoClass * source)
{
	if (!Enabled || victim == NULL) return;
	if (Is_Visceroid(victim)) {			// tamed ones fighting for you earn nothing
		Pro.Kills++;
		if (((Pro.Mutations & 2) || Pro.Stacks[CARD_CHAIN] > 0) && BlastCount < MAX_BLASTS) Blasts[BlastCount++] = victim->Center_Coord();	// harvesters are spared, see Ignores
		Add_XP(VISCEROID_XP);
		HouseClass * h = Player();
		if (h != NULL && Pro.Stacks[CARD_BOUNTY] > 0) h->Refund_Money(40 * Pro.Stacks[CARD_BOUNTY]);
		if (Pro.Stacks[CARD_CLEANSE] > 0) {
			Clear_Around(Coord_Cell(victim->Center_Coord()), Pro.Stacks[CARD_CLEANSE]);
			new AnimClass(ANIM_NAPALM1, victim->Center_Coord());
		}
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

static InfantryClass * Spawn_Commando(void)
{
	BuildingClass * yard = Yard();
	HouseClass * h = Player();
	if (yard == NULL || h == NULL) return NULL;
	InfantryClass * hero = new InfantryClass(INFANTRY_RAMBO, h->Class->House);
	if (hero == NULL) return NULL;
	if (!Scan_Place_Object(hero, Coord_Cell(yard->Center_Coord()))) { delete hero; return NULL; }
	return hero;
}

static long Hero_Respawn(void) { return Frame + max(10, HERO_RESPAWN - 20 * Pro.Stacks[CARD_HERO_RETURN]) * Second; }

// Second Commando: like the first, without the power.
static void Tick_Hero2(void)
{
	if (Pro.Stacks[CARD_SECOND_HERO] == 0) return;
	if (Pro.Hero2 != TARGET_NONE && As_Techno(Pro.Hero2) == NULL) {
		Pro.Hero2 = TARGET_NONE;
		Pro.Hero2Back = Hero_Respawn();
		Tell("Your second Commando has fallen. He returns in a minute while you hold a Construction Yard.", 6);
	}
	if (Pro.Hero2 != TARGET_NONE || Frame < Pro.Hero2Back) return;
	InfantryClass * hero = Spawn_Commando();
	if (hero == NULL) { Pro.Hero2Back = Frame + 5 * Second; return; }
	Pro.Hero2 = hero->As_Target();
	Tell("Your second Commando is ready.", 6);
}

static void Tick_Hero(void)
{
	Tick_Hero2();
	// However he died, the Commando is gone once the game no longer knows him.
	if (Pro.Hero != TARGET_NONE && As_Techno(Pro.Hero) == NULL) {
		Pro.Hero = TARGET_NONE;
		Pro.HeroBack = Hero_Respawn();
		Tell("Your Commando has fallen. He returns in a minute while you hold a Construction Yard.", 6);
	}
	if (Pro.Hero != TARGET_NONE || Frame < Pro.HeroBack) return;
	if (Yard() == NULL || Player() == NULL) return;
	InfantryClass * hero = Spawn_Commando();
	if (hero == NULL) { Pro.HeroBack = Frame + 5 * Second; return; }
	Pro.Hero = hero->As_Target();
	Pro.LastStandUsed = 0;
	Pro.PowerReady = Frame + 10 * Second;
	Tell("Your Commando is ready. Press ` to Scorch the ground around him.", 6);
}

// Scorch: the ground around the Commando burns clean and nearby Visceroids take heavy damage.
static bool Use_Power(void)
{
	TechnoClass * hero = As_Techno(Pro.Hero);
	if (hero == NULL || Frame < Pro.PowerReady) return false;
	CELL at = Coord_Cell(hero->Center_Coord());
	int reach = SCORCH_REACH + 2 * Pro.Stacks[CARD_WILDFIRE];
	int burned = Clear_Around(at, reach);
	HouseClass * h = Player();
	if (h != NULL && Pro.Stacks[CARD_RECYCLER] > 0 && burned > 0) h->Refund_Money(2 * burned * Pro.Stacks[CARD_RECYCLER]);
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (*u == UNIT_VICE && Cells_Apart(Coord_Cell(u->Center_Coord()), at) <= reach + 1) { int d = 400; u->Take_Damage(d, 0, WARHEAD_FIRE, hero); }
	}
	new AnimClass(ANIM_NAPALM3, hero->Center_Coord());
	Pro.PowerReady = Frame + Power_Cooldown() * Second;
	return true;
}

static void Heal(TechnoClass * t, int percent)
{
	int full = t->Techno_Type_Class()->MaxStrength;
	if (t->Strength >= full || t->Strength <= 0) return;
	t->Strength = min(full, t->Strength + max(1, full * percent / 100));
	t->Mark(MARK_CHANGE);
}

// Once a second: steady income and the self-repair cards.
static void Tick_Upkeep_Cards(void)
{
	HouseClass * h = Player();
	if (h == NULL) return;
	if (Pro.Stacks[CARD_INCOME] > 0) h->Refund_Money(3 * Pro.Stacks[CARD_INCOME]);
	if (h->HarvestedCredits > Pro.LastHarvested) {
		unsigned long gained = h->HarvestedCredits - Pro.LastHarvested;
		if (Pro.Stacks[CARD_OVERTIME] > 0) h->Refund_Money(gained * 15 * Pro.Stacks[CARD_OVERTIME] / 100);
	}
	Pro.LastHarvested = h->HarvestedCredits;
	TechnoClass * hero = As_Techno(Pro.Hero);
	if (hero != NULL && Pro.Stacks[CARD_STIMS] > 0) Heal(hero, 3 * Pro.Stacks[CARD_STIMS]);
	if (Pro.Stacks[CARD_FORTRESS] > 0 && Frame % (2 * Second) == 0) for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h) Heal(Buildings.Ptr(i), Pro.Stacks[CARD_FORTRESS]);
	if (Pro.Stacks[CARD_WAR_MACHINE] > 0) for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h) Heal(Units.Ptr(i), Pro.Stacks[CARD_WAR_MACHINE]);
	if (Pro.Stacks[CARD_MEDICS] > 0) for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->House == h) Heal(Infantry.Ptr(i), 2 * Pro.Stacks[CARD_MEDICS]);
}

static void Tick_Progress(void)
{
	if (Frame % Second == 0) {
		long now = Count_Tiberium();
		if (Pro.TiberiumSeen > now) { Pro.Cleared += Pro.TiberiumSeen - now; Add_XP((int)(Pro.TiberiumSeen - now)); }
		Pro.TiberiumSeen = now;
	}
	if (Frame % Second == 0) Tick_Upkeep_Cards();
	if (Pro.Stacks[CARD_SCORCH] > 0 && Frame >= Pro.NextScorch) {
		Pro.NextScorch = Frame + 20 * Second;
		HouseClass * h = Player();
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h) Clear_Around(Coord_Cell(Buildings.Ptr(i)->Center_Coord()), 1 + Pro.Stacks[CARD_SCORCH]);
	}
	if (Pro.OfferCount == 0 && Pro.Queued > 0) {
		Pro.Queued--;
		Pro.Rerolls = 0;
		Pro.DraftNumber++;
		Pro.RareOpen = Pro.RareDrafts > 0;
		if (Pro.RareOpen) Pro.RareDrafts--;
		Deal();
	}
	Tick_Hero();
}

/*
** ---------------------------------------------------------------- the later cards: taming, defoliant, walls, soldiers, repairs
*/
static bool Near_Base(CELL c, HouseClass * h);
static int Direction_8(CELL from, CELL to);

// Visceroid Taming: who a Visceroid hatching at c belongs to.
static HousesType Hatch_Owner(CELL c)
{
	HouseClass * h = Player();
	if (h == NULL || Pro.Stacks[CARD_TAMING] == 0) return HOUSE_JP;
	int free = -1;
	for (int i = 0; i < 4; i++) if (As_Techno(Pro.Tamed[i]) == NULL) free = i;
	if (free < 0 || !Near_Base(c, h) || Roll(0, 9) != 0) return HOUSE_JP;
	return h->Class->House;
}

static void Tame(UnitClass * u)
{
	for (int i = 0; i < 4; i++) {
		if (As_Techno(Pro.Tamed[i]) != NULL) continue;
		Pro.Tamed[i] = u->As_Target();
		Pro.TamedEnd[i] = Frame + 30 * Second;
		Tell("A tamed Visceroid hatches and fights for you for 30 seconds.", 5);
		return;
	}
}

// A tamed Visceroid's time is up: it dies where it stands.
static bool Prey_Near(CELL here, int reach)
{
	bool in = Behind_Gate(here);
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		CELL at = Coord_Cell(b->Center_Coord());
		if (!b->IsInLimbo && b->House->IsHuman && Cells_Apart(here, at) <= reach && Behind_Gate(at) == in) return true;
	}
	for (int i = 0; i < Infantry.Count(); i++) {
		InfantryClass * t = Infantry.Ptr(i);
		CELL at = Coord_Cell(t->Center_Coord());
		if (!t->IsInLimbo && t->House->IsHuman && Cells_Apart(here, at) <= reach && Behind_Gate(at) == in) return true;
	}
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		CELL at = Coord_Cell(u->Center_Coord());
		if (!u->IsInLimbo && u->House->IsHuman && *u != UNIT_HARVESTER && Cells_Apart(here, at) <= reach && Behind_Gate(at) == in) return true;
	}
	return false;
}

/*
** Fortress map: the game's path finder gives up long before it has felt its way along a cliff that size, so Visceroids
** are walked to the gate and through it a leg at a time, then hunt as they always do.
*/
static void Tick_March(void)
{
	if (!Fortress()) return;
	Learn_Gate();
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if ((Frame + i) % 45 != 0 || *u != UNIT_VICE || u->IsInLimbo || u->House->Class->House != HOUSE_JP) continue;
		CELL here = Coord_Cell(u->Center_Coord());
		CELL target = Target_For(here);
		if (StepsIn[here] > 0 || StepsOut[here] < 0 || target == 0 || !Behind_Gate(target) || Prey_Near(here, 6)) {
			if (u->Mission == MISSION_GUARD || u->Mission == MISSION_MOVE) u->Assign_Mission(MISSION_HUNT);
			continue;
		}
		CELL goal = here;
		if (StepsOut[here] <= 8) {
			goal = Map.Nearby_Location(Gate_Cell(Roll(0, 1), -4));
		} else {
			for (int leg = 0; leg < 10; leg++) {
				CELL next = goal;
				for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
					CELL q = XY_Cell(Cell_X(goal) + x, Cell_Y(goal) + y);
					if (Map.In_Radar(q) && StepsOut[q] >= 0 && StepsOut[q] < StepsOut[next]) next = q;
				}
				goal = next;
			}
			CELL open = Map.Nearby_Location(goal);
			if (open != 0 && Map.In_Radar(open) && StepsOut[open] >= 0 && StepsOut[open] < StepsOut[here]) goal = open;
		}
		u->Assign_Target(TARGET_NONE);
		u->Assign_Mission(MISSION_MOVE);
		u->Assign_Destination(::As_Target(goal));
	}
}

static void Tick_Tamed(void)
{
	for (int i = 0; i < 4; i++) {
		if (Pro.Tamed[i] == TARGET_NONE) continue;
		TechnoClass * t = As_Techno(Pro.Tamed[i]);
		if (t != NULL && Frame < Pro.TamedEnd[i]) continue;
		Pro.Tamed[i] = TARGET_NONE;
		if (t == NULL || t->IsInLimbo || t->What_Am_I() != RTTI_UNIT) continue;
		new AnimClass(ANIM_NAPALM1, t->Center_Coord());
		delete (UnitClass *)t;
	}
}

// Defoliant Run: a 12-cell line, 3 wide, through the aim point along the A-10's heading.
static int Spray(CELL at, int facing)
{
	static int const dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
	int f = facing & 7, n = 0;
	for (int k = -6; k < 6; k++) {
		int x = Cell_X(at) + dx[f] * k, y = Cell_Y(at) + dy[f] * k;
		if (x < Map.MapCellX || y < Map.MapCellY || x >= Map.MapCellX + Map.MapCellWidth || y >= Map.MapCellY + Map.MapCellHeight) continue;
		n += Clear_Around(XY_Cell(x, y), 1);
	}
	return n;
}

// The house fired an airstrike at cell: with a Defoliant Run banked, this one sprays.
void On_Air_Strike(HouseClass * house, CELL cell)
{
	if (!Enabled || house == NULL || house != Player() || !Pro.Defoliant) return;
	Pro.Defoliant = false;
	Pro.DefoliantCell = cell;
	Pro.DefoliantSince = Frame;
}

// The spray falls when an A-10 reaches the aim point, or after a minute if none gets there.
static void Tick_Defoliant(void)
{
	if (Pro.DefoliantCell == 0) return;
	HouseClass * h = Player();
	int facing = -1;
	for (int i = 0; i < Aircraft.Count() && facing < 0; i++) {
		AircraftClass * a = Aircraft.Ptr(i);
		if (a->House != h || *a != AIRCRAFT_A10 || a->IsInLimbo) continue;
		if (Cells_Apart(Coord_Cell(a->Center_Coord()), Pro.DefoliantCell) <= 2) facing = ((int)a->PrimaryFacing.Current() + 16) / 32;
	}
	if (facing < 0 && Frame - Pro.DefoliantSince < 60 * Second) return;
	if (facing < 0) {
		BuildingClass * yard = Yard();
		facing = yard != NULL ? Direction_8(Coord_Cell(yard->Center_Coord()), Pro.DefoliantCell) : 2;
	}
	int n = Spray(Pro.DefoliantCell, facing);
	Pro.DefoliantCell = 0;
	char text[64];
	sprintf(text, "Defoliant Run: %d Tiberium cells cleared.", n);
	Tell(text, 5);
}

// Firebreak: walls hold.
static bool Firebreak(void) { return Pro.Stacks[CARD_FIREBREAK] > 0; }

static bool Near_Wall(CELL c, int reach)
{
	for (int y = -reach; y <= reach; y++) for (int x = -reach; x <= reach; x++) {
		int cx = Cell_X(c) + x, cy = Cell_Y(c) + y;
		if (cx < Map.MapCellX || cy < Map.MapCellY || cx >= Map.MapCellX + Map.MapCellWidth || cy >= Map.MapCellY + Map.MapCellHeight) continue;
		CellClass & cell = Map[XY_Cell(cx, cy)];
		if (cell.Overlay != OVERLAY_NONE && OverlayTypeClass::As_Reference(cell.Overlay).IsWall) return true;
	}
	return false;
}

// Toxic Immunity: the player's soldiers walk through Tiberium unhurt.
bool Toxic_Immune(TechnoClass const * soldier)
{
	return Enabled && soldier != NULL && Pro.Stacks[CARD_TOXIC] > 0 && soldier->House == Player();
}

// Rapid Response: the player's building repairs cost nothing.
int Repair_Cost(TechnoClass const * building, int cost)
{
	return Enabled && building != NULL && Pro.Stacks[CARD_RAPID] > 0 && building->House == Player() ? 0 : cost;
}

/*
** ---------------------------------------------------------------- start screens: the mission objective, difficulty, then economy
*/
enum Offer { OFFER_UPGRADE, OFFER_DIFFICULTY, OFFER_ECONOMY, OFFER_CONTRACT, OFFER_BRIEFING };
enum Difficulty { RECRUIT, VETERAN, NIGHTMARE };

static CardDef const Choices[6] = {
	{"B_RECRUIT", "Recruit", "Slower blooms, fewer Visceroids", "Tiberium spreads more slowly, fewer Visceroids hatch and they are weaker. 80% XP.", COMMON, 0},
	{"B_VETERAN", "Veteran", "The standard fight", "Blooms and Visceroids as intended.", COMMON, 0},
	{"B_NIGHTMARE", "Nightmare", "Faster blooms, more Visceroids", "Tiberium spreads faster, more Visceroids hatch and they hit harder. 130% XP.", COMMON, 0},
	{"B_DAILY", "Daily Run", "Same blooms and cards for everyone today", "Veteran difficulty with blooms and upgrade cards set by today's date, so everyone plays the same run.", RARE, 0},
	{"B_ORIGINAL", "Original Economy", "Classic refineries and silos", "Refineries and silos work as they always have. Economy cards and the market stay.", COMMON, 0},
	{"B_COMPLEX", "Complex Economy", "Purity, heat and building upgrades", "Purity, refinery heat, building upgrades, linked silos and overflow. Economy cards and the market stay.", COMMON, 0},
};

static int const XPPercent[3] = {80, 100, 130};
static int XPPercent_Of(int d) { return XPPercent[d]; }
static int Difficulty_Now(void) { return Pro.Difficulty; }

static void Offer_Choices(int kind)
{
	Pro.OfferKind = kind;
	Pro.OfferCount = kind == OFFER_DIFFICULTY ? 4 : kind == OFFER_BRIEFING ? 1 : 2;
	for (int i = 0; i < Pro.OfferCount; i++) Pro.Offer[i] = (kind == OFFER_DIFFICULTY ? 0 : 4) + i;
	Pro.OfferSerial++;
}

static char const BriefingText[] = "Tiberium blooms from blossom trees and spreads toward your base. Visceroids hatch from dense fields. "
	"Survive as many blooms as you can and keep the Tiberium back. You lose when your base is destroyed. "
	"Clear Tiberium and kill Visceroids to level up and pick cards.";

// The first screen of a run: what the match is about, word-wrapped into the overlay's lines.
static void Fill_Briefing(HudView & v)
{
	v.BriefingActive = 1;
	strcpy(v.Title, "MISSION OBJECTIVE");
	int const width = sizeof(v.Lines[0]) - 1;
	char const * p = BriefingText;
	while (*p && v.LineCount < 8) {
		while (*p == ' ') p++;
		int n = (int)strlen(p);
		if (n > width) {
			n = width;
			while (n > 0 && p[n] != ' ') n--;
			if (n == 0) n = width;
		}
		memcpy(v.Lines[v.LineCount], p, n);
		v.Lines[v.LineCount++][n] = 0;
		p += n;
	}
}

static void Apply_Difficulty(int d)
{
	Pro.Difficulty = d;
	HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
	if (jp != NULL && d != VETERAN) {
		jp->ArmorBias *= d == RECRUIT ? 1.3f : 0.8f;			// higher takes more damage
		jp->FirepowerBias *= d == RECRUIT ? 0.8f : 1.25f;
	}
	if (jp != NULL) { Pro.BaseArmor = jp->ArmorBias; Pro.BaseFire = jp->FirepowerBias; }
}

// Visceroids start weak and toughen with each bloom, on top of the difficulty.
static void Scale_Visceroids(void)
{
	HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
	if (jp == NULL || Pro.BaseArmor == 0) return;
	int b = Run.Bloom;
	static float const early_armor[5] = {2.2f, 2.2f, 1.8f, 1.5f, 1.25f};		// damage taken, blooms 0-4
	float armor = b < 5 ? early_armor[b] : (b < 8 ? 1.0f : max(0.5f, 1.0f - 0.04f * (b - 7)));
	float fire = b < 5 ? 0.5f + 0.125f * max(0, b - 1) : 1.0f + 0.05f * (b - 5);
	jp->ArmorBias = Pro.BaseArmor * armor * (1.0f + 0.12f * Pro.Stacks[CARD_PESTICIDE]);
	jp->FirepowerBias = Pro.BaseFire * fire;
}

static void Find_Trees(void);

static void Setup_Done(void)
{
	Pro.Setup = 2;
	Find_Trees();
	Market_Start();
	if (Pro.BaseArmor == 0) Apply_Difficulty(Pro.Difficulty);
	Scale_Visceroids();
	Run.PhaseEnd = Frame + FIRST_CALM_SECONDS * Second;
	char text[128];
	sprintf(text, "%s, %s. The blossom trees are stirring: the first bloom comes in %d seconds.",
		Pro.DailySeed ? "Daily Run" : Choices[Pro.Difficulty].Name, Pro.Complex ? "Complex Economy" : "Original Economy", (int)FIRST_CALM_SECONDS);
	Tell(text, 10);
}

// A start choice was picked: slot is the card's place in the offer.
static void Pick_Choice(int slot)
{
	int id = Pro.Offer[slot];
	Pro.OfferCount = 0;
	Pro.OfferSerial++;
	if (Pro.OfferKind == OFFER_DIFFICULTY) {
		if (id == 3) {
			// Today's date in UTC, so the run is the same everywhere.
			SYSTEMTIME now;
			GetSystemTime(&now);
			Pro.DailySeed = now.wYear * 10000UL + now.wMonth * 100UL + now.wDay;
			Seed_Rolls(Pro.DailySeed);
			id = VETERAN;
		}
		Apply_Difficulty(id);
		Offer_Choices(OFFER_ECONOMY);
		return;
	}
	Pro.Complex = id == 5;
	Pro.OfferKind = OFFER_UPGRADE;
	Setup_Done();
}

/*
** ---------------------------------------------------------------- Complex Economy: purity, heat, upgrades, silos
*/
enum { HEAT_PER_BAIL = 2, HEAT_LIMIT = 100, HEAT_SAFE = 40, OVERFLOW_PER_CELL = 50 };
enum Upgrade { UP_NONE, UP_COOLANT, UP_PURIFIER, UP_TANKS, UP_REINFORCED, UP_PRESSURISED };

static struct UpgradeDef { char const * Name; char const * Effect; int Cost; } const Upgrades[6] = {
	{"", "", 0},
	{"Coolant Loop", "Cools twice as fast", 800},
	{"Purifier", "Low-grade loads sell as standard", 1000},
	{"Storage Tanks", "+1000 storage", 600},
	{"Reinforced", "Takes half damage", 400},
	{"Pressurised", "+50% storage, bursts into Tiberium if destroyed", 500},
};


static Tracked * Track(TechnoClass const * t, bool add)
{
	TARGET target = t->As_Target();
	for (int i = 0; i < MAX_TRACKED; i++) if (Pro.Track[i].Target == target) return &Pro.Track[i];
	if (!add) return NULL;
	for (int i = 0; i < MAX_TRACKED; i++) {
		if (Pro.Track[i].Target != TARGET_NONE && As_Techno(Pro.Track[i].Target) != NULL) continue;
		memset(&Pro.Track[i], 0, sizeof(Tracked));
		Pro.Track[i].Target = target;
		Pro.Track[i].Cell = Coord_Cell(t->Center_Coord());
		return &Pro.Track[i];
	}
	return NULL;
}

// The harvester lifted `amount` steps from a cell of the given density.
void On_Harvest(TechnoClass * harvester, int density, int amount)
{
	if (!Enabled || !Pro.Complex || amount <= 0) return;
	Tracked * t = Track(harvester, true);
	if (t == NULL) return;
	t->Weighted += (long)density * amount;
	t->Amount += amount;
}

// Purity of a load: 70% for the thinnest Tiberium up to 125% for the densest.
static int Purity(Tracked const * t)
{
	if (t == NULL || t->Amount == 0) return 100;
	return 70 + (int)(t->Weighted * 5 / t->Amount);
}

// One bail of Tiberium is being paid out at a refinery.
int Refinery_Bail(BuildingClass * refinery, TechnoClass * harvester, int bail)
{
	if (!Enabled || bail <= 0) return bail;
	if (!Pro.Complex) return Pro.Lab ? bail * 110 / 100 : bail;			// the Tiberium Lab works with either economy
	Tracked * h = Track(harvester, false);
	Tracked * r = Track(refinery, true);
	int purity = Purity(h);
	if (r != NULL && r->Upgrade == UP_PURIFIER) purity = max(purity, 100);
	purity += 10 * ((Pro.Mutations & 1) != 0) + 10 * ((Pro.Mutations & 2) != 0) + 10 * ((Pro.Mutations & 4) != 0);	// mutated Tiberium is richer
	int paid = bail * purity / 100 * (Pro.Lab ? 110 : 100) / 100;
	if (r != NULL) {
		if (r->Hot) paid /= 2;
		r->Heat = min(r->Heat + HEAT_PER_BAIL, 150);
		if (r->Heat >= HEAT_LIMIT && !r->Hot) {
			r->Hot = true;			// stays hot until it is back under the safe level
			Tell("A refinery has overheated: it pays half until it cools.", 6);
		}
	}
	Pro.LastPurity = purity;
	if (harvester->Tiberium_Load() <= 0 && h != NULL) { h->Weighted = 0; h->Amount = 0; }
	return paid;
}

// Credits that did not fit in storage. Complex Economy spills them back as Tiberium around the refinery.
void Overflow(HouseClass * house, long lost)
{
	if (!Enabled || !Pro.Complex || lost <= 0 || !house->IsHuman) return;
	Pro.Spilled += lost;
	CELL at = 0;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->House == house && *b == STRUCT_REFINERY) { at = Coord_Cell(b->Center_Coord()); break; }
	}
	if (at == 0) return;
	int cells = (int)min(6L, (lost + OVERFLOW_PER_CELL - 1) / OVERFLOW_PER_CELL);
	for (int tries = 0; tries < 40 && cells > 0; tries++) {
		CELL c = Random_Near(at, 3);
		if (c != 0 && Can_Take_Tiberium(&Map[c])) { Place_Tiberium(&Map[c], 3); cells--; }
	}
}

// The Commando's sniper round barely scratches anything but infantry (1/32 against a Visceroid's hide).
// In a run his rifle hits everything as hard as it hits a man.
int Hero_Damage(TechnoClass const * target, TechnoClass const * source, WarheadType warhead, int damage)
{
	if (!Enabled || damage <= 0 || (Pro.Hero == TARGET_NONE && Pro.Hero2 == TARGET_NONE)) return damage;
	TechnoClass * hero = As_Techno(Pro.Hero), * hero2 = As_Techno(Pro.Hero2);
	if (hero == NULL && hero2 == NULL) return damage;
	if (target == hero2) return damage * 100 / (100 + 33 * Pro.Stacks[CARD_BODY_ARMOR]);
	if (target == hero) {
		damage = damage * 100 / (100 + 33 * Pro.Stacks[CARD_BODY_ARMOR]);		// 25% less per stack
		if (Pro.Stacks[CARD_LAST_STAND] > Pro.LastStandUsed) {
			int hurt = Modify_Damage(damage, warhead, target->Techno_Type_Class()->Armor, 0);
			if (hurt >= target->Strength && target->Strength > 1) {
				damage = max(0, (int)((long)damage * (target->Strength - 1) / hurt));
				Pro.LastStandUsed++;
				Tell("Last Stand: your Commando shrugs off a fatal blow.", 5);
			}
		}
		return damage;
	}
	if (source == NULL || (source != hero && source != hero2)) return damage;
	damage = damage * (100 + 25 * Pro.Stacks[CARD_MARKSMAN]) / 100;
	if (target->What_Am_I() == RTTI_INFANTRY) return damage;
	unsigned mod = Warheads[warhead].Modifier[target->Techno_Type_Class()->Armor];
	if (mod == 0 || mod >= 0x100) return damage;
	return (int)min(30000L, (long)damage * 0x100 / mod);
}

int Scale_Damage(TechnoClass const * target, int damage)
{
	if (!Enabled || !Pro.Complex || damage <= 0 || target->What_Am_I() != RTTI_BUILDING) return damage;
	Tracked * t = Track(target, false);
	return t != NULL && t->Upgrade == UP_REINFORCED ? damage / 2 : damage;
}

static bool Is_Silo(BuildingClass const * b) { return *b == STRUCT_STORAGE; }

/*
** Defences go up to level 3, one building at a time: level 2 fires faster, level 3 hits harder.
*/
static bool Is_Defence(BuildingClass const * b)
{
	return *b == STRUCT_GTOWER || *b == STRUCT_ATOWER || *b == STRUCT_OBELISK || *b == STRUCT_TURRET || *b == STRUCT_SAM;
}

static char const * Defence_Name(BuildingClass const * b)
{
	return *b == STRUCT_GTOWER ? "Guard Tower" : *b == STRUCT_ATOWER ? "Advanced Guard Tower" : *b == STRUCT_OBELISK ? "Obelisk of Light" : *b == STRUCT_TURRET ? "Gun Turret" : "SAM Site";
}

static Defence * Find_Defence(TechnoClass const * t, bool add)
{
	if (t == NULL || t->What_Am_I() != RTTI_BUILDING) return NULL;
	TARGET target = t->As_Target();
	CELL cell = Coord_Cell(t->Center_Coord());
	Defence * spare = NULL;
	for (int i = 0; i < MAX_DEFENCES; i++) {
		Defence & d = Pro.Defences[i];
		if (d.Target == target && d.Cell == cell) return &d;
		if (spare == NULL && (d.Target == TARGET_NONE || As_Techno(d.Target) == NULL)) spare = &d;
	}
	if (!add || spare == NULL) return NULL;
	spare->Target = target; spare->Cell = cell; spare->Level = 1;
	return spare;
}

static int Defence_Level(TechnoClass const * t)
{
	Defence * d = Find_Defence(t, false);
	return d != NULL ? d->Level : 1;
}

// What the next level costs: half the building's price for level 2, three quarters for level 3.
static int Level_Cost(BuildingClass const * b, int level) { return b->Class->Cost * (level == 2 ? 50 : 75) / 100 * (4 - min(Pro.Stacks[CARD_ENGINEERING], 1)) / 4; }

static char const * const LevelEffect[DEFENCE_TOP + 1] = {"", "Standard", "+50% attack speed", "+50% speed, +50% damage"};
static char const * const LevelAdds[DEFENCE_TOP + 1] = {"", "", "+50% attack speed", "+50% damage"};		// what buying the level adds

int Rearm(TechnoClass const * t, int delay)
{
	if (!Enabled || t->What_Am_I() != RTTI_BUILDING) return delay;
	return Defence_Level(t) >= 2 ? max(1, delay * 2 / 3) : delay;
}

int Defence_Damage(TechnoClass const * source, int damage)
{
	if (!Enabled || source == NULL || damage <= 0 || source->What_Am_I() != RTTI_BUILDING) return damage;
	return Defence_Level(source) >= 3 ? damage * 3 / 2 : damage;
}

static bool Buy_Level(BuildingClass * b)
{
	HouseClass * h = Player();
	if (h == NULL || b->House != h) return false;
	int level = Defence_Level(b);
	if (level >= DEFENCE_TOP) return false;
	int cost = Level_Cost(b, level + 1);
	if (h->Available_Money() < cost) return false;
	Defence * d = Find_Defence(b, true);
	if (d == NULL) { Tell("Too many upgraded defences to track another.", 5); return false; }
	h->Spend_Money(cost);
	d->Level = (char)(level + 1);
	char text[96];
	sprintf(text, "%s raised to level %d: %s.", Defence_Name(b), d->Level, LevelEffect[d->Level]);
	Tell(text, 5);
	return true;
}

static void Level_Tip(HudBuff & tip, char const * name, int level)
{
	strncpy(tip.Asset, "", sizeof(tip.Asset));
	_snprintf(tip.Name, sizeof(tip.Name) - 1, "%s", name);
	_snprintf(tip.Effect, sizeof(tip.Effect) - 1, "Level %d of %d", level, (int)DEFENCE_TOP);
	_snprintf(tip.Desc, sizeof(tip.Desc) - 1, "Now: %s.%s%s", LevelEffect[level], level < DEFENCE_TOP ? " Next: " : " Fully upgraded.", level < DEFENCE_TOP ? LevelEffect[level + 1] : "");
	tip.Rarity = level - 1;
	tip.Stacks = 1;
}

static void Fill_Defence_Shop(HudView & v, BuildingClass * b)
{
	int level = Defence_Level(b);
	char const * name = Defence_Name(b);
	_snprintf(v.ShopTitle, sizeof(v.ShopTitle) - 1, "%s", name);
	for (char * c = v.ShopTitle; *c; c++) *c = (char)toupper(*c);
	sprintf(v.ShopNote, "Level %d of %d   %s", level, (int)DEFENCE_TOP, LevelEffect[level]);
	if (level < DEFENCE_TOP) {
		sprintf(v.ShopItem[0], "Level %d: %s", level + 1, LevelAdds[level + 1]);
		v.ShopCost[0] = Level_Cost(b, level + 1);
	} else {
		strcpy(v.ShopItem[0], "Fully upgraded");
		v.ShopCost[0] = 0;
	}
	v.ShopCount = 1;
	Level_Tip(v.ShopTips[0], name, level);
}

// Extra storage from Storage Tanks, Pressurised silos and silos built next to each other.
static long Bonus_Capacity(HouseClass * h)
{
	long bonus = 0;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->House != h || b->IsInLimbo) continue;
		Tracked * t = Track(b, false);
		if (t != NULL && t->Upgrade == UP_TANKS) bonus += 1000;
		if (!Is_Silo(b)) continue;
		long base = b->Class->Capacity;
		if (t != NULL && t->Upgrade == UP_PRESSURISED) bonus += base / 2;
		int neighbours = 0;
		for (int k = 0; k < Buildings.Count() && neighbours < 2; k++) {
			BuildingClass * o = Buildings.Ptr(k);
			if (o != b && o->House == h && !o->IsInLimbo && Is_Silo(o) && Cells_Apart(Coord_Cell(o->Center_Coord()), Coord_Cell(b->Center_Coord())) <= 2) neighbours++;
		}
		bonus += base * neighbours / 10;
	}
	return bonus;
}

static void Tick_Economy(void)
{
	if (!Pro.Complex || Frame % Second != 0) return;
	HouseClass * h = Player();
	// Refineries cool down; a pressurised silo that is gone bursts.
	for (int i = 0; i < MAX_TRACKED; i++) {
		Tracked & t = Pro.Track[i];
		if (t.Target == TARGET_NONE) continue;
		TechnoClass * obj = As_Techno(t.Target);
		if (obj == NULL) {
			if (t.Upgrade == UP_PRESSURISED) {
				for (int k = 0; k < 10; k++) { CELL c = Random_Near(t.Cell, 2); if (c != 0 && Can_Take_Tiberium(&Map[c])) Place_Tiberium(&Map[c], 8); }
				Tell("A pressurised silo burst and seeded Tiberium.", 6);
			}
			t.Target = TARGET_NONE;
			continue;
		}
		if (obj->What_Am_I() != RTTI_BUILDING) continue;
		t.Heat = max(0, t.Heat - (t.Upgrade == UP_COOLANT ? 4 : 2));
		if (t.Hot && t.Heat < HEAT_SAFE) t.Hot = false;
	}
	if (h != NULL) {
		long want = Bonus_Capacity(h);
		if (want != Pro.CapacityBonus) {
			long lost = h->Adjust_Capacity((int)(want - Pro.CapacityBonus), true);
			Pro.CapacityBonus = want;
			if (lost > 0) Overflow(h, lost);
		}
	}
}

// The one refinery or silo the player has selected, if any.
static BuildingClass * Selected_Building(void)
{
	HouseClass * h = Player();
	BuildingClass * found = NULL;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->House != h || !b->Is_Selected_By_Player(h)) continue;
		if (found != NULL) return NULL;
		found = b;
	}
	return found != NULL && (*found == STRUCT_REFINERY || Is_Silo(found) || *found == STRUCT_CONST || Is_Defence(found)) ? found : NULL;
}

static int Shop_Item(BuildingClass const * b, int slot)
{
	static int const refinery[3] = {UP_COOLANT, UP_PURIFIER, UP_TANKS};
	static int const silo[3] = {UP_REINFORCED, UP_PRESSURISED, UP_NONE};
	return *b == STRUCT_REFINERY ? refinery[slot] : silo[slot];
}

static bool Buy_Investment(int slot);
static void Fill_Yard_Shop(HudView & v);

static bool Buy_Upgrade(int slot)
{
	BuildingClass * b = Selected_Building();
	HouseClass * h = Player();
	if (b != NULL && *b == STRUCT_CONST) return Buy_Investment(slot);
	if (b != NULL && Is_Defence(b)) return slot == 0 && Buy_Level(b);
	if (!Pro.Complex || b == NULL || h == NULL || slot < 0 || slot > 2) return false;
	int up = Shop_Item(b, slot);
	Tracked * t = Track(b, true);
	if (up == UP_NONE || t == NULL || t->Upgrade != UP_NONE || h->Available_Money() < Upgrades[up].Cost) return false;
	h->Spend_Money(Upgrades[up].Cost);
	t->Upgrade = up;
	char text[80];
	sprintf(text, "%s fitted.", Upgrades[up].Name);
	Tell(text, 5);
	return true;
}

static void Fill_Shop(HudView & v)
{
	BuildingClass * b = Selected_Building();
	if (b != NULL && *b == STRUCT_CONST) { Fill_Yard_Shop(v); return; }
	if (b != NULL && Is_Defence(b)) { Fill_Defence_Shop(v, b); return; }
	if (!Pro.Complex || b == NULL) return;
	Tracked * t = Track(b, false);
	bool refinery = *b == STRUCT_REFINERY;
	strcpy(v.ShopTitle, refinery ? "REFINERY" : "SILO");
	if (refinery) sprintf(v.ShopNote, "Heat %d%%%s   Purity %d%%", t ? t->Heat : 0, t && t->Hot ? " HOT" : "", Pro.LastPurity ? Pro.LastPurity : 100);
	else sprintf(v.ShopNote, "Storage %ld", (long)b->Class->Capacity);
	if (t != NULL && t->Upgrade != UP_NONE) {
		// A line of its own, not a button: a cost of 0 marks it as information.
		sprintf(v.ShopItem[0], "Fitted: %s", Upgrades[t->Upgrade].Name);
		sprintf(v.ShopItem[1], "%s", Upgrades[t->Upgrade].Effect);
		v.ShopCost[0] = v.ShopCost[1] = 0;
		v.ShopCount = 2;
		return;
	}
	for (int i = 0; i < 3; i++) {
		int up = Shop_Item(b, i);
		if (up == UP_NONE) break;
		sprintf(v.ShopItem[i], "%s: %s", Upgrades[up].Name, Upgrades[up].Effect);
		v.ShopCost[i] = Upgrades[up].Cost;
		v.ShopCount++;
	}
}

/*
** ---------------------------------------------------------------- mutations
**
** Every third bloom the Tiberium gains a trait it keeps for the rest of the run.
*/
enum Mutation { MUT_CORROSIVE = 1, MUT_VOLATILE = 2, MUT_CREEPING = 4, MUT_ALL = 7 };

static char const * Mutation_Name(int m) { return m == MUT_CORROSIVE ? "Corrosive" : m == MUT_VOLATILE ? "Volatile" : "Creeping"; }

static int Mutation_Count(void) { return ((Pro.Mutations & 1) != 0) + ((Pro.Mutations & 2) != 0) + ((Pro.Mutations & 4) != 0); }

static void Mutate(void)
{
	if (Pro.Mutations == MUT_ALL) return;
	if (Pro.Stacks[CARD_INSURANCE] > 0) {
		Pro.Stacks[CARD_INSURANCE]--;
		Tell("Mutation Insurance: the Tiberium tried to mutate and did not.", 8);
		return;
	}
	int m;
	do { m = 1 << Roll(0, 2); } while (Pro.Mutations & m);
	Pro.Mutations |= m;
	static char const * const what[8] = {"", "it now eats at buildings it touches", "Visceroids now burst when they die", "", "it now spreads faster toward your base"};
	char text[128];
	sprintf(text, "The Tiberium has mutated: %s, %s.", Mutation_Name(m), what[m]);
	Tell(text, 10);
}

// Corrosive Tiberium damages player buildings standing next to it.
static void Tick_Corrosion(void)
{
	if (!(Pro.Mutations & MUT_CORROSIVE) || Run.Phase != PHASE_BLOOM || Frame % (2 * Second) != 0) return;
	HouseClass * h = Player();
	for (int i = Buildings.Count() - 1; i >= 0; i--) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->House != h || b->IsInLimbo) continue;
		CELL c = Coord_Cell(b->Center_Coord());
		bool touching = false;
		for (int y = -2; y <= 2 && !touching; y++) for (int x = -2; x <= 2 && !touching; x++) touching = Is_Tiberium(XY_Cell(Cell_X(c) + x, Cell_Y(c) + y));
		if (touching) { int d = 6; b->Take_Damage(d, 0, WARHEAD_HE, NULL); }
	}
}

/*
** ---------------------------------------------------------------- clearing bounties
**
** Tiberium cleared close to your buildings pays a little; a blossom tree's whole field cleared pays well.
*/
enum { BOUNTY_PER_CELL = 4, BOUNTY_REACH = 10, FIELD_BOUNTY = 250, FIELD_XP = 30 };

static bool Near_Base(CELL c, HouseClass * h)
{
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->House == h && !b->IsInLimbo && Cells_Apart(Coord_Cell(b->Center_Coord()), c) <= BOUNTY_REACH) return true;
	}
	return false;
}

static void Tick_Bounties(void)
{
	if (Frame % Second != 0) return;
	HouseClass * h = Player();
	if (h == NULL) return;
	// Near the base: count once a second, pay for what has gone.
	long near_base = 0;
	for (int y = 0; y < Map.MapCellHeight; y += 1) for (int x = 0; x < Map.MapCellWidth; x++) {
		CELL c = XY_Cell(Map.MapCellX + x, Map.MapCellY + y);
		if (Is_Tiberium(c) && Near_Base(c, h)) near_base++;
	}
	if (Pro.NearBaseSeen > near_base && Pro.NearBaseSeen - near_base < 60) {			// a sudden drop is a building lost, not clearing
		long cleared = Pro.NearBaseSeen - near_base;
		h->Refund_Money(cleared * BOUNTY_PER_CELL);
		Pro.BountyPaid += cleared * BOUNTY_PER_CELL;
	}
	Pro.NearBaseSeen = near_base;
	// Blossom fields: once a field around a tree is gone, it pays out until the tree grows it back.
	for (int i = 0; i < Pro.TreeCount; i++) {
		int n = 0;
		for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) n += Is_Tiberium(XY_Cell(Cell_X(Pro.Trees[i]) + x, Cell_Y(Pro.Trees[i]) + y));
		if (n == 0 && Pro.TreeField[i] > 3) {
			int times = 1 + min(Pro.Stacks[CARD_SEED_VAULT], 1);			// Seed Vault: double
			h->Refund_Money(FIELD_BOUNTY * times);
			Pro.BountyPaid += FIELD_BOUNTY * times;
			Add_XP(FIELD_XP * times);
			char text[64];
			sprintf(text, "A blossom tree's field is cleared: $%d bounty.", FIELD_BOUNTY * times);
			Tell(text, 5);
		}
		Pro.TreeField[i] = n;
	}
}

static void Find_Trees(void)
{
	Pro.TreeCount = 0;
	for (int i = 0; i < Terrains.Count() && Pro.TreeCount < MAX_TREES; i++) {
		TerrainClass * t = Terrains.Ptr(i);
		if (t->IsActive && !t->IsInLimbo && t->Class->IsTiberiumSpawn) Pro.Trees[Pro.TreeCount++] = Coord_Cell(t->Center_Coord());
	}
}

/*
** ---------------------------------------------------------------- contracts
**
** When a bloom fades, three contracts are offered, or none. Each runs until the next bloom ends.
*/
enum ContractType { CON_NONE, CON_DELIVER, CON_CLEAR, CON_HUNT, CON_KEEP, CON_COUNT };

static CardDef const Contracts[CON_COUNT] = {
	{"B_NOCON", "No Contract", "Carry on", "Take no contract this time.", COMMON, 0},
	{"B_DELIVER", "Delivery", "Refine Tiberium worth the target", "Refine the target amount before the next bloom ends. Pays cash.", COMMON, 0},
	{"B_CLEAR", "Groundskeeper", "Clear Tiberium cells", "Clear the target number of Tiberium cells before the next bloom ends. Pays a free upgrade.", COMMON, 0},
	{"B_HUNT", "Pest Control", "Kill Visceroids", "Kill the target number of Visceroids before the next bloom ends. Pays cash.", COMMON, 0},
	{"B_KEEP", "Clean Yard", "Keep your yard clear", "No Tiberium within 6 cells of your Construction Yard until the next bloom ends. Pays a free upgrade.", RARE, 0},
};

static int Contract_Target(int type)
{
	int b = Run.Bloom;
	switch (type) {
		case CON_DELIVER: return 1200 + 300 * b;
		case CON_CLEAR: return 30 + 5 * b;
		case CON_HUNT: return 4 + b;
		default: return 0;
	}
}

static int Contract_Cash(int type) { return type == CON_DELIVER ? 600 + 200 * Run.Bloom : type == CON_HUNT ? 500 + 150 * Run.Bloom : 0; }

static long Contract_Progress(void)
{
	HouseClass * h = Player();
	switch (Pro.Contract) {
		case CON_DELIVER: return h ? (long)h->HarvestedCredits - Pro.ContractStart : 0;
		case CON_CLEAR: return Pro.Cleared - Pro.ContractStart;
		case CON_HUNT: return Pro.Kills - Pro.ContractStart;
		default: return 0;
	}
}

static int Yard_Clean_Count(void)
{
	BuildingClass * yard = Yard();
	if (yard == NULL) return 0;
	CELL c = Coord_Cell(yard->Center_Coord());
	int n = 0;
	for (int y = -6; y <= 6; y++) for (int x = -6; x <= 6; x++) n += Is_Tiberium(XY_Cell(Cell_X(c) + x, Cell_Y(c) + y));
	return n;
}

static void Offer_Contracts(void)
{
	if (Pro.OfferCount > 0) return;
	int pool[4] = {CON_DELIVER, CON_CLEAR, CON_HUNT, CON_KEEP};
	for (int i = 3; i > 0; i--) { int j = Roll(0, i); int s = pool[i]; pool[i] = pool[j]; pool[j] = s; }
	Pro.OfferKind = OFFER_CONTRACT;
	Pro.Offer[0] = pool[0]; Pro.Offer[1] = pool[1]; Pro.Offer[2] = pool[2]; Pro.Offer[3] = CON_NONE;
	Pro.OfferCount = 4;
	Pro.OfferSerial++;
}

static void Take_Contract(int type)
{
	HouseClass * h = Player();
	Pro.Contract = type;
	Pro.ContractTarget = Contract_Target(type);
	Pro.ContractBroken = false;
	Pro.ContractEndBloom = Run.Bloom + 1;
	Pro.ContractStart = type == CON_DELIVER ? (h ? (long)h->HarvestedCredits : 0) : type == CON_CLEAR ? Pro.Cleared : type == CON_HUNT ? Pro.Kills : 0;
	if (type != CON_NONE) {
		char text[96];
		sprintf(text, "Contract taken: %s.", Contracts[type].Name);
		Tell(text, 5);
	}
}

static void Pay_Contract(bool won)
{
	HouseClass * h = Player();
	int type = Pro.Contract;
	Pro.Contract = CON_NONE;
	if (!won) { Tell("Contract failed.", 5); return; }
	Pro.ContractsWon++;
	if (Contract_Cash(type) > 0 && h != NULL) {
		h->Refund_Money(Contract_Cash(type));
		char text[64];
		sprintf(text, "Contract complete: $%d.", Contract_Cash(type));
		Tell(text, 6);
	} else {
		Pro.Queued++;
		Tell("Contract complete: a free upgrade.", 6);
	}
}

static void Tick_Contract(void)
{
	if (Pro.Contract == CON_NONE || Frame % Second != 0) return;
	if (Pro.Contract == CON_KEEP) {
		if (Yard_Clean_Count() > 0) { Pro.ContractBroken = true; Pay_Contract(false); return; }
	} else if (Contract_Progress() >= Pro.ContractTarget) {
		Pay_Contract(true);
		return;
	}
	// Ends with the bloom after the one it was taken before.
	if (Run.Bloom >= Pro.ContractEndBloom && Run.Phase == PHASE_CALM) Pay_Contract(Pro.Contract == CON_KEEP);
}

static void Contract_Line(char * out, int size)
{
	if (Pro.Contract == CON_NONE) return;
	if (Pro.Contract == CON_KEEP) _snprintf(out, size, "Contract: keep your yard clear");
	else _snprintf(out, size, "Contract: %s %ld / %d", Contracts[Pro.Contract].Name, min(Contract_Progress(), (long)Pro.ContractTarget), Pro.ContractTarget);
}

/*
** ---------------------------------------------------------------- investments, bought with the Construction Yard selected
*/
enum { BOND_COST = 1500, BOND_PAY = 250, BOND_TERM = 8, LAB_COST = 2500 };

static void Pay_Bonds(void)
{
	HouseClass * h = Player();
	if (h == NULL) return;
	int paid = 0;
	for (int i = 0; i < MAX_BONDS; i++) if (Pro.Bonds[i] > 0) { Pro.Bonds[i]--; paid += BOND_PAY; }
	if (paid) {
		h->Refund_Money(paid);
		char text[64];
		sprintf(text, "Bonds pay out: $%d.", paid);
		Tell(text, 5);
	}
}

static int Bonds_Held(void) { int n = 0; for (int i = 0; i < MAX_BONDS; i++) n += Pro.Bonds[i] > 0; return n; }

static bool Buy_Investment(int slot)
{
	HouseClass * h = Player();
	if (h == NULL) return false;
	if (slot == 0) {
		if (Bonds_Held() >= MAX_BONDS || h->Available_Money() < BOND_COST) return false;
		h->Spend_Money(BOND_COST);
		for (int i = 0; i < MAX_BONDS; i++) if (Pro.Bonds[i] == 0) { Pro.Bonds[i] = BOND_TERM; break; }
		Tell("Bond bought: $250 after each of the next 8 blooms.", 6);
		return true;
	}
	if (slot == 1) {
		if (Pro.Lab || h->Available_Money() < LAB_COST) return false;
		h->Spend_Money(LAB_COST);
		Pro.Lab = true;
		Tell("Tiberium Lab funded: refineries pay 10% more.", 6);
		return true;
	}
	return false;
}

static void Fill_Yard_Shop(HudView & v)
{
	strcpy(v.ShopTitle, "INVESTMENTS");
	sprintf(v.ShopNote, "Bonds %d / %d   Lab %s", Bonds_Held(), (int)MAX_BONDS, Pro.Lab ? "funded" : "not funded");
	sprintf(v.ShopItem[0], "Bond: $250 after each of 8 blooms");
	v.ShopCost[0] = Bonds_Held() < MAX_BONDS ? BOND_COST : 0;
	if (v.ShopCost[0] == 0) strcpy(v.ShopItem[0], "Bonds: the most you can hold");
	sprintf(v.ShopItem[1], Pro.Lab ? "Tiberium Lab: refineries pay 10%% more" : "Tiberium Lab: refineries pay 10%% more");
	v.ShopCost[1] = Pro.Lab ? 0 : LAB_COST;
	v.ShopCount = 2;
}

/*
** ---------------------------------------------------------------- overlay
*/
static Hud_Update_Proc HudUpdate;
static Hud_Poll_Proc HudPoll;
static Hud_Alive_Proc HudAlive;
static Hud_End_Proc HudEnd;
static bool HudTried;
#ifdef BLOOM_TEST
static bool TestHud;
static bool TestWait;			// scenarios that check the wait for the overlay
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
	HudEnd = (Hud_End_Proc)GetProcAddress(hud, "Hud_End");
	strcpy(leaf + 1, "HUD");
	if (start == NULL || HudUpdate == NULL || HudPoll == NULL || HudAlive == NULL || !start(path)) HudAlive = NULL;
#endif
}

// The match is over (ended = true) or a new one is starting: the overlay hides at once instead of waiting for silence.
void Match_Ended(bool ended)
{
	if (HudEnd != NULL) HudEnd(ended ? 1 : 0);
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

/*
** ---------------------------------------------------------------- the stock market
**
** Five invented companies whose prices follow the run. Entirely optional: a side bet for spare credits.
** It has its own random numbers, so trading never changes the blooms or cards, and a Daily Run's market is the same for everyone.
*/
enum { MARKET_LOT = 10, MARKET_CAP = 100, MARKET_FEE = 2, MARKET_TICK = 3, SHOCK_SECONDS = 20 };
static char const * const StockName[STOCKS] = {"Verdant Extraction", "Cinder Corp", "BioShield Labs", "Meridian Construction", "Blossom Futures"};
static char const * const StockShort[STOCKS] = {"Verdant", "Cinder", "BioShield", "Meridian", "Blossom Fut."};
static char const * const BoomRumour[STOCKS] = {
	"Verdant Extraction is said to have found a rich new field.",
	"Word is Cinder Corp has won an army contract.",
	"BioShield Labs is rumoured to be close to a cure.",
	"Meridian Construction is tipped for a big rebuilding deal.",
	"Traders whisper of a squeeze on Blossom Futures."};
static char const * const CrashRumour[STOCKS] = {
	"Verdant Extraction's books are said not to add up.",
	"Cinder Corp's new flamethrower is rumoured to fail its tests.",
	"BioShield Labs is said to have lost its funding.",
	"Meridian Construction is rumoured to be over-stretched.",
	"Blossom Futures traders are said to be selling hard."};
static unsigned long MarketState = 1;
enum { GRAPH_POINTS = 60, GRAPH_EVERY = 2 };		// a point every second market tick: six minutes of prices
static int PriceHistory[STOCKS][GRAPH_POINTS], HistoryCount;
static bool GraphOpen;
static int GraphMask = (1 << STOCKS) - 1;

static void Record_Prices(void)
{
	if (HistoryCount == GRAPH_POINTS) {
		for (int i = 0; i < STOCKS; i++) memmove(PriceHistory[i], PriceHistory[i] + 1, (GRAPH_POINTS - 1) * sizeof(int));
		HistoryCount--;
	}
	for (int i = 0; i < STOCKS; i++) PriceHistory[i][HistoryCount] = Pro.Stocks[i].Price;
	HistoryCount++;
}

static int Market_Roll(int lo, int hi)
{
	MarketState ^= MarketState << 13; MarketState ^= MarketState >> 17; MarketState ^= MarketState << 5;
	return hi <= lo ? lo : lo + (int)(MarketState % (unsigned long)(hi - lo + 1));
}

static int Player_Buildings(void)
{
	HouseClass * h = Player();
	int n = 0;
	for (int i = 0; i < Buildings.Count(); i++) n += Buildings.Ptr(i)->House == h && !Buildings.Ptr(i)->IsInLimbo;
	return n;
}

// What each company is worth right now; prices drift toward it.
static int Fair_Price(int i)
{
	int b = Run.Bloom;
	long cells = (long)Map.MapCellWidth * Map.MapCellHeight;
	int cover = cells ? (int)(Pro.TiberiumSeen * 100 / cells) : 0;
	switch (i) {
		case 0: return 300 + 20 * cover + 25 * b;								// more Tiberium, more to mine
		case 1: return 250 + 25 * min(Live_Visceroids(), 40) + 40 * b;			// flamethrowers sell while Visceroids are about
		case 2: return 350 + 225 * Mutation_Count() + 15 * b;					// every mutation is a new grant
		case 3: return (Run.Phase == PHASE_CALM ? 600 : 400) + 15 * min(Player_Buildings(), 40);	// builders work between blooms
		default: return 200 + 50 * b;											// rides on the blooms, with wild swings
	}
}

static void Market_Start(void)
{
	MarketState = Pro.DailySeed ? Pro.DailySeed * 2654435761UL + 17 : (RollState ^ 0xA5A5A5A5UL);
	if (MarketState == 0) MarketState = 1;
	for (int i = 0; i < STOCKS; i++) {
		Stock & s = Pro.Stocks[i];
		s.Price = s.Open = Fair_Price(i);
		s.Held = 0;
		s.Paid = 0;
	}
	Pro.Shock = 0;
	strcpy(Pro.News, "Prices follow the run. Rumours come before crashes and booms.");
	HistoryCount = 0;
	Record_Prices();
}

// Changes on the market are shown against the price when the bloom began.
static void Market_Bloom_Begins(void) { for (int i = 0; i < STOCKS; i++) Pro.Stocks[i].Open = Pro.Stocks[i].Price; }

// A rumour now, and the crash or boom it hints at a little later.
static void Start_Rumour(int i, bool boom)
{
	Pro.Shock = boom ? i + 1 : -(i + 1);
	Pro.ShockAt = Frame + (SHOCK_SECONDS + 10 * min(Pro.Stacks[CARD_INSIDER], 1)) * Second;		// Insider Trading: heard sooner
	strcpy(Pro.News, boom ? BoomRumour[i] : CrashRumour[i]);
}

static void Tick_Market(void)
{
	if (Frame % (MARKET_TICK * Second) != 0) return;
	if (Frame % (GRAPH_EVERY * MARKET_TICK * Second) == 0 || HistoryCount == 0) Record_Prices();
	for (int i = 0; i < STOCKS; i++) {
		Stock & s = Pro.Stocks[i];
		int vol = i == 4 ? 12 : i == 1 ? 6 : 4;			// how far a tick can move by chance, in percent
		long p = s.Price + (Fair_Price(i) - s.Price) / 8 + (long)s.Price * Market_Roll(-vol, vol) / 100;
		s.Price = (int)max(25L, min(25000L, p));
	}
	// Now and then a rumour, and a little later the crash or boom it hinted at.
	if (Pro.Shock != 0) {
		if (Frame < Pro.ShockAt) return;
		int i = abs(Pro.Shock) - 1;
		bool boom = Pro.Shock > 0;
		Pro.Stocks[i].Price = max(25, Pro.Stocks[i].Price * (boom ? 160 : 55) / 100);
		sprintf(Pro.News, boom ? "%s soars 60%%." : "%s crashes 45%%.", StockName[i]);
		Pro.Shock = 0;
	} else if (Market_Roll(0, 29) == 0) {
		int i = Market_Roll(0, STOCKS - 1);
		bool boom = Market_Roll(0, 1) == 0;
		Start_Rumour(i, boom);
	}
}

static bool Trade(int i, bool buy)
{
	HouseClass * h = Player();
	if (h == NULL || i < 0 || i >= STOCKS) return false;
	Stock & s = Pro.Stocks[i];
	long value = (long)s.Price * MARKET_LOT;
	long fee = max(1L, value * MARKET_FEE / 100);
	if (buy) {
		if (s.Held + MARKET_LOT > MARKET_CAP || h->Available_Money() < value + fee) return false;
		h->Spend_Money(value + fee);
		s.Held += MARKET_LOT;
		s.Paid += value + fee;
		return true;
	}
	if (s.Held < MARKET_LOT) return false;
	long basis = s.Paid * MARKET_LOT / s.Held;
	s.Paid -= basis;
	s.Held -= MARKET_LOT;
	h->Refund_Money(value - fee);
	Pro.MarketProfit += value - fee - basis;
	return true;
}

// When a bloom ends the steady companies pay a dividend on every share.
static void Pay_Dividends(void)
{
	HouseClass * h = Player();
	long paid = (Pro.Stocks[0].Held * 15L + Pro.Stocks[3].Held * 10L) * (100 + 25 * min(Pro.Stacks[CARD_INSIDER], 1)) / 100;
	if (h == NULL || paid <= 0) return;
	h->Refund_Money(paid);
	Pro.MarketProfit += paid;
	sprintf(Pro.News, "Verdant and Meridian pay dividends: $%ld.", paid);
}

static void Market_View(HudView & v)
{
	if (Pro.Setup < 2) return;
	v.MarketCount = STOCKS;
	v.MarketOpen = Pro.MarketOpen;
	v.MarketProfit = Pro.MarketProfit;
	v.MarketLot = MARKET_LOT;
	v.MarketCap = MARKET_CAP;
	v.MarketFee = MARKET_FEE;
	strncpy(v.MarketNews, Pro.News, sizeof(v.MarketNews) - 1);
	for (int i = 0; i < STOCKS; i++) {
		Stock const & s = Pro.Stocks[i];
		strncpy(v.Stocks[i].Name, StockShort[i], sizeof(v.Stocks[i].Name) - 1);
		v.Stocks[i].Price = s.Price;
		v.Stocks[i].Change = s.Open > 0 ? (s.Price - s.Open) * 100 / s.Open : 0;
		v.Stocks[i].Held = s.Held;
		v.Stocks[i].Paid = (int)s.Paid;
	}
	v.GraphOpen = GraphOpen;
	v.GraphMask = GraphMask;
	v.GraphCount = HistoryCount;
	v.GraphSeconds = GRAPH_EVERY * MARKET_TICK;
	for (int i = 0; i < STOCKS; i++) memcpy(v.Graph[i], PriceHistory[i], sizeof(v.Graph[i]));
}

/*
** ---------------------------------------------------------------- side missions
**
** One at a time between blooms. Each waits, safe, until your units arrive, except where a timer says otherwise.
*/
static BuildingClass * Put_Building(StructType type, HousesType owner, CELL around, int dx, int dy);
static void Put_Unit(TechnoClass * t, CELL around);

enum MissionType { MIS_NONE, MIS_EVAC, MIS_RESCUE, MIS_SAMPLE, MIS_LAB, MIS_ROAD, MIS_COUNT };
enum { MISSION_GAP = 60, ARRIVE_REACH = 4, HOME_REACH = 6, ROAD_LENGTH = 12 };
static char const * const MissionName[MIS_COUNT] = {"", "Evacuation", "Rescue", "Sample run", "Hold the lab", "Clear the road"};
static int const Step8[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};

static bool Clear_Ground(CELL c)
{
	if (c == 0 || !Map.In_Radar(c)) return false;
	CellClass & cell = Map[c];
	return cell.Land_Type() == LAND_CLEAR && cell.Cell_Object() == NULL && cell.Overlay == OVERLAY_NONE;
}

// Open ground about `dist` cells from the yard in direction dir, or 0.
static CELL Site_From(CELL yard, int dir, int dist)
{
	for (int tries = 0; tries < 40; tries++) {
		int x = Cell_X(yard) + Step8[dir][0] * dist + Roll(-3, 3), y = Cell_Y(yard) + Step8[dir][1] * dist + Roll(-3, 3);
		if (x < Map.MapCellX + 2 || y < Map.MapCellY + 2 || x >= Map.MapCellX + Map.MapCellWidth - 2 || y >= Map.MapCellY + Map.MapCellHeight - 2) continue;
		if (Clear_Ground(XY_Cell(x, y))) return XY_Cell(x, y);
	}
	return 0;
}

// A unit or soldier of yours within reach of the site (an Engineer, if engineer is set).
static TechnoClass * Arrived(CELL site, int reach, bool engineer)
{
	HouseClass * h = Player();
	for (int i = 0; i < Infantry.Count(); i++) {
		InfantryClass * t = Infantry.Ptr(i);
		if (t->House == h && !t->IsInLimbo && (!engineer || *t == INFANTRY_E7) && Cells_Apart(Coord_Cell(t->Center_Coord()), site) <= reach) return t;
	}
	if (engineer) return NULL;
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * t = Units.Ptr(i);
		if (t->House == h && !t->IsInLimbo && Cells_Apart(Coord_Cell(t->Center_Coord()), site) <= reach) return t;
	}
	return NULL;
}

static void Road_Cell(int k, int side, int & x, int & y)
{
	int d = Pro.MissionDir, p = (d + 2) & 7;
	x = Cell_X(Pro.MissionCell) + Step8[d][0] * k + Step8[p][0] * side;
	y = Cell_Y(Pro.MissionCell) + Step8[d][1] * k + Step8[p][1] * side;
}

static int Road_Left(void)
{
	int n = 0;
	for (int k = 0; k < ROAD_LENGTH; k++) for (int side = -1; side <= 1; side++) {
		int x, y;
		Road_Cell(k, side, x, y);
		n += Is_Tiberium(XY_Cell(x, y));
	}
	return n;
}

static InfantryClass * Put_Soldier(InfantryType type, CELL at)
{
	HouseClass * h = Player();
	InfantryClass * t = h ? new InfantryClass(type, h->Class->House) : NULL;
	if (t != NULL && !Scan_Place_Object(t, at)) { delete t; t = NULL; }
	return t;
}

static void Start_Mission(int type)
{
	BuildingClass * yard = Yard();
	HouseClass * h = Player();
	if (yard == NULL || h == NULL) return;
	CELL home = Coord_Cell(yard->Center_Coord());
	int dir = Roll(0, 7);
	if (Fortress()) dir = type == MIS_ROAD ? 4 : type == MIS_LAB ? 2 + dir % 5 : 3 + dir % 3;		// trouble lies below the cliffs, and the road leads through the gate
	CELL site = 0;
	memset(Pro.MissionUnits, 0, sizeof(Pro.MissionUnits));
	for (int i = 0; i < 4; i++) Pro.MissionUnits[i] = TARGET_NONE;
	Pro.MissionSaved = 0;
	char text[160];
	switch (type) {
		case MIS_EVAC:
			site = Site_From(home, dir, Roll(16, 22));
			if (site == 0) return;
			Put_Building(STRUCT_V01, HOUSE_NEUTRAL, site, -2, -2);
			Put_Building(STRUCT_V02, HOUSE_NEUTRAL, site, 2, -2);
			for (int n = 0, tries = 0; n < 14 && tries < 80; tries++) { CELL c = Random_Near(site, 5); if (c && Cells_Apart(c, site) >= 3 && Can_Take_Tiberium(&Map[c])) { Place_Tiberium(&Map[c], 5); n++; } }
			Pro.MissionEnd = Frame + 180 * Second;
			sprintf(text, "Side mission: a village to the %s is being overrun. Reach it and bring the villagers home.", Compass[dir]);
			break;
		case MIS_RESCUE:
			site = Site_From(home, dir, Roll(15, 21));
			if (site == 0) return;
			for (int n = 0, tries = 0; n < 18 && tries < 100; tries++) { CELL c = Random_Near(site, 5); if (c && Cells_Apart(c, site) >= 3 && Can_Take_Tiberium(&Map[c])) { Place_Tiberium(&Map[c], 8); n++; } }
			Pro.MissionEnd = Frame + 120 * Second;
			sprintf(text, "Side mission: a team is stranded in a growing field to the %s. Reach them before it closes in.", Compass[dir]);
			break;
		case MIS_SAMPLE: {
			if (Pro.TreeCount == 0) return;
			CELL tree = Pro.Trees[Roll(0, Pro.TreeCount - 1)];
			site = tree;
			dir = Direction_8(home, tree);
			Pro.MissionEnd = Frame + 300 * Second;
			sprintf(text, "Side mission: get an Engineer to the blossom tree to the %s for a sample, then bring him home. Pays a rare upgrade.", Compass[dir]);
			break;
		}
		case MIS_LAB: {
			site = Site_From(home, dir, Roll(9, 12));
			if (site == 0) return;
			BuildingClass * lab = Put_Building(STRUCT_BIO_LAB, h->Class->House, site, 0, 0);
			if (lab == NULL) return;
			Pro.MissionUnits[0] = lab->As_Target();
			site = Coord_Cell(lab->Center_Coord());
			Pro.MissionEndBloom = Run.Bloom + 1;
			Pro.MissionEnd = 0;
			sprintf(text, "Side mission: a research station has set up to the %s. Keep it standing until the next bloom ends.", Compass[dir]);
			break;
		}
		case MIS_ROAD: {
			int x = Cell_X(home) + Step8[dir][0] * 7, y = Cell_Y(home) + Step8[dir][1] * 7;
			site = XY_Cell(x, y);
			Pro.MissionCell = site;
			Pro.MissionDir = dir;
			for (int k = 0; k < ROAD_LENGTH; k++) for (int side = -1; side <= 1; side++) {
				int cx, cy;
				Road_Cell(k, side, cx, cy);
				if (cx < Map.MapCellX || cy < Map.MapCellY || cx >= Map.MapCellX + Map.MapCellWidth || cy >= Map.MapCellY + Map.MapCellHeight) continue;
				CellClass & cell = Map[XY_Cell(cx, cy)];
				if (Can_Take_Tiberium(&cell)) Place_Tiberium(&cell, 6);
			}
			if (Road_Left() == 0) return;
			Pro.MissionEnd = Frame + 180 * Second;
			sprintf(text, "Side mission: a supply convoy is coming from the %s. Clear the Tiberium off its road.", Compass[dir]);
			break;
		}
		default: return;
	}
	Pro.Mission = type;
	Pro.MissionStage = type == MIS_LAB || type == MIS_ROAD ? 2 : 1;
	Pro.MissionCell = site;
	Pro.MissionDir = dir;
	Pro.MissionSince = Frame;
	Map.Sight_From(h, site, 3, false);
	Tell(text, 10);
}

static void End_Mission(bool won, char const * text)
{
	if (won) Pro.MissionsWon++; else Pro.MissionsLost++;
	Pro.MissionLast = Pro.Mission;
	Pro.Mission = MIS_NONE;
	Pro.MissionStage = 0;
	Pro.MissionNext = Frame + MISSION_GAP * Second;
	Tell(text, 8);
}

static void Mission_Reward(long cash, int xp)
{
	HouseClass * h = Player();
	if (h != NULL && cash > 0) h->Refund_Money(cash);
	if (xp > 0) Add_XP(xp);
}

static void Tick_Mission(void)
{
	if (Frame % Second != 0) return;
	BuildingClass * yard = Yard();
	if (Pro.Mission == MIS_NONE) {
		if (Run.Bloom >= 1 && Run.Phase == PHASE_CALM && Frame >= Pro.MissionNext && yard != NULL) {
			int type;
			do { type = Roll(MIS_EVAC, MIS_COUNT - 1); } while (type == Pro.MissionLast);
			Start_Mission(type);
			if (Pro.Mission == MIS_NONE) Pro.MissionNext = Frame + 10 * Second;		// no room for it: try again soon
		}
		return;
	}
	CELL home = yard ? Coord_Cell(yard->Center_Coord()) : 0;
	bool late = Pro.MissionEnd != 0 && Frame >= Pro.MissionEnd;
	char text[128];
	switch (Pro.Mission) {
		case MIS_EVAC:
			if (Pro.MissionStage == 1) {
				if (late) { End_Mission(false, "The villagers fled on their own. Evacuation failed."); return; }
				if (Arrived(Pro.MissionCell, ARRIVE_REACH, false) == NULL) return;
				for (int i = 0; i < 4; i++) {
					InfantryClass * c = Put_Soldier((InfantryType)(INFANTRY_C1 + Roll(0, 6)), Pro.MissionCell);
					if (c != NULL) Pro.MissionUnits[i] = c->As_Target();
				}
				for (int i = 0; i < 2; i++) Birth_Near(Pro.MissionCell);
				Pro.MissionStage = 2;
				Tell("The villagers are yours to command. Get them back to your Construction Yard.", 8);
				return;
			}
			{
				int alive = 0;
				for (int i = 0; i < 4; i++) {
					TechnoClass * t = As_Techno(Pro.MissionUnits[i]);
					if (t == NULL) { Pro.MissionUnits[i] = TARGET_NONE; continue; }
					if (home && Cells_Apart(Coord_Cell(t->Center_Coord()), home) <= HOME_REACH) {
						Pro.MissionSaved++;
						Pro.MissionUnits[i] = TARGET_NONE;
						delete t;				// taken away to safety
						continue;
					}
					alive++;
				}
				if (alive > 0) return;
				if (Pro.MissionSaved == 0) { End_Mission(false, "No villagers made it. Evacuation failed."); return; }
				Mission_Reward(Pro.MissionSaved * (150 + 25 * Run.Bloom), 25 * Pro.MissionSaved);
				sprintf(text, "Evacuation complete: %d villagers saved, $%d.", Pro.MissionSaved, Pro.MissionSaved * (150 + 25 * Run.Bloom));
				End_Mission(true, text);
			}
			return;
		case MIS_RESCUE:
			if (late) { End_Mission(false, "The field closed over the stranded team. Rescue failed."); return; }
			if (Frame % (5 * Second) == 0) {		// the field closes in
				for (int tries = 0; tries < 12; tries++) { CELL c = Random_Near(Pro.MissionCell, 4); if (c && Cells_Apart(c, Pro.MissionCell) >= 2 && Can_Take_Tiberium(&Map[c])) { Place_Tiberium(&Map[c], 6); break; } }
			}
			if (Arrived(Pro.MissionCell, ARRIVE_REACH, false) == NULL) return;
			Put_Soldier(INFANTRY_E1, Pro.MissionCell);
			Put_Soldier(INFANTRY_E1, Pro.MissionCell);
			Put_Soldier(INFANTRY_E3, Pro.MissionCell);
			Put_Soldier(INFANTRY_E7, Pro.MissionCell);
			Mission_Reward(300 + 50 * Run.Bloom, 60);
			End_Mission(true, "Rescue complete: the team joins you.");
			return;
		case MIS_SAMPLE:
			if (late) { End_Mission(false, "The sample was never brought home. Sample run failed."); return; }
			if (Pro.MissionStage == 1) {
				TechnoClass * e = Arrived(Pro.MissionCell, 2, true);
				if (e == NULL) return;
				Pro.MissionUnits[0] = e->As_Target();
				Pro.MissionStage = 2;
				Tell("Sample taken. Bring the Engineer back to your Construction Yard.", 8);
				return;
			}
			{
				TechnoClass * e = As_Techno(Pro.MissionUnits[0]);
				if (e == NULL) { End_Mission(false, "The Engineer carrying the sample was lost. Sample run failed."); return; }
				if (!home || Cells_Apart(Coord_Cell(e->Center_Coord()), home) > HOME_REACH) return;
				Pro.RareDrafts++;
				Pro.Queued++;
				Mission_Reward(0, 40);
				End_Mission(true, "Sample delivered: a rare upgrade is yours to choose.");
			}
			return;
		case MIS_LAB:
			if (As_Techno(Pro.MissionUnits[0]) == NULL) { End_Mission(false, "The research station was destroyed. Hold the lab failed."); return; }
			if (Run.Bloom >= Pro.MissionEndBloom && Run.Phase == PHASE_CALM) {
				long cash = 800 + 100 * Run.Bloom;
				Mission_Reward(cash, 60);
				sprintf(text, "The research station held: $%ld.", cash);
				End_Mission(true, text);
			}
			return;
		case MIS_ROAD:
			if (Road_Left() == 0) {
				int x, y;
				Road_Cell(ROAD_LENGTH - 1, 0, x, y);
				CELL end = XY_Cell(x, y);
				HouseClass * h = Player();
				if (h != NULL) {
					bool nod = h->ActLike == HOUSE_BAD;
					Put_Unit(new UnitClass(nod ? UNIT_LTANK : UNIT_MTANK, h->Class->House), end);
					Put_Unit(new UnitClass(UNIT_APC, h->Class->House), end);
				}
				long cash = 600 + 100 * Run.Bloom;
				Mission_Reward(cash, 40);
				sprintf(text, "The convoy is through: a tank, an APC and $%ld.", cash);
				End_Mission(true, text);
				return;
			}
			if (late) End_Mission(false, "The convoy turned back. Clear the road failed.");
			return;
	}
}

static void Mission_Line(HudView & v)
{
	if (Pro.Mission == MIS_NONE) return;
	long left = Pro.MissionEnd ? max(0L, (Pro.MissionEnd - Frame) / Second) : -1;
	char time[16] = "";
	if (left >= 0) sprintf(time, "  %ld:%02ld", left / 60, left % 60);
	char const * where = Compass[Pro.MissionDir & 7];
	switch (Pro.Mission) {
		case MIS_EVAC: if (Pro.MissionStage == 1) sprintf(v.Objective, "Evacuation: %s%s", where, time); else sprintf(v.Objective, "Evacuation: bring them home"); break;
		case MIS_RESCUE: sprintf(v.Objective, "Rescue: %s%s", where, time); break;
		case MIS_SAMPLE: sprintf(v.Objective, Pro.MissionStage == 1 ? "Sample: Engineer %s%s" : "Sample: bring it home%s", Pro.MissionStage == 1 ? where : time, time); break;
		case MIS_LAB: sprintf(v.Objective, "Hold the lab: to bloom %d's end", Pro.MissionEndBloom); break;
		case MIS_ROAD: sprintf(v.Objective, "Clear the road: %d left%s", Road_Left(), time); break;
	}
	// A banner points the way for the first few seconds.
	if (Frame - Pro.MissionSince < 8 * Second) {
		sprintf(v.Alert, "%s to the %s", MissionName[Pro.Mission], where);
		v.AlertDir = Pro.MissionDir;
	}
}

static void Save_Extra(unsigned char * & at)
{
	StateHeader h = {STATE_MAGIC, STATE_VERSION, sizeof(Run), sizeof(Pro)};
	memcpy(at, &h, sizeof(h)); at += sizeof(h);
	memcpy(at, &Run, sizeof(Run)); at += sizeof(Run);
	memcpy(at, &Pro, sizeof(Pro)); at += sizeof(Pro);
	memcpy(at, &RollState, sizeof(RollState)); at += sizeof(RollState);
	memcpy(at, &MarketState, sizeof(MarketState)); at += sizeof(MarketState);
}

static bool Load_Extra(unsigned char const * & at)
{
	StateHeader h;
	memcpy(&h, at, sizeof(h));
	if (h.Magic != STATE_MAGIC || h.Version != STATE_VERSION || h.RunSize != sizeof(Run) || h.ProSize != sizeof(Pro)) return false;
	at += sizeof(h);
	memcpy(&Run, at, sizeof(Run)); at += sizeof(Run);
	memcpy(&Pro, at, sizeof(Pro)); at += sizeof(Pro);
	memcpy(&RollState, at, sizeof(RollState)); at += sizeof(RollState);
	memcpy(&MarketState, at, sizeof(MarketState)); at += sizeof(MarketState);
	Pro.Over = false;
	return true;
}
// Everything has to fit in the game's 4095 spare bytes.
typedef char StateFits[sizeof(StateHeader) + sizeof(Run) + sizeof(Pro) + 2 * sizeof(unsigned long) <= 4095 ? 1 : -1];

/*
** ---------------------------------------------------------------- best scores, kept in %APPDATA%\TiberiumBloom\profile.ini
*/
enum { PROFILE_TOP = 5 };
struct RunScore { int Bloom, Kills, Level, Seconds; };

// Empty when there is nowhere to keep a profile; everything then behaves as if nothing was ever saved.
static char const * Profile_Path(void)
{
	static char path[MAX_PATH];
	path[0] = 0;
#ifdef BLOOM_TEST
	char const * test = getenv("BLOOM_PROFILE");
	if (test != NULL && strlen(test) < sizeof(path)) strcpy(path, test);
#else
	char const * base = getenv("APPDATA");
	if (base != NULL && strlen(base) + 32 < sizeof(path)) {
		sprintf(path, "%s\\TiberiumBloom", base);
		CreateDirectoryA(path, NULL);
		strcat(path, "\\profile.ini");
	}
#endif
	return path;
}

static int Profile_Top(char const * table, RunScore out[PROFILE_TOP])
{
	char const * path = Profile_Path();
	int count = 0;
	for (int i = 0; i < PROFILE_TOP && path[0]; i++) {
		char key[8], text[64];
		sprintf(key, "%d", i + 1);
		GetPrivateProfileStringA(table, key, "", text, sizeof(text), path);
		RunScore s;
		if (sscanf(text, "%d %d %d %d", &s.Bloom, &s.Kills, &s.Level, &s.Seconds) != 4) break;
		out[count++] = s;
	}
	return count;
}

static int Profile_Record(char const * table, RunScore const & score)
{
	char const * path = Profile_Path();
	if (path[0] == 0) return 0;
	RunScore top[PROFILE_TOP + 1];
	int count = Profile_Top(table, top);
	int at = 0;
	while (at < count && (top[at].Bloom != score.Bloom ? top[at].Bloom > score.Bloom : top[at].Kills >= score.Kills)) at++;
	if (at >= PROFILE_TOP) return 0;
	for (int i = min(count, PROFILE_TOP - 1); i > at; i--) top[i] = top[i - 1];
	top[at] = score;
	count = min(count + 1, (int)PROFILE_TOP);
	for (int i = 0; i < count; i++) {
		char key[8], text[64];
		sprintf(key, "%d", i + 1);
		sprintf(text, "%d %d %d %d", top[i].Bloom, top[i].Kills, top[i].Level, top[i].Seconds);
		WritePrivateProfileStringA(table, key, text, path);
	}
	return at + 1;
}

// One table per difficulty, and one per day for Daily Runs.
static char const * Score_Table(void)
{
	static char name[32];
	if (Pro.DailySeed != 0) sprintf(name, "Daily %lu", Pro.DailySeed);
	else sprintf(name, "%s", Choices[Pro.Difficulty].Name);
	return name;
}

static void Fill_Summary(HudView & v)
{
	v.SummaryActive = 1;
	sprintf(v.Title, "RUN OVER: BLOOM %d", Run.Bloom);
	sprintf(v.Lines[v.LineCount++], "%s, %s", Pro.DailySeed ? "Daily Run" : Choices[Pro.Difficulty].Name, Pro.Complex ? "Complex Economy" : "Original Economy");
	sprintf(v.Lines[v.LineCount++], "Survived %ld:%02ld, reached level %d", Pro.Seconds / 60, Pro.Seconds % 60, Pro.Level + 1);
	sprintf(v.Lines[v.LineCount++], "%ld Visceroids killed", Pro.Kills);
	sprintf(v.Lines[v.LineCount++], "%ld Tiberium cells cleared", Pro.Cleared);
	sprintf(v.Lines[v.LineCount++], "%d side missions won, %d contracts", Pro.MissionsWon, Pro.ContractsWon);
	sprintf(v.Lines[v.LineCount++], "Market profit %s$%ld", Pro.MarketProfit < 0 ? "-" : "", Pro.MarketProfit < 0 ? -Pro.MarketProfit : Pro.MarketProfit);
	if (Pro.Mutations) sprintf(v.Lines[v.LineCount++], "The Tiberium mutated %d times", Mutation_Count());
	RunScore top[PROFILE_TOP];
	v.BestCount = Profile_Top(Score_Table(), top);
	v.BestRank = Pro.OverRank;
	for (int i = 0; i < v.BestCount; i++) sprintf(v.Best[i], "%d. Bloom %d, %d kills, %d:%02d", i + 1, top[i].Bloom, top[i].Kills, top[i].Seconds / 60, top[i].Seconds % 60);
}

// The player is beaten. With the overlay the match is held open until the summary is closed.
bool Run_Over(void)
{
	if (!Enabled) return false;
	if (Pro.Over) return true;
	RunScore score = {Run.Bloom, (int)Pro.Kills, Pro.Level + 1, (int)Pro.Seconds};
	Pro.OverRank = Run.Bloom > 0 && Pro.Setup >= 2 ? Profile_Record(Score_Table(), score) : 0;
	if (Hud_Driving()) {
		Pro.Over = true;
		return true;
	}
	return false;
}

// Seconds to the next bloom, or -1: one is running, or the start choices are still open and no time is set.
static int Hud_Countdown(void)
{
	return Run.Phase == PHASE_CALM && Run.PhaseEnd != NOT_SET ? max(0L, (Run.PhaseEnd - Frame) / Second) : -1;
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
	v.Countdown = Hud_Countdown();
	BuildingClass * yard = Yard();
	if (Run.Phase == PHASE_BLOOM && yard != NULL && Run.SourceCount > 0) {
		sprintf(v.WaveNote, "Blooming from the %s", Compass[Direction_8(Coord_Cell(yard->Center_Coord()), Run.Sources[0])]);
	}
	long cells = (long)Map.MapCellWidth * Map.MapCellHeight;
	sprintf(v.Field, "Tiberium covers %ld%%", cells ? Pro.TiberiumSeen * 100 / cells : 0);
	strcpy(v.PowerName, "Scorch");
	for (int m = 1; m <= 4; m <<= 1) if (Pro.Mutations & m) sprintf(v.Curse + strlen(v.Curse), "%s%s", v.Curse[0] ? ", " : "", Mutation_Name(m));
	Contract_Line(v.Banked, sizeof(v.Banked));
	if (!v.Banked[0] && (Pro.Defoliant || Pro.DefoliantCell != 0)) strcpy(v.Banked, Pro.Defoliant ? "Defoliant Run: aim your Airstrike" : "Defoliant Run on its way");
	v.PowerSeconds = Pro.Hero == TARGET_NONE ? -1 : max(0L, (Pro.PowerReady - Frame + Second - 1) / Second);
	v.AlertDir = -1;
	HouseClass * h = Player();
	if (h != NULL) v.Credits = h->Available_Money();
	if (Pro.Over) {
		v.OfferSerial = Pro.OfferSerial + 1;
		Fill_Summary(v);
	} else if (Pro.OfferCount > 0 && Pro.OfferKind == OFFER_BRIEFING) {
		v.OfferSerial = Pro.OfferSerial;
		Fill_Briefing(v);
	} else if (Pro.OfferCount > 0) {
		v.OfferSerial = Pro.OfferSerial;
		v.CardCount = Pro.OfferCount;
		bool setup = Pro.OfferKind != OFFER_UPGRADE;
		bool contract = Pro.OfferKind == OFFER_CONTRACT;
		strcpy(v.Title, Pro.OfferKind == OFFER_DIFFICULTY ? "CHOOSE A DIFFICULTY" : Pro.OfferKind == OFFER_ECONOMY ? "CHOOSE AN ECONOMY" : contract ? "CHOOSE A CONTRACT" : "CHOOSE AN UPGRADE");
		v.RerollCost = !setup && Pro.Rerolls < 10 ? Reroll_Cost() : 0;
		v.BanishCost = setup ? 0 : BANISH_COST;
		for (int i = 0; i < Pro.OfferCount; i++) {
			CardDef const & d = contract ? Contracts[Pro.Offer[i]] : setup ? Choices[Pro.Offer[i]] : Cards[Pro.Offer[i]];
			HudCard & c = v.Cards[i];
			strncpy(c.Asset, d.Asset, sizeof(c.Asset) - 1);
			strncpy(c.Name, d.Name, sizeof(c.Name) - 1);
			strncpy(c.Effect, d.Effect, sizeof(c.Effect) - 1);
			strncpy(c.Desc, d.Desc, sizeof(c.Desc) - 1);
			c.Rarity = contract ? d.Rare : setup ? 5 : d.Rare;
			if (contract) {
				int type = Pro.Offer[i], target = Contract_Target(type), cash = Contract_Cash(type);
				if (type == CON_DELIVER) sprintf(c.Effect, "Refine $%d: pays $%d", target, cash);
				else if (type == CON_CLEAR) sprintf(c.Effect, "Clear %d cells: free upgrade", target);
				else if (type == CON_HUNT) sprintf(c.Effect, "Kill %d Visceroids: pays $%d", target, cash);
				else if (type == CON_KEEP) strcpy(c.Effect, "Keep 6 cells clear: free upgrade");
			}
		}
	}
	Fill_Shop(v);
	Market_View(v);
	Mission_Line(v);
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
	if (Pro.Over) {
		if (!Hud_Driving() || Poll(Pro.OfferSerial + 1) == HUD_CLOSE) {
			PlayerLoses = true;
			PlayerWins = false;
			Pro.Over = false;
		}
		return true;
	}
	if (!Hud_Driving()) {
		// No overlay: the first card is taken so the run never stalls.
		if (Pro.OfferCount > 0 && Pro.OfferKind == OFFER_UPGRADE) Pick(0);
		return false;
	}
	if (Pro.OfferCount > 0) {
		int pick = Poll(Pro.OfferSerial);
		if (Pro.OfferKind == OFFER_BRIEFING) { if (pick == HUD_CLOSE) Offer_Choices(OFFER_DIFFICULTY); }
		else if (Pro.OfferKind == OFFER_CONTRACT) {
			if (pick >= 0 && pick < Pro.OfferCount) { Take_Contract(Pro.Offer[pick]); Pro.OfferCount = 0; Pro.OfferKind = OFFER_UPGRADE; Pro.OfferSerial++; }
		}
		else if (Pro.OfferKind != OFFER_UPGRADE) { if (pick >= 0 && pick < Pro.OfferCount) Pick_Choice(pick); }
		else if (pick == HUD_REROLL) Reroll();
		else if (pick >= HUD_BANISH && pick < HUD_BANISH + 4) Banish(pick - HUD_BANISH);
		else if (pick >= 0 && pick < Pro.OfferCount) Pick(pick);
		Hud_Send();
		return Pro.OfferCount > 0;
	}
	int poll = Poll(HUD_POWER_SERIAL);
	if (poll == HUD_POWER) Use_Power();
	else if (poll >= HUD_SHOP && poll < HUD_SHOP + 3) Buy_Upgrade(poll - HUD_SHOP);
	else if (poll == HUD_MARKET) Pro.MarketOpen = !Pro.MarketOpen;
	else if (poll >= HUD_BUY && poll < HUD_BUY + STOCKS) Trade(poll - HUD_BUY, true);
	else if (poll >= HUD_SELL && poll < HUD_SELL + STOCKS) Trade(poll - HUD_SELL, false);
	else if (poll >= HUD_SELL_ALL && poll < HUD_SELL_ALL + STOCKS) while (Trade(poll - HUD_SELL_ALL, false)) {}
	else if (poll == HUD_GRAPH) GraphOpen = !GraphOpen;
	else if (poll >= HUD_GRAPH_STOCK && poll < HUD_GRAPH_STOCK + STOCKS) GraphMask ^= 1 << (poll - HUD_GRAPH_STOCK);
	return false;
}

/*
** ---------------------------------------------------------------- starting base
**
** The MCV the match hands out becomes a small base that fits the side picked in the lobby.
*/
static BuildingClass * Put_Building(StructType type, HousesType owner, CELL around, int dx, int dy)
{
	CELL want = XY_Cell(Cell_X(around) + dx, Cell_Y(around) + dy);
	for (int r = 0; r < 8; r++) for (int oy = -r; oy <= r; oy++) for (int ox = -r; ox <= r; ox++) {
		if (max(abs(ox), abs(oy)) != r) continue;
		int x = Cell_X(want) + ox, y = Cell_Y(want) + oy;
		if (x < Map.MapCellX || y < Map.MapCellY || x >= Map.MapCellX + Map.MapCellWidth - 2 || y >= Map.MapCellY + Map.MapCellHeight - 2) continue;
		BuildingClass * b = new BuildingClass(type, owner);
		if (b == NULL) return NULL;
		if (b->Unlimbo(Cell_Coord(XY_Cell(x, y)))) return b;
		delete b;
	}
	return NULL;
}

static void Put_Unit(TechnoClass * t, CELL around)
{
	if (t != NULL && !Scan_Place_Object(t, around)) delete t;
}

static void Starting_Base(HouseClass * h)
{
	UnitClass * mcv = NULL;
	for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h && *Units.Ptr(i) == UNIT_MCV) mcv = Units.Ptr(i);
	if (mcv == NULL) return;
	// Always the middle of the map, wherever the lobby put the player: the blooms come from all round it.
	CELL at = XY_Cell(Map.MapCellX + Map.MapCellWidth / 2, Map.MapCellY + Map.MapCellHeight / 2);
	if (Fortress()) at = Waypoint[0];
	HousesType owner = h->Class->House;
	bool nod = h->ActLike == HOUSE_BAD;
	// Whatever the lobby's starting units setting handed out goes too: everyone starts with the same base.
	for (int i = Units.Count() - 1; i >= 0; i--) if (Units.Ptr(i)->House == h) delete Units.Ptr(i);
	for (int i = Infantry.Count() - 1; i >= 0; i--) if (Infantry.Ptr(i)->House == h) delete Infantry.Ptr(i);
	for (int i = Aircraft.Count() - 1; i >= 0; i--) if (Aircraft.Ptr(i)->House == h) delete Aircraft.Ptr(i);

	BuildingClass * yard = Put_Building(STRUCT_CONST, owner, at, -1, -1);
	if (yard == NULL) return;
	CELL c = Coord_Cell(yard->Coord);					// top-left cell of the yard
	Put_Building(STRUCT_POWER, owner, c, -3, 0);
	Put_Building(STRUCT_POWER, owner, c, -3, 3);
	Put_Building(nod ? STRUCT_HAND : STRUCT_BARRACKS, owner, c, 4, 0);
	BuildingClass * refinery = Put_Building(STRUCT_REFINERY, owner, c, 0, 4);
	// Defences on the corners, a little way out.
	StructType tower = nod ? STRUCT_TURRET : STRUCT_GTOWER;
	Put_Building(tower, owner, c, 6, -3);
	Put_Building(tower, owner, c, -5, 6);
	if (Fortress()) {					// a fuller base, and the gate narrowed to two cells with guns behind it
		Put_Building(STRUCT_POWER, owner, c, -6, 0);
		Put_Building(nod ? STRUCT_AIRSTRIP : STRUCT_WEAP, owner, c, 5, 4);
		Put_Building(STRUCT_STORAGE, owner, c, 8, 0);
		Put_Building(tower, owner, Gate_Cell(-2, -3), 0, 0);
		Put_Building(tower, owner, Gate_Cell(3, -3), 0, 0);
		new OverlayClass(OVERLAY_BRICK_WALL, Waypoint[WP_GATE_LEFT], owner);
		new OverlayClass(OVERLAY_BRICK_WALL, Waypoint[WP_GATE_RIGHT], owner);
	}
	if (refinery != NULL) Put_Unit(new UnitClass(UNIT_HARVESTER, owner), Coord_Cell(refinery->Center_Coord()));
	Put_Unit(new UnitClass(nod ? UNIT_LTANK : UNIT_MTANK, owner), XY_Cell(Cell_X(c) + 2, Cell_Y(c) - 2));
	for (int i = 0; i < 5; i++) {
		InfantryType kind = (nod && i >= 3) ? INFANTRY_E4 : INFANTRY_E1;
		if (!nod && i == 4) break;
		Put_Unit(new InfantryClass(kind, owner), XY_Cell(Cell_X(c) + 3, Cell_Y(c) + 3));
	}
	h->IsRecalcNeeded = true;
}

// The overlay usually appears a few seconds into the match: the mission objective first, then the choices.
// Without it after 20 seconds: Veteran, Original Economy, and no briefing.
static void Tick_Setup(void)
{
	if (Pro.OfferCount > 0) return;
#ifdef BLOOM_TEST
	if (!TestHud && !TestWait) { Setup_Done(); return; }		// most scenarios start playing at once
#endif
	if (Hud_Driving()) Offer_Choices(OFFER_BRIEFING);
	else if (Frame - Pro.SetupSince > 20 * Second) Setup_Done();
}

static void On_Bloom_Begins(void)
{
	if (Run.Bloom % 3 == 0) Mutate();
}

static void Start(void)
{
	Run.Started = true;
	// Only blooms spread Tiberium: the game's own spreading between them would bury the base. Fields still thicken.
	Special.IsTSpread = false;
	Run.Phase = PHASE_CALM;
	Run.PhaseEnd = NOT_SET;					// set once the start choices are made
	// The Visceroids are everyone's enemy.
	HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
	if (jp != NULL) {
		for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
			HouseClass * other = HouseClass::As_Pointer(h);
			if (other != NULL && other->IsActive) { jp->Make_Enemy(h); other->Make_Enemy(HOUSE_JP); }
		}
	}
	// The Skirmish lobby asks for at least one AI opponent. It has no place here: it leaves the match at once.
	for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
		HouseClass * ai = HouseClass::As_Pointer(h);
		if (ai == NULL || !ai->IsActive || ai->IsHuman) continue;
		for (int i = Units.Count() - 1; i >= 0; i--) if (Units.Ptr(i)->House == ai) delete Units.Ptr(i);
		for (int i = Infantry.Count() - 1; i >= 0; i--) if (Infantry.Ptr(i)->House == ai) delete Infantry.Ptr(i);
		for (int i = Buildings.Count() - 1; i >= 0; i--) if (Buildings.Ptr(i)->House == ai) delete Buildings.Ptr(i);
		for (int i = Aircraft.Count() - 1; i >= 0; i--) if (Aircraft.Ptr(i)->House == ai) delete Aircraft.Ptr(i);
		ai->IsDefeated = true;
		AIRemoved++;
	}
	HouseClass * player = Player();
	if (player != NULL) Starting_Base(player);
	Pro.SetupSince = Frame;					// the start screens wait for the overlay; see Tick_Setup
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

	if (Pro.Setup < 2) { Tick_Setup(); return; }
	Tick_Progress();
	Tick_Blasts();
	Tick_Tamed();
	Tick_March();
	Tick_Defoliant();
	Tick_Economy();
	Tick_Corrosion();
	Tick_Bounties();
	Tick_Contract();
	Tick_Market();
	Tick_Mission();
	if (Frame % Second == 0) Pro.Seconds++;
	if (Run.Phase == PHASE_CALM) {
		if (Pro.Stacks[CARD_FORECAST] > 0 && Run.NextCount == 0 && Run.PhaseEnd - Frame <= 15 * Second) Forecast();
		if (Frame >= Run.PhaseEnd) Begin_Bloom();
		return;
	}

	// Blooming: a few spreads a second from each source, more with every bloom.
	int per_second = max(1, (1 + Run.Bloom / 3) * (10 - 2 * Pro.Stacks[CARD_THIN]) * SpreadPercent[Pro.Difficulty] * (Pro.Mutations & 4 ? 15 : 10) / 10000);
	if (Frame >= Run.NextSpread) {
		Run.NextSpread = Frame + max(1, Second * 3 / 2 / per_second);		// one spread every 1.5 s per source in the first blooms
		for (int i = 0; i < Run.SourceCount; i++) Spread_From(Run.Sources[i], Target_For(Run.Sources[i]));
	}
	if (Run.Bloom >= 3 && Frame >= Run.NextSpore) {
		Run.NextSpore = Frame + (Pro.Mutations & 4 ? 6 : SPORE_SECONDS) * Second;
		for (int i = 0; i < Run.SourceCount; i++) Spore_From(Run.Sources[i], Target_For(Run.Sources[i]));
	}
	if (Frame >= Run.NextBirth) {
		Run.NextBirth = Frame + max(4, 12 - Run.Bloom) * Second * BirthPercent[Pro.Difficulty] / 100 * (100 + 25 * Pro.Stacks[CARD_ROOT_KILLER]) / 100;
		for (int i = 0; i < Run.SourceCount; i++) Birth_Near(Run.Sources[i]);
	}
	if (Frame >= Run.PhaseEnd) {
		Run.Phase = PHASE_CALM;
		Run.PhaseEnd = Frame + (CALM_SECONDS + 10 * Pro.Stacks[CARD_WARNING]) * Second;
		Tell("The bloom fades.", 6);
		Pay_Bonds();
		Pay_Dividends();
		if (Pro.Contract == CON_NONE && Hud_Driving()) Offer_Contracts();
	}
}

// What the game draws for a Tiberium cell: always the stock frame.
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
static TARGET TestBuilt = TARGET_NONE;
static TARGET TestHarv = TARGET_NONE;
static int TestHarvHealth;
static TARGET TestSoldier = TARGET_NONE, TestVice = TARGET_NONE;
static CELL TestCell;
static long TestMoney, TestMark, TestFrame;
static int LastPaid;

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
	if (!strcmp(cmd, "expect_setup")) { _snprintf(out, size, "setup=%d kind=%d offer=%d", Pro.Setup, Pro.OfferKind, Pro.OfferCount); return Pro.Setup == a && (Pro.Setup == 2 || Pro.OfferKind == b); }
	if (!strcmp(cmd, "waitsetup")) { TestWait = a != 0; return 1; }
	if (!strcmp(cmd, "expect_briefing")) {		// the mission objective is on screen, wrapped into a lines
		HudView bv; memset(&bv, 0, sizeof(bv));
		bool up = Pro.OfferCount > 0 && Pro.OfferKind == OFFER_BRIEFING;
		if (up) Fill_Briefing(bv);
		_snprintf(out, size, "up=%d lines=%d title=%s first=%s", (int)up, bv.LineCount, bv.Title, bv.Lines[0]);
		return up && bv.LineCount == a && !strcmp(bv.Title, "MISSION OBJECTIVE");
	}
	if (!strcmp(cmd, "expect_vice_scale")) {		// a: damage taken x100, b: damage dealt x100, relative to the difficulty
		HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
		if (jp == NULL || Pro.BaseArmor == 0) return 0;
		int ar = (int)(jp->ArmorBias / Pro.BaseArmor * 100 + 0.5f), fi = (int)(jp->FirepowerBias / Pro.BaseFire * 100 + 0.5f);
		_snprintf(out, size, "bloom=%d taken=%d dealt=%d", Run.Bloom, ar, fi);
		return ar == a && fi == b;
	}
	if (!strcmp(cmd, "expect_fortress")) return Fortress() == (a != 0);
	if (!strcmp(cmd, "expect_gate")) {		// the whole base inside, two guns and two walls at the gate, the middle open
		int guns = 0, outside = 0, all = 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * b = Buildings.Ptr(i);
			if (b->IsInLimbo || !b->House->IsHuman) continue;
			all++;
			if (!Behind_Gate(Coord_Cell(b->Center_Coord()))) outside++;
			if (b->Class->Primary != WEAPON_NONE && Cells_Apart(Coord_Cell(b->Center_Coord()), Gate_Cell(0, 0)) <= 6) guns++;
		}
		bool walls = Map[Waypoint[WP_GATE_LEFT]].Overlay == OVERLAY_BRICK_WALL && Map[Waypoint[WP_GATE_RIGHT]].Overlay == OVERLAY_BRICK_WALL;
		_snprintf(out, size, "buildings %d guns %d outside %d walls %d", all, guns, outside, (int)walls);
		return all >= 12 && guns >= 2 && outside == 0 && walls;
	}
	if (!strcmp(cmd, "gunsoff")) {			// removes every armed building and soldier, so Visceroids can be followed all the way in
		for (int i = Buildings.Count() - 1; i >= 0; i--) { BuildingClass * b = Buildings.Ptr(i); if (b->House->IsHuman && b->Class->Primary != WEAPON_NONE) delete b; }
		for (int i = Infantry.Count() - 1; i >= 0; i--) if (Infantry.Ptr(i)->House->IsHuman) delete Infantry.Ptr(i);
		for (int i = Units.Count() - 1; i >= 0; i--) if (Units.Ptr(i)->House->IsHuman && *Units.Ptr(i) != UNIT_HARVESTER) delete Units.Ptr(i);
		return 1;
	}
	if (!strcmp(cmd, "vicesattrees")) {		// one at every blossom tree
		int n = 0;
		for (int i = 0; i < Pro.TreeCount; i++) {
			UnitClass * u = new UnitClass(UNIT_VICE, HOUSE_JP);
			if (u != NULL && Scan_Place_Object(u, Pro.Trees[i])) { u->Assign_Mission(MISSION_HUNT); n++; } else delete u;
		}
		_snprintf(out, size, "%d", n);
		return n;
	}
	if (!strcmp(cmd, "expect_vices_in")) {	// at least a Visceroids have come through the gate
		int in = 0, outside = 0, far_off = 0;
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (*u != UNIT_VICE || u->IsInLimbo) continue;
			CELL c = Coord_Cell(u->Center_Coord());
			if (Behind_Gate(c)) in++; else { outside++; far_off = max(far_off, (int)StepsOut[c]); }
		}
		_snprintf(out, size, "inside %d outside %d farthest %d", in, outside, far_off);
		return in >= a;
	}
	if (!strcmp(cmd, "expect_fields")) {		// Tiberium behind the gate: at least a cells near it, and the tame fields no larger than b
		int wild = 0, tame = 0, nearest = 999;
		Learn_Gate();
		for (int c = 0; c < MAP_CELL_TOTAL; c++) {
			if (!Map.In_Radar((CELL)c) || !Is_Tiberium((CELL)c)) continue;
			if (StepsIn[c] > 0) { if (Wild((CELL)c)) wild++; else tame++; } else if (StepsOut[c] >= 0) nearest = min(nearest, (int)StepsOut[c]);
		}
		_snprintf(out, size, "wild inside %d, tame %d, front %d steps from the gate, bites %ld", wild, tame, nearest, Run.WallBites);
		return wild >= a && tame <= b;
	}
	if (!strcmp(cmd, "expect_centred")) {		// the Construction Yard is within a cells of the middle of the map
		BuildingClass * yard = Yard();
		if (yard == NULL) return 0;
		CELL mid = XY_Cell(Map.MapCellX + Map.MapCellWidth / 2, Map.MapCellY + Map.MapCellHeight / 2);
		int d = Cells_Apart(Coord_Cell(yard->Center_Coord()), mid);
		_snprintf(out, size, "%d cells from the middle", d);
		return d <= a;
	}
	if (!strcmp(cmd, "mutate")) { if (a) Pro.Mutations |= a; else Mutate(); _snprintf(out, size, "%d", Pro.Mutations); return 1; }
	if (!strcmp(cmd, "expect_mutations")) { _snprintf(out, size, "%d (bits %d)", Mutation_Count(), Pro.Mutations); return Mutation_Count() == a; }
	if (!strcmp(cmd, "tibnext")) {			// Tiberium in every free cell around the test building
		BuildingClass * b = As_Building(TestBuilt);
		if (b == NULL) return 0;
		CELL c = Coord_Cell(b->Center_Coord());
		int n = 0;
		for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) { CellClass & cell = Map[XY_Cell(Cell_X(c) + x, Cell_Y(c) + y)]; if (Can_Take_Tiberium(&cell)) { Place_Tiberium(&cell, 6); n++; } }
		_snprintf(out, size, "%d", n);
		return n > 0;
	}
	if (!strcmp(cmd, "expect_hurt")) { BuildingClass * b = As_Building(TestBuilt); _snprintf(out, size, "%d/%d", b ? b->Strength : -1, b ? b->Class->MaxStrength : -1); return b != NULL && (b->Strength < b->Class->MaxStrength) == (a != 0); }
	if (!strcmp(cmd, "clearnear")) { BuildingClass * b = As_Building(TestBuilt); if (b) Clear_Around(Coord_Cell(b->Center_Coord()), 3); return b != NULL; }
	if (!strcmp(cmd, "expect_bounty")) { _snprintf(out, size, "%ld", Pro.BountyPaid); return Pro.BountyPaid >= a; }
	if (!strcmp(cmd, "expect_contract_offer")) { _snprintf(out, size, "kind=%d count=%d", Pro.OfferKind, Pro.OfferCount); return Pro.OfferKind == OFFER_CONTRACT && Pro.OfferCount == 4; }
	if (!strcmp(cmd, "contract")) { Take_Contract(a); return 1; }
	if (!strcmp(cmd, "expect_contract")) { _snprintf(out, size, "contract=%d won=%d progress=%ld/%d", Pro.Contract, Pro.ContractsWon, Contract_Progress(), Pro.ContractTarget); return Pro.Contract == a && Pro.ContractsWon >= b; }
	if (!strcmp(cmd, "mission")) { if (Run.Bloom < 1) Run.Bloom = 1; Start_Mission(a); _snprintf(out, size, "%d", Pro.Mission); return Pro.Mission == a; }
	if (!strcmp(cmd, "expect_mission")) { _snprintf(out, size, "mission=%d stage=%d won=%d lost=%d", Pro.Mission, Pro.MissionStage, Pro.MissionsWon, Pro.MissionsLost); return Pro.Mission == a && Pro.MissionStage == b; }
	if (!strcmp(cmd, "expect_mission_result")) { _snprintf(out, size, "won=%d lost=%d", Pro.MissionsWon, Pro.MissionsLost); return Pro.MissionsWon == a && Pro.MissionsLost == b; }
	if (!strcmp(cmd, "expect_rare")) { _snprintf(out, size, "owed=%d open=%d offers=%d", Pro.RareDrafts, (int)Pro.RareOpen, Pro.OfferCount); bool all = Pro.OfferCount > 0; for (int i = 0; i < Pro.OfferCount; i++) all &= Cards[Pro.Offer[i]].Rare != COMMON; return all == (a != 0); }
	if (!strcmp(cmd, "arrive")) { InfantryClass * t = Put_Soldier(INFANTRY_E7, Pro.MissionCell); return t != NULL; }
	if (!strcmp(cmd, "home")) {				// every mission unit and arrived Engineer is moved next to the yard
		BuildingClass * y = Yard();
		if (y == NULL) return 0;
		int n = 0;
		for (int i = 0; i < 4; i++) {
			TechnoClass * t = As_Techno(Pro.MissionUnits[i]);
			if (t == NULL || t->What_Am_I() == RTTI_BUILDING) continue;
			t->Limbo();
			if (Scan_Place_Object(t, Coord_Cell(y->Center_Coord()))) n++;
		}
		_snprintf(out, size, "%d", n);
		return n > 0;
	}
	if (!strcmp(cmd, "clearroad")) { for (int k = 0; k < ROAD_LENGTH; k++) for (int s = -1; s <= 1; s++) { int x, y; Road_Cell(k, s, x, y); Clear_Around(XY_Cell(x, y), 0); } _snprintf(out, size, "%d left", Road_Left()); return Road_Left() == 0; }
	if (!strcmp(cmd, "killmission")) { TechnoClass * t = As_Techno(Pro.MissionUnits[0]); if (t) { int d = 30000; t->Take_Damage(d, 0, WARHEAD_HE, NULL); } return t != NULL; }
	if (!strcmp(cmd, "over")) { bool held = Run_Over(); _snprintf(out, size, "held=%d rank=%d", (int)held, Pro.OverRank); return held == (a != 0); }
	if (!strcmp(cmd, "expect_rank")) { _snprintf(out, size, "%d", Pro.OverRank); return Pro.OverRank == a; }
	if (!strcmp(cmd, "close")) { TestPick = HUD_CLOSE; return 1; }
	if (!strcmp(cmd, "expect_lost")) { _snprintf(out, size, "%d", (int)PlayerLoses); return PlayerLoses == (a != 0); }
	if (!strcmp(cmd, "saveload")) {			// the run survives a round trip through the save buffer
		static unsigned char buffer[4095];
		memset(buffer, 0, sizeof(buffer));
		long kills = Pro.Kills; int bloom = Run.Bloom; int held = Pro.Stocks[2].Held;
		Save_State(buffer, sizeof(buffer));
		Pro.Kills = 0; Run.Bloom = 0; Pro.Stocks[2].Held = 0;
		Load_State(buffer, sizeof(buffer));
		_snprintf(out, size, "kills %ld/%ld bloom %d/%d held %d/%d", Pro.Kills, kills, Run.Bloom, bloom, Pro.Stocks[2].Held, held);
		return Pro.Kills == kills && Run.Bloom == bloom && Pro.Stocks[2].Held == held && Enabled;
	}
	if (!strcmp(cmd, "price")) { if (a >= 0 && a < STOCKS) Pro.Stocks[a].Price = b; return a >= 0 && a < STOCKS; }
	if (!strcmp(cmd, "expect_held")) { int h = a >= 0 && a < STOCKS ? Pro.Stocks[a].Held : -1; _snprintf(out, size, "%d", h); return h == b; }
	if (!strcmp(cmd, "expect_profit")) { _snprintf(out, size, "%ld", Pro.MarketProfit); return Pro.MarketProfit >= a; }
	if (!strcmp(cmd, "expect_graph")) { _snprintf(out, size, "open %d mask %d points %d", (int)GraphOpen, GraphMask, HistoryCount); return GraphOpen == (a != 0) && GraphMask == b && HistoryCount >= 2; }
	if (!strcmp(cmd, "expect_market_open")) { _snprintf(out, size, "%d", (int)Pro.MarketOpen); return Pro.MarketOpen == (a != 0); }
	if (!strcmp(cmd, "expect_prices")) {		// every price positive and the news line set
		bool fine = Pro.News[0] != 0;
		out[0] = 0;
		for (int i = 0; i < STOCKS; i++) { fine &= Pro.Stocks[i].Price >= 25; _snprintf(out + strlen(out), size - strlen(out), "%d ", Pro.Stocks[i].Price); }
		return fine;
	}
	if (!strcmp(cmd, "addkills")) { Pro.Kills += a; return 1; }
	if (!strcmp(cmd, "selectyard")) { TestBuilt = Yard() ? Yard()->As_Target() : TARGET_NONE; return TestBuilt != TARGET_NONE; }
	if (!strcmp(cmd, "expect_bonds")) { _snprintf(out, size, "bonds=%d lab=%d", Bonds_Held(), Pro.Lab); return Bonds_Held() == a && Pro.Lab == (b != 0); }
	if (!strcmp(cmd, "endbloom")) { Run.PhaseEnd = Frame; return Run.Phase == PHASE_BLOOM; }
	if (!strcmp(cmd, "expect_money")) { HouseClass * h = Player(); _snprintf(out, size, "%ld", h ? h->Available_Money() : -1); return h != NULL && h->Available_Money() >= a; }
	if (!strcmp(cmd, "expect_daily")) { _snprintf(out, size, "%lu", Pro.DailySeed); return (Pro.DailySeed != 0) == (a != 0); }
	if (!strcmp(cmd, "roll")) { _snprintf(out, size, "%d", Roll(0, 1000000)); return 1; }
	if (!strcmp(cmd, "expect_economy")) { _snprintf(out, size, "complex=%d difficulty=%d", Pro.Complex, Pro.Difficulty); return Pro.Complex == (a != 0) && Pro.Difficulty == b; }
	if (!strcmp(cmd, "complex")) { Pro.Complex = a != 0; return 1; }
	if (!strcmp(cmd, "skipsetup")) { if (Pro.Setup < 2) { Pro.OfferCount = 0; Pro.OfferKind = OFFER_UPGRADE; Setup_Done(); } return 1; }
	if (!strcmp(cmd, "expect_purity")) {		// a: density of every step harvested; b: expected purity
		static TechnoClass * dummy;
		Tracked t; memset(&t, 0, sizeof(t)); t.Weighted = a * 10; t.Amount = 10;
		int p = Purity(&t); (void)dummy;
		_snprintf(out, size, "%d", p);
		return p == b;
	}
	if (!strcmp(cmd, "build")) {				// a: 0 refinery, 1 silo, b cells east of the yard
		BuildingClass * yard = Yard(); HouseClass * h = Player();
		if (yard == NULL || h == NULL) return 0;
		CELL at = Coord_Cell(yard->Center_Coord());
		for (int r = 0; r < 10; r++) for (int dy = -r; dy <= r; dy++) {
			BuildingClass * nb = new BuildingClass(a == 0 ? STRUCT_REFINERY : a == 1 ? STRUCT_STORAGE : STRUCT_GTOWER, h->Class->House);
			if (nb == NULL) return 0;
			if (nb->Unlimbo(Cell_Coord(XY_Cell(Cell_X(at) + b + r, Cell_Y(at) + dy)))) { TestBuilt = nb->As_Target(); return 1; }
			delete nb;
		}
		return 0;
	}
	if (!strcmp(cmd, "select")) { BuildingClass * b = As_Building(TestBuilt); HouseClass * h = Player(); if (b && h) { HouseClass * was = PlayerPtr; PlayerPtr = h; for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h && Buildings.Ptr(i)->Is_Selected_By_Player(h)) Buildings.Ptr(i)->Unselect(); b->Select(); PlayerPtr = was; } return b != NULL && b->Is_Selected_By_Player(h); }
	if (!strcmp(cmd, "shop")) { TestPick = HUD_SHOP + a; return 1; }
	if (!strcmp(cmd, "expect_deflevel")) {		// a: level of the test building; b: its delay between shots, then raw damage 100 dealt
		BuildingClass * bb = As_Building(TestBuilt);
		int lv = bb ? Defence_Level(bb) : -1, rd = bb ? Rearm(bb, 30) : -1, dd = bb ? Defence_Damage(bb, 100) : -1;
		_snprintf(out, size, "level %d rearm %d damage %d", lv, rd, dd);
		return lv == a && rd == (lv >= 2 ? 20 : 30) && dd == (lv >= 3 ? 150 : 100);
	}
	if (!strcmp(cmd, "expect_shop")) { HudView sv; memset(&sv, 0, sizeof(sv)); Fill_Shop(sv); _snprintf(out, size, "%s | %s | %s $%d | %s", sv.ShopTitle, sv.ShopNote, sv.ShopItem[0], sv.ShopCost[0], sv.ShopTips[0].Effect); return sv.ShopCount > 0; }
	if (!strcmp(cmd, "expect_upgrade")) { BuildingClass * b = As_Building(TestBuilt); Tracked * tr = b ? Track(b, false) : NULL; _snprintf(out, size, "%d", tr ? tr->Upgrade : -1); return tr != NULL && tr->Upgrade == a; }
	if (!strcmp(cmd, "expect_capacity")) { HouseClass * h = Player(); _snprintf(out, size, "capacity=%ld bonus=%ld", h ? h->Capacity : -1, Pro.CapacityBonus); return h != NULL && h->Capacity >= a; }
	if (!strcmp(cmd, "expect_bonus")) { _snprintf(out, size, "%ld", Pro.CapacityBonus); return Pro.CapacityBonus == a; }
	if (!strcmp(cmd, "bail")) {					// pay a bail of a credits at the test refinery from a harvester whose load has density b
		BuildingClass * b2 = As_Building(TestBuilt); HouseClass * h = Player();
		if (b2 == NULL || h == NULL) return 0;
		UnitClass * hv = NULL;
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h && *Units.Ptr(i) == UNIT_HARVESTER) hv = Units.Ptr(i);
		if (hv == NULL) { hv = new UnitClass(UNIT_HARVESTER, h->Class->House); if (hv == NULL || !Scan_Place_Object(hv, Coord_Cell(b2->Center_Coord()))) return 0; }
		On_Harvest(hv, b, 10);
		LastPaid = Refinery_Bail(b2, hv, a);
		_snprintf(out, size, "paid %d", LastPaid);
		return 1;
	}
	if (!strcmp(cmd, "expect_paid")) { _snprintf(out, size, "%d", LastPaid); return LastPaid == a; }
	if (!strcmp(cmd, "expect_hot")) { BuildingClass * b = As_Building(TestBuilt); Tracked * tr = b ? Track(b, false) : NULL; _snprintf(out, size, "heat=%d hot=%d", tr ? tr->Heat : -1, tr ? tr->Hot : -1); return tr != NULL && tr->Hot == (a != 0); }
	if (!strcmp(cmd, "overflow")) { HouseClass * h = Player(); long before = Count_Tiberium(); Overflow(h, a); _snprintf(out, size, "%ld -> %ld", before, Count_Tiberium()); return Count_Tiberium() > before; }
	if (!strcmp(cmd, "expect_damage")) { BuildingClass * b = As_Building(TestBuilt); int d = b ? Scale_Damage(b, 100) : -1; _snprintf(out, size, "%d", d); return d == a; }
	if (!strcmp(cmd, "pick")) { TestPick = a; return 1; }
	if (!strcmp(cmd, "addxp")) { Add_XP(a); return 1; }
	if (!strcmp(cmd, "expect_level")) { _snprintf(out, size, "%d xp=%d/%d", Pro.Level, Pro.XP, XP_Needed()); return Pro.Level >= a; }
	if (!strcmp(cmd, "expect_offer")) { _snprintf(out, size, "%d serial=%d", Pro.OfferCount, Pro.OfferSerial); return Pro.OfferCount == a; }
	if (!strcmp(cmd, "expect_picked")) { int n = 0; for (int c = 0; c < CARD_COUNT; c++) n += Pro.Stacks[c]; _snprintf(out, size, "%d", n); return n >= a; }
	if (!strcmp(cmd, "give")) { Apply_Card(a); return 1; }
	if (!strcmp(cmd, "expect_special")) {		// a: 0 ion cannon, 1 nuke, 2 airstrike; ready to fire
		HouseClass * h = Player();
		SuperClass * s = h == NULL ? NULL : a == 0 ? &h->IonCannon : a == 1 ? &h->NukeStrike : &h->AirStrike;
		bool ready = s != NULL && s->Is_Present() && s->Is_Ready();
		_snprintf(out, size, "present=%d ready=%d", s ? (int)s->Is_Present() : -1, (int)ready);
		return ready;
	}
	if (!strcmp(cmd, "expect_army")) {			// at least a soldiers and b vehicles of yours
		HouseClass * h = Player();
		int men = 0, cars = 0;
		for (int i = 0; i < Infantry.Count(); i++) men += Infantry.Ptr(i)->House == h;
		for (int i = 0; i < Units.Count(); i++) cars += Units.Ptr(i)->House == h;
		_snprintf(out, size, "%d soldiers, %d vehicles", men, cars);
		return men >= a && cars >= b;
	}
	if (!strcmp(cmd, "expect_offered")) {		// card a is never in a draft (b = 0) or may be
		int weight = Card_Weight(a);
		_snprintf(out, size, "weight %d", weight);
		return (weight > 0) == (b != 0);
	}
	if (!strcmp(cmd, "hurthero")) {				// hits the Commando for a; reports what is left
		TechnoClass * t = As_Techno(Pro.Hero);
		if (t == NULL) return 0;
		int d = a;
		t->Take_Damage(d, 0, WARHEAD_SA, NULL);
		t = As_Techno(Pro.Hero);
		_snprintf(out, size, "strength %d", t ? (int)t->Strength : 0);
		return (t != NULL) == (b != 0);
	}
	if (!strcmp(cmd, "expect_credits_rise")) {	// money went up by at least a since the last check
		static long before = 0;
		HouseClass * h = Player();
		long now = h ? h->Available_Money() : 0;
		bool up = now - before >= a;
		_snprintf(out, size, "%ld -> %ld", before, now);
		before = now;
		return up || a == 0;
	}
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
	if (!strcmp(cmd, "calmend")) { Run.Phase = PHASE_CALM; Run.PhaseEnd = Frame + a * Second; return 1; }
	if (!strcmp(cmd, "expect_forecast")) {	// a 1: the coming bloom's trees are picked; 2: the bloom began from them
		_snprintf(out, size, "next=%d phase=%d sources=%d", Run.NextCount, Run.Phase, Run.SourceCount);
		if (a == 1) { TestCell = Run.NextCount > 0 ? Run.Next[0] : 0; return Run.NextCount > 0; }
		return Run.Phase == PHASE_BLOOM && Run.NextCount == 0 && Run.SourceCount > 0 && Run.Sources[0] == TestCell;
	}
	if (!strcmp(cmd, "treecleared")) {		// a blossom field that was there is gone: the field bounty pays next second
		BuildingClass * y = Yard();
		if (y == NULL) return 0;
		CELL c = XY_Cell(Cell_X(Coord_Cell(y->Center_Coord())) + a, Cell_Y(Coord_Cell(y->Center_Coord())));
		Clear_Around(c, 3);
		Pro.TreeCount = 1; Pro.Trees[0] = c; Pro.TreeField[0] = 10;
		TestMoney = Pro.BountyPaid;
		return 1;
	}
	if (!strcmp(cmd, "expect_field_pay")) { _snprintf(out, size, "%ld", Pro.BountyPaid - TestMoney); return Pro.BountyPaid - TestMoney == a; }
	if (!strcmp(cmd, "tamecheck")) {			// of 200 hatchings next to the yard, how many would be tame
		BuildingClass * y = Yard();
		if (y == NULL) return 0;
		int tame = 0;
		for (int i = 0; i < 200; i++) tame += Hatch_Owner(Coord_Cell(y->Center_Coord())) != HOUSE_JP;
		_snprintf(out, size, "%d of 200", tame);
		return a ? tame >= 5 && tame <= 45 : tame == 0;
	}
	if (!strcmp(cmd, "tamespawn")) {
		BuildingClass * y = Yard(); HouseClass * h = Player();
		if (y == NULL || h == NULL) return 0;
		UnitClass * u = new UnitClass(UNIT_VICE, h->Class->House);
		if (u == NULL || !Scan_Place_Object(u, XY_Cell(Cell_X(Coord_Cell(y->Center_Coord())) + 3, Cell_Y(Coord_Cell(y->Center_Coord()))))) return 0;
		u->Assign_Mission(MISSION_HUNT);
		Tame(u);
		return 1;
	}
	if (!strcmp(cmd, "expect_tamed")) {
		int n = 0;
		for (int i = 0; i < 4; i++) n += As_Techno(Pro.Tamed[i]) != NULL;
		HouseClass * h = Player();
		int mine = 0;
		for (int i = 0; i < Units.Count(); i++) mine += *Units.Ptr(i) == UNIT_VICE && Units.Ptr(i)->House == h;
		_snprintf(out, size, "tamed %d, Visceroids of yours %d", n, mine);
		return n == a && mine == a;
	}
	if (!strcmp(cmd, "rumour")) { Start_Rumour(0, true); _snprintf(out, size, "%ld s", (Pro.ShockAt - Frame) / Second); return Pro.ShockAt - Frame == a * Second; }
	if (!strcmp(cmd, "dividends")) {			// a shares of Verdant pay b
		HouseClass * h = Player();
		if (h == NULL) return 0;
		for (int i = 0; i < STOCKS; i++) Pro.Stocks[i].Held = 0;
		Pro.Stocks[0].Held = a;
		long before = h->Available_Money();
		Pay_Dividends();
		_snprintf(out, size, "%ld", h->Available_Money() - before);
		return h->Available_Money() - before == b;
	}
	if (!strcmp(cmd, "strikefield")) {		// a ready airstrike aimed a cells east of the yard
		BuildingClass * y = Yard(); HouseClass * h = Player();
		if (y == NULL || h == NULL) return 0;
		TestCell = XY_Cell(Cell_X(Coord_Cell(y->Center_Coord())) + a, Cell_Y(Coord_Cell(y->Center_Coord())));
		TestMark = 0;
		for (int dy = -2; dy <= 2; dy++) for (int dx = -1; dx <= 2; dx++) TestMark += Is_Tiberium(XY_Cell(Cell_X(TestCell) + dx, Cell_Y(TestCell) + dy));
		bool fired = h->Place_Special_Blast(SPC_AIR_STRIKE, TestCell);
		_snprintf(out, size, "fired=%d tiberium=%ld aimed=%d", (int)fired, TestMark, Pro.DefoliantCell == TestCell);
		return fired && Pro.DefoliantCell == TestCell && TestMark > 0;
	}
	if (!strcmp(cmd, "expect_sprayed")) {
		long n = 0;
		for (int dy = -2; dy <= 2; dy++) for (int dx = -1; dx <= 2; dx++) n += Is_Tiberium(XY_Cell(Cell_X(TestCell) + dx, Cell_Y(TestCell) + dy));
		_snprintf(out, size, "%ld -> %ld, pending=%d", TestMark, n, Pro.DefoliantCell != 0);
		return Pro.DefoliantCell == 0 && n * 2 <= TestMark;
	}
	if (!strcmp(cmd, "expect_levelcost")) {	// a: percent of the usual level 2 price for the test building
		BuildingClass * b = As_Building(TestBuilt);
		if (b == NULL) return 0;
		int want = b->Class->Cost * 50 / 100 * a / 100;
		_snprintf(out, size, "%d (want %d)", Level_Cost(b, 2), want);
		return Level_Cost(b, 2) == want;
	}
	if (!strcmp(cmd, "scorchpay")) {			// Tiberium round the Commando, then Scorch: pays $2 a cell burned
		TechnoClass * t = As_Techno(Pro.Hero); HouseClass * h = Player();
		if (t == NULL || h == NULL) return 0;
		CELL c = Coord_Cell(t->Center_Coord());
		int cells = 0;
		for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) { CellClass & cell = Map[XY_Cell(Cell_X(c) + x, Cell_Y(c) + y)]; if (Can_Take_Tiberium(&cell)) Place_Tiberium(&cell, 6); }
		for (int y = -SCORCH_REACH; y <= SCORCH_REACH; y++) for (int x = -SCORCH_REACH; x <= SCORCH_REACH; x++) cells += Is_Tiberium(XY_Cell(Cell_X(c) + x, Cell_Y(c) + y));
		long before = h->Available_Money();
		Pro.PowerReady = Frame;
		bool used = Use_Power();
		long got = h->Available_Money() - before;
		_snprintf(out, size, "used=%d cells=%d paid=%ld", (int)used, cells, got);
		return used && cells > 0 && got == (a ? 2 * cells : 0);
	}
	if (!strcmp(cmd, "startrepair")) {		// the test building at half strength, repairing
		BuildingClass * b = As_Building(TestBuilt); HouseClass * h = Player();
		if (b == NULL || h == NULL) return 0;
		b->Strength = b->Class->MaxStrength / 2;
		b->IsRepairing = true;
		TestMoney = h->Available_Money();
		TestMark = b->Strength;
		return 1;
	}
	if (!strcmp(cmd, "expect_repair")) {		// a 1: repaired for free; 0: repaired and paid for
		BuildingClass * b = As_Building(TestBuilt); HouseClass * h = Player();
		if (b == NULL || h == NULL) return 0;
		long spent = TestMoney - h->Available_Money();
		_snprintf(out, size, "strength %ld -> %d, spent %ld", TestMark, (int)b->Strength, spent);
		return b->Strength > TestMark && (a ? spent <= 0 : spent > 0);
	}
	if (!strcmp(cmd, "expect_hero2")) { TechnoClass * t = As_Techno(Pro.Hero2); _snprintf(out, size, "%d", t != NULL); return (t != NULL) == (a != 0); }
	if (!strcmp(cmd, "soldierontib")) {		// a Minigunner standing in Tiberium about a cells south of the yard
		BuildingClass * y = Yard();
		if (y == NULL) return 0;
		CELL c = XY_Cell(Cell_X(Coord_Cell(y->Center_Coord())) - 4, Cell_Y(Coord_Cell(y->Center_Coord())) + a);
		for (int r = 0; r < 40; r++) {
			CellClass & cell = Map[XY_Cell(Cell_X(c) + r % 10, Cell_Y(c) + r / 10)];
			if (!Can_Take_Tiberium(&cell)) continue;
			Place_Tiberium(&cell, 6);
			InfantryClass * s2 = Put_Soldier(INFANTRY_E1, cell.Cell_Number());
			if (s2 == NULL) return 0;
			TestSoldier = s2->As_Target();
			_snprintf(out, size, "tiberium=%d", (int)Is_Tiberium(Coord_Cell(s2->Center_Coord())));
			return Is_Tiberium(Coord_Cell(s2->Center_Coord()));
		}
		return 0;
	}
	if (!strcmp(cmd, "noxp")) { TestNoXP = a != 0; return 1; }
	if (!strcmp(cmd, "tibstep")) { InfantryClass * t = As_Infantry(TestSoldier); if (t) t->Per_Cell_Process(true); return t != NULL; }
	if (!strcmp(cmd, "expect_soldier_full")) {
		TechnoClass * t = As_Techno(TestSoldier);
		int hp = t ? t->Strength : 0, full = t ? t->Techno_Type_Class()->MaxStrength : 1;
		_snprintf(out, size, "%d/%d", hp, full);
		return t != NULL && (hp == full) == (a != 0);
	}
	if (!strcmp(cmd, "expect_nobites")) { _snprintf(out, size, "%ld", Run.WallBites); return Run.WallBites == 0; }
	if (!strcmp(cmd, "chainset")) {			// a soldier of yours between two Visceroids; the first dies
		BuildingClass * y = Yard(); HouseClass * h = Player();
		if (y == NULL || h == NULL) return 0;
		CELL c = XY_Cell(Cell_X(Coord_Cell(y->Center_Coord())), Cell_Y(Coord_Cell(y->Center_Coord())) - 4);
		InfantryClass * man = Put_Soldier(INFANTRY_E1, c);
		UnitClass * va = new UnitClass(UNIT_VICE, HOUSE_JP), * vb = new UnitClass(UNIT_VICE, HOUSE_JP);
		if (man == NULL || va == NULL || vb == NULL) return 0;
		if (!Scan_Place_Object(va, XY_Cell(Cell_X(c) + 1, Cell_Y(c))) || !Scan_Place_Object(vb, XY_Cell(Cell_X(c) - 1, Cell_Y(c)))) return 0;
		TestSoldier = man->As_Target();
		TestVice = vb->As_Target();
		TestMark = vb->Strength;
		int d = 10000; va->Take_Damage(d, 0, WARHEAD_HE, NULL);
		_snprintf(out, size, "blasts queued %d", BlastCount);
		return BlastCount > 0;
	}
	if (!strcmp(cmd, "expect_chain")) {		// a 1: the soldier is unhurt and the other Visceroid took double
		TechnoClass * man = As_Techno(TestSoldier), * vb = As_Techno(TestVice);
		int hp = man ? man->Strength : 0, full = man ? man->Techno_Type_Class()->MaxStrength : 1, vhp = vb ? vb->Strength : 0;
		_snprintf(out, size, "soldier %d/%d, Visceroid %ld -> %d", hp, full, TestMark, vhp);
		return a ? hp == full && vhp < TestMark : hp < full;
	}
	if (!strcmp(cmd, "harvbait")) {			// a Visceroids b cells (default 2) either side of the player's harvester, each told to attack it
		HouseClass * h = Player();
		if (h == NULL) return 0;
		UnitClass * hv = NULL;
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h && *Units.Ptr(i) == UNIT_HARVESTER) hv = Units.Ptr(i);
		if (hv == NULL) {
			hv = new UnitClass(UNIT_HARVESTER, h->Class->House);
			if (hv == NULL || !Scan_Place_Object(hv, XY_Cell(Map.MapCellX + Map.MapCellWidth / 2, Map.MapCellY + Map.MapCellHeight / 2))) return 0;
		}
		TestHarv = hv->As_Target();
		TestHarvHealth = hv->Strength;
		CELL at = Coord_Cell(hv->Center_Coord());
		int n = 0, off = b > 0 ? b : 2;
		for (int i = 0; i < a; i++) {
			UnitClass * u = new UnitClass(UNIT_VICE, HOUSE_JP);
			if (u == NULL) break;
			if (!Scan_Place_Object(u, XY_Cell(Cell_X(at) + (i % 2 ? off : -off), Cell_Y(at) + i / 2 - 1))) { delete u; continue; }
			u->Assign_Mission(MISSION_HUNT);
			u->Override_Mission(MISSION_ATTACK, TestHarv, TARGET_NONE);
			n += u->TarCom == TestHarv;
		}
		_snprintf(out, size, "%d took the harvester as a target", n);
		return n == 0 || TestNoIgnore;
	}
	if (!strcmp(cmd, "expect_harv_safe")) {	// a: 1 the harvester is untouched and untargeted, 0 it was hurt
		UnitClass * hv = As_Unit(TestHarv);
		int aiming = 0, vice = 0, busy = 0;
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (*u != UNIT_VICE) continue;
			vice++;
			aiming += TestHarv != TARGET_NONE && (u->TarCom == TestHarv || u->NavCom == TestHarv);
			busy += Target_Legal(u->TarCom);
		}
		int hp = hv ? hv->Strength : 0;
		_snprintf(out, size, "health %d/%d visceroids %d aiming at it %d with other targets %d", hp, TestHarvHealth, vice, aiming, busy);
		return a ? (hv != NULL && hp == TestHarvHealth && aiming == 0) : (hv == NULL || hp < TestHarvHealth);
	}
	if (!strcmp(cmd, "burstnear")) {			// every Visceroid near the harvester dies where it stands
		UnitClass * hv = As_Unit(TestHarv);
		if (hv == NULL) return 0;
		int n = 0;
		for (int i = Units.Count() - 1; i >= 0; i--) {
			UnitClass * u = Units.Ptr(i);
			if (*u != UNIT_VICE || Cells_Apart(Coord_Cell(u->Center_Coord()), Coord_Cell(hv->Center_Coord())) > 4) continue;
			int d = 10000; u->Take_Damage(d, 0, WARHEAD_HE, NULL); n++;
		}
		_snprintf(out, size, "%d", n);
		return n > 0;
	}
	if (!strcmp(cmd, "ignoreoff")) { TestNoIgnore = a != 0; return 1; }
	if (!strcmp(cmd, "expect_kills")) { _snprintf(out, size, "%ld", Pro.Kills); return Pro.Kills >= a; }
	if (!strcmp(cmd, "expect_cleared")) { _snprintf(out, size, "%ld", Pro.Cleared); return Pro.Cleared >= a; }
	if (!strcmp(cmd, "markframe")) { TestFrame = Frame; return 1; }
	if (!strcmp(cmd, "expect_frames_since")) { _snprintf(out, size, "%ld", Frame - TestFrame); return Frame - TestFrame >= a && Frame - TestFrame <= b; }	// since markframe, from A to B
	if (!strcmp(cmd, "expect_countdown")) { _snprintf(out, size, "%d", Hud_Countdown()); return Hud_Countdown() >= a && Hud_Countdown() <= b; }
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
	if (!strcmp(cmd, "wallring")) {			// a ring of walls, type b (0 sandbag, 1 concrete), a cells from the yard
		BuildingClass * yard = Yard();
		if (yard == NULL) return 0;
		CELL at = Coord_Cell(yard->Center_Coord());
		int n = 0;
		Clear_Around(at, a - 1);			// only Tiberium that gets past the walls counts
		for (int y = -a; y <= a; y++) for (int x = -a; x <= a; x++) {
			if (abs(x) != a && abs(y) != a) continue;
			CELL c = XY_Cell(Cell_X(at) + x, Cell_Y(at) + y);
			CellClass & cell = Map[c];
			if (cell.Cell_Object() != NULL) continue;
			if (cell.Overlay != OVERLAY_NONE) { cell.Overlay = OVERLAY_NONE; cell.OverlayData = 0; }
			new OverlayClass(b ? OVERLAY_BRICK_WALL : OVERLAY_SANDBAG_WALL, c, Player()->Class->House);
			n++;
		}
		_snprintf(out, size, "%d walls", n);
		return n > 0;
	}
	if (!strcmp(cmd, "fieldnear")) {			// a dense field a cells east of the yard becomes the only bloom source
		BuildingClass * yard = Yard();
		if (yard == NULL) return 0;
		CELL at = XY_Cell(Cell_X(Coord_Cell(yard->Center_Coord())) + a, Cell_Y(Coord_Cell(yard->Center_Coord())));
		for (int y = -2; y <= 2; y++) for (int x = 0; x <= 3; x++) {
			CellClass & cell = Map[XY_Cell(Cell_X(at) + x, Cell_Y(at) + y)];
			if (Can_Take_Tiberium(&cell)) Place_Tiberium(&cell, 11);
		}
		Run.Sources[0] = XY_Cell(Cell_X(at) + 1, Cell_Y(at));
		Run.SourceCount = 1;
		return 1;
	}
	if (!strcmp(cmd, "expect_inside")) {		// Tiberium cells less than a cells from the yard
		BuildingClass * yard = Yard();
		if (yard == NULL) return 0;
		CELL at = Coord_Cell(yard->Center_Coord());
		int n = 0;
		for (int y = -(a - 1); y < a; y++) for (int x = -(a - 1); x < a; x++) n += Is_Tiberium(XY_Cell(Cell_X(at) + x, Cell_Y(at) + y));
		_snprintf(out, size, "%d inside, bites=%ld spores=%ld", n, Run.WallBites, Run.Spores);
		return n >= b;
	}
	if (!strcmp(cmd, "expect_bites")) { _snprintf(out, size, "%ld", Run.WallBites); return Run.WallBites >= a; }
	if (!strcmp(cmd, "setbloom")) { Run.Bloom = a; return 1; }
	if (!strcmp(cmd, "expect_ai_gone")) {
		int left = 0;
		for (int i = 0; i < Units.Count(); i++) left += !Units.Ptr(i)->House->IsHuman && Units.Ptr(i)->House->Class->House != HOUSE_JP;
		for (int i = 0; i < Buildings.Count(); i++) left += !Buildings.Ptr(i)->House->IsHuman && Buildings.Ptr(i)->House->Class->House != HOUSE_JP && Buildings.Ptr(i)->House->Class->House != HOUSE_NEUTRAL;
		for (int i = 0; i < Infantry.Count(); i++) left += !Infantry.Ptr(i)->House->IsHuman && Infantry.Ptr(i)->House->Class->House != HOUSE_NEUTRAL;
		_snprintf(out, size, "removed=%d left=%d", AIRemoved, left);
		return AIRemoved >= a && left == 0;
	}
	if (!strcmp(cmd, "expect_base")) {			// a: 0 GDI, 1 Nod
		HouseClass * h = Player();
		if (h == NULL) return 0;
		int count[STRUCT_COUNT] = {0}, harvesters = 0, tanks = 0, gunners = 0, flamers = 0, mcv = 0;
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h) count[*Buildings.Ptr(i)]++;
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h) { UnitType u = *Units.Ptr(i); harvesters += u == UNIT_HARVESTER; tanks += u == UNIT_MTANK || u == UNIT_LTANK; mcv += u == UNIT_MCV; }
		for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->House == h) { gunners += *Infantry.Ptr(i) == INFANTRY_E1; flamers += *Infantry.Ptr(i) == INFANTRY_E4; }
		bool nod = a != 0;
		_snprintf(out, size, "side=%s yard=%d power=%d barracks=%d hand=%d refinery=%d towers=%d turrets=%d harvesters=%d tanks=%d e1=%d e4=%d mcv=%d",
			h->ActLike == HOUSE_BAD ? "Nod" : "GDI", count[STRUCT_CONST], count[STRUCT_POWER], count[STRUCT_BARRACKS], count[STRUCT_HAND], count[STRUCT_REFINERY],
			count[STRUCT_GTOWER], count[STRUCT_TURRET], harvesters, tanks, gunners, flamers, mcv);
		return (h->ActLike == HOUSE_BAD) == nod && count[STRUCT_CONST] == 1 && count[STRUCT_POWER] == 2 && count[STRUCT_REFINERY] == 1 && harvesters >= 1 && tanks == 1 && mcv == 0
			&& (nod ? count[STRUCT_HAND] == 1 && count[STRUCT_TURRET] == 2 && gunners == 3 && flamers == 2 : count[STRUCT_BARRACKS] == 1 && count[STRUCT_GTOWER] == 2 && gunners == 4) && harvesters == 1 && tanks == 1;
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
