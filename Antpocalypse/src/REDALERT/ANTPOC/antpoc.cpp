/*
** Antpocalypse: Endless Survival -- the survival director.
**
** Everything that changes during a run lives in one plain struct (Run), which is saved as a block.
** It holds TARGETs, house enums and frame numbers only: never pointers.
*/
#include "../function.h"		// win32lib has a function.h too
#include "../SidebarGlyphx.h"
#include "antpoc.h"
#include "antpoc_profile.h"
#include "../../hud/hud_api.h"

extern void Logic_Switch_Player_Context(HouseClass * house);
extern void Antpoc_Message(HouseClass * house, const char * text, float seconds);
extern void Antpoc_Ping(HouseClass * house, COORDINATE coord);

namespace Antpoc {

enum {
	MAX_HUMANS = 2,
	MAX_LIVE_ANTS = 55,				// of a wave
	MAX_NEST_ANTS = 24,				// on top of that, so nests never hold up a wave
	MAX_BACKLOG = 120,				// unspawned ants carried between waves
	WP_SPAWN = 26, WP_SPAWN_COUNT = 16,
	WP_OBJECTIVE = 42, WP_OBJECTIVE_COUNT = 16,
	WP_BREACH = 58, WP_BREACH_COUNT = 8,
	WP_GATE_LEFT = 66, WP_GATE_RIGHT = 67, WP_RUINS = 68,		// only on the Fortress map, which is how the mod knows it
	SPAWN_CLEARANCE = 15,			// cells between a spawn point and any player building
	DROPOFF_RANGE = 8,				// cells from a Construction Yard that counts as home
	LULL_SECONDS = 20,
	FIRST_LULL_SECONDS = 30,
	FIGHT_SECONDS = 150,
	CURSE_WAVES = 5,
	ARRIVAL_RANGE = 8,				// cells: player units this close bring an objective to life
	REACH_SECONDS = 300,			// how long an objective waits to be reached
	ANT_AIR_RANGE = 6,				// cells at which fire ants notice aircraft
	ANT_AIR_MISS = 25,				// percent
	MAX_NESTS = 4, NEST_LEVELS = 4,
	NEST_FIRST_WAVE = 4, NEST_EVERY = 3,
	MAX_OUTPOSTS = 3,
	MAX_RUINS = 10,
	MAX_DROPS = 8,
	OUTPOST_RANGE = 5, OUTPOST_HOLD = 10,		// cells, seconds
	REROLL_COST = 300, BANISH_COST = 750,
	SETUP_SECONDS = 30,							// how long a start choice waits when there is no overlay to pause for it
	NEST_RAIDER = 10,
	NEST_LEASH = 7,								// cells a guard strays before it goes back
	RAID_WARNING = 10, RAID_EVERY = 60,			// seconds
	MAX_DEFENCES = 80, DEFENCE_TOP = 3,			// upgraded defences tracked, highest level
	STATE_VERSION = 7
};
static unsigned long const STATE_MAGIC = 0x50544E41UL;	// "ANTP"

/*
** Frames per real second. The engine's nominal 15 is only a unit: the game-speed setting runs it at roughly 20 to 60,
** so timers people live by are scaled to the measured rate. Only the host simulates, so a wall clock is safe here.
*/
static int Second = TICKS_PER_SECOND;

static HousesType const ANT_HOUSE = HOUSE_BAD;

enum ModeType { MODE_OFF, MODE_SOLO, MODE_COOP };
enum { IN_SOLO = 1, IN_COOP = 2, IN_BOTH = 3 };
enum Rarity { COMMON, RARE, LEGENDARY, CURSED, COMBO, SETUP, LOCKED };		// order shared with the overlay
enum WavePhase { WAVE_LULL, WAVE_SPAWNING, WAVE_FIGHTING };
enum ObjectiveType { OBJ_NONE, OBJ_EVAC, OBJ_RELAY, OBJ_CONVOY, OBJ_HIVE, OBJ_COUNT };
enum { CURSE_ACID = 1, CURSE_NIGHT = 2, CURSE_FRENZY = 4 };
enum OfferKind { OFFER_UPGRADE, OFFER_CURSE, OFFER_DIFFICULTY, OFFER_COMMANDER, OFFER_BRIEFING };
enum DifficultyType { DIFF_RECRUIT, DIFF_VETERAN, DIFF_NIGHTMARE };
enum CommanderType { COMMANDER_TANYA, COMMANDER_VOLKOV, COMMANDER_MECHANIC, COMMANDER_COUNT };
enum ThemeType { THEME_PLAIN, THEME_SCOUTS, THEME_FIRE, THEME_SAPPERS, THEME_SIDES, THEME_SHELLS, THEME_QUEEN, THEME_COUNT };
enum QueenType { QUEEN_BROOD, QUEEN_BURROW, QUEEN_ACID, QUEEN_COUNT };
enum OutpostType { OUTPOST_SUPPLY, OUTPOST_LOOKOUT, OUTPOST_ORE };

// Recruit, Veteran, Nightmare
static int const EnemyPercent[3] = {75, 100, 130};
static int const CountPercent[3] = {75, 100, 130};
static int const XPPercent[3] = {80, 100, 130};
static char const * const DifficultyName[3] = {"Recruit", "Veteran", "Nightmare"};
static char const * const ThemeName[THEME_COUNT] = {"", "Scout Rush", "Fire Swarm", "Sapper Siege", "All Sides", "Thick Shells", "Queen"};
static char const * const QueenName[QUEEN_COUNT] = {"Brood Queen", "Burrowing Queen", "Acid Queen"};
static char const * const OutpostName[MAX_OUTPOSTS] = {"Supply Depot", "Lookout", "Ore Works"};
static char const * const Compass[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};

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
	// Earned by reaching waves
	CARD_ELITE, CARD_MAMMOTH, CARD_COOLDOWN, CARD_PROFITS,
	CARD_PARATROOPS,
	// Combos: each needs two other cards
	CARD_CHAIN, CARD_BURN, CARD_WARMACHINE, CARD_BOUNTY, CARD_LASTSTAND, CARD_FORTRESS,
	// Added in 1.2, after the rest so earlier card numbers stay put
	CARD_DECOY, CARD_SALVAGE, CARD_MINES, CARD_BANE, CARD_COLLAPSE, CARD_JAMMER, CARD_SATELLITE, CARD_DEMO,
	CARD_ADRENALINE, CARD_COILS, CARD_WALLS, CARD_INTEREST, CARD_VETERANS, CARD_DOUBLE,
	CARD_LASTLINE, CARD_NAPALM,
	CARD_UPGRADES,
	// Curses: offered by vote, never in the upgrade pool
	CARD_CURSE_ACID = CARD_UPGRADES, CARD_CURSE_NIGHT, CARD_CURSE_FRENZY, CARD_CURSE_NONE,
	// Start of the run
	CARD_DIFF_RECRUIT, CARD_DIFF_VETERAN, CARD_DIFF_NIGHTMARE, CARD_DIFF_DAILY,
	CARD_CMD_TANYA, CARD_CMD_VOLKOV, CARD_CMD_MECHANIC,
	// Sidebar buttons for players without the overlay
	CARD_REROLL, CARD_ABILITY,
	// Cameo of the banked reinforcement drop
	CARD_DROP,
	// Closes the mission objective for players without the overlay
	CARD_BRIEFING,
	// Raises the one defence selected, for players without the overlay
	CARD_DEFENCE,
	CARD_COUNT
};

struct CardDef { char const * Asset; char const * Name; char const * Effect; char const * Desc; char Rare; char Modes; char MaxStacks; };

// MaxStacks 0 = no limit. Asset names key into RABUILDABLES.XML as RA_<asset>; 15 characters at most.
static CardDef const Cards[CARD_COUNT] = {
	{"AP_CASH", "War Chest", "instant credits",
		"Headquarters wires emergency funds to your base. The amount grows with each wave survived.",
		COMMON, IN_BOTH, 0},
	{"AP_TANKS", "Armor Drop", "banked: 2 veteran tanks",
		"Adds a drop of two veteran tanks to your Superweapons tab. Land them anywhere, whenever you like.",
		COMMON, IN_BOTH, 0},
	{"AP_ROCKETS", "Rocket Squad", "banked: 6 rocket soldiers",
		"Adds a drop of six veteran rocket soldiers to your Superweapons tab. Land them anywhere, whenever you like.",
		COMMON, IN_BOTH, 0},
	{"AP_REPAIR", "Field Repairs", "full repair: buildings and units",
		"Instantly restores every building, vehicle and soldier you own to full health.",
		COMMON, IN_BOTH, 0},
	{"AP_NUKE", "A-Bomb", "banked: one launch",
		"Adds an atom bomb to your Superweapons tab. Keep it until you need it. They stack up.",
		LEGENDARY, IN_BOTH, 0},
	{"AP_IRON", "Iron Curtain", "banked: one use",
		"Adds an Iron Curtain charge to your Superweapons tab: makes a unit or building invulnerable for a while. They stack up.",
		RARE, IN_BOTH, 0},
	{"AP_AIR", "Airstrike", "banked: one bombing run",
		"Adds a parabomb run to your Superweapons tab. Call it in when and where you like. They stack up.",
		COMMON, IN_BOTH, 0},
	{"AP_CHRONO", "Chronoshift", "banked: one use",
		"Adds a Chronoshift charge to your Superweapons tab: teleport a vehicle anywhere. They stack up.",
		RARE, IN_BOTH, 0},
	{"AP_FIRE", "Hot Loads", "+10% firepower",
		"Everything you own deals more damage for the rest of the run. Stacks.",
		COMMON, IN_BOTH, 8},
	{"AP_ARMOR", "Plating", "-8% damage taken",
		"Everything you own takes less damage for the rest of the run. Stacks.",
		COMMON, IN_BOTH, 8},
	{"AP_SPEED", "Overdrive", "+10% ground speed",
		"All your ground units move faster for the rest of the run. Stacks.",
		COMMON, IN_BOTH, 5},
	{"AP_INCOME", "War Bonds", "+4 credits per second",
		"Steady extra income that needs no harvesters. Stacks without limit.",
		COMMON, IN_BOTH, 0},
	{"AP_CHEAP", "Mass Production", "-8% costs",
		"Units and buildings cost less for the rest of the run. Stacks.",
		COMMON, IN_BOTH, 5},
	{"AP_BUILD", "Night Shift", "-12% build time",
		"Units and buildings finish sooner for the rest of the run. Stacks.",
		COMMON, IN_BOTH, 5},
	{"AP_ROF", "Autoloaders", "+10% rate of fire",
		"All your weapons, including turrets and Tesla Coils, fire faster. Stacks.",
		RARE, IN_BOTH, 6},
	{"AP_GEN", "Generators", "+150 power",
		"Extra power for your base that cannot be destroyed. Stacks.",
		COMMON, IN_BOTH, 4},
	{"AP_HROCKET", "Dual Rockets", "Commander shots explode",
		"Every shot your Commander fires explodes on impact. Stacks.",
		RARE, IN_BOTH, 3},
	{"AP_HAURA", "Repair Aura", "Commander repairs nearby vehicles",
		"Vehicles near your Commander repair themselves every second. Stacks.",
		RARE, IN_BOTH, 3},
	{"AP_HSPRINT", "Sprint", "Commander +20% speed",
		"Your Commander moves faster. Stacks.",
		COMMON, IN_BOTH, 3},
	{"AP_HPLATE", "Body Armor", "Commander -25% damage taken",
		"Your Commander takes less damage. Stacks.",
		COMMON, IN_BOTH, 4},
	{"AP_HRESP", "Fast Deploy", "Commander returns 15s sooner",
		"Cuts the wait before a fallen Commander returns to your Construction Yard. Stacks.",
		COMMON, IN_BOTH, 3},
	{"AP_HREGEN", "Stimulants", "Commander regenerates",
		"Your Commander heals a little every second. Stacks.",
		COMMON, IN_BOTH, 3},
	{"AP_HPOWER", "Marksman", "Commander +25% firepower",
		"Your Commander deals more damage. Stacks.",
		COMMON, IN_BOTH, 4},
	{"AP_CONVOY", "Supply Convoy", "partner +$2500, you +2 credits/sec",
		"Sends your partner a cash shipment and permanently raises your own income.",
		COMMON, IN_COOP, 0},
	{"AP_SWAP", "Chrono-Swap", "8 vehicles to partner's beacon",
		"Teleports up to eight of your vehicles to your partner's beacon, or their base if there is none.",
		RARE, IN_COOP, 0},
	{"AP_JOINT", "Joint Research", "unlock both tech trees",
		"Adds the other side's units and buildings to your build list.",
		RARE, IN_COOP, 1},
	{"AP_GRID", "Shared Grid", "link both bases' power",
		"Joins both bases to one power grid. Defenses shut down only if both bases lose power.",
		RARE, IN_COOP, 1},
	{"AP_SCONVOY", "Supply Drop", "+$2000 and +2 credits/sec",
		"An immediate cash shipment, plus a permanent rise in income.",
		COMMON, IN_SOLO, 0},
	{"AP_SRECALL", "Recall", "8 farthest vehicles return home",
		"Teleports up to eight vehicles that are far from home back to your base.",
		RARE, IN_SOLO, 0},
	{"AP_SMARKET", "Black Market", "-15% costs",
		"A large permanent discount on everything you build. Stacks.",
		RARE, IN_SOLO, 2},
	{"AP_SGRID", "Backup Grid", "no brownout above half power",
		"Your base keeps running at full strength as long as it has half the power it needs.",
		RARE, IN_SOLO, 1},
	{"AP_ELITE", "Elite Squad", "banked: 4 shock troopers",
		"Adds a drop of four veteran Tesla infantry to your Superweapons tab. Land them anywhere, whenever you like.",
		COMMON, IN_BOTH, 0},
	{"AP_MAMMOTH", "Mammoth Drop", "banked: 1 Mammoth Tank",
		"Adds a veteran Mammoth Tank drop to your Superweapons tab. Land it anywhere, whenever you like.",
		RARE, IN_BOTH, 0},
	{"AP_COOLDOWN", "Second Wind", "Commander power 25% sooner",
		"Your Commander's power recharges faster. Stacks.",
		RARE, IN_BOTH, 3},
	{"AP_PROFITS", "War Profits", "+1 credit/sec per 3 waves survived",
		"Income that grows with every third wave you get through.",
		RARE, IN_BOTH, 2},
	{"AP_PARA", "Paratroopers", "banked: one paradrop",
		"Adds a paratrooper drop to your Superweapons tab. Use it when and where you like. They stack up.",
		COMMON, IN_BOTH, 0},
	{"AP_CHAIN", "Chain Lightning", "Tesla hits arc to 2 more ants",
		"Combo of Autoloaders and Generators. Every Tesla weapon you own arcs to two nearby ants.",
		COMBO, IN_BOTH, 1},
	{"AP_BURN", "Burning Dead", "killed ants burn other ants",
		"Combo of Hot Loads and Dual Rockets. Ants you kill explode and hurt only the ants around them.",
		COMBO, IN_BOTH, 1},
	{"AP_WARMACH", "War Machine", "vehicles repair themselves",
		"Combo of Overdrive and Plating. All your vehicles repair a little every second.",
		COMBO, IN_BOTH, 1},
	{"AP_BOUNTY", "Bounty", "+$15 for every ant killed",
		"Combo of War Bonds and Mass Production. Every ant your forces kill pays out.",
		COMBO, IN_BOTH, 1},
	{"AP_LASTST", "Last Stand", "Commander survives a fatal blow",
		"Combo of Body Armor and Stimulants. A hit that would kill your Commander heals them instead, once every 2 minutes.",
		COMBO, IN_BOTH, 1},
	{"AP_FORTRESS", "Fortress", "buildings repair themselves",
		"Combo of Plating and Night Shift. All your buildings repair a little every second.",
		COMBO, IN_BOTH, 1},
	{"AP_DECOY", "Pheromone Decoy", "banked: lure ants for 20s",
		"Banked. Drop a scent lure, marked by a smoke flare, where you like: for 20 seconds every ant within 12 cells heads for it instead of your base.",
		RARE, IN_BOTH, 0},
	{"AP_SALVAGE", "Chitin Salvage", "ants killed near base leave ore",
		"Ants killed within 12 cells of your Construction Yard sometimes leave a patch of ore behind.",
		RARE, IN_BOTH, 1},
	{"AP_MINES", "Minefield", "banked: 12 anti-tank mines",
		"Banked. Lays a ring of 12 anti-tank mines around the spot you choose. Ants that step on them blow up.",
		COMMON, IN_BOTH, 0},
	{"AP_BANE", "Queen's Bane", "+50% damage to Queens and nests",
		"Everything you own does 50% more damage to Queens, nests and hives. Stacks twice.",
		COMMON, IN_BOTH, 2},
	{"AP_COLLAPSE", "Tunnel Collapse", "breaches warned earlier, half the ants",
		"Tunnel breaches are announced 25 seconds ahead instead of 15, and bring half as many ants.",
		COMMON, IN_BOTH, 1},
	{"AP_JAMMER", "Hive Jammer", "nests send ants 30% slower",
		"Every nest releases its ants 30% more slowly.",
		RARE, IN_BOTH, 1},
	{"AP_SAT", "Spy Satellite", "banked: reveal the map",
		"Banked. Reveals the whole map and pings every nest when you use it. Offered once a run.",
		COMMON, IN_BOTH, 1},
	{"AP_DEMO", "Demo Truck", "banked: one Demolition Truck",
		"Banked. A Demolition Truck lands where you choose. Drive it into a swarm or a nest.",
		COMMON, IN_BOTH, 0},
	{"AP_ADREN", "Adrenaline", "Commander fires twice as fast when hurt",
		"While your Commander is below 30% health, he fires twice as fast.",
		RARE, IN_BOTH, 1},
	{"AP_COILS", "Overcharged Coils", "Tesla Coils ignore low power",
		"Tesla Coils keep firing at full strength even when your power is low.",
		COMMON, IN_BOTH, 1},
	{"AP_WALLS", "Hardened Walls", "walls take 40% less from ants",
		"Ants and Sappers do 40% less damage to your walls.",
		COMMON, IN_BOTH, 1},
	{"AP_INTEREST", "Interest", "+5% of your credits each wave",
		"At the end of every wave you gain 5% of your credits, up to $1500.",
		RARE, IN_BOTH, 1},
	{"AP_VETS", "Veteran Corps", "new units arrive as veterans",
		"Every unit you build arrives as a veteran: 25% more firepower and 15% less damage taken.",
		RARE, IN_BOTH, 1},
	{"AP_DOUBLE", "Double or Nothing", "next 3 drafts show 4 cards",
		"Your next three level-ups offer four cards instead of three, but you lose one stack of a random lasting upgrade now.",
		LEGENDARY, IN_BOTH, 1},
	{"AP_LASTLINE", "Last Line", "defences fire twice as fast in a crisis",
		"Combo of Fortress and Autoloaders. When a Construction Yard drops below 25% health, all your defences fire twice as fast for 20 seconds. Once every 90 seconds.",
		COMBO, IN_BOTH, 1},
	{"AP_NAPALM", "Napalm Moat", "ants that bite walls catch fire",
		"Combo of Burning Dead and Hardened Walls. Ants attacking your walls catch fire and burn the ants around them.",
		COMBO, IN_BOTH, 1},
	{"AP_CACID", "Curse: Acid", "ants explode, +30% XP",
		"Ants burst when they die and burn whatever is next to them. Lasts 5 waves.",
		COMMON, IN_BOTH, 0},
	{"AP_CNIGHT", "Curse: Night", "shroud, -40% sight, +40% XP",
		"The map goes dark again and your units see a shorter distance. Lasts 5 waves.",
		COMMON, IN_BOTH, 0},
	{"AP_CFRENZY", "Curse: Frenzy", "ants +50% speed -25% HP, +25% XP",
		"Ants are much faster but have less health. Lasts 5 waves.",
		COMMON, IN_BOTH, 0},
	{"AP_CNONE", "No Curse", "decline",
		"Carry on as normal, with no bonus and no penalty.",
		COMMON, IN_BOTH, 0},
	{"AP_DEASY", "Recruit", "easier ants, 80% XP",
		"Fewer and weaker ants. Levels come more slowly.",
		SETUP, IN_BOTH, 0},
	{"AP_DNORM", "Veteran", "the standard fight, 100% XP",
		"The run as it was meant to be played.",
		SETUP, IN_BOTH, 0},
	{"AP_DHARD", "Nightmare", "harder ants, 130% XP",
		"More and tougher ants, and more nests. Levels come faster.",
		SETUP, IN_BOTH, 0},
	{"AP_DDAILY", "Daily Run", "today's shared run, Veteran",
		"The same Commander, card draws and wave types for everyone today. Scores go on their own table. All cards are unlocked.",
		SETUP, IN_BOTH, 0},
	{"AP_CTANYA", "Tanya", "Power: Demolition",
		"Fast and deadly. Demolition blasts every ant close to her.",
		SETUP, IN_BOTH, 0},
	{"AP_CVOLKOV", "Volkov", "Power: Overcharge",
		"Tough, with heavy weapons. Overcharge makes him and nearby vehicles invulnerable for 8 seconds.",
		SETUP, IN_BOTH, 0},
	{"AP_CMECH", "Combat Mechanic", "Power: Field Overhaul",
		"Repairs vehicles just by being near. Field Overhaul restores half the health of everything close by.",
		SETUP, IN_BOTH, 0},
	{"AP_REROLL", "Reroll", "new cards for credits",
		"Replace the cards on offer.",
		SETUP, IN_BOTH, 0},
	{"AP_ABILITY", "Commander Power", "use it now",
		"Uses your Commander's power.",
		SETUP, IN_BOTH, 0},
	{"AP_DROP", "Reinforcements", "land your next banked drop",
		"Lands the oldest banked reinforcements at the spot you choose.",
		SETUP, IN_BOTH, 0},
	{"AP_BRIEF", "Continue", "start the run",
		"Survive as many waves of giant ants as you can. The run ends when you have no production building or MCV left.",
		SETUP, IN_BOTH, 0},
	{"AP_DEFLVL", "Upgrade Defence", "raise the selected defence a level",
		"Level 2 fires 50% faster, level 3 also does 50% more damage. Costs half, then three quarters, of the building's price.",
		SETUP, IN_BOTH, 0},
};

// The mission objective shown before anything else.
static char const Briefing[] =
	"Survive as many waves of giant ants as you can. The run ends when you have no production building or MCV left. "
	"Kill ants to level up and pick upgrade cards. Destroy nests before they grow, hold outposts, and take back the "
	"ruined base with Engineers. A Queen comes every fifth wave.";

struct ComboDef { int Card, NeedA, NeedB; };
static ComboDef const Combos[] = {
	{CARD_CHAIN, CARD_ROF, CARD_GENERATOR}, {CARD_BURN, CARD_FIREPOWER, CARD_HERO_ROCKETS}, {CARD_WARMACHINE, CARD_SPEED, CARD_ARMOR},
	{CARD_BOUNTY, CARD_INCOME, CARD_CHEAP}, {CARD_LASTSTAND, CARD_HERO_PLATE, CARD_HERO_REGEN}, {CARD_FORTRESS, CARD_ARMOR, CARD_BUILD},
	{CARD_LASTLINE, CARD_FORTRESS, CARD_ROF}, {CARD_NAPALM, CARD_BURN, CARD_WALLS},
};

struct UnlockDef { int Card, Wave; };
static UnlockDef const Unlocks[] = {
	{CARD_ELITE, 5}, {CARD_MAMMOTH, 8}, {CARD_CMD_MECHANIC, 10}, {CARD_COOLDOWN, 12}, {CARD_PROFITS, 15},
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
	int OfferSerial;
	bool OfferRare;
	int IncomePerSecond;
	bool BothTech;
	int OfferKind;
	int Rerolls;				// of the offer on screen; each one costs more
	int DraftNumber;			// drafts rolled so far: keys the daily run's card draws
	bool Banished[CARD_UPGRADES];
	int Commander;
	long PowerReady, LastStandReady;
	int Bank[SPC_COUNT];			// special weapons held in reserve, including the one shown as ready
	bool Armed[SPC_COUNT];		// the ready one came from the bank
	int Drops[MAX_DROPS];			// cards of the banked reinforcements, oldest first
	long LastLineUntil, LastLineReady;		// Last Line: defences fire faster until; may fire again from
	int BigDrafts;				// Double or Nothing: drafts left that show four cards
	bool Wide;					// the draft on offer shows four cards
};

struct NestState { TARGET Target; CELL Cell; int Level, GrowWave, LastStrength; long NextAnt, NextGuard, NextAlarm, RaidFrame; };	// RaidFrame: when the next raid sets out, level 4 only
struct Defence { TARGET Target; CELL Cell; char Level; };		// a defence above level 1

struct OutpostState { TARGET Target; CELL Cell; int Kind, Owner, Hold, Lose; bool Seeded; };		// Owner -1 = nobody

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
	long TimersFrom;				// the frame the opening break started: when the choices at the start were made
	CELL DecoyCell;				// Pheromone Decoy: where ants go until DecoyEnd
	long DecoyEnd;
	int Pending[ROLE_COUNT];
	int QueensAlive, NoSapperUntil;
	// objective
	int Objective;
	CELL ObjectiveCell;
	long ObjectiveEnd, NextObjective;
	TARGET ObjectiveTargets[4];
	int ObjectivePlayer, ObjectiveHold, ObjectiveDone;
	bool ObjectiveWaiting;			// nobody has reached it yet: its units are neutral and cannot be hurt
	// breach
	long BreachFrame, NextBreach;
	CELL BreachCell;
	// curses
	int Curses, CurseEnd;
	long VoteEnd;
	int VoteKind;
	// run settings and tallies
	int Difficulty;
	unsigned long DailySeed;		// 0 = not a daily run
	int Theme, NextTheme, QueenKind;
	CELL NextSpawnCell;
	int Kills, HeroKills, QueenKills, NestKills, ObjectivesWon, ObjectiveNumber, Seconds;
	bool Over;
	NestState Nests[MAX_NESTS];
	OutpostState Outposts[MAX_OUTPOSTS];
	TARGET Ruins[MAX_RUINS];		// what is left of the mission's base, until captured
	CELL RuinCell;
	int CaptureCount;				// engineers that have just gone in: settled on the next tick
	TARGET CaptureTarget[8];
	HousesType CaptureHouse[8];
	// ants caught by Burning Dead, hurt on the next tick
	int BurnCount;
	COORDINATE Burns[32];
	// deaths whose blast is applied on the next tick, outside the damage call that caused them
	int BlastCount;
	COORDINATE Blasts[32];
	Defence Defences[MAX_DEFENCES];
};

static RunState Run;
static bool OverlayAllowed = true;	// [Antpocalypse] Overlay=no turns the overlay off
static bool Enabled;				// the current map carries the marker section
static int OverRank;				// place the finished run took in its score table
static bool BlastFromAcid;			// acid never hurts ants
static bool BlastFromAnts;			// the ants' own blasts (acid, breaches) never hurt harvesters
static CCINIClass * DefaultRules;
#ifdef ANTPOC_TEST
static bool TestGod;
static TARGET TestDefence;			// test builds: the pillbox being upgraded
static TARGET TestHarvester;			// test builds: the harvester left out among the ants
static int TestHarvesterHP;
static int TestWalls;
static TARGET TestAir;
static long TestMark;
#endif

/*
** Stats. Ants have no section in RULES.INI, so these apply before the map's own sections, which can override them.
** Ants use their own warhead and weapons: overriding Super or TeslaZap would also change player Tesla coils.
*/
static char const DefaultRulesText[] =
	"[AntBite]\nSpread=1\nWall=yes\nWood=yes\nVerses=100%,100%,90%,75%,60%\nInfDeath=2\n"
	"[Mandible]\nDamage=40\nROF=20\nRange=1.5\nProjectile=Invisible\nSpeed=100\nWarhead=AntBite\nReport=ANTBITE\n"
	"[AntFlame]\nAA=yes\nAG=no\nHigh=yes\nShadow=no\nROT=30\nRotates=no\nAnimates=yes\nTranslucent=yes\nImage=FB1\n"
	"[AntFlak]\nDamage=25\nROF=45\nRange=5\nProjectile=AntFlame\nSpeed=40\nWarhead=AP\nReport=FIREBL3\n"
	"[AntSpit]\nDamage=45\nROF=50\nRange=3.5\nProjectile=Fireball\nSpeed=12\nWarhead=Fire\nReport=FIREBL3\n"
	"[AntZap]\nDamage=35\nROF=25\nRange=1.75\nProjectile=Invisible\nSpeed=100\nWarhead=AntBite\nReport=ANTBITE\n"
	"[ANT1]\nName=Warrior Ant\nPrimary=Mandible\nStrength=125\nArmor=light\nTechLevel=-1\nSight=3\nSpeed=7\nOwner=ussr\nCost=700\nPoints=10\nROT=8\nTracked=yes\nCrewed=no\nNoMovingFire=yes\nGuardRange=5\n"
	"[ANT2]\nName=Fire Ant\nPrimary=AntSpit\nSecondary=AntFlak\nStrength=75\nArmor=light\nTechLevel=-1\nSight=3\nSpeed=7\nOwner=ussr\nCost=700\nPoints=14\nROT=6\nTracked=yes\nCrewed=no\nNoMovingFire=yes\nGuardRange=5\n"
	"[ANT3]\nName=Scout Ant\nPrimary=AntZap\nStrength=85\nArmor=light\nTechLevel=-1\nSight=3\nSpeed=9\nOwner=ussr\nCost=700\nPoints=8\nROT=9\nTracked=yes\nCrewed=no\nNoMovingFire=yes\nGuardRange=5\n"
	"[QUEE]\nName=Ant Hive\nStrength=800\nArmor=wood\nTechLevel=-1\nSight=3\nPoints=60\nCapturable=no\nCrewed=no\nBib=no\n"
	"[LAR1]\nName=Ant Nest\nStrength=350\nArmor=wood\nTechLevel=-1\nPoints=30\nCapturable=no\nCrewed=no\n"
	"[LAR2]\nName=Ant Nest\nStrength=550\nArmor=wood\nTechLevel=-1\nPoints=40\nCapturable=no\nCrewed=no\n"
	"[E7]\nPrimary=Vulcan\nSecondary=Dragon\nStrength=350\nArmor=flak\nTechLevel=-1\nSight=6\nSpeed=6\nC4=yes\nInfiltrate=yes\n"
	"[GNRL]\nName=Volkov\nPrimary=ChainGun\nSecondary=MammothTusk\nStrength=450\nArmor=light\nTechLevel=-1\nSight=6\nSpeed=5\nC4=yes\nInfiltrate=yes\n";

/*
** ---------------------------------------------------------------- helpers
*/
bool Active(void) { return Enabled && Run.Mode != MODE_OFF; }

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/*
** Randomness that shapes a run: card draws, wave types, objectives. On a daily run it depends only on the day and the
** key, so everyone gets the same draws whatever happens on their battlefield.
*/
static int Fate(unsigned long key, int lo, int hi)
{
	if (Run.DailySeed == 0) return Random_Pick(lo, hi);
	unsigned long h = Run.DailySeed ^ (key * 2654435761UL);
	h ^= h >> 15; h *= 2246822519UL; h ^= h >> 13; h *= 3266489917UL; h ^= h >> 16;
	return lo + (int)(h % (unsigned long)(hi - lo + 1));
}
enum { FATE_DRAFT = 1000000, FATE_THEME = 2000000, FATE_OBJECTIVE = 3000000, FATE_COMMANDER = 4000000, FATE_MIX = 5000000 };

static bool Unlocked(int card)
{
	if (Run.DailySeed != 0) return true;
	for (int i = 0; i < ARRAY_SIZE(Unlocks); i++) {
		if (Unlocks[i].Card == card) return max(Run.Wave, Profile_Best_Wave()) >= Unlocks[i].Wave;
	}
	return true;
}

static int Unlock_Wave(int card)
{
	for (int i = 0; i < ARRAY_SIZE(Unlocks); i++) if (Unlocks[i].Card == card) return Unlocks[i].Wave;
	return 0;
}

// Compass direction 0-7, clockwise from north.
static int Direction_8(CELL from, CELL to)
{
	int dx = Cell_X(to) - Cell_X(from), dy = Cell_Y(to) - Cell_Y(from);
	int ax = abs(dx), ay = abs(dy);
	bool flat = ay * 2 < ax, steep = ax * 2 < ay;
	if (steep) return dy < 0 ? 0 : 4;
	if (flat) return dx > 0 ? 2 : 6;
	if (dx > 0) return dy < 0 ? 1 : 3;
	return dy < 0 ? 7 : 5;
}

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

static bool Is_Harvester(ObjectClass const * o)
{
	return o != NULL && o->What_Am_I() == RTTI_UNIT && *(UnitClass const *)o == UNIT_HARVESTER;
}

// Ants leave harvesters alone: they never pick one as a target, go round one in their way, and their bites,
// spit and blasts never hurt one.
bool Ant_Ignores(TechnoClass const * ant, void const * object)
{
	return Active() && Is_Ant(ant) && Is_Harvester((ObjectClass const *)object);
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

// Ants that belong to a wave. What nests keep or send out on their own must not stop a wave from ending.
static int Wave_Ants(void)
{
	int n = 0;
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (Is_Ant(u) && !u->IsInLimbo && u->AntNest == 0) n++;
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

static void Sound(PlayerState const & p, VocType voc)
{
	if (Alive(p)) Sound_Effect(voc, fixed(1), 1, 0, p.House);
}

static void Sound_All(VocType voc)
{
	for (int i = 0; i < Run.PlayerCount; i++) Sound(Run.Players[i], voc);
}

static void Blast(COORDINATE coord, int damage, WarheadType warhead)
{
	new AnimClass(Combat_Anim(damage, warhead, LAND_CLEAR), coord);
	Explosion_Damage(coord, damage, NULL, warhead);
}

/*
** ---------------------------------------------------------------- the Fortress map
**
** One cliff line with one gate in it: the bases are behind it, everything else is in front. The engine's path finder
** feels its way along an obstacle and gives up long before it has followed a cliff that size, so ants are walked to the
** gate step by step. Everything here comes from the terrain and is worked out again after loading a saved game.
*/
static bool GateKnown;
static short GateDist[MAP_CELL_TOTAL];				// steps to the gate from the open side, -1 where there is no way
static bool BehindGate[MAP_CELL_TOTAL];				// the bases' side

static bool Fortress(void) { return Scen.Waypoint[WP_GATE_LEFT] > 0 && Scen.Waypoint[WP_GATE_RIGHT] > 0; }

static bool Open_Ground(int cell)
{
	if (cell < 0 || cell >= MAP_CELL_TOTAL || !Map.In_Radar((CELL)cell)) return false;
	CellClass const & c = Map[(CELL)cell];
	LandType land = c.TType == TEMPLATE_NONE || c.TType == 0xFF ? LAND_CLEAR : TemplateTypeClass::As_Reference(c.TType).Land_Type(c.TIcon);
	return land != LAND_ROCK && land != LAND_WATER && land != LAND_RIVER;
}

// Walks outwards from the gate on one side of its row, never cutting a corner.
static void Flood_From_Gate(bool behind)
{
	static CELL queue[MAP_CELL_TOTAL];
	static int const step[8] = {1, -1, MAP_CELL_W, -MAP_CELL_W, MAP_CELL_W + 1, MAP_CELL_W - 1, 1 - MAP_CELL_W, -1 - MAP_CELL_W};
	static short dist[MAP_CELL_TOTAL];
	int left = Scen.Waypoint[WP_GATE_LEFT], right = Scen.Waypoint[WP_GATE_RIGHT];
	int head = 0, tail = 0;
	memset(dist, -1, sizeof(dist));
	for (int c = left; c <= right; c++) {
		dist[c] = 0;
		int next = c + (behind ? -MAP_CELL_W : MAP_CELL_W);
		if (Open_Ground(next)) { dist[next] = 1; queue[tail++] = (CELL)next; }
	}
	while (head < tail) {
		int c = queue[head++];
		for (int i = 0; i < 8; i++) {
			int q = c + step[i];
			if (!Open_Ground(q) || dist[q] >= 0) continue;
			if (i >= 4 && (!Open_Ground(XY_Cell(Cell_X((CELL)q), Cell_Y((CELL)c))) || !Open_Ground(XY_Cell(Cell_X((CELL)c), Cell_Y((CELL)q))))) continue;
			dist[q] = dist[c] + 1;
			queue[tail++] = (CELL)q;
		}
	}
	for (int c = 0; c < MAP_CELL_TOTAL; c++) {
		if (behind) BehindGate[c] = dist[c] > 0;
		else GateDist[c] = dist[c];
	}
}

static void Learn_Gate(void)
{
	if (GateKnown) return;
	GateKnown = true;
	Flood_From_Gate(true);
	Flood_From_Gate(false);
}

// Both cells on the same side of the cliffs. Always true on a map without them.
static bool Same_Side(CELL a, CELL b)
{
	if (!Fortress()) return true;
	Learn_Gate();
	return BehindGate[a] == BehindGate[b];
}

static CELL Gate_Cell(int dx, int dy)				// from the middle of the gate; negative dy is inside
{
	CELL left = Scen.Waypoint[WP_GATE_LEFT], right = Scen.Waypoint[WP_GATE_RIGHT];
	return XY_Cell((Cell_X(left) + Cell_X(right)) / 2 + dx, Cell_Y(left) + dy);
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
	// The shapes were loaded before these rules named one.
	((void const *&)BulletTypeClass::As_Reference(BULLET_ANT_FLAME).ImageData) = BulletTypeClass::As_Reference(BULLET_FIREBALL).ImageData;
}

void Read_Scenario(CCINIClass & ini)
{
	memset(&Run, 0, sizeof(Run));
	GateKnown = false;
	Enabled = Session.Type == GAME_GLYPHX_MULTIPLAYER && ini.Is_Present("Antpocalypse");
	if (Enabled) {
		Apply_Rules();
		OverlayAllowed = ini.Get_Bool("Antpocalypse", "Overlay", true);
	}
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
static BuildingClass * Spawn_Building(StructType type, HousesType house, CELL cell, bool instant = true, int zone = -1);

/*
** The base the first ant mission starts with, laid out around the Construction Yard with lanes between buildings,
** plus a ring of defenses. Units that start in the way are lifted off and set down again south of the base.
*/
static void Build_Base(PlayerState & p, int zone)
{
	HouseClass * h = House_Of(p);
	BuildingClass * yard = Construction_Yard(p.House);
	if (yard == NULL) return;
	bool soviet = Is_Soviet(h);
	StructType barracks = soviet ? STRUCT_BARRACKS : STRUCT_TENT;
	StructType bunker = soviet ? STRUCT_FLAME_TURRET : STRUCT_CAMOPILLBOX;
	StructType gun = soviet ? STRUCT_FLAME_TURRET : STRUCT_TURRET;
	struct { StructType Type; int X, Y; } const plan[] = {
		{STRUCT_ADVANCED_POWER, -11, -5}, {STRUCT_POWER, -6, -5}, {STRUCT_POWER, -3, -5}, {STRUCT_POWER, 0, -5}, {STRUCT_RADAR, 3, -5}, {STRUCT_STORAGE, 6, -5},
		{barracks, -5, 0}, {STRUCT_WEAP, 5, 0}, {STRUCT_REFINERY, -6, 5}, {STRUCT_REPAIR, 2, 6},
		{gun, -9, -7}, {gun, 10, -7}, {gun, -9, 10}, {gun, 10, 10}, {bunker, -9, 2}, {bunker, 11, 2},
	};
	int x = Cell_X(Coord_Cell(yard->Coord)), y = Cell_Y(Coord_Cell(yard->Coord));

	TechnoClass * moved[64];
	int count = 0;
	for (int i = 0; i < Units.Count() && count < ARRAY_SIZE(moved); i++) {
		UnitClass * u = Units.Ptr(i);
		if (u != NULL && !u->IsInLimbo && u->House->Class->House == p.House) moved[count++] = u;
	}
	for (int i = 0; i < Infantry.Count() && count < ARRAY_SIZE(moved); i++) {
		InfantryClass * n = Infantry.Ptr(i);
		if (n != NULL && !n->IsInLimbo && n->House->Class->House == p.House) moved[count++] = n;
	}
	for (int i = 0; i < count; i++) moved[i]->Limbo();

	for (int i = 0; i < ARRAY_SIZE(plan); i++) {
		int cx = Bound(x + plan[i].X, 3, MAP_CELL_W - 6), cy = Bound(y + plan[i].Y, 3, MAP_CELL_H - 6);
		BuildingClass * b = Spawn_Building(plan[i].Type, p.House, XY_Cell(cx, cy), true, zone);
		if (b == NULL) continue;
		b->Revealed(h);
		if (plan[i].Type == STRUCT_REFINERY) {
			UnitClass * u = Spawn_Unit(UNIT_HARVESTER, p.House, XY_Cell(cx + 1, min(cy + 4, MAP_CELL_H - 3)));
			if (u != NULL) u->Assign_Mission(MISSION_HARVEST);
		}
	}
	CELL rally = XY_Cell(x + 1, min(y + 11, MAP_CELL_H - 4));
	for (int i = 0; i < count; i++) Place(moved[i], rally, moved[i]->What_Am_I() == RTTI_INFANTRY ? SPEED_FOOT : SPEED_TRACK);
	// A small garrison, split between the north and south sides.
	for (int i = 0; i < 4; i++) {
		CELL post = XY_Cell(x + 1 + (i % 2) * 2, Bound(y + (i < 2 ? -8 : 11), 3, MAP_CELL_H - 4));
		if (i % 2 == 0) {
			UnitClass * u = Spawn_Unit(soviet ? UNIT_MTANK : UNIT_MTANK2, p.House, post);
			if (u != NULL) u->Assign_Mission(MISSION_GUARD_AREA);
		}
		for (int k = 0; k < 2; k++) {
			InfantryClass * n = Spawn_Infantry(soviet ? INFANTRY_E2 : INFANTRY_E1, p.House, post);
			if (n != NULL) n->Assign_Mission(MISSION_GUARD_AREA);
		}
	}
	h->IsRecalcNeeded = true;
}

/*
** Walls that narrow the gate to two cells, with guns behind them. In co-op each player gets the half on their own side.
*/
static void Build_Gate(void)
{
	if (!Fortress() || Run.PlayerCount == 0) return;
	Learn_Gate();
	PlayerState * west = &Run.Players[0], * east = &Run.Players[Run.PlayerCount - 1];
	if (Cell_X(Home_Cell(west->House)) > Cell_X(Home_Cell(east->House))) { PlayerState * swap = west; west = east; east = swap; }
	for (int side = 0; side < 2; side++) {
		PlayerState & p = side == 0 ? *west : *east;
		HouseClass * h = House_Of(p);
		ScenarioInit++;
		new OverlayClass(OVERLAY_BRICK_WALL, Scen.Waypoint[side == 0 ? WP_GATE_LEFT : WP_GATE_RIGHT], p.House);
		ScenarioInit--;
		StructType const type[2] = {Is_Soviet(h) ? STRUCT_FLAME_TURRET : STRUCT_CAMOPILLBOX, Is_Soviet(h) ? STRUCT_FLAME_TURRET : STRUCT_TURRET};
		for (int i = 0; i < 2; i++) {
			int dx = i == 0 ? 3 : 5;
			BuildingClass * b = Spawn_Building(type[i], p.House, Gate_Cell(side == 0 ? -dx + 1 : dx, i == 0 ? -4 : -6));
			if (b != NULL) b->Revealed(h);
		}
		h->IsRecalcNeeded = true;
	}
	Map.Zone_Reset(MZONEF_ALL);
}

static void Place_Ruins(void);
static void Place_Outposts(void);
static void Start_Setup(void);
static void Start_Briefing(void);

static void Start_Timers(void)
{
	Run.PhaseEnd = Run.TimersFrom + FIRST_LULL_SECONDS * Second;
	Run.NextObjective = Run.TimersFrom + 240 * Second;
	Run.NextBreach = Run.TimersFrom + 300 * Second;
}

// The opening break starts once the briefing, difficulty and Commander are chosen.
static void Start_Timers_Now(void)
{
	if (Run.Wave != 0 || Run.Phase != WAVE_LULL) return;
	Run.TimersFrom = Frame;
	Start_Timers();
}

static bool ClockSkip;			// the last tick was a pause, so the window being measured is no good

static void Measure_Clock(void)
{
#ifndef ANTPOC_TEST
	static unsigned long since = 0;
	static int frames = 0;
	unsigned long now = timeGetTime();
	if (since == 0 || Frame < 2 || ClockSkip) {
		ClockSkip = false;
		since = now;
		frames = 0;
		return;
	}
	frames++;
	unsigned long elapsed = now - since;
	if (elapsed < 3000) return;
	if (elapsed < 10000) {								// longer means the game was paused
		int rate = Bound((int)(frames * 1000 / elapsed), 10, 70);
		if (abs(rate - Second) > 2) {					// ignore jitter
			Second = rate;
			if (Run.Wave == 0) Start_Timers();			// the opening timers were set before the rate was known
		}
	}
	since = now;
	frames = 0;
#endif
}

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
			p.Commander = Is_Soviet(h) ? COMMANDER_VOLKOV : COMMANDER_TANYA;
#ifndef ANTPOC_TEST
			p.OfferSerial = (int)(timeGetTime() & 0x3FFFFFFF);		// a new match never repeats the last one's offer numbers
#endif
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
	// Everyone already counts neutral as an ally, but not the other way round: without this the ruined base's pillboxes open fire.
	HouseClass * neutral = HouseClass::As_Pointer(HOUSE_NEUTRAL);
	if (neutral != NULL) {
		for (int i = 0; i < Run.PlayerCount; i++) neutral->Make_Ally(Run.Players[i].House);
		neutral->Make_Ally(ANT_HOUSE);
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
		CELL start = Home_Cell(p.House);
		int zone = start != 0 ? Map[start].Zones[MZONE_NORMAL] : -1;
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
		Build_Base(p, zone);
		Spawn_Hero(p, Home_Cell(p.House));
	}
	Build_Gate();

	Run.Difficulty = DIFF_VETERAN;
	Run.Phase = WAVE_LULL;
	Start_Timers();
	Place_Ruins();
	Place_Outposts();
#ifndef ANTPOC_TEST
	Start_Briefing();
#endif
}

void Save_State(unsigned char * buffer, int size)
{
	if (Active() && size >= (int)sizeof(Run)) memcpy(buffer, &Run, sizeof(Run));
}

void Load_State(unsigned char const * buffer, int size)
{
	Enabled = false;
	GateKnown = false;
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
/*
** Defences go up to level 3, one building at a time: level 2 fires faster, level 3 hits harder.
*/
static bool Is_Defence(BuildingClass const * b)
{
	StructType t = b->Class->Type;
	return t == STRUCT_PILLBOX || t == STRUCT_CAMOPILLBOX || t == STRUCT_TURRET || t == STRUCT_FLAME_TURRET || t == STRUCT_TESLA || t == STRUCT_AAGUN || t == STRUCT_SAM;
}

static char const * Defence_Name(BuildingClass const * b)
{
	switch (b->Class->Type) {
		case STRUCT_PILLBOX: return "Pillbox";
		case STRUCT_CAMOPILLBOX: return "Camo Pillbox";
		case STRUCT_TURRET: return "Turret";
		case STRUCT_FLAME_TURRET: return "Flame Tower";
		case STRUCT_TESLA: return "Tesla Coil";
		case STRUCT_AAGUN: return "AA Gun";
		default: return "SAM Site";
	}
}

static Defence * Find_Defence(TechnoClass const * t, bool add)
{
	if (t == NULL || t->What_Am_I() != RTTI_BUILDING) return NULL;
	TARGET target = t->As_Target();
	CELL cell = Coord_Cell(t->Center_Coord());
	Defence * spare = NULL;
	for (int i = 0; i < MAX_DEFENCES; i++) {
		Defence & d = Run.Defences[i];
		if (d.Target == target && d.Cell == cell && d.Level > 1) return &d;
		if (spare == NULL && (d.Level <= 1 || As_Techno(d.Target) == NULL)) spare = &d;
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
static int Level_Cost(BuildingClass const * b, int level) { return b->Class->Raw_Cost() * (level == 2 ? 50 : 75) / 100; }

static char const * const LevelEffect[DEFENCE_TOP + 1] = {"", "Standard", "+50% attack speed", "+50% speed, +50% damage"};
static char const * const LevelAdds[DEFENCE_TOP + 1] = {"", "", "+50% attack speed", "+50% damage"};		// what buying the level adds

int Rearm(TechnoClass const * t, int delay)
{
	if (!Active()) return delay;
	PlayerState * p = Player_For(t->House);
	if (t->What_Am_I() == RTTI_BUILDING) {
		if (Defence_Level(t) >= 2) delay = max(1, delay * 2 / 3);
		if (p != NULL && p->LastLineUntil > (long)Frame && Is_Defence((BuildingClass const *)t)) delay = max(1, delay / 2);
		return delay;
	}
	if (p != NULL && p->Stacks[CARD_ADRENALINE] > 0 && p->Hero == t->As_Target() && t->Strength * 10 < t->Techno_Type_Class()->MaxStrength * 3) delay = max(1, delay / 2);
	return delay;
}

static bool Any_Card(int card)
{
	for (int i = 0; i < Run.PlayerCount; i++) if (Alive(Run.Players[i]) && Run.Players[i].Stacks[card] > 0) return true;
	return false;
}

bool Coils_Overcharged(TechnoClass const * building)
{
	if (!Active() || building == NULL || building->What_Am_I() != RTTI_BUILDING || ((BuildingClass const *)building)->Class->Type != STRUCT_TESLA) return false;
	PlayerState * p = Player_For(building->House);
	return p != NULL && p->Stacks[CARD_COILS] > 0;
}

// Ants biting a player's wall: Hardened Walls takes 40% off, Napalm Moat sets the biter alight.
int Wall_Damage(int cell, int damage, TechnoClass const * source)
{
	if (!Active() || !Is_Ant(source)) return damage;
	PlayerState * p = Player_For(HouseClass::As_Pointer(Map[(CELL)cell].Owner));
	if (p == NULL) return damage;
	if (p->Stacks[CARD_WALLS] > 0) damage = damage * 6 / 10;
	if (p->Stacks[CARD_NAPALM] > 0 && Run.BurnCount < ARRAY_SIZE(Run.Burns) && Random_Pick(0, 2) == 0) Run.Burns[Run.BurnCount++] = source->Center_Coord();
	return damage;
}

// Veteran Corps: what comes out of a factory is a veteran.
void On_Exit(TechnoClass * object)
{
	if (!Active() || object == NULL) return;
	RTTIType r = object->What_Am_I();
	if (r != RTTI_UNIT && r != RTTI_INFANTRY && r != RTTI_AIRCRAFT) return;
	if (r == RTTI_UNIT && *(UnitClass *)object == UNIT_HARVESTER) return;		// in and out of the refinery all game
	PlayerState * p = Player_For(object->House);
	if (p == NULL || p->Stacks[CARD_VETERANS] == 0 || p->Hero == object->As_Target()) return;
	object->FirepowerBias = fixed(125, 100);
	object->ArmorBias = fixed(85, 100);
}

static int Defence_Damage(TechnoClass const * source, int damage)
{
	if (source == NULL || damage <= 0 || source->What_Am_I() != RTTI_BUILDING) return damage;
	return Defence_Level(source) >= 3 ? damage * 3 / 2 : damage;
}

// The one defence of this player's that they have selected, if that is all they have selected.
static BuildingClass * Selected_Defence(PlayerState const & p)
{
	HouseClass * h = House_Of(p);
	if (h == NULL) return NULL;
	BuildingClass * found = NULL;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b == NULL || b->IsInLimbo || (HouseClass *)b->House != h || !b->Is_Selected_By_Player(h)) continue;
		if (found != NULL) return NULL;
		found = b;
	}
	return found != NULL && Is_Defence(found) ? found : NULL;
}

static bool Buy_Level(PlayerState & p, BuildingClass * b)
{
	HouseClass * h = House_Of(p);
	if (h == NULL || b == NULL || (HouseClass *)b->House != h || !Is_Defence(b)) return false;
	int level = Defence_Level(b);
	if (level >= DEFENCE_TOP) return false;
	int cost = Level_Cost(b, level + 1);
	if (h->Available_Money() < cost) return false;
	Defence * d = Find_Defence(b, true);
	if (d == NULL) { Tell(p, "Too many upgraded defences to track another.", 5); return false; }
	h->Spend_Money(cost);
	d->Level = (char)(level + 1);
	char text[96];
	sprintf(text, "%s raised to level %d: %s.", Defence_Name(b), d->Level, LevelEffect[d->Level]);
	Tell(p, text, 5);
	Sound(p, VOC_CASHTURN);
	return true;
}

int Scale_Damage(TechnoClass * victim, int damage, int warhead, TechnoClass const * source)
{
	if (Is_Harvester(victim) && (Is_Ant(source) || warhead == WARHEAD_ANT || BlastFromAnts)) return 0;
#ifdef ANTPOC_TEST
	if (TestGod && victim->House->IsHuman) return 0;
#endif
	if (Run.ObjectiveWaiting) {
		TARGET target = victim->As_Target();
		for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) if (Run.ObjectiveTargets[i] == target) return 0;
	}
	// Outposts, the relay and the ruined base cannot be hurt until somebody owns them.
	if (victim->What_Am_I() == RTTI_BUILDING && victim->House->Class->House == HOUSE_NEUTRAL) return 0;
	if (BlastFromAcid && victim->House->Class->House == ANT_HOUSE) return 0;
	if (source != NULL && ((Is_Ant(victim) && ((UnitClass *)victim)->AntRole == ROLE_QUEEN) || (victim->What_Am_I() == RTTI_BUILDING && victim->House->Class->House == ANT_HOUSE))) {
		PlayerState * sp = Player_For(source->House);
		if (sp != NULL && sp->Stacks[CARD_BANE] > 0) damage = damage * (2 + sp->Stacks[CARD_BANE]) / 2;		// Queen's Bane
	}
	if (!Is_Ant(victim) || damage > 1000) {
		int d = damage * victim->ArmorBias * victim->House->ArmorBias;
		PlayerState * p = Player_For(victim->House);
		if (p != NULL && p->Stacks[CARD_LASTSTAND] > 0 && p->Hero == victim->As_Target() && d >= victim->Strength && Frame >= p->LastStandReady) {
			p->LastStandReady = Frame + 120 * Second;
			victim->Strength = victim->Techno_Type_Class()->MaxStrength;
			Tell(*p, "Last Stand! Your Commander fights on.", 5);
			Sound(*p, VOC_IRON1);
			return 0;
		}
		return d;
	}
	damage = Defence_Damage(source, damage);
	if (warhead == WARHEAD_TESLA && ((UnitClass *)victim)->AntRole == ROLE_SAPPER) damage = max(1, damage / 2);		// Sappers are insulated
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
	percent = percent * XPPercent[Run.Difficulty] / 100;
	Run.XP += amount * percent / 100;
	while (Run.XP >= XP_Needed()) {
		Run.XP -= XP_Needed();
		Run.Level++;
		Queue_Draft(false);
	}
}

static int const RoleXP[ROLE_COUNT] = {0, 10, 14, 8, 16, 300};

static void Nest_Destroyed(int index);

// Chitin Salvage: ants that die near a base sometimes leave ore.
static void Salvage(CELL cell)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState const & p = Run.Players[i];
		if (!Alive(p) || p.Stacks[CARD_SALVAGE] == 0) continue;
		CELL home = Home_Cell(p.House);
		if (home == 0 || Cells_Apart(home, cell) > 12 || Random_Pick(0, 2) != 0) continue;
		if (Map[cell].Overlay != OVERLAY_NONE || !Map[cell].Can_Tiberium_Germinate()) return;
		new OverlayClass(OVERLAY_GOLD1, cell);
		Map[cell].OverlayData = 3;
		return;
	}
}

void On_Kill(TechnoClass * victim, TechnoClass * source)
{
	if (!Active()) return;
	TARGET target = victim->As_Target();

	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (p.Hero == target) {
			p.Hero = TARGET_NONE;
			p.RespawnFrame = Frame + (60 - 15 * p.Stacks[CARD_HERO_RESPAWN]) * Second;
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

	for (int i = 0; i < MAX_NESTS; i++) if (Run.Nests[i].Level > 0 && Run.Nests[i].Target == target) Nest_Destroyed(i);

	if (Is_Ant(victim)) {
		int role = ((UnitClass *)victim)->AntRole;
		Salvage(Coord_Cell(victim->Center_Coord()));
		Run.Kills++;
		PlayerState * killer = source != NULL ? Player_For(source->House) : NULL;
		if (killer != NULL) {
			if (killer->Hero == source->As_Target()) Run.HeroKills++;
			if (killer->Stacks[CARD_BOUNTY] > 0) House_Of(*killer)->Refund_Money(15);
			if (killer->Stacks[CARD_BURN] > 0 && Run.BurnCount < ARRAY_SIZE(Run.Burns)) Run.Burns[Run.BurnCount++] = victim->Center_Coord();
		}
		Add_XP(RoleXP[role]);
		if (role == ROLE_QUEEN) {
			Run.QueensAlive = max(0, Run.QueensAlive - 1);
			Run.QueenKills++;
			Queue_Draft(true);
			Tell_All("The Queen is dead! Rare upgrade earned.", 8);
		}
		if ((Run.Curses & CURSE_ACID) && Run.BlastCount < ARRAY_SIZE(Run.Blasts)) {
			Run.Blasts[Run.BlastCount++] = victim->Center_Coord();
		}
	}
}

// Ants near a point, closest scan order, hurt directly. Used by effects that must never touch the player's own side.
static int Hurt_Ants(COORDINATE at, int cells, int damage, WarheadType warhead, TechnoClass * source, int most)
{
	int hit = 0;
	for (int i = Units.Count() - 1; i >= 0 && hit < most; i--) {
		UnitClass * u = Units.Ptr(i);
		if (!Is_Ant(u) || u->IsInLimbo || u->Strength <= 0 || Distance(u->Center_Coord(), at) > cells * CELL_LEPTON_W) continue;
		int d = damage;
		hit++;
		u->Take_Damage(d, 0, warhead, source);
	}
	return hit;
}

void On_Fire(TechnoClass * shooter, unsigned long target_coord, int warhead)
{
	if (!Active()) return;
	PlayerState * p = Player_For(shooter->House);
	if (p == NULL) return;
	if (p->Stacks[CARD_HERO_ROCKETS] > 0 && p->Hero == shooter->As_Target()) {
		new AnimClass(ANIM_VEH_HIT1, target_coord);
		Explosion_Damage(target_coord, 25 * p->Stacks[CARD_HERO_ROCKETS], shooter, WARHEAD_HE);
	}
	if (p->Stacks[CARD_CHAIN] > 0 && warhead == WARHEAD_TESLA) {
		Hurt_Ants(target_coord, 3, 60, WARHEAD_TESLA, shooter, 2);
	}
}

int XP_Pips(TechnoClass const * object)
{
	PlayerState * p = Player_For(object->House);
	if (p == NULL) return -1;
	bool yard = object->What_Am_I() == RTTI_BUILDING && *(BuildingClass const *)object == STRUCT_CONST;
	if (!yard && (p->Hero == TARGET_NONE || object->As_Target() != p->Hero)) return -1;
	return min(Run.XP * 10 / XP_Needed(), 10);
}

char const * Commander_Name(TechnoClass const * object)
{
	static char names[MAX_HUMANS][40];		// the client is handed the pointer, so it has to outlive the call
	PlayerState * p = Player_For(object->House);
	if (p == NULL || p->Hero == TARGET_NONE || object->As_Target() != p->Hero) return NULL;
	char * name = names[p - Run.Players];
	static char const * const who[COMMANDER_COUNT] = {"Tanya", "Volkov", "Combat Mechanic"};
	sprintf(name, "%s - Level %d", who[p->Commander], Run.Level + 1);
	return name;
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
	int hp = 1000 + 110 * w + 2 * w * w;				// effective HP in thousandths of base
	int ease = min(100, 28 + 12 * w);				// wave 1 at 40% strength, full from wave 6
	hp = hp * ease / 100;
	if (u->AntRole == ROLE_QUEEN) hp = hp * min(25, 8 + w / 2);
	if (u->AntRole == ROLE_SAPPER) hp = hp * 3 / 2;
	if (Run.Theme == THEME_SHELLS && u->AntRole == ROLE_WARRIOR) hp = hp * 8 / 5;
	hp = hp * EnemyPercent[Run.Difficulty] / 100;
	if (Run.Curses & CURSE_FRENZY) hp = hp * 3 / 4;
	// fixed is 16.16 built from ints, so keep both parts inside 16 bits.
	int den = max(1, min(hp / 10, 60000));
	u->ArmorBias = Ratio(100, max(den, 1));
	u->FirepowerBias = Ratio(max(1, min(100 + 7 * w, 1500) * ease / 100 * EnemyPercent[Run.Difficulty] / 100), 100);
	int speed = min(80 + 3 * w, 160);
	if (Run.Curses & CURSE_FRENZY) speed = speed * 3 / 2;
	if (u->AntRole == ROLE_QUEEN) speed = speed / 2;
	u->SpeedBias = Ratio(speed, 100);
}

static UnitClass * Spawn_Ant(int role, CELL cell, int nest = 0)
{
	int wave = Wave_Ants();
	if (nest == 0 ? wave >= MAX_LIVE_ANTS : Live_Ants() - wave >= MAX_NEST_ANTS) return NULL;
	UnitType type = UNIT_ANT1;
	if (role == ROLE_FIRE) type = UNIT_ANT2;
	if (role == ROLE_SCOUT) type = UNIT_ANT3;
	UnitClass * u = Spawn_Unit(type, ANT_HOUSE, cell);
	if (u == NULL) return NULL;
	u->AntRole = (unsigned char)role;
	u->AntNest = (unsigned char)nest;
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

static bool Is_Mine(BuildingClass const * b) { return b->Class->Type == STRUCT_AVMINE || b->Class->Type == STRUCT_APMINE; }

static TechnoClass * Nearest_Human_Asset(CELL from, bool defenses_only)
{
	TechnoClass * best = NULL;
	int bestdist = 0x7FFF;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b == NULL || b->IsInLimbo || b->Strength <= 0 || !b->House->IsHuman || b->Class->IsWall || Is_Mine(b)) continue;		// ants don't know where the mines are
		if (defenses_only && b->Class->PrimaryWeapon == NULL) continue;
		int d = Cells_Apart(from, Coord_Cell(b->Center_Coord()));
		if (d < bestdist) { bestdist = d; best = b; }
	}
	for (int i = 0; best == NULL && !defenses_only && i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (u != NULL && !u->IsInLimbo && u->House->IsHuman && !Is_Harvester(u)) best = u;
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

// Aircraft a fire ant may shoot: built ones in flight. Support planes come and go and are left alone.
static bool Air_Prey(AircraftClass const * a)
{
	return a->IsActive && !a->IsInLimbo && a->House->IsHuman && a->Height > 0 && *a != AIRCRAFT_BADGER && *a != AIRCRAFT_U2;
}

bool Ant_Can_Hunt_Air(TechnoClass const * ant, TechnoClass const * aircraft)
{
	if (!Active() || !Is_Ant(ant)) return true;
	if (aircraft->Height == 0) return true;			// parked: as good as a vehicle
	return ((UnitClass const *)ant)->AntRole == ROLE_FIRE && Air_Prey((AircraftClass const *)aircraft) && ant->Distance(aircraft) <= ANT_AIR_RANGE * CELL_LEPTON_W;
}

bool Air_Shot_Misses(void) { return Random_Pick(1, 100) <= ANT_AIR_MISS; }

// Fire ants turn on aircraft in reach, whatever they were doing, and let go of those that leave.
static void Order_Anti_Air(void)
{
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (!Is_Ant(u) || u->IsInLimbo || u->AntRole != ROLE_FIRE || (Frame + i) % 10 != 0) continue;
		AircraftClass * held = As_Aircraft(u->TarCom);
		if (held != NULL && held->Height > 0) {
			if (Air_Prey(held) && u->Distance(held) <= (ANT_AIR_RANGE + 2) * CELL_LEPTON_W) continue;
			u->Assign_Target(TARGET_NONE);
			u->Assign_Destination(TARGET_NONE);
			u->Assign_Mission(u->AntNest >= 1 && u->AntNest <= MAX_NESTS ? MISSION_GUARD_AREA : MISSION_HUNT);
		}
		AircraftClass * best = NULL;
		int bestdist = ANT_AIR_RANGE * CELL_LEPTON_W + 1;
		for (int k = 0; k < Aircraft.Count(); k++) {
			AircraftClass * a = Aircraft.Ptr(k);
			if (!Air_Prey(a) || u->Distance(a) >= bestdist) continue;
			best = a;
			bestdist = u->Distance(a);
		}
		if (best == NULL) continue;
		u->Assign_Destination(TARGET_NONE);
		u->Assign_Target(best->As_Target());
		u->Assign_Mission(MISSION_ATTACK);
	}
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

static TechnoClass * Intruder_Near(CELL cell, int range);

// Something of a player's worth stopping for, on this side of the cliffs.
static bool Prey_Near(CELL here, int range)
{
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b == NULL || b->IsInLimbo || b->Strength <= 0 || !b->House->IsHuman || b->Class->IsWall || Is_Mine(b)) continue;
		CELL at = Coord_Cell(b->Center_Coord());
		if (Cells_Apart(here, at) <= range && Same_Side(here, at)) return true;
	}
	TechnoClass * t = Intruder_Near(here, range);
	return t != NULL && Same_Side(here, Coord_Cell(t->Coord));
}

static bool Base_Behind_Gate(void)
{
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b != NULL && !b->IsInLimbo && b->Strength > 0 && b->House->IsHuman && !b->Class->IsWall && !Is_Mine(b) && BehindGate[Coord_Cell(b->Center_Coord())]) return true;
	}
	return false;
}

/*
** Fortress map: takes an ant that is still outside one leg nearer the gate, and through it. False when the ant is
** free to hunt: it is inside, has found something closer, or nothing is left behind the cliffs.
*/
static bool March_To_Gate(UnitClass * u)
{
	if (!Fortress()) return false;
	Learn_Gate();
	CELL here = Coord_Cell(u->Coord);
	if (BehindGate[here] || GateDist[here] < 0 || !Base_Behind_Gate()) return false;
	if (As_Aircraft(u->TarCom) != NULL || Prey_Near(here, 7)) return false;
	int dist = GateDist[here];
	if (dist <= 4) {
		// A gate walled shut is bitten open. While it is open most ants walk through and a few still go for the walls.
		CELL wall = Nearest_Wall(here, 3);
		if (Target_Legal(u->TarCom) && u->Mission == MISSION_ATTACK && wall != 0) return true;
		if (wall != 0 && (u->AntRole == ROLE_SAPPER || Random_Pick(0, 3) == 0)) {
			u->Assign_Target(::As_Target(wall));
			u->Assign_Mission(MISSION_ATTACK);
			return true;
		}
	}
	CELL goal = here;
	if (dist <= 8) {
		goal = Map.Nearby_Location(Gate_Cell(Random_Pick(-1, 2), -5), SPEED_TRACK);
	} else {
		for (int leg = 0; leg < 10; leg++) {
			CELL next = goal;
			for (int dir = FACING_N; dir < FACING_COUNT; dir++) {
				CELL q = Adjacent_Cell(goal, (FacingType)dir);
				if (GateDist[q] >= 0 && GateDist[q] < GateDist[next]) next = q;
			}
			goal = next;
		}
		CELL free = Map.Nearby_Location(goal, SPEED_TRACK);
		if (free != 0 && GateDist[free] >= 0 && GateDist[free] < dist) goal = free;
	}
	if (goal == 0) return false;
	u->Assign_Target(TARGET_NONE);
	u->Assign_Mission(MISSION_MOVE);
	u->Assign_Destination(::As_Target(goal));
	return true;
}

static bool Near_Outpost(CELL cell)
{
	for (int i = 0; i < MAX_OUTPOSTS; i++) if (Run.Outposts[i].Target != TARGET_NONE && Cells_Apart(cell, Run.Outposts[i].Cell) <= 4) return true;
	return false;
}

static void Order_Ants(void)
{
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (!Is_Ant(u) || u->IsInLimbo || (Frame + i) % 45 != 0) continue;
		if (Run.DecoyEnd > (long)Frame && u->AntRole != ROLE_QUEEN && Cells_Apart(Coord_Cell(u->Coord), Run.DecoyCell) <= 12 && Same_Side(Coord_Cell(u->Coord), Run.DecoyCell)) {
			if (u->NavCom != ::As_Target(Run.DecoyCell)) {			// Pheromone Decoy
				u->Assign_Target(TARGET_NONE);
				u->Assign_Mission(MISSION_MOVE);
				u->Assign_Destination(::As_Target(Run.DecoyCell));
			}
			continue;
		}
		if (u->AntNest >= 1 && u->AntNest <= MAX_NESTS) {
			NestState const & nest = Run.Nests[u->AntNest - 1];
			if (nest.Level == 0) { u->AntNest = NEST_RAIDER; u->Assign_Mission(MISSION_HUNT); continue; }		// nothing left to guard
			int far_off = Cells_Apart(Coord_Cell(u->Coord), nest.Cell);
			if (far_off > NEST_LEASH * 2 || (far_off > NEST_LEASH && !Target_Legal(u->TarCom))) {
				u->Assign_Target(TARGET_NONE);
				u->Assign_Mission(MISSION_MOVE);
				u->Assign_Destination(::As_Target(Map.Nearby_Location(nest.Cell, SPEED_TRACK)));
			} else if (!Target_Legal(u->TarCom) && !Target_Legal(u->NavCom) && u->Mission != MISSION_GUARD_AREA) {
				u->Assign_Mission(MISSION_GUARD_AREA);
			}
			continue;
		}
		if (u->AntNest == NEST_RAIDER && u->Mission == MISSION_MOVE && Target_Legal(u->NavCom) && (!Fortress() || Near_Outpost(::As_Cell(u->NavCom)))) continue;		// on its way to an outpost
		if (March_To_Gate(u)) continue;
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
// Interest: a cut of the bank at the end of each wave.
static void Pay_Interest(void)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (!Alive(p) || p.Stacks[CARD_INTEREST] == 0) continue;
		HouseClass * h = House_Of(p);
		int gain = min(1500L, h->Available_Money() * 5 / 100);
		if (gain <= 0) continue;
		h->Refund_Money(gain);
		char text[64];
		sprintf(text, "Interest: +$%d.", gain);
		Tell(p, text, 5);
	}
}

// Last Line: a Construction Yard in trouble sets every defence firing twice as fast.
static void Tick_Last_Line(void)
{
	if (Frame % Second != 0) return;
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (!Alive(p) || p.Stacks[CARD_LASTLINE] == 0 || (long)Frame < p.LastLineReady) continue;
		for (int k = 0; k < Buildings.Count(); k++) {
			BuildingClass * b = Buildings.Ptr(k);
			if (b == NULL || b->IsInLimbo || b->Strength <= 0 || b->House->Class->House != p.House || b->Class->Type != STRUCT_CONST) continue;
			if (b->Strength * 4 >= b->Class->MaxStrength) continue;
			p.LastLineUntil = Frame + 20 * Second;
			p.LastLineReady = Frame + 90 * Second;
			Tell(p, "Last Line! Your defences fire twice as fast for 20 seconds.", 6);
			Sound(p, VOC_IRON1);
			break;
		}
	}
}

static int Pending_Total(void)
{
	int n = 0;
	for (int i = 0; i < ROLE_COUNT; i++) n += Run.Pending[i];
	return n;
}

static void Status_Line(PlayerState const & p, float seconds);
static void Nests_At_Wave(void);
static bool Hud_Driving(void);

// Decides the coming wave during the break, so players can prepare for it.
static void Plan_Next_Wave(void)
{
	int w = Run.Wave + 1;
	Run.NextSpawnCell = Pick_Spawn();
	Run.NextTheme = THEME_PLAIN;
	if (w % 5 == 0) {
		Run.NextTheme = THEME_QUEEN;
	} else if (w >= 3 && Fate(FATE_THEME + w, 0, 99) < 60) {
		int pick = Fate(FATE_THEME + w + 500, THEME_SCOUTS, THEME_SHELLS);
		if (pick == THEME_SAPPERS && (w < 6 || w < Run.NoSapperUntil)) pick = THEME_SCOUTS;
		if (pick == THEME_FIRE && w < 4) pick = THEME_SCOUTS;
		Run.NextTheme = pick;
	}
	if (Run.NextTheme != THEME_PLAIN && !Hud_Driving()) {
		char text[64];
		sprintf(text, "Next wave: %s", ThemeName[Run.NextTheme]);
		Tell_All(text, 10);
	}
}

static void Begin_Wave(void)
{
	Run.Wave++;
	int w = Run.Wave;
	Run.Theme = Run.NextTheme;
	Run.NextTheme = THEME_PLAIN;
	int budget = 6 + 3 * w + w * w / 20;
	if (Run.Mode == MODE_COOP) budget = budget * 3 / 2;
	budget = budget * CountPercent[Run.Difficulty] / 100;

	int fire = w >= 3 ? min(40, 3 * w) : 0;			// percentages of the wave
	int scout = w >= 2 ? 25 : 60;
	int sapper = (w >= 6 && w >= Run.NoSapperUntil) ? min(30, 2 * w) : 0;
	switch (Run.Theme) {
		case THEME_SCOUTS:	fire = 0; scout = 100; sapper = 0; budget = budget * 7 / 5; break;
		case THEME_FIRE:	fire = 70; scout = 0; sapper = 0; break;
		case THEME_SAPPERS:	fire = 10; scout = 0; sapper = 60; break;
		case THEME_SHELLS:	fire = 0; scout = 0; sapper = 0; budget = budget * 7 / 10; break;
	}
	budget = min(max(budget, 1), max(0, MAX_BACKLOG - Pending_Total()));
	for (int i = 0; i < budget; i++) {
		int roll = Fate(FATE_MIX + w * 200 + i, 0, 99);
		int role = ROLE_WARRIOR;
		if (roll < sapper) role = ROLE_SAPPER;
		else if (roll < sapper + fire) role = ROLE_FIRE;
		else if (roll < sapper + fire + scout) role = ROLE_SCOUT;
		Run.Pending[role]++;
	}
	if (w % 5 == 0) {
		Run.Pending[ROLE_QUEEN]++;
		Run.QueenKind = (w / 5 - 1) % QUEEN_COUNT;
	}
	int before = Profile_Best_Wave();
	Profile_Reached_Wave(w);
	for (int i = 0; i < ARRAY_SIZE(Unlocks); i++) {
		if (Run.DailySeed == 0 && before < Unlocks[i].Wave && w == Unlocks[i].Wave) {
			char text[80];
			sprintf(text, "Unlocked for good: %s", Cards[Unlocks[i].Card].Name);
			Tell_All(text, 10);
			Sound_All(VOC_MONEY_UP);
		}
	}
	Nests_At_Wave();

	if (Run.Curses != 0 && w >= Run.CurseEnd) {
		Run.Curses = 0;
		Tell_All("The curse has lifted.", 5);
	}
	if (w % 8 == 0) {
		Run.VoteEnd = Frame + 45 * Second;
		Run.VoteKind = OFFER_CURSE;
		for (int i = 0; i < Run.PlayerCount; i++) {
			PlayerState & p = Run.Players[i];
			if (!Alive(p)) continue;
			// A draft already on offer goes back in the queue; the vote takes its place.
			if (p.OfferCount > 0 && !p.OfferIsVote) p.Queued++;
			p.OfferCount = 4;
			p.OfferIsVote = true;
			p.OfferKind = OFFER_CURSE;
			p.OfferRare = false;
			p.OfferSerial++;
			p.Vote = -1;
			for (int k = 0; k < 4; k++) p.Offer[k] = CARD_CURSE_ACID + k;
		}
		Tell_All("Curse vote: Acid +30% XP, Night +40%, Frenzy +25%, or none.", 12);
	}

	if (w % 5 == 0) {
		char text[64];
		sprintf(text, "A %s approaches!", QueenName[Run.QueenKind]);
		Tell_All(text, 8);
		Sound_All(VOC_TESLA_POWER_UP);
	}
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (!Alive(Run.Players[i])) continue;
		Status_Line(Run.Players[i], 8);
		Speak(VOX_PREPARE, House_Of(Run.Players[i]));
	}
	Run.Phase = WAVE_SPAWNING;
	Run.NextSpawn = Frame;
	Run.PhaseEnd = Frame + FIGHT_SECONDS * Second;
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
				Run.NextSpawn = Frame + max((long)(2 * Second), (long)(6 * Second - Run.Wave * Second / 4));
				CELL at = Run.NextSpawnCell != 0 ? Run.NextSpawnCell : Pick_Spawn();
				Run.NextSpawnCell = 0;
				if (at == 0) { memset(Run.Pending, 0, sizeof(Run.Pending)); break; }
				int group = min(2 + Run.Wave / 4, 8);
				for (int i = 0; i < group; i++) {
					// Queens first, then the biggest remaining share.
					int role = ROLE_QUEEN;
					if (Run.Pending[ROLE_QUEEN] == 0) {
						role = ROLE_WARRIOR;
						for (int r = ROLE_WARRIOR; r < ROLE_QUEEN; r++) if (Run.Pending[r] > Run.Pending[role]) role = r;
					}
					if (Run.Theme == THEME_SIDES && i > 0) at = Pick_Spawn();		// every ant from its own side
					if (Run.Pending[role] == 0 || Spawn_Ant(role, at) == NULL) break;
					Run.Pending[role]--;
				}
			}
			// A full map must not freeze the run: past the limit what is left rolls into the next wave.
			if (Frame >= Run.PhaseEnd) Run.Phase = WAVE_FIGHTING;
			break;

		case WAVE_FIGHTING:
			if (Frame >= Run.PhaseEnd || (Pending_Total() == 0 && Wave_Ants() <= Run.Wave / 4)) {
				Run.Phase = WAVE_LULL;
				Run.PhaseEnd = Frame + LULL_SECONDS * Second;
				Pay_Interest();
				Plan_Next_Wave();
			}
			break;
	}
}

static void Tick_Breach(void)
{
	if (Run.BreachFrame == 0) {
		if (Run.Wave < 6 || Frame < Run.NextBreach) return;
		CELL at = 0;
		int which = Random_Pick(0, Run.PlayerCount - 1);
		for (int i = 0; i < Run.PlayerCount && at == 0; i++) {
			PlayerState & p = Run.Players[(which + i) % Run.PlayerCount];
			CELL home = Alive(p) ? Home_Cell(p.House) : 0;
			if (home == 0) continue;
			// A hand-placed breach site near the base if there is one, else just outside the yard.
			CELL site = Random_Waypoint(WP_BREACH, WP_BREACH_COUNT);
			if (site == 0 || (Cells_Apart(site, home) > 25 && !Fortress())) {		// on the Fortress map they lie outside the gate
				int x = Bound((int)Cell_X(home) + Random_Pick(-10, 10), 2, MAP_CELL_W - 3);
				int y = Bound((int)Cell_Y(home) + Random_Pick(-10, 10), 2, MAP_CELL_H - 3);
				site = XY_Cell(x, y);
			}
			at = Map.Nearby_Location(site, SPEED_TRACK);
		}
		Run.NextBreach = Frame + Random_Pick(180, 300) * Second;
		if (at == 0) return;
		Run.BreachCell = at;
		int warn = Any_Card(CARD_COLLAPSE) ? 25 : 15;
		Run.BreachFrame = Frame + warn * Second;
		char text[64];
		sprintf(text, "Seismic activity! Ants tunnelling in %d seconds.", warn);
		Tell_All(text, 12, VOX_BASE_UNDER_ATTACK);
		Sound_All(VOC_KABOOM22);
		Ping_All(at);
	} else if (Frame >= Run.BreachFrame) {
		Run.BreachFrame = 0;
		BlastFromAnts = true;
		Blast(Cell_Coord(Run.BreachCell), 60, WARHEAD_HE);
		BlastFromAnts = false;
		Ping_All(Run.BreachCell);
		int n = min(2 + Run.Wave / 2, 10);
		if (Any_Card(CARD_COLLAPSE)) n = max(1, n / 2);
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
	int base = p.Commander == COMMANDER_MECHANIC ? 35 : 100;		// the mechanic is frail, so the role carries its own armor
	hero->ArmorBias = Ratio(max(base * (100 - 25 * plate) / 100, 10), 100);
	hero->FirepowerBias = Ratio(100 + 25 * p.Stacks[CARD_HERO_POWER], 100);
	((FootClass *)hero)->SpeedBias = Ratio(100 + 20 * p.Stacks[CARD_HERO_SPRINT], 100);
}

static InfantryType const CommanderInfantry[COMMANDER_COUNT] = {INFANTRY_TANYA, INFANTRY_GENERAL, INFANTRY_MECHANIC};
static char const * const CommanderNames[COMMANDER_COUNT] = {"Tanya", "Volkov", "Mechanic"};
static char const * const PowerNames[COMMANDER_COUNT] = {"Demolition", "Overcharge", "Field Overhaul"};
static int const PowerSeconds[COMMANDER_COUNT] = {60, 75, 60};

static void Spawn_Hero(PlayerState & p, CELL at)
{
	HouseClass * h = House_Of(p);
	if (h == NULL || at == 0) return;
	InfantryClass * n = Spawn_Infantry(CommanderInfantry[p.Commander], p.House, at);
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
			p.RespawnFrame = Frame + 60 * Second;
		}
		if (hero == NULL || hero->IsInLimbo || Frame % Second != 0) continue;

		int most = hero->Techno_Type_Class()->MaxStrength;
		if (p.Stacks[CARD_HERO_REGEN] > 0) hero->Strength = min(most, hero->Strength + 3 * p.Stacks[CARD_HERO_REGEN]);
		int aura = p.Stacks[CARD_HERO_AURA] + (p.Commander == COMMANDER_MECHANIC ? 1 : 0);
		if (aura > 0) {
			for (int k = 0; k < Units.Count(); k++) {
				UnitClass * u = Units.Ptr(k);
				if (u == NULL || u->IsInLimbo || !u->House->IsHuman || !u->House->Is_Ally(hero)) continue;
				if (Cells_Apart(Coord_Cell(u->Coord), Coord_Cell(hero->Coord)) > 5) continue;
				if (u->Strength < u->Class->MaxStrength) u->Strength = min((int)u->Class->MaxStrength, u->Strength + 4 * aura);
			}
		}
	}
}

static bool Power_Is_Ready(PlayerState const & p)
{
	TechnoClass * hero = p.Hero != TARGET_NONE ? As_Techno(p.Hero) : NULL;
	return Alive(p) && hero != NULL && !hero->IsInLimbo && Frame >= p.PowerReady;
}

static bool Use_Power(PlayerState & p)
{
	if (!Power_Is_Ready(p)) return false;
	TechnoClass * hero = As_Techno(p.Hero);
	COORDINATE at = hero->Center_Coord();
	p.PowerReady = Frame + PowerSeconds[p.Commander] * Second * (4 - p.Stacks[CARD_COOLDOWN]) / 4;
	switch (p.Commander) {
		case COMMANDER_TANYA:
			new AnimClass(ANIM_ART_EXP1, at);
			Sound_Effect(VOC_KABOOM15, at);
			Hurt_Ants(at, 5, 200 + 20 * Run.Wave, WARHEAD_HE, hero, 30);
			break;
		case COMMANDER_VOLKOV:
			Sound_Effect(VOC_IRON1, at);
			hero->IronCurtainCountDown = 8 * Second;
			for (int i = 0; i < Units.Count(); i++) {
				UnitClass * u = Units.Ptr(i);
				if (u != NULL && !u->IsInLimbo && u->House->IsHuman && u->House->Is_Ally(hero) && Distance(u->Center_Coord(), at) <= 6 * CELL_LEPTON_W) {
					u->IronCurtainCountDown = 8 * Second;
					u->Mark(MARK_CHANGE);
				}
			}
			break;
		case COMMANDER_MECHANIC:
			Sound_Effect(VOC_CASHTURN, at);
			for (int i = 0; i < Logic.Count(); i++) {
				ObjectClass * o = Logic[i];
				if (o == NULL || !o->Is_Techno() || o->IsInLimbo || o->Strength <= 0) continue;
				TechnoClass * t = (TechnoClass *)o;
				if (!t->House->IsHuman || !t->House->Is_Ally(hero) || Distance(t->Center_Coord(), at) > 8 * CELL_LEPTON_W) continue;
				int most = t->Techno_Type_Class()->MaxStrength;
				t->Strength = min(most, t->Strength + most / 2);
			}
			break;
	}
	return true;
}

static void Set_Commander(PlayerState & p, int commander)
{
	if (p.Commander == commander) return;
	p.Commander = commander;
	TechnoClass * hero = p.Hero != TARGET_NONE ? As_Techno(p.Hero) : NULL;
	if (hero == NULL || hero->IsInLimbo) return;		// the next one to arrive is the new Commander
	CELL at = Coord_Cell(hero->Coord);
	p.Hero = TARGET_NONE;
	hero->Limbo();
	delete hero;
	Spawn_Hero(p, at);
}

static void Tick_Economy(void)
{
	if (Frame % Second != 0) return;
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (!Alive(p)) continue;
		int income = p.IncomePerSecond + Run.Wave / 4 + p.Stacks[CARD_PROFITS] * (Run.Wave / 3);
		for (int k = 0; k < MAX_OUTPOSTS; k++) if (Run.Outposts[k].Kind == OUTPOST_SUPPLY && Run.Outposts[k].Target != TARGET_NONE && Run.Outposts[k].Owner == i) income += 4;
		House_Of(p)->Refund_Money(income);
		for (int k = 0; k < Units.Count() && p.Stacks[CARD_WARMACHINE] > 0; k++) {
			UnitClass * u = Units.Ptr(k);
			if (u != NULL && !u->IsInLimbo && u->House->Class->House == p.House && u->Strength > 0) u->Strength = min((int)u->Class->MaxStrength, u->Strength + 3);
		}
		for (int k = 0; k < Buildings.Count() && p.Stacks[CARD_FORTRESS] > 0; k++) {
			BuildingClass * b = Buildings.Ptr(k);
			if (b != NULL && !b->IsInLimbo && b->House->Class->House == p.House && b->Strength > 0) b->Strength = min((int)b->Class->MaxStrength, b->Strength + max(1, b->Class->MaxStrength / 100));
		}
	}
	Run.Seconds++;
}

/*
** ---------------------------------------------------------------- cards
*/
/*
** Banked powers. The sidebar can show one of each special weapon, so the rest wait here and the next takes its place
** as soon as one is used.
*/
static void Bank_Super(PlayerState & p, SpecialWeaponType which)
{
	p.Bank[which]++;
}

static void Bank_Drop(PlayerState & p, int card)
{
	if (p.Bank[SPC_SONAR_PULSE] >= MAX_DROPS) {
		House_Of(p)->Refund_Money(1500);		// no room: paid out instead
		p.Stacks[card]--;						// never received, so a once-a-run card can come up again
		return;
	}
	p.Drops[p.Bank[SPC_SONAR_PULSE]++] = card;
}

static void Tick_Bank(void)
{
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		if (!Alive(p)) continue;
		HouseClass * h = House_Of(p);
		for (int s = SPC_FIRST; s < SPC_COUNT; s++) {
			SuperClass & weapon = h->SuperWeapon[s];
			if (p.Armed[s] && !weapon.Is_Present()) {		// fired
				p.Armed[s] = false;
				if (p.Bank[s] > 0 && s != SPC_SONAR_PULSE) p.Bank[s]--;		// drops count themselves when they land
			}
			if (p.Bank[s] == 0) continue;
			if (!weapon.Is_Present()) {
				weapon.Enable(true, true, false);
				weapon.Forced_Charge(true);
				Sidebar_Glyphx_Add(RTTI_SPECIAL, s, h);
				p.Armed[s] = true;
			} else if (!p.Armed[s] && !weapon.Is_One_Time() && !weapon.Is_Ready()) {
				weapon.Forced_Charge(true);				// the player has the real building: the bank recharges it at once
				if (s != SPC_SONAR_PULSE) p.Bank[s]--;
			}
		}
	}
}

bool Drop_Banked(HouseClass const * house)
{
	if (!Active()) return false;
	PlayerState * p = Player_For(house);
	return p != NULL && p->Bank[SPC_SONAR_PULSE] > 0;
}

// The card that lands next, so the sidebar shows its own name and picture.
char const * Drop_Asset(HouseClass const * house)
{
	if (!Drop_Banked(house)) return "";
	int card = Player_For(house)->Drops[0];
	return Cards[card >= 0 && card < CARD_COUNT ? card : CARD_DROP].Asset;
}

static void Veteran(TechnoClass * t)
{
	if (t == NULL) return;
	t->ArmorBias = Ratio(60, 100);
	t->FirepowerBias = Ratio(150, 100);
	t->Assign_Mission(MISSION_GUARD);
}

// The flare marks the Pheromone Decoy. Nothing else on the mod's map uses this one.
static void Remove_Flares(void)
{
	for (int i = Anims.Count() - 1; i >= 0; i--) {
		AnimClass * a = Anims.Ptr(i);
		if (a != NULL && *a == ANIM_LZ_SMOKE) delete a;
	}
}

static void Tick_Decoy(void)
{
	if (Run.DecoyEnd == 0 || (long)Frame < Run.DecoyEnd) return;
	Run.DecoyEnd = 0;
	Remove_Flares();
}

bool Use_Drop(HouseClass * house, int cell)
{
	PlayerState * p = Player_For(house);
	SuperClass & weapon = house->SuperWeapon[SPC_SONAR_PULSE];
	if (p == NULL || p->Bank[SPC_SONAR_PULSE] == 0 || !weapon.Is_Ready() || !Map.In_Radar(cell)) return false;
	weapon.Discharged(true);
	int card = p->Drops[0];
	for (int i = 0; i < MAX_DROPS - 1; i++) p->Drops[i] = p->Drops[i + 1];
	p->Bank[SPC_SONAR_PULSE]--;
	p->Armed[SPC_SONAR_PULSE] = false;
	house->IsRecalcNeeded = true;
	switch (card) {
		case CARD_ARMOR_DROP:	for (int i = 0; i < 2; i++) Veteran(Spawn_Unit(Is_Soviet(house) ? UNIT_MTANK : UNIT_MTANK2, p->House, cell)); break;
		case CARD_ROCKET_DROP:	for (int i = 0; i < 6; i++) Veteran(Spawn_Infantry(INFANTRY_E3, p->House, cell)); break;
		case CARD_ELITE:		for (int i = 0; i < 4; i++) Veteran(Spawn_Infantry(INFANTRY_SHOCK, p->House, cell)); break;
		case CARD_MAMMOTH:		Veteran(Spawn_Unit(UNIT_HTANK, p->House, cell)); break;
		case CARD_DEMO: {
			UnitClass * truck = Spawn_Unit(UNIT_DEMOTRUCK, p->House, cell);
			if (truck != NULL) truck->Assign_Mission(MISSION_GUARD);
			break;
		}
		case CARD_DECOY:
			Remove_Flares();
			if (Map[(CELL)cell].Cell_Building() != NULL) {		// a flare cannot burn on a building
				CELL beside = Map.Nearby_Location(cell, SPEED_TRACK);
				if (beside != 0) cell = beside;
			}
			Run.DecoyCell = cell;
			Run.DecoyEnd = Frame + 20 * Second;
			new AnimClass(ANIM_LZ_SMOKE, Cell_Coord(cell));		// burns until Tick_Decoy puts it out
			for (int i = 0; i < Run.PlayerCount; i++) if (Alive(Run.Players[i])) Antpoc_Ping(House_Of(Run.Players[i]), Cell_Coord(cell));
			Tell(*p, "Pheromone Decoy down: ants nearby are drawn to it for 20 seconds.", 5);
			break;
		case CARD_MINES:
			for (int k = 0; k < 12; k++) {
				static const signed char ring[12][2] = {{3,0},{3,1},{2,2},{1,3},{0,3},{-1,3},{-2,2},{-3,1},{-3,0},{-2,-2},{0,-3},{2,-2}};
				CELL c = XY_Cell(Cell_X(cell) + ring[k][0], Cell_Y(cell) + ring[k][1]);
				if (!BuildingTypeClass::As_Reference(STRUCT_AVMINE).Legal_Placement(c)) continue;
				BuildingClass * mine = new BuildingClass(STRUCT_AVMINE, p->House);
				if (mine == NULL) break;
				ScenarioInit++;				// laid ready, as a Minelayer does: mines have no build-up pictures
				bool laid = mine->Unlimbo(Cell_Coord(c));
				ScenarioInit--;
				if (laid) mine->Revealed(house); else delete mine;
			}
			Sound_Effect(VOC_MINELAY1, Cell_Coord(cell));
			break;
		case CARD_SATELLITE:
			for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++) {
				for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) Map.Map_Cell(XY_Cell(x, y), house);
			}
			for (int i = 0; i < MAX_NESTS; i++) if (Run.Nests[i].Level > 0) Antpoc_Ping(house, Cell_Coord(Run.Nests[i].Cell));
			Tell(*p, "Spy Satellite: the whole map is revealed.", 5);
			break;
	}
	Map.Sight_From(cell, 4, house);
	Speak(VOX_REINFORCEMENTS, house);
	return true;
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
		case CARD_ROCKET_DROP:
		case CARD_ELITE:
		case CARD_MAMMOTH:		Bank_Drop(p, card); break;
		case CARD_REPAIR:		Repair_All(p.House); break;
		case CARD_NUKE:			Bank_Super(p, SPC_NUCLEAR_BOMB); break;
		case CARD_IRON:			Bank_Super(p, SPC_IRON_CURTAIN); break;
		case CARD_CHRONO:		Bank_Super(p, SPC_CHRONOSPHERE); break;
		case CARD_AIRSTRIKE:	Bank_Super(p, SPC_PARA_BOMB); break;
		case CARD_PARATROOPS:	Bank_Super(p, SPC_PARA_INFANTRY); break;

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

		case CARD_DECOY:
		case CARD_MINES:
		case CARD_SATELLITE:
		case CARD_DEMO:			Bank_Drop(p, card); break;
		case CARD_DOUBLE: {
			p.BigDrafts = 3;
			static int const lasting[] = {CARD_FIREPOWER, CARD_ARMOR, CARD_SPEED, CARD_INCOME, CARD_CHEAP, CARD_BUILD, CARD_ROF, CARD_GENERATOR, CARD_HERO_SPRINT, CARD_HERO_PLATE, CARD_HERO_POWER};
			int held[ARRAY_SIZE(lasting)], n = 0;
			for (int i = 0; i < ARRAY_SIZE(lasting); i++) if (p.Stacks[lasting[i]] > 0) held[n++] = lasting[i];
			if (n == 0) break;
			int c = held[Random_Pick(0, n - 1)];
			p.Stacks[c]--;
			switch (c) {
				case CARD_FIREPOWER:	h->FirepowerBias = h->FirepowerBias * Ratio(100, 110); break;
				case CARD_ARMOR:		h->ArmorBias = h->ArmorBias * Ratio(100, 92); break;
				case CARD_SPEED:		h->GroundspeedBias = h->GroundspeedBias * Ratio(100, 110); break;
				case CARD_INCOME:		p.IncomePerSecond -= 4; break;
				case CARD_CHEAP:		h->CostBias = h->CostBias * Ratio(100, 92); break;
				case CARD_BUILD:		h->BuildSpeedBias = h->BuildSpeedBias * Ratio(100, 88); break;
				case CARD_ROF:			h->ROFBias = h->ROFBias * Ratio(100, 91); break;
				case CARD_HERO_SPRINT:
				case CARD_HERO_PLATE:
				case CARD_HERO_POWER:	Apply_Hero_Cards(p); break;
			}
			char text[80];
			sprintf(text, "Double or Nothing: lost one %s.", Cards[c].Name);
			Tell(p, text, 6);
			break;
		}

		default: break;			// the rest are read where they act
	}
}

static void Announce_Offer(PlayerState & p)
{
	Sound(p, VOC_BEEP_SELECT);
	if (Hud_Driving()) {
		Tell(p, "Choose an upgrade: click a card or press 1-3.", 8);
		return;
	}
	Tell(p, p.OfferRare ? "RARE upgrade! Pick one on the infantry tab:" : "Level up! Pick one on the infantry tab:", 15);
	for (int k = 0; k < p.OfferCount; k++) {
		char text[96];
		sprintf(text, "%d. %s: %s", k + 1, Cards[p.Offer[k]].Name, Cards[p.Offer[k]].Effect);
		Tell(p, text, 15);
	}
}

static bool Combo_Ready(PlayerState const & p, int card)
{
	for (int i = 0; i < ARRAY_SIZE(Combos); i++) {
		if (Combos[i].Card == card) return p.Stacks[Combos[i].NeedA] > 0 && p.Stacks[Combos[i].NeedB] > 0;
	}
	return true;
}

static int Card_Weight(PlayerState const & p, int c, bool rare)
{
	CardDef const & d = Cards[c];
	if (!(d.Modes & (Run.Mode == MODE_SOLO ? IN_SOLO : IN_COOP))) return 0;
	if (d.MaxStacks != 0 && p.Stacks[c] >= d.MaxStacks) return 0;
	if (p.Banished[c] || !Unlocked(c) || !Combo_Ready(p, c)) return 0;
	if (c == CARD_JOINT && p.BothTech) return 0;
	switch (d.Rare) {
		case COMMON:	return rare ? 0 : 10;
		case RARE:		return rare ? 4 : 3;
		case LEGENDARY:	return rare ? 2 : 1;
		case COMBO:		return rare ? 5 : 8;		// scarce until earned, then likely to turn up
	}
	return 0;
}

// Fills one slot with a card that is not already on offer. False when nothing is left to offer.
static bool Roll_Slot(PlayerState & p, int slot, unsigned long key)
{
	int weights[CARD_UPGRADES];
	int total = 0;
	for (int c = 0; c < CARD_UPGRADES; c++) {
		weights[c] = Card_Weight(p, c, p.OfferRare);
		for (int k = 0; k < p.OfferCount; k++) if (k != slot && p.Offer[k] == c) weights[c] = 0;
		if (slot < p.OfferCount && p.Offer[slot] == c) weights[c] = 0;
		total += weights[c];
	}
	if (total == 0) return false;
	int roll = Fate(FATE_DRAFT + key, 0, total - 1);
	int c = 0;
	while (roll >= weights[c]) roll -= weights[c++];
	p.Offer[slot] = c;
	p.OfferCount = max(p.OfferCount, slot + 1);
	return true;
}

static void Deal(PlayerState & p)
{
	p.OfferCount = 0;
	p.OfferSerial++;
	for (int slot = 0; slot < (p.Wide ? 4 : 3); slot++) {
		if (!Roll_Slot(p, slot, p.DraftNumber * 64 + p.Rerolls * 4 + slot)) break;
	}
	if (p.OfferCount > 0) Announce_Offer(p);
}

static void Roll_Draft(PlayerState & p, bool rare)
{
	p.OfferIsVote = false;
	p.OfferKind = OFFER_UPGRADE;
	p.OfferRare = rare;
	p.Rerolls = 0;
	p.DraftNumber++;
	p.Wide = p.BigDrafts > 0;
	if (p.Wide) p.BigDrafts--;
	Deal(p);
}

static int Reroll_Cost(PlayerState const & p) { return REROLL_COST * (p.Rerolls + 1); }

static bool Reroll(PlayerState & p)
{
	HouseClass * h = House_Of(p);
	if (p.OfferCount == 0 || p.OfferKind != OFFER_UPGRADE || p.Rerolls >= 10 || h->Available_Money() < Reroll_Cost(p)) return false;
	h->Spend_Money(Reroll_Cost(p));
	p.Rerolls++;
	Sound(p, VOC_MONEY_DOWN);
	Deal(p);
	return true;
}

static bool Banish(PlayerState & p, int slot)
{
	HouseClass * h = House_Of(p);
	if (slot < 0 || slot >= p.OfferCount || p.OfferKind != OFFER_UPGRADE || h->Available_Money() < BANISH_COST) return false;
	h->Spend_Money(BANISH_COST);
	p.Banished[p.Offer[slot]] = true;
	Sound(p, VOC_MONEY_DOWN);
	p.OfferSerial++;
	if (!Roll_Slot(p, slot, p.DraftNumber * 64 + 40 + p.Rerolls * 4 + slot)) {
		for (int k = slot; k < p.OfferCount - 1; k++) p.Offer[k] = p.Offer[k + 1];
		p.OfferCount--;
	}
	return true;
}

/*
** ---------------------------------------------------------------- choices at the start of a run
*/
static void Offer_Commanders(PlayerState & p)
{
	p.OfferKind = OFFER_COMMANDER;
	p.OfferIsVote = false;
	p.OfferCount = COMMANDER_COUNT;
	p.OfferSerial++;
	for (int i = 0; i < COMMANDER_COUNT; i++) p.Offer[i] = CARD_CMD_TANYA + i;
	Run.VoteEnd = Frame + SETUP_SECONDS * Second;		// after which the Commander already on the field stays
	Run.VoteKind = OFFER_COMMANDER;
	if (!Hud_Driving()) Tell(p, "Choose a Commander on the infantry tab.", 15);
}

static void Start_Briefing(void)
{
	Run.VoteEnd = Frame + SETUP_SECONDS * Second;
	Run.VoteKind = OFFER_BRIEFING;
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		p.OfferKind = OFFER_BRIEFING;
		p.OfferIsVote = false;
		p.OfferCount = 1;
		p.OfferSerial++;
		p.Vote = -1;
		p.Offer[0] = CARD_BRIEFING;
		if (!Hud_Driving()) {
			Tell(p, "MISSION OBJECTIVE: survive as many waves of giant ants as you can. The run ends when you have no production building or MCV left.", 20);
			Tell(p, "Kill ants to level up and pick cards. Destroy nests, hold outposts, and retake the ruined base with Engineers. Click Continue on the infantry tab.", 20);
		}
	}
}

static void Start_Setup(void)
{
	Run.VoteEnd = Frame + SETUP_SECONDS * Second;
	Run.VoteKind = OFFER_DIFFICULTY;
	for (int i = 0; i < Run.PlayerCount; i++) {
		PlayerState & p = Run.Players[i];
		p.OfferKind = OFFER_DIFFICULTY;
		p.OfferIsVote = true;
		p.OfferCount = Run.Mode == MODE_SOLO ? 4 : 3;		// the daily run is solo
		p.OfferSerial++;
		p.Vote = -1;
		for (int k = 0; k < 4; k++) p.Offer[k] = CARD_DIFF_RECRUIT + k;
		if (!Hud_Driving()) Tell(p, "Choose a difficulty on the infantry tab.", 15);
	}
}

static void Set_Difficulty(int card)
{
	if (card == CARD_DIFF_DAILY) {
		SYSTEMTIME utc;
		GetSystemTime(&utc);
		Run.DailySeed = utc.wYear * 10000 + utc.wMonth * 100 + utc.wDay;
		Run.Difficulty = DIFF_VETERAN;
		for (int i = 0; i < Run.PlayerCount; i++) Set_Commander(Run.Players[i], Fate(FATE_COMMANDER, 0, COMMANDER_COUNT - 1));
		Start_Timers_Now();
	} else {
		Run.Difficulty = card - CARD_DIFF_RECRUIT;
		for (int i = 0; i < Run.PlayerCount; i++) if (Alive(Run.Players[i])) Offer_Commanders(Run.Players[i]);
	}
	char text[64];
	sprintf(text, "Difficulty: %s", Run.DailySeed ? "Daily Run" : DifficultyName[Run.Difficulty]);
	Tell_All(text, 6);
}

int Offered_Cards(HouseClass const * house, int ids[MAX_SIDEBAR_CARDS])
{
	if (!Active()) return 0;
	PlayerState * p = Player_For(house);
	if (p == NULL || !Alive(*p) || Hud_Driving()) return 0;		// the overlay shows them instead
	int n = 0;
	for (int i = 0; i < p->OfferCount; i++) ids[n++] = CARD_ID_BASE + p->Offer[i];
	if (p->OfferCount > 0 && p->OfferKind == OFFER_UPGRADE) ids[n++] = CARD_ID_BASE + CARD_REROLL;
	if (Power_Is_Ready(*p)) ids[n++] = CARD_ID_BASE + CARD_ABILITY;
	BuildingClass * def = Selected_Defence(*p);
	if (def != NULL && Defence_Level(def) < DEFENCE_TOP && n < MAX_SIDEBAR_CARDS) ids[n++] = CARD_ID_BASE + CARD_DEFENCE;
	return n;
}

char const * Card_Asset(int id)
{
	int card = id - CARD_ID_BASE;
	return (card >= 0 && card < CARD_COUNT) ? Cards[card].Asset : "";
}

int Card_Cost(HouseClass const * house, int id)
{
	int card = id - CARD_ID_BASE;
	PlayerState * p = Player_For(house);
	if (card == CARD_REROLL && p != NULL) return Reroll_Cost(*p);
	if (card == CARD_DEFENCE && p != NULL) {
		BuildingClass * b = Selected_Defence(*p);
		return b != NULL && Defence_Level(b) < DEFENCE_TOP ? Level_Cost(b, Defence_Level(b) + 1) : 0;
	}
	return card < CARD_UPGRADES ? 1 : 0;
}

bool Pick_Card(HouseClass * house, int id)
{
	if (!Active()) return false;
	PlayerState * p = Player_For(house);
	int card = id - CARD_ID_BASE;
	if (p == NULL || !Alive(*p)) return false;
	if (card == CARD_ABILITY) return Use_Power(*p);
	if (card == CARD_REROLL) return Reroll(*p);
	if (card == CARD_DEFENCE) return Buy_Level(*p, Selected_Defence(*p));
	bool offered = false;
	for (int i = 0; i < p->OfferCount; i++) if (p->Offer[i] == card) offered = true;
	if (!offered || !Unlocked(card)) return false;			// stale click, or a Commander not earned yet

	p->OfferCount = 0;					// closes the offer before the effect runs
	Sound(*p, VOC_CASHTURN);
	if (p->OfferIsVote) {
		p->OfferIsVote = false;
		p->Vote = card;
		return true;
	}
	if (p->OfferKind == OFFER_COMMANDER) {
		Set_Commander(*p, card - CARD_CMD_TANYA);
		return true;
	}
	if (p->OfferKind == OFFER_BRIEFING) return true;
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
	sprintf(text, "Wave %d: %d ants. Level %d, %d%% XP", Run.Wave, Wave_Ants() + Pending_Total(), Run.Level + 1, Run.XP * 100 / XP_Needed());
	if (Run.Curses & CURSE_ACID) strcat(text, ", Acid");
	if (Run.Curses & CURSE_NIGHT) strcat(text, ", Night");
	if (Run.Curses & CURSE_FRENZY) strcat(text, ", Frenzy");
	if (Run.Objective != OBJ_NONE) {
		static char const * const names[OBJ_COUNT] = {"", "Evac", "Relay", "Convoy", "Hive"};
		int left = max(0L, (Run.ObjectiveEnd - (long)Frame) / Second);
		char part[32];
		sprintf(part, ", %s %d:%02d", names[Run.Objective], left / 60, left % 60);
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
		if (p->OfferKind == OFFER_CURSE && p->OfferIsVote && p->OfferCount == 4) Pick_Card(house, CARD_ID_BASE + CARD_CURSE_NONE);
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
			if (Run.VoteKind == OFFER_COMMANDER || Run.VoteKind == OFFER_BRIEFING) {
				if (p.OfferKind == Run.VoteKind && p.OfferCount > 0) waiting = true;
			} else if (p.Vote >= 0) {
				votes[n++] = p.Vote;
			} else {
				waiting = true;
			}
		}
		if (!waiting || Frame >= Run.VoteEnd) {
			int kind = Run.VoteKind;
			Run.VoteEnd = 0;
			for (int i = 0; i < Run.PlayerCount; i++) {
				PlayerState & p = Run.Players[i];
				if (p.OfferIsVote || p.OfferKind == OFFER_COMMANDER || p.OfferKind == OFFER_BRIEFING) { p.OfferIsVote = false; p.OfferCount = 0; p.OfferKind = OFFER_UPGRADE; }
				p.Vote = -1;
			}
			if (kind == OFFER_CURSE) Start_Curse(n == 0 ? (int)CARD_CURSE_NONE : votes[Random_Pick(0, n - 1)]);
			if (kind == OFFER_DIFFICULTY) Set_Difficulty(n == 0 ? (int)CARD_DIFF_VETERAN : votes[Random_Pick(0, n - 1)]);
			if (kind == OFFER_COMMANDER) Start_Timers_Now();
			if (kind == OFFER_BRIEFING) Start_Setup();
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
static BuildingClass * Spawn_Building(StructType type, HousesType house, CELL cell, bool instant, int zone)
{
	BuildingTypeClass const & t = BuildingTypeClass::As_Reference(type);
	for (int radius = 0; radius <= 6; radius++) {
		for (int y = -radius; y <= radius; y++) {
			for (int x = -radius; x <= radius; x++) {
				if (max(abs(x), abs(y)) != radius) continue;
				int cx = Cell_X(cell) + x, cy = Cell_Y(cell) + y;
				if (cx < 2 || cy < 2 || cx > MAP_CELL_W - 5 || cy > MAP_CELL_H - 5) continue;
				CELL c = XY_Cell(cx, cy);
				if (zone != -1 && Map[c].Zones[MZONE_NORMAL] != zone) continue;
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
		TechnoClass * o = As_Techno(t);
		if (o == NULL) continue;
		bool building = o->What_Am_I() == RTTI_BUILDING;
		if (Run.Objective == OBJ_HIVE || !(building ? o->House->IsHuman : !Run.ObjectiveWaiting)) {
			o->Limbo();
			delete o;
		}
	}
	Run.Objective = OBJ_NONE;
	Run.ObjectiveWaiting = false;
	if (won) Run.ObjectivesWon++;
	Run.NextObjective = Frame + Random_Pick(240, 360) * Second;
	Tell_All(text, 8, won ? VOX_OBJECTIVE_MET : VOX_OBJECTIVE_NOT);
}

static bool Near_Field_Site(CELL cell, int range);

// A few ants a short way off, so they close in on the site rather than appear on top of it.
static void Spawn_Objective_Guards(void)
{
	int guards = min(1 + Run.Wave / 2, 5);
	for (int i = 0; i < guards; i++) {
		int x = Bound((int)Cell_X(Run.ObjectiveCell) + (Random_Pick(0, 1) ? 10 : -10), 2, MAP_CELL_W - 3);
		int y = Bound((int)Cell_Y(Run.ObjectiveCell) + Random_Pick(-10, 10), 2, MAP_CELL_H - 3);
		Spawn_Ant(ROLE_WARRIOR, XY_Cell(x, y));
	}
}

// Index of a player with a unit at the site, or -1.
static int Player_At_Site(void)
{
	for (int i = 0; i < Logic.Count(); i++) {
		ObjectClass * o = Logic[i];
		if (o == NULL || !o->IsActive || o->IsInLimbo || !o->Is_Foot() || o->Height > 0) continue;
		if (Cells_Apart(Coord_Cell(o->Coord), Run.ObjectiveCell) > ARRIVAL_RANGE) continue;
		for (int k = 0; k < Run.PlayerCount; k++) {
			if (Alive(Run.Players[k]) && o->Owner() == Run.Players[k].House) return k;
		}
	}
	return -1;
}

// The first units have arrived: hand the survivors to that player, start the real clock and let the ants in.
static void Activate_Objective(int player)
{
	HousesType house = Run.Players[player].House;
	Run.ObjectiveWaiting = false;
	Run.ObjectivePlayer = player;
	for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets) && Run.Objective != OBJ_RELAY; i++) {
		TechnoClass * old = Run.ObjectiveTargets[i] != TARGET_NONE ? As_Techno(Run.ObjectiveTargets[i]) : NULL;
		Run.ObjectiveTargets[i] = TARGET_NONE;
		if (old == NULL || !old->Is_Foot()) continue;
		CELL at = Coord_Cell(old->Coord);
		int strength = old->Strength;
		TechnoClass * fresh = NULL;
		if (old->What_Am_I() == RTTI_INFANTRY) {
			InfantryType type = ((InfantryClass *)old)->Class->Type;
			old->Limbo();
			delete old;
			fresh = Spawn_Infantry(type, house, at);
		} else {
			UnitType type = ((UnitClass *)old)->Class->Type;
			old->Limbo();
			delete old;
			fresh = Spawn_Unit(type, house, at);
		}
		if (fresh == NULL) continue;
		fresh->Strength = strength;
		fresh->Assign_Mission(MISSION_GUARD);
		Run.ObjectiveTargets[i] = fresh->As_Target();
	}
	char const * text = "Site reached. Capture the relay with an Engineer, or hold it for 60 seconds.";
	int seconds = 240;
	if (Run.Objective == OBJ_EVAC) { seconds = 90; text = "Scientists found! Bring them home, or keep one alive for 90 seconds."; }
	if (Run.Objective == OBJ_CONVOY) { seconds = 180; text = "Convoy found! Get the trucks and MCV to a Construction Yard."; }
	Run.ObjectiveEnd = Frame + seconds * Second;
	Spawn_Objective_Guards();
	Tell_All(text, 12);
}

static bool Start_Objective(int type)
{
	// No-man's-land: prefer sites well outside every base.
	CELL at = 0;
	for (int i = 0; i < 12; i++) {
		at = Random_Waypoint(WP_OBJECTIVE, WP_OBJECTIVE_COUNT);
		if (at == 0 || (Far_From_Yards(at, 20) && !Near_Field_Site(at, 6))) break;
	}
	int who = at != 0 ? Nearest_Player(at) : -1;
	if (who < 0) return false;

	for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) Run.ObjectiveTargets[i] = TARGET_NONE;
	Run.ObjectiveCell = at;
	Run.ObjectivePlayer = who;
	Run.ObjectiveHold = Run.ObjectiveDone = 0;
	int placed = 0;
	char const * text = "";

	switch (type) {
		case OBJ_EVAC: {
			static InfantryType const people[3] = {INFANTRY_EINSTEIN, INFANTRY_C1, INFANTRY_C2};
			for (int i = 0; i < 3; i++) {
				InfantryClass * n = Spawn_Infantry(people[i], HOUSE_NEUTRAL, at);
				if (n != NULL) { Run.ObjectiveTargets[placed++] = n->As_Target(); n->Assign_Mission(MISSION_GUARD); }
			}
			text = "Evacuation: scientists are stranded. They are safe until your units reach them.";
			break;
		}
		case OBJ_RELAY: {
			BuildingClass * b = Spawn_Building(STRUCT_RADAR, HOUSE_NEUTRAL, at);
			if (b != NULL) {
				b->Strength = b->Class->MaxStrength / 2;			// damaged, so an Engineer has something to do with it
				Run.ObjectiveTargets[placed++] = b->As_Target();
				Run.ObjectiveCell = Coord_Cell(b->Center_Coord());
			}
			text = "Tech Relay found. It is safe until your units reach it.";
			break;
		}
		case OBJ_CONVOY:
			for (int i = 0; i < 4; i++) {
				UnitClass * u = Spawn_Unit(i == 3 ? UNIT_MCV : UNIT_TRUCK, HOUSE_NEUTRAL, at);
				if (u != NULL) {
					u->Strength = u->Class->MaxStrength / 2;
					u->Assign_Mission(MISSION_GUARD);
					Run.ObjectiveTargets[placed++] = u->As_Target();
				}
			}
			text = "A convoy is stranded. It is safe until your units reach it.";
			break;
		case OBJ_HIVE: {
			BuildingClass * b = Spawn_Building(STRUCT_QUEEN, ANT_HOUSE, at);
			if (b != NULL) {
				b->ArmorBias = Ratio(100, 100 + 5 * Run.Wave);
				Run.ObjectiveTargets[placed++] = b->As_Target();
				Run.ObjectiveCell = Coord_Cell(b->Center_Coord());
			}
			Run.ObjectiveEnd = Frame + 180 * Second;
			text = "Hive Mound: destroy it before it hatches.";
			break;
		}
	}
	if (placed == 0) return false;
	Run.Objective = type;
	Run.ObjectiveWaiting = type != OBJ_HIVE;
	if (Run.ObjectiveWaiting) Run.ObjectiveEnd = Frame + REACH_SECONDS * Second;
	else Spawn_Objective_Guards();
	// Show everyone where it is: the site is usually under shroud.
	for (int i = 0; i < Run.PlayerCount; i++) {
		if (Alive(Run.Players[i])) Map.Sight_From(Run.ObjectiveCell, 5, House_Of(Run.Players[i]));
	}
	Tell_All(text, 12, VOX_SIGNAL_N);
	Ping_All(Run.ObjectiveCell);
	return true;
}

static void Tick_Objective(void)
{
	if (Run.Objective == OBJ_NONE) {
		if (Run.Wave >= 3 && Frame >= Run.NextObjective) {
			if (!Start_Objective(Fate(FATE_OBJECTIVE + ++Run.ObjectiveNumber, OBJ_EVAC, OBJ_HIVE))) Run.NextObjective = Frame + 30 * Second;
		}
		return;
	}
	if (Frame % Second != 0) return;

	bool expired = Frame >= Run.ObjectiveEnd;
	if (Run.ObjectiveWaiting) {
		int player = Player_At_Site();
		if (player >= 0) Activate_Objective(player);
		else if (expired) End_Objective(false, "Nobody reached the site in time.");
		return;
	}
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
					if (i == Run.ObjectivePlayer) Bank_Super(p, SPC_IRON_CURTAIN); else p.QueuedRare++;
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
				int hatch = min(2 + Run.Wave, 12);
				for (int i = 0; i < hatch; i++) Spawn_Ant(i % 2 ? ROLE_FIRE : ROLE_WARRIOR, at);
			}
			break;
	}
}

/*
** ---------------------------------------------------------------- nests
**
** Nests appear out on the map, grow every two waves and add ants to each wave until somebody destroys them.
*/
static StructType Nest_Building(int level)
{
	return level <= 1 ? STRUCT_LARVA1 : STRUCT_LARVA2;			// the big hive building is kept for the Hive Mound objective
}

static bool Near_Field_Site(CELL cell, int range)
{
	for (int i = 0; i < MAX_NESTS; i++) if (Run.Nests[i].Level > 0 && Cells_Apart(Run.Nests[i].Cell, cell) < range) return true;
	for (int i = 0; i < MAX_OUTPOSTS; i++) if (Run.Outposts[i].Target != TARGET_NONE && Cells_Apart(Run.Outposts[i].Cell, cell) < range) return true;
	if (Run.RuinCell != 0 && Cells_Apart(Run.RuinCell, cell) < range + 8) return true;
	return Run.Objective != OBJ_NONE && Cells_Apart(Run.ObjectiveCell, cell) < range;
}

static bool Build_Nest(NestState & nest, int level, CELL cell)
{
	BuildingClass * b = Spawn_Building(Nest_Building(level), ANT_HOUSE, cell);
	if (b == NULL) { nest.Level = 0; nest.Target = TARGET_NONE; return false; }
	b->ArmorBias = Ratio(100, 100 + 4 * Run.Wave + 50 * (level - 1));
	nest.LastStrength = b->Strength;
	nest.Target = b->As_Target();
	nest.Cell = Coord_Cell(b->Center_Coord());
	nest.Level = level;
	nest.GrowWave = Run.Wave + 2;
	nest.NextAnt = Frame + 20 * Second;
	nest.NextGuard = Frame;
	nest.NextAlarm = 0;
	return true;
}

int Nest_Scale(TechnoClass const * building)
{
	for (int i = 0; i < MAX_NESTS; i++) {
		if (Run.Nests[i].Level > 0 && Run.Nests[i].Target == building->As_Target()) return 0x0100 + 0x0030 * Run.Nests[i].Level;
	}
	return 0;
}

static UnitClass * Nest_Ant(NestState const & nest, int role, int tag)
{
	return Spawn_Ant(role, nest.Cell, tag);
}

static bool Spawn_Nest(void)
{
	int most = Run.Difficulty == DIFF_NIGHTMARE ? MAX_NESTS : MAX_NESTS - 1;
	int slot = -1, count = 0;
	for (int i = 0; i < MAX_NESTS; i++) {
		if (Run.Nests[i].Level > 0) count++; else if (slot < 0) slot = i;
	}
	if (slot < 0 || count >= most) return false;
	for (int tries = 0; tries < 16; tries++) {
		CELL at = Random_Waypoint(WP_OBJECTIVE, WP_OBJECTIVE_COUNT);
		if (at == 0 || !Far_From_Yards(at, 20) || Near_Field_Site(at, 8)) continue;
		if (!Build_Nest(Run.Nests[slot], 1, at)) continue;
		Tell_All("An ant nest has formed. It feeds every wave until it is destroyed.", 10);
		Ping_All(Run.Nests[slot].Cell);
		for (int i = 0; i < Run.PlayerCount; i++) if (Alive(Run.Players[i])) Map.Sight_From(Run.Nests[slot].Cell, 3, House_Of(Run.Players[i]));
		return true;
	}
	return false;
}

static void Nests_At_Wave(void)
{
	for (int i = 0; i < MAX_NESTS; i++) {
		NestState & nest = Run.Nests[i];
		if (nest.Level == 0) continue;
		BuildingClass * b = As_Building(nest.Target);
		if (b == NULL) { nest.Level = 0; continue; }
		if (Run.Wave >= nest.GrowWave && nest.Level < NEST_LEVELS) {
			int level = nest.Level + 1;
			if (Nest_Building(level) != Nest_Building(nest.Level)) {
				CELL at = Coord_Cell(b->Coord);
				nest.Target = TARGET_NONE;
				b->Limbo();
				delete b;
				Build_Nest(nest, level, at);
			} else {
				nest.Level = level;
				nest.GrowWave = Run.Wave + 2;
				b->Strength = b->Class->MaxStrength;
				b->ArmorBias = Ratio(100, 100 + 4 * Run.Wave + 50 * (level - 1));
				nest.LastStrength = b->Strength;
			}
			if (nest.Level == NEST_LEVELS) nest.RaidFrame = Frame + RAID_EVERY * Second;
			char text[64];
			sprintf(text, "An ant nest has grown to level %d.", nest.Level);
			Tell_All(text, 8);
			Ping_All(nest.Cell);
			if (nest.Level == 0) continue;
		}
		for (int k = 0; k < nest.Level * 2; k++) Nest_Ant(nest, k % 3 == 2 ? ROLE_SCOUT : ROLE_WARRIOR, NEST_RAIDER);
	}
	if (Run.Wave >= NEST_FIRST_WAVE && (Run.Wave - NEST_FIRST_WAVE) % NEST_EVERY == 0) Spawn_Nest();
}

// The nearest player unit or soldier to a cell, within range.
static TechnoClass * Intruder_Near(CELL cell, int range)
{
	TechnoClass * best = NULL;
	int bestdist = range + 1;
	for (int i = 0; i < Logic.Count(); i++) {
		ObjectClass * o = Logic[i];
		if (o == NULL || !o->IsActive || o->IsInLimbo || !o->Is_Foot() || o->Height > 0) continue;
		TechnoClass * u = (TechnoClass *)o;
		int d = Cells_Apart(Coord_Cell(u->Coord), cell);
		if (u->House->IsHuman && !Is_Harvester(u) && d < bestdist) { bestdist = d; best = u; }
	}
	return best;
}

// Where a raid goes: an outpost a player holds, or any building of theirs, whichever is closer.
static CELL Raid_Goal(CELL from, bool & outpost)
{
	CELL goal = 0;
	int best = 0x7FFF;
	outpost = false;
	for (int i = 0; i < MAX_OUTPOSTS; i++) {
		OutpostState const & o = Run.Outposts[i];
		if (o.Target == TARGET_NONE || o.Owner < 0) continue;
		int d = Cells_Apart(from, o.Cell);
		if (d < best) { best = d; goal = o.Cell; outpost = true; }
	}
	TechnoClass * b = Nearest_Human_Asset(from, false);
	if (b != NULL && Cells_Apart(from, Coord_Cell(b->Center_Coord())) < best) {
		goal = Coord_Cell(b->Center_Coord());
		outpost = false;
	}
	return goal;
}

static void Send_Raid(NestState & nest)
{
	bool outpost;
	CELL goal = Raid_Goal(nest.Cell, outpost);
	if (goal == 0) return;
	int count = min(4 + Run.Wave / 5, 8);
	for (int i = 0; i < count; i++) {
		UnitClass * u = Nest_Ant(nest, i % 4 == 3 ? ROLE_FIRE : ROLE_WARRIOR, NEST_RAIDER);
		if (u == NULL) break;
		if (outpost) {
			// Nothing there can be attacked: standing on it is what takes it.
			u->Assign_Mission(MISSION_MOVE);
			u->Assign_Destination(::As_Target(Map.Nearby_Location(goal, SPEED_TRACK)));
		}
	}
}

static void Tick_Nests(void)
{
	if (Frame % Second != 0) return;
	for (int i = 0; i < MAX_NESTS; i++) {
		NestState & nest = Run.Nests[i];
		if (nest.Level == 0) continue;
		BuildingClass * b = As_Building(nest.Target);
		if (b == NULL) { nest.Level = 0; continue; }

		// A steady trickle, faster as it grows.
		if (Frame >= nest.NextAnt) {
			nest.NextAnt = Frame + (32 - 4 * nest.Level) * Second * (Any_Card(CARD_JAMMER) ? 13 : 10) / 10;
			for (int k = 0; k < (nest.Level >= 3 ? 2 : 1); k++) Nest_Ant(nest, k == 0 ? ROLE_WARRIOR : ROLE_SCOUT, NEST_RAIDER);
		}

		// Guards, replaced one at a time.
		if (Frame >= nest.NextGuard) {
			int guards = 0;
			for (int k = 0; k < Units.Count(); k++) {
				UnitClass * u = Units.Ptr(k);
				if (Is_Ant(u) && !u->IsInLimbo && u->AntNest == i + 1) guards++;
			}
			if (guards < 1 + nest.Level) {
				UnitClass * u = Nest_Ant(nest, nest.Level >= 3 && guards % 2 ? ROLE_FIRE : ROLE_WARRIOR, i + 1);
				if (u != NULL) u->Assign_Mission(MISSION_GUARD_AREA);
			}
			nest.NextGuard = Frame + (guards == 0 ? 3 : 20) * Second;
		}

		// Attacked: two more come out and every ant close by turns on the attacker.
		if (b->Strength < nest.LastStrength && Frame >= nest.NextAlarm) {
			nest.NextAlarm = Frame + 12 * Second;
			TechnoClass * intruder = Intruder_Near(nest.Cell, 14);
			for (int k = 0; k < 2; k++) Nest_Ant(nest, ROLE_WARRIOR, i + 1);
			if (intruder != NULL) {
				for (int k = 0; k < Units.Count(); k++) {
					UnitClass * u = Units.Ptr(k);
					if (!Is_Ant(u) || u->IsInLimbo || Cells_Apart(Coord_Cell(u->Coord), nest.Cell) > 15) continue;
					u->Assign_Target(intruder->As_Target());
					u->Assign_Mission(MISSION_ATTACK);
				}
			}
		}
		nest.LastStrength = b->Strength;

		if (nest.Level >= NEST_LEVELS) {
			long due = nest.RaidFrame - RAID_WARNING * Second;
			if (Frame >= due && Frame < due + Second) {
				bool outpost;
				if (Raid_Goal(nest.Cell, outpost) != 0) {
					Tell_All(outpost ? "A nest is about to raid one of your outposts." : "A nest is about to raid your base.", 8, VOX_PREPARE);
					Ping_All(nest.Cell);
				}
			}
			if (Frame >= nest.RaidFrame) {
				nest.RaidFrame = Frame + RAID_EVERY * Second;
				Send_Raid(nest);
			}
		}
	}
}

static void Nest_Destroyed(int index)
{
	NestState & nest = Run.Nests[index];
	int level = nest.Level;
	nest.Level = 0;
	nest.Target = TARGET_NONE;
	Run.NestKills++;
	Add_XP(60 * level);
	for (int i = 0; i < Run.PlayerCount; i++) if (Alive(Run.Players[i])) House_Of(Run.Players[i])->Refund_Money(300 * level);
	char text[64];
	sprintf(text, level >= 3 ? "Nest destroyed: $%d, bonus XP and a rare upgrade." : "Nest destroyed: $%d and bonus XP.", 300 * level);
	if (level >= 3) Queue_Draft(true);
	Tell_All(text, 8);
	Sound_All(VOC_KABOOM15);
}

/*
** ---------------------------------------------------------------- outposts
**
** Neutral buildings that cannot be hurt. Whoever holds the ground around one for ten seconds owns it.
*/
static void Place_Outposts(void)
{
	static StructType const looks[MAX_OUTPOSTS] = {STRUCT_STORAGE, STRUCT_RADAR, STRUCT_REFINERY};
	for (int i = 0; i < MAX_OUTPOSTS; i++) {
		OutpostState & o = Run.Outposts[i];
		o.Target = TARGET_NONE;
		o.Owner = -1;
		o.Kind = i;
		for (int tries = 0; tries < 20 && o.Target == TARGET_NONE; tries++) {
			CELL at = Random_Waypoint(WP_OBJECTIVE, WP_OBJECTIVE_COUNT);
			if (at == 0 || !Far_From_Yards(at, 15) || Near_Field_Site(at, 10)) continue;
			BuildingClass * b = Spawn_Building(looks[i], HOUSE_NEUTRAL, at);
			if (b == NULL) continue;
			o.Target = b->As_Target();
			o.Cell = Coord_Cell(b->Center_Coord());
		}
	}
}

static void Seed_Ore(CELL cell)
{
	for (int y = -4; y <= 4; y++) {
		for (int x = -4; x <= 4; x++) {
			if (x * x + y * y > 18) continue;
			int cx = Cell_X(cell) + x, cy = Cell_Y(cell) + y;
			if (cx < 2 || cy < 2 || cx > MAP_CELL_W - 3 || cy > MAP_CELL_H - 3) continue;
			CELL c = XY_Cell(cx, cy);
			if (!Map[c].Can_Tiberium_Germinate()) continue;
			new OverlayClass(Random_Pick(OVERLAY_GOLD1, OVERLAY_GOLD4), c);
			Map[c].OverlayData = 4;
		}
	}
}

static void Tick_Outposts(void)
{
	if (Frame % Second != 0) return;
	for (int i = 0; i < MAX_OUTPOSTS; i++) {
		OutpostState & o = Run.Outposts[i];
		if (o.Target == TARGET_NONE) continue;
		if (As_Building(o.Target) == NULL) { o.Target = TARGET_NONE; o.Owner = -1; continue; }
		int human = -1;
		bool ant = false;
		for (int k = 0; k < Logic.Count(); k++) {
			ObjectClass * obj = Logic[k];
			if (obj == NULL || !obj->IsActive || obj->IsInLimbo || !obj->Is_Foot() || obj->Height > 0) continue;
			if (Cells_Apart(Coord_Cell(obj->Coord), o.Cell) > OUTPOST_RANGE) continue;
			if (Is_Ant((TechnoClass *)obj)) { ant = true; continue; }
			for (int n = 0; n < Run.PlayerCount; n++) if (Alive(Run.Players[n]) && obj->Owner() == Run.Players[n].House) human = n;
		}
		if (human >= 0 && !ant && o.Owner < 0) {
			o.Lose = 0;
			if (++o.Hold >= OUTPOST_HOLD) {
				o.Hold = 0;
				o.Owner = human;
				PlayerState & p = Run.Players[human];
				char text[96];
				static char const * const gain[MAX_OUTPOSTS] = {"+4 credits per second", "area revealed, wave directions shown", "a new ore field"};
				sprintf(text, "%s captured: %s.", OutpostName[i], gain[i]);
				Tell(p, text, 8);
				Sound(p, VOC_MONEY_UP);
				Map.Sight_From(o.Cell, 10, House_Of(p));
				if (o.Kind == OUTPOST_ORE && !o.Seeded) { o.Seeded = true; Seed_Ore(o.Cell); }
			}
		} else if (ant && human < 0 && o.Owner >= 0) {
			if (++o.Lose >= OUTPOST_HOLD) {
				char text[64];
				sprintf(text, "%s lost to the ants.", OutpostName[i]);
				Tell(Run.Players[o.Owner], text, 8);
				o.Lose = 0;
				o.Owner = -1;
			}
		} else {
			o.Hold = o.Lose = 0;
		}
	}
}

static bool Holds_Lookout(int player)
{
	for (int i = 0; i < MAX_OUTPOSTS; i++) {
		if (Run.Outposts[i].Target != TARGET_NONE && Run.Outposts[i].Kind == OUTPOST_LOOKOUT && Run.Outposts[i].Owner == player) return true;
	}
	return false;
}

/*
** ---------------------------------------------------------------- the ruined base
**
** The first ant mission's base stands wrecked in the middle of the map. Nothing can hurt it and the ants ignore it until
** an Engineer takes a building over; from then on it is an ordinary building of that player.
*/
static void Place_Ruins(void)
{
	static struct { StructType Type; int X, Y; } const plan[MAX_RUINS] = {
		{STRUCT_WEAP, 62, 62}, {STRUCT_CAMOPILLBOX, 65, 60}, {STRUCT_CAMOPILLBOX, 72, 65}, {STRUCT_REFINERY, 59, 67}, {STRUCT_POWER, 58, 59},
		{STRUCT_POWER, 68, 67}, {STRUCT_REPAIR, 71, 69}, {STRUCT_STORAGE, 61, 60}, {STRUCT_TENT, 68, 61}, {STRUCT_RADAR, 71, 60},
	};
	for (int i = 0; i < MAX_RUINS; i++) Run.Ruins[i] = TARGET_NONE;
	if (Map.MapCellWidth < 100) return;				// only the full-size map has the mission's base site
	Run.RuinCell = Fortress() && Scen.Waypoint[WP_RUINS] > 0 ? Scen.Waypoint[WP_RUINS] : XY_Cell(65, 64);
	int dx = Cell_X(Run.RuinCell) - 65, dy = Cell_Y(Run.RuinCell) - 64;
	for (int i = 0; i < MAX_RUINS; i++) {
		BuildingClass * b = Spawn_Building(plan[i].Type, HOUSE_NEUTRAL, XY_Cell(plan[i].X + dx, plan[i].Y + dy));
		if (b == NULL) continue;
		b->Strength = max(1, b->Class->MaxStrength / 5);
		Run.Ruins[i] = b->As_Target();
	}
}

bool Is_Ruin(TechnoClass const * building)
{
	if (!Active() || building == NULL) return false;
	TARGET target = building->As_Target();
	for (int i = 0; i < MAX_RUINS; i++) if (Run.Ruins[i] == target) return true;
	return false;
}

bool Engineer_Entered(TechnoClass * engineer, TechnoClass * building)
{
	if (!Active() || building->What_Am_I() != RTTI_BUILDING || building->House->Class->House != HOUSE_NEUTRAL) return false;
	if (Player_For(engineer->House) == NULL || Run.CaptureCount >= ARRAY_SIZE(Run.CaptureTarget)) return false;
	Run.CaptureTarget[Run.CaptureCount] = building->As_Target();
	Run.CaptureHouse[Run.CaptureCount++] = engineer->House->Class->House;
	return true;
}

static void Tick_Captures(void)
{
	int count = Run.CaptureCount;
	Run.CaptureCount = 0;
	for (int i = 0; i < count; i++) {
		BuildingClass * b = As_Building(Run.CaptureTarget[i]);
		HouseClass * h = HouseClass::As_Pointer(Run.CaptureHouse[i]);
		PlayerState * p = Player_For(h);
		if (b == NULL || p == NULL || b->House->Class->House != HOUSE_NEUTRAL) continue;
		TARGET target = b->As_Target();
		bool outpost = false;
		for (int k = 0; k < MAX_OUTPOSTS; k++) {
			if (Run.Outposts[k].Target == target) { Run.Outposts[k].Owner = p - Run.Players; Run.Outposts[k].Hold = 0; outpost = true; Sound(*p, VOC_MONEY_UP); }
		}
		if (outpost) continue;
		// Rebuilt under the new owner, which handles buildings the engine itself would not let an engineer take.
		StructType type = b->Class->Type;
		CELL at = Coord_Cell(b->Coord);
		b->Limbo();
		delete b;
		BuildingClass * fresh = Spawn_Building(type, p->House, at);
		for (int k = 0; k < MAX_RUINS; k++) if (Run.Ruins[k] == target) Run.Ruins[k] = TARGET_NONE;
		for (int k = 0; k < ARRAY_SIZE(Run.ObjectiveTargets); k++) if (Run.ObjectiveTargets[k] == target) Run.ObjectiveTargets[k] = fresh != NULL ? fresh->As_Target() : TARGET_NONE;
		if (fresh == NULL) continue;
		fresh->Strength = max(1, fresh->Class->MaxStrength / 2);
		fresh->Revealed(h);
		h->IsRecalcNeeded = true;
		char text[64];
		sprintf(text, "%s captured.", type == STRUCT_RADAR && Run.Objective == OBJ_RELAY ? "Relay" : "Old base building");
		Tell(*p, text, 6);
	}
}

/*
** ---------------------------------------------------------------- Queen powers
*/
static void Queen_Power(UnitClass * queen, int kind, long age)
{
	CELL here = Coord_Cell(queen->Coord);
	switch (kind) {
		case QUEEN_BROOD:
			if (age % (12 * Second) == 0) for (int i = 0; i < 2; i++) Spawn_Ant(ROLE_SCOUT, here);
			break;
		case QUEEN_BURROW:
			if (age % (20 * Second) == 0) {
				TechnoClass * t = Nearest_Human_Asset(here, false);
				if (t == NULL) break;
				CELL to = Coord_Cell(t->Center_Coord());
				if (Cells_Apart(here, to) < 8) break;
				// Surface part of the way there, never inside the base itself.
				int x = Cell_X(to) + Clamp((int)Cell_X(here) - (int)Cell_X(to), -8, 8), y = Cell_Y(to) + Clamp((int)Cell_Y(here) - (int)Cell_Y(to), -8, 8);
				if (!Same_Side(here, to)) {				// tunnels stop at the cliffs
					CELL gate = Gate_Cell(0, 6);
					if (GateDist[here] >= 0 && GateDist[here] <= 10) break;
					x = Cell_X(gate); y = Cell_Y(gate);
				}
				CELL at = Map.Nearby_Location(XY_Cell(Clamp(x, 2, MAP_CELL_W - 3), Clamp(y, 2, MAP_CELL_H - 3)), SPEED_TRACK);
				if (at == 0 || (Same_Side(here, to) && !Same_Side(at, to))) break;
				new AnimClass(ANIM_ART_EXP1, queen->Center_Coord());
				queen->Teleport_To(at);
				queen->Assign_Mission(MISSION_HUNT);
				new AnimClass(ANIM_ART_EXP1, queen->Center_Coord());
				Sound_Effect(VOC_KABOOM22, queen->Center_Coord());
			}
			break;
		case QUEEN_ACID:
			if (age % (8 * Second) == 0) {
				TechnoClass * t = Nearest_Human_Asset(here, false);
				if (t == NULL || Cells_Apart(here, Coord_Cell(t->Center_Coord())) > 10) break;
				BlastFromAcid = BlastFromAnts = true;
				Blast(t->Center_Coord(), 60 + 2 * Run.Wave, WARHEAD_FIRE);
				BlastFromAcid = BlastFromAnts = false;
			}
			break;
	}
}

static void Tick_Queens(void)
{
	if (Run.QueensAlive == 0 || Frame % Second != 0) return;
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (!Is_Ant(u) || u->IsInLimbo || u->AntRole != ROLE_QUEEN) continue;
		long age = Frame / Second * Second;
		Queen_Power(u, Run.QueenKind, age);
		if (Run.Wave >= 20) Queen_Power(u, (Run.QueenKind + 1) % QUEEN_COUNT, age);		// late Queens have two
	}
}

/*
** ---------------------------------------------------------------- overlay
**
** Solo only. This code runs on the host, and in a LAN game nothing here says which player is sitting at the host, so
** co-op keeps the sidebar cards. Without the overlay (DLL missing, window not found) solo falls back to them too.
*/
static Hud_Update_Proc HudUpdate;
static Hud_Poll_Proc HudPoll;
static Hud_Alive_Proc HudAlive;
static bool HudTried;
#ifdef ANTPOC_TEST
static bool TestHud;
static int TestPick = -1;
#endif

static void Hud_Load(void)
{
	if (HudTried) return;
	HudTried = true;
#ifndef ANTPOC_TEST
	char path[MAX_PATH];
	HMODULE self = NULL;
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Hud_Load, &self)) return;
	DWORD n = GetModuleFileNameA(self, path, sizeof(path));
	char * leaf = n > 0 && n < sizeof(path) - 40 ? strrchr(path, '\\') : NULL;
	if (leaf == NULL) return;
	strcpy(leaf + 1, "AntpocHud.dll");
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
	if (!Active() || Run.Mode != MODE_SOLO || !OverlayAllowed) return false;
#ifdef ANTPOC_TEST
	return TestHud;
#else
	Hud_Load();
	return HudAlive != NULL && HudAlive() != 0;
#endif
}

static char const * Score_Table(void)
{
	static char daily[32];
	if (Run.DailySeed != 0) {
		sprintf(daily, "Daily %lu", Run.DailySeed);
		return daily;
	}
	return DifficultyName[Run.Difficulty];
}

static bool One_Shot(int c)
{
	return c < CARD_FIREPOWER || c == CARD_SWAP || c == CARD_SOLO_RECALL || c == CARD_ELITE || c == CARD_MAMMOTH || c == CARD_PARATROOPS;
}

// Word wraps text into the panel's lines.
static void Wrap_Lines(HudView & v, char const * text)
{
	int width = (int)sizeof(v.Lines[0]) - 2;
	while (*text != 0 && v.LineCount < ARRAY_SIZE(v.Lines)) {
		int n = (int)strlen(text);
		if (n > width) {
			n = width;
			while (n > 0 && text[n] != ' ') n--;
			if (n == 0) n = width;
		}
		memcpy(v.Lines[v.LineCount], text, n);
		v.Lines[v.LineCount++][n] = 0;
		text += n;
		while (*text == ' ') text++;
	}
}

static void Fill_Defence_Shop(HudView & v, BuildingClass * b)
{
	int level = Defence_Level(b);
	_snprintf(v.ShopTitle, sizeof(v.ShopTitle) - 1, "%s", Defence_Name(b));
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
}

static void Fill_Summary(HudView & v)
{
	v.SummaryActive = 1;
	sprintf(v.Title, "RUN OVER: WAVE %d", Run.Wave);
	sprintf(v.Lines[v.LineCount++], "%s", Run.DailySeed ? "Daily Run" : DifficultyName[Run.Difficulty]);
	sprintf(v.Lines[v.LineCount++], "Survived %d:%02d", Run.Seconds / 60, Run.Seconds % 60);
	sprintf(v.Lines[v.LineCount++], "Level %d", Run.Level + 1);
	sprintf(v.Lines[v.LineCount++], "%d ants killed, %d by your Commander", Run.Kills, Run.HeroKills);
	sprintf(v.Lines[v.LineCount++], "%d Queens, %d nests destroyed", Run.QueenKills, Run.NestKills);
	sprintf(v.Lines[v.LineCount++], "%d objectives completed", Run.ObjectivesWon);
	RunScore top[PROFILE_TOP];
	v.BestCount = Profile_Top(Score_Table(), top);
	v.BestRank = OverRank;
	for (int i = 0; i < v.BestCount; i++) sprintf(v.Best[i], "%d. Wave %d, %d kills, %d:%02d", i + 1, top[i].Wave, top[i].Kills, top[i].Seconds / 60, top[i].Seconds % 60);
}

static void Hud_Send(void)
{
	if (Run.Mode != MODE_SOLO || !OverlayAllowed) return;
	Hud_Load();
	if (HudAlive == NULL) return;
	PlayerState & p = Run.Players[0];
	HouseClass * h = House_Of(p);
	static HudView v;
	memset(&v, 0, sizeof(v));
	v.Size = sizeof(v);
	v.Wave = Run.Wave;
	v.Ants = Wave_Ants() + Pending_Total();
	v.Level = Run.Level + 1;
	v.XP = Run.XP;
	v.XPNeeded = XP_Needed();
	v.Countdown = Run.Phase == WAVE_LULL ? max(0L, (Run.PhaseEnd - (long)Frame) / Second) : -1;
	CELL home = Home_Cell(p.House);
	if (Run.Phase == WAVE_LULL) {
		if (Run.NextTheme != THEME_PLAIN) sprintf(v.WaveNote, "Next: %s", ThemeName[Run.NextTheme]);
		if (Holds_Lookout(0) && Run.NextSpawnCell != 0 && home != 0) {
			static char const * const brief[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
			sprintf(v.WaveNote + strlen(v.WaveNote), v.WaveNote[0] ? " (%s)" : "Next: from %s", brief[Direction_8(home, Run.NextSpawnCell)]);
		}
	} else if (Run.Theme == THEME_QUEEN) {
		strcpy(v.WaveNote, QueenName[Run.QueenKind]);
	} else if (Run.Theme != THEME_PLAIN) {
		strcpy(v.WaveNote, ThemeName[Run.Theme]);
	}
	if (Run.Objective != OBJ_NONE) {
		static char const * const names[OBJ_COUNT] = {"", "Evacuation", "Tech Relay", "Convoy", "Hive Mound"};
		int left = max(0L, (Run.ObjectiveEnd - (long)Frame) / Second);
		sprintf(v.Objective, Run.ObjectiveWaiting ? "%s: reach it  %d:%02d" : "%s  %d:%02d", names[Run.Objective], left / 60, left % 60);
	}
	if (Run.Curses != 0) {
		sprintf(v.Curse, "Curse: %s", (Run.Curses & CURSE_ACID) ? "Acid Blood" : (Run.Curses & CURSE_NIGHT) ? "Nightfall" : "Frenzy");
	}
	int nests = 0, posts = 0, owned = 0;
	for (int i = 0; i < MAX_NESTS; i++) nests += Run.Nests[i].Level > 0;
	for (int i = 0; i < MAX_OUTPOSTS; i++) {
		posts += Run.Outposts[i].Target != TARGET_NONE;
		owned += Run.Outposts[i].Target != TARGET_NONE && Run.Outposts[i].Owner == 0;
	}
	if (posts > 0) sprintf(v.Field, "Outposts %d/%d", owned, posts);
	if (nests > 0 && home != 0) {
		static char const * const brief[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
		for (int i = 0; i < MAX_NESTS; i++) {
			if (Run.Nests[i].Level == 0) continue;
			sprintf(v.NestLine + strlen(v.NestLine), "%sL%d %s", v.NestLine[0] ? ", " : "Nests: ", Run.Nests[i].Level, brief[Direction_8(home, Run.Nests[i].Cell)]);
		}
	}
	{
		static struct { int Slot; char const * Name; } const names[] = {{SPC_PARA_BOMB, "air"}, {SPC_PARA_INFANTRY, "para"}, {SPC_NUCLEAR_BOMB, "nuke"}, {SPC_IRON_CURTAIN, "iron"}, {SPC_CHRONOSPHERE, "chrono"}, {SPC_SONAR_PULSE, "drop"}};
		for (int i = 0; i < ARRAY_SIZE(names); i++) {
			char part[32];
			if (p.Bank[names[i].Slot] == 0) continue;
			sprintf(part, "%s%d %s", v.Banked[0] ? ", " : "Banked: ", p.Bank[names[i].Slot], names[i].Name);
			if (strlen(v.Banked) + strlen(part) < sizeof(v.Banked)) strcat(v.Banked, part);
		}
	}
	strcpy(v.PowerName, PowerNames[p.Commander]);
	v.PowerSeconds = p.Hero == TARGET_NONE ? -1 : max(0L, (p.PowerReady - (long)Frame + Second - 1) / Second);
	v.AlertDir = -1;
	if (Run.BreachFrame != 0 && home != 0) {
		v.AlertDir = Direction_8(home, Run.BreachCell);
		sprintf(v.Alert, "Tunnel breach to the %s  0:%02d", Compass[v.AlertDir], (int)max(0L, (Run.BreachFrame - (long)Frame) / Second));
	}
	for (int i = 0; i < MAX_NESTS && v.AlertDir < 0 && home != 0; i++) {
		NestState const & nest = Run.Nests[i];
		long left = nest.RaidFrame - (long)Frame;
		if (nest.Level < NEST_LEVELS || left < 0 || left > RAID_WARNING * Second) continue;
		v.AlertDir = Direction_8(home, nest.Cell);
		sprintf(v.Alert, "Nest raid from the %s  0:%02d", Compass[v.AlertDir], (int)(left / Second));
	}
	if (h != NULL) v.Credits = h->Available_Money();
	if (Run.Over) {
		v.OfferSerial = p.OfferSerial + 1;
		Fill_Summary(v);
	} else if (Alive(p) && p.OfferCount > 0) {
		static char const * const titles[] = {"CHOOSE AN UPGRADE", "CHOOSE A CURSE", "CHOOSE A DIFFICULTY", "CHOOSE A COMMANDER", "MISSION OBJECTIVE"};
		v.OfferSerial = p.OfferSerial;
		v.CardCount = p.OfferCount;
		strcpy(v.Title, p.OfferKind == OFFER_UPGRADE && p.OfferRare ? "RARE UPGRADE" : titles[p.OfferKind]);
		if (p.OfferKind == OFFER_BRIEFING) {
			v.BriefingActive = 1;
			v.CardCount = 0;
			Wrap_Lines(v, Briefing);
		} else if (p.OfferKind == OFFER_UPGRADE) {
			v.RerollCost = p.Rerolls < 10 ? Reroll_Cost(p) : 0;
			v.BanishCost = BANISH_COST;
		}
		for (int i = 0; i < v.CardCount; i++) {
			CardDef const & d = Cards[p.Offer[i]];
			HudCard & c = v.Cards[i];
			strncpy(c.Asset, d.Asset, sizeof(c.Asset) - 1);
			strncpy(c.Name, d.Name, sizeof(c.Name) - 1);
			strncpy(c.Effect, d.Effect, sizeof(c.Effect) - 1);
			strncpy(c.Desc, d.Desc, sizeof(c.Desc) - 1);
			c.Rarity = p.OfferKind == OFFER_CURSE ? CURSED : d.Rare;
			if (!Unlocked(p.Offer[i])) {
				c.Rarity = LOCKED;
				sprintf(c.Effect, "Reach wave %d to unlock", Unlock_Wave(p.Offer[i]));
			}
		}
	}
	if (!Run.Over && Alive(p) && p.OfferCount == 0) {
		BuildingClass * def = Selected_Defence(p);
		if (def != NULL) Fill_Defence_Shop(v, def);
	}
	for (int c = 0; c < CARD_UPGRADES && v.BuffCount < ARRAY_SIZE(v.Buffs); c++) {
		// In play only lasting upgrades matter; the summary lists every card taken.
		if (p.Stacks[c] == 0 || (One_Shot(c) && !Run.Over)) continue;
		HudBuff & b = v.Buffs[v.BuffCount++];
		strncpy(b.Asset, Cards[c].Asset, sizeof(b.Asset) - 1);
		strncpy(b.Name, Cards[c].Name, sizeof(b.Name) - 1);
		strncpy(b.Effect, Cards[c].Effect, sizeof(b.Effect) - 1);
		strncpy(b.Desc, Cards[c].Desc, sizeof(b.Desc) - 1);
		b.Rarity = Cards[c].Rare;
		b.Stacks = p.Stacks[c];
	}
	HudUpdate(&v);
}

// The last human is out. With the overlay the match is held open until the summary is dismissed.
bool Run_Over(void)
{
	if (Run.Over) return true;
	RunScore score = {Run.Wave, Run.Kills, Run.Level + 1, Run.Seconds};
	OverRank = Run.Wave > 0 ? Profile_Record(Score_Table(), score) : 0;
	if (Hud_Driving()) {
		Run.Over = true;
		return true;
	}
	char text[96];
	sprintf(text, "Run over: wave %d, %d ants killed%s", Run.Wave, Run.Kills, OverRank == 1 ? ". New best!" : ".");
	for (int i = 0; i < Run.PlayerCount; i++) if (House_Of(Run.Players[i]) != NULL) Antpoc_Message(House_Of(Run.Players[i]), text, 15);
	return false;
}

static int Poll(int serial)
{
#ifdef ANTPOC_TEST
	int pick = TestPick;
	TestPick = -1;
	if (serial < 0) return pick >= HUD_SHOP && pick < HUD_SHOP + 3 ? pick : -1;		// shop clicks come back on the power serial
	return pick;
#else
	return HudPoll(serial);
#endif
}

// True while the simulation should stand still for a choice. Called every frame, including paused ones.
bool Pause_Tick(void)
{
	if (!Active()) return false;
	Hud_Send();
	PlayerState & p = Run.Players[0];
	if (Run.Over) {
		if (!Hud_Driving() || Poll(p.OfferSerial + 1) == HUD_CLOSE) {
			PlayerLoses = true;
			PlayerWins = false;
			Run.Over = false;
		}
		return true;
	}
	bool open = Hud_Driving() && Alive(p) && p.OfferCount > 0;
	if (open) {
		int pick = Poll(p.OfferSerial);
		Logic_Switch_Player_Context(House_Of(p));
		if (pick == HUD_REROLL) {
			Reroll(p);
		} else if (pick >= HUD_BANISH && pick < HUD_BANISH + 4) {
			Banish(p, pick - HUD_BANISH);
		} else if (pick >= 0 && pick < p.OfferCount && Pick_Card(House_Of(p), CARD_ID_BASE + p.Offer[pick])) {
			open = false;
		}
		Hud_Send();
	} else if (Hud_Driving()) {
		int pick = Poll(HUD_POWER_SERIAL);
		if (pick == HUD_POWER) Use_Power(p);
		if (pick == HUD_SHOP) {
			Logic_Switch_Player_Context(House_Of(p));
			Buy_Level(p, Selected_Defence(p));
			Hud_Send();
		}
	}
	if (open) ClockSkip = true;
	return open;
}

/*
** ---------------------------------------------------------------- frame
*/
static void Tick_Blasts(void)
{
	int burns = Run.BurnCount;
	if (burns > 0) {
		COORDINATE hot[ARRAY_SIZE(Run.Burns)];
		memcpy(hot, Run.Burns, sizeof(hot));
		Run.BurnCount = 0;
		for (int i = 0; i < burns; i++) {
			new AnimClass(ANIM_VEH_HIT3, hot[i]);
			Hurt_Ants(hot[i], 2, 40 + 4 * Run.Wave, WARHEAD_FIRE, NULL, 8);		// no source: one burning ant does not set off the next
		}
	}
	int n = Run.BlastCount;
	if (n == 0) return;
	COORDINATE at[ARRAY_SIZE(Run.Blasts)];
	memcpy(at, Run.Blasts, sizeof(at));
	Run.BlastCount = 0;
	BlastFromAcid = BlastFromAnts = true;
	for (int i = 0; i < n; i++) Blast(at[i], 40 + 2 * Run.Wave, WARHEAD_FIRE);
	BlastFromAcid = BlastFromAnts = false;
}

void AI(void)
{
	if (!Active()) return;
	Measure_Clock();
	Tick_Blasts();
	Tick_Economy();
	Tick_Heroes();
	Tick_Waves();
	Tick_Decoy();
	Order_Ants();
	Tick_Last_Line();
	Order_Anti_Air();
	Tick_Breach();
	Tick_Queens();
	Tick_Nests();
	Tick_Captures();
	Tick_Bank();
	Tick_Outposts();
	Tick_Objective();
	Tick_Drafts();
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
	if (!strcmp(cmd, "arrive")) {			// put a jeep at the site
		return Spawn_Unit(UNIT_JEEP, Run.Players[a].House, Run.ObjectiveCell) != NULL;
	}
	if (!strcmp(cmd, "expect_fortress")) return Fortress() == (a != 0);
	if (!strcmp(cmd, "expect_gate")) {		// walls on both posts, every gun of the gate inside, the middle open
		int guns = 0, out_of_place = 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * b = Buildings.Ptr(i);
			if (b->IsInLimbo || !b->House->IsHuman) continue;
			if (!BehindGate[Coord_Cell(b->Coord)]) out_of_place++;
			if (b->Class->PrimaryWeapon != NULL && Cells_Apart(Coord_Cell(b->Coord), Gate_Cell(0, 0)) <= 8) guns++;
		}
		bool walls = Map[Scen.Waypoint[WP_GATE_LEFT]].Overlay == OVERLAY_BRICK_WALL && Map[Scen.Waypoint[WP_GATE_RIGHT]].Overlay == OVERLAY_BRICK_WALL;
		_snprintf(out, size, "guns %d outside %d walls %d", guns, out_of_place, walls);
		return guns >= 4 && out_of_place == 0 && walls;
	}
	if (!strcmp(cmd, "gunsoff")) {			// removes every armed building, so ants can be followed all the way in
		for (int i = Buildings.Count() - 1; i >= 0; i--) { BuildingClass * b = Buildings.Ptr(i); if (b->House->IsHuman && b->Class->PrimaryWeapon != NULL) { b->Limbo(); delete b; } }
		return 1;
	}
	if (!strcmp(cmd, "sealgate")) {
		for (int c = Scen.Waypoint[WP_GATE_LEFT]; c <= Scen.Waypoint[WP_GATE_RIGHT]; c++) {
			ScenarioInit++;
			new OverlayClass(OVERLAY_BRICK_WALL, (CELL)c, Run.Players[0].House);
			ScenarioInit--;
		}
		Map.Zone_Reset(MZONEF_ALL);
		return 1;
	}
	if (!strcmp(cmd, "antsatspawns")) {		// a of them, one at each spawn point in turn
		int n = 0;
		for (int i = 0; i < a; i++) n += Spawn_Ant(ROLE_WARRIOR, Scen.Waypoint[WP_SPAWN + i % WP_SPAWN_COUNT]) != NULL;
		return n;
	}
	if (!strcmp(cmd, "expect_inside") || !strcmp(cmd, "expect_outside") || !strcmp(cmd, "gatelog")) {	// at least a ants on that side; b: queens only
		int in = 0, outside = 0, far_off = 0, queens = 0, n = 0;
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (!Is_Ant(u) || u->IsInLimbo || (b && u->AntRole != ROLE_QUEEN)) continue;
			CELL c = Coord_Cell(u->Coord);
			if (BehindGate[c]) in++; else { outside++; far_off = max(far_off, (int)GateDist[c]); }
			if (n < size - 40 && cmd[0] == 'g' && !BehindGate[c]) n += sprintf(out + n, "%d,%d:%d/m%d ", Cell_X(c), Cell_Y(c), (int)GateDist[c], (int)u->Mission);
		}
		if (cmd[0] == 'g') return 1;
		_snprintf(out, size, "inside %d outside %d farthest %d", in, outside, far_off);
		return (cmd[7] == 'i' ? in : outside) >= a;
	}
	if (!strcmp(cmd, "expect_breach_outside")) {
		if (Run.BreachCell == 0) return 0;
		_snprintf(out, size, "%d,%d, %d steps from the gate", Cell_X(Run.BreachCell), Cell_Y(Run.BreachCell), (int)GateDist[Run.BreachCell]);
		return !BehindGate[Run.BreachCell] && GateDist[Run.BreachCell] >= 0 && GateDist[Run.BreachCell] <= 30;
	}
	if (!strcmp(cmd, "expect_waiting")) return Run.ObjectiveWaiting == (a != 0);
	if (!strcmp(cmd, "antsatsite")) { int n = 0; for (int i = 0; i < b; i++) n += Spawn_Ant(a, Run.ObjectiveCell) != NULL; return n; }
	if (!strcmp(cmd, "expect_targets")) {
		int n = 0;
		for (int i = 0; i < ARRAY_SIZE(Run.ObjectiveTargets); i++) if (Run.ObjectiveTargets[i] != TARGET_NONE && As_Techno(Run.ObjectiveTargets[i]) != NULL) n++;
		_snprintf(out, size, "%d", n);
		return n >= a;
	}
	if (!strcmp(cmd, "objend")) { Run.ObjectiveEnd = Frame; return 1; }
	if (!strcmp(cmd, "breach")) { Run.Wave = max(Run.Wave, 6); Run.NextBreach = Frame; return 1; }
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
		TestWalls = 0;
		for (int c = 0; c < MAP_CELL_TOTAL; c++) if (Map[(CELL)c].Overlay == OVERLAY_BRICK_WALL) TestWalls++;
		return n;
	}
	if (!strcmp(cmd, "expect_walls_broken")) {
		int n = 0;
		for (int c = 0; c < MAP_CELL_TOTAL; c++) if (Map[(CELL)c].Overlay == OVERLAY_BRICK_WALL) n++;
		_snprintf(out, size, "%d walls", n);
		return n < TestWalls;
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
	if (!strcmp(cmd, "base")) {
		HouseClass * h = House_Of(Run.Players[a]);
		int n = 0, harvesters = 0;
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h && !Buildings.Ptr(i)->IsInLimbo) {
			n++;
			char part[40];
			sprintf(part, "%s ", Buildings.Ptr(i)->Class->IniName);
			if (strlen(out) + strlen(part) + 60 < (unsigned)size) strcat(out, part);
		}
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h && *Units.Ptr(i) == UNIT_HARVESTER && !Units.Ptr(i)->IsInLimbo) harvesters++;
		char part[60];
		sprintf(part, "power=%d/%d capacity=%ld harvesters=%d units=%d", h->Power, h->Drain, h->Capacity, harvesters, h->CurUnits);
		strcat(out, part);
		return n;
	}
	if (!strcmp(cmd, "harvester_out")) {			// harvester_out P N: player P's harvester alone at an ant spawn, N ants beside it
		HouseClass * h = House_Of(Run.Players[a]);
		UnitClass * harv = NULL;
		for (int i = 0; i < Units.Count() && harv == NULL; i++) if (Units.Ptr(i)->House == h && *Units.Ptr(i) == UNIT_HARVESTER && !Units.Ptr(i)->IsInLimbo) harv = Units.Ptr(i);
		if (harv == NULL) { _snprintf(out, size, "no harvester"); return 0; }
		CELL c = Pick_Spawn();
		harv->Limbo();
		if (!harv->Unlimbo(Cell_Coord(Map.Nearby_Location(c, SPEED_WHEEL)), DIR_N)) return 0;
		harv->Assign_Mission(MISSION_GUARD);
		TestHarvester = harv->As_Target();
		TestHarvesterHP = harv->Strength;
		int n = 0;
		for (int i = 0; i < b; i++) n += Spawn_Ant(i % 3 == 2 ? ROLE_FIRE : ROLE_WARRIOR, c) != NULL;
		_snprintf(out, size, "ants %d at %d,%d", n, Cell_X(c), Cell_Y(c));
		return n > 0;
	}
	if (!strcmp(cmd, "expect_harvester_safe")) {	// the harvester from harvester_out is unhurt and no ant is after it
		UnitClass * harv = As_Unit(TestHarvester);
		if (harv == NULL || harv->IsInLimbo) { _snprintf(out, size, "harvester gone"); return 0; }
		int after = 0, ants = 0;
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (!Is_Ant(u)) continue;
			ants++;
			if (u->TarCom == TestHarvester || u->NavCom == TestHarvester) after++;
		}
		_snprintf(out, size, "hp %d of %d, ants %d, after it %d", (int)harv->Strength, TestHarvesterHP, ants, after);
		return harv->Strength >= TestHarvesterHP && after == 0;
	}
	if (!strcmp(cmd, "expect_base")) {				// complete base, powered, with a harvester
		HouseClass * h = House_Of(Run.Players[a]);
		int n = 0, harvesters = 0;
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h && !Buildings.Ptr(i)->IsInLimbo) n++;
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House == h && *Units.Ptr(i) == UNIT_HARVESTER && !Units.Ptr(i)->IsInLimbo) harvesters++;
		return n >= b && h->Power >= h->Drain && h->Drain > 0 && harvesters > 0;
	}
	if (!strcmp(cmd, "expect_name")) {
		TechnoClass * hero = As_Techno(Run.Players[a].Hero);
		char const * name = hero != NULL ? Commander_Name(hero) : NULL;
		_snprintf(out, size, "%s", name ? name : "none");
		char want[16];
		sprintf(want, "Level %d", b);
		return name != NULL && strstr(name, want) != NULL;
	}
	if (!strcmp(cmd, "expect_pips")) {
		HouseClass * h = House_Of(Run.Players[a]);
		BuildingClass * y = Construction_Yard(Run.Players[a].House);
		TechnoClass * hero = As_Techno(Run.Players[a].Hero);
		_snprintf(out, size, "yard=%d hero=%d", y ? XP_Pips(y) : -1, hero ? XP_Pips(hero) : -1);
		return h != NULL && y != NULL && hero != NULL && XP_Pips(y) == b && XP_Pips(hero) == b;
	}
	if (!strcmp(cmd, "fakehud")) { TestHud = a != 0; return 1; }
	if (!strcmp(cmd, "hudpick")) { TestPick = a; return 1; }
	if (!strcmp(cmd, "mark")) { TestMark = Frame; return Frame; }
	if (!strcmp(cmd, "expect_frozen")) return (long)Frame == TestMark;
	if (!strcmp(cmd, "expect_moving")) return (long)Frame > TestMark;
	if (!strcmp(cmd, "expect_cards")) {
		int ids[MAX_SIDEBAR_CARDS], n = 0, count = Offered_Cards(House_Of(Run.Players[a]), ids);
		for (int i = 0; i < count; i++) if (ids[i] < CARD_ID_BASE + CARD_REROLL) n++;
		return n == b;
	}
	if (!strcmp(cmd, "clearpending")) { memset(Run.Pending, 0, sizeof(Run.Pending)); return 1; }
	if (!strcmp(cmd, "setup")) { Start_Setup(); return 1; }
	if (!strcmp(cmd, "briefing")) { Start_Briefing(); return 1; }
	if (!strcmp(cmd, "usedrop")) {				// usedrop P N: player P lands their oldest banked drop N cells east of their yard
		HouseClass * h = House_Of(Run.Players[a]);
		CELL home = Home_Cell(Run.Players[a].House);
		h->SuperWeapon[SPC_SONAR_PULSE].Forced_Charge(true);
		return Use_Drop(h, XY_Cell(Cell_X(home) + b, Cell_Y(home)));
	}
	if (!strcmp(cmd, "expect_decoy")) {			// ants within 12 cells of the decoy heading for it, at least a
		int n = 0;
		for (int i = 0; i < Units.Count(); i++) { UnitClass * u = Units.Ptr(i); if (Is_Ant(u) && !u->IsInLimbo && u->NavCom == ::As_Target(Run.DecoyCell)) n++; }
		_snprintf(out, size, "%d heading for it, ends in %ld", n, Run.DecoyEnd - (long)Frame);
		return Run.DecoyEnd > (long)Frame && n >= a;
	}
	if (!strcmp(cmd, "expect_flare")) {			// flares burning, all of them on the decoy
		int n = 0, off = 0;
		for (int i = 0; i < Anims.Count(); i++) {
			AnimClass * f = Anims.Ptr(i);
			if (f == NULL || !(*f == ANIM_LZ_SMOKE)) continue;
			n++;
			if (Coord_Cell(f->Center_Coord()) != Run.DecoyCell) off++;
		}
		_snprintf(out, size, "%d flares, %d off the decoy, ends in %ld", n, off, Run.DecoyEnd - (long)Frame);
		return n == a && off == 0;
	}
	if (!strcmp(cmd, "expect_mines_ready")) {	// every mine is laid, not stuck under construction without a picture
		int n = 0, bad = 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * m = Buildings.Ptr(i);
			if (m->Class->Type != STRUCT_AVMINE || m->IsInLimbo) continue;
			n++;
			if (m->BState == BSTATE_CONSTRUCTION || m->Mission == MISSION_CONSTRUCTION) bad++;
		}
		_snprintf(out, size, "mines=%d building=%d", n, bad);
		return n > 0 && bad == 0;
	}
	if (!strcmp(cmd, "expect_dropcard")) {		// player a's next banked drop shows as card b in the sidebar
		char const * asset = Drop_Asset(House_Of(Run.Players[a]));
		_snprintf(out, size, "%s", asset);
		return !strcmp(asset, Cards[b].Asset);
	}
	if (!strcmp(cmd, "expect_mines")) {			// player a owns at least b mines
		int n = 0;
		for (int i = 0; i < Buildings.Count(); i++) { BuildingClass * m = Buildings.Ptr(i); if (m->Class->Type == STRUCT_AVMINE && m->House->Class->House == Run.Players[a].House && !m->IsInLimbo) n++; }
		_snprintf(out, size, "%d", n);
		return n >= b;
	}
	if (!strcmp(cmd, "expect_demo")) {
		int n = 0;
		for (int i = 0; i < Units.Count(); i++) if (*Units.Ptr(i) == UNIT_DEMOTRUCK && Units.Ptr(i)->House->Class->House == Run.Players[a].House) n++;
		return n == b;
	}
	if (!strcmp(cmd, "expect_rearm")) {			// a: 0 hero, 1 test pillbox; the delay a base of 60 becomes, b
		TechnoClass * t = a == 0 ? As_Techno(Run.Players[0].Hero) : As_Techno(TestDefence);
		int d = t != NULL ? Rearm(t, 60) : -1;
		_snprintf(out, size, "%d", d);
		return d == b;
	}
	if (!strcmp(cmd, "herohp")) { TechnoClass * t = As_Techno(Run.Players[0].Hero); if (t) t->Strength = max(1, t->Techno_Type_Class()->MaxStrength * a / 100); return t != NULL; }
	if (!strcmp(cmd, "yardhp")) { BuildingClass * y = Construction_Yard(Run.Players[0].House); if (y) y->Strength = max(1, y->Class->MaxStrength * a / 100); return y != NULL; }
	if (!strcmp(cmd, "tesla")) return Spawn_Building(STRUCT_TESLA, Run.Players[0].House, XY_Cell(Cell_X(Home_Cell(Run.Players[0].House)) - 6, Cell_Y(Home_Cell(Run.Players[0].House)))) != NULL;
	if (!strcmp(cmd, "expect_interest")) {
		HouseClass * h = House_Of(Run.Players[0]);
		long before = h->Available_Money();
		Pay_Interest();
		long gain = h->Available_Money() - before;
		_snprintf(out, size, "+%ld of %ld", gain, before);
		return gain == (a ? min(1500L, before * 5 / 100) : 0);
	}
	if (!strcmp(cmd, "expect_coils")) { for (int i = 0; i < Buildings.Count(); i++) { BuildingClass * t = Buildings.Ptr(i); if (t->Class->Type == STRUCT_TESLA && t->House->Class->House == Run.Players[0].House) return Coils_Overcharged(t) == (a != 0); } return Coils_Overcharged(NULL) == (a != 0); }
	if (!strcmp(cmd, "expect_walldmg")) {		// damage 100 from an ant to a wall of player 0 becomes a
		CELL home = Home_Cell(Run.Players[0].House);
		UnitClass * ant = NULL;
		for (int i = 0; i < Units.Count() && ant == NULL; i++) if (Is_Ant(Units.Ptr(i)) && !Units.Ptr(i)->IsInLimbo) ant = Units.Ptr(i);
		HousesType was = Map[home].Owner;
		Map[home].Owner = Run.Players[0].House;
		int d = ant != NULL ? Wall_Damage(home, 100, ant) : -1;
		Map[home].Owner = was;
		_snprintf(out, size, "%d", d);
		return d == a;
	}
	if (!strcmp(cmd, "expect_bane")) {			// damage 100 dealt by player 0's Commander to a nest building scales to a
		TechnoClass * hero = As_Techno(Run.Players[0].Hero);
		BuildingClass * nest = NULL;
		for (int i = 0; i < MAX_NESTS && nest == NULL; i++) if (Run.Nests[i].Level > 0) nest = As_Building(Run.Nests[i].Target);
		static TARGET stand_in = TARGET_NONE;		// the stand-in map has no nest sites: a larva building of the ants' stands in
		if (nest == NULL) nest = As_Building(stand_in);
		if (nest == NULL) { CELL home = Home_Cell(Run.Players[0].House); nest = Spawn_Building(STRUCT_LARVA1, ANT_HOUSE, XY_Cell(Cell_X(home) + 12, Cell_Y(home))); if (nest != NULL) stand_in = nest->As_Target(); }
		if (hero == NULL || nest == NULL) { _snprintf(out, size, "no hero or nest"); return 0; }
		int stacks = Run.Players[0].Stacks[CARD_BANE];
		Run.Players[0].Stacks[CARD_BANE] = 0;
		int base = Scale_Damage(nest, 1000, WARHEAD_HE, hero);
		Run.Players[0].Stacks[CARD_BANE] = stacks;
		int d = Scale_Damage(nest, 1000, WARHEAD_HE, hero);
		int pct = base > 0 ? d * 100 / base : -1;
		_snprintf(out, size, "%d%% (%d of %d)", pct, d, base);
		return pct == a;
	}
	if (!strcmp(cmd, "expect_wide")) { _snprintf(out, size, "count %d big %d", Run.Players[0].OfferCount, Run.Players[0].BigDrafts); return Run.Players[0].OfferCount == a && Run.Players[0].BigDrafts == b; }
	if (!strcmp(cmd, "interest")) { Pay_Interest(); return 1; }
	if (!strcmp(cmd, "expect_vets")) {			// a unit of player 0 put out of a factory is a veteran (a=1) or not
		UnitClass * u = Spawn_Unit(UNIT_MTANK, Run.Players[0].House, Home_Cell(Run.Players[0].House));
		if (u == NULL) return 0;
		On_Exit(u);
		_snprintf(out, size, "firepower %d", (int)(u->FirepowerBias * 100));
		return (u->FirepowerBias == Ratio(125, 100)) == (a != 0);
	}
	if (!strcmp(cmd, "defence")) {				// defence P N: a pillbox for player P, N cells east of their yard, selected by them alone
		HouseClass * h = House_Of(Run.Players[a]);
		CELL at = Home_Cell(Run.Players[a].House);
		BuildingClass * built = NULL;
		for (int r = 0; r < 10 && built == NULL; r++) for (int dy = -r; dy <= r && built == NULL; dy++) {
			BuildingClass * nb = new BuildingClass(STRUCT_PILLBOX, h->Class->House);
			if (nb == NULL) return 0;
			if (nb->Unlimbo(Cell_Coord(XY_Cell(Cell_X(at) + b + r, Cell_Y(at) + dy)))) built = nb;
			else delete nb;
		}
		if (built == NULL) return 0;
		TestDefence = built->As_Target();
		HouseClass * was = PlayerPtr;
		PlayerPtr = h;
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House == h && Buildings.Ptr(i)->Is_Selected_By_Player(h)) Buildings.Ptr(i)->Unselect();
		built->Select();
		PlayerPtr = was;
		return Selected_Defence(Run.Players[a]) == built;
	}
	if (!strcmp(cmd, "shop")) { TestPick = HUD_SHOP + a; return 1; }
	if (!strcmp(cmd, "buydef")) return Pick_Card(House_Of(Run.Players[a]), CARD_ID_BASE + CARD_DEFENCE);
	if (!strcmp(cmd, "expect_defcard")) {		// whether player a is offered the sidebar card
		int ids[MAX_SIDEBAR_CARDS], n = Offered_Cards(House_Of(Run.Players[a]), ids), has = 0;
		for (int i = 0; i < n; i++) has |= ids[i] == CARD_ID_BASE + CARD_DEFENCE;
		return has == b;
	}
	if (!strcmp(cmd, "expect_deflevel")) {		// a: level of the test pillbox, with its delay between shots and the damage it deals
		BuildingClass * bb = As_Building(TestDefence);
		int lv = bb ? Defence_Level(bb) : -1, rd = bb ? Rearm(bb, 30) : -1, dd = bb ? Defence_Damage(bb, 100) : -1;
		_snprintf(out, size, "level %d rearm %d damage %d money %ld", lv, rd, dd, bb ? bb->House->Available_Money() : -1L);
		return lv == a && rd == (lv >= 2 ? 20 : 30) && dd == (lv >= 3 ? 150 : 100);
	}
	if (!strcmp(cmd, "expect_shop")) {
		HudView sv; memset(&sv, 0, sizeof(sv));
		BuildingClass * bb = As_Building(TestDefence);
		if (bb != NULL) Fill_Defence_Shop(sv, bb);
		_snprintf(out, size, "%s | %s | %s $%d", sv.ShopTitle, sv.ShopNote, sv.ShopItem[0], sv.ShopCost[0]);
		return sv.ShopCount > 0;
	}
	if (!strcmp(cmd, "expect_briefing")) return Run.Players[a].OfferKind == OFFER_BRIEFING && Run.Players[a].OfferCount > 0;
	if (!strcmp(cmd, "expect_lull_after")) return Run.PhaseEnd >= TestMark + FIRST_LULL_SECONDS * Second;
	if (!strcmp(cmd, "theme")) { Run.NextTheme = a; return 1; }
	if (!strcmp(cmd, "plan")) { Plan_Next_Wave(); return Run.NextTheme; }
	if (!strcmp(cmd, "pending")) return Run.Pending[a];
	if (!strcmp(cmd, "expect_pending_only")) { int total = Pending_Total(); return total > 0 && Run.Pending[a] == total; }
	if (!strcmp(cmd, "difficulty")) { Set_Difficulty(CARD_DIFF_RECRUIT + a); return Run.Difficulty; }
	if (!strcmp(cmd, "expect_difficulty")) return Run.Difficulty == a;
	if (!strcmp(cmd, "expect_daily")) return (Run.DailySeed != 0) == (a != 0);
	if (!strcmp(cmd, "expect_commander")) {
		InfantryClass * n = As_Infantry(Run.Players[a].Hero);
		return Run.Players[a].Commander == b && n != NULL && n->Class->Type == CommanderInfantry[b];
	}
	if (!strcmp(cmd, "power")) { HouseClass * h = House_Of(Run.Players[a]); h->Power = b; h->Drain = 100; return h->Power_Fraction() * 100; }
	if (!strcmp(cmd, "usepower")) return Use_Power(Run.Players[a]);
	if (!strcmp(cmd, "expect_power")) return Power_Is_Ready(Run.Players[a]) == (b != 0);
	if (!strcmp(cmd, "antsathero")) {
		TechnoClass * hero = As_Techno(Run.Players[0].Hero);
		int n = 0;
		for (int i = 0; hero != NULL && i < b; i++) n += Spawn_Ant(a, Coord_Cell(hero->Coord)) != NULL;
		return n;
	}
	if (!strcmp(cmd, "hurthero")) { TechnoClass * hero = As_Techno(Run.Players[a].Hero); int d = b; if (hero != NULL) hero->Take_Damage(d, 0, WARHEAD_HE, NULL); return hero != NULL ? hero->Strength : 0; }
	if (!strcmp(cmd, "hurtyard")) { BuildingClass * y = Construction_Yard(Run.Players[a].House); if (y != NULL) y->Strength = b; return y != NULL; }
	if (!strcmp(cmd, "expect_yard_strength")) { BuildingClass * y = Construction_Yard(Run.Players[0].House); _snprintf(out, size, "%d", y ? y->Strength : 0); return y != NULL && y->Strength >= a; }
	if (!strcmp(cmd, "expect_iron")) { TechnoClass * hero = As_Techno(Run.Players[a].Hero); return hero != NULL && (hero->IronCurtainCountDown != 0) == (b != 0); }
	if (!strcmp(cmd, "stack")) { Run.Players[0].Stacks[a] += b; return Run.Players[0].Stacks[a]; }
	if (!strcmp(cmd, "weight")) return Card_Weight(Run.Players[0], a, b != 0);
	if (!strcmp(cmd, "expect_weight")) return (Card_Weight(Run.Players[0], a, false) > 0) == (b != 0);
	if (!strcmp(cmd, "reroll")) return Reroll(Run.Players[a]);
	if (!strcmp(cmd, "banish")) { int c = Run.Players[0].Offer[a]; bool ok = Banish(Run.Players[0], a); _snprintf(out, size, "card %d", c); return ok && Run.Players[0].Banished[c] && Card_Weight(Run.Players[0], c, false) == 0; }
	if (!strcmp(cmd, "expect_banish")) { int c = Run.Players[0].Offer[a]; return Banish(Run.Players[0], a) && Card_Weight(Run.Players[0], c, false) == 0 && Run.Players[0].OfferCount == 3; }
	if (!strcmp(cmd, "expect_reroll")) return Reroll(Run.Players[0]) == (a != 0);
	if (!strcmp(cmd, "nest")) return Spawn_Nest();
	if (!strcmp(cmd, "expect_nests")) { int n = 0; for (int i = 0; i < MAX_NESTS; i++) n += Run.Nests[i].Level > 0; _snprintf(out, size, "%d", n); return n == a; }
	if (!strcmp(cmd, "expect_nest_level")) { _snprintf(out, size, "%d", Run.Nests[a].Level); return Run.Nests[a].Level == b; }
	if (!strcmp(cmd, "nestwave")) { Run.Wave = a; Nests_At_Wave(); return 1; }
	if (!strcmp(cmd, "expect_guards")) { int n = 0; for (int i = 0; i < Units.Count(); i++) n += Is_Ant(Units.Ptr(i)) && Units.Ptr(i)->AntNest == a + 1; _snprintf(out, size, "%d", n); return n >= b; }
	if (!strcmp(cmd, "expect_guards_home")) {
		int worst = 0;
		for (int i = 0; i < Units.Count(); i++) if (Is_Ant(Units.Ptr(i)) && Units.Ptr(i)->AntNest == a + 1) worst = max(worst, Cells_Apart(Coord_Cell(Units.Ptr(i)->Coord), Run.Nests[a].Cell));
		_snprintf(out, size, "%d", worst);
		return worst <= b;
	}
	if (!strcmp(cmd, "expect_raiders")) { int n = 0; for (int i = 0; i < Units.Count(); i++) n += Is_Ant(Units.Ptr(i)) && Units.Ptr(i)->AntNest == NEST_RAIDER; _snprintf(out, size, "%d", n); return n >= a; }
	if (!strcmp(cmd, "expect_wave_ants")) { _snprintf(out, size, "%d", Wave_Ants()); return Wave_Ants() == a; }
	if (!strcmp(cmd, "expect_phase")) { _snprintf(out, size, "%d", Run.Phase); return Run.Phase == a; }
	if (!strcmp(cmd, "killwave")) {			// every wave ant, waiting ones too, but no nest ant
		memset(Run.Pending, 0, sizeof(Run.Pending));
		for (int i = Units.Count() - 1; i >= 0; i--) if (Is_Ant(Units.Ptr(i)) && Units.Ptr(i)->AntNest == 0) delete Units.Ptr(i);
		return 1;
	}
	if (!strcmp(cmd, "nestflood")) { int n = 0; for (int i = 0; i < 200; i++) n += Nest_Ant(Run.Nests[a], ROLE_WARRIOR, NEST_RAIDER) != NULL; _snprintf(out, size, "%d", n); return n; }
	if (!strcmp(cmd, "expect_nest_ants_max")) { _snprintf(out, size, "%d", Live_Ants() - Wave_Ants()); return Live_Ants() - Wave_Ants() <= a; }
	if (!strcmp(cmd, "heli")) {			// type a, hovering b cells east of nest 0
		AircraftClass * h = new AircraftClass((AircraftType)a, Run.Players[0].House);
		h->Height = AircraftClass::FLIGHT_LEVEL;
		ScenarioInit++;
		bool ok = h->Unlimbo(Cell_Coord(XY_Cell(Cell_X(Run.Nests[0].Cell) + b, Cell_Y(Run.Nests[0].Cell))), DIR_N);
		ScenarioInit--;
		h->Height = AircraftClass::FLIGHT_LEVEL;
		h->Assign_Target(Run.Nests[0].Target);
		h->Assign_Mission(MISSION_ATTACK);
		TestAir = h->As_Target();
		return ok;
	}
	if (!strcmp(cmd, "expect_air_misses")) {		// out of 1000 shots
		int n = 0;
		for (int i = 0; i < 1000; i++) n += Air_Shot_Misses();
		_snprintf(out, size, "%d", n);
		return n >= a && n <= b;
	}
	if (!strcmp(cmd, "antsatnest")) { int n = 0; for (int i = 0; i < b; i++) n += Spawn_Ant(a, Run.Nests[0].Cell) != NULL; return n; }
	if (!strcmp(cmd, "expect_air_hurt")) {		// a = 1 hurt or dead, 0 untouched
		AircraftClass * h = As_Aircraft(TestAir);
		bool hurt = h == NULL || h->Strength < h->Class->MaxStrength;
		int n = 0, held = 0, fire = -1, near_by = 9999;
		for (int i = 0; i < Units.Count(); i++) {
			UnitClass * u = Units.Ptr(i);
			if (!Is_Ant(u) || u->AntRole != ROLE_FIRE) continue;
			n++;
			if (h == NULL) continue;
			held += u->TarCom == TestAir;
			if (u->Distance(h) < near_by) { near_by = u->Distance(h); fire = u->Can_Fire(TestAir, 1); }
		}
		_snprintf(out, size, "hp=%d height=%d ants=%d held=%d nearest=%d fire=%d bullets=%d", h == NULL ? -1 : h->Strength, h == NULL ? -1 : h->Height, n, held, near_by, fire, Bullets.Count());
		return hurt == (a != 0);
	}
	if (!strcmp(cmd, "nestlevel")) { Build_Nest(Run.Nests[a], Run.Nests[a].Level, Run.Nests[a].Cell); Run.Nests[a].Level = b; Run.Nests[a].RaidFrame = Frame + 15 * Second; return 1; }
	if (!strcmp(cmd, "hurtnest")) { TechnoClass * n = As_Techno(Run.Nests[a].Target); int d = b; if (n != NULL) n->Take_Damage(d, 0, WARHEAD_HE, NULL, true); return n != NULL; }
	if (!strcmp(cmd, "jeepatnest")) return Spawn_Unit(UNIT_JEEP, Run.Players[0].House, Run.Nests[a].Cell) != NULL;
	if (!strcmp(cmd, "expect_hunting")) {		// ants attacking something near nest a
		int n = 0;
		for (int i = 0; i < Units.Count(); i++) { UnitClass * u = Units.Ptr(i); TechnoClass * at = Is_Ant(u) ? As_Techno(u->TarCom) : NULL; if (at != NULL && at->House->IsHuman && Cells_Apart(Coord_Cell(at->Coord), Run.Nests[a].Cell) < 15) n++; }
		_snprintf(out, size, "%d", n);
		return n >= b;
	}
	if (!strcmp(cmd, "expect_rare")) return Run.Players[0].QueuedRare + (Run.Players[0].OfferCount > 0 && Run.Players[0].OfferRare) >= a;
	if (!strcmp(cmd, "killnest")) { TechnoClass * n = As_Techno(Run.Nests[a].Target); int d = 30000; if (n != NULL) n->Take_Damage(d, 0, WARHEAD_HE, NULL, true); return n != NULL; }
	if (!strcmp(cmd, "expect_outposts")) { int n = 0; for (int i = 0; i < MAX_OUTPOSTS; i++) n += Run.Outposts[i].Target != TARGET_NONE; _snprintf(out, size, "%d", n); return n == a; }
	if (!strcmp(cmd, "gotopost")) return Spawn_Unit(UNIT_JEEP, Run.Players[0].House, Run.Outposts[a].Cell) != NULL;
	if (!strcmp(cmd, "antstopost")) { int n = 0; for (int i = 0; i < b; i++) n += Spawn_Ant(ROLE_WARRIOR, Run.Outposts[a].Cell) != NULL; return n; }
	if (!strcmp(cmd, "clearposts")) { for (int i = Units.Count() - 1; i >= 0; i--) if (*Units.Ptr(i) == UNIT_JEEP) delete Units.Ptr(i); return 1; }
	if (!strcmp(cmd, "expect_owner")) return Run.Outposts[a].Owner == b;
	if (!strcmp(cmd, "queenkind")) { Run.QueenKind = a; return 1; }
	if (!strcmp(cmd, "expect_kills")) { _snprintf(out, size, "%d", Run.Kills); return Run.Kills >= a; }
	if (!strcmp(cmd, "expect_over")) return Run.Over == (a != 0);
	if (!strcmp(cmd, "expect_best")) { _snprintf(out, size, "%d", Profile_Best_Wave()); return Profile_Best_Wave() >= a; }
	if (!strcmp(cmd, "expect_scores")) { RunScore top[PROFILE_TOP]; int n = Profile_Top("Veteran", top); _snprintf(out, size, "%d, first wave %d", n, n ? top[0].Wave : 0); return n == a && (n == 0 || top[0].Wave == b); }
	if (!strcmp(cmd, "offer")) { _snprintf(out, size, "%d %d %d", Run.Players[a].Offer[0], Run.Players[a].Offer[1], Run.Players[a].Offer[2]); return Run.Players[a].OfferCount; }
	if (!strcmp(cmd, "expect_ruins")) { int n = 0; for (int i = 0; i < MAX_RUINS; i++) n += Run.Ruins[i] != TARGET_NONE && As_Building(Run.Ruins[i]) != NULL; _snprintf(out, size, "%d", n); return n == a; }
	if (!strcmp(cmd, "bombruins")) { for (int i = 0; i < MAX_RUINS; i++) { TechnoClass * b = As_Techno(Run.Ruins[i]); int d = 5000; if (b != NULL) b->Take_Damage(d, 0, WARHEAD_HE, NULL); } return 1; }
	if (!strcmp(cmd, "engineer")) {			// send an engineer into ruin a (b=0), outpost a (b=1) or the objective (b=2) through the real order
		TARGET target = b == 0 ? Run.Ruins[a] : (b == 1 ? Run.Outposts[a].Target : Run.ObjectiveTargets[0]);
		BuildingClass * to = As_Building(target);
		if (to == NULL) return 0;
		InfantryClass * e = Spawn_Infantry(INFANTRY_RENOVATOR, Run.Players[0].House, Coord_Cell(Adjacent_Cell(to->Center_Coord(), FACING_S)));
		if (e == NULL) return 0;
		Logic_Switch_Player_Context(House_Of(Run.Players[0]));
		ActionType action = e->What_Action(to);
		_snprintf(out, size, "action %d", action);
		e->Assign_Mission(MISSION_CAPTURE);
		e->Assign_Target(target);
		e->Assign_Destination(target);
		return action == ACTION_GREPAIR;
	}
	if (!strcmp(cmd, "expect_neutral_peace")) {
		HouseClass * n = HouseClass::As_Pointer(HOUSE_NEUTRAL);
		return n != NULL && n->Is_Ally(Run.Players[0].House) && n->Is_Ally(ANT_HOUSE) && HouseClass::As_Pointer(ANT_HOUSE)->Is_Ally(HOUSE_NEUTRAL);
	}
	if (!strcmp(cmd, "ruininfo")) {
		for (int i = 0; i < MAX_RUINS; i++) {
			BuildingClass * b = As_Building(Run.Ruins[i]);
			char part[80];
			if (b == NULL) continue;
			sprintf(part, "%s@%d,%d h%d s%d rep%d; ", b->Class->IniName, Cell_X(Coord_Cell(b->Coord)), Cell_Y(Coord_Cell(b->Coord)), b->House->Class->House, b->Strength, b->Class->IsRepairable);
			if (strlen(out) + strlen(part) < (unsigned)size) strcat(out, part);
		}
		for (int i = 0; i < Infantry.Count(); i++) {
			InfantryClass * n = Infantry.Ptr(i);
			char part[80];
			if (*n != INFANTRY_RENOVATOR) continue;
			sprintf(part, "ENG %d,%d m%d nav%lx tar%lx; ", Cell_X(Coord_Cell(n->Coord)), Cell_Y(Coord_Cell(n->Coord)), n->Mission, n->NavCom, n->TarCom);
			if (strlen(out) + strlen(part) < (unsigned)size) strcat(out, part);
		}
		return 1;
	}
	if (!strcmp(cmd, "expect_owned_near")) {		// player buildings within a cells of the ruins
		int n = 0;
		for (int i = 0; i < Buildings.Count(); i++) if (Buildings.Ptr(i)->House->IsHuman && !Buildings.Ptr(i)->IsInLimbo && Cells_Apart(Coord_Cell(Buildings.Ptr(i)->Coord), Run.RuinCell) <= a) n++;
		_snprintf(out, size, "%d", n);
		return n == b;
	}
	if (!strcmp(cmd, "expect_bank")) { _snprintf(out, size, "%d", Run.Players[0].Bank[a]); return Run.Players[0].Bank[a] == b; }
	if (!strcmp(cmd, "expect_super")) { return House_Of(Run.Players[0])->SuperWeapon[a].Is_Ready() == (b != 0); }
	if (!strcmp(cmd, "firesuper")) {			// through the engine's own placement code
		HouseClass * h = House_Of(Run.Players[0]);
		Logic_Switch_Player_Context(h);
		CELL home = Home_Cell(Run.Players[0].House);
		return h->Place_Special_Blast((SpecialWeaponType)a, Map.Nearby_Location(XY_Cell(Cell_X(home) + 8, Cell_Y(home)), SPEED_TRACK));
	}
	if (!strcmp(cmd, "expect_units")) { HouseClass * h = House_Of(Run.Players[0]); _snprintf(out, size, "%d", h->CurUnits); return (int)h->CurUnits >= a; }
	if (!strcmp(cmd, "expect_sapper_tesla")) {		// a Sapper takes half of what a warrior does from Tesla
		UnitClass * u = NULL;
		for (int i = 0; i < Units.Count(); i++) if (Is_Ant(Units.Ptr(i))) u = Units.Ptr(i);
		if (u == NULL) return 0;
		u->ArmorBias = 1;
		u->AntRole = ROLE_WARRIOR; int w = Scale_Damage(u, 100, WARHEAD_TESLA);
		u->AntRole = ROLE_SAPPER; int s = Scale_Damage(u, 100, WARHEAD_TESLA);
		_snprintf(out, size, "warrior %d sapper %d", w, s);
		return s * 2 == w;
	}
	if (!strcmp(cmd, "expect_state_fits")) { _snprintf(out, size, "%d bytes", (int)sizeof(Run)); return sizeof(Run) <= 4000; }
	if (!strcmp(cmd, "expect_ended"))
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
