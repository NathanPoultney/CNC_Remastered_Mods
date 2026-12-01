/*
** Antpocalypse: Endless Survival -- the survival director.
**
** Everything that changes during a run lives in one plain struct (Run), which is saved as a block.
** It holds TARGETs, house enums and frame numbers only: never pointers.
*/
#include "../function.h"		// win32lib has a function.h too
#include "../SidebarGlyphx.h"
#include "antpoc.h"

extern void Logic_Switch_Player_Context(HouseClass * house);
extern void Antpoc_Message(HouseClass * house, const char * text, float seconds);
extern void Antpoc_Ping(HouseClass * house, COORDINATE coord);

namespace Antpoc {

enum {
	SECOND = TICKS_PER_SECOND,
	MAX_HUMANS = 2,
	MAX_LIVE_ANTS = 55,
	MAX_BACKLOG = 120,				// unspawned ants carried between waves
	WP_SPAWN = 26, WP_SPAWN_COUNT = 16,
	WP_OBJECTIVE = 42, WP_OBJECTIVE_COUNT = 16,
	WP_BREACH = 58, WP_BREACH_COUNT = 8,
	SPAWN_CLEARANCE = 15,			// cells between a spawn point and any player building
	DROPOFF_RANGE = 8,				// cells from a Construction Yard that counts as home
	LULL = 45 * SECOND,
	FIGHT_LIMIT = 150 * SECOND,
	CURSE_WAVES = 5,
	STATE_VERSION = 1
};
static unsigned long const STATE_MAGIC = 0x50544E41UL;	// "ANTP"

static HousesType const ANT_HOUSE = HOUSE_BAD;

enum ModeType { MODE_OFF, MODE_SOLO, MODE_COOP };
enum { IN_SOLO = 1, IN_COOP = 2, IN_BOTH = 3 };
enum Rarity { COMMON, RARE, LEGENDARY };
enum WavePhase { WAVE_LULL, WAVE_SPAWNING, WAVE_FIGHTING };
enum ObjectiveType { OBJ_NONE, OBJ_EVAC, OBJ_RELAY, OBJ_CONVOY, OBJ_HIVE, OBJ_COUNT };
enum { CURSE_ACID = 1, CURSE_NIGHT = 2, CURSE_FRENZY = 4 };

enum CardType {
	// Instant
	CARD_CASH, CARD_ARMOR_DROP, CARD_ROCKET_DROP, CARD_REPAIR, CARD_NUKE, CARD_IRON, CARD_AIRSTRIKE, CARD_CHRONO,
	// Stats
	CARD_FIREPOWER, CARD_ARMOR, CARD_SPEED, CARD_INCOME, CARD_CHEAP, CARD_BUILD, CARD_ROF, CARD_GENERATOR,
	// Commander
	CARD_HERO_ROCKETS, CARD_HERO_AURA, CARD_HERO_SPRINT, CARD_HERO_PLATE, CARD_HERO_RESPAWN, CARD_HERO_REGEN, CARD_HERO_POWER,
	// Co-op only
	CARD_CONVOY, CARD_SWAP, CARD_JOINT, CARD_GRID,
	// Solo stand-ins for the co-op cards
	CARD_SOLO_CONVOY, CARD_SOLO_RECALL, CARD_SOLO_MARKET, CARD_SOLO_GRID,
	CARD_UPGRADES,
	// Curses: offered by vote, never in the upgrade pool
	CARD_CURSE_ACID = CARD_UPGRADES, CARD_CURSE_NIGHT, CARD_CURSE_FRENZY, CARD_CURSE_NONE,
	CARD_COUNT
};

struct CardDef { char const * Asset; char const * Name; char const * Effect; char Rare; char Modes; char MaxStacks; };

// MaxStacks 0 = no limit. Asset names key into RABUILDABLES.XML as RA_<asset>; 15 characters at most.
static CardDef const Cards[CARD_COUNT] = {
	{"AP_CASH",     "War Chest",       "instant credits",                     COMMON,    IN_BOTH, 0},
	{"AP_TANKS",    "Armor Drop",      "2 veteran tanks",                     COMMON,    IN_BOTH, 0},
	{"AP_ROCKETS",  "Rocket Squad",    "6 veteran rocket soldiers",           COMMON,    IN_BOTH, 0},
	{"AP_REPAIR",   "Field Repairs",   "full repair: buildings and units",    COMMON,    IN_BOTH, 0},
	{"AP_NUKE",     "A-Bomb",          "one free launch",                     LEGENDARY, IN_BOTH, 0},
	{"AP_IRON",     "Iron Curtain",    "one free use",                        RARE,      IN_BOTH, 0},
	{"AP_AIR",      "Airstrike",       "bombers hit the biggest ant pack",    COMMON,    IN_BOTH, 0},
	{"AP_CHRONO",   "Chronoshift",     "one free use",                        RARE,      IN_BOTH, 0},
	{"AP_FIRE",     "Hot Loads",       "+10% firepower",                      COMMON,    IN_BOTH, 8},
	{"AP_ARMOR",    "Plating",         "-8% damage taken",                    COMMON,    IN_BOTH, 8},
	{"AP_SPEED",    "Overdrive",       "+10% ground speed",                   COMMON,    IN_BOTH, 5},
	{"AP_INCOME",   "War Bonds",       "+4 credits per second",               COMMON,    IN_BOTH, 0},
	{"AP_CHEAP",    "Mass Production", "-8% costs",                           COMMON,    IN_BOTH, 5},
	{"AP_BUILD",    "Night Shift",     "-12% build time",                     COMMON,    IN_BOTH, 5},
	{"AP_ROF",      "Autoloaders",     "+10% rate of fire",                   RARE,      IN_BOTH, 6},
	{"AP_GEN",      "Generators",      "+150 power",                          COMMON,    IN_BOTH, 4},
	{"AP_HROCKET",  "Dual Rockets",    "Commander shots explode",             RARE,      IN_BOTH, 3},
	{"AP_HAURA",    "Repair Aura",     "Commander repairs nearby vehicles",   RARE,      IN_BOTH, 3},
	{"AP_HSPRINT",  "Sprint",          "Commander +20% speed",                COMMON,    IN_BOTH, 3},
	{"AP_HPLATE",   "Body Armor",      "Commander -25% damage taken",         COMMON,    IN_BOTH, 4},
	{"AP_HRESP",    "Fast Deploy",     "Commander returns 15s sooner",        COMMON,    IN_BOTH, 3},
	{"AP_HREGEN",   "Stimulants",      "Commander regenerates",               COMMON,    IN_BOTH, 3},
	{"AP_HPOWER",   "Marksman",        "Commander +25% firepower",            COMMON,    IN_BOTH, 4},
	{"AP_CONVOY",   "Supply Convoy",   "partner +$2500, you +2 credits/sec",  COMMON,    IN_COOP, 0},
	{"AP_SWAP",     "Chrono-Swap",     "8 vehicles to partner's beacon",      RARE,      IN_COOP, 0},
	{"AP_JOINT",    "Joint Research",  "unlock both tech trees",              RARE,      IN_COOP, 1},
	{"AP_GRID",     "Shared Grid",     "link both bases' power",              RARE,      IN_COOP, 1},
	{"AP_SCONVOY",  "Supply Drop",     "+$2000 and +2 credits/sec",           COMMON,    IN_SOLO, 0},
	{"AP_SRECALL",  "Recall",          "8 farthest vehicles return home",     RARE,      IN_SOLO, 0},
	{"AP_SMARKET",  "Black Market",    "-15% costs",                          RARE,      IN_SOLO, 2},
	{"AP_SGRID",    "Backup Grid",     "no brownout above half power",        RARE,      IN_SOLO, 1},
	{"AP_CACID",    "Curse: Acid",     "ants explode, +30% XP",               COMMON,    IN_BOTH, 0},
	{"AP_CNIGHT",   "Curse: Night",    "shroud, -40% sight, +40% XP",         COMMON,    IN_BOTH, 0},
	{"AP_CFRENZY",  "Curse: Frenzy",   "ants +50% speed -25% HP, +25% XP",    COMMON,    IN_BOTH, 0},
	{"AP_CNONE",    "No Curse",        "decline",                             COMMON,    IN_BOTH, 0},
};

struct PlayerState {
	HousesType House;
	TARGET Hero;
	long RespawnFrame;			// 0 = not waiting
	int Queued, QueuedRare;		// drafts owed
	int OfferCount;				// 0 = nothing on offer
	int Offer[4];
	bool OfferIsVote;
	int Vote;					// curse card picked, -1 = not yet
	int Stacks[CARD_UPGRADES];
	int IncomePerSecond;
	bool BothTech;
};

struct RunState {
	unsigned long Magic;
	unsigned long Size;
	int Version;
	int Mode;
	int PlayerCount;
	PlayerState Players[MAX_HUMANS];
	int XP, Level;
	// waves
	int Wave, Phase;
	long PhaseEnd, NextSpawn;
	int Pending[ROLE_COUNT];
	int QueensAlive, NoSapperUntil;
	// objective
	int Objective;
	CELL ObjectiveCell;
	long ObjectiveEnd, NextObjective;
	TARGET ObjectiveTargets[4];
	int ObjectivePlayer, ObjectiveHold, ObjectiveDone;
	// breach
	long BreachFrame, NextBreach;
	CELL BreachCell;
	// curses
	int Curses, CurseEnd;
	long VoteEnd;
	// deaths whose blast is applied on the next tick, outside the damage call that caused them
	int BlastCount;
	COORDINATE Blasts[32];
};

static RunState Run;
static bool Enabled;				// the current map carries the marker section
static bool BlastFromAcid;			// acid never hurts ants
static CCINIClass * DefaultRules;
#ifdef ANTPOC_TEST
static bool TestGod;
#endif

/*
** Stats. Ants have no section in RULES.INI, so these apply before the map's own sections, which can override them.
** Ants use their own warhead and weapons: overriding Super or TeslaZap would also change player Tesla coils.
*/
static char const DefaultRulesText[] =
	"[AntBite]\nSpread=1\nWall=yes\nWood=yes\nVerses=100%,100%,90%,75%,60%\nInfDeath=2\n"
	"[Mandible]\nDamage=40\nROF=20\nRange=1.5\nProjectile=Invisible\nSpeed=100\nWarhead=AntBite\nReport=ANTBITE\n"
	"[AntSpit]\nDamage=45\nROF=50\nRange=3.5\nProjectile=Fireball\nSpeed=12\nWarhead=Fire\nReport=FIREBL3\n"
	"[AntZap]\nDamage=35\nROF=25\nRange=1.75\nProjectile=Invisible\nSpeed=100\nWarhead=AntBite\nReport=ANTBITE\n"
	"[ANT1]\nName=Warrior Ant\nPrimary=Mandible\nStrength=125\nArmor=heavy\nTechLevel=-1\nSight=3\nSpeed=7\nOwner=ussr\nCost=700\nPoints=10\nROT=8\nTracked=yes\nCrewed=no\nNoMovingFire=yes\nGuardRange=5\n"
	"[ANT2]\nName=Fire Ant\nPrimary=AntSpit\nStrength=75\nArmor=heavy\nTechLevel=-1\nSight=3\nSpeed=7\nOwner=ussr\nCost=700\nPoints=14\nROT=6\nTracked=yes\nCrewed=no\nNoMovingFire=yes\nGuardRange=5\n"
	"[ANT3]\nName=Scout Ant\nPrimary=AntZap\nStrength=85\nArmor=light\nTechLevel=-1\nSight=3\nSpeed=9\nOwner=ussr\nCost=700\nPoints=8\nROT=9\nTracked=yes\nCrewed=no\nNoMovingFire=yes\nGuardRange=5\n"
	"[QUEE]\nName=Ant Hive\nStrength=800\nArmor=wood\nTechLevel=-1\nSight=3\nPoints=60\nCapturable=no\nCrewed=no\nBib=no\n"
	"[E7]\nPrimary=Vulcan\nSecondary=Dragon\nStrength=350\nArmor=flak\nTechLevel=-1\nSight=6\nSpeed=6\nC4=yes\nInfiltrate=yes\n"
	"[GNRL]\nName=Volkov\nPrimary=ChainGun\nSecondary=MammothTusk\nStrength=450\nArmor=light\nTechLevel=-1\nSight=6\nSpeed=5\nC4=yes\nInfiltrate=yes\n";

/*
** ---------------------------------------------------------------- helpers
*/
bool Active(void) { return Enabled && Run.Mode != MODE_OFF; }

static HouseClass * House_Of(PlayerState const & p) { return HouseClass::As_Pointer(p.House); }

static bool Alive(PlayerState const & p)
{
	HouseClass * h = House_Of(p);
	return h != NULL && h->IsHuman && !h->IsDefeated;
}

static PlayerState * Player_For(HouseClass const * house)
{
	if (house == NULL) return NULL;
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (Run.Players[i].House == house->Class->House) return &Run.Players[i];
	}
	return NULL;
}

int Humans_Alive(void)
{
	int n = 0;
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (Alive(Run.Players[i])) n++;
	}
	return n;
}

static void Tell(PlayerState const & p, char const * text, float seconds)
{
	if (Alive(p)) Antpoc_Message(House_Of(p), text, seconds);
}

static void Tell_All(char const * text, float seconds, VoxType vox = VOX_NONE)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		Tell(Run.Players[i], text, seconds);
		if (vox != VOX_NONE && Alive(Run.Players[i])) Speak(vox, House_Of(Run.Players[i]));
	}
}

static void Ping_All(CELL cell)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (Alive(Run.Players[i])) Antpoc_Ping(House_Of(Run.Players[i]), Cell_Coord(cell));
	}
}

static int Cells_Apart(CELL a, CELL b)
{
	return Distance(Cell_Coord(a), Cell_Coord(b)) / CELL_LEPTON_W;
}

static bool Is_Ant(TechnoClass const * t)
{
	return t != NULL && t->What_Am_I() == RTTI_UNIT && ((UnitClass const *)t)->AntRole != ROLE_NONE;
}

static int Live_Ants(void)
{
	int n = 0;
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (Is_Ant(u) && !u->IsInLimbo) n++;
	}
	return n;
}

static BuildingClass * Construction_Yard(HousesType house)
{
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b != NULL && !b->IsInLimbo && b->Strength > 0 && b->House->Class->House == house && *b == STRUCT_CONST) return b;
	}
	return NULL;
}

// Where a player's reinforcements appear: Construction Yard, else MCV, else any building.
static CELL Home_Cell(HousesType house)
{
	TechnoClass * at = Construction_Yard(house);
	for (int i = 0; at == NULL && i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (u != NULL && !u->IsInLimbo && u->House->Class->House == house && *u == UNIT_MCV) at = u;
	}
	for (int i = 0; at == NULL && i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b != NULL && !b->IsInLimbo && b->House->Class->House == house) at = b;
	}
	return at != NULL ? Coord_Cell(at->Center_Coord()) : 0;
}

static bool Far_From_Yards(CELL cell, int range)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		CELL home = Home_Cell(Run.Players[i].House);
		if (home != 0 && Cells_Apart(cell, home) < range) return false;
	}
	return true;
}

static int Nearest_Player(CELL cell)
{
	int best = -1, bestdist = 0x7FFF;
	for (int i = 0; i < Run.PlayerCount; i++) {
		CELL home = Alive(Run.Players[i]) ? Home_Cell(Run.Players[i].House) : 0;
		if (home == 0) continue;
		int d = Cells_Apart(home, cell);
		if (d < bestdist) { bestdist = d; best = i; }
	}
	return best;
}

static bool Near_A_Yard(CELL cell)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		BuildingClass * b = Construction_Yard(Run.Players[i].House);
		if (b != NULL && Cells_Apart(cell, Coord_Cell(b->Center_Coord())) <= DROPOFF_RANGE) return true;
	}
	return false;
}

static CELL Random_Waypoint(int first, int count)
{
	int start = Random_Pick(0, count - 1);
	for (int i = 0; i < count; i++) {
		CELL c = Scen.Waypoint[first + (start + i) % count];
		if (c > 0) return c;
	}
	return 0;
}

// Places a techno on the nearest free cell. Deletes it and returns false when there is no room.
static bool Place(TechnoClass * t, CELL near_cell, SpeedType speed)
{
	if (t == NULL) return false;
	ScenarioInit++;
	for (int i = 0; i < 5; i++) {
		CELL c = Map.Nearby_Location(near_cell, speed, -1, MZONE_NORMAL, false, i);
		if (c != 0 && t->Unlimbo(Cell_Coord(c), DIR_S)) {
			ScenarioInit--;
			t->IsLocked = true;
			return true;
		}
	}
	ScenarioInit--;
	delete t;
	return false;
}

static UnitClass * Spawn_Unit(UnitType type, HousesType house, CELL cell)
{
	UnitClass * u = new UnitClass(type, house);
	return Place(u, cell, SPEED_TRACK) ? u : NULL;
}

static InfantryClass * Spawn_Infantry(InfantryType type, HousesType house, CELL cell)
{
	InfantryClass * n = new InfantryClass(type, house);
	return Place(n, cell, SPEED_FOOT) ? n : NULL;
}

static void Blast(COORDINATE coord, int damage, WarheadType warhead)
{
	new AnimClass(Combat_Anim(damage, warhead, LAND_CLEAR), coord);
	Explosion_Damage(coord, damage, NULL, warhead);
}

/*
** ---------------------------------------------------------------- rules and lifecycle
*/
static void Apply_Rules(void)
{
	if (DefaultRules == NULL) {
		DefaultRules = new CCINIClass;
		BufferStraw straw(DefaultRulesText, sizeof(DefaultRulesText) - 1);
		DefaultRules->Load(straw, false);
	}
	Rule.Objects(*DefaultRules);
}

void Read_Scenario(CCINIClass & ini)
{
	memset(&Run, 0, sizeof(Run));
	Enabled = Session.Type == GAME_GLYPHX_MULTIPLAYER && ini.Is_Present("Antpocalypse");
	if (Enabled) Apply_Rules();
}

void Reapply_Rules(void)
{
	if (Enabled) Apply_Rules();
}

static bool Is_Soviet(HouseClass const * h)
{
	return ((1L << h->ActLike) & HOUSEF_SOVIET) != 0;
}

static void Spawn_Hero(PlayerState & p, CELL at);
static BuildingClass * Spawn_Building(StructType type, HousesType house, CELL cell, bool instant = true);

void Start_Match(void)
{
	if (!Enabled) return;
	memset(&Run, 0, sizeof(Run));
	Run.Magic = STATE_MAGIC;
	Run.Size = sizeof(Run);
	Run.Version = STATE_VERSION;

	ScenarioInit++;
	for (int i = 0; i < Session.Players.Count(); i++) {
		HousesType id = Session.Players[i]->Player.ID;
		HouseClass * h = HouseClass::As_Pointer(id);
		if (h == NULL) continue;
		if (h->IsHuman && Run.PlayerCount < MAX_HUMANS) {
			PlayerState & p = Run.Players[Run.PlayerCount++];
			p.House = id;
			p.Vote = -1;
			p.IncomePerSecond = 3;
		} else {
			/*
			** A lobby that insists on an opponent gives us a filler AI. It plays no part: remove everything it owns.
			** It is marked defeated first so its house logic never reports an elimination.
			*/
			h->IsDefeated = true;
			h->IsStarted = h->IsBaseBuilding = h->IsAlerted = false;
			h->IQ = 0;
			for (int k = Units.Count() - 1; k >= 0; k--) if (Units.Ptr(k)->House->Class->House == id) delete Units.Ptr(k);
			for (int k = Infantry.Count() - 1; k >= 0; k--) if (Infantry.Ptr(k)->House->Class->House == id) delete Infantry.Ptr(k);
			for (int k = Vessels.Count() - 1; k >= 0; k--) if (Vessels.Ptr(k)->House->Class->House == id) delete Vessels.Ptr(k);
			for (int k = Buildings.Count() - 1; k >= 0; k--) if (Buildings.Ptr(k)->House->Class->House == id) delete Buildings.Ptr(k);
		}
	}
	Run.Mode = Run.PlayerCount == 1 ? MODE_SOLO : MODE_COOP;

	HouseClass * ants = HouseClass::As_Pointer(ANT_HOUSE);
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		HouseClass * h = House_Of(p);
		for (int k = 0; k < Run.PlayerCount; k++) {
			if (k != i) h->Make_Ally(Run.Players[k].House);
		}
		if (ants != NULL) {
			h->Make_Enemy(ANT_HOUSE);
			ants->Make_Enemy(p.House);
		}
		if (Run.Mode == MODE_SOLO) {
			p.BothTech = true;
			h->Credits += h->Credits / 4;
		}
	}
	if (ants != NULL) {
		ants->RemapColor = PCOLOR_RED;
		// Only lobby players get Assign_Handicap. Left alone, every multiplier here is zero and ants can neither turn nor bite.
		ants->FirepowerBias = ants->GroundspeedBias = ants->AirspeedBias = ants->ArmorBias = 1;
		ants->ROFBias = ants->CostBias = ants->BuildSpeedBias = 1;
		ants->GroundspeedBias *= Rule.GameSpeedBias;
	}
	ScenarioInit--;

	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		// The stock start is an MCV. Swap it for a Construction Yard; if no site fits, the player keeps the MCV.
		for (int k = 0; k < Units.Count(); k++) {
			UnitClass * u = Units.Ptr(k);
			if (u == NULL || u->IsInLimbo || u->House->Class->House != p.House || *u != UNIT_MCV) continue;
			CELL at = Coord_Cell(u->Coord);
			u->Limbo();
			BuildingClass * yard = Spawn_Building(STRUCT_CONST, p.House, XY_Cell(Cell_X(at) - 1, Cell_Y(at) - 1), false);
			if (yard != NULL) {
				yard->Revealed(House_Of(p));
				House_Of(p)->IsStarted = true;
				delete u;
			} else {
				Place(u, at, SPEED_WHEEL);
			}
			break;
		}
		Spawn_Hero(p, Home_Cell(p.House));
	}

	Run.Phase = WAVE_LULL;
	Run.PhaseEnd = Frame + 2 * LULL;
	Run.NextObjective = Frame + 240 * SECOND;
	Run.NextBreach = Frame + 300 * SECOND;
}

void Save_State(unsigned char * buffer, int size)
{
	if (Active() && size >= (int)sizeof(Run)) memcpy(buffer, &Run, sizeof(Run));
}

void Load_State(unsigned char const * buffer, int size)
{
	Enabled = false;
	memset(&Run, 0, sizeof(Run));
	if (size < (int)sizeof(Run)) return;
	RunState in;
	memcpy(&in, buffer, sizeof(in));
	if (in.Magic != STATE_MAGIC || in.Size != sizeof(Run) || in.Version != STATE_VERSION) return;
	Run = in;
	Enabled = true;
}

/*
** ---------------------------------------------------------------- engine rules
*/
bool Both_Tech(HouseClass const * house)
{
	if (!Active()) return false;
	PlayerState * p = Player_For(house);
	return p != NULL && p->BothTech;
}

void Adjust_Power(HouseClass const * house, int & power, int & drain)
{
	PlayerState * p = Player_For(house);
	if (p == NULL) return;
	power += 150 * p->Stacks[CARD_GENERATOR];
	bool linked = false;
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (Run.Players[i].Stacks[CARD_GRID] > 0) linked = true;
	}
	if (linked) {
		for (int i = 0; i < Run.PlayerCount; i++) {
			PlayerState & o = Run.Players[i];
			if (&o == p || !Alive(o)) continue;
			// "Not shut down unless BOTH lose power": a partner with enough power carries this base.
			HouseClass * h = House_Of(o);
			int opower = h->Power + 150 * o.Stacks[CARD_GENERATOR];
			if (opower >= h->Drain && opower > 0) { power = drain; return; }
			power += opower;
			drain += h->Drain;
		}
	}
	if (p->Stacks[CARD_SOLO_GRID] > 0 && power * 2 >= drain) power = drain;
}

/*
** Damage after armor, in 1/64ths with the remainder settled by the synchronized RNG. Plain rounding would
** make a heavily armored late-wave ant immune to small weapons.
*/
int Scale_Damage(TechnoClass * victim, int damage)
{
#ifdef ANTPOC_TEST
	if (TestGod && victim->House->IsHuman) return 0;
#endif
	if (BlastFromAcid && victim->House->Class->House == ANT_HOUSE) return 0;
	if (!Is_Ant(victim) || damage > 1000) {
		int d = damage * victim->ArmorBias * victim->House->ArmorBias;
		return d;
	}
	int q = (damage * 64) * victim->ArmorBias;
	int whole = q / 64;
	if (Random_Pick(0, 63) < q % 64) whole++;
	return whole;
}

int Scale_Sight(HouseClass const * house, int range)
{
	if (Active() && (Run.Curses & CURSE_NIGHT) && Player_For(house) != NULL) {
		return max(1, range * 6 / 10);
	}
	return range;
}

static void Queue_Draft(bool rare)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (!Alive(Run.Players[i])) continue;
		if (rare) Run.Players[i].QueuedRare++; else Run.Players[i].Queued++;
	}
}

static int XP_Needed(void)
{
	int need = 100 + 40 * Run.Level + 8 * Run.Level * Run.Level;
	return Run.Mode == MODE_SOLO ? need * 7 / 10 : need;
}

static void Add_XP(int amount)
{
	int percent = 100;
	if (Run.Curses & CURSE_ACID) percent += 30;
	if (Run.Curses & CURSE_NIGHT) percent += 40;
	if (Run.Curses & CURSE_FRENZY) percent += 25;
	Run.XP += amount * percent / 100;
	while (Run.XP >= XP_Needed()) {
		Run.XP -= XP_Needed();
		Run.Level++;
		Queue_Draft(false);
		char text[64];
		sprintf(text, "Level %d! Choose an upgrade.", Run.Level + 1);
		Tell_All(text, 6);
	}
}

static int const RoleXP[ROLE_COUNT] = {0, 10, 14, 8, 16, 300};

void On_Kill(TechnoClass * victim, TechnoClass *)
{
	if (!Active()) return;
	TARGET target = victim->As_Target();

	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (p.Hero == target) {
			p.Hero = TARGET_NONE;
			p.RespawnFrame = Frame + (60 - 15 * p.Stacks[CARD_HERO_RESPAWN]) * SECOND;
			IsTanyaDead = false;		// stock campaign flag: it would block later reinforcements
			Tell(p, "Your Commander has fallen and will return.", 6);
		}
	}
	for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) {
		if (Run.ObjectiveTargets[i] == target) {
			Run.ObjectiveTargets[i] = TARGET_NONE;
			if (Run.Objective == OBJ_HIVE) Run.ObjectiveDone++;
		}
	}

	if (Is_Ant(victim)) {
		int role = ((UnitClass *)victim)->AntRole;
		Add_XP(RoleXP[role]);
		if (role == ROLE_QUEEN) {
			Run.QueensAlive = max(0, Run.QueensAlive - 1);
			Queue_Draft(true);
			Tell_All("The Queen is dead! Rare upgrade earned.", 8);
		}
		if ((Run.Curses & CURSE_ACID) && Run.BlastCount < ARRAY_SIZE(Run.Blasts)) {
			Run.Blasts[Run.BlastCount++] = victim->Center_Coord();
		}
	}
}

void On_Fire(TechnoClass * shooter, unsigned long target_coord)
{
	if (!Active()) return;
	TARGET me = shooter->As_Target();
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		int stacks = p.Stacks[CARD_HERO_ROCKETS];
		if (p.Hero == me && stacks > 0) {
			new AnimClass(ANIM_VEH_HIT1, target_coord);
			Explosion_Damage(target_coord, 25 * stacks, shooter, WARHEAD_HE);
		}
	}
}

void Ant_Look(UnitClass const * unit, int & scale, int & color)
{
	if (unit->AntRole == ROLE_QUEEN) { scale = 0x0200; color = PCOLOR_GREY; }
	else if (unit->AntRole == ROLE_SAPPER) { scale = 0x0120; color = PCOLOR_GREEN; }
	else if (unit->AntRole == ROLE_FIRE) { color = PCOLOR_ORANGE; }
}

/*
** ---------------------------------------------------------------- ants
*/
static fixed Ratio(int num, int den) { return fixed(num, den); }

static void Scale_Ant(UnitClass * u)
{
	int w = Run.Wave;
	int hp = 1000 + 60 * w + 2 * w * w;				// effective HP in thousandths of base
	if (u->AntRole == ROLE_QUEEN) hp = hp * 25;
	if (u->AntRole == ROLE_SAPPER) hp = hp * 3 / 2;
	if (Run.Curses & CURSE_FRENZY) hp = hp * 3 / 4;
	// fixed is 16.16 built from ints, so keep both parts inside 16 bits.
	int den = max(1, min(hp / 10, 60000));
	u->ArmorBias = Ratio(100, max(den, 1));
	u->FirepowerBias = Ratio(min(100 + 4 * w, 1000), 100);
	int speed = min(100 + 2 * w, 160);
	if (Run.Curses & CURSE_FRENZY) speed = speed * 3 / 2;
	if (u->AntRole == ROLE_QUEEN) speed = speed / 2;
	u->SpeedBias = Ratio(speed, 100);
}

static UnitClass * Spawn_Ant(int role, CELL cell)
{
	if (Live_Ants() >= MAX_LIVE_ANTS) return NULL;
	UnitType type = UNIT_ANT1;
	if (role == ROLE_FIRE) type = UNIT_ANT2;
	if (role == ROLE_SCOUT) type = UNIT_ANT3;
	UnitClass * u = Spawn_Unit(type, ANT_HOUSE, cell);
	if (u == NULL) return NULL;
	u->AntRole = (unsigned char)role;
	Scale_Ant(u);
	u->Assign_Mission(MISSION_HUNT);
	if (role == ROLE_QUEEN) Run.QueensAlive++;
	return u;
}

static bool Spawn_Point_OK(CELL cell)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (Alive(Run.Players[i]) && Map[cell].Is_Visible(Run.Players[i].House)) {
			// Explored cells stay visible for good, so only bases and units nearby rule a point out.
			for (int k = 0; k < Units.Count(); k++) {
				UnitClass * u = Units.Ptr(k);
				if (u != NULL && !u->IsInLimbo && u->House->Class->House == Run.Players[i].House && Cells_Apart(cell, Coord_Cell(u->Coord)) < 6) return false;
			}
		}
	}
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b != NULL && !b->IsInLimbo && b->House->IsHuman && Cells_Apart(cell, Coord_Cell(b->Coord)) < SPAWN_CLEARANCE) return false;
	}
	return true;
}

static CELL Pick_Spawn(void)
{
	int start = Random_Pick(0, WP_SPAWN_COUNT - 1);
	CELL any = 0;
	for (int i = 0; i < WP_SPAWN_COUNT; i++) {
		CELL c = Scen.Waypoint[WP_SPAWN + (start + i) % WP_SPAWN_COUNT];
		if (c <= 0) continue;
		if (any == 0) any = c;
		if (Spawn_Point_OK(c)) return c;
	}
	return any;			// everything is covered: the swarm comes anyway
}

static TechnoClass * Nearest_Human_Asset(CELL from, bool defenses_only)
{
	TechnoClass * best = NULL;
	int bestdist = 0x7FFF;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b == NULL || b->IsInLimbo || b->Strength <= 0 || !b->House->IsHuman || b->Class->IsWall) continue;
		if (defenses_only && b->Class->PrimaryWeapon == NULL) continue;
		int d = Cells_Apart(from, Coord_Cell(b->Center_Coord()));
		if (d < bestdist) { bestdist = d; best = b; }
	}
	for (int i = 0; best == NULL && !defenses_only && i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (u != NULL && !u->IsInLimbo && u->House->IsHuman) best = u;
	}
	for (int i = 0; best == NULL && !defenses_only && i < Infantry.Count(); i++) {
		InfantryClass * n = Infantry.Ptr(i);
		if (n != NULL && !n->IsInLimbo && n->House->IsHuman) best = n;
	}
	return best;
}

static CELL Nearest_Wall(CELL from, int radius)
{
	CELL best = 0;
	int bestdist = 0x7FFF;
	for (int y = max(1, Cell_Y(from) - radius); y <= min(MAP_CELL_H - 2, Cell_Y(from) + radius); y++) {
		for (int x = max(1, Cell_X(from) - radius); x <= min(MAP_CELL_W - 2, Cell_X(from) + radius); x++) {
			CELL c = XY_Cell(x, y);
			OverlayType o = Map[c].Overlay;
			if (o == OVERLAY_NONE || !OverlayTypeClass::As_Reference(o).IsWall) continue;
			HouseClass * owner = Map[c].Owner == HOUSE_NONE ? NULL : HouseClass::As_Pointer(Map[c].Owner);
			if (owner != NULL && !owner->IsHuman) continue;
			int d = Cells_Apart(from, c);
			if (d < bestdist) { bestdist = d; best = c; }
		}
	}
	return best;
}

// Called by Mission_Hunt when nothing reachable was found: a sealed base must not stall the swarm.
void Hunt_Fallback(FootClass * unit)
{
	if (!Active() || !Is_Ant(unit) || Target_Legal(unit->TarCom)) return;
	CELL here = Coord_Cell(unit->Coord);
	CELL wall = Nearest_Wall(here, 4);
	if (wall != 0) {
		unit->Assign_Target(::As_Target(wall));
	} else {
		TechnoClass * t = Nearest_Human_Asset(here, false);
		if (t != NULL) unit->Assign_Target(t->As_Target());
	}
	if (Target_Legal(unit->TarCom)) unit->Assign_Mission(MISSION_ATTACK);
}

static void Order_Ants(void)
{
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (!Is_Ant(u) || u->IsInLimbo || (Frame + i) % 45 != 0) continue;
		if (u->AntRole == ROLE_SAPPER && !Target_Legal(u->TarCom)) {
			CELL here = Coord_Cell(u->Coord);
			CELL wall = Nearest_Wall(here, 6);
			TechnoClass * t = Nearest_Human_Asset(here, true);
			if (wall != 0) u->Assign_Target(::As_Target(wall));
			else if (t != NULL) u->Assign_Target(t->As_Target());
			if (Target_Legal(u->TarCom)) { u->Assign_Mission(MISSION_ATTACK); continue; }
		}
		if (!Target_Legal(u->TarCom) && u->Mission != MISSION_HUNT) u->Assign_Mission(MISSION_HUNT);
	}
}

/*
** ---------------------------------------------------------------- waves
*/
static int Pending_Total(void)
{
	int n = 0;
	for (int i = 0; i < ROLE_COUNT; i++) n += Run.Pending[i];
	return n;
}

static void Begin_Wave(void)
{
	Run.Wave++;
	int w = Run.Wave;
	int budget = 6 + 3 * w;
	if (Run.Mode == MODE_COOP) budget = budget * 3 / 2;

	int fire = min(40, 4 * w);						// percentages of the wave
	int scout = 20;
	int sapper = (w >= 4 && w >= Run.NoSapperUntil) ? min(30, 2 * w) : 0;
	budget = min(budget, max(0, MAX_BACKLOG - Pending_Total()));
	for (int i = 0; i < budget; i++) {
		int roll = Random_Pick(0, 99);
		int role = ROLE_WARRIOR;
		if (roll < sapper) role = ROLE_SAPPER;
		else if (roll < sapper + fire) role = ROLE_FIRE;
		else if (roll < sapper + fire + scout) role = ROLE_SCOUT;
		Run.Pending[role]++;
	}
	if (w % 5 == 0) Run.Pending[ROLE_QUEEN]++;

	if (Run.Curses != 0 && w >= Run.CurseEnd) {
		Run.Curses = 0;
		Tell_All("The curse has lifted.", 5);
	}
	if (w % 8 == 0) {
		Run.VoteEnd = Frame + 45 * SECOND;
		for (int i = 0; i < Run.PlayerCount; i++) {
			PlayerState & p = Run.Players[i];
			if (!Alive(p)) continue;
			// A draft already on offer goes back in the queue; the vote takes its place.
			if (p.OfferCount > 0 && !p.OfferIsVote) p.Queued++;
			p.OfferCount = 4;
			p.OfferIsVote = true;
			p.Vote = -1;
			for (int k = 0; k < 4; k++) p.Offer[k] = CARD_CURSE_ACID + k;
		}
		Tell_All("Curse vote: Acid +30% XP, Night +40%, Frenzy +25%, or none.", 12);
	}

	char text[64];
	sprintf(text, w % 5 == 0 ? "Wave %d: a QUEEN approaches!" : "Wave %d", w);
	Tell_All(text, 6, VOX_PREPARE);
	Run.Phase = WAVE_SPAWNING;
	Run.NextSpawn = Frame;
	Run.PhaseEnd = Frame + FIGHT_LIMIT;
}

static void Tick_Waves(void)
{
	switch (Run.Phase) {
		case WAVE_LULL:
			if (Frame >= Run.PhaseEnd) Begin_Wave();
			break;

		case WAVE_SPAWNING:
			if (Pending_Total() == 0) { Run.Phase = WAVE_FIGHTING; break; }
			if (Frame >= Run.NextSpawn) {
				Run.NextSpawn = Frame + max((long)(2 * SECOND), (long)(6 * SECOND - Run.Wave * 4));
				CELL at = Pick_Spawn();
				if (at == 0) { memset(Run.Pending, 0, sizeof(Run.Pending)); break; }
				int group = min(3 + Run.Wave / 3, 8);
				for (int i = 0; i < group; i++) {
					// Queens first, then the biggest remaining share.
					int role = ROLE_QUEEN;
					if (Run.Pending[ROLE_QUEEN] == 0) {
						role = ROLE_WARRIOR;
						for (int r = ROLE_WARRIOR; r < ROLE_QUEEN; r++) if (Run.Pending[r] > Run.Pending[role]) role = r;
					}
					if (Run.Pending[role] == 0 || Spawn_Ant(role, at) == NULL) break;
					Run.Pending[role]--;
				}
			}
			// A full map must not freeze the run: past the limit what is left rolls into the next wave.
			if (Frame >= Run.PhaseEnd) Run.Phase = WAVE_FIGHTING;
			break;

		case WAVE_FIGHTING:
			if (Frame >= Run.PhaseEnd || (Pending_Total() == 0 && Live_Ants() <= Run.Wave / 4)) {
				Run.Phase = WAVE_LULL;
				Run.PhaseEnd = Frame + max((long)(20 * SECOND), (long)(LULL - Run.Wave * 10));
			}
			break;
	}
}

static void Tick_Breach(void)
{
	if (Run.BreachFrame == 0) {
		if (Run.Wave < 4 || Frame < Run.NextBreach) return;
		CELL at = 0;
		int which = Random_Pick(0, Run.PlayerCount - 1);
		for (int i = 0; i < Run.PlayerCount && at == 0; i++) {
			PlayerState & p = Run.Players[(which + i) % Run.PlayerCount];
			CELL home = Alive(p) ? Home_Cell(p.House) : 0;
			if (home == 0) continue;
			// A hand-placed breach site near the base if there is one, else just outside the yard.
			CELL site = Random_Waypoint(WP_BREACH, WP_BREACH_COUNT);
			if (site == 0 || Cells_Apart(site, home) > 25) {
				int x = Bound((int)Cell_X(home) + Random_Pick(-10, 10), 2, MAP_CELL_W - 3);
				int y = Bound((int)Cell_Y(home) + Random_Pick(-10, 10), 2, MAP_CELL_H - 3);
				site = XY_Cell(x, y);
			}
			at = Map.Nearby_Location(site, SPEED_TRACK);
		}
		Run.NextBreach = Frame + Random_Pick(180, 300) * SECOND;
		if (at == 0) return;
		Run.BreachCell = at;
		Run.BreachFrame = Frame + 15 * SECOND;
		Tell_All("Seismic activity! Ants tunnelling in 15 seconds.", 12, VOX_BASE_UNDER_ATTACK);
		Ping_All(at);
	} else if (Frame >= Run.BreachFrame) {
		Run.BreachFrame = 0;
		Blast(Cell_Coord(Run.BreachCell), 60, WARHEAD_HE);
		Ping_All(Run.BreachCell);
		int n = min(6 + Run.Wave / 4, 10);
		for (int i = 0; i < n; i++) Spawn_Ant(i % 3 == 2 ? ROLE_SCOUT : ROLE_WARRIOR, Run.BreachCell);
	}
}

/*
** ---------------------------------------------------------------- heroes and economy
*/
static void Apply_Hero_Cards(PlayerState & p)
{
	TechnoClass * hero = As_Techno(p.Hero);
	if (hero == NULL) return;
	int plate = p.Stacks[CARD_HERO_PLATE];
	hero->ArmorBias = Ratio(max(100 - 25 * plate, 15), 100);
	hero->FirepowerBias = Ratio(100 + 25 * p.Stacks[CARD_HERO_POWER], 100);
	((FootClass *)hero)->SpeedBias = Ratio(100 + 20 * p.Stacks[CARD_HERO_SPRINT], 100);
}

static void Spawn_Hero(PlayerState & p, CELL at)
{
	HouseClass * h = House_Of(p);
	if (h == NULL || at == 0) return;
	InfantryClass * n = Spawn_Infantry(Is_Soviet(h) ? INFANTRY_GENERAL : INFANTRY_TANYA, p.House, at);
	if (n == NULL) return;
	p.Hero = n->As_Target();
	p.RespawnFrame = 0;
	n->Assign_Mission(MISSION_GUARD);
	Apply_Hero_Cards(p);
}

static void Tick_Heroes(void)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (!Alive(p)) continue;

		if (p.RespawnFrame != 0 && Frame >= p.RespawnFrame) {
			BuildingClass * yard = Construction_Yard(p.House);		// held until there is a yard to return to
			if (yard != NULL) {
				Spawn_Hero(p, Coord_Cell(yard->Center_Coord()));
				if (p.Hero != TARGET_NONE) Speak(VOX_REINFORCEMENTS, House_Of(p));
			}
		}

		TechnoClass * hero = p.Hero != TARGET_NONE ? As_Techno(p.Hero) : NULL;
		if (p.Hero != TARGET_NONE && hero == NULL) {
			// Gone without a recorded kill (lost with a transport, for instance).
			p.Hero = TARGET_NONE;
			p.RespawnFrame = Frame + 60 * SECOND;
		}
		if (hero == NULL || hero->IsInLimbo || Frame % SECOND != 0) continue;

		int most = hero->Techno_Type_Class()->MaxStrength;
		if (p.Stacks[CARD_HERO_REGEN] > 0) hero->Strength = min(most, hero->Strength + 3 * p.Stacks[CARD_HERO_REGEN]);
		if (p.Stacks[CARD_HERO_AURA] > 0) {
			for (int k = 0; k < Units.Count(); k++) {
				UnitClass * u = Units.Ptr(k);
				if (u == NULL || u->IsInLimbo || !u->House->IsHuman || !u->House->Is_Ally(hero)) continue;
				if (Cells_Apart(Coord_Cell(u->Coord), Coord_Cell(hero->Coord)) > 5) continue;
				if (u->Strength < u->Class->MaxStrength) u->Strength = min((int)u->Class->MaxStrength, u->Strength + 4 * p.Stacks[CARD_HERO_AURA]);
			}
		}
	}
}

static void Tick_Economy(void)
{
	if (Frame % SECOND != 0) return;
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (Alive(p)) House_Of(p)->Refund_Money(p.IncomePerSecond + Run.Wave / 4);
	}
}

/*
** ---------------------------------------------------------------- cards
*/
static void Grant_Super(HouseClass * h, SpecialWeaponType which)
{
	SuperClass & s = h->SuperWeapon[which];
	if (!s.Is_Present()) s.Enable(true, true, false);
	s.Forced_Charge(true);
	Sidebar_Glyphx_Add(RTTI_SPECIAL, which, h);
}

static void Repair_All(HousesType house)
{
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b != NULL && !b->IsInLimbo && b->Strength > 0 && b->House->Class->House == house) b->Strength = b->Class->MaxStrength;
	}
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (u != NULL && u->Strength > 0 && u->House->Class->House == house) u->Strength = u->Class->MaxStrength;
	}
	for (int i = 0; i < Infantry.Count(); i++) {
		InfantryClass * n = Infantry.Ptr(i);
		if (n != NULL && n->Strength > 0 && n->House->Class->House == house) n->Strength = n->Class->MaxStrength;
	}
}

// Moves up to eight of a player's vehicles, farthest from the destination first.
static void Teleport_Squad(HousesType house, CELL to)
{
	for (int n = 0; n < 8; n++) {
		UnitClass * pick = NULL;
		int far_dist = 10;
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (u == NULL || u->IsInLimbo || u->House->Class->House != house || u->Class->PrimaryWeapon == NULL) continue;
			int d = Cells_Apart(Coord_Cell(u->Coord), to);
			if (d > far_dist) { far_dist = d; pick = u; }
		}
		if (pick == NULL) return;
		CELL c = Map.Nearby_Location(to, pick->Class->Speed);
		if (c == 0) return;
		new AnimClass(ANIM_CHRONO_BOX, pick->Center_Coord());
		pick->Teleport_To(c);
	}
}

static CELL Beacon_Cell(HousesType house)
{
	for (int i = 0; i < Anims.Count(); i++) {
		AnimClass * a = Anims.Ptr(i);
		if (a != NULL && (*a == ANIM_BEACON || *a == ANIM_BEACON_VIRTUAL) && a->OwnerHouse == house) return Coord_Cell(a->Coord);
	}
	return Home_Cell(house);
}

static void Airstrike(HouseClass * h)
{
	// The ant with the most neighbours marks the biggest pack.
	UnitClass * best = NULL;
	int bestn = -1;
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (!Is_Ant(u) || u->IsInLimbo) continue;
		int n = 0;
		for (int k = 0; k < Units.Count(); k++) {
			UnitClass * o = Units.Ptr(k);
			if (Is_Ant(o) && !o->IsInLimbo && Cells_Apart(Coord_Cell(u->Coord), Coord_Cell(o->Coord)) <= 4) n++;
		}
		if (n > bestn) { bestn = n; best = u; }
	}
	if (best == NULL) { h->Refund_Money(1000); return; }		// nothing to bomb: paid out instead
	TARGET t = ::As_Target(Coord_Cell(best->Coord));
	Create_Air_Reinforcement(h, AIRCRAFT_BADGER, 2, MISSION_HUNT, t, TARGET_NONE, INFANTRY_NONE);
}

static PlayerState * Partner(PlayerState & p)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (&Run.Players[i] != &p && Alive(Run.Players[i])) return &Run.Players[i];
	}
	return NULL;
}

static void Unlock_Both_Tech(PlayerState & p)
{
	p.BothTech = true;
	HouseClass * h = House_Of(p);
	h->IsRecalcNeeded = true;
	HouseClass * old = PlayerPtr;
	Logic_Switch_Player_Context(h);
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b != NULL && !b->IsInLimbo && b->House == h) b->Update_Buildables();
	}
	Logic_Switch_Player_Context(old);
}

static void Apply_Card(PlayerState & p, int card)
{
	HouseClass * h = House_Of(p);
	CELL home = Home_Cell(p.House);
	p.Stacks[card]++;
	switch (card) {
		case CARD_CASH:			h->Refund_Money(2000 + 100 * Run.Wave); break;
		case CARD_ARMOR_DROP:
			for (int i = 0; i < 2 && home != 0; i++) {
				UnitClass * u = Spawn_Unit(Is_Soviet(h) ? UNIT_MTANK : UNIT_MTANK2, p.House, home);
				if (u != NULL) { u->ArmorBias = Ratio(60, 100); u->FirepowerBias = Ratio(150, 100); u->Assign_Mission(MISSION_GUARD); }
			}
			break;
		case CARD_ROCKET_DROP:
			for (int i = 0; i < 6 && home != 0; i++) {
				InfantryClass * n = Spawn_Infantry(INFANTRY_E3, p.House, home);
				if (n != NULL) { n->ArmorBias = Ratio(60, 100); n->FirepowerBias = Ratio(150, 100); n->Assign_Mission(MISSION_GUARD); }
			}
			break;
		case CARD_REPAIR:		Repair_All(p.House); break;
		case CARD_NUKE:			Grant_Super(h, SPC_NUCLEAR_BOMB); break;
		case CARD_IRON:			Grant_Super(h, SPC_IRON_CURTAIN); break;
		case CARD_CHRONO:		Grant_Super(h, SPC_CHRONOSPHERE); break;
		case CARD_AIRSTRIKE:	Airstrike(h); break;

		case CARD_FIREPOWER:	h->FirepowerBias *= Ratio(110, 100); break;
		case CARD_ARMOR:		h->ArmorBias *= Ratio(92, 100); break;		// a damage multiplier: lower is tougher
		case CARD_SPEED:		h->GroundspeedBias *= Ratio(110, 100); break;
		case CARD_INCOME:		p.IncomePerSecond += 4; break;
		case CARD_CHEAP:		h->CostBias *= Ratio(92, 100); break;
		case CARD_BUILD:		h->BuildSpeedBias *= Ratio(88, 100); break;
		case CARD_ROF:			h->ROFBias *= Ratio(91, 100); break;
		case CARD_GENERATOR:	break;										// read by Adjust_Power

		case CARD_HERO_ROCKETS:
		case CARD_HERO_AURA:
		case CARD_HERO_RESPAWN:
		case CARD_HERO_REGEN:	break;										// read where they act
		case CARD_HERO_SPRINT:
		case CARD_HERO_PLATE:
		case CARD_HERO_POWER:	Apply_Hero_Cards(p); break;

		case CARD_CONVOY: {
			PlayerState * o = Partner(p);
			House_Of(o != NULL ? *o : p)->Refund_Money(2500);
			p.IncomePerSecond += 2;
			break;
		}
		case CARD_SWAP: {
			PlayerState * o = Partner(p);
			CELL to = o != NULL ? Beacon_Cell(o->House) : home;
			if (to != 0) Teleport_Squad(p.House, to);
			break;
		}
		case CARD_JOINT:		Unlock_Both_Tech(p); break;
		case CARD_GRID:			break;
		case CARD_SOLO_CONVOY:	h->Refund_Money(2000); p.IncomePerSecond += 2; break;
		case CARD_SOLO_RECALL:	if (home != 0) Teleport_Squad(p.House, home); break;
		case CARD_SOLO_MARKET:	h->CostBias *= Ratio(85, 100); break;
		case CARD_SOLO_GRID:	break;
	}
}

static void Roll_Draft(PlayerState & p, bool rare)
{
	p.OfferCount = 0;
	p.OfferIsVote = false;
	int mode = Run.Mode == MODE_SOLO ? IN_SOLO : IN_COOP;
	for (int slot = 0; slot < 3; slot++) {
		int weights[CARD_UPGRADES];
		int total = 0;
		for (int c = 0; c < CARD_UPGRADES; c++) {
			CardDef const & d = Cards[c];
			int w = rare ? (d.Rare == COMMON ? 0 : (d.Rare == RARE ? 4 : 2)) : (d.Rare == COMMON ? 10 : (d.Rare == RARE ? 3 : 1));
			if (!(d.Modes & mode)) w = 0;
			if (d.MaxStacks != 0 && p.Stacks[c] >= d.MaxStacks) w = 0;
			if (c == CARD_JOINT && p.BothTech) w = 0;
			for (int k = 0; k < slot; k++) if (p.Offer[k] == c) w = 0;
			weights[c] = w;
			total += w;
		}
		if (total == 0) break;
		int roll = Random_Pick(0, total - 1);
		int c = 0;
		while (roll >= weights[c]) roll -= weights[c++];
		p.Offer[slot] = c;
		p.OfferCount = slot + 1;
	}
	if (p.OfferCount == 0) return;

	char text[256];
	strcpy(text, rare ? "RARE: " : "Upgrade: ");
	for (int k = 0; k < p.OfferCount; k++) {
		char part[80];
		sprintf(part, "%s%d) %s - %s", k ? "  |  " : "", k + 1, Cards[p.Offer[k]].Name, Cards[p.Offer[k]].Effect);
		if (strlen(text) + strlen(part) < sizeof(text)) strcat(text, part);
	}
	Tell(p, text, 20);
}

int Offered_Cards(HouseClass const * house, int ids[4])
{
	if (!Active()) return 0;
	PlayerState * p = Player_For(house);
	if (p == NULL || !Alive(*p)) return 0;
	for (int i = 0; i < p->OfferCount; i++) ids[i] = CARD_ID_BASE + p->Offer[i];
	return p->OfferCount;
}

char const * Card_Asset(int id)
{
	int card = id - CARD_ID_BASE;
	return (card >= 0 && card < CARD_COUNT) ? Cards[card].Asset : "";
}

bool Pick_Card(HouseClass * house, int id)
{
	if (!Active()) return false;
	PlayerState * p = Player_For(house);
	int card = id - CARD_ID_BASE;
	if (p == NULL || !Alive(*p)) return false;
	bool offered = false;
	for (int i = 0; i < p->OfferCount; i++) if (p->Offer[i] == card) offered = true;
	if (!offered) return false;			// stale click: the draft has already closed

	p->OfferCount = 0;					// closes all three before the effect runs
	if (p->OfferIsVote) {
		p->OfferIsVote = false;
		p->Vote = card;
		return true;
	}
	if (house->Available_Money() >= 1) house->Spend_Money(1);
	char text[96];
	sprintf(text, "%s: %s", Cards[card].Name, Cards[card].Effect);
	Tell(*p, text, 6);
	Apply_Card(*p, card);
	return true;
}

static void Status_Line(PlayerState const & p, float seconds)
{
	char text[160];
	sprintf(text, "Wave %d | Ants %d | Level %d, %d%%", Run.Wave, Live_Ants(), Run.Level + 1, Run.XP * 100 / XP_Needed());
	if (Run.Curses & CURSE_ACID) strcat(text, " | Acid");
	if (Run.Curses & CURSE_NIGHT) strcat(text, " | Night");
	if (Run.Curses & CURSE_FRENZY) strcat(text, " | Frenzy");
	if (Run.Objective != OBJ_NONE) {
		static char const * const names[OBJ_COUNT] = {"", "Evac", "Relay", "Convoy", "Hive"};
		int left = max(0L, (Run.ObjectiveEnd - (long)Frame) / SECOND);
		char part[32];
		sprintf(part, " | %s %d:%02d", names[Run.Objective], left / 60, left % 60);
		strcat(text, part);
	}
	Tell(p, text, seconds);
}

// Fallback for clients that will not show the cards: hotkeys 1-3 pick, 4 repeats the status line.
void Hotkey(HouseClass * house, int index)
{
	if (!Active()) return;
	PlayerState * p = Player_For(house);
	if (p == NULL) return;
	if (index >= 0 && index < p->OfferCount && index < 3) Pick_Card(house, CARD_ID_BASE + p->Offer[index]);
	else if (index == 3) {
		if (p->OfferIsVote && p->OfferCount == 4) Pick_Card(house, CARD_ID_BASE + CARD_CURSE_NONE);
		else Status_Line(*p, 8);
	}
}

static void Start_Curse(int curse)
{
	if (curse == CARD_CURSE_NONE) { Tell_All("No curse this time.", 5); return; }
	Run.Curses = 1 << (curse - CARD_CURSE_ACID);
	Run.CurseEnd = Run.Wave + CURSE_WAVES;
	char text[80];
	sprintf(text, "%s: %s", Cards[curse].Name, Cards[curse].Effect);
	Tell_All(text, 8);
	if (Run.Curses & CURSE_NIGHT) {
		for (int i = 0; i < Run.PlayerCount; i++) {
			if (!Alive(Run.Players[i])) continue;
			HouseClass * h = House_Of(Run.Players[i]);
			Map.Shroud_The_Map(h);
			for (int k = 0; k < Logic.Count(); k++) {
				ObjectClass * o = Logic[k];
				if (o != NULL && o->Is_Techno() && !o->IsInLimbo && o->Owner() == h->Class->House) ((TechnoClass *)o)->Look(false);
			}
		}
	}
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (Is_Ant(u)) Scale_Ant(u);
	}
}

static void Tick_Drafts(void)
{
	if (Run.VoteEnd != 0) {
		bool waiting = false;
		int votes[MAX_HUMANS], n = 0;
		for (int i = 0; i < Run.PlayerCount; i++) {
			PlayerState & p = Run.Players[i];
			if (!Alive(p)) continue;
			if (p.Vote >= 0) votes[n++] = p.Vote; else waiting = true;
		}
		if (!waiting || Frame >= Run.VoteEnd) {
			Run.VoteEnd = 0;
			for (int i = 0; i < Run.PlayerCount; i++) {
				PlayerState & p = Run.Players[i];
				if (p.OfferIsVote) { p.OfferIsVote = false; p.OfferCount = 0; }
				p.Vote = -1;
			}
			Start_Curse(n == 0 ? (int)CARD_CURSE_NONE : votes[Random_Pick(0, n - 1)]);
		}
	}
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (!Alive(p) || p.OfferCount > 0 || Run.VoteEnd != 0) continue;
		if (p.QueuedRare > 0) { p.QueuedRare--; Roll_Draft(p, true); }
		else if (p.Queued > 0) { p.Queued--; Roll_Draft(p, false); }
	}
}

/*
** ---------------------------------------------------------------- side objectives
*/
static BuildingClass * Spawn_Building(StructType type, HousesType house, CELL cell, bool instant)
{
	BuildingTypeClass const & t = BuildingTypeClass::As_Reference(type);
	for (int radius = 0; radius <= 6; radius++) {
		for (int y = -radius; y <= radius; y++) {
			for (int x = -radius; x <= radius; x++) {
				if (max(abs(x), abs(y)) != radius) continue;
				int cx = Cell_X(cell) + x, cy = Cell_Y(cell) + y;
				if (cx < 2 || cy < 2 || cx > MAP_CELL_W - 5 || cy > MAP_CELL_H - 5) continue;
				CELL c = XY_Cell(cx, cy);
				if (!t.Legal_Placement(c)) continue;
				BuildingClass * b = new BuildingClass(type, house);
				if (b == NULL) return NULL;
				if (instant) ScenarioInit++;			// skips the buildup animation
				bool ok = b->Unlimbo(Cell_Coord(c));
				if (instant) ScenarioInit--;
				if (ok) return b;
				delete b;
			}
		}
	}
	return NULL;
}

static void End_Objective(bool won, char const * text)
{
	// Tidy up whatever the objective still owns on the map.
	for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) {
		TARGET t = Run.ObjectiveTargets[i];
		Run.ObjectiveTargets[i] = TARGET_NONE;
		if (t == TARGET_NONE) continue;
		BuildingClass * b = As_Building(t);
		if (b != NULL && (Run.Objective == OBJ_HIVE || (Run.Objective == OBJ_RELAY && !b->House->IsHuman))) {
			b->Limbo();
			delete b;
		}
	}
	Run.Objective = OBJ_NONE;
	Run.NextObjective = Frame + Random_Pick(240, 360) * SECOND;
	Tell_All(text, 8, won ? VOX_OBJECTIVE_MET : VOX_OBJECTIVE_NOT);
}

static bool Start_Objective(int type)
{
	// No-man's-land: prefer sites well outside every base.
	CELL at = 0;
	for (int i = 0; i < 12; i++) {
		at = Random_Waypoint(WP_OBJECTIVE, WP_OBJECTIVE_COUNT);
		if (at == 0 || Far_From_Yards(at, 20)) break;
	}
	int who = at != 0 ? Nearest_Player(at) : -1;
	if (who < 0) return false;
	HousesType house = Run.Players[who].House;

	for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) Run.ObjectiveTargets[i] = TARGET_NONE;
	Run.ObjectiveCell = at;
	Run.ObjectivePlayer = who;
	Run.ObjectiveHold = Run.ObjectiveDone = 0;
	int placed = 0, guards = 4;
	char const * text = "";

	switch (type) {
		case OBJ_EVAC: {
			static InfantryType const people[3] = {INFANTRY_EINSTEIN, INFANTRY_C1, INFANTRY_C2};
			for (int i = 0; i < 3; i++) {
				InfantryClass * n = Spawn_Infantry(people[i], house, at);
				if (n != NULL) { Run.ObjectiveTargets[placed++] = n->As_Target(); n->Assign_Mission(MISSION_GUARD); }
			}
			Run.ObjectiveEnd = Frame + 90 * SECOND;
			text = "Evacuation: bring the scientists home, or keep one alive for 90 seconds.";
			break;
		}
		case OBJ_RELAY: {
			BuildingClass * b = Spawn_Building(STRUCT_RADAR, HOUSE_NEUTRAL, at);
			if (b != NULL) { Run.ObjectiveTargets[placed++] = b->As_Target(); Run.ObjectiveCell = Coord_Cell(b->Center_Coord()); }
			Run.ObjectiveEnd = Frame + 240 * SECOND;
			text = "Tech Relay: capture it with an Engineer, or hold it for 60 seconds.";
			break;
		}
		case OBJ_CONVOY:
			for (int i = 0; i < 4; i++) {
				UnitClass * u = Spawn_Unit(i == 3 ? UNIT_MCV : UNIT_TRUCK, house, at);
				if (u != NULL) {
					u->Strength = u->Class->MaxStrength / 2;
					u->Assign_Mission(MISSION_GUARD);
					Run.ObjectiveTargets[placed++] = u->As_Target();
				}
			}
			Run.ObjectiveEnd = Frame + 180 * SECOND;
			text = "Convoy: get the trucks and MCV to a Construction Yard.";
			guards = 5;
			break;
		case OBJ_HIVE: {
			BuildingClass * b = Spawn_Building(STRUCT_QUEEN, ANT_HOUSE, at);
			if (b != NULL) {
				b->ArmorBias = Ratio(100, 100 + 5 * Run.Wave);
				Run.ObjectiveTargets[placed++] = b->As_Target();
				Run.ObjectiveCell = Coord_Cell(b->Center_Coord());
			}
			Run.ObjectiveEnd = Frame + 180 * SECOND;
			text = "Hive Mound: destroy it before it hatches.";
			break;
		}
	}
	if (placed == 0) return false;
	for (int i = 0; i < guards; i++) Spawn_Ant(ROLE_WARRIOR, Run.ObjectiveCell);
	Run.Objective = type;
	Tell_All(text, 12, VOX_SIGNAL_N);
	Ping_All(Run.ObjectiveCell);
	return true;
}

static void Tick_Objective(void)
{
	if (Run.Objective == OBJ_NONE) {
		if (Run.Wave >= 2 && Frame >= Run.NextObjective) {
			if (!Start_Objective(Random_Pick((int)OBJ_EVAC, (int)OBJ_HIVE))) Run.NextObjective = Frame + 30 * SECOND;
		}
		return;
	}
	if (Frame % SECOND != 0) return;

	bool expired = Frame >= Run.ObjectiveEnd;
	int bonus = 120 + 15 * Run.Wave;
	int remaining = 0;
	for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) if (Run.ObjectiveTargets[i] != TARGET_NONE) remaining++;

	switch (Run.Objective) {
		case OBJ_EVAC: {
			bool home = false;
			for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) {
				TechnoClass * t = Run.ObjectiveTargets[i] != TARGET_NONE ? As_Techno(Run.ObjectiveTargets[i]) : NULL;
				if (t != NULL && !t->IsInLimbo && Near_A_Yard(Coord_Cell(t->Coord))) home = true;
			}
			if (home || (expired && remaining > 0)) {
				Add_XP(bonus * 2);
				for (int i = 0; i < Run.PlayerCount; i++) {
					if (Alive(Run.Players[i])) House_Of(Run.Players[i])->FirepowerBias *= Ratio(105, 100);
				}
				End_Objective(true, "Scientists safe: XP burst and +5% firepower.");
			} else if (remaining == 0) {
				End_Objective(false, "The scientists were lost.");
			}
			break;
		}
		case OBJ_RELAY: {
			BuildingClass * b = Run.ObjectiveTargets[0] != TARGET_NONE ? As_Building(Run.ObjectiveTargets[0]) : NULL;
			if (b == NULL) { End_Objective(false, "The Tech Relay was destroyed."); break; }
			bool human = false, ant = false;
			for (int i = 0; i < Units.Count(); i++) {
				UnitClass * u = Units.Ptr(i);
				if (u == NULL || u->IsInLimbo || Cells_Apart(Coord_Cell(u->Coord), Run.ObjectiveCell) > 6) continue;
				if (Is_Ant(u)) ant = true; else if (u->House->IsHuman) human = true;
			}
			for (int i = 0; i < Infantry.Count(); i++) {
				InfantryClass * n = Infantry.Ptr(i);
				if (n != NULL && !n->IsInLimbo && n->House->IsHuman && Cells_Apart(Coord_Cell(n->Coord), Run.ObjectiveCell) <= 6) human = true;
			}
			if (human && !ant) Run.ObjectiveHold++;
			if (b->House->IsHuman || Run.ObjectiveHold >= 60) {
				Add_XP(bonus);
				for (int i = 0; i < Run.PlayerCount; i++) {
					PlayerState & p = Run.Players[i];
					if (!Alive(p)) continue;
					HouseClass * h = House_Of(p);
					for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++) {
						for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) Map.Map_Cell(XY_Cell(x, y), h);
					}
					if (i == Run.ObjectivePlayer) Grant_Super(h, SPC_IRON_CURTAIN); else p.QueuedRare++;
				}
				End_Objective(true, "Tech Relay online: map revealed, bonus granted.");
			} else if (expired) {
				End_Objective(false, "The Tech Relay signal was lost.");
			}
			break;
		}
		case OBJ_CONVOY:
			for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) {
				UnitClass * u = Run.ObjectiveTargets[i] != TARGET_NONE ? As_Unit(Run.ObjectiveTargets[i]) : NULL;
				if (u == NULL) { Run.ObjectiveTargets[i] = TARGET_NONE; continue; }
				if (u->IsInLimbo || !Near_A_Yard(Coord_Cell(u->Coord))) continue;
				Run.ObjectiveTargets[i] = TARGET_NONE;
				Run.ObjectiveDone++;
				if (*u == UNIT_TRUCK) {				// trucks cash in; the MCV is kept
					u->House->Refund_Money(1500);
					u->Limbo();
					delete u;
				}
			}
			remaining = 0;
			for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) if (Run.ObjectiveTargets[i] != TARGET_NONE) remaining++;
			if (remaining == 0 || expired) {
				if (Run.ObjectiveDone > 0) {
					Add_XP(bonus / 2 * Run.ObjectiveDone);
					End_Objective(true, "Convoy delivered.");
				} else {
					End_Objective(false, "The convoy was lost.");
				}
			}
			break;
		case OBJ_HIVE:
			if (Run.ObjectiveDone > 0 || Run.ObjectiveTargets[0] == TARGET_NONE) {
				Add_XP(bonus * 2);
				Run.NoSapperUntil = Run.Wave + 4;
				Run.Pending[ROLE_SAPPER] = 0;
				End_Objective(true, "Hive destroyed: no Sappers for 3 waves.");
			} else if (expired) {
				CELL at = Run.ObjectiveCell;
				End_Objective(false, "The Hive hatched!");
				for (int i = 0; i < 10; i++) Spawn_Ant(i % 2 ? ROLE_FIRE : ROLE_WARRIOR, at);
			}
			break;
	}
}

/*
** ---------------------------------------------------------------- frame
*/
static void Tick_Blasts(void)
{
	int n = Run.BlastCount;
	if (n == 0) return;
	COORDINATE at[ARRAY_SIZE(Run.Blasts)];
	memcpy(at, Run.Blasts, sizeof(at));
	Run.BlastCount = 0;
	BlastFromAcid = true;
	for (int i = 0; i < n; i++) Blast(at[i], 40 + 2 * Run.Wave, WARHEAD_FIRE);
	BlastFromAcid = false;
}

void AI(void)
{
	if (!Active()) return;
	Tick_Blasts();
	Tick_Economy();
	Tick_Heroes();
	Tick_Waves();
	Order_Ants();
	Tick_Breach();
	Tick_Objective();
	Tick_Drafts();
	if (Frame > 0 && Frame % (10 * SECOND) == 0) {
		for (int i = 0; i < Run.PlayerCount; i++) Status_Line(Run.Players[i], 9);
	}
}

/*
** ---------------------------------------------------------------- test console (test builds only)
*/
#ifdef ANTPOC_TEST
extern "C" __declspec(dllexport) int __cdecl ANTPOC_Test_Command(const char * cmd, int a, int b, char * out, int size)
{
	out[0] = 0;
	if (!strcmp(cmd, "state")) {
		unsigned long hash = 2166136261UL;
		for (int i = 0; i < (int)sizeof(Run); i++) hash = (hash ^ ((unsigned char *)&Run)[i]) * 16777619UL;
		for (int i = 0; i < Units.Count(); i++) hash = (hash ^ Units.Ptr(i)->Coord ^ Units.Ptr(i)->Strength) * 16777619UL;
		_snprintf(out, size, "mode=%d wave=%d phase=%d ants=%d pending=%d level=%d xp=%d/%d obj=%d curses=%d humans=%d offers=%d,%d hero=%d credits=%ld units=%d blds=%d hash=%08lx",
			Run.Mode, Run.Wave, Run.Phase, Live_Ants(), Pending_Total(), Run.Level, Run.XP, XP_Needed(), Run.Objective, Run.Curses, Humans_Alive(),
			Run.Players[0].OfferCount, Run.Players[1].OfferCount, Run.Players[0].Hero != TARGET_NONE, House_Of(Run.Players[0]) ? House_Of(Run.Players[0])->Available_Money() : 0,
			Units.Count(), Buildings.Count(), hash);
		return 1;
	}
	if (!strcmp(cmd, "god")) { TestGod = a != 0; return 1; }
	if (!strcmp(cmd, "xp")) { Add_XP(a); return Run.Level; }
	if (!strcmp(cmd, "wave")) { Run.Wave = a - 1; Run.Phase = WAVE_LULL; Run.PhaseEnd = Frame; return 1; }
	if (!strcmp(cmd, "spawn")) { CELL c = Pick_Spawn(); int n = 0; for (int i = 0; i < b; i++) n += Spawn_Ant(a, c) != NULL; return n; }
	if (!strcmp(cmd, "objective")) { if (Run.Objective) End_Objective(false, "test"); return Start_Objective(a); }
	if (!strcmp(cmd, "objend")) { Run.ObjectiveEnd = Frame; return 1; }
	if (!strcmp(cmd, "breach")) { Run.Wave = max(Run.Wave, 4); Run.NextBreach = Frame; return 1; }
	if (!strcmp(cmd, "curse")) { Start_Curse(CARD_CURSE_ACID + a); return Run.Curses; }
	if (!strcmp(cmd, "apply")) { Apply_Card(Run.Players[a], b); return 1; }
	if (!strcmp(cmd, "hive")) {				// kill whatever the objective targets, as damage would
		TechnoClass * t = As_Techno(Run.ObjectiveTargets[a]);
		int d = 30000;
		if (t != NULL) t->Take_Damage(d, 0, WARHEAD_HE, NULL, true);
		return t != NULL;
	}
	if (!strcmp(cmd, "objhome")) {			// move the objective's first survivor next to a yard
		TechnoClass * t = As_Techno(Run.ObjectiveTargets[a]);
		if (t == NULL) return 0;
		t->Limbo();
		return t->Unlimbo(Cell_Coord(Map.Nearby_Location(Home_Cell(Run.Players[0].House), SPEED_TRACK)), DIR_N);
	}
	if (!strcmp(cmd, "killants")) {
		int n = 0;
		for (int i = Units.Count() - 1; i >= 0; i--) {
			UnitClass * u = Units.Ptr(i);
			int d = 30000;
			if (Is_Ant(u)) { u->Take_Damage(d, 0, WARHEAD_HE, NULL, true); n++; }
		}
		return n;
	}
	if (!strcmp(cmd, "killhero")) { TechnoClass * t = As_Techno(Run.Players[a].Hero); int d = 30000; if (t) t->Take_Damage(d, 0, WARHEAD_HE, NULL, true); return t != NULL; }
	if (!strcmp(cmd, "wipe")) { House_Of(Run.Players[a])->Flag_To_Die(); return 1; }
	if (!strcmp(cmd, "money")) { House_Of(Run.Players[a])->Refund_Money(b); return 1; }
	if (!strcmp(cmd, "power")) { HouseClass * h = House_Of(Run.Players[a]); h->Power = b; h->Drain = 100; return h->Power_Fraction() * 100; }
	if (!strcmp(cmd, "dualtech")) {			// counts one-sided structures from each side this player may build, ignoring prerequisites
		int allied = 0, soviet = 0;
		HouseClass * h = House_Of(Run.Players[a]);
		unsigned long keep = h->ActiveBScan;
		h->ActiveBScan = 0xFFFFFFFFUL;
		for (int i = STRUCT_FIRST; i < STRUCT_COUNT; i++) {
			BuildingTypeClass const & t = BuildingTypeClass::As_Reference((StructType)i);
			bool al = (t.Ownable & HOUSEF_ALLIES) != 0, so = (t.Ownable & HOUSEF_SOVIET) != 0;
			if (al == so || !h->Can_Build(&t, h->ActLike)) continue;
			if (al) allied++; else soviet++;
		}
		h->ActiveBScan = keep;
		_snprintf(out, size, "allied=%d soviet=%d", allied, soviet);
		return allied > 0 && soviet > 0;
	}
	if (!strcmp(cmd, "ants")) {
		int n = 0;
		for (int i = 0; i < Units.Count() && n < b; i++) {
			UnitClass * u = Units.Ptr(i);
			if (!Is_Ant(u)) continue;
			n++;
			char part[120];
			sprintf(part, "[r%d %d,%d m%d tar%08lx nav%08lx str%d zone%d] ", u->AntRole, Cell_X(Coord_Cell(u->Coord)), Cell_Y(Coord_Cell(u->Coord)), u->Mission, u->TarCom, u->NavCom, u->Strength, Map[u->Coord].Zones[u->Class->MZone]);
			if (strlen(out) + strlen(part) + 1 < (unsigned)size) strcat(out, part);
		}
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * u = Buildings.Ptr(i);
			char part[120];
			sprintf(part, "{%s h%d %d,%d str%d zone%d} ", u->Class->IniName, u->House->Class->House, Cell_X(Coord_Cell(u->Coord)), Cell_Y(Coord_Cell(u->Coord)), u->Strength, Map[u->Coord].Zones[MZONE_DESTROYER]);
			if (strlen(out) + strlen(part) + 1 < (unsigned)size) strcat(out, part);
		}
		return n;
	}
	if (!strcmp(cmd, "fire")) {
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (!Is_Ant(u) || !Target_Legal(u->TarCom)) continue;
			WeaponTypeClass const * w = u->Class->PrimaryWeapon;
			_snprintf(out, size, "can=%d arm=%d inrange=%d weapon=%s attack=%d rof=%d range=%d wh=%s bullet=%d bullets=%d face=%d rot=%d fp=%d",
				u->Can_Fire(u->TarCom, 0), (int)u->Arm, u->In_Range(u->TarCom, 0), w ? w->Name() : "none", w ? w->Attack : 0, w ? w->ROF : 0, w ? w->Range : 0,
				w && w->WarheadPtr ? w->WarheadPtr->Name() : "none", w && w->Bullet ? w->Bullet->Type : -1, Bullets.Count(), u->PrimaryFacing.Current(), u->Class->ROT,
				100 * u->FirepowerBias);
			return 1;
		}
		return 0;
	}
	if (!strcmp(cmd, "bias")) {
		HouseClass * h = House_Of(Run.Players[a]);
		_snprintf(out, size, "fire=%d armor=%d speed=%d rof=%d cost=%d build=%d (percent) diff=%d yardarmor=%d", 100 * h->FirepowerBias, 100 * h->ArmorBias, 100 * h->GroundspeedBias, 100 * h->ROFBias, 100 * h->CostBias, 100 * h->BuildSpeedBias, h->Difficulty,
			BuildingTypeClass::As_Reference(STRUCT_CONST).Armor);
		return 1;
	}
	if (!strcmp(cmd, "walls")) {				// ring of concrete around the yard, radius a
		CELL c = Home_Cell(Run.Players[0].House);
		int n = 0;
		for (int y = -a; y <= a; y++) for (int x = -a; x <= a; x++) {
			if (max(abs(x), abs(y)) != a) continue;
			CELL w = XY_Cell(Cell_X(c) + x, Cell_Y(c) + y);
			if (Map[w].Cell_Techno() != NULL) continue;
			ScenarioInit++;
			new OverlayClass(OVERLAY_BRICK_WALL, w, Run.Players[0].House);
			ScenarioInit--;
			if (Map[w].Overlay == OVERLAY_BRICK_WALL) n++;
		}
		Map.Zone_Reset(MZONEF_ALL);
		return n;
	}
	if (!strcmp(cmd, "expect_walls_below")) {
		int n = 0;
		for (int c = 0; c < MAP_CELL_TOTAL; c++) if (Map[(CELL)c].Overlay == OVERLAY_BRICK_WALL) n++;
		_snprintf(out, size, "%d walls", n);
		return n < a;
	}
	if (!strcmp(cmd, "expect_yard_hurt")) {
		BuildingClass * y = Construction_Yard(Run.Players[0].House);
		_snprintf(out, size, "%d", y ? y->Strength : 0);
		return y == NULL || y->Strength < y->Class->MaxStrength;
	}
	if (!strcmp(cmd, "give")) {					// b tanks (a=0) or riflemen (a=1) by the yard
		int n = 0;
		for (int i = 0; i < b; i++) {
			CELL c = Home_Cell(Run.Players[0].House);
			if (a == 0) { UnitClass * u = Spawn_Unit(UNIT_MTANK, Run.Players[0].House, c); if (u) { u->Assign_Mission(MISSION_GUARD_AREA); n++; } }
			else { InfantryClass * u = Spawn_Infantry(INFANTRY_E1, Run.Players[0].House, c); if (u) { u->Assign_Mission(MISSION_GUARD_AREA); n++; } }
		}
		return n;
	}
	if (!strcmp(cmd, "expect_ended")) return Humans_Alive() == 0;
	if (!strcmp(cmd, "expect_wave")) return Run.Wave >= a;
	if (!strcmp(cmd, "expect_level")) return Run.Level >= a;
	if (!strcmp(cmd, "expect_offer")) return Run.Players[a].OfferCount == b;
	if (!strcmp(cmd, "expect_ants_max")) return Live_Ants() <= a;
	if (!strcmp(cmd, "expect_ants_min")) return Live_Ants() >= a;
	if (!strcmp(cmd, "expect_objective")) return Run.Objective == a;
	if (!strcmp(cmd, "expect_hero")) return (Run.Players[a].Hero != TARGET_NONE) == (b != 0);
	if (!strcmp(cmd, "expect_yard")) return (Construction_Yard(Run.Players[a].House) != NULL) == (b != 0);
	if (!strcmp(cmd, "expect_curse")) return Run.Curses == a;
	if (!strcmp(cmd, "expect_mode")) return Run.Mode == a;
	if (!strcmp(cmd, "expect_humans")) return Humans_Alive() == a;
	_snprintf(out, size, "unknown command");
	return 0;
}
#endif

}
