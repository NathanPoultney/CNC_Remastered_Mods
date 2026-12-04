/*
** support.inl -- air support called in where the Commando aims, and the slow motion as it lands.
** Included by ops.cpp inside namespace Ops.
**
** Bought at the communications centre. T readies the next one in stock (again for the next kind, and past the last
** puts it away); the next left click calls it on that spot instead of firing.
*/
enum { SUP_ARTILLERY, SUP_NAPALM, SUP_CARPET, SUP_ION, SUP_NUKE, SUP_SUPPLY, SUP_KINDS };
static char const * const SupportName[SUP_KINDS] = {"Artillery barrage", "A-10 napalm strike", "Carpet bombing", "Ion cannon", "Nuclear strike", "Supply drop"};
static int Stock[SUP_KINDS];
static int Armed = -1;					// the kind the next click calls in, or -1
static int Called;						// strikes called so far, for the tests
static int SlowCount;					// slow motions so far, for the tests

enum { BLAST_SHELL, BLAST_BIG, BLAST_SLOW };
struct Blast { long At; COORDINATE Where; int Kind; };
enum { MAX_BLASTS = 48 };
static Blast Blasts[MAX_BLASTS];
static int BlastCount;

struct Strike { int Kind; COORDINATE Where; BulletClass * Bomb; long Until; bool Slowed; };
enum { MAX_STRIKES = 4 };
static Strike Strikes[MAX_STRIKES];

static long SlowCalls;					// game updates still to slow down

// A supply drop: a crate and a jeep come down where he called it; walk up to it for health, grenades and armour.
struct Supply { COORDINATE Where; long At; long Until; bool Down; };
static Supply Drop;
static int SuppliesTaken;				// for the tests

// Slow motion for 'tenths' tenths of a second of game time: the game runs at a third of its speed meanwhile.
static void Slow_Motion(int tenths)
{
	SlowCount++;
	long calls = (long)tenths * Second / 10 * max(1, Tune.SlowMo);
	if (calls > SlowCalls) SlowCalls = calls;
}

bool Slow_Skip(void)
{
	if (!Enabled || SlowCalls <= 0) return false;
	SlowCalls--;
#ifdef OPS_TEST
	return false;						// the tests count frames: no skipping there
#else
	return Tune.SlowMo > 1 && (SlowCalls % Tune.SlowMo) != 0;
#endif
}

static bool Slowed(void) { return SlowCalls > 0; }

static void Add_Blast(long at, COORDINATE where, int kind)
{
	if (BlastCount >= MAX_BLASTS) return;
	Blasts[BlastCount].At = at;
	Blasts[BlastCount].Where = where;
	Blasts[BlastCount].Kind = kind;
	BlastCount++;
}

static void Blasts_AI(void)
{
	for (int i = 0; i < BlastCount; ) {
		Blast b = Blasts[i];
		if (Frame < b.At) { i++; continue; }
		Blasts[i] = Blasts[--BlastCount];
		if (!Map.In_Radar(Coord_Cell(b.Where))) continue;
		TechnoClass * source = Hero_Alive() ? Body() : NULL;
		switch (b.Kind) {
			case BLAST_SHELL:
				new AnimClass(ANIM_ART_EXP1, b.Where);
				Explosion_Damage(b.Where, 120, source, WARHEAD_HE);
				Sound_Effect(VOC_XPLOS, b.Where);
				Noise(b.Where, 12);
				break;
			case BLAST_BIG:
				new AnimClass(Roll(0, 1) ? ANIM_NAPALM3 : ANIM_FBALL1, b.Where);
				Explosion_Damage(b.Where, 200, source, WARHEAD_HE);
				Sound_Effect(VOC_XPLOBIG4, b.Where);
				Noise(b.Where, 12);
				break;
			case BLAST_SLOW:
				Slow_Motion(25);
				break;
		}
	}
}

static void Call_Support(int kind, COORDINATE at, HouseClass * player)
{
	CELL cell = Coord_Cell(at);
	if (!Map.In_Radar(cell) || kind < 0 || kind >= SUP_KINDS || Stock[kind] <= 0) return;
	Stock[kind]--;
	Armed = -1;
	Called++;
	COORDINATE from = Hero_Alive() ? Body()->Center_Coord() : at;
	char text[96];
	switch (kind) {
		case SUP_ARTILLERY: {
			for (int i = 0; i < 10; i++) Add_Blast(Frame + 2 * Second + i * 4 + Roll(0, 3), Coord_Move(at, (DirType)Roll(0, 255), Roll(0, 0x0240)), BLAST_SHELL);
			Add_Blast(Frame + 2 * Second, at, BLAST_SLOW);
			sprintf(text, "Artillery: shot, over. Splash in two seconds.");
			break;
		}
		case SUP_CARPET: {
			DirType line = Direction256(from, at);
			for (int i = -5; i <= 5; i++) Add_Blast(Frame + 3 * Second + (i + 5) * 3, Coord_Move(at, line, i * 0x00B0), BLAST_BIG);
			Add_Blast(Frame + 3 * Second, at, BLAST_SLOW);
			sprintf(text, "Bombers inbound. Keep your head down.");
			break;
		}
		case SUP_NAPALM: {
			Create_Air_Reinforcement(player, AIRCRAFT_A10, 2, MISSION_HUNT, ::As_Target(cell), TARGET_NONE);
			for (int i = 0; i < MAX_STRIKES; i++) if (Strikes[i].Until <= Frame) {
				Strikes[i].Kind = kind; Strikes[i].Where = at; Strikes[i].Bomb = NULL; Strikes[i].Until = Frame + 90 * Second; Strikes[i].Slowed = false;
				break;
			}
			sprintf(text, "A-10s inbound with napalm.");
			break;
		}
		case SUP_ION: {
			AnimClass * a = new AnimClass(ANIM_ION_CANNON, Cell_Coord(cell));
			if (a != NULL) a->Set_Owner(player->Class->House);
			Add_Blast(Frame + 11, at, BLAST_SLOW);			// as the beam strikes
			Noise(at, 12);
			Speak(VOX_ION_CHARGING, player);
			sprintf(text, "Ion cannon firing.");
			break;
		}
		case SUP_NUKE: {
			BulletClass * bullet = new BulletClass(BULLET_NUKE_DOWN);
			if (bullet != NULL) {
				COORDINATE start = Cell_Coord(XY_Cell(Cell_X(cell), 0));
				bullet->Assign_Target(::As_Target(cell));
				bullet->Payback = NULL;
				bullet->Strength = 1;
				if (!bullet->Unlimbo(start, DIR_S)) { delete bullet; bullet = NULL; }
				else bullet->PrimaryFacing.Set_Current(DIR_S);
			}
			for (int i = 0; bullet != NULL && i < MAX_STRIKES; i++) if (Strikes[i].Until <= Frame) {
				Strikes[i].Kind = kind; Strikes[i].Where = at; Strikes[i].Bomb = bullet; Strikes[i].Until = Frame + 30 * Second; Strikes[i].Slowed = false;
				break;
			}
			Speak(VOX_INCOMING_NUKE, player);
			sprintf(text, "Nuclear strike inbound. Get clear!");
			break;
		}
		case SUP_SUPPLY:
			Drop.Where = Cell_Coord(cell);
			Drop.At = Frame + 3 * Second;
			Drop.Until = Drop.At + 90 * Second;
			Drop.Down = false;
			sprintf(text, "Supplies on the way. Look for the smoke.");
			break;
	}
	Tell(text, 3);
	Ping(at);
}

// Strikes that land when they land: slow motion as the A-10s pass over, and as the nuke goes off.
static void Strikes_AI(HouseClass * player)
{
	for (int i = 0; i < MAX_STRIKES; i++) {
		Strike & s = Strikes[i];
		if (s.Until <= Frame || s.Slowed) continue;
		if (s.Kind == SUP_NAPALM) {
			for (int k = 0; k < Aircraft.Count(); k++) {
				AircraftClass * a = Aircraft.Ptr(k);
				// Once the first A-10 has let its napalm go over the target: slow motion as it lands.
				if (a->House == player && *a == AIRCRAFT_A10 && a->Ammo < a->Class->MaxAmmo && Distance(a->Center_Coord(), s.Where) < 0x0500) {
					s.Slowed = true; Add_Blast(Frame + 6, s.Where, BLAST_SLOW); Noise(s.Where, 12); break;
				}
			}
		} else if (s.Kind == SUP_NUKE) {
			bool flying = false;
			for (int k = 0; k < Bullets.Count(); k++) if (Bullets.Ptr(k) == s.Bomb) flying = true;
			if (!flying) { s.Slowed = true; Slow_Motion(40); Noise(s.Where, 14); }
		}
	}
}

static void Support_Keys(int pressed)
{
	if (!(pressed & OPS_KEY_SUPPORT)) return;
	for (int step = 1; step <= SUP_KINDS; step++) {
		int k = Armed + step;
		if (k >= SUP_KINDS) break;
		if (Stock[k] > 0) {
			Armed = k;
			char text[96];
			sprintf(text, "%s ready: left click to call it in. T for the next.", SupportName[k]);
			Tell(text, 3);
			return;
		}
	}
	if (Armed >= 0) { Armed = -1; Tell("Air support put away.", 2); return; }
	Tell("No air support. Buy it at your communications centre.", 3);
}

static int Support_Total(void)
{
	int n = 0;
	for (int k = 0; k < SUP_KINDS; k++) n += Stock[k];
	return n;
}

static void Supply_AI(HouseClass * player)
{
	if (Drop.Where == 0) return;
	if (!Drop.Down) {
		if (Frame < Drop.At) return;
		Drop.Down = true;
		new AnimClass(ANIM_SMOKE_M, Drop.Where, 0, 30);
		CELL c = Coord_Cell(Drop.Where);
		Put(player->Class->House, UnitTypeClass::As_Reference(Side == HOUSE_BAD ? UNIT_BUGGY : UNIT_JEEP).IniName, XY_Cell(Cell_X(c) + 1, Cell_Y(c)), MISSION_GUARD);
		Ping(Drop.Where);
		Sound_Effect(VOC_TOSS, Drop.Where);
		Tell("Supplies down, with a ride. Walk over to pick them up.", 3);
		return;
	}
	if (Frame >= Drop.Until) { Drop.Where = 0; Tell("The supplies were picked clean.", 2); return; }
	if (!Hero_Alive() || RideTarget != TARGET_NONE || Distance(Hero->Center_Coord(), Drop.Where) > 0x0180) return;
	Hero->Strength = Hero->Class_Of().MaxStrength;
	Grenades = max(Grenades, 12);
	ArmourPoints = max(ArmourPoints, 300);
	Drop.Where = 0;
	SuppliesTaken++;
	Sound_Effect(VOC_BUTTON, Hero->Center_Coord());
	Tell("Supplies: full health, 12 grenades and body armour.", 3);
}
