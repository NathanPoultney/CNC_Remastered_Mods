/*
** Mercenary: Playground of Tiberium (working folder name Commando Ops): controls test.
**
** The player owns only a Commando. The overlay (OpsHud.dll) reads W A S D, Shift and the mouse; this file moves the
** Commando a little every frame without the game's path finding, fires tracer rounds toward the cursor, keeps the
** camera on him, and limits what he sees to what walls, buildings and trees leave in plain view.
**
** The game never tells the mod where the cursor is. The camera is kept centred on the Commando, so the direction from
** the middle of the game window to the cursor is the direction he fires in. A round flies in that direction until it
** hits something or runs out of range, as in any top-down shooter, so the zoom never matters.
*/
#include "../FUNCTION.H"
#include "../DLLInterface.h"
#include <math.h>
#include "ops.h"
#include "../../hud/ops_api.h"

void On_Ping(const HouseClass * player_ptr, COORDINATE coord);

namespace Ops {

static int const Second = TICKS_PER_SECOND;
enum { FLAME_VEHICLE_DAMAGE = 120, FLAME_BUILDING_DAMAGE = 150 };	// a flamethrower blast on a vehicle, a building (a soldier just burns)
enum { SIGHT_LOS, SIGHT_EXPLORED, SIGHT_OFF, SIGHT_MODES };
static char const * const SightName[SIGHT_MODES] = {"line of sight", "explored stays open", "off"};

// Tunable from the map's [CommandoOps] section.
static struct Tuning {
	int Speed, RunSpeed;		// leptons a frame (256 to a cell)
	int ProneSpeed;				// crawling, leptons a frame
	int RideSpeed;				// percent of each vehicle's own speed in the original game
	int Accel, Brake;			// percent of the gap to the wanted speed closed each frame: speeding up, slowing down
	int Rate;					// frames between shots
	int Damage, Range;			// per shot; leptons
	int Spread;					// largest random turn of a shot, in 1/256ths of a circle
	int HitNear, HitFar;		// percent chance to hit a soldier or vehicle at 2 cells and at full range
	int HitMoving;				// percent off while the Commando is moving
	int Sight;					// cells
	int Armour;					// percent of damage the Commando takes
	int Grenades;				// carried at the start and after each respawn
	int GrenadeRange;			// leptons, with the cursor at the window's edge
	int GrenadeDamage, GrenadeRate;
	int Cash, Bounty;			// starting cash; paid per enemy killed
	int BuildingBounty;			// the war: paid per enemy building destroyed
	int CameraBox;				// smooth camera: leptons off its target it may sit without moving
	int CameraLerp, CameraLead;	// percent of the gap closed each frame; frames of his motion it looks ahead
	int Regen;					// health the Commando gets back a second
	int Health;					// the Commando's full health
	int Officers;				// the war: enemy officers to kill, besides their general
	int PatrolEvery, PatrolCap;	// frames between patrols leaving each base; most patrol soldiers out per side
	int SlowMo;					// slow motion runs the game this many times slower
	int Obelisk;				// percent of the Commando's damage an obelisk's laser does to him
	int Radar;					// 1: the radar map shows from the start, with no communications centre
	int RefillEvery, RetakeEvery;	// the war: frames between garrisons getting a soldier back; between squads sent to take cleared places
} Tune;

/*
** The Commando's guns. Each hits at its best ('Near' percent) out to 'NearRange', then a little less with every step
** further, down to 'Far' percent at full 'Range'. Firing on the move costs 'Moving' percent. Rate is frames between
** shots (15 a second). The pistol's numbers can be tuned from the map ([CommandoOps] Rate, Damage, Range, HitNear,
** HitFar, HitMoving).
*/
struct Gun {
	char const * Name;
	int Rate, Damage, Range, NearRange;
	int Near, Far, Moving;
	VocType Sound;
};
enum { GUN_PISTOL, GUN_SMG, GUN_RIFLE, GUN_SNIPER, GUN_ROCKET, GUN_FLAME, GUN_COUNT };
static Gun Guns[GUN_COUNT] = {
	//	name				rate	damage	range	near	near%	far%	moving	sound
	{"Pistol",			15,		30,		0x0900,	0x0200,	97,		70,		10,		VOC_RIFLE},
	{"SMG",				4,		12,		0x0700,	0x0180,	88,		50,		6,		VOC_MGUN11},
	{"Assault rifle",	8,		25,		0x0A00,	0x0300,	95,		72,		12,		VOC_MGUN2},
	{"Sniper rifle",	30,		110,	0x0C00,	0x0500,	99,		92,		30,		VOC_SNIPER},
	{"Rocket launcher",	40,		100,		0x0A00,	0x0A00,	99,		99,		0,		VOC_ROCKET1},	// a homing rocket: vehicles and aircraft
	{"Flamethrower",	12,		0,		0x0280,	0x0280,	100,	100,	0,		VOC_FLAMER1},	// short reach; burns everything in front of him
};
static int CurGun = GUN_PISTOL;
static int Owned = (1 << GUN_COUNT) - 1;		// guns that can be picked: all in the arena; in the war, what was bought
static int ArmourPoints;						// body armour: soaks half of each hit until used up
static int PrevKeys, Pressed;					// keys held last frame; keys pressed this frame
static bool FireLatch;							// air support was just called: no shooting until the button is let go
static Gun const & Held_Gun(void) { return Guns[CurGun]; }

static bool Enabled, Started;
static InfantryClass * Hero;
static int EnemyShots, EnemyMisses;
static int LastChance;			// the last hit roll's odds, for the tests
static TARGET HeroTarget = TARGET_NONE;		// safe to compare even after he is gone
static TARGET RideTarget = TARGET_NONE;		// the vehicle he is in: he is off the map meanwhile
static bool Campaign;							// the war map: two sides, pick one at the start
static int Earned, ContractsDone;				// the war's score, for the end screen
static long StartFrame;
static void Noise(COORDINATE at, int cells);	// react.inl: loud things draw the enemy
static void Gun_Noise(COORDINATE at, int cells);
static void React_Start(void);					// react.inl: standing and the most wanted, at the side choice
static void Change_Standing(int by);
static void Forgive(HouseClass * p);
static long RespawnAt;
static int LastHp;								// health last frame: hurt since stops the healing a while
static long HurtAt = -1000;
static CELL StartCell;
static char EnemyList[512], BuildingList[512];
static unsigned long RollState = 1;

static OpsInput Input;
static int SeenToggles[OPS_TOGGLES];
static bool ToggleSynced;
enum { CAMERA_TIGHT, CAMERA_SMOOTH, CAMERA_FREE, CAMERA_MODES };
static char const * const CameraName[CAMERA_MODES] = {"follows tightly", "follows smoothly", "free"};
static int CameraMode = CAMERA_SMOOTH;
static COORDINATE CameraAt;			// smooth mode: where the camera was last put
static long CameraSent;
static int SightMode = SIGHT_LOS;
static long NextShot, LastShot = -1000;
static int Kills, Shots, Hits, Misses, Clicks;
static int Grenades, Thrown, PaidKills, PaidBuildings;
static long NextGrenade;
static bool MouseFree;
// While a fire button is held the overlay sends the game quick clicks at the cursor; the game says where on the map
// each one landed. That is the exact aim, wherever the camera is. Without them, aim from the window centre.
static COORDINATE ClickAt;
static long ClickFrame = -1000;
static void Barrage_Reset(void);			// vehicle.inl
static long FlareUntil, FlareReady;		// vehicle.inl: flares burning until, ready again at
static int Decoyed;						// missiles flares drew off, for the tests
static int RepairPct = -1;				// the ride's health while a repair pad mends it; -1 when not
static TARGET TestVictim = TARGET_NONE;
static BulletClass * Watched;				// tests: the ride's last shot, followed until it goes off
static COORDINATE WatchedLast, LastImpact;		// tests: the soldier put_soldier placed
static bool ViewChosen;					// the start: fog of war or the whole map picked
static bool AimLearned;					// the last aim came from the learned view: the cursor's own spot
static int ViewK16;					// leptons a pixel, in 1/16ths; 0 until learned
static bool ViewAnchored;
// A clock in real time, in game frames' worth (15 a second) however fast the game runs: countdowns the player reads.
static long Clock;
static unsigned long ClockTick, ClockMs;
static bool ClicksSeen;
static DirType AimDir;
static COORDINATE LastCamera;
static bool Moving;
static bool Prone;					// C: lying down; steadier aim, a slow crawl
static int HeroVX, HeroVY;			// the Commando's speed, 1/16ths of a lepton a frame: eases up and down

#ifdef OPS_TEST
static bool TestFollow, TestSure;				// test builds: aim stays on TestVictim, TestFollowY below his middle; no roll misses
static int TestFollowY;
static int TestKeys, TestAimX, TestAimY;		// test builds: keys and a map offset to aim at
#endif

static Ops_Update_Proc HudUpdate;
static Ops_Input_Proc HudInput;
static Ops_Alive_Proc HudAlive;
static Ops_End_Proc HudEnd;
static bool HudTried;

static int Roll(int lo, int hi)
{
	RollState ^= RollState << 13; RollState ^= RollState >> 17; RollState ^= RollState << 5;
	return hi <= lo ? lo : lo + (int)(RollState % (unsigned long)(hi - lo + 1));
}

bool Active(void) { return Enabled; }

static int Ini_Int(char const * ini, char const * key, int value)
{
	return WWGetPrivateProfileInt("CommandoOps", key, value, (char *)ini);
}

static void Read_World(char const * ini);
static void Reset_World(void);

void Read_Scenario(char const * ini_buffer)
{
	Reset_World();
	Started = false;
	Hero = NULL;
	HeroTarget = TARGET_NONE;
	EnemyShots = EnemyMisses = 0;
	ToggleSynced = false;
	RespawnAt = 0;
	LastHp = 0;
	HurtAt = -1000;
	Kills = Shots = Hits = Misses = Clicks = 0;
	Grenades = Thrown = PaidKills = PaidBuildings = 0;
	NextGrenade = 0;
	MouseFree = false;
	ClickAt = 0;
	ClickFrame = -1000;
	Clock = 0; ClockTick = 0; ClockMs = 0;
	FlareUntil = FlareReady = 0; Decoyed = 0;
	Barrage_Reset();
	ClicksSeen = false;
	ViewK16 = 0; ViewAnchored = false;
	CameraAt = 0;
	CameraSent = 0;
	CurGun = GUN_PISTOL;
	LastCamera = 0;
	RollState = timeGetTime() | 1;
#ifdef OPS_TEST
	if (const char * fixed = getenv("OPS_SEED")) RollState = strtoul(fixed, NULL, 10) | 1;
	for (int i = 0; i < 16; i++) Roll(0, 1);		// a small seed starts with small numbers
	TestKeys = TestAimX = TestAimY = TestFollowY = 0;
	TestFollow = TestSure = false;
#endif
	char value[16] = "";
	if (ini_buffer != NULL) WWGetPrivateProfileString("CommandoOps", "Version", "", value, sizeof(value), (char *)ini_buffer);
	Enabled = GameToPlay == GAME_GLYPHX_MULTIPLAYER && value[0] != 0;
	if (Enabled) {
		Tune.Speed = Ini_Int(ini_buffer, "Speed", 16);
		Tune.RunSpeed = Ini_Int(ini_buffer, "RunSpeed", 26);
		Tune.ProneSpeed = max(1, Ini_Int(ini_buffer, "ProneSpeed", 5));
		Tune.Accel = max(5, min(100, Ini_Int(ini_buffer, "Accel", 30)));
		Tune.Brake = max(5, min(100, Ini_Int(ini_buffer, "Brake", 40)));
		Tune.RideSpeed = max(10, Ini_Int(ini_buffer, "RideSpeed", 100));
		Tune.Rate = Ini_Int(ini_buffer, "Rate", Second);
		Tune.Damage = Ini_Int(ini_buffer, "Damage", 30);
		Tune.Range = Ini_Int(ini_buffer, "Range", 0x0900);
		Tune.Spread = Ini_Int(ini_buffer, "Spread", 0);
		Tune.HitNear = Ini_Int(ini_buffer, "HitNear", 97);
		Tune.HitFar = Ini_Int(ini_buffer, "HitFar", 70);
		Tune.HitMoving = Ini_Int(ini_buffer, "HitMoving", 10);
		Guns[GUN_PISTOL].Rate = Tune.Rate;
		Guns[GUN_PISTOL].Damage = Tune.Damage;
		Guns[GUN_PISTOL].Range = Tune.Range;
		Guns[GUN_PISTOL].Near = Tune.HitNear;
		Guns[GUN_PISTOL].Far = Tune.HitFar;
		Guns[GUN_PISTOL].Moving = Tune.HitMoving;
		Tune.Sight = Ini_Int(ini_buffer, "Sight", 8);
		Tune.Armour = Ini_Int(ini_buffer, "Armour", 35);
		Tune.Grenades = Ini_Int(ini_buffer, "Grenades", 4);
		Tune.GrenadeRange = Ini_Int(ini_buffer, "GrenadeRange", 0x0600);
		Tune.GrenadeDamage = Ini_Int(ini_buffer, "GrenadeDamage", 80);
		Tune.GrenadeRate = Ini_Int(ini_buffer, "GrenadeRate", 3 * Second / 2);
		Tune.Cash = Ini_Int(ini_buffer, "Cash", 0);
		Tune.Bounty = Ini_Int(ini_buffer, "Bounty", 100);
		Tune.BuildingBounty = Ini_Int(ini_buffer, "BuildingBounty", 400);
		Tune.CameraBox = Ini_Int(ini_buffer, "CameraBox", 0x0018);
		Tune.CameraLerp = max(5, min(100, Ini_Int(ini_buffer, "CameraLerp", 20)));
		Tune.CameraLead = Ini_Int(ini_buffer, "CameraLead", 8);
		StartCell = (CELL)Ini_Int(ini_buffer, "Start", 0);
		Tune.Regen = Ini_Int(ini_buffer, "Regen", 2);
		Tune.Health = max(1, Ini_Int(ini_buffer, "Health", 200));
		Tune.Officers = Ini_Int(ini_buffer, "Officers", 5);
		Tune.PatrolEvery = Ini_Int(ini_buffer, "PatrolEvery", 45 * Second);
		Tune.PatrolCap = Ini_Int(ini_buffer, "PatrolCap", 16);
		Tune.SlowMo = Ini_Int(ini_buffer, "SlowMo", 3);
		Tune.Radar = Ini_Int(ini_buffer, "Radar", 1);
		Tune.Obelisk = Ini_Int(ini_buffer, "Obelisk", 75);
		Tune.RefillEvery = max(Second, Ini_Int(ini_buffer, "RefillEvery", 40 * Second));
		Tune.RetakeEvery = max(Second, Ini_Int(ini_buffer, "RetakeEvery", 60 * Second));
		Read_World(ini_buffer);
		WWGetPrivateProfileString("CommandoOps", "Enemies", "", EnemyList, sizeof(EnemyList), (char *)ini_buffer);
		WWGetPrivateProfileString("CommandoOps", "Buildings", "", BuildingList, sizeof(BuildingList), (char *)ini_buffer);
	}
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

static HouseClass * Enemy(void)
{
	for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
		HouseClass * house = HouseClass::As_Pointer(h);
		if (house != NULL && house->IsActive && !house->IsHuman) return house;
	}
	return NULL;
}

static void Tell(char const * text, float seconds)
{
	HouseClass * p = Player();
	if (p != NULL) Ops_Message(p, text, seconds);
}

/* ---------------------------------------------------------------- overlay */
static void Hud_Load(void)
{
	if (HudTried) return;
	HudTried = true;
#ifndef OPS_TEST
	char path[MAX_PATH];
	HMODULE self = NULL;
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Hud_Load, &self)) return;
	DWORD n = GetModuleFileNameA(self, path, sizeof(path));
	char * leaf = n > 0 && n < sizeof(path) - 40 ? strrchr(path, '\\') : NULL;
	if (leaf == NULL) return;
	strcpy(leaf + 1, "OpsHud.dll");
	HMODULE hud = LoadLibraryA(path);
	if (hud == NULL) return;
	Ops_Start_Proc start = (Ops_Start_Proc)GetProcAddress(hud, "Ops_Start");
	HudUpdate = (Ops_Update_Proc)GetProcAddress(hud, "Ops_Update");
	HudInput = (Ops_Input_Proc)GetProcAddress(hud, "Ops_Input");
	HudAlive = (Ops_Alive_Proc)GetProcAddress(hud, "Ops_Alive");
	HudEnd = (Ops_End_Proc)GetProcAddress(hud, "Ops_End");
	if (start == NULL || HudUpdate == NULL || HudInput == NULL || HudAlive == NULL || !start()) HudAlive = NULL;
#endif
}

void Match_Ended(bool ended)
{
	if (HudEnd != NULL) HudEnd(ended ? 1 : 0);
}

static bool Hud_Running(void)
{
	Hud_Load();
	return HudAlive != NULL && HudAlive() != 0;
}

static void Read_Input(void)
{
#ifdef OPS_TEST
	memset(&Input, 0, sizeof(Input));
	Input.Focused = 1;
	Input.Keys = TestKeys;
	return;
#else
	OpsInput in;
	memset(&in, 0, sizeof(in));
	in.Size = sizeof(in);
	if (Hud_Running() && HudInput(&in) && in.Focused) Input = in;
	else { Input.Keys = 0; Input.Focused = 0; }
	MouseFree = Input.MouseFree != 0;
#endif
}

/* ---------------------------------------------------------------- line of sight */
static bool Blocks(CELL c)
{
	CellClass & cell = Map[c];
	if (cell.Overlay != OVERLAY_NONE && OverlayTypeClass::As_Reference(cell.Overlay).IsWall) return true;
	if (cell.Cell_Building() != NULL) return true;
	if (cell.Cell_Terrain() != NULL) return true;
	return cell.Land_Type() == LAND_ROCK;
}

// Nothing in the way between two points? The cells at both ends never count: you see the wall you look at.
static bool Clear_Line(COORDINATE from, COORDINATE to)
{
	CELL first = Coord_Cell(from), last = Coord_Cell(to);
	int dx = Coord_X(to) - Coord_X(from), dy = Coord_Y(to) - Coord_Y(from);
	int steps = max(abs(dx), abs(dy)) / 0x20;
	for (int i = 1; i < steps; i++) {
		CELL c = Coord_Cell(XY_Coord(Coord_X(from) + dx * i / steps, Coord_Y(from) + dy * i / steps));
		if (c != first && c != last && Blocks(c)) return false;
	}
	return true;
}

bool Sight_Blocked(TechnoClass const * shooter, TARGET target)
{
	if (!Enabled || shooter == NULL || shooter->House == NULL || shooter->House->IsHuman) return false;
	ObjectClass * object = As_Object(target);
	if (object == NULL || !object->Is_Techno() || !((TechnoClass *)object)->House->IsHuman) return false;
	return !Clear_Line(shooter->Center_Coord(), object->Center_Coord());
}

// Ranges fit a screen you can see across: soldiers fire 3.5 times as far (not flamethrowers or chem sprayers), vehicles
// twice (not flame tanks), defences and aircraft half as far again.
int Weapon_Range(TechnoClass const * shooter, int range)
{
	if (!Enabled || shooter == NULL || range <= 0) return range;
	switch (shooter->What_Am_I()) {
		case RTTI_INFANTRY: {
			WeaponType w = ((InfantryClass const *)shooter)->Class->Primary;
			if (w == WEAPON_FLAMETHROWER || w == WEAPON_CHEMSPRAY) return range;	// flamers and chem troopers keep the game's own reach
			return min(range * 7 / 2, 0x0900);
		}
		case RTTI_UNIT:
			if (((UnitClass const *)shooter)->Class->Primary == WEAPON_FLAME_TONGUE) return range;	// flame tanks too
			return min(range * 2, 0x0A00);
		case RTTI_BUILDING: return min(range * 3 / 2, 0x0A00);
		case RTTI_AIRCRAFT:
			if (shooter->As_Target() == RideTarget) return min(range * 3, 0x0C00);	// his own: across the screen, so it can fire where he points
			return min(range * 3 / 2, 0x0A00);
		default: return range;
	}
}

static bool Is_Officer(TARGET who);		// react.inl

int Scale_Damage(TechnoClass const * target, int damage, TechnoClass const * source)
{
	if (Keep_Building(target)) return 0;					// the radar post can't be knocked out
	// Officers (and the general) take twice a rifleman's health to kill, whatever soldier they are and lying down or
	// not (the game halves damage to soldiers on the ground, which made them far tougher than that).
	if (Enabled && target != NULL && damage > 0 && target->What_Am_I() == RTTI_INFANTRY && Is_Officer(target->As_Target())) {
		InfantryClass const * i = (InfantryClass const *)target;
		int full = damage * (i->IsProne ? 2 : 1);
		int rifleman = InfantryTypeClass::As_Reference(INFANTRY_E1).MaxStrength;
		return max(1, full * (int)i->Class->MaxStrength / (2 * rifleman));
	}
	if (!Enabled || target == NULL || target != Hero || damage <= 0) return damage;
	int d = max(1, damage * Tune.Armour / 100);
	if (source != NULL && source->What_Am_I() == RTTI_BUILDING && *(BuildingClass const *)source == STRUCT_OBELISK) d = max(1, d * Tune.Obelisk / 100);
	if (ArmourPoints > 0) {
		int soak = min(ArmourPoints, d / 2);
		ArmourPoints -= soak;
		d = max(1, d - soak);
	}
	return d;
}

bool Keep_Building(TechnoClass const * building)
{
	return Enabled && building != NULL && building->What_Am_I() == RTTI_BUILDING && building->House != NULL && building->House->IsHuman;
}

bool Own_Posture(TechnoClass const * t)
{
	return Enabled && t != NULL && t == Hero;
}

// The turret of the vehicle he drives follows the cursor, not the hull.
bool Own_Turret(TechnoClass const * t)
{
	return Enabled && t != NULL && RideTarget != TARGET_NONE && t->As_Target() == RideTarget;
}

bool Radar_On(HouseClass const * house)
{
	return Enabled && Tune.Radar && house != NULL && house->IsHuman;
}

bool Keep_House(HouseClass const * house)
{
	return Enabled && house != NULL && house->IsHuman;
}

/* ---------------------------------------------------------------- the Commando */
static bool Hero_Alive(void)
{
	if (Hero == NULL) return false;
	for (int i = 0; i < Infantry.Count(); i++) {
		InfantryClass * t = Infantry.Ptr(i);
		if (t == Hero) return t->IsActive && (!t->IsInLimbo || RideTarget != TARGET_NONE) && t->Strength > 0;
	}
	Hero = NULL;
	return false;
}

// A live object behind a target number, or NULL once it is gone.
static int RideFired;					// test builds: rounds the ride's guns really fired
static TechnoClass * Alive(TARGET t)
{
	if (t == TARGET_NONE) return NULL;
	TechnoClass * o = As_Techno(t);
	if (o == NULL || !o->IsActive || o->IsInLimbo || o->Strength <= 0) return NULL;
	return o;
}

// What the Commando is on the map: himself, or the vehicle he is in.
static TechnoClass * Body(void)
{
	TechnoClass * v = Alive(RideTarget);
	return v != NULL ? v : Hero;
}

// The Commando's full health is the map's to set (Health), not the original 80.
static void Commando_Health(void)
{
	const_cast<InfantryTypeClass &>(InfantryTypeClass::As_Reference(INFANTRY_RAMBO)).MaxStrength = (unsigned short)Tune.Health;
}

// One step of the real-time clock. A long gap (the game paused, a load) counts as a quarter of a second.
static void Tick_Clock(void)
{
#ifdef OPS_TEST
	Clock++;
#else
	unsigned long now = timeGetTime(), d = ClockTick ? now - ClockTick : 0;
	ClockTick = now;
	ClockMs += min(d, 250UL) * Second;
	Clock += (long)(ClockMs / 1000);
	ClockMs %= 1000;
#endif
}

static void Spawn_Hero(HouseClass * player)
{
	Commando_Health();
	InfantryClass * h = new InfantryClass(INFANTRY_RAMBO, player->Class->House);
	if (h == NULL) return;
	CELL at = StartCell ? StartCell : XY_Cell(Map.MapCellX + Map.MapCellWidth / 2, Map.MapCellY + Map.MapCellHeight / 2);
	if (!Scan_Place_Object(h, at)) { delete h; return; }
	Hero = h;
	HeroTarget = h->As_Target();
	HeroVX = HeroVY = 0;
	Prone = false;
	Grenades = Tune.Grenades;
	h->Assign_Mission(MISSION_SLEEP);			// it never acts on its own: this file moves it and fires for it
	h->Commence();
	LastCamera = 0;
	CameraAt = 0;
}

// Close 'percent' of the gap between a speed and the one wanted; the last little bit at once.
static void Ease(int & v, int want, int percent)
{
	int gap = want - v;
	if (abs(gap) <= 16) { v = want; return; }
	int step = gap * percent / 100;
	if (step == 0) step = gap > 0 ? 1 : -1;
	v += step;
}

static bool Try_Step(int mx, int my)
{
	COORDINATE from = Hero->Coord;
	COORDINATE to = XY_Coord(Coord_X(from) + mx, Coord_Y(from) + my);
	CELL fc = Coord_Cell(from), tc = Coord_Cell(to);
	if (tc != fc && (!Map.In_Radar(tc) || Hero->Can_Enter_Cell(tc) != MOVE_OK)) return false;
	Hero->Mark(MARK_UP);
	Hero->Clear_Occupy_Bit(from);
	Hero->Coord = to;
	Hero->Set_Occupy_Bit(to);
	Hero->Mark(MARK_DOWN);
	if (tc != fc) Hero->Per_Cell_Process(false);
	return true;
}

static void Move_Hero(void)
{
	int keys = Input.Keys;
	int dx = ((keys & OPS_KEY_RIGHT) ? 1 : 0) - ((keys & OPS_KEY_LEFT) ? 1 : 0);
	int dy = ((keys & OPS_KEY_DOWN) ? 1 : 0) - ((keys & OPS_KEY_UP) ? 1 : 0);
	Moving = false;
	DirType walk = AimDir;
	int tx = 0, ty = 0;
	if (dx != 0 || dy != 0) {
		int speed = Prone ? Tune.ProneSpeed : ((keys & OPS_KEY_RUN) ? Tune.RunSpeed : Tune.Speed);
		if (dx != 0 && dy != 0) speed = speed * 181 / 256;		// the same speed on diagonals
		tx = dx * speed * 16; ty = dy * speed * 16;
		walk = (DirType)Desired_Facing256(0, 0, dx * 16, dy * 16);
	}
	Ease(HeroVX, tx, (tx != 0 && (tx > 0) == (HeroVX > 0)) || HeroVX == 0 ? Tune.Accel : Tune.Brake);
	Ease(HeroVY, ty, (ty != 0 && (ty > 0) == (HeroVY > 0)) || HeroVY == 0 ? Tune.Accel : Tune.Brake);
	int mx = HeroVX / 16, my = HeroVY / 16;
	if (mx != 0 || my != 0) {
		Moving = Try_Step(mx, my);
		if (!Moving) {											// slide along walls; what is blocked stops dead
			bool sx = mx != 0 && Try_Step(mx, 0);
			bool sy = !sx && my != 0 && Try_Step(0, my);
			if (!sx) HeroVX = 0;
			if (!sy) HeroVY = 0;
			Moving = sx || sy;
		}
	}
	if (!Hero_Alive()) return;
	bool shooting = Frame - LastShot < Second / 2;
	Hero->PrimaryFacing.Set(shooting ? AimDir : walk);
	if (Prone) {
		Hero->IsProne = true;
		if (Moving) { if (Hero->Doing != DO_CRAWL && Hero->Doing != DO_LIE_DOWN) Hero->Do_Action(DO_CRAWL, true); }
		else if (Hero->Doing == DO_CRAWL || Hero->Doing == DO_WALK) Hero->Do_Action(DO_PRONE, true);
	} else if (Moving) {
		if (Hero->Doing != DO_WALK && Hero->Doing != DO_GET_UP) Hero->Do_Action(DO_WALK, true);
	} else if (Hero->Doing == DO_WALK) {
		Hero->Do_Action(DO_STAND_READY, true);
	}
	Hero->Assign_Target(TARGET_NONE);
	Hero->Assign_Destination(TARGET_NONE);
}

/* ---------------------------------------------------------------- aiming and firing */
// The true direction, to the nearest of 256. The game's own routine is a quick approximation, up to four degrees out
// between the eight main directions.
static DirType True_Dir(COORDINATE from, COORDINATE to)
{
	double dx = Coord_X(to) - Coord_X(from), dy = Coord_Y(to) - Coord_Y(from);
	if (dx == 0 && dy == 0) return DIR_N;
	return (DirType)((int)floor(atan2(dx, -dy) * 128.0 / 3.14159265358979 + 0.5) & 0xFF);
}

/*
** Where the battlefield sits on screen. The game's top bar and sidebar push it off the window centre, the camera leads
** ahead of him and stops at the map's edges, and the wheel zooms. Every click the game reports teaches the mod: the
** cursor pixel and the spot on the map under it. The latest click pins the view, and two clicks far enough apart give
** the zoom (leptons a pixel). With both, any cursor pixel maps to a spot on the map even when the game misses a click
** (the cursor over its top bar, say). Where the camera was asked to go only fills in the moment since the latest click:
** near an edge the game stops it somewhere only the game knows.
*/
static int AnchorPX, AnchorPY;		// the cursor pixel of the latest click
static COORDINATE AnchorAt, AnchorCam;	// its spot on the map; the camera asked for at the time
static int ScalePX, ScalePY;		// the click the scale is measured from, the same way
static COORDINATE ScaleAt, ScaleCam;
static int OddK16;					// the last sample far from the scale in use

// The camera centre the game is showing, as last sent; 0 when the camera is free (the player moves it).
static COORDINATE View_Centre(void)
{
	if (CameraMode == CAMERA_SMOOTH) return CameraAt;
	if (CameraMode == CAMERA_TIGHT) return LastCamera;
	return 0;
}

/*
** About where the game centres the view. It stops scrolling at the map's edge, so near an edge (the bases sit in
** corners) the view's centre is not the spot the mod asked for. Only about: the game leaves room for its sidebar and
** top bar, so it stops some cells away from this. Good enough for how far the view moved since the latest click.
*/
static COORDINATE Shown_Centre(COORDINATE cam, int width, int height)
{
	if (cam == 0 || ViewK16 == 0 || width <= 0 || height <= 0) return cam;
	int hx = width * ViewK16 / 32, hy = height * ViewK16 / 32;
	int left = Map.MapCellX * 256, top = Map.MapCellY * 256;
	int right = (Map.MapCellX + Map.MapCellWidth) * 256, bottom = (Map.MapCellY + Map.MapCellHeight) * 256;
	int x = Coord_X(cam), y = Coord_Y(cam);
	x = left + hx > right - hx ? (left + right) / 2 : max(left + hx, min(right - hx, x));
	y = top + hy > bottom - hy ? (top + bottom) / 2 : max(top + hy, min(bottom - hy, y));
	return XY_Coord(x, y);
}

// The whole view is well inside the map, with room to spare for the game's bars: the camera is where it was asked to be.
static bool View_Inside(COORDINATE cam, int width, int height)
{
	if (width <= 0 || height <= 0) return true;
	int k16 = ViewK16 != 0 ? ViewK16 : 80;
	int hx = width * k16 / 32 + 0x0500, hy = height * k16 / 32 + 0x0500;
	int x = Coord_X(cam) - Map.MapCellX * 256, y = Coord_Y(cam) - Map.MapCellY * 256;
	return x > hx && y > hy && x < Map.MapCellWidth * 256 - hx && y < Map.MapCellHeight * 256 - hy;
}

static void View_Learn(int px, int py, COORDINATE world, COORDINATE cam, int width = 0, int height = 0)
{
	if (world == 0) return;
	if (ViewAnchored && cam != 0 && ScaleCam != 0) {	// measured from a click some way off, however little the cursor moves between clicks
		int mx = Coord_X(cam) - Coord_X(ScaleCam), my = Coord_Y(cam) - Coord_Y(ScaleCam);
		// Two clicks compare only if the camera stood still between them or surely went where it was asked: near an
		// edge it stops on its own, and a scale measured across that came out wrong.
		bool still = abs(mx) < 4 && abs(my) < 4;
		if (!still && !(View_Inside(cam, width, height) && View_Inside(ScaleCam, width, height))) { ScalePX = px; ScalePY = py; ScaleAt = world; ScaleCam = cam; }
		double dpx = px - ScalePX, dpy = py - ScalePY;
		double drx = Coord_X(world) - Coord_X(ScaleAt) - mx, dry = Coord_Y(world) - Coord_Y(ScaleAt) - my;
		double dp = sqrt(dpx * dpx + dpy * dpy), dr = sqrt(drx * drx + dry * dry);
		// One odd sample (the mouse or the camera moving fast) must not bend the scale: it is eased toward close
		// samples, and only thrown out for a very different one when two in a row agree (the wheel zoomed).
		if (dp >= 120 && dpx * drx + dpy * dry > 0.95 * dp * dr) {
			int k16 = (int)(dr * 16 / dp + 0.5);
			if (k16 >= 16 && k16 <= 16 * 64) {
				if (ViewK16 == 0) ViewK16 = k16;
				else if (abs(k16 - ViewK16) * 10 <= ViewK16) ViewK16 = (ViewK16 * 3 + k16 + 2) / 4;
				else if (OddK16 != 0 && abs(k16 - OddK16) * 10 <= OddK16) { ViewK16 = k16; OddK16 = 0; }
				else OddK16 = k16;
			}
		}
		if (dp >= 120) { ScalePX = px; ScalePY = py; ScaleAt = world; ScaleCam = cam; }
	} else { ScalePX = px; ScalePY = py; ScaleAt = world; ScaleCam = cam; }
	AnchorPX = px; AnchorPY = py; AnchorAt = world; AnchorCam = cam;
	ViewAnchored = true;
}

// The spot on the map under a cursor pixel, once learned.
static bool View_Point(int px, int py, COORDINATE cam, COORDINATE & at, int width = 0, int height = 0)
{
	if (!ViewAnchored || ViewK16 == 0) return false;
	int mx = 0, my = 0;							// how far the view has moved since the click
	if (cam != 0 && AnchorCam != 0) {
		COORDINATE now = Shown_Centre(cam, width, height), then = Shown_Centre(AnchorCam, width, height);
		mx = Coord_X(now) - Coord_X(then); my = Coord_Y(now) - Coord_Y(then);
	} else if (Frame - ClickFrame > 4) return false;	// the player moves the camera: only a fresh click will do
	int x = Coord_X(AnchorAt) + mx + (px - AnchorPX) * ViewK16 / 16;
	int y = Coord_Y(AnchorAt) + my + (py - AnchorPY) * ViewK16 / 16;
	x = max(0, min(0x7FFF, x)); y = max(0, min(0x7FFF, y));		// a signed 16-bit lepton count: past 0x7FFF wraps
	at = XY_Coord(x, y);
	return true;
}

static bool Aim_Cursor(COORDINATE & at)
{
	if (Input.Width <= 0 || !View_Point(Input.CursorX, Input.CursorY, View_Centre(), at, Input.Width, Input.Height)) return false;
	AimLearned = true;
	return true;
}

#ifdef OPS_AIMLOG
// Only in a build made with scripts/build.ps1 -AimLog: what the game reports for the cursor and what the mod makes of
// it, written to MercenaryAim.csv beside the mod's DLL. Numbers about the view only; it stops at 60000 lines.
static void Aim_Log(char kind, int event, COORDINATE where, OpsInput const & in)
{
	static FILE * file;
	static int lines;
	if (lines < 0 || lines > 60000) return;
	if (file == NULL) {
		char path[MAX_PATH] = "";
		HMODULE self = NULL;
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Aim_Log, &self);
		GetModuleFileNameA(self, path, sizeof(path) - 24);
		char * leaf = strrchr(path, '\\');
		if (leaf != NULL) strcpy(leaf + 1, "MercenaryAim.csv");
		file = leaf != NULL ? fopen(path, "w") : NULL;
		if (file == NULL) { lines = -1; return; }
		fprintf(file, "map,%d,%d,%d,%d\nkind,ms,frame,event,wherex,wherey,curx,cury,clickx,clicky,width,height,keys,free,camx,camy,herox,heroy,k16,anchorpx,anchorpy,anchorx,anchory,clicks,camera\n", Map.MapCellX, Map.MapCellY, Map.MapCellWidth, Map.MapCellHeight);
	}
	COORDINATE cam = View_Centre(), hero = Body() != NULL ? Body()->Center_Coord() : 0;
	fprintf(file, "%c,%lu,%ld,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", kind, GetTickCount(), (long)Frame, event, Coord_X(where), Coord_Y(where),
		in.CursorX, in.CursorY, in.ClickX, in.ClickY, in.Width, in.Height, in.Keys, in.MouseFree, Coord_X(cam), Coord_Y(cam), Coord_X(hero), Coord_Y(hero),
		ViewK16, AnchorPX, AnchorPY, Coord_X(AnchorAt), Coord_Y(AnchorAt), Clicks, CameraMode);
	lines++;
	fflush(file);
}
#endif

// Along the line from him toward the cursor, taking him to be mid-screen. Only the direction matters, so the point is
// kept on the map's grid: past it a coordinate wraps round, and a shot south from the lower half went due north.
static COORDINATE Centre_Line(COORDINATE from, int dx, int dy)
{
	double len = sqrt((double)dx * dx + (double)dy * dy), scale = len > 0 ? 8 * 256 / len : 0;
	double fx = Coord_X(from), fy = Coord_Y(from), top = 0x7FFF;
	if (dx > 0) scale = min(scale, (top - fx) / dx);
	if (dx < 0) scale = min(scale, -fx / dx);
	if (dy > 0) scale = min(scale, (top - fy) / dy);
	if (dy < 0) scale = min(scale, -fy / dy);
	return XY_Coord((int)(fx + dx * scale), (int)(fy + dy * scale));
}

// Where the Commando aims when the game has not reported a click: the spot under the cursor if the mod has learned
// the view, otherwise along the line from him toward the cursor, taking him to be mid-screen.
static bool Aim_Point(COORDINATE & at)
{
	COORDINATE from = Body()->Center_Coord();
#ifdef OPS_TEST
	if (TestFollow) {
		ObjectClass * v = As_Object(TestVictim);
		if (v == NULL || !v->IsActive) return false;
		at = XY_Coord(Coord_X(v->Center_Coord()), Coord_Y(v->Center_Coord()) + TestFollowY);
		return true;
	}
	at = XY_Coord(Coord_X(from) + TestAimX, Coord_Y(from) + TestAimY);
	return TestAimX != 0 || TestAimY != 0;
#else
	if (Input.Width <= 0) return false;
	if (View_Point(Input.CursorX, Input.CursorY, View_Centre(), at, Input.Width, Input.Height)) { AimLearned = true; return true; }
	if (ClicksSeen && Frame - ClickFrame <= 8 && ClickAt != 0) { at = ClickAt; return true; }	// the zoom not known yet: what the game last reported
	int dx = Input.CursorX - Input.Width / 2, dy = Input.CursorY - Input.Height / 2;
	if (dx == 0 && dy == 0) return false;
	at = Centre_Line(from, dx, dy);
	return true;
#endif
}


/*
** Accuracy. Every weapon hits at its best ('near' percent) out to the range it had in the original game, then a little
** less with every step further, down to 'far' percent at the longer range it has here. Sniper rifles barely fall off;
** machine guns fall off most. Firing on the move costs MOVING_PENALTY percent.
*/
enum { MOVING_PENALTY = 15 };
struct Accuracy { int Near, Far; };

static Accuracy Weapon_Accuracy(WeaponType weapon)
{
	Accuracy a;
	switch (weapon) {
		case WEAPON_RIFLE: a.Near = 98; a.Far = 88; break;			// sniper rifle
		case WEAPON_PISTOL: a.Near = 95; a.Far = 55; break;
		case WEAPON_M16: case WEAPON_M60MG: a.Near = 90; a.Far = 45; break;
		case WEAPON_CHAIN_GUN: a.Near = 85; a.Far = 40; break;
		default: a.Near = 90; a.Far = 60; break;					// cannons and rockets
	}
	return a;
}

static int Accuracy_At(Accuracy a, int near_range, int full_range, int dist, bool moving)
{
	near_range = max(near_range, 0x0100);
	int chance = a.Near;
	if (dist > near_range && full_range > near_range) chance -= (a.Near - a.Far) * (min(dist, full_range) - near_range) / (full_range - near_range);
	if (moving) chance -= MOVING_PENALTY;
	return max(5, chance);
}

// The gun in the Commando's hands at this distance.
static int Hit_Chance(int dist)
{
#ifdef OPS_TEST
	if (TestSure) return 100;
#endif
	Gun const & g = Held_Gun();
	int near_range = max(g.NearRange, 0x0100);
	int chance = g.Near;
	if (dist > near_range && g.Range > near_range) chance -= (g.Near - g.Far) * (min(dist, g.Range) - near_range) / (g.Range - near_range);
	if (Moving) chance -= g.Moving;
	if (Prone) chance = min(99, chance * 3 / 2);				// lying down steadies the aim by half again
	return max(5, chance);
}

// C: down on the ground, or up again.
static void Set_Prone(bool down)
{
	if (!Hero_Alive() || RideTarget != TARGET_NONE || down == Prone) return;
	Prone = down;
	HeroVX = HeroVY = 0;
	Hero->Do_Action(down ? DO_LIE_DOWN : DO_GET_UP, true);
	Hero->IsProne = down;
}


static void War_Shot(TechnoClass const * shooter, TARGET target);

// Enemy fire at the Commando can miss as well: the round lands a cell or so off.
TARGET Aim(TechnoClass const * shooter, TARGET target, WeaponType weapon)
{
	War_Shot(shooter, target);								// GDI and Nod shooting at each other draws others in
	if (!Enabled || shooter == NULL || weapon == WEAPON_NONE || HeroTarget == TARGET_NONE || target != HeroTarget) return target;
	ObjectClass * hero = As_Object(target);
	if (hero == NULL) return target;
	int base = Weapons[weapon].Range;
	if (base <= 0x0180) return target;						// bites and punches
	EnemyShots++;
	int dist = Distance(shooter->Center_Coord(), hero->Center_Coord());
	bool moving = shooter->What_Am_I() != RTTI_BUILDING && ((FootClass const *)shooter)->IsDriving;
	if (Roll(1, 100) <= Accuracy_At(Weapon_Accuracy(weapon), base, Weapon_Range(shooter, base), dist, moving)) return target;
	EnemyMisses++;
	return ::As_Target(Coord_Cell(Coord_Move(hero->Center_Coord(), (DirType)Roll(0, 255), Roll(0x0140, 0x0200))));
}


// What a shot from 'from' toward 'to' hits first: a soldier or vehicle, a building, a wall or tree, or nothing.
static COORDINATE TraceEnd;				// where on the line the last shot stopped
static COORDINATE TraceMissed;			// where the first soldier or vehicle a shot was rolled for and missed stands; 0 for none
static TARGET Trace(COORDINATE from, COORDINATE to, bool people = true)
{
	if (people) TraceMissed = 0;
	ObjectClass * Passed[8];		// each soldier on the line gets one roll, however many steps he spans
	int passed = 0;
	CELL first = Coord_Cell(from);
	int dx = Coord_X(to) - Coord_X(from), dy = Coord_Y(to) - Coord_Y(from);
	int steps = max(1, max(abs(dx), abs(dy)) / 0x20);
	for (int i = 1; i <= steps; i++) {
		COORDINATE p = XY_Coord(Coord_X(from) + dx * i / steps, Coord_Y(from) + dy * i / steps);
		CELL c = Coord_Cell(p);
		TraceEnd = p;
		if (!Map.In_Radar(c)) return ::As_Target(c);
		// Anyone close to the line, in this cell or the ones round it: a line near a cell's edge passes soldiers
		// and vehicles standing just over it.
		for (int ny = -1; people && ny <= 1; ny++) {
			for (int nx = -1; nx <= 1; nx++) {
				CELL n = XY_Cell(Cell_X(c) + nx, Cell_Y(c) + ny);
				if (!Map.In_Radar(n)) continue;
				for (ObjectClass * o = Map[n].Cell_Occupier(); o != NULL; o = o->Next) {
					if (o == Hero || !o->Is_Techno() || o->What_Am_I() == RTTI_BUILDING) continue;
					int reach = o->What_Am_I() == RTTI_INFANTRY ? 0x58 : 0x90;
					if (Distance(p, o->Center_Coord()) > reach) continue;
					bool tried = false;
					for (int k = 0; k < passed; k++) if (Passed[k] == o) tried = true;
					if (tried) continue;
					if (passed < 8) Passed[passed++] = o;
					LastChance = Hit_Chance(Distance(from, o->Center_Coord()));
					if (Roll(1, 100) <= LastChance) { TraceEnd = o->Center_Coord(); return o->As_Target(); }
					Misses++;
					if (TraceMissed == 0) TraceMissed = o->Center_Coord();
				}
			}
		}
		if (c == first) continue;
		BuildingClass * b = Map[c].Cell_Building();
		if (b != NULL) return b->As_Target();
		// Trees and walls stop the shot only where it goes through them, not where it clips a cell's corner.
		COORDINATE mid = Cell_Coord(c);
		if (Blocks(c) && abs(Coord_X(p) - Coord_X(mid)) < 0x60 && abs(Coord_Y(p) - Coord_Y(mid)) < 0x60) return ::As_Target(c);
	}
	TraceEnd = to;							// nothing hit: the end of its range, along the line that was aimed
	return ::As_Target(Coord_Cell(to));
}

// A point 'length' leptons from 'from' along the exact line through 'at' (not rounded to the 256 game facings).
static COORDINATE Along(COORDINATE from, COORDINATE at, int length, int turn)
{
	double dx = Coord_X(at) - Coord_X(from), dy = Coord_Y(at) - Coord_Y(from);
	double len = sqrt(dx * dx + dy * dy);
	if (len < 1) { dx = 0; dy = -1; len = 1; }
	if (turn != 0) {									// spread, in 1/256ths of a circle
		double a = turn * 3.14159265358979 / 128.0, c = cos(a), s = sin(a);
		double rx = dx * c - dy * s, ry = dx * s + dy * c;
		dx = rx; dy = ry;
	}
	// Stop at the edge of the 128-cell grid: a coordinate holds a signed 16-bit lepton count, and one past 0x7FFF
	// wraps round to the far side, which turned shots toward the bottom or right edge straight up.
	double scale = length / len, fx = Coord_X(from), fy = Coord_Y(from), top = 0x7FFF;
	if (dx > 0 && fx + dx * scale > top) scale = (top - fx) / dx;
	if (dx < 0 && fx + dx * scale < 0) scale = -fx / dx;
	if (dy > 0 && fy + dy * scale > top) scale = (top - fy) / dy;
	if (dy < 0 && fy + dy * scale < 0) scale = -fy / dy;
	return XY_Coord((int)(fx + dx * scale), (int)(fy + dy * scale));
}

static bool Hostile(TechnoClass const * t)
{
	HouseClass * p = Player();
	return t != NULL && t != Hero && p != NULL && t->House != p && !p->Is_Ally(t->House->Class->House);
}

/*
** The enemy whose picture is under the aim point. A soldier is drawn standing up from his spot on the map, so a
** crosshair on his head is well north of it: the shot goes for the man, not for the ground behind him.
*/
static void Aim_At_Body(COORDINATE & at)
{
	int best = 0x7FFF;
	COORDINATE found = 0;
	HouseClass * p = Player();
	for (int i = 0; i < Infantry.Count() + Units.Count(); i++) {
		bool man = i < Infantry.Count();
		TechnoClass * t = man ? (TechnoClass *)Infantry.Ptr(i) : (TechnoClass *)Units.Ptr(i - Infantry.Count());
		if (!t->IsActive || t->IsInLimbo || t->Strength <= 0 || !Hostile(t)) continue;
		COORDINATE c = t->Center_Coord();
		int dx = abs(Coord_X(at) - Coord_X(c)), dy = Coord_Y(at) - Coord_Y(c);
		int wide = man ? 0x70 : 0xA0, up = man ? 0xC0 : 0xA0, down = man ? 0x60 : 0xA0;
		if (dx > wide || dy < -up || dy > down) continue;
		if (!Map[Coord_Cell(c)].Is_Mapped(p)) continue;		// in the dark: he can't see who he is pointing at
		int d = dx + abs(dy);
		if (d < best) { best = d; found = c; }
	}
	if (found != 0) at = found;
}

/*
** The game scatters missiles and armour-piercing shells fired at the ground or at a soldier: missiles go off up to two
** cells from the mark, shells fly up to a cell past it. His shots have had their hit-or-miss roll already, so they go
** off right on what they were fired at.
*/
static void True_Aim(BulletClass * b, COORDINATE spot = 0)	// spot: where exactly on the ground, when not at somebody
{
	if (b == NULL || !b->IsActive || b->IsInLimbo) return;
	TARGET t = b->Ops_Target();
	ObjectClass * o = As_Object(t);
	COORDINATE tc = o != NULL ? o->Target_Coord() : (spot != 0 ? spot : As_Coord(t));
	if (tc == 0) return;
	b->IsTrueFlight = true;
	if (b->Class->IsInvisible && b->Class->MaxSpeed == MPH_LIGHT_SPEED) {	// lands at once: right on the mark, not mid-cell
		b->Mark(MARK_UP);
		b->Coord = tc;
		b->Mark(MARK_DOWN);
		b->Arm_Fuse(tc, tc, 4, 0);
		return;
	}
	int speed = max(1, (int)b->Class->MaxSpeed);
	b->Arm_Fuse(b->Coord, tc, b->Class->IsArcing ? b->Ops_Air_Time() : Distance(b->Coord, tc) / speed + 8, 0);
	b->PrimaryFacing.Set(True_Dir(b->Coord, tc));
}

// The rocket launcher: a homing rocket at the enemy vehicle or aircraft nearest the aim point (a soldier if no vehicle
// is near), or at the ground there.
static void Fire_Rocket(COORDINATE from, COORDINATE at)
{
	Gun const & g = Held_Gun();
	if (Distance(from, at) > g.Range) at = Along(from, at, g.Range, 0);
	TARGET target = TARGET_NONE;
	int best = 0x0180;
	for (int pass = 0; pass < 2 && target == TARGET_NONE; pass++) {
		for (int i = 0; i < (pass == 0 ? Units.Count() + Aircraft.Count() : Infantry.Count()); i++) {
			TechnoClass * t = pass == 1 ? (TechnoClass *)Infantry.Ptr(i) : (i < Units.Count() ? (TechnoClass *)Units.Ptr(i) : (TechnoClass *)Aircraft.Ptr(i - Units.Count()));
			if (!t->IsActive || t->IsInLimbo || t->Strength <= 0 || !Hostile(t)) continue;
			int d = Distance(at, t->Center_Coord());
			if (d < best) { best = d; target = t->As_Target(); }
		}
	}
	if (target == TARGET_NONE) {
		BuildingClass * b = Map[Coord_Cell(at)].Cell_Building();
		target = b != NULL && Hostile(b) ? b->As_Target() : ::As_Target(Coord_Cell(at));
	}
	DirType dir = True_Dir(from, at);
	BulletClass * rocket = new BulletClass(Weapons[WEAPON_DRAGON].Fires);
	if (rocket == NULL) return;
	rocket->Assign_Target(target);
	if (!rocket->Unlimbo(Coord_Move(from, dir, 0x0040), dir)) { delete rocket; return; }
	rocket->Payback = Hero;
	rocket->Strength = (short)g.Damage;
	True_Aim(rocket, at);
	if (!Is_Target_Cell(target)) Hits++;
	AimDir = dir;
}

// The flamethrower: everyone in a narrow cone out to its short reach. Soldiers burn to death at once; vehicles take
// a heavy blast.
static void Fire_Flame(COORDINATE from, COORDINATE at)
{
	Gun const & g = Held_Gun();
	DirType dir = True_Dir(from, at);
	new AnimClass((AnimType)(ANIM_FLAME_N + Dir_Facing(dir)), Coord_Move(from, dir, 0x0040));
	new AnimClass(ANIM_NAPALM1, Coord_Move(from, dir, g.Range * 3 / 4));
	for (int pass = 0; pass < 2; pass++) {
		int count = pass == 0 ? Infantry.Count() : Units.Count();
		for (int i = count - 1; i >= 0; i--) {
			TechnoClass * t = pass == 0 ? (TechnoClass *)Infantry.Ptr(i) : (TechnoClass *)Units.Ptr(i);
			if (!t->IsActive || t->IsInLimbo || t->Strength <= 0 || !Hostile(t)) continue;
			int d = Distance(from, t->Center_Coord());
			if (d > g.Range + 0x0040) continue;
			int off = abs((int)(signed char)(True_Dir(from, t->Center_Coord()) - dir));
			if (d > 0x0080 && off > 16) continue;
			if (!Clear_Line(from, t->Center_Coord())) continue;
			int damage = pass == 0 ? t->Strength * 10 + 200 : FLAME_VEHICLE_DAMAGE;
			t->Take_Damage(damage, 0, pass == 0 ? WARHEAD_HE : WARHEAD_AP, Hero);
			Hits++;
		}
	}
	for (int i = Buildings.Count() - 1; i >= 0; i--) {		// buildings: any cell of one inside the flame
		BuildingClass * b = Buildings.Ptr(i);
		if (!b->IsActive || b->IsInLimbo || b->Strength <= 0 || !Hostile(b)) continue;
		bool caught = false;
		for (int step = 0x0080; step <= g.Range && !caught; step += 0x0080) caught = Map[Coord_Cell(Coord_Move(from, dir, step))].Cell_Building() == b;
		if (!caught) continue;
		int damage = FLAME_BUILDING_DAMAGE;
		b->Take_Damage(damage, 0, WARHEAD_HE, Hero);
		Hits++;
	}
	AimDir = dir;
}

// A round from 'from' to exactly 'to'.
static void Straight(BulletClass * b, COORDINATE to)
{
	b->Arm_Fuse(b->Coord, to, Distance(b->Coord, to) / max(1, (int)b->Class->MaxSpeed) + 8, 0);
	b->PrimaryFacing.Set(True_Dir(b->Coord, to));
}

// Where his gun is: a soldier is drawn standing up from his spot on the map. Lying down it is on the ground.
static COORDINATE Muzzle(void)
{
	COORDINATE c = Hero->Center_Coord();
	return Prone ? c : XY_Coord(Coord_X(c), max(0, Coord_Y(c) - 0x35));
}

static void Fire(COORDINATE at)
{
	if (CurGun == GUN_ROCKET || CurGun == GUN_FLAME) {
		COORDINATE from = Hero->Center_Coord();
		if (CurGun == GUN_ROCKET) Fire_Rocket(from, at); else Fire_Flame(from, at);
		Sound_Effect(Held_Gun().Sound, from);
		Gun_Noise(from, 8);
		Shots++;
		LastShot = Frame;
		Hero->PrimaryFacing.Set(AimDir);
		if (Prone) { if (!Moving) Hero->Do_Action(DO_FIRE_PRONE, true); }
		else if (!Moving) Hero->Do_Action(DO_FIRE_WEAPON, true);
		return;
	}
	COORDINATE from = Muzzle();
	Gun const & g = Held_Gun();
	Aim_At_Body(at);
	COORDINATE end = Along(from, at, g.Range, Tune.Spread ? Roll(-Tune.Spread, Tune.Spread) : 0);	// flies until it hits something
	DirType dir = True_Dir(from, end);
	TARGET hit = Trace(from, end);
	if (TraceMissed != 0 && Is_Target_Cell(hit)) {		// a miss goes past him, not through him
		double wide = atan(0xC0 / (double)max(0x0080, Distance(from, TraceMissed))) * 128.0 / 3.14159265358979;
		int turn = max(1, (int)(wide + 0.5));
		end = Along(from, TraceMissed, g.Range, Roll(0, 1) ? turn : -turn);
		dir = True_Dir(from, end);
		hit = Trace(from, end, false);
	}
	AimDir = dir;
	BulletClass * bullet = new BulletClass(BULLET_TRACER);
	if (bullet == NULL) return;
	bullet->Assign_Target(hit);
	bullet->Payback = Hero;
	bullet->Strength = (short)g.Damage;
	if (!bullet->Unlimbo(Distance(from, TraceEnd) > 0x0060 ? Along(from, TraceEnd, 0x0040, 0) : from, dir)) { delete bullet; return; }
	Straight(bullet, TraceEnd);
	bullet->Payback = Hero;
	bullet->Strength = (short)g.Damage;
	Sound_Effect(g.Sound, from);
	Gun_Noise(from, 7);
	Shots++;
	if (Is_Target_Infantry(hit) || Is_Target_Unit(hit) || Is_Target_Building(hit)) Hits++;
	LastShot = Frame;
	Hero->PrimaryFacing.Set(dir);
	if (Prone) { if (!Moving) Hero->Do_Action(DO_FIRE_PRONE, true); }
	else if (!Moving) Hero->Do_Action(DO_FIRE_WEAPON, true);
}

// How far to throw: the cursor's distance from the window centre, as a share of half the window height.
static int Throw_Distance(void)
{
#ifdef OPS_TEST
	int d = (int)sqrt((double)TestAimX * TestAimX + (double)TestAimY * TestAimY);
	return max(0x0100, min(d, Tune.GrenadeRange));
#else
	int share = max(48, min(Input.AimDistance, 256));
	return Tune.GrenadeRange * share / 256;
#endif
}

// A grenade arcs over walls and lands near where it was thrown; the blast hurts everyone close by, the Commando too.
static void Throw(COORDINATE at, bool exact)
{
	COORDINATE from = Hero->Center_Coord();
	DirType dir = True_Dir(from, at);
	int dist = exact ? max(0x0100, min(Distance(from, at), Tune.GrenadeRange)) : Throw_Distance();
	COORDINATE land = Along(from, at, dist, 0);
	land = Coord_Move(land, (DirType)Roll(0, 255), Roll(0, dist / 24));		// a little scatter, more the further it goes
	CELL c = Coord_Cell(land);
	if (!Map.In_Radar(c)) return;
	BulletClass * bullet = new BulletClass(BULLET_HERO_GRENADE);
	if (bullet == NULL) return;
	bullet->Assign_Target(::As_Target(c));
	bullet->Payback = Hero;
	bullet->Strength = (short)Tune.GrenadeDamage;
	if (!bullet->Unlimbo(Along(from, at, 0x0040, 0), dir)) { delete bullet; return; }
	True_Aim(bullet, land);
	bullet->Payback = Hero;
	bullet->Strength = (short)Tune.GrenadeDamage;
	Sound_Effect(VOC_TOSS, from);
	Noise(land, 9);
	Grenades--;
	Thrown++;
	AimDir = dir;
	LastShot = Frame;
	Hero->PrimaryFacing.Set(dir);
	if (Prone) { if (!Moving) Hero->Do_Action(DO_FIRE_PRONE, true); }
	else if (!Moving) Hero->Do_Action(DO_FIRE_WEAPON, true);
}

#ifdef OPS_AIMLOG
void Log_Move(COORDINATE where)
{
	static int every;
	if (Enabled && ++every % 4 == 0) Aim_Log('M', 0, where, Input);
}
#endif

bool Mouse(int input_event, COORDINATE where)
{
	if (!Enabled) return false;
#ifdef OPS_AIMLOG
	{
		OpsInput in = Input;
		in.Size = sizeof(in);
		if (HudInput == NULL || !HudInput(&in)) in = Input;
		Aim_Log('C', input_event, where, in);
	}
#endif
	switch (input_event) {
		case INPUT_REQUEST_MOUSE_LEFT_CLICK:
		case INPUT_REQUEST_SELECT_AT_POSITION:
		case INPUT_REQUEST_COMMAND_AT_POSITION:
			Clicks++;
			if (where != 0) {
				ClickAt = where; ClickFrame = Frame; ClicksSeen = true;
				OpsInput now = Input;			// the click's own pixel, as it is right now: the frame's copy can be a frame old
				now.Size = sizeof(now);
				if (HudInput != NULL && (!HudInput(&now) || now.Width <= 0)) now = Input;
				if (now.Width > 0 && !now.MouseFree) View_Learn(now.ClickX, now.ClickY, where, View_Centre(), now.Width, now.Height);
			}
			if (Hero_Alive() && where != 0 && !Hud_Running() && Frame >= NextShot) { Fire(where); NextShot = Frame + Held_Gun().Rate; }	// no overlay: fire where clicked
			return true;
		case INPUT_REQUEST_MOUSE_RIGHT_DOWN:
		case INPUT_REQUEST_MOUSE_RIGHT_CLICK:
		case INPUT_REQUEST_MOUSE_AREA:
		case INPUT_REQUEST_MOUSE_AREA_ADDITIVE:
		case INPUT_REQUEST_SELL_AT_POSITION:
			return true;					// no orders, no selecting: the Commando is driven from the keyboard
		default:
			return false;
	}
}

/* ---------------------------------------------------------------- sight */
// The start's choice: fog of war (line of sight), or the whole map shown for good (the mod's sight off).
static void Choose_View(HouseClass * player, bool all)
{
	ViewChosen = true;
	if (!all) { SightMode = SIGHT_LOS; return; }
	SightMode = SIGHT_OFF;
	if (player == NULL) return;
	for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++)
		for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) Map.Map_Cell(XY_Cell(x, y), player, false);
}

static void Update_Sight(HouseClass * player)
{
	if (SightMode == SIGHT_OFF) return;
	TechnoClass * body = Body();
	COORDINATE eye = body->Center_Coord();
	int hx = Cell_X(Coord_Cell(eye)), hy = Cell_Y(Coord_Cell(eye));
	bool high = body->What_Am_I() == RTTI_AIRCRAFT && ((AircraftClass *)body)->Altitude > 0;	// flying: sees over everything
	int r = Tune.Sight + (high ? 4 : (body != Hero ? 1 : 0));
	int x0 = Map.MapCellX - 1, y0 = Map.MapCellY - 1, x1 = Map.MapCellX + Map.MapCellWidth, y1 = Map.MapCellY + Map.MapCellHeight;
	static unsigned char Before[MAP_CELL_TOTAL];		// mapped + 2 * visible, to repaint what changed
	for (int y = y0; y <= y1; y++) {
		for (int x = x0; x <= x1; x++) {
			CellClass & cell = Map[XY_Cell(x, y)];
			Before[XY_Cell(x, y)] = (cell.Is_Mapped(player) ? 1 : 0) | (cell.Is_Visible(player) ? 2 : 0);
		}
	}
	for (int y = y0; y <= y1; y++) {
		for (int x = x0; x <= x1; x++) {
			CellClass & cell = Map[XY_Cell(x, y)];
			int ddx = x - hx, ddy = y - hy;
			bool see = ddx * ddx + ddy * ddy <= r * r && (high || Clear_Line(eye, Cell_Coord(XY_Cell(x, y))));
			if (see) cell.Set_Mapped(player, true);
			else if (SightMode == SIGHT_LOS) cell.Set_Mapped(player, false);
		}
	}
	// Like the game's own Map_Cell: an unmapped cell whose neighbours make a pattern with no edge piece (shadow -1)
	// is opened up as well, or the classic graphics draw broken pieces there.
	for (int pass = 0; pass < 4; pass++) {
		bool changed = false;
		for (int y = y0 + 1; y < y1; y++) {
			for (int x = x0 + 1; x < x1; x++) {
				CellClass & cell = Map[XY_Cell(x, y)];
				if (cell.Is_Mapped(player)) continue;
				if (Map.Cell_Shadow(XY_Cell(x, y), player) == -1) { cell.Set_Mapped(player, true); changed = true; }
			}
		}
		if (!changed) break;
	}
	// The soft edge: an unmapped cell next to a mapped one is "visible", and the game draws a shroud edge on it.
	for (int y = y0; y <= y1; y++) {
		for (int x = x0; x <= x1; x++) {
			CellClass & cell = Map[XY_Cell(x, y)];
			bool edge = false;
			if (!cell.Is_Mapped(player)) {
				for (int j = -1; j <= 1 && !edge; j++) for (int i = -1; i <= 1 && !edge; i++) {
					int nx = x + i, ny = y + j;
					if ((i || j) && nx >= 0 && ny >= 0 && nx < MAP_CELL_W && ny < MAP_CELL_H && Map[XY_Cell(nx, ny)].Is_Mapped(player)) edge = true;
				}
			}
			bool visible = cell.Is_Mapped(player) || (edge && Map.Cell_Shadow(XY_Cell(x, y), player) >= 0);
			if (cell.Is_Visible(player) != visible) cell.Set_Visible(player, visible);
		}
	}
	// The classic graphics only repaint cells flagged as changed. A cell's shroud edge depends on its neighbours, so
	// flag those too.
	for (int y = y0; y <= y1; y++) {
		for (int x = x0; x <= x1; x++) {
			CellClass & cell = Map[XY_Cell(x, y)];
			unsigned char now = (cell.Is_Mapped(player) ? 1 : 0) | (cell.Is_Visible(player) ? 2 : 0);
			if (now == Before[XY_Cell(x, y)]) continue;
			for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
				int nx = x + i, ny = y + j;
				if (nx >= 0 && ny >= 0 && nx < MAP_CELL_W && ny < MAP_CELL_H) Map[XY_Cell(nx, ny)].Redraw_Objects(true);
			}
		}
	}
}

/* ---------------------------------------------------------------- the start */
static int Count_House(HouseClass * h)
{
	int n = 0;
	for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->House == h && Infantry.Ptr(i)->Strength > 0) n++;
	return n;
}
static int EnemyStart;

static void Clear_House(HouseClass * h)
{
	for (int i = Units.Count() - 1; i >= 0; i--) if (Units.Ptr(i)->House == h) delete Units.Ptr(i);
	for (int i = Infantry.Count() - 1; i >= 0; i--) if (Infantry.Ptr(i)->House == h) delete Infantry.Ptr(i);
	for (int i = Aircraft.Count() - 1; i >= 0; i--) if (Aircraft.Ptr(i)->House == h) delete Aircraft.Ptr(i);
	for (int i = Buildings.Count() - 1; i >= 0; i--) if (Buildings.Ptr(i)->House == h) delete Buildings.Ptr(i);
}

// "E1:1234,E3:1300": a type name and a cell, comma separated.
template <class F> static void Each_Entry(char const * list, F place)
{
	char copy[512];
	strncpy(copy, list, sizeof(copy) - 1);
	copy[sizeof(copy) - 1] = 0;
	for (char * item = strtok(copy, ","); item != NULL; item = strtok(NULL, ",")) {
		char * colon = strchr(item, ':');
		if (colon == NULL) continue;
		*colon = 0;
		while (*item == ' ') item++;
		place(item, (CELL)atoi(colon + 1));
	}
}

static void Place_Enemies(HouseClass * enemy)
{
	HousesType owner = enemy->Class->House;
	Each_Entry(BuildingList, [&](char const * name, CELL cell) {
		StructType type = BuildingTypeClass::From_Name(name);
		if (type == STRUCT_NONE) return;
		BuildingClass * b = new BuildingClass(type, owner);
		if (b != NULL && !b->Unlimbo(Cell_Coord(cell))) delete b;
	});
	Each_Entry(EnemyList, [&](char const * name, CELL cell) {
		InfantryType type = InfantryTypeClass::From_Name(name);
		if (type == INFANTRY_NONE) return;
		InfantryClass * t = new InfantryClass(type, owner);
		if (t == NULL) return;
		if (!Scan_Place_Object(t, cell)) { delete t; return; }
		t->Assign_Mission(MISSION_GUARD);
	});
}

static void Start_Campaign(HouseClass * player);

static void Start(void)
{
	Started = true;
	HouseClass * player = Player();
	if (player == NULL) return;
	for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
		HouseClass * house = HouseClass::As_Pointer(h);
		if (house != NULL && house->IsActive) Clear_House(house);
	}
	if (Campaign) {
		player->Credits = Tune.Cash;
		player->Tiberium = 0;
		Start_Campaign(player);
		return;
	}
	HouseClass * enemy = Enemy();
	if (enemy != NULL) {
		enemy->Make_Enemy(player->Class->House);
		player->Make_Enemy(enemy->Class->House);
		enemy->Credits = 0;
		Place_Enemies(enemy);
		EnemyStart = Count_House(enemy);
	}
	player->Credits = Tune.Cash;
	player->Tiberium = 0;
	Spawn_Hero(player);
	Tell("W A S D to move, Shift to run, left mouse to fire, right mouse or G for a grenade. F5 camera, F6 sight, F7 mouse to the game and back.", 14);
}

/* ---------------------------------------------------------------- the war: places, officers, rides, air support, shops */
#include "world.inl"
#include "react.inl"
#include "war.inl"
#include "vehicle.inl"
#include "support.inl"
#include "market.inl"
#include "menu.inl"

/* ---------------------------------------------------------------- every frame */
static void Toggles(void)
{
	if (!ToggleSynced && Input.Focused) {			// presses from an earlier match do not count
		SeenMarket = Input.MarketClicks;
		memcpy(SeenToggles, Input.Toggles, sizeof(SeenToggles));
		ToggleSynced = true;
	}
	for (int i = 0; ToggleSynced && i < OPS_TOGGLES; i++) {
		if (Input.Toggles[i] == SeenToggles[i]) continue;
		SeenToggles[i] = Input.Toggles[i];
		char text[96];
		switch (i) {
			case OPS_TOGGLE_CAMERA:
				CameraMode = (CameraMode + 1) % CAMERA_MODES;
				sprintf(text, "Camera %s.", CameraName[CameraMode]);
				Tell(text, 3);
				CameraAt = 0;
				break;
			case OPS_TOGGLE_SIGHT:
				SightMode = (SightMode + 1) % SIGHT_MODES;
				sprintf(text, "Sight: %s.", SightName[SightMode]);
				Tell(text, 3);
				break;
			case OPS_TOGGLE_MOUSE:
				Tell(Input.MouseFree ? "Mouse released to the game. F7 to take it back." : "Mouse back to the Commando.", 3);
				break;
		}
	}
}

// Where to shoot: the latest forwarded click if there is a fresh one; otherwise toward the cursor from the window centre.
static bool Aim(COORDINATE & at, bool & exact)
{
	exact = false;
	AimLearned = false;
	// The latest click pins the view; the cursor has moved on since, so aim where it is now, not where it was.
	if (Aim_Cursor(at)) {
#ifdef OPS_AIMLOG
		Aim_Log('S', 0, at, Input);
#endif
		exact = true;
		return true;
	}
	if (ClicksSeen && Frame - ClickFrame <= 4 && ClickAt != 0 && Distance(Body()->Center_Coord(), ClickAt) >= 0x0020) {
		at = ClickAt;
		exact = true;
		return true;
	}
	bool ok = Aim_Point(at);		// no fresh click (the game missed some): the learned view, or from the window centre
	exact = AimLearned;
	return ok;
}

/*
** The game moves its camera only when told, at most once a game frame (15 a second). Smooth mode eases the camera
** toward a point a little ahead of where the Commando is heading: each frame it covers CameraLerp percent of the gap,
** so it speeds up and slows down gently instead of jumping. It sits still while he stands still.
*/
static int CamX, CamY;				// smooth camera centre, in 1/16ths of a lepton
static int VelX, VelY;				// his motion, smoothed, 1/16ths of a lepton a frame
static COORDINATE LastBody;
static void Camera(HouseClass * player)
{
	if (CameraMode == CAMERA_FREE) return;
	COORDINATE c = Body()->Center_Coord();
	if (CameraMode == CAMERA_TIGHT) {
		if (c != LastCamera) { Ops_Center_Camera(player, c); LastCamera = c; }
		return;
	}
	int mx = (Coord_X(c) - Coord_X(LastBody)) * 16, my = (Coord_Y(c) - Coord_Y(LastBody)) * 16;
	if (CameraAt == 0 || abs(mx) > 0x0200 * 16 || abs(my) > 0x0200 * 16) {		// start, respawn, teleport: snap
		CamX = Coord_X(c) * 16; CamY = Coord_Y(c) * 16;
		VelX = VelY = 0;
		LastBody = CameraAt = c;
		Ops_Center_Camera(player, c);
		CameraSent = Frame;
		return;
	}
	LastBody = c;
	VelX += (mx - VelX) / 4;
	VelY += (my - VelY) / 4;
	int tx = Coord_X(c) * 16 + VelX * Tune.CameraLead, ty = Coord_Y(c) * 16 + VelY * Tune.CameraLead;
	int dx = tx - CamX, dy = ty - CamY;
	if (abs(dx) <= Tune.CameraBox * 16 && abs(dy) <= Tune.CameraBox * 16) return;	// close enough: hold still
	CamX += dx * Tune.CameraLerp / 100;
	CamY += dy * Tune.CameraLerp / 100;
	COORDINATE want = XY_Coord(CamX / 16, CamY / 16);
	if (Distance(want, CameraAt) < 3) return;
	CameraAt = want;
	Ops_Center_Camera(player, CameraAt);
	CameraSent = Frame;
}

// 1 2 3 4 pick a gun, Q the next one. A gun switched to is ready after half its own wait, or the wait in hand.
static int LastKeys, LastDigits;
static void Switch_Gun(void)
{
	int pressed = Input.Keys & ~LastKeys;
	LastKeys = Input.Keys;
	if (MenuOpen != MENU_NONE) return;			// the number keys pick menu rows
	int want = CurGun;
	if (pressed & OPS_KEY_WEAPON1) want = GUN_PISTOL;
	if (pressed & OPS_KEY_WEAPON2) want = GUN_SMG;
	if (pressed & OPS_KEY_WEAPON3) want = GUN_RIFLE;
	if (pressed & OPS_KEY_WEAPON4) want = GUN_SNIPER;
	int digits = Input.Digits & ~LastDigits;
	LastDigits = Input.Digits;
	if (digits & (1 << 5)) want = GUN_ROCKET;
	if (digits & (1 << 6)) want = GUN_FLAME;
	if (pressed & OPS_KEY_NEXT_WEAPON) {
		want = CurGun;
		for (int step = 1; step < GUN_COUNT; step++) if (Owned & (1 << ((CurGun + step) % GUN_COUNT))) { want = (CurGun + step) % GUN_COUNT; break; }
	}
	if (!(Owned & (1 << want))) { Tell("You don't have that gun. Buy it at your barracks.", 2); return; }
	if (want == CurGun) return;
	CurGun = want;
	NextShot = max(NextShot, Frame + Guns[CurGun].Rate / 2);
	Sound_Effect(VOC_BUTTON, Hero->Center_Coord());
}

static void Pay_Bounties(HouseClass * player)
{
	HouseClass * enemy = Enemy();
	int paid = 0;
	if (Campaign) {								// soldiers and vehicles, and buildings for more
		if (Foe == HOUSE_NONE) { Kills = 0; return; }
		int units = (int)player->UnitsKilled[Foe], buildings = (int)player->BuildingsKilled[Foe];
		Kills = units + buildings;
		paid = max(0, units - PaidKills) * Tune.Bounty + max(0, buildings - PaidBuildings) * Tune.BuildingBounty;
		PaidKills = units;
		PaidBuildings = buildings;
		Earned += max(0, paid);
	} else {
		Kills = enemy != NULL ? max(0, EnemyStart - Count_House(enemy)) : 0;
		if (Kills <= PaidKills) return;
		paid = (Kills - PaidKills) * Tune.Bounty;
		PaidKills = Kills;
	}
	if (paid <= 0) return;
	player->Refund_Money(paid);
	char text[64];
	sprintf(text, "Bounty: $%d", paid);
	Tell(text, 2);
}

static void Hud_Send(HouseClass * player)
{
	if (!Hud_Running()) return;
	OpsView v;
	memset(&v, 0, sizeof(v));
	v.Size = sizeof(v);
	v.Heading = -1;
	v.MapClicks = Clicks;
	if (Hero_Alive()) { v.Health = Hero->Strength; v.MaxHealth = Hero->Class_Of().MaxStrength; }
	strcpy(v.Weapon, Held_Gun().Name);
	v.WeaponSlot = CurGun;
	v.WeaponCount = GUN_COUNT;
	v.Kills = Kills;
	v.Cash = player->Available_Money();
	v.Grenades = Hero_Alive() ? Grenades : 0;
	v.MaxGrenades = Tune.Grenades;
	if (Hero_Alive() && Riding() == NULL && Moving && !Prone && (Input.Keys & OPS_KEY_RUN)) v.Buffs |= OPS_BUFF_SPRINT;
	if (Hero_Alive() && Prone && RideTarget == TARGET_NONE) v.Buffs |= OPS_BUFF_PRONE;
	long wait = NextShot - Frame;
	int rate = Held_Gun().Rate;
	v.Reload = wait > 0 && rate > 0 ? (int)(min(wait, (long)rate) * 100 / rate) : 0;
	long gwait = NextGrenade - Frame;
	v.GrenadeReload = gwait > 0 && Tune.GrenadeRate > 0 ? (int)(gwait * 100 / Tune.GrenadeRate) : 0;
	// The stats box: label and value, split by a tab.
	if (!Hero_Alive() && RespawnAt) sprintf(v.Lines[v.LineCount++], "Back in	%ld s", (RespawnAt - Frame) / Second + 1);
	if (MouseFree) sprintf(v.Lines[v.LineCount++], "Mouse freed	F7 takes it back");
	sprintf(v.Lines[v.LineCount++], "Kills	%d", Kills);
	sprintf(v.Lines[v.LineCount++], "Cash earned	$%d", Earned);
	sprintf(v.Lines[v.LineCount++], "Contracts done	%d", ContractsDone);
	if (Shots > 0) sprintf(v.Lines[v.LineCount++], "Accuracy	%d%%", Hits * 100 / Shots);
	Market_View(v);
	Hud_World(v, player);
	HudUpdate(&v);
}

void AI(void)
{
	if (!Enabled) return;
	if (!Started) { Start(); return; }
	HouseClass * player = Player();
	if (player == NULL) return;
	Tick_Clock();
#ifdef OPS_TEST
	if (Watched != NULL) {
		if (!Watched->IsActive || Watched->IsInLimbo) { LastImpact = WatchedLast; Watched = NULL; }
		else WatchedLast = Watched->Coord;
	}
#endif
	Read_Input();
#ifdef OPS_AIMLOG
	if (Hero_Alive() && Frame % 3 == 0) { COORDINATE seen = 0; Aim_Cursor(seen); Aim_Log('F', 0, seen, Input); }
#endif
	Pressed = Input.Keys & ~PrevKeys;
	PrevKeys = Input.Keys;
	Toggles();
	Pay_Bounties(player);
	if (Campaign) {
		World_AI(player);
		if (Side == HOUSE_NONE) { Hud_Send(player); return; }
	}
	Market_AI(player);

	if (!Hero_Alive()) {
		if (RespawnAt == 0) { RespawnAt = Frame + 3 * Second; Tell("The Commando is down. Back in 3 seconds.", 3); }
		else if (Frame >= RespawnAt) { RespawnAt = 0; Forgive(player); Spawn_Hero(player); }
		Hud_Send(player);
		return;
	}
	// Health comes back slowly, in a vehicle too, but not until five seconds after the last hit.
	static int regen;
	if (Hero->Strength < LastHp) HurtAt = Frame;
	if (Frame - HurtAt >= 5 * Second) regen += Tune.Regen;
	if (regen >= Second) {
		int max_hp = Hero->Class_Of().MaxStrength;
		if (Hero->Strength < max_hp) Hero->Strength = (short)min(max_hp, Hero->Strength + regen / Second);
		regen %= Second;
	}
	LastHp = Hero->Strength;
	if (Pressed & OPS_KEY_PRONE) Set_Prone(!Prone);
	if (Pressed & OPS_KEY_USE) Use(player);
	if (HijackOf != TARGET_NONE) Hijack(player);
	Support_Keys(Pressed);
	if (!(Input.Keys & OPS_KEY_FIRE)) FireLatch = false;
	COORDINATE at;
	bool exact;
	if (Armed >= 0 && (Input.Keys & OPS_KEY_FIRE) && !FireLatch && Aim(at, exact)) {	// the click calls in the strike
		Call_Support(Armed, at, player);
		FireLatch = true;
	}

	if (Ride_AI(player)) {
		TechnoClass * v = Riding();
		if (v != NULL && Is_Harvester(v)) {
			if (Input.Keys & OPS_KEY_FIRE) { if (!FireLatch) Harvest(v, player); }
		} else if (v != NULL && !FireLatch) {
			if ((Input.Keys & OPS_KEY_FIRE) && Aim(at, exact)) Ride_Fire(v, 0, at);
			if ((Input.Keys & OPS_KEY_GRENADE) && Aim(at, exact)) { if (Has_Barrage(v)) Barrage(v, at); else Ride_Fire(v, 1, at); }
		}
		Barrage_AI(v);
		Camera(player);
		Update_Sight(player);
		Hud_Send(player);
		return;
	}
	if (!Hero_Alive() || HijackOf != TARGET_NONE) {	// wrestling the driver: no walking or shooting
		if (Hero_Alive()) {
			if (Hero->Doing == DO_WALK) Hero->Do_Action(DO_STAND_READY, true);
			Camera(player);
			Update_Sight(player);
		}
		Hud_Send(player);
		return;
	}

	Move_Hero();
	if (!Hero_Alive()) return;
	Switch_Gun();

	if ((Input.Keys & OPS_KEY_FIRE) != 0 && !FireLatch && Frame >= NextShot && Aim(at, exact)) {
		Fire(at);
		NextShot = Frame + Held_Gun().Rate;
	}
	if ((Input.Keys & OPS_KEY_GRENADE) != 0 && Grenades > 0 && Frame >= NextGrenade && Aim(at, exact)) {
		Throw(at, exact);
		NextGrenade = Frame + Tune.GrenadeRate;
	}
	Camera(player);
	Update_Sight(player);
	Hud_Send(player);
}

#include "save.inl"

}	// namespace Ops

/* ---------------------------------------------------------------- test console */
#ifdef OPS_TEST
using namespace Ops;


extern "C" __declspec(dllexport) void __cdecl CNC_Handle_Input(InputRequestEnum input_event, unsigned char special_key_flags, unsigned __int64 player_id, int x1, int y1, int x2, int y2);
extern "C" __declspec(dllexport) int __cdecl OPS_Test_Command(const char * cmd, int a, int b, char * out, int size)
{
	out[0] = 0;
	if (!strcmp(cmd, "keys")) { TestKeys = a; return 1; }
	if (!strcmp(cmd, "expect_ride_facing")) {	// expect_ride_facing D T: the ride is drawn facing D (0 north, 64 east, 128 south) within T
		TechnoClass * v = Alive(RideTarget);
		if (v == NULL) return 0;
		int f = Is_Flyer(v) ? (int)((AircraftClass *)v)->SecondaryFacing.Current() : (int)((FootClass *)v)->PrimaryFacing.Current();
		int diff = abs((int)(signed char)(f - a));
		_snprintf(out, size, "facing=%d", f);
		return diff <= b;
	}
	if (!strcmp(cmd, "expect_turret")) {		// expect_turret D HULL: the ride's turret faces D within 8, its hull HULL within 8 (-1: any)
		TechnoClass * v = Alive(RideTarget);
		if (v == NULL || v->What_Am_I() != RTTI_UNIT) return 0;
		int t = (int)((UnitClass *)v)->SecondaryFacing.Current(), h = (int)((UnitClass *)v)->PrimaryFacing.Current();
		_snprintf(out, size, "turret=%d hull=%d", t, h);
		return abs((int)(signed char)(t - a)) <= 8 && (b < 0 || abs((int)(signed char)(h - b)) <= 8);
	}
	if (!strcmp(cmd, "prone")) { Set_Prone(a != 0); _snprintf(out, size, "prone=%d engine=%d", Prone, Hero_Alive() ? (int)Hero->IsProne : -1); return Prone == (a != 0); }	// prone 1/0: lie down, get up
	if (!strcmp(cmd, "hit_chance")) { int c = Hit_Chance(a * 256); _snprintf(out, size, "chance=%d prone=%d", c, Prone); return c >= b; }	// hit_chance CELLS N: at least N percent
	if (!strcmp(cmd, "aim")) { TestAimX = a; TestAimY = b; return 1; }
	if (!strcmp(cmd, "sight")) { SightMode = a; return 1; }
	if (!strcmp(cmd, "hero")) {
		if (!Hero_Alive()) { _snprintf(out, size, "no hero"); return 0; }
		COORDINATE c = Hero->Coord;
		_snprintf(out, size, "x=%d y=%d cell=%d,%d hp=%d doing=%d", Coord_X(c), Coord_Y(c), Cell_X(Coord_Cell(c)), Cell_Y(Coord_Cell(c)), (int)Hero->Strength, (int)Hero->Doing);
		return 1;
	}
	if (!strcmp(cmd, "teleport")) {			// teleport X Y: put the Commando on that cell
		if (!Hero_Alive()) return 0;
		Hero->Mark(MARK_UP);
		Hero->Clear_Occupy_Bit(Hero->Coord);
		Hero->Coord = Cell_Coord(XY_Cell(a, b));
		HeroVX = HeroVY = 0;
		Hero->Set_Occupy_Bit(Hero->Coord);
		Hero->Mark(MARK_DOWN);
		return 1;
	}
	if (!strcmp(cmd, "expect_x_above")) { int x = Hero_Alive() ? Coord_X(Hero->Coord) : -1; _snprintf(out, size, "x=%d", x); return x > a; }
	if (!strcmp(cmd, "expect_x_below")) { int x = Hero_Alive() ? Coord_X(Hero->Coord) : 1 << 30; _snprintf(out, size, "x=%d", x); return x < a; }
	if (!strcmp(cmd, "expect_y_above")) { int y = Hero_Alive() ? Coord_Y(Hero->Coord) : -1; _snprintf(out, size, "y=%d", y); return y > a; }
	if (!strcmp(cmd, "expect_shots")) { _snprintf(out, size, "shots=%d hits=%d misses=%d", Shots, Hits, Misses); return Shots >= a && Hits >= b; }
	if (!strcmp(cmd, "rolls")) {				// rolls N P: how many of N rolls of 1-100 come up P or under
		int n = 0;
		char seq[64] = "";
		for (int i = 0; i < a; i++) { int r = Roll(1, 100); if (r <= b) n++; if (i < 10) sprintf(seq + strlen(seq), "%d ", r); }
		_snprintf(out, size, "%d of %d  first: %s", n, a, seq);
		return 1;
	}
	if (!strcmp(cmd, "expect_clean_shroud")) {	// no shroud edge the classic graphics cannot draw
		HouseClass * p = Player();
		if (p == NULL) return 0;
		int bad = 0, edges = 0;
		for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++) for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) {
			CELL c = XY_Cell(x, y);
			if (Map[c].Is_Mapped(p)) continue;
			int sh = Map.Cell_Shadow(c, p);
			if (Map[c].Is_Visible(p)) { edges++; if (sh < 0) bad++; }
			else if (sh == -1) bad++;
		}
		_snprintf(out, size, "edges=%d bad=%d", edges, bad);
		return edges > 0 && bad == 0;
	}
	if (!strcmp(cmd, "expect_weapon")) { _snprintf(out, size, "%s", Guns[CurGun].Name); return CurGun == a; }
	if (!strcmp(cmd, "enemies")) {				// each enemy soldier: cell, mission, whether he has a target, line to the hero
		char * w = out;
		for (int i = 0; i < Infantry.Count() && w - out < size - 64; i++) {
			InfantryClass * t = Infantry.Ptr(i);
			if (t == Hero || t->House->IsHuman) continue;
			CELL c = Coord_Cell(t->Coord);
			w += sprintf(w, "[%d,%d m%d t%d clear%d] ", Cell_X(c), Cell_Y(c), (int)t->Mission, t->TarCom != TARGET_NONE, Hero_Alive() ? (int)Clear_Line(t->Center_Coord(), Hero->Center_Coord()) : -1);
		}
		return 1;
	}
	if (!strcmp(cmd, "weapon")) { if (a < 0 || a >= GUN_COUNT) return 0; CurGun = a; _snprintf(out, size, "%s", Guns[a].Name); return 1; }
	if (!strcmp(cmd, "gun_chance")) {			// gun_chance GUN DISTANCE: percent standing still
		if (a < 0 || a >= GUN_COUNT) return 0;
		int keep = CurGun; bool moving = Moving;
		CurGun = a; Moving = false;
		int c = Hit_Chance(b);
		CurGun = keep; Moving = moving;
		_snprintf(out, size, "%s %d%%", Guns[a].Name, c);
		return c;
	}
	if (!strcmp(cmd, "expect_rolled")) { _snprintf(out, size, "hits=%d misses=%d", Hits, Misses); return Hits + Misses >= a; }
	// The war map
	if (!strcmp(cmd, "expect_mapped")) {			// expect_mapped P: at least P percent of the map is open to the player
		HouseClass * p = Player(); if (!p) return 0;
		int n = 0, open = 0;
		for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++)
			for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) { n++; if (Map[XY_Cell(x, y)].Is_Mapped(p)) open++; }
		_snprintf(out, size, "mapped=%d%%", n ? open * 100 / n : 0);
		return n && open * 100 / n >= a;
	}
	if (!strcmp(cmd, "side")) { HouseClass * p = Player(); if (!p || Side != HOUSE_NONE) return 0; ViewChosen = true; Close_Menu(); Choose_Side(a == 2 ? HOUSE_BAD : HOUSE_GOOD); _snprintf(out, size, "side=%s officers=%d", Side_Name(Side), OfficerCount); return Hero_Alive(); }
	if (!strcmp(cmd, "expect_menu")) { _snprintf(out, size, "menu=%d rows=%d", MenuOpen, RowCount); return MenuOpen == a; }
	if (!strcmp(cmd, "use")) { HouseClass * p = Player(); if (!p) return 0; Use(p); _snprintf(out, size, "menu=%d riding=%d hijack=%d", MenuOpen, RideTarget != TARGET_NONE, HijackOf != TARGET_NONE); return 1; }
	if (!strcmp(cmd, "pick")) { HouseClass * p = Player(); if (!p || a < 1 || a > RowCount) return 0; int before = Bought; _snprintf(out, size, "%s", Rows[a - 1].Text); Buy(a - 1, p); return Bought > before; }
	if (!strcmp(cmd, "cash")) { HouseClass * p = Player(); if (!p) return 0; p->Credits = a; return 1; }
	if (!strcmp(cmd, "expect_owned")) { _snprintf(out, size, "owned=%d gun=%d", Owned, CurGun); return (Owned & a) == a; }
	if (!strcmp(cmd, "expect_officers")) { _snprintf(out, size, "officers=%d dead=%d won=%d", OfficerCount, OfficersDead, Won); return OfficerCount >= a && OfficersDead >= b; }
	if (!strcmp(cmd, "expect_flags")) {			// expect_flags N: N officer flags on the map
		int n = 0;
		for (int i = 0; i < Anims.Count(); i++) if (*Anims.Ptr(i) == ANIM_FLAG && Anims.Ptr(i)->IsActive) n++;
		_snprintf(out, size, "flags=%d", n);
		return n == a;
	}
	if (!strcmp(cmd, "qte")) {				// qte 1: press the key the hijack wants; qte 0: a wrong one
		HouseClass * p = Player(); if (!p || HijackOf == TARGET_NONE) return 0;
		Pressed = a ? HijackKeys[HijackWant] : HijackKeys[(HijackWant + 1) & 3];
		Hijack(p); Pressed = 0;
		_snprintf(out, size, "hijack=%d step=%d riding=%d fails=%d", HijackOf != TARGET_NONE, HijackStep, RideTarget != TARGET_NONE, HijackFails);
		return 1;
	}
	if (!strcmp(cmd, "hitlist")) { Pressed = OPS_KEY_HITLIST; HouseClass * p = Player(); if (p) World_AI(p); Pressed = 0; _snprintf(out, size, "menu=%d rows=%d %s", MenuOpen, RowCount, RowCount ? Rows[0].Text : ""); return 1; }
	if (!strcmp(cmd, "kill_officers")) {		// kill_officers N: the first N officers drop dead
		for (int i = 0; i < OfficerCount && i < a; i++) { TechnoClass * t = Alive(Officers[i].Who); if (t) { int d = 10000; t->Take_Damage(d, 0, WARHEAD_HE, Hero); } }
		return 1;
	}
	if (!strcmp(cmd, "expect_won")) { _snprintf(out, size, "won=%d dead=%d of %d", Won, OfficersDead, OfficerCount); return Won == (a != 0); }
	if (!strcmp(cmd, "accept")) { if (a < 0 || a >= MAX_OFFERS || Offers[a].Kind == JOB_NONE) return 0; _snprintf(out, size, "%s", Offers[a].Text); bool ok = Accept(Offers[a]); if (ok) Roll_Offer(Offers[a]); return ok; }
	if (!strcmp(cmd, "expect_jobs")) { int n = 0; for (int k = 0; k < MAX_JOBS; k++) n += Jobs[k].Kind != JOB_NONE; _snprintf(out, size, "jobs=%d", n); return n == a; }
	if (!strcmp(cmd, "finish_jobs")) {			// every target of the active contracts dies
		for (int k = 0; k < MAX_JOBS; k++) {
			Contract & j = Jobs[k];
			TARGET list[MAX_SQUAD + 1]; int n = 0;
			if (j.Kind == JOB_KILL) list[n++] = Officers[j.Officer].Who;
			if (j.Kind == JOB_DESTROY) list[n++] = j.Target;
			if (j.Kind == JOB_CLEAR) for (int i = 0; i < MAX_SQUAD; i++) list[n++] = j.Squad[i];
			for (int i = 0; i < n; i++) { TechnoClass * t = Alive(list[i]); if (t) { int d = 30000; t->Take_Damage(d, 0, WARHEAD_HE, Hero); } }
		}
		return 1;
	}
	if (!strcmp(cmd, "expect_patrols")) { int n = Patrol_Count(0) + Patrol_Count(1); _snprintf(out, size, "patrols=%d", n); return n >= a; }
	if (!strcmp(cmd, "goto_shop")) {			// goto_shop MENU_KIND: stand beside the nearest such shop of our side
		if (!Hero_Alive() || RideTarget != TARGET_NONE) return 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * b = Buildings.Ptr(i);
			if (Shop_Of(b) != a || b->House->Class->House != Side) continue;
			CELL c = Coord_Cell(b->Center_Coord());
			for (int r = 1; r < 5; r++) for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
				CELL t = XY_Cell(Cell_X(c) + dx, Cell_Y(c) + dy);
				if (!Map.In_Radar(t) || Hero->Can_Enter_Cell(t) != MOVE_OK) continue;
				Hero->Mark(MARK_UP); Hero->Clear_Occupy_Bit(Hero->Coord); Hero->Coord = Cell_Coord(t); Hero->Set_Occupy_Bit(Hero->Coord); Hero->Mark(MARK_DOWN);
				_snprintf(out, size, "at %d,%d", Cell_X(t), Cell_Y(t));
				return Near_Shop() == b;
			}
		}
		return 0;
	}
	if (!strcmp(cmd, "expect_radar")) {			// expect_radar N P: the radar map is on (1) or off (0); P 1: and the game's own radar is on (the radar post works)
		HouseClass * p = Player();
		int on = Radar_On(p) ? 1 : 0, own = p != NULL && p->Radar == RADAR_ON ? 1 : 0;
		_snprintf(out, size, "radar=%d own=%d power=%d drain=%d", on, own, p ? p->Power : 0, p ? p->Drain : 0);
		return on == a && (b == 0 || own == 1);
	}
	// view_learn PX PY: a click at that pixel on a made-up screen (camera at 64,64, mid-screen 400,300, 10 leptons a pixel)
	if (!strcmp(cmd, "view_learn")) { View_Learn(a, b, XY_Coord(64 * 256 + (a - 400) * 10, 64 * 256 + (b - 300) * 10), XY_Coord(64 * 256, 64 * 256)); _snprintf(out, size, "k16=%d", ViewK16); return 1; }
	if (!strcmp(cmd, "expect_view")) {			// expect_view PX PY: the learned view maps that pixel to the made-up screen's spot, within a lepton or two
		COORDINATE at = 0, cam = XY_Coord(64 * 256 + 512, 64 * 256 - 256);		// the camera has moved since
		bool ok = View_Point(a, b, cam, at);
		int wx = Coord_X(cam) + (a - 400) * 10, wy = Coord_Y(cam) + (b - 300) * 10;
		_snprintf(out, size, "ok=%d at=%d,%d want=%d,%d k16=%d", ok, Coord_X(at), Coord_Y(at), wx, wy, ViewK16);
		return ok && abs(Coord_X(at) - wx) <= 2 && abs(Coord_Y(at) - wy) <= 2;
	}
	if (!strcmp(cmd, "expect_clicks_all")) {		// expect_clicks_all (the harness is player 1000): a click on any cell of the map, sent the way the game sends it, is reported where it was made
		HouseClass * p = Player();
		if (p == NULL) return 0;
		int bad = 0, n = 0, fx = -1, fy = -1;
		for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++) for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) {
			ClickAt = 0;
			CNC_Handle_Input(INPUT_REQUEST_SELECT_AT_POSITION, 0, 1000, (x - Map.MapCellX) * CELL_PIXEL_W + 12 + Map.TacPixelX, (y - Map.MapCellY) * CELL_PIXEL_H + 12 + Map.TacPixelY, 0, 0);
			n++;
			if (Coord_Cell(ClickAt) != XY_Cell(x, y)) { if (bad++ == 0) { fx = x; fy = y; } }
		}
		ViewAnchored = false; ViewK16 = 0; OddK16 = 0; ClickAt = 0; ClicksSeen = false;
		_snprintf(out, size, "%d of %d wrong, first at %d,%d; the engine's view is %d by %d cells from pixel %d,%d", bad, n, fx, fy, Map.TacLeptonWidth / 256, Map.TacLeptonHeight / 256, Map.TacPixelX, Map.TacPixelY);
		return bad == 0;
	}
	if (!strcmp(cmd, "expect_edges")) {			// expect_edges L EVERY: a made-up 1920x1080 screen with a sidebar and a top bar, the camera walked
		// into each edge and corner, along it and back, the cursor never still, a click every EVERY frames: the cursor's spot stays within L
		const double K = 4.3, SIDE = 380, TOP = 60, W = 1920, H = 1080;		// leptons a pixel; the bars' pixels
		double left = Map.MapCellX * 256.0, top = Map.MapCellY * 256.0, right = left + Map.MapCellWidth * 256.0, bottom = top + Map.MapCellHeight * 256.0;
		double fw = (W - SIDE) * K, fh = (H - TOP) * K;			// the battlefield shown, in leptons
		static int const way[8][2] = {{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1}};
		int worst = 0, worst_way = 0, over = 0, seen = 0, silent = 0;
		for (int d = 0; d < 8; d++) {
			ViewAnchored = false; ViewK16 = 0; OddK16 = 0;		// a fresh start each time
			double cx = (left + right) / 2, cy = (top + bottom) / 2;
			if (way[d][0]) cx = way[d][0] > 0 ? right - fw : left + fw;
			if (way[d][1]) cy = way[d][1] > 0 ? bottom - fh : top + fh;
			for (int f = 0; f < 900; f++) {
				int vx = 0, vy = 0;							// into the edge, along it, stand, back out
				if (f >= 20 && f < 320) { vx = way[d][0] * 20; vy = way[d][1] * 20; }
				else if (f >= 320 && f < 420) { vx = way[d][1] * 20; vy = -way[d][0] * 20; }
				else if (f >= 500 && f < 860) { vx = -way[d][0] * 20; vy = -way[d][1] * 20; }
				cx = max(left + 128, min(right - 128, cx + vx)); cy = max(top + 128, min(bottom - 128, cy + vy));
				COORDINATE asked = XY_Coord((int)cx, (int)cy);
				double sx = max(left + fw / 2, min(right - fw / 2, cx)), sy = max(top + fh / 2, min(bottom - fh / 2, cy));	// where the game really stops
				int px = (int)(770 + 600 * sin(f * 0.13)), py = (int)(570 + 420 * cos(f * 0.09));
				double wx = sx + (px - (W - SIDE) / 2) * K, wy = sy + (py - TOP - (H - TOP) / 2) * K;
				if (f % b == 0) View_Learn(px, py, XY_Coord((int)wx, (int)wy), asked, (int)W, (int)H);
				if (f < 40) continue;
				COORDINATE at = 0;
				if (!View_Point(px, py, asked, at, (int)W, (int)H)) { silent++; continue; }
				int off = (int)max(fabs(Coord_X(at) - wx), fabs(Coord_Y(at) - wy));
				seen++;
				if (off > a) over++;
				if (off > worst) { worst = off; worst_way = d; }
			}
		}
		ViewAnchored = false; ViewK16 = 0; OddK16 = 0;
		_snprintf(out, size, "worst %d going way %d, %d of %d over, %d not known", worst, worst_way, over, seen, silent);
		return over == 0 && silent == 0;
	}
	if (!strcmp(cmd, "missile")) {				// missile: a SAM missile fired at the ride from a few cells north
		TechnoClass * v = Riding();
		if (v == NULL) return 0;
		BulletClass * m = new BulletClass(BULLET_SAM);
		if (m == NULL) return 0;
		m->Assign_Target(v->As_Target());
		m->Strength = 50;
		COORDINATE from = Coord_Move(v->Center_Coord(), DIR_N, 0x0500);
		if (!m->Unlimbo(from, DIR_S)) { delete m; return 0; }
		return 1;
	}
	if (!strcmp(cmd, "expect_decoyed")) { _snprintf(out, size, "decoyed=%d", Decoyed); return Decoyed >= a; }	// expect_decoyed N: flares drew off N missiles
	if (!strcmp(cmd, "ride_hurt")) { TechnoClass * v = Riding(); if (v == NULL) return 0; v->Strength = (short)max(1, v->Strength * (100 - a) / 100); return 1; }	// ride_hurt P: knock P percent off the ride
	if (!strcmp(cmd, "expect_ride_hp")) {		// expect_ride_hp LO HI: the ride's health, percent of full
		TechnoClass * v = Riding();
		if (v == NULL) return 0;
		int pct = v->Strength * 100 / v->Techno_Type_Class()->MaxStrength;
		_snprintf(out, size, "ride_hp=%d%% repairing=%d", pct, RepairPct);
		return pct >= a && pct <= b;
	}
	if (!strcmp(cmd, "expect_load")) { TechnoClass * v = Riding(); int n = Is_Harvester(v) ? ((UnitClass *)v)->Tiberium : -1; _snprintf(out, size, "load=%d", n); return n >= a && (b == 0 || n <= b); }	// expect_load LO HI: steps of Tiberium in the harvester
	if (!strcmp(cmd, "tiberium_here")) { TechnoClass * v = Riding(); if (v == NULL) return 0; CELL c = Coord_Cell(v->Coord); Map[c].Overlay = OVERLAY_TIBERIUM12; Map[c].OverlayData = 11; Map[c].Recalc_Attributes(); return Map[c].Land_Type() == LAND_TIBERIUM; }	// tiberium_here: a full Tiberium patch under the ride
	if (!strcmp(cmd, "ride_to")) { TechnoClass * v = Riding(); if (v == NULL) return 0; v->Mark(MARK_UP); v->Coord = Cell_Coord(XY_Cell(a, b)); v->Mark(MARK_DOWN); return 1; }	// ride_to X Y: put the ride there at once
	if (!strcmp(cmd, "expect_trace_all")) {		// expect_trace_all R: a soldier R cells off in each of 32 directions can be hit
		if (!Hero_Alive()) return 0;
		HouseClass * p = Player();
		HousesType foe = Foe != HOUSE_NONE ? Foe : (p != NULL && p->Class->House == HOUSE_GOOD ? HOUSE_BAD : HOUSE_GOOD);
		COORDINATE from = Hero->Center_Coord();
		int placed = 0, good = 0;
		char missed[128] = "";
		for (int d = 0; d < 32; d++) {
			InfantryClass * t = new InfantryClass(INFANTRY_E1, foe);
			if (t == NULL) continue;
			if (!Scan_Place_Object(t, Coord_Cell(Coord_Move(from, (DirType)(d * 8), a * 256)))) { delete t; continue; }
			if (!Clear_Line(from, t->Center_Coord())) { t->Limbo(); delete t; continue; }	// behind a wall: not a fair shot
			placed++;
			bool hit = false;
			for (int k = 0; k < 30 && !hit; k++) hit = Trace(from, Along(from, t->Center_Coord(), 12 * 256, 0)) == t->As_Target();
			if (hit) good++;
			else if (strlen(missed) < 100) sprintf(missed + strlen(missed), " %d", d * 8);
			t->Limbo();
			delete t;
		}
		_snprintf(out, size, "hit %d of %d; missed at%s", good, placed, missed);
		return placed > 12 && good == placed;
	}
	if (!strcmp(cmd, "own_all")) { Owned = (1 << GUN_COUNT) - 1; return 1; }		// own_all: every gun
	if (!strcmp(cmd, "put_soldier")) {			// put_soldier X Y: an enemy rifleman there, watched by expect_flamed
		HouseClass * p = Player(); if (!p) return 0;
		HousesType foe = Foe != HOUSE_NONE ? Foe : HOUSE_BAD;
		TechnoClass * t = Put(foe, "E1", XY_Cell(a, b), MISSION_SLEEP);
		TestVictim = t != NULL ? t->As_Target() : TARGET_NONE;
		return t != NULL;
	}
	if (!strcmp(cmd, "sure")) { TestSure = a != 0; return 1; }		// sure 1: every shot that is on target passes its hit roll
	if (!strcmp(cmd, "follow")) { TestFollow = true; TestFollowY = a; return 1; }	// follow DY: aim stays on the put soldier, DY leptons below his middle
	if (!strcmp(cmd, "march")) {				// march X Y: the put soldier walks there
		InfantryClass * t = (InfantryClass *)Alive(TestVictim);
		if (t == NULL) return 0;
		t->Assign_Mission(MISSION_MOVE);
		t->Assign_Destination(::As_Target(XY_Cell(a, b)));
		return 1;
	}
	if (!strcmp(cmd, "expect_hurt_soldier")) {
		TechnoClass * t = Alive(TestVictim);
		_snprintf(out, size, "strength=%d hits=%d misses=%d", t != NULL ? t->Strength : 0, Hits, Misses);
		return t == NULL || t->Strength < t->Techno_Type_Class()->MaxStrength;
	}
	if (!strcmp(cmd, "expect_flamed")) { bool dead = TestVictim != TARGET_NONE && Alive(TestVictim) == NULL; _snprintf(out, size, "victim dead=%d", dead); return dead; }
	if (!strcmp(cmd, "expect_hurt_at")) {		// expect_hurt_at X Y: the unit on that cell is hurt (or gone)
		TechnoClass * t = NULL;
		for (ObjectClass * o = Map[XY_Cell(a, b)].Cell_Occupier(); o != NULL; o = o->Next) if (o->What_Am_I() == RTTI_UNIT) t = (TechnoClass *)o;
		int hp = t != NULL ? t->Strength : 0, max_hp = t != NULL ? t->Techno_Type_Class()->MaxStrength : 1;
		_snprintf(out, size, "hp=%d of %d", hp, max_hp);
		return hp < max_hp;
	}
	if (!strcmp(cmd, "expect_along_all")) {		// expect_along_all L: a shot L cells long keeps its direction, whichever way, even at the map's edge
		if (!Hero_Alive()) return 0;
		COORDINATE from = Hero->Center_Coord();
		int bad = 0;
		char where[96] = "";
		for (int d = 0; d < 256; d += 8) {
			COORDINATE end = Along(from, Coord_Move(from, (DirType)d, 0x0100), a * 256, 0);
			int off = abs((int)(signed char)(True_Dir(from, end) - d));
			if (off > 3) { bad++; if (strlen(where) < 80) sprintf(where + strlen(where), " %d->%d", d, (int)True_Dir(from, end)); }
		}
		_snprintf(out, size, "wrong %d:%s", bad, where);
		return bad == 0;
	}
	if (!strcmp(cmd, "bullets")) {				// bullets: where the ride's shots are, and what they are after, in leptons from the ride
		TechnoClass * v = Riding();
		COORDINATE o = v != NULL ? v->Center_Coord() : (Hero_Alive() ? Hero->Center_Coord() : 0);
		int len = 0;
		out[0] = 0;
		for (int i = 0; i < Bullets.Count() && len < size - 40; i++) {
			BulletClass * b = Bullets.Ptr(i);
			if (!b->IsActive || b->IsInLimbo) continue;
			COORDINATE t = As_Coord(b->Ops_Target());
			len += _snprintf(out + len, size - len, " [%d,%d -> %d,%d]", Coord_X(b->Coord) - Coord_X(o), Coord_Y(b->Coord) - Coord_Y(o), Coord_X(t) - Coord_X(o), Coord_Y(t) - Coord_Y(o));
		}
		return 1;
	}
	if (!strcmp(cmd, "expect_last_impact")) {	// expect_last_impact DX DY: the ride's last shot went off there (from the ride), within half a cell
		TechnoClass * v = Riding();
		if (v == NULL || LastImpact == 0) return 0;
		int dx = Coord_X(LastImpact) - Coord_X(v->Center_Coord()), dy = Coord_Y(LastImpact) - Coord_Y(v->Center_Coord());
		_snprintf(out, size, "impact at %d,%d", dx, dy);
		return abs(dx - a) <= 0x80 && abs(dy - b) <= 0x80;
	}
	if (!strcmp(cmd, "officer_hit")) {			// officer_hit N: N damage (small arms, from the Commando) to the first officer, lying down if b is 1
		TechnoClass * t = OfficerCount > 0 ? Alive(Officers[0].Who) : NULL;
		if (t == NULL || !Hero_Alive()) { _snprintf(out, size, "no officer"); return 0; }
		if (b) ((InfantryClass *)t)->IsProne = true;
		int d = a;
		t->Take_Damage(d, 0, WARHEAD_SA, Hero);
		_snprintf(out, size, "officer hp=%d of %d", Alive(Officers[0].Who) ? (int)t->Strength : 0, (int)t->Techno_Type_Class()->MaxStrength);
		return 1;
	}
	if (!strcmp(cmd, "unflag_officers")) {		// unflag_officers: take every officer's flag away, as the game sometimes does
		int n = 0;
		for (int i = 0; i < Anims.Count(); i++) {
			AnimClass * an = Anims.Ptr(i);
			for (int k = 0; k < OfficerCount; k++) if (an->Object != NULL && an->Object->As_Target() == Officers[k].Who) { an->Detach(Officers[k].Who, true); n++; }
		}
		_snprintf(out, size, "removed %d", n);
		return 1;
	}
	if (!strcmp(cmd, "expect_ride_fired")) { _snprintf(out, size, "fired=%d", RideFired); return RideFired >= a; }	// expect_ride_fired N: the ride's gun really fired N rounds
	if (!strcmp(cmd, "expect_officer_flags")) {	// expect_officer_flags: every live officer has his flag
		int bad = 0, live = 0;
		for (int i = 0; i < OfficerCount; i++) { TechnoClass * t = Alive(Officers[i].Who); if (t == NULL || Officers[i].Dead) continue; live++; if (!Has_Flag(t)) bad++; }
		_snprintf(out, size, "officers %d, without a flag %d", live, bad);
		return live > 0 && bad == 0;
	}
	if (!strcmp(cmd, "expect_officer_alive")) { bool alive = OfficerCount > 0 && Alive(Officers[0].Who) != NULL; _snprintf(out, size, "alive=%d", alive); return alive == (a != 0); }
	if (!strcmp(cmd, "expect_sams")) {			// expect_sams G N: GDI (G 0) or Nod (G 1) has at least N SAM sites standing
		int n = 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * bl = Buildings.Ptr(i);
			if (bl->IsActive && !bl->IsInLimbo && *bl == STRUCT_SAM && bl->House->Class->House == (a ? HOUSE_BAD : HOUSE_GOOD)) n++;
		}
		_snprintf(out, size, "sams=%d", n);
		return n >= b;
	}
	if (!strcmp(cmd, "hit_post")) {				// hit_post: a big blast on every building of the player's; expect_post checks they stand
		HouseClass * p = Player();
		int n = 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * bl = Buildings.Ptr(i);
			if (bl->House != p) continue;
			int d = 5000; bl->Take_Damage(d, 0, WARHEAD_HE, NULL); bl->Sell_Back(1); n++;
		}
		_snprintf(out, size, "hit=%d", n);
		return n > 0;
	}
	if (!strcmp(cmd, "expect_post")) {			// expect_post N: the player owns N buildings, all at full strength
		HouseClass * p = Player();
		int n = 0, hurt = 0;
		for (int i = 0; i < Buildings.Count(); i++) {
			BuildingClass * bl = Buildings.Ptr(i);
			if (bl->House != p || !bl->IsActive || bl->IsInLimbo) continue;
			n++;
			if (bl->Strength < bl->Class_Of().MaxStrength || bl->Mission == MISSION_DECONSTRUCTION) hurt++;
		}
		_snprintf(out, size, "buildings=%d hurt_or_selling=%d", n, hurt);
		return n == a && hurt == 0;
	}
	if (!strcmp(cmd, "war_timers")) {			// war_timers F: garrisons refill and squads go out every F frames
		Tune.RefillEvery = Tune.RetakeEvery = max(1, a);
		NextRefill = NextRetake = Frame + Tune.RefillEvery;
		return 1;
	}
	if (!strcmp(cmd, "clash")) {				// clash X Y: three GDI soldiers west of X,Y and three Nod east of it walk at each other
		for (int i = 0; i < 6; i++) {
			HousesType h = i < 3 ? HOUSE_GOOD : HOUSE_BAD;
			int from = i < 3 ? a - 6 : a + 6, to = i < 3 ? a + 6 : a - 6;
			TechnoClass * t = Put(h, "E1", XY_Cell(from, b + i % 3), MISSION_GUARD);
			ClashUnits[i] = t ? t->As_Target() : TARGET_NONE;
			if (t) Order_Move((FootClass *)t, XY_Cell(to, b + i % 3));
		}
		return 1;
	}
	if (!strcmp(cmd, "expect_clash_dead")) {	// expect_clash_dead N: at least N of the clash soldiers are dead
		int dead[2] = {0, 0};
		for (int i = 0; i < 6; i++) if (Alive(ClashUnits[i]) == NULL) dead[i / 3]++;
		_snprintf(out, size, "gdi_dead=%d nod_dead=%d", dead[0], dead[1]);
		return dead[0] + dead[1] >= a;
	}
	if (!strcmp(cmd, "clear_area") || !strcmp(cmd, "thin_area")) {	// clear_area I: everyone at place I dies; thin_area I N: N of its garrison
		if (a < 1 || a > AreaCount) return 0;
		int area = a - 1, n = 0, d;
		if (!strcmp(cmd, "thin_area")) {
			for (int i = 0; i < MAX_HELD && n < b; i++) { TechnoClass * t = Alive(Holds[area].Guards[i]); if (t) { d = 10000; t->Take_Damage(d, 0, WARHEAD_HE, NULL); n++; } }
		} else {
			for (int i = 0; i < Infantry.Count() + Units.Count() + Buildings.Count(); i++) {
				TechnoClass * t = i < Infantry.Count() ? (TechnoClass *)Infantry.Ptr(i) : (i < Infantry.Count() + Units.Count() ? (TechnoClass *)Units.Ptr(i - Infantry.Count()) : (TechnoClass *)Buildings.Ptr(i - Infantry.Count() - Units.Count()));
				if (!t->IsActive || t->IsInLimbo || t->Strength <= 0 || !Warring(t->House->Class->House) || !Near_Area(area, t->Center_Coord(), HOLD_RADIUS)) continue;
				d = 30000; t->Take_Damage(d, 0, WARHEAD_HE, NULL); n++;
				i = -1;							// the lists shift as things die: start over
			}
		}
		_snprintf(out, size, "%s killed=%d", Areas[area].Name, n);
		return n > 0;
	}
	if (!strcmp(cmd, "expect_holder")) {		// expect_holder I H: place I is held by H (0 nobody, 1 GDI, 2 Nod)
		if (a < 1 || a > AreaCount) return 0;
		HousesType h = Holds[a - 1].Holder;
		int got = h == HOUSE_GOOD ? 1 : (h == HOUSE_BAD ? 2 : 0);
		_snprintf(out, size, "%s holder=%d guards=%d of %d", Areas[a - 1].Name, got, Guards_Alive(Holds[a - 1]), Holds[a - 1].Size);
		return got == b;
	}
	if (!strcmp(cmd, "expect_war")) {			// expect_war K N: count K (0 drawn in, 1 refilled, 2 taken, 3 rebuilt, 4 cleared) is at least N
		int v[5] = {Drawn, Refilled, Captures, Rebuilt, Cleared};
		_snprintf(out, size, "drawn=%d refilled=%d taken=%d rebuilt=%d cleared=%d", Drawn, Refilled, Captures, Rebuilt, Cleared);
		return a >= 0 && a < 5 && v[a] >= b;
	}
	if (!strcmp(cmd, "put")) {					// put WHO*1000+TYPE X*1000+Y: WHO 0 ours, 1 the foe, 2 civilian; TYPE a unit, or 500+ an aircraft
		HouseClass * p = Player();
		if (!p) return 0;
		int who = a / 1000, type = a % 1000;
		HousesType h = who == 0 ? p->Class->House : (who == 1 ? Foe : HOUSE_NEUTRAL);
		char const * name = type >= 500 ? AircraftTypeClass::As_Reference((AircraftType)(type - 500)).IniName : UnitTypeClass::As_Reference((UnitType)type).IniName;
		TechnoClass * t = Put(h, name, XY_Cell(b / 1000, b % 1000), who == 1 ? MISSION_SLEEP : MISSION_GUARD);
		_snprintf(out, size, "%s %s", name, t ? "placed" : "failed");
		return t != NULL;
	}
	if (!strcmp(cmd, "clear_rides")) {		// nothing parked anywhere to get into
		for (int i = Units.Count() - 1; i >= 0; i--) if (Can_Ride(Units.Ptr(i))) delete Units.Ptr(i);
		for (int i = Aircraft.Count() - 1; i >= 0; i--) if (Can_Ride(Aircraft.Ptr(i))) delete Aircraft.Ptr(i);
		return 1;
	}
	if (!strcmp(cmd, "expect_riding")) { TechnoClass * v = Riding(); _snprintf(out, size, "riding=%s alt=%d", v ? Name_Of(v) : "-", Altitude_Of(v)); return (v != NULL) == (a != 0); }
	if (!strcmp(cmd, "expect_altitude")) { TechnoClass * v = Riding(); int alt = Altitude_Of(v); _snprintf(out, size, "alt=%d", alt); return alt >= a; }
	if (!strcmp(cmd, "body")) { TechnoClass * v = Hero_Alive() ? Body() : NULL; if (!v) return 0; COORDINATE c = v->Coord; _snprintf(out, size, "x=%d y=%d cell=%d,%d hp=%d", Coord_X(c), Coord_Y(c), Cell_X(Coord_Cell(c)), Cell_Y(Coord_Cell(c)), (int)v->Strength); return 1; }
	if (!strcmp(cmd, "expect_body_x_above")) { int x = Hero_Alive() ? Coord_X(Body()->Coord) : -1; _snprintf(out, size, "x=%d", x); return x > a; }
	if (!strcmp(cmd, "expect_body_y_below")) { int y = Hero_Alive() ? Coord_Y(Body()->Coord) : 1 << 30; _snprintf(out, size, "y=%d", y); return y < a; }
	if (!strcmp(cmd, "give_support")) { if (a < 0 || a >= SUP_KINDS) return 0; Stock[a] += max(1, b); return 1; }
	if (!strcmp(cmd, "arm")) { Support_Keys(OPS_KEY_SUPPORT); _snprintf(out, size, "armed=%d", Armed); return Armed >= 0; }
	if (!strcmp(cmd, "call")) { HouseClass * p = Player(); if (!p || Armed < 0) return 0; Call_Support(Armed, Cell_Coord(XY_Cell(a, b)), p); return 1; }
	if (!strcmp(cmd, "noise")) {				// noise X Y: something loud on that cell, heard 9 cells round
		Noise(Cell_Coord(XY_Cell(a, b)), 9);
		_snprintf(out, size, "alerted=%d reinforcements=%d", AlertedCount, ReinforceCount);
		return 1;
	}
	if (!strcmp(cmd, "expect_alerts")) { _snprintf(out, size, "alerted=%d reinforcements=%d", AlertedCount, ReinforceCount); return AlertedCount >= a && ReinforceCount >= b; }
	if (!strcmp(cmd, "friendly_fire")) {		// friendly_fire N B: the Commando is blamed for N of his side's units and B buildings
		HouseClass * p = Player(); if (!p || Side == HOUSE_NONE) return 0;
		p->UnitsKilled[Side] += a; p->BuildingsKilled[Side] += b;
		return 1;
	}
	if (!strcmp(cmd, "expect_standing")) {		// expect_standing LO OUTCAST
		HouseClass * p = Player();
		bool foe = p != NULL && Side != HOUSE_NONE && !p->Is_Ally(Side);
		_snprintf(out, size, "standing=%d outcast=%d enemies=%d price1000=%d", Standing, Outcast, foe, Price(1000));
		return Standing >= a && Outcast == (b != 0) && foe == (b != 0);
	}
	if (!strcmp(cmd, "expect_centre_all")) {	// expect_centre_all PIXELS: a cursor that far from mid-screen, in 64 directions, aims that way
		if (!Hero_Alive()) return 0;
		COORDINATE from = Hero->Center_Coord();
		int bad = 0, worst = 0, a_px = a;
		for (int k = 0; k < 64; k++) {
			double turn = k * 3.14159265358979 / 32;
			int dx = (int)(sin(turn) * a_px), dy = (int)(-cos(turn) * a_px);
			int off = abs((int)(signed char)(True_Dir(from, Centre_Line(from, dx, dy)) - Desired_Facing256(0, 0, dx, dy)));
			if (off > worst) worst = off;
			if (off > 3) bad++;
		}
		_snprintf(out, size, "bad=%d worst=%d of 256", bad, worst);
		return bad == 0;
	}
	if (!strcmp(cmd, "expect_straight")) {		// expect_straight L: rounds fired in 64 directions are drawn within L leptons of the aimed line all the way
		if (!Hero_Alive()) return 0;
		COORDINATE from = Muzzle();
		int worst = 0, worst_dir = 0, flown = 0;
		CurGun = GUN_PISTOL;
		TestSure = true;
		for (int k = 0; k < 64; k++) {
			double s = sin(k * 3.14159265358979 / 32), c = -cos(k * 3.14159265358979 / 32);
			int before = Bullets.Count();
			Fire(Centre_Line(from, (int)(s * 900), (int)(c * 900)));
			if (Bullets.Count() <= before) continue;
			BulletClass * shot = Bullets.Ptr(Bullets.Count() - 1);
			if (As_Object(shot->Ops_Target()) != NULL) { delete shot; continue; }	// somebody in the way: it goes to him
			flown++;
			for (int step = 0; step < 60 && shot->IsActive && !shot->IsInLimbo; step++) {
				int off = (int)fabs((Coord_X(shot->Coord) - Coord_X(from)) * c - (Coord_Y(shot->Coord) - Coord_Y(from)) * s);
				if (off > worst) { worst = off; worst_dir = k; }
				shot->AI();
			}
			if (shot->IsActive && !shot->IsInLimbo) delete shot;
		}
		TestSure = false;
		_snprintf(out, size, "flown=%d worst=%d leptons off at %d of 64", flown, worst, worst_dir);
		return flown >= 20 && worst <= a;
	}
	// The stock market: press one of its buttons (OPS_MARKET_ numbers), set a price, look at the state.
	if (!strcmp(cmd, "market")) { HouseClass * p = Player(); if (p == NULL || !MarketLive) return 0; Market_Click(p, a); return 1; }
	if (!strcmp(cmd, "price")) { if (a < 0 || a >= STOCKS) return 0; Shares[a].Price = b; return 1; }
	if (!strcmp(cmd, "shock")) { Shock = a; ShockAt = Clock + b; return 1; }		// shock N F: company N - 1 booms (-N: crashes) in F frames
	if (!strcmp(cmd, "endday")) { MarketDay = Clock; return 1; }
	if (!strcmp(cmd, "expect_held")) { int h = a >= 0 && a < STOCKS ? Shares[a].Held : -1; _snprintf(out, size, "held=%d price=%d", h, h >= 0 ? Shares[a].Price : 0); return h == b; }
	if (!strcmp(cmd, "expect_price")) { int c = a >= 0 && a < STOCKS ? Shares[a].Price : -1; _snprintf(out, size, "price=%d news=%s", c, MarketNews); return b >= 0 ? c >= b : c >= 25 && c <= -b; }	// expect_price N P: at least P, or at most -P
	if (!strcmp(cmd, "expect_profit")) { _snprintf(out, size, "profit=%d", MarketProfit); return MarketProfit >= a && (b == 0 || MarketProfit <= b); }
	if (!strcmp(cmd, "expect_market")) { _snprintf(out, size, "open=%d graph=%d mask=%d points=%d", (int)MarketOpen, (int)GraphOpen, GraphMask, HistoryCount); return MarketLive && MarketOpen == ((a & 1) != 0) && GraphOpen == ((a & 2) != 0) && GraphMask == b; }	// expect_market 1(open)+2(graph) MASK
	if (!strcmp(cmd, "expect_barrage")) {		// expect_barrage N L: N barrage rockets fired since the last look, all aimed within L leptons of the cursor, not all on it
		int n = BarrageFired, widest = BarrageWorst;
		BarrageFired = BarrageWorst = 0;
		_snprintf(out, size, "rockets=%d widest=%d", n, widest);
		return n == a && widest <= b && (n == 0 || widest > 0);
	}
	if (!strcmp(cmd, "scrap")) {				// scrap: out of the ride, and the ride is gone
		TechnoClass * v = Riding();
		if (v == NULL || !Get_Out(true)) return 0;
		delete v;
		return 1;
	}
	if (!strcmp(cmd, "expect_ride_straight")) {	// expect_ride_straight L PIXELS: the ride's shells in 64 directions keep within L leptons of the line to the cursor, and go off within L of it
		TechnoClass * v = Riding();
		if (v == NULL) return 0;
		COORDINATE from = v->Center_Coord();
		int worst = 0, worst_dir = 0, worst_end = 0, end_dir = 0, flown = 0;
		TestSure = true;
		for (int k = 0; k < 64; k++) {
			double s = sin(k * 3.14159265358979 / 32), c = -cos(k * 3.14159265358979 / 32);
			COORDINATE at = XY_Coord(Coord_X(from) + (int)(s * b), Coord_Y(from) + (int)(c * b));
			if (Target_Near(at, v) != TARGET_NONE) continue;
			NextRideShot[0] = 0;
			Watched = NULL;
			if (!Ride_Fire(v, 0, at) || Watched == NULL) continue;
			BulletClass * shot = Watched;
			Watched = NULL;
			COORDINATE start = shot->Coord, last = start;
			double lx = Coord_X(at) - Coord_X(start), ly = Coord_Y(at) - Coord_Y(start), len = max(1.0, sqrt(lx * lx + ly * ly));
			flown++;
			for (int step = 0; step < 250 && shot->IsActive && !shot->IsInLimbo; step++) {
				last = shot->Coord;
				int off = (int)fabs((Coord_X(last) - Coord_X(start)) * ly / len - (Coord_Y(last) - Coord_Y(start)) * lx / len);
				if (off > worst) { worst = off; worst_dir = k; }
				shot->AI();
			}
			last = shot->Coord;							// where it went off: the pool keeps it
			double ex = Coord_X(at) - Coord_X(last), ey = Coord_Y(at) - Coord_Y(last);
			int end = (int)sqrt(ex * ex + ey * ey);
			if (end > worst_end) { worst_end = end; end_dir = k; }
		}
		TestSure = false;
		_snprintf(out, size, "%s flown=%d off line %d at %d, off mark %d at %d of 64", Name_Of(v), flown, worst, worst_dir, worst_end, end_dir);
		return flown >= 20 && worst <= a && worst_end <= a;
	}
	if (!strcmp(cmd, "expect_shots_all")) {		// real shots in 32 directions leave him the way he aimed
		if (!Hero_Alive()) return 0;
		COORDINATE from = Hero->Center_Coord();
		int bad = 0, fired = 0, worst = 0;
		CurGun = GUN_PISTOL;
		for (int k = 0; k < 32; k++) {
			double s = sin(k * 3.14159265358979 / 16), c = -cos(k * 3.14159265358979 / 16);
			COORDINATE at = Centre_Line(from, (int)(s * 900), (int)(c * 900));
			int before = Bullets.Count();
			Fire(at);
			if (Bullets.Count() <= before) continue;
			BulletClass * b = Bullets.Ptr(Bullets.Count() - 1);
			fired++;
			int off = abs((int)(signed char)(b->PrimaryFacing.Current() - Desired_Facing256(0, 0, (int)(s * 900), (int)(c * 900))));
			if (off > worst) worst = off;
			if (off > 24) bad++;		// a round at something close by goes to its middle, a little off the line
			delete b;
		}
		_snprintf(out, size, "fired=%d bad=%d worst=%d of 256", fired, bad, worst);
		return bad == 0 && fired >= 24;
	}
	if (!strcmp(cmd, "swap_alerted")) {			// swap_alerted: an enemy hears him, dies, and a friend is made in the same slot
		if (!Hero_Alive() || Side == HOUSE_NONE) return 0;
		CELL near_by = Near(Coord_Cell(Hero->Center_Coord()), 3);
		TechnoClass * foe = Put(Foe, "E1", near_by, MISSION_GUARD);
		if (foe == NULL) return 0;
		TARGET slot = foe->As_Target();
		Alert_One((FootClass *)foe, Hero->Center_Coord(), Hero->As_Target());
		delete (InfantryClass *)foe;
		TechnoClass * mate = Put(Side, "E1", near_by, MISSION_GUARD);
		_snprintf(out, size, "same slot=%d", mate != NULL && mate->As_Target() == slot);
		return mate != NULL && mate->As_Target() == slot;
	}
	if (!strcmp(cmd, "expect_no_traitors")) {	// nobody of his own side is out to get him
		TARGET body = Hero_Alive() ? Body()->As_Target() : TARGET_NONE;
		int n = 0;
		for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->House->Class->House == Side && body != TARGET_NONE && Infantry.Ptr(i)->TarCom == body) n++;
		for (int i = 0; i < Units.Count(); i++) if (Units.Ptr(i)->House->Class->House == Side && body != TARGET_NONE && Units.Ptr(i)->TarCom == body) n++;
		_snprintf(out, size, "traitors=%d alive=%d standing=%d", n, Hero_Alive(), Standing);
		return n == 0;
	}
	if (!strcmp(cmd, "kill_hero")) { if (!Hero_Alive()) return 0; int d = 9999; Hero->Take_Damage(d, 0, WARHEAD_HE, NULL); return !Hero_Alive(); }
	if (!strcmp(cmd, "set_standing")) { Standing = a; return 1; }
	if (!strcmp(cmd, "wanted_now")) { NextWanted = Clock; return 1; }
	if (!strcmp(cmd, "kill_wanted")) { TechnoClass * t = Alive(Wanted.Who); if (!t) return 0; int d = 10000; t->Take_Damage(d, 0, WARHEAD_HE, Hero); return 1; }
	if (!strcmp(cmd, "expect_wanted")) {		// expect_wanted POSTED PAID
		_snprintf(out, size, "posted=%d paid=%d %s", Wanted.Who != TARGET_NONE, WantedPaid, Wanted.Name);
		return (Wanted.Who != TARGET_NONE) == (a != 0) && WantedPaid >= b;
	}
	if (!strcmp(cmd, "expect_supplies")) { _snprintf(out, size, "taken=%d down=%d grenades=%d armour=%d", SuppliesTaken, Drop.Down, Grenades, ArmourPoints); return SuppliesTaken >= a; }
	if (!strcmp(cmd, "expect_intel")) { _snprintf(out, size, "intel=%d", IntelFound); return IntelFound >= a; }
	if (!strcmp(cmd, "expect_called")) { _snprintf(out, size, "called=%d slowmo=%d", Called, SlowCount); return Called >= a && SlowCount >= b; }
	if (!strcmp(cmd, "expect_armour")) { _snprintf(out, size, "armour=%d", ArmourPoints); return ArmourPoints >= a; }
	if (!strcmp(cmd, "vehicles")) {			// vehicles R: units and aircraft within R cells of the Commando
		if (!Hero_Alive()) return 0;
		char * w = out;
		auto show = [&](TechnoClass * t) {
			int d = Distance(Hero->Center_Coord(), t->Center_Coord());
			if (d > a * 256 || w - out > size - 64) return;
			w += sprintf(w, "[%s %d,%d h%d d%d ride%d] ", Name_Of(t), Cell_X(Coord_Cell(t->Coord)), Cell_Y(Coord_Cell(t->Coord)), (int)t->House->Class->House, d, Can_Ride(t));
		};
		for (int i = 0; i < Units.Count(); i++) show(Units.Ptr(i));
		for (int i = 0; i < Aircraft.Count(); i++) show(Aircraft.Ptr(i));
		return 1;
	}
	if (!strcmp(cmd, "laser")) {				// laser: the obelisk's laser hits the Commando once, wherever he is
		BuildingClass * ob = NULL;
		for (int i = 0; i < Buildings.Count(); i++) if (*Buildings.Ptr(i) == STRUCT_OBELISK) ob = Buildings.Ptr(i);
		if (!Hero_Alive() || ob == NULL) return 0;
		int d = Weapons[WEAPON_OBELISK_LASER].Attack;
		Hero->Take_Damage(d, 0, WARHEAD_LASER, ob);
		_snprintf(out, size, "damage=%d", d);
		return 1;
	}
	if (!strcmp(cmd, "hurt")) { if (!Hero_Alive()) return 0; Hero->Strength = (short)max(1, Hero->Strength - a); return 1; }
	if (!strcmp(cmd, "expect_hp")) { int hp = Hero_Alive() ? Hero->Strength : -1; _snprintf(out, size, "hp=%d", hp); return hp >= a && (b == 0 || hp <= b); }
	if (!strcmp(cmd, "click")) { return Mouse(INPUT_REQUEST_MOUSE_LEFT_CLICK, Cell_Coord(XY_Cell(a, b))) ? 1 : 0; }	// click X Y: the game reports a click on that cell
	if (!strcmp(cmd, "probe")) {				// probe DX DY: the direction a shot toward that offset from the Commando takes
		if (!Hero_Alive()) return 0;
		TestAimX = a; TestAimY = b;
		COORDINATE at;
		if (!Aim_Point(at)) return 0;
		COORDINATE from = Hero->Center_Coord();
		DirType d = True_Dir(from, at);
		COORDINATE end = Coord_Move(from, d, 0x0400);
		_snprintf(out, size, "dir=%d from=%d,%d at=%d,%d end=%+d,%+d", (int)d, Coord_X(from), Coord_Y(from), Coord_X(at), Coord_Y(at), Coord_X(end) - Coord_X(from), Coord_Y(end) - Coord_Y(from));
		return 1;
	}
	if (!strcmp(cmd, "expect_thrown")) { _snprintf(out, size, "thrown=%d left=%d", Thrown, Grenades); return Thrown >= a && Grenades == b; }
	if (!strcmp(cmd, "expect_cash")) { HouseClass * p = Player(); int c = p ? p->Available_Money() : -1; _snprintf(out, size, "cash=%d kills=%d", c, Kills); return c >= a; }
	if (!strcmp(cmd, "expect_enemy_misses")) { _snprintf(out, size, "enemy shots=%d misses=%d", EnemyShots, EnemyMisses); return EnemyShots >= a && EnemyMisses >= b; }
	if (!strcmp(cmd, "accuracy")) {				// accuracy WEAPON DISTANCE: percent, standing still
		WeaponType w = (WeaponType)a;
		int base = Weapons[w].Range, full = min(base * 7 / 2, 0x0900);
		int c = Accuracy_At(Weapon_Accuracy(w), base, full, b, false);
		_snprintf(out, size, "%d%%", c);
		return c;
	}
	if (!strcmp(cmd, "expect_misses")) { _snprintf(out, size, "shots=%d hits=%d misses=%d last=%d%%", Shots, Hits, Misses, LastChance); return Misses >= a; }
	if (!strcmp(cmd, "expect_range")) {			// expect_range INFANTRY_TYPE MIN: that type's weapon reaches at least MIN leptons
		InfantryClass * t = NULL;
		for (int i = 0; i < Infantry.Count(); i++) if (Infantry.Ptr(i)->Class->Type == (InfantryType)a && Infantry.Ptr(i) != Hero) t = Infantry.Ptr(i);
		int r = t != NULL ? t->Weapon_Range(0) : -1;
		_snprintf(out, size, "range=%d", r);
		return r >= b;
	}
	if (!strcmp(cmd, "expect_edge")) {			// expect_edge X*100+Y: an unmapped cell drawn as the shroud's soft edge
		HouseClass * p = Player();
		CellClass & c = Map[XY_Cell(a / 100, a % 100)];
		_snprintf(out, size, "mapped=%d visible=%d", p && c.Is_Mapped(p), p && c.Is_Visible(p));
		return p && !c.Is_Mapped(p) && c.Is_Visible(p);
	}
	if (!strcmp(cmd, "expect_enemies")) {		// expect_enemies MAX: at most MAX enemy soldiers left
		HouseClass * e = Enemy();
		int n = e ? Count_House(e) : 0;
		_snprintf(out, size, "enemies=%d", n);
		return n <= a;
	}
	if (!strcmp(cmd, "expect_enemies_at_least")) {
		HouseClass * e = Enemy();
		int n = e ? Count_House(e) : 0;
		_snprintf(out, size, "enemies=%d", n);
		return n >= a;
	}
	if (!strcmp(cmd, "expect_visible")) {		// expect_visible X*100+Y WANT
		HouseClass * p = Player();
		CELL c = XY_Cell(a / 100, a % 100);
		int v = p != NULL && Map[c].Is_Mapped(p);
		_snprintf(out, size, "visible=%d", v);
		return v == b;
	}
	if (!strcmp(cmd, "expect_clear")) { bool c = Clear_Line(Cell_Coord(XY_Cell(a / 100, a % 100)), Cell_Coord(XY_Cell(b / 100, b % 100))); _snprintf(out, size, "clear=%d", c); return c; }
	if (!strcmp(cmd, "expect_blocked")) { bool c = Clear_Line(Cell_Coord(XY_Cell(a / 100, a % 100)), Cell_Coord(XY_Cell(b / 100, b % 100))); _snprintf(out, size, "clear=%d", c); return !c; }
	if (!strcmp(cmd, "expect_alive")) { _snprintf(out, size, "alive=%d", Hero_Alive()); return Hero_Alive() == (a != 0); }
	if (!strcmp(cmd, "expect_running")) {		// the match is still going
		HouseClass * p = Player();
		_snprintf(out, size, "player=%d", p != NULL);
		return p != NULL;
	}
	_snprintf(out, size, "unknown command");
	return 0;
}
#endif
