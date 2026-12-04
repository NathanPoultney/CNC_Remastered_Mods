/*
** Commando Ops: controls test.
**
** The player owns only a Commando. The overlay (OpsHud.dll) reads W A S D, Shift and the mouse; this file moves the
** Commando a little every frame without the game's path finding, fires tracer rounds toward the cursor, keeps the
** camera on him, and limits what he sees to what walls, buildings and trees leave in plain view.
**
** The game never tells the mod where the cursor is, only where clicks land. So the cursor's screen position is turned
** into a map position by assuming the camera is centred on the Commando, and each click (whose map position the game
** does send) refines that guess: the anchor (the screen point over the Commando) and the scale (leptons per pixel).
*/
#include "../FUNCTION.H"
#include "../DLLInterface.h"
#include <math.h>
#include "ops.h"
#include "../../hud/ops_api.h"

namespace Ops {

static int const Second = TICKS_PER_SECOND;
enum { SIGHT_OFF, SIGHT_FOG, SIGHT_DARK, SIGHT_MODES };
static char const * const SightName[SIGHT_MODES] = {"off (game default)", "fog (seen stays mapped)", "dark (unseen goes black)"};

// Tunable from the map's [CommandoOps] section.
static struct Tuning {
	int Speed, RunSpeed;		// leptons a frame (256 to a cell)
	int Rate;					// frames between shots
	int Damage, Range;			// per shot; leptons
	int Spread;					// largest random turn of a shot, in 1/256ths of a circle
	int Sight;					// cells
	int Armour;					// percent of damage the Commando takes
} Tune;

static bool Enabled, Started;
static InfantryClass * Hero;
static long RespawnAt;
static CELL StartCell;
static char EnemyList[512], BuildingList[512];
static unsigned long RollState = 1;

static OpsInput Input;
static int SeenToggles[OPS_TOGGLES];
static bool ToggleSynced;
static bool Follow = true;
static int SightMode = SIGHT_FOG;
static long NextShot, LastShot = -1000;
static int Kills, Shots, Hits, Clicks;
static DirType AimDir;
static COORDINATE LastCamera;
static bool Moving;

// Cursor to map: map offset from the Commando = (cursor - anchor) * scale.
enum { SAMPLES = 8 };
static struct Sample { double cx, cy, wx, wy; } Samples[SAMPLES];
static int SampleCount, SampleNext;
static double AnchorX, AnchorY, Scale;
static bool Calibrated;

#ifdef OPS_TEST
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

void Read_Scenario(char const * ini_buffer)
{
	Started = false;
	Hero = NULL;
	ToggleSynced = false;
	RespawnAt = 0;
	Kills = Shots = Hits = Clicks = 0;
	SampleCount = SampleNext = 0;
	Calibrated = false;
	LastCamera = 0;
	RollState = timeGetTime() | 1;
#ifdef OPS_TEST
	if (const char * fixed = getenv("OPS_SEED")) RollState = strtoul(fixed, NULL, 10) | 1;
	TestKeys = TestAimX = TestAimY = 0;
#endif
	char value[16] = "";
	if (ini_buffer != NULL) WWGetPrivateProfileString("CommandoOps", "Version", "", value, sizeof(value), (char *)ini_buffer);
	Enabled = GameToPlay == GAME_GLYPHX_MULTIPLAYER && value[0] != 0;
	if (Enabled) {
		Tune.Speed = Ini_Int(ini_buffer, "Speed", 22);
		Tune.RunSpeed = Ini_Int(ini_buffer, "RunSpeed", 34);
		Tune.Rate = Ini_Int(ini_buffer, "Rate", 6);
		Tune.Damage = Ini_Int(ini_buffer, "Damage", 18);
		Tune.Range = Ini_Int(ini_buffer, "Range", 0x0700);
		Tune.Spread = Ini_Int(ini_buffer, "Spread", 4);
		Tune.Sight = Ini_Int(ini_buffer, "Sight", 8);
		Tune.Armour = Ini_Int(ini_buffer, "Armour", 35);
		StartCell = (CELL)Ini_Int(ini_buffer, "Start", 0);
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

int Scale_Damage(TechnoClass const * target, int damage)
{
	if (!Enabled || target == NULL || target != Hero || damage <= 0) return damage;
	return max(1, damage * Tune.Armour / 100);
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
		if (t == Hero) return t->IsActive && !t->IsInLimbo && t->Strength > 0;
	}
	Hero = NULL;
	return false;
}

static void Spawn_Hero(HouseClass * player)
{
	InfantryClass * h = new InfantryClass(INFANTRY_RAMBO, player->Class->House);
	if (h == NULL) return;
	CELL at = StartCell ? StartCell : XY_Cell(Map.MapCellX + Map.MapCellWidth / 2, Map.MapCellY + Map.MapCellHeight / 2);
	if (!Scan_Place_Object(h, at)) { delete h; return; }
	Hero = h;
	h->Assign_Mission(MISSION_SLEEP);			// it never acts on its own: this file moves it and fires for it
	h->Commence();
	LastCamera = 0;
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
	if (dx != 0 || dy != 0) {
		int speed = (keys & OPS_KEY_RUN) ? Tune.RunSpeed : Tune.Speed;
		if (dx != 0 && dy != 0) speed = speed * 181 / 256;		// the same speed on diagonals
		int mx = dx * speed, my = dy * speed;
		Moving = Try_Step(mx, my) || (mx != 0 && Try_Step(mx, 0)) || (my != 0 && Try_Step(0, my));	// slide along walls
		walk = (DirType)Desired_Facing256(0, 0, dx * 16, dy * 16);
	}
	if (!Hero_Alive()) return;
	bool shooting = Frame - LastShot < Second / 2;
	Hero->PrimaryFacing.Set(shooting ? AimDir : walk);
	if (Moving) {
		if (Hero->Doing != DO_WALK) Hero->Do_Action(DO_WALK, true);
	} else if (Hero->Doing == DO_WALK) {
		Hero->Do_Action(DO_STAND_READY, true);
	}
	Hero->Assign_Target(TARGET_NONE);
	Hero->Assign_Destination(TARGET_NONE);
}

/* ---------------------------------------------------------------- aiming and firing */
static void Add_Sample(double cx, double cy, double wx, double wy)
{
	Sample & s = Samples[SampleNext];
	s.cx = cx; s.cy = cy; s.wx = wx; s.wy = wy;
	SampleNext = (SampleNext + 1) % SAMPLES;
	if (SampleCount < SAMPLES) SampleCount++;
	if (SampleCount < 2) return;
	double mcx = 0, mcy = 0, mwx = 0, mwy = 0;
	for (int i = 0; i < SampleCount; i++) { mcx += Samples[i].cx; mcy += Samples[i].cy; mwx += Samples[i].wx; mwy += Samples[i].wy; }
	mcx /= SampleCount; mcy /= SampleCount; mwx /= SampleCount; mwy /= SampleCount;
	double top = 0, bottom = 0;
	for (int i = 0; i < SampleCount; i++) {
		double ux = Samples[i].cx - mcx, uy = Samples[i].cy - mcy;
		top += ux * (Samples[i].wx - mwx) + uy * (Samples[i].wy - mwy);
		bottom += ux * ux + uy * uy;
	}
	if (bottom < 400) return;					// clicks too close together to tell the scale
	double u = top / bottom;
	if (u < 0.5 || u > 40) return;				// nonsense: the camera was not on the Commando
	Scale = u;
	AnchorX = mcx - mwx / u;
	AnchorY = mcy - mwy / u;
	Calibrated = true;
}

static void Default_Calibration(void)
{
	if (Calibrated || Input.Width <= 0) return;
	AnchorX = Input.Width * 0.42;				// guesses until the first clicks: the sidebar takes the right of the screen
	AnchorY = Input.Height * 0.5;
	Scale = 256.0 / (Input.Height / 13.0);		// about 13 cells from top to bottom
}

static COORDINATE Aim_Point(void)
{
	COORDINATE from = Hero->Center_Coord();
#ifdef OPS_TEST
	return XY_Coord(Coord_X(from) + TestAimX, Coord_Y(from) + TestAimY);
#else
	Default_Calibration();
	int wx = (int)((Input.CursorX - AnchorX) * Scale), wy = (int)((Input.CursorY - AnchorY) * Scale);
	return XY_Coord(Coord_X(from) + wx, Coord_Y(from) + wy);
#endif
}

// What a shot from 'from' toward 'to' hits first: a soldier or vehicle, a building, a wall or tree, or nothing.
static TARGET Trace(COORDINATE from, COORDINATE to)
{
	CELL first = Coord_Cell(from);
	int dx = Coord_X(to) - Coord_X(from), dy = Coord_Y(to) - Coord_Y(from);
	int steps = max(1, max(abs(dx), abs(dy)) / 0x20);
	for (int i = 1; i <= steps; i++) {
		COORDINATE p = XY_Coord(Coord_X(from) + dx * i / steps, Coord_Y(from) + dy * i / steps);
		CELL c = Coord_Cell(p);
		if (!Map.In_Radar(c)) return ::As_Target(c);
		for (ObjectClass * o = Map[c].Cell_Occupier(); o != NULL; o = o->Next) {
			if (o == Hero || !o->Is_Techno() || o->What_Am_I() == RTTI_BUILDING) continue;
			int reach = o->What_Am_I() == RTTI_INFANTRY ? 0x58 : 0x90;
			if (Distance(p, o->Center_Coord()) <= reach) return o->As_Target();
		}
		if (c == first) continue;
		BuildingClass * b = Map[c].Cell_Building();
		if (b != NULL) return b->As_Target();
		if (Blocks(c)) return ::As_Target(c);
	}
	return ::As_Target(Coord_Cell(to));
}

static void Fire(COORDINATE at)
{
	COORDINATE from = Hero->Center_Coord();
	DirType dir = Direction256(from, at);
	int dist = min(Distance(from, at), Tune.Range);
	dist = max(dist, 0x0100);
	dir = (DirType)((int)dir + Roll(-Tune.Spread, Tune.Spread));
	COORDINATE end = Coord_Move(from, dir, dist);
	TARGET hit = Trace(from, end);
	AimDir = dir;
	BulletClass * bullet = new BulletClass(BULLET_TRACER);
	if (bullet == NULL) return;
	bullet->Assign_Target(hit);
	bullet->Payback = Hero;
	bullet->Strength = (short)Tune.Damage;
	if (!bullet->Unlimbo(Coord_Move(from, dir, 0x0040), dir)) { delete bullet; return; }
	bullet->Payback = Hero;
	bullet->Strength = (short)Tune.Damage;
	Sound_Effect(VOC_RIFLE, from);
	Shots++;
	if (Is_Target_Infantry(hit) || Is_Target_Unit(hit) || Is_Target_Building(hit)) Hits++;
	LastShot = Frame;
	Hero->PrimaryFacing.Set(dir);
	if (!Moving) Hero->Do_Action(DO_FIRE_WEAPON, true);
}

bool Mouse(int input_event, COORDINATE where)
{
	if (!Enabled) return false;
	switch (input_event) {
		case INPUT_REQUEST_MOUSE_LEFT_CLICK:
		case INPUT_REQUEST_SELECT_AT_POSITION:
		case INPUT_REQUEST_COMMAND_AT_POSITION:
			Clicks++;
			if (Hero_Alive() && where != 0) {
				COORDINATE h = Hero->Center_Coord();
				if (Follow && Input.Width > 0) Add_Sample(Input.CursorX, Input.CursorY, Coord_X(where) - Coord_X(h), Coord_Y(where) - Coord_Y(h));
				if (!Hud_Running() && Frame >= NextShot) { Fire(where); NextShot = Frame + Tune.Rate; }	// no overlay: fire where clicked
			}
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
static void Update_Sight(HouseClass * player)
{
	if (SightMode == SIGHT_OFF) return;
	COORDINATE eye = Hero->Center_Coord();
	int hx = Cell_X(Coord_Cell(eye)), hy = Cell_Y(Coord_Cell(eye));
	int r = Tune.Sight;
	for (int y = Map.MapCellY; y < Map.MapCellY + Map.MapCellHeight; y++) {
		for (int x = Map.MapCellX; x < Map.MapCellX + Map.MapCellWidth; x++) {
			CELL c = XY_Cell(x, y);
			CellClass & cell = Map[c];
			int ddx = x - hx, ddy = y - hy;
			bool see = ddx * ddx + ddy * ddy <= r * r && Clear_Line(eye, Cell_Coord(c));
			if (see) {
				if (!cell.Is_Mapped(player)) cell.Set_Mapped(player, true);
				if (!cell.Is_Visible(player)) cell.Set_Visible(player, true);
			} else {
				if (cell.Is_Visible(player)) cell.Set_Visible(player, false);
				if (SightMode == SIGHT_DARK && cell.Is_Mapped(player)) cell.Set_Mapped(player, false);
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

static void Start(void)
{
	Started = true;
	HouseClass * player = Player();
	if (player == NULL) return;
	for (HousesType h = HOUSE_MULTI1; h <= HOUSE_MULTI6; h++) {
		HouseClass * house = HouseClass::As_Pointer(h);
		if (house != NULL && house->IsActive) Clear_House(house);
	}
	HouseClass * enemy = Enemy();
	if (enemy != NULL) {
		enemy->Make_Enemy(player->Class->House);
		player->Make_Enemy(enemy->Class->House);
		enemy->Credits = 0;
		Place_Enemies(enemy);
		EnemyStart = Count_House(enemy);
	}
	Spawn_Hero(player);
	Tell("W A S D to move, Shift to run, hold the left mouse button to fire. F5 camera, F6 sight, F7 forget aim.", 14);
}

/* ---------------------------------------------------------------- every frame */
static void Toggles(void)
{
	if (!ToggleSynced && Input.Focused) {			// presses from an earlier match do not count
		memcpy(SeenToggles, Input.Toggles, sizeof(SeenToggles));
		ToggleSynced = true;
	}
	for (int i = 0; ToggleSynced && i < OPS_TOGGLES; i++) {
		if (Input.Toggles[i] == SeenToggles[i]) continue;
		SeenToggles[i] = Input.Toggles[i];
		char text[96];
		switch (i) {
			case OPS_TOGGLE_CAMERA:
				Follow = !Follow;
				Tell(Follow ? "Camera follows the Commando." : "Camera free.", 3);
				break;
			case OPS_TOGGLE_SIGHT:
				SightMode = (SightMode + 1) % SIGHT_MODES;
				sprintf(text, "Sight: %s.", SightName[SightMode]);
				Tell(text, 3);
				break;
			case OPS_TOGGLE_CALIBRATE:
				SampleCount = SampleNext = 0;
				Calibrated = false;
				Tell("Aim reset: click a few times around the Commando to line it up.", 5);
				break;
		}
	}
}

static void Hud_Send(HouseClass * player)
{
	if (!Hud_Running()) return;
	OpsView v;
	memset(&v, 0, sizeof(v));
	v.Size = sizeof(v);
	if (Hero_Alive()) { v.Health = Hero->Strength; v.MaxHealth = Hero->Class_Of().MaxStrength; }
	strcpy(v.Weapon, "Pistol");
	HouseClass * enemy = Enemy();
	Kills = enemy != NULL ? EnemyStart - Count_House(enemy) : 0;
	v.Kills = Kills;
	sprintf(v.Lines[v.LineCount++], "Shots %d  hits %d  kills %d", Shots, Hits, Kills);
	sprintf(v.Lines[v.LineCount++], "Camera %s  sight %s", Follow ? "follow" : "free", SightName[SightMode]);
	sprintf(v.Lines[v.LineCount++], "Aim %s: anchor %d,%d  %.1f leptons/px", Calibrated ? "lined up" : "guessed", (int)AnchorX, (int)AnchorY, Scale);
	sprintf(v.Lines[v.LineCount++], "Window %dx%d  frame %ld", Input.Width, Input.Height, (long)Frame);
	if (!Hero_Alive() && RespawnAt) sprintf(v.Lines[v.LineCount++], "Back in %ld s", (RespawnAt - Frame) / Second + 1);
	(void)player;
	HudUpdate(&v);
}

void AI(void)
{
	if (!Enabled) return;
	if (!Started) { Start(); return; }
	HouseClass * player = Player();
	if (player == NULL) return;
	Read_Input();
	Toggles();

	if (!Hero_Alive()) {
		if (RespawnAt == 0) { RespawnAt = Frame + 3 * Second; Tell("The Commando is down. Back in 3 seconds.", 3); }
		else if (Frame >= RespawnAt) { RespawnAt = 0; Spawn_Hero(player); }
		Hud_Send(player);
		return;
	}
	Move_Hero();
	if (!Hero_Alive()) return;

	bool fire = (Input.Keys & OPS_KEY_FIRE) != 0;
	if (fire && Frame >= NextShot) {
		Fire(Aim_Point());
		NextShot = Frame + Tune.Rate;
	}
	if (Follow) {
		COORDINATE c = Hero->Center_Coord();
		if (c != LastCamera) { Ops_Center_Camera(player, c); LastCamera = c; }
	}
	Update_Sight(player);
	Hud_Send(player);
}

}	// namespace Ops

/* ---------------------------------------------------------------- test console */
#ifdef OPS_TEST
using namespace Ops;


extern "C" __declspec(dllexport) int __cdecl OPS_Test_Command(const char * cmd, int a, int b, char * out, int size)
{
	out[0] = 0;
	if (!strcmp(cmd, "keys")) { TestKeys = a; return 1; }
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
		Hero->Set_Occupy_Bit(Hero->Coord);
		Hero->Mark(MARK_DOWN);
		return 1;
	}
	if (!strcmp(cmd, "expect_x_above")) { int x = Hero_Alive() ? Coord_X(Hero->Coord) : -1; _snprintf(out, size, "x=%d", x); return x > a; }
	if (!strcmp(cmd, "expect_x_below")) { int x = Hero_Alive() ? Coord_X(Hero->Coord) : 1 << 30; _snprintf(out, size, "x=%d", x); return x < a; }
	if (!strcmp(cmd, "expect_y_above")) { int y = Hero_Alive() ? Coord_Y(Hero->Coord) : -1; _snprintf(out, size, "y=%d", y); return y > a; }
	if (!strcmp(cmd, "expect_shots")) { _snprintf(out, size, "shots=%d hits=%d", Shots, Hits); return Shots >= a && Hits >= b; }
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
		int v = p != NULL && Map[c].Is_Visible(p);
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
