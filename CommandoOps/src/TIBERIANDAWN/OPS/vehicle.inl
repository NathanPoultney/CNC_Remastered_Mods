/*
** vehicle.inl -- the Commando's rides: bought, borrowed or stolen, driven with W A S D, flown, and fired where he aims.
** Included by ops.cpp inside namespace Ops.
**
** While he is inside, the Commando is lifted off the map (Limbo) and the vehicle is his body: the camera follows it,
** it sees for him, the mouse aims its gun (left: main weapon, right or G: second weapon). E gets out (a helicopter lands
** first). An own, allied or civilian vehicle is entered at once; an enemy one is hijacked by holding E beside it for two
** seconds, and its driver is thrown out.
*/
static COORDINATE RideLast;					// where the ride was last frame: to put him back if it blows up
static long NextRideShot[2];

// The Orca's right mouse button: rockets in quick succession at the cursor, each a full rocket, each a little off it.
enum { BARRAGE_ROCKETS = 6, BARRAGE_GAP = 2, BARRAGE_SPREAD = 0x00C0, BARRAGE_RELOAD = 8 };	// frames between; leptons; seconds
static int BarrageLeft;						// rockets still to go
static long BarrageNext, BarrageReady;		// the next one's frame; when it can be called again, on the real-time clock
static COORDINATE BarrageAt;
static int BarrageFired, BarrageWorst;		// for the tests: rockets fired, and the furthest one's mark from the cursor
static bool Has_Barrage(TechnoClass const * v) { return v != NULL && v->What_Am_I() == RTTI_AIRCRAFT && *(AircraftClass const *)v == AIRCRAFT_ORCA; }
static TARGET HijackOf = TARGET_NONE;
static long HijackFrom;
static long NextRunOver;
static bool Landing;

static int RideVX, RideVY;			// the ride's speed, 1/16ths of a lepton a frame
static bool Is_Flyer(TechnoClass const * t) { return t != NULL && t->What_Am_I() == RTTI_AIRCRAFT; }
static int Altitude_Of(TechnoClass const * t) { return Is_Flyer(t) ? ((AircraftClass const *)t)->Altitude : 0; }
static char const * Name_Of(TechnoClass const * t) { return Text_String(t->Techno_Type_Class()->Full_Name()); }

static TechnoClass * Riding(void) { return RideTarget != TARGET_NONE ? Alive(RideTarget) : NULL; }

static bool Can_Ride(TechnoClass const * t)
{
	if (t == NULL || !t->IsActive || t->IsInLimbo || t->Strength <= 0) return false;
	if (t->What_Am_I() == RTTI_UNIT) {
		UnitType u = ((UnitClass const *)t)->Class->Type;
		return u != UNIT_GUNBOAT && u != UNIT_TRIC && u != UNIT_TREX && u != UNIT_RAPT && u != UNIT_STEG;
	}
	if (t->What_Am_I() == RTTI_AIRCRAFT) {
		AircraftType a = ((AircraftClass const *)t)->Class->Type;
		return (a == AIRCRAFT_HELICOPTER || a == AIRCRAFT_ORCA || a == AIRCRAFT_TRANSPORT) && Altitude_Of(t) == 0;
	}
	return false;
}

static bool Friendly(TechnoClass const * t, HouseClass * player)
{
	HousesType h = t->House->Class->House;
	return t->House == player || h == HOUSE_NEUTRAL || player->Is_Ally(h);
}

// The rideable vehicle closest to the Commando: next to him, diagonals too.
static TechnoClass * Near_Ride(void)
{
	TechnoClass * best = NULL;
	int best_d = 0x0200;
	COORDINATE at = Hero->Center_Coord();
	for (int i = 0; i < Units.Count(); i++) {
		UnitClass * u = Units.Ptr(i);
		if (!Can_Ride(u)) continue;
		int d = Distance(at, u->Center_Coord());
		if (d < best_d) { best_d = d; best = u; }
	}
	for (int i = 0; i < Aircraft.Count(); i++) {
		AircraftClass * a = Aircraft.Ptr(i);
		if (!Can_Ride(a)) continue;
		int d = Distance(at, a->Center_Coord());
		if (d < best_d) { best_d = d; best = a; }
	}
	return best;
}

/*
** Defences the Commando can man: his side's (or an ally's) guard towers, gun turrets, obelisks and SAM sites. Inside,
** the building is his body like a ride: it stops picking targets of its own, the mouse aims and fires it, and its kills
** are his. It stays his side's building.
*/
static bool Is_Post(TechnoClass const * t) { return t != NULL && t->What_Am_I() == RTTI_BUILDING; }

static bool Can_Man(BuildingClass const * b, HouseClass * player)
{
	if (b == NULL || !b->IsActive || b->IsInLimbo || b->Strength <= 0 || Keep_Building(b)) return false;
	StructType s = *b;
	if (s != STRUCT_GTOWER && s != STRUCT_ATOWER && s != STRUCT_TURRET && s != STRUCT_OBELISK && s != STRUCT_SAM) return false;
	HousesType h = b->House->Class->House;
	return b->House == player || h == Side || player->Is_Ally(h);
}

static BuildingClass * Near_Post(HouseClass * player)
{
	BuildingClass * best = NULL;
	int best_d = 0x0200;
	COORDINATE at = Hero->Center_Coord();
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (!Can_Man(b, player)) continue;
		int d = Distance(at, b->Center_Coord());
		if (d < best_d) { best_d = d; best = b; }
	}
	return best;
}

static void Park(TechnoClass * v)
{
	if (Is_Post(v)) {							// a defence: stops looking for targets of its own
		v->Assign_Target(TARGET_NONE);
		v->Assign_Mission(MISSION_SLEEP);
		v->Commence();
		return;
	}
	FootClass * f = (FootClass *)v;
	f->Assign_Target(TARGET_NONE);
	f->Assign_Destination(TARGET_NONE);
	f->Assign_Mission(MISSION_SLEEP);
	f->Commence();
	if (v->What_Am_I() == RTTI_UNIT) f->Stop_Driver();
}

static void Get_In(TechnoClass * v, HouseClass * player)
{
	if (v->House != player && !Is_Post(v)) v->Captured(player);
	Standing_Sync(player);						// taking a ride is not a kill
	Park(v);
	if (Prone) { Prone = false; Hero->IsProne = false; }
	Hero->Limbo();
	RideTarget = v->As_Target();
	RideLast = v->Center_Coord();
	RideVX = RideVY = 0;
	HijackOf = TARGET_NONE;
	Landing = false;
	NextRideShot[0] = NextRideShot[1] = Frame + Second / 2;
	if (Is_Flyer(v)) {
		AircraftClass * a = (AircraftClass *)v;
		a->Ops_Fly(true);						// up to flying height, a little at a time
		a->Fly_Speed(0, MPH_IMMOBILE);
	}
	char text[96];
	if (Is_Post(v)) sprintf(text, "Manning the %s. Left mouse fires. E to get out.", Name_Of(v));
	else if (Has_Barrage(v)) sprintf(text, "In the %s. Left mouse fires, right mouse a barrage of %d rockets. E to get out.", Name_Of(v), (int)BARRAGE_ROCKETS);
	else sprintf(text, "In the %s. Left mouse fires, right mouse the second weapon. E to get out.", Name_Of(v));
	Tell(text, 4);
}

// Out of the ride, on the ground beside it. 'forced': it blew up, so wherever there is room.
static bool Get_Out(bool forced)
{
	TechnoClass * v = Riding();
	COORDINATE at = v != NULL ? v->Center_Coord() : RideLast;
	if (v != NULL && Is_Flyer(v) && !forced) {
		AircraftClass * a = (AircraftClass *)v;
		if (a->Altitude > 0) {
			if (!Landing) {
				if (!a->Is_LZ_Clear(::As_Target(Coord_Cell(at)))) { Tell("No room to land here.", 2); return false; }
				a->Ops_Fly(false);
				Landing = true;
				Tell("Landing.", 2);
			}
			return false;						// out once it is down
		}
	}
	TARGET keep = RideTarget;
	RideTarget = TARGET_NONE;
	if (!Scan_Place_Object(Hero, Coord_Cell(at))) { RideTarget = forced ? TARGET_NONE : keep; return false; }
	Hero->Assign_Mission(MISSION_SLEEP);
	Hero->Commence();
	Landing = false;
	if (v != NULL) {
		v->Assign_Mission(MISSION_GUARD);
		v->Commence();
	}
	return true;
}

// Point a ride. Aircraft are drawn, and launch their missiles, along a second facing of their own: turn that too.
static void Face(TechnoClass * v, DirType dir)
{
	v->PrimaryFacing.Set(dir);
	if (Is_Flyer(v)) ((AircraftClass *)v)->SecondaryFacing.Set(dir);
}

// An aircraft in the air turns toward the cursor, briskly but not in one jump; with the cursor right on top of it, it
// holds its heading. False when there is no cursor to face.
enum { FLYER_TURN = 20 };			// most it turns a frame, of 256
static bool Face_Cursor(TechnoClass * v)
{
	COORDINATE look;
	if (!Is_Flyer(v) || Altitude_Of(v) == 0 || !Aim_Point(look)) return false;
	if (Distance(v->Center_Coord(), look) < 0x0080) return true;
	int now = ((AircraftClass *)v)->SecondaryFacing.Current();
	int turn = (signed char)(True_Dir(v->Center_Coord(), look) - now);
	turn = max(-(int)FLYER_TURN, min((int)FLYER_TURN, turn));
	Face(v, (DirType)((now + turn) & 0xFF));
	return true;
}

// The turret swings toward the cursor, whichever way the hull points or drives.
enum { TURRET_TURN = 32 };			// most it turns a frame, of 256: right round in about half a second
static void Turret_To_Cursor(TechnoClass * v)
{
	COORDINATE look;
	if (v->What_Am_I() != RTTI_UNIT || !((UnitClass *)v)->Class->IsTurretEquipped || !Aim_Point(look)) return;
	if (Distance(v->Center_Coord(), look) < 0x0040) return;
	UnitClass * u = (UnitClass *)v;
	int now = u->SecondaryFacing.Current();
	int turn = (signed char)(True_Dir(v->Center_Coord(), look) - now);
	if (turn == 0) return;
	turn = max(-(int)TURRET_TURN, min((int)TURRET_TURN, turn));
	u->SecondaryFacing.Set((DirType)((now + turn) & 0xFF));
	u->Mark(MARK_CHANGE);
}

// How quickly a ride gets up to speed, in percent of the gap a frame: tracks are heavy, wheels light, aircraft drift.
static int Ride_Accel(TechnoClass * v)
{
	if (Is_Flyer(v)) return 12;
	if (v->What_Am_I() == RTTI_UNIT && ((UnitClass *)v)->Class->Speed == SPEED_TRACK) return 10;
	return 18;
}

static int Drive_Speed(TechnoClass * v)
{
	int mph = v->What_Am_I() == RTTI_UNIT ? (int)((UnitClass *)v)->Class->MaxSpeed : (int)((AircraftClass *)v)->Class->MaxSpeed;
	return max(6, min(Is_Flyer(v) ? 48 : 40, mph * Tune.RideSpeed / 100));		// its own speed in the original game
}

static bool Ride_Step(TechnoClass * v, int mx, int my)
{
	COORDINATE from = v->Coord;
	COORDINATE to = XY_Coord(Coord_X(from) + mx, Coord_Y(from) + my);
	CELL fc = Coord_Cell(from), tc = Coord_Cell(to);
	if (!Map.In_Radar(tc)) return false;
	bool fly = Is_Flyer(v);
	if (!fly && tc != fc && v->Can_Enter_Cell(tc) != MOVE_OK) return false;
	v->Mark(MARK_UP);
	v->Coord = to;
	v->Mark(MARK_DOWN);
	if (!fly && tc != fc) v->Per_Cell_Process(false);
	return true;
}

static void Drive(TechnoClass * v)
{
	int keys = Input.Keys;
	int dx = ((keys & OPS_KEY_RIGHT) ? 1 : 0) - ((keys & OPS_KEY_LEFT) ? 1 : 0);
	int dy = ((keys & OPS_KEY_DOWN) ? 1 : 0) - ((keys & OPS_KEY_UP) ? 1 : 0);
	Moving = false;
	bool fly = Is_Flyer(v);
	if (fly) {
		AircraftClass * a = (AircraftClass *)v;
		a->Fly_Speed(0, MPH_IMMOBILE);			// it goes only where it is steered
		if (Landing) {
			if (a->Altitude == 0) Get_Out(true);	// down: out he gets
			return;
		}
		if (a->Altitude < AircraftClass::FLIGHT_LEVEL) a->Ops_Fly(true);
		else a->Ops_Hover();
		if (a->Altitude == 0) return;			// on the pad: no taxiing
	}
	int tx = 0, ty = 0;
	if (dx != 0 || dy != 0) {
		int speed = Drive_Speed(v);
		if (dx != 0 && dy != 0) speed = speed * 181 / 256;
		tx = dx * speed * 16; ty = dy * speed * 16;
	}
	int accel = Ride_Accel(v);
	Ease(RideVX, tx, (tx != 0 && (tx > 0) == (RideVX > 0)) || RideVX == 0 ? accel : accel * 3 / 2);
	Ease(RideVY, ty, (ty != 0 && (ty > 0) == (RideVY > 0)) || RideVY == 0 ? accel : accel * 3 / 2);
	int mx = RideVX / 16, my = RideVY / 16;
	if (mx != 0 || my != 0) {
		Moving = Ride_Step(v, mx, my);
		if (!Moving) {
			bool sx = mx != 0 && Ride_Step(v, mx, 0);
			bool sy = !sx && my != 0 && Ride_Step(v, 0, my);
			if (!sx) RideVX = 0;
			if (!sy) RideVY = 0;
			Moving = sx || sy;
		}
		if (Moving && v->What_Am_I() == RTTI_UNIT) ((UnitClass *)v)->Overrun_Square(Coord_Cell(v->Coord), false);	// tracks crush soldiers
	}
	if (dx != 0 || dy != 0) {
		DirType dir = (DirType)Desired_Facing256(0, 0, dx * 16, dy * 16);
		if (!fly || !Face_Cursor(v)) Face(v, dir);		// in the air the nose follows the cursor; W A S D strafe
	} else if (fly) {
		Face_Cursor(v);
	}
	Turret_To_Cursor(v);
	FootClass * f = (FootClass *)v;
	f->Assign_Target(TARGET_NONE);
	f->Assign_Destination(TARGET_NONE);
	if (f->Mission != MISSION_SLEEP) { f->Assign_Mission(MISSION_SLEEP); f->Commence(); }
}

// Something to shoot near the aim point: the closest soldier, vehicle or aircraft not on our side, or a building.
static TARGET Target_Near(COORDINATE at, TechnoClass const * self)
{
	HouseClass * player = Player();
	TARGET best = TARGET_NONE;
	int best_d = 0x00C0;
	auto look = [&](TechnoClass * t) {
		if (t == self || t == Hero || t->IsInLimbo || t->Strength <= 0) return;
		if (player != NULL && (t->House == player || player->Is_Ally(t->House->Class->House))) return;
		int d = Distance(at, t->Center_Coord());
		if (d < best_d) { best_d = d; best = t->As_Target(); }
	};
	for (int i = 0; i < Infantry.Count(); i++) look(Infantry.Ptr(i));
	for (int i = 0; i < Units.Count(); i++) look(Units.Ptr(i));
	for (int i = 0; i < Aircraft.Count(); i++) look(Aircraft.Ptr(i));
	if (best == TARGET_NONE) {
		BuildingClass * b = Map[Coord_Cell(at)].Cell_Building();
		if (b != NULL && b->Strength > 0 && (player == NULL || (b->House != player && !player->Is_Ally(b->House->Class->House)))) best = b->As_Target();
	}
	return best;
}

static bool Ride_Fire(TechnoClass * v, int which, COORDINATE at)
{
	TechnoTypeClass const & tc = *v->Techno_Type_Class();
	WeaponType w = which == 0 ? tc.Primary : tc.Secondary;
	if (w == WEAPON_NONE || Frame < NextRideShot[which]) return false;
	if (Is_Flyer(v) && Altitude_Of(v) < AircraftClass::FLIGHT_LEVEL / 2) return false;
	DirType dir = True_Dir(v->Center_Coord(), at);
	AimDir = dir;
	if (v->What_Am_I() == RTTI_UNIT && tc.IsTurretEquipped) ((UnitClass *)v)->SecondaryFacing.Set(dir);
	else if (!Moving || Is_Flyer(v)) Face(v, dir);
	COORDINATE from = v->Fire_Coord(which);		// the end of the barrel: a shot past its range is cut short along the line from there
	int range = v->Weapon_Range(which);
	double ox = Coord_X(at) - Coord_X(from), oy = Coord_Y(at) - Coord_Y(from);
	int dist = (int)sqrt(ox * ox + oy * oy);		// the game's Distance() runs up to an eighth long on diagonals
	if (dist > range) { at = Along(from, at, range, 0); dist = range; }
	TARGET target = Target_Near(at, v);
	COORDINATE spot = at;						// the ground right under the cursor, when nobody is there
	if (target == TARGET_NONE) target = ::As_Target(Coord_Cell(at));
	int chance = min(99, Accuracy_At(Weapon_Accuracy(w), Weapons[w].Range, range, dist, Moving) + 10);	// his hands on the gun: a steadier aim than the enemy's
	LastChance = chance;
	Shots++;
#ifdef OPS_TEST
	if (TestSure) chance = 100;
#endif
	// Shots at the ground land under the cursor, and so does everything from a helicopter; otherwise a miss goes wide.
	if (As_Object(target) != NULL && !Is_Flyer(v) && Roll(1, 100) > chance) {
		spot = Coord_Move(at, (DirType)Roll(0, 255), Roll(0x0100, 0x0200));
		target = ::As_Target(Coord_Cell(spot));
		Misses++;
	} else if (Is_Target_Infantry(target) || Is_Target_Unit(target) || Is_Target_Building(target) || Is_Target_Aircraft(target)) {
		Hits++;
	}
	if (tc.MaxAmmo > 0) v->Ammo = tc.MaxAmmo;		// the Commando's rides never run dry
	// Ground vehicles: the game's own gate refuses a shot while the vehicle drives or its turret turns, and their
	// gun's sound is played by the game's targeting, not by firing; he fires on the move and is heard.
	BulletClass * b = v->What_Am_I() == RTTI_UNIT ? v->TechnoClass::Fire_At(target, which) : v->Fire_At(target, which);
	if (b != NULL && v->What_Am_I() == RTTI_UNIT) Sound_Effect(Weapons[w].Sound, from);
	if (b != NULL) RideFired++;
	if (b != NULL && Is_Post(v)) b->Payback = Hero;	// a manned defence's kills are his
	True_Aim(b, spot);
#ifdef OPS_TEST
	if (b != NULL) { Watched = b; WatchedLast = b->Coord; }
#endif
	if (b != NULL && b->Class->IsInvisible) {		// machine guns hit at once with an unseen round: show a tracer too
		BulletClass * t = new BulletClass(BULLET_TRACER);
		if (t != NULL) {
			t->Assign_Target(target);
			t->Strength = 0;
			ObjectClass * o = As_Object(target);
			COORDINATE fc = v->Fire_Coord(which), tc = o != NULL ? o->Target_Coord() : spot;
			if (!t->Unlimbo(fc, True_Dir(fc, tc))) delete t;
			else { t->Strength = 0; Straight(t, tc); }
		}
	}
	Gun_Noise(from, 9);
	NextRideShot[which] = Frame + max(4, (int)Weapons[w].ROF);
	LastShot = Frame;
	return b != NULL;
}

static void Barrage_Reset(void) { BarrageLeft = BarrageFired = BarrageWorst = 0; BarrageNext = BarrageReady = 0; }

static void Barrage(TechnoClass * v, COORDINATE at)
{
	if (BarrageLeft > 0 || Clock < BarrageReady || Altitude_Of(v) < AircraftClass::FLIGHT_LEVEL / 2) return;
	BarrageLeft = BARRAGE_ROCKETS;
	BarrageNext = Frame;
	BarrageAt = at;
	BarrageReady = Clock + BARRAGE_RELOAD * Second;
}

static bool Aim(COORDINATE & at, bool & exact);

// The rockets follow the cursor as they go, whether or not the button is still down.
static void Barrage_AI(TechnoClass * v)
{
	if (BarrageLeft <= 0) return;
	if (!Has_Barrage(v) || Landing) { BarrageLeft = 0; return; }
	if (Frame < BarrageNext) return;
	COORDINATE at;
	bool exact;
	if (Aim(at, exact)) BarrageAt = at;
	int off = Roll(0, BARRAGE_SPREAD);
	COORDINATE mark = Along(BarrageAt, Coord_Move(BarrageAt, (DirType)Roll(0, 255), 0x0100), off, 0);
	long wait = NextRideShot[0];				// its ordinary fire keeps its own time
	NextRideShot[0] = 0;
	if (Ride_Fire(v, 0, mark)) { BarrageFired++; BarrageWorst = max(BarrageWorst, off); }
	NextRideShot[0] = wait;
	BarrageLeft--;
	BarrageNext = Frame + BARRAGE_GAP;
}

// Knock the Commando a cell away from 'away''s direction, wherever there is room.
static void Knock_Back(DirType away)
{
	CELL here = Coord_Cell(Hero->Coord);
	for (int turn = 0; turn < 8; turn++) {
		CELL c = Adjacent_Cell(here, (FacingType)((Dir_Facing(away) + turn) & 7));
		if (Map.In_Radar(c) && Hero->Can_Enter_Cell(c) == MOVE_OK) {
			Hero->Mark(MARK_UP);
			Hero->Clear_Occupy_Bit(Hero->Coord);
			Hero->Coord = Cell_Coord(c);
			Hero->Set_Occupy_Bit(Hero->Coord);
			Hero->Mark(MARK_DOWN);
			break;
		}
	}
}

// Hijacking is a struggle with the driver: press E beside an enemy vehicle, then the three keys it asks for (W, A, S
// or D), each in time. A wrong key or a slow one and he throws the Commando off, hurt, and comes after him.
enum { HIJACK_MOVES = 3 };
static int const HijackKeys[4] = {OPS_KEY_UP, OPS_KEY_LEFT, OPS_KEY_DOWN, OPS_KEY_RIGHT};
static char const * const HijackKeyName[4] = {"W", "A", "S", "D"};
static int HijackStep, HijackWant;
static long HijackBy;
static int HijackFails;						// for the tests

static void Hijack_Prompt_Next(void)
{
	HijackWant = Roll(0, 3);
	HijackBy = Frame + Second * 16 / 5;		// 3.2 seconds a key
}

static void Thrown_Off(TechnoClass * v, char const * why)
{
	HijackOf = TARGET_NONE;
	HijackFails++;
	FootClass * f = (FootClass *)v;
	f->Assign_Mission(MISSION_GUARD);
	f->Commence();
	int damage = 15;
	Hero->Take_Damage(damage, 0, WARHEAD_HE, v);
	if (Hero->Strength <= 0 || Hero->IsInLimbo) return;
	Knock_Back(True_Dir(v->Center_Coord(), Hero->Center_Coord()));
	if (v->Techno_Type_Class()->Primary != WEAPON_NONE) {
		f->Assign_Target(Hero->As_Target());
		f->Assign_Mission(MISSION_ATTACK);
		f->Commence();
	}
	Tell(why, 2);
}

static void Hijack(HouseClass * player)
{
	TechnoClass * v = Alive(HijackOf);
	if (v == NULL || !Can_Ride(v) || Distance(Hero->Center_Coord(), v->Center_Coord()) > 0x0200) {
		if (v != NULL) { FootClass * f = (FootClass *)v; f->Assign_Mission(MISSION_GUARD); f->Commence(); }
		HijackOf = TARGET_NONE;
		Tell("Hijack stopped.", 2);
		return;
	}
	int moves = Pressed & (OPS_KEY_UP | OPS_KEY_LEFT | OPS_KEY_DOWN | OPS_KEY_RIGHT);
	if (moves & ~HijackKeys[HijackWant]) { Thrown_Off(v, "Wrong move! The driver throws you off."); return; }
	if (Frame > HijackBy) { Thrown_Off(v, "Too slow! The driver throws you off."); return; }
	if (moves == 0) return;
	if (++HijackStep < HIJACK_MOVES) { Hijack_Prompt_Next(); return; }
	HousesType crew_house = v->House->Class->House;
	CELL at = Coord_Cell(v->Center_Coord());
	Get_In(v, player);
	Put(crew_house, "E1", at, MISSION_GUARD);		// the driver, out on his ear
	char text[96];
	sprintf(text, "Hijacked the %s!", Name_Of(v));
	Tell(text, 3);
}

static void Start_Hijack(TechnoClass * v)
{
	HijackOf = v->As_Target();
	HijackFrom = Frame;
	HijackStep = 0;
	Hijack_Prompt_Next();
	HijackBy += Second / 2;						// a moment to read the first one
	Park(v);
}

static void Hijack_Prompt(char * out, int size)
{
	_snprintf(out, size, "Hijack: press %s! (%d/%d)", HijackKeyName[HijackWant], HijackStep + 1, (int)HIJACK_MOVES);
}

// A vehicle runs into the Commando: he is knocked aside and hurt, not squashed.
bool Run_Over(TechnoClass * by, ObjectClass * victim)
{
	if (!Enabled || Hero == NULL || victim != Hero) return false;
	if (Frame < NextRunOver) return true;
	NextRunOver = Frame + Second;
	int damage = 30;
	Hero->Take_Damage(damage, 0, WARHEAD_HE, by);
	if (Hero->Strength <= 0 || Hero->IsInLimbo) return true;
	Knock_Back(by != NULL ? True_Dir(by->Center_Coord(), Hero->Center_Coord()) : (DirType)Roll(0, 255));
	Tell("Run over!", 1.5f);
	return true;
}

// Each frame in a ride: keep it alive and steered. False when the Commando is out of it.
/*
** Flares. F in the air throws them: for three seconds every homing missile after the aircraft (the ones on the way and
** any fired meanwhile) chases a flare instead and goes off a few cells away. Then they take twelve seconds to reload.
*/
enum { FLARE_TIME = 3 * TICKS_PER_SECOND, FLARE_RELOAD = 12 * TICKS_PER_SECOND };

static void Flare(TechnoClass * v)
{
	if (!Is_Flyer(v) || Altitude_Of(v) == 0) return;
	if (Frame < FlareReady) { Tell("Flares reloading.", 1); return; }
	FlareUntil = Frame + FLARE_TIME;
	FlareReady = Frame + FLARE_RELOAD;
	Sound_Effect(VOC_TOSS, v->Center_Coord());
	Tell("Flares!", 1);
}

static void Flare_AI(TechnoClass * v)
{
	if (Frame >= FlareUntil || !Is_Flyer(v)) return;
	COORDINATE here = v->Center_Coord();
	if ((Frame & 1) == 0) {					// the flares, dropping away behind it
		COORDINATE spot = Coord_Add(Coord_Move(here, (DirType)Roll(0, 255), Roll(0x0040, 0x0100)), XYP_Coord(0, -Altitude_Of(v)));
		new AnimClass(Roll(0, 1) ? ANIM_NAPALM1 : ANIM_PIFF, spot);
	}
	TARGET me = v->As_Target();
	for (int i = 0; i < Bullets.Count(); i++) {
		BulletClass * b = Bullets.Ptr(i);
		if (b == NULL || !b->IsActive || b->IsInLimbo || !b->Class->IsHoming || b->Ops_Target() != me) continue;
		CELL c = Coord_Cell(Coord_Move(here, (DirType)Roll(0, 255), Roll(0x0200, 0x0400)));
		if (!Map.In_Radar(c)) c = Coord_Cell(here);
		b->Assign_Target(::As_Target(c));
		Decoyed++;
	}
}

// "F: flares" and whether they are ready, for the prompt.
static void Flare_Prompt(char * out, int size, TechnoClass * v)
{
	if (!Is_Flyer(v) || Altitude_Of(v) == 0) return;
	int len = (int)strlen(out);
	if (Frame < FlareReady) _snprintf(out + len, size - len, "   F: flares in %ld s", (FlareReady - Frame) / TICKS_PER_SECOND + 1);
	else _snprintf(out + len, size - len, "   F: flares");
}

/*
** Repair pads. A ground vehicle parked beside its side's repair facility is mended for free, a little at a time.
*/
static void Repair_AI(TechnoClass * v, HouseClass * player)
{
	RepairPct = -1;
	if (Is_Flyer(v) || Outcast) return;
	int max_hp = v->Techno_Type_Class()->MaxStrength;
	if (v->Strength >= max_hp) return;
	COORDINATE here = v->Center_Coord();
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (!b->IsActive || b->IsInLimbo || *b != STRUCT_REPAIR || b->Strength <= 0) continue;
		if (!(b->House == player || b->House->Class->House == Side || player->Is_Ally(b->House->Class->House))) continue;
		if (Distance(here, b->Center_Coord()) > 0x0280) continue;
		if (Frame % 5 == 0) v->Strength = (short)min(max_hp, v->Strength + max(1, max_hp / 30));
		RepairPct = v->Strength * 100 / max_hp;
		return;
	}
}

/*
** Harvesters. Left mouse on a Tiberium field lifts a level of it every half second; left mouse beside one of your
** side's refineries empties the load into your cash, 25 a step as in the original game.
*/
static bool Is_Harvester(TechnoClass const * v) { return v != NULL && v->What_Am_I() == RTTI_UNIT && *(UnitClass const *)v == UNIT_HARVESTER; }
static long NextHarvest;

static BuildingClass * Near_Refinery(TechnoClass * v, HouseClass * player)
{
	COORDINATE here = v->Center_Coord();
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (!b->IsActive || b->IsInLimbo || *b != STRUCT_REFINERY || b->Strength <= 0) continue;
		if (!(b->House == player || b->House->Class->House == Side || player->Is_Ally(b->House->Class->House))) continue;
		if (Distance(here, b->Center_Coord()) <= 0x0400) return b;		// beside it, any side
	}
	return NULL;
}

static void Harvest(TechnoClass * v, HouseClass * player)
{
	UnitClass * u = (UnitClass *)v;
	if (Near_Refinery(v, player) != NULL && !Outcast) {
		if (u->Tiberium == 0) { if (FireLatch == false) Tell("The harvester is empty.", 1); FireLatch = true; return; }
		int cash = u->Tiberium * UnitTypeClass::TIBERIUM_STEP;
		player->Refund_Money(cash);
		Earned += cash;
		u->Tiberium = 0;
		char text[64];
		sprintf(text, "Tiberium sold: +$%d", cash);
		Tell(text, 3);
		FireLatch = true;					// one unload a click
		return;
	}
	if (Frame < NextHarvest) return;
	NextHarvest = Frame + Second / 2;
	CellClass & cell = Map[Coord_Cell(v->Coord)];
	if (cell.Land_Type() != LAND_TIBERIUM) { Tell("No Tiberium here.", 1); return; }
	if (u->Tiberium >= UnitTypeClass::STEP_COUNT) { Tell("The harvester is full: take it to a refinery.", 2); return; }
	int levels = cell.Reduce_Tiberium(min((int)(cell.OverlayData % 6) + 1, (int)UnitTypeClass::STEP_COUNT - u->Tiberium));
	u->Tiberium += levels;
}

// The harvester's part of the prompt.
static void Harvest_Prompt(char * out, int size, TechnoClass * v, HouseClass * player)
{
	if (!Is_Harvester(v)) return;
	UnitClass * u = (UnitClass *)v;
	int len = (int)strlen(out);
	if (Near_Refinery(v, player) != NULL && u->Tiberium > 0) _snprintf(out + len, size - len, "   Left mouse: sell the load ($%d)", u->Tiberium * UnitTypeClass::TIBERIUM_STEP);
	else _snprintf(out + len, size - len, "   Left mouse on Tiberium: harvest (%d/%d)", u->Tiberium, UnitTypeClass::STEP_COUNT);
}

static bool Ride_AI(HouseClass * player)
{
	if (RideTarget == TARGET_NONE) return false;
	TechnoClass * v = Riding();
	if (v == NULL) {							// blown up under him
		RideTarget = TARGET_NONE;
		if (Scan_Place_Object(Hero, Coord_Cell(RideLast))) {
			Hero->Assign_Mission(MISSION_SLEEP);
			Hero->Commence();
			int damage = 40;
			Hero->Take_Damage(damage, 0, WARHEAD_HE, NULL);
			Tell("Your ride is wrecked! You crawl out.", 3);
		} else {
			Hero->Strength = 0;
			delete Hero;
			Hero = NULL;
		}
			Landing = false;
		return false;
	}
	RideLast = v->Center_Coord();
	if (Is_Post(v)) {							// a defence: nowhere to go
		Moving = false;
		if (v->Mission != MISSION_SLEEP) Park(v);
		return true;
	}
	Drive(v);
	if (!Riding()) return false;
	if (Pressed & OPS_KEY_FLARE) Flare(v);
	Flare_AI(v);
	Repair_AI(v, player);
	return true;
}
