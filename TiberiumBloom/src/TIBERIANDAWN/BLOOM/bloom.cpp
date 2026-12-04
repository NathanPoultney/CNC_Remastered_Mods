/*
** Tiberium Bloom director.
**
** Between blooms the map is calm. During a bloom one or more blossom trees burst: Tiberium spreads from them quickly,
** creeping toward the nearest player building, the fields thicken, and the densest cells give birth to Visceroids.
*/
#include "../FUNCTION.H"
#include "bloom.h"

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

void Read_Scenario(char const * ini_buffer)
{
	memset(&Run, 0, sizeof(Run));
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

static int Live_Visceroids(void)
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

	if (Run.Phase == PHASE_CALM) {
		if (Frame >= Run.PhaseEnd) Begin_Bloom();
		return;
	}

	// Blooming: a few spreads a second from each source, more with every bloom.
	int per_second = 1 + Run.Bloom / 2;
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
		Run.PhaseEnd = Frame + CALM_SECONDS * Second;
		Tell("The bloom fades. The next comes in 30 seconds.", 6);
	}
}

// Dense fields pulse: the drawn frame rises and falls in a slow wave that runs across the map.
int Tiberium_Shape(int cell, int shape)
{
	if (!Enabled || shape < 4) return shape;
	int phase = (int)(Frame + Cell_X(cell) * 3 + Cell_Y(cell) * 2) % 24;
	int lift = phase < 12 ? phase / 6 : (23 - phase) / 6;		// 0, 1, 1, 0
	return min(shape + lift, 11);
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
	if (!strcmp(cmd, "god")) { God = a != 0; return 1; }
	if (!strcmp(cmd, "deploy")) {			// the player's MCV becomes a Construction Yard where it stands
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (u->House->IsHuman && *u == UNIT_MCV) return u->Try_To_Deploy();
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
	if (!strcmp(cmd, "expect_pulse")) {		// a dense cell draws differently at two moments
		int changed = 0;
		for (int i = 0; i < 24; i++) changed += Tiberium_Shape(XY_Cell(30, 30), 8) != Tiberium_Shape(XY_Cell(30, 30), 8) ? 0 : 1;
		int lo = 99, hi = -1;
		for (long f = 0; f < 24; f++) { long saved = Frame; Frame = f; int s = Tiberium_Shape(XY_Cell(30, 30), 8); Frame = saved; lo = min(lo, s); hi = max(hi, s); }
		_snprintf(out, size, "%d..%d", lo, hi);
		return hi > lo && hi <= 11 && Tiberium_Shape(XY_Cell(30, 30), 2) == 2;
	}
	if (!strcmp(cmd, "expect_jp_enemy")) {
		HouseClass * jp = HouseClass::As_Pointer(HOUSE_JP);
		HouseClass * p = Player();
		return jp != NULL && p != NULL && !jp->Is_Ally(p->Class->House) && !p->Is_Ally(HOUSE_JP);
	}
	return 0;
}
#endif
