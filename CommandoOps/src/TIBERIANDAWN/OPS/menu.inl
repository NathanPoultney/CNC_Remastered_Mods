/*
** menu.inl -- E to use what is close by: shops at your side's buildings, the contract board, informants in the
** villages, vehicles. A menu shows in the middle of the screen; a number key or a click picks a row.
** Included by ops.cpp inside namespace Ops, after world.inl, vehicle.inl and support.inl.
*/
enum MenuKind { MENU_NONE, MENU_SIDE, MENU_ARMS, MENU_CARS, MENU_AIR, MENU_COMMS, MENU_HOSPITAL, MENU_TIP, MENU_HITLIST, MENU_END, MENU_VIEW, MENU_INTRO };
enum ActKind { ACT_NONE, ACT_SIDE, ACT_GUN, ACT_GRENADES, ACT_ARMOUR, ACT_HEAL, ACT_UNIT, ACT_AIRCRAFT, ACT_SUPPORT, ACT_CONTRACT, ACT_TIP, ACT_MARK, ACT_BRIBE, ACT_CLOSE, ACT_END, ACT_VIEW, ACT_INTRO };
static bool IntroDone;					// the mission objective has been read
struct Row { char Text[72]; int Cost; int Act; int Arg; bool Ok; };
static int MenuOpen = MENU_NONE;
static Row Rows[OPS_MENU_ROWS];
static int RowCount;
static int MenuBreakRow;				// a heading goes above this row (1 = first); 0 for none
static char MenuBreakLabel[48];
static char MenuTitleText[48], MenuNoteText[96];
static TARGET MenuAt = TARGET_NONE;
static int SeenClicks, PrevDigits;
static int Bought;								// things bought, for the tests
static bool EndShown;							// the victory screen has been shown

// The player ends the match a winner: the computer players count as beaten.
static void End_Match(void)
{
	for (int i = 0; i < MPlayerCount; i++) {
		HouseClass * h = HouseClass::As_Pointer(MPlayerHouses[i]);
		if (h != NULL && !h->IsHuman) h->IsDefeated = true;
	}
	PlayerWins = true;
}

static int Shop_Of(BuildingClass const * b)
{
	switch (b->Class->Type) {
		case STRUCT_BARRACKS: case STRUCT_HAND: return MENU_ARMS;
		case STRUCT_WEAP: case STRUCT_AIRSTRIP: return MENU_CARS;
		case STRUCT_HELIPAD: return MENU_AIR;
		case STRUCT_RADAR: case STRUCT_EYE: return MENU_COMMS;
		case STRUCT_HOSPITAL: return MENU_HOSPITAL;
		default: return MENU_NONE;
	}
}

static char const * const ShopName[] = {"", "", "arms", "vehicles", "aircraft", "contracts and air support", "medical"};

// A shop the Commando stands beside: his side's buildings, or any hospital not the enemy's.
static BuildingClass * Near_Shop(void)
{
	if (Side == HOUSE_NONE || !Hero_Alive()) return NULL;
	COORDINATE at = Hero->Center_Coord();
	BuildingClass * best = NULL;
	int best_d = 1 << 30;
	for (int i = 0; i < Buildings.Count(); i++) {
		BuildingClass * b = Buildings.Ptr(i);
		if (b->IsInLimbo || b->Strength <= 0) continue;
		int kind = Shop_Of(b);
		if (kind == MENU_NONE) continue;
		HousesType h = b->House->Class->House;
		if (kind == MENU_HOSPITAL ? h == Foe : h != Side) continue;
		int d = Distance(at, b->Center_Coord());
		int reach = 0x0200 + 0x0080 * max(b->Class->Width(), b->Class->Height());
		if (d <= reach && d < best_d) { best_d = d; best = b; }
	}
	return best;
}

static InfantryClass * Near_Informant(void)
{
	if (Side == HOUSE_NONE || !Hero_Alive()) return NULL;
	for (int i = 0; i < InformantCount; i++) {
		TechnoClass * t = Alive(Informants[i]);
		// The game hands a dead informant's slot to the next soldier made (the Commando himself, when he comes back):
		// only a civilian still standing there is the informant.
		if (t == NULL || t == Hero || t->What_Am_I() != RTTI_INFANTRY || !((InfantryClass *)t)->Class->IsCivilian) continue;
		if (t->House == NULL || t->House->Class->House != HOUSE_NEUTRAL) continue;
		if (Distance(Hero->Center_Coord(), t->Center_Coord()) < 0x0180) return (InfantryClass *)t;
	}
	return NULL;
}

static void Add_Row(char const * text, int cost, int act, int arg, bool ok)
{
	if (RowCount >= OPS_MENU_ROWS) return;
	if (MenuOpen >= MENU_ARMS && MenuOpen <= MENU_COMMS) cost = Price(cost);	// your side charges what it thinks of you
	Row & r = Rows[RowCount++];
	if (cost > 0) _snprintf(r.Text, sizeof(r.Text), "%s  $%d", text, cost);
	else _snprintf(r.Text, sizeof(r.Text), "%s", text);
	r.Text[sizeof(r.Text) - 1] = 0;
	r.Cost = cost;
	r.Act = act;
	r.Arg = arg;
	r.Ok = ok;
}

static void Offer_Rows(void)
{
	for (int k = 0; k < MAX_OFFERS; k++) {
		char text[96];
		if (Offers[k].Kind == JOB_NONE) { Add_Row("No work going", 0, ACT_NONE, 0, false); continue; }
		_snprintf(text, sizeof(text), "%s ($%d)", Offers[k].Text, Offers[k].Reward);
		text[sizeof(text) - 1] = 0;
		Add_Row(text, 0, ACT_CONTRACT, k, true);
	}
}

static void Build_Menu(void)
{
	RowCount = 0;
	MenuBreakRow = 0;
	MenuBreakLabel[0] = 0;
	MenuNoteText[0] = 0;
	bool gdi = Side == HOUSE_GOOD;
	switch (MenuOpen) {
		case MENU_INTRO:
			strcpy(MenuTitleText, "MISSION OBJECTIVE");
			strcpy(MenuNoteText, "1, Enter or click to continue.");
			Add_Row("Continue", 0, ACT_INTRO, 0, true);
			Add_Row("Kill every enemy officer, their general included, to win the war.", 0, ACT_NONE, 0, false);
			Add_Row("Informants sell tips on where the officers are hiding.", 0, ACT_NONE, 0, false);
			Add_Row("Take contracts at your communications centre for cash.", 0, ACT_NONE, 0, false);
			Add_Row("Buy guns, armour, vehicles and air support at your base.", 0, ACT_NONE, 0, false);
			Add_Row("Jobs and kills raise your standing; hurting your own side lowers it.", 0, ACT_NONE, 0, false);
			break;
		case MENU_VIEW:
			strcpy(MenuTitleText, "How do you want to see the map?");
			strcpy(MenuNoteText, "F6 changes it later.");
			Add_Row("Fog of war: you see only what is in sight", 0, ACT_VIEW, 0, true);
			Add_Row("Map always visible", 0, ACT_VIEW, 1, true);
			break;
		case MENU_SIDE:
			strcpy(MenuTitleText, "Choose your side");
			strcpy(MenuNoteText, "Kill the other side's officers. Contracts pay; shops sell; vehicles are there for the taking.");
			Add_Row("GDI: start in the south-west base", 0, ACT_SIDE, HOUSE_GOOD, true);
			Add_Row("Nod: start in the north-east base", 0, ACT_SIDE, HOUSE_BAD, true);
			break;
		case MENU_ARMS: {
			sprintf(MenuTitleText, "%s armoury", Side_Name(Side));
			static int const price[GUN_COUNT] = {0, 500, 1000, 1800, 2500, 1500};
			for (int g = GUN_SMG; g < GUN_COUNT; g++) {
				char text[64];
				bool have = (Owned & (1 << g)) != 0;
				sprintf(text, have ? "%s (yours)" : "%s", Guns[g].Name);
				Add_Row(text, have ? 0 : price[g], ACT_GUN, g, !have);
			}
			Add_Row("Four grenades", 250, ACT_GRENADES, 4, Grenades < 12);
			Add_Row(ArmourPoints > 0 ? "Body armour (new set)" : "Body armour", 1200, ACT_ARMOUR, 300, ArmourPoints < 300);
			Add_Row("Field medkit: full health", 150, ACT_HEAL, 0, Hero_Alive() && Hero->Strength < Hero->Class_Of().MaxStrength);
			break;
		}
		case MENU_CARS: {
			sprintf(MenuTitleText, "%s vehicles", Side_Name(Side));
			strcpy(MenuNoteText, "Delivered outside. Walk up and press E to get in.");
			static UnitType const g_unit[] = {UNIT_JEEP, UNIT_APC, UNIT_MTANK, UNIT_MSAM, UNIT_HTANK};
			static int const g_cost[] = {600, 1000, 1800, 2200, 3200};
			static UnitType const n_unit[] = {UNIT_BUGGY, UNIT_BIKE, UNIT_LTANK, UNIT_FTANK, UNIT_ARTY, UNIT_STANK};
			static int const n_cost[] = {500, 700, 1400, 1600, 1800, 2000};
			int n = gdi ? 5 : 6;
			for (int i = 0; i < n; i++) {
				UnitType u = gdi ? g_unit[i] : n_unit[i];
				Add_Row(Text_String(UnitTypeClass::As_Reference(u).Full_Name()), gdi ? g_cost[i] : n_cost[i], ACT_UNIT, u, true);
			}
			break;
		}
		case MENU_AIR:
			sprintf(MenuTitleText, "%s helipad", Side_Name(Side));
			strcpy(MenuNoteText, "W A S D to fly, the mouse to aim. E lands it.");
			Add_Row(Text_String(AircraftTypeClass::As_Reference(gdi ? AIRCRAFT_ORCA : AIRCRAFT_HELICOPTER).Full_Name()), 2800, ACT_AIRCRAFT, gdi ? AIRCRAFT_ORCA : AIRCRAFT_HELICOPTER, true);
			Add_Row(Text_String(AircraftTypeClass::As_Reference(AIRCRAFT_TRANSPORT).Full_Name()), 1500, ACT_AIRCRAFT, AIRCRAFT_TRANSPORT, true);
			break;
		case MENU_COMMS:
			sprintf(MenuTitleText, "%s communications centre", Side_Name(Side));
			sprintf(MenuNoteText, "Contracts: paid when done, up to three at once. %d of %d officers dead.", OfficersDead, OfficerCount);
			Offer_Rows();
			MenuBreakRow = RowCount + 1;
			strcpy(MenuBreakLabel, "Air support: T readies it, then click where");
			Add_Row(SupportName[SUP_ARTILLERY], 1200, ACT_SUPPORT, SUP_ARTILLERY, true);
			Add_Row(SupportName[SUP_NAPALM], 2000, ACT_SUPPORT, SUP_NAPALM, true);
			Add_Row(SupportName[SUP_CARPET], 3000, ACT_SUPPORT, SUP_CARPET, true);
			if (gdi) Add_Row(SupportName[SUP_ION], 6000, ACT_SUPPORT, SUP_ION, true);
			else Add_Row(SupportName[SUP_NUKE], 7000, ACT_SUPPORT, SUP_NUKE, true);
			Add_Row(SupportName[SUP_SUPPLY], 800, ACT_SUPPORT, SUP_SUPPLY, true);
			break;
		case MENU_HOSPITAL:
			strcpy(MenuTitleText, "Hospital");
			Add_Row("Patch me up", 0, ACT_HEAL, 0, Hero_Alive() && Hero->Strength < Hero->Class_Of().MaxStrength);
			break;
		case MENU_TIP: {
			strcpy(MenuTitleText, "Informant");
			strcpy(MenuNoteText, "\"I hear things. For a price.\"");
			bool hidden = false;
			for (int i = 0; i < OfficerCount; i++) if (!Officers[i].Known && !Officers[i].Dead) hidden = true;
			Add_Row("Where is an officer hiding?", 300, ACT_TIP, 0, hidden);
			char text[64];
			sprintf(text, "Smooth things over with %s", Side_Name(Side));
			Add_Row(text, 2000, ACT_BRIBE, 25, Outcast || Standing < 80);
			MenuBreakRow = RowCount + 1;
			strcpy(MenuBreakLabel, "Contracts");
			Offer_Rows();
			break;
		}
		case MENU_END: {
			sprintf(MenuTitleText, "Victory for %s", Side_Name(Side));
			strcpy(MenuNoteText, "Every officer on the hit list is dead. Stay and play on, or end the match.");
			HouseClass * p = Player();
			long secs = (Clock - StartFrame) / Second;
			char text[72];
			sprintf(text, "Kills: %d   officers: %d   contracts: %d", Kills, OfficersDead, ContractsDone);
			Add_Row(text, 0, ACT_NONE, 0, false);
			sprintf(text, "Earned: $%d   cash now: $%d   stock market: %s$%d", Earned, p != NULL ? (int)p->Available_Money() : 0, MarketProfit < 0 ? "-" : "", abs(MarketProfit));
			Add_Row(text, 0, ACT_NONE, 0, false);
			sprintf(text, "Time: %ld:%02ld   standing: %d (%s)", secs / 60, secs % 60, Standing, Standing_Word());
			Add_Row(text, 0, ACT_NONE, 0, false);
			sprintf(text, "Civilians killed: %d   most wanted: %d", CiviliansKilled, WantedPaid);
			Add_Row(text, 0, ACT_NONE, 0, false);
			Add_Row("Keep playing", 0, ACT_CLOSE, 0, true);
			Add_Row("End the match", 0, ACT_END, 0, true);
			break;
		}
		case MENU_HITLIST: {
			sprintf(MenuTitleText, "Hit list: %s officers", Side_Name(Foe));
			sprintf(MenuNoteText, "%d of %d dead. Pick one to mark him on the radar. Informants know where the others hide.", OfficersDead, OfficerCount);
			COORDINATE from = Hero_Alive() ? Body()->Center_Coord() : 0;
			for (int i = 0; i < OfficerCount; i++) {
				Officer const & o = Officers[i];
				TechnoClass * t = Alive(o.Who);
				char text[96];
				if (o.Dead || t == NULL) sprintf(text, "%s: DEAD", o.Name);
				else if (!o.Known) sprintf(text, "%s: whereabouts unknown", o.Name);
				else if (from) sprintf(text, "%s: near %s, %d cells %s", o.Name, Areas[o.Area].Name, Distance(from, t->Center_Coord()) / 256, Compass(from, t->Center_Coord()));
				else sprintf(text, "%s: near %s", o.Name, Areas[o.Area].Name);
				Add_Row(text, 0, ACT_MARK, i, !o.Dead && t != NULL && o.Known);
			}
			break;
		}
	}
}

static void Open_Menu(int kind, TARGET at)
{
	MenuOpen = kind;
	MenuAt = at;
	SeenClicks = Input.MenuClicks;
	PrevDigits = Input.Digits;
	Build_Menu();
	Sound_Effect(VOC_BUTTON);
}

static void Close_Menu(void) { MenuOpen = MENU_NONE; MenuAt = TARGET_NONE; RowCount = 0; }

static void Buy(int index, HouseClass * player)
{
	if (index < 0 || index >= RowCount) return;
	Row r = Rows[index];
	if (!r.Ok) { Sound_Effect(VOC_SCOLD); return; }
	if (r.Cost > 0 && player->Available_Money() < r.Cost) { Speak(VOX_NO_CASH, player); Tell("Not enough cash.", 2); return; }
	if (r.Cost > 0) player->Spend_Money(r.Cost);
	Bought++;
	char text[128] = "";
	TechnoClass * shop = Alive(MenuAt);
	CELL spot = shop != NULL ? Coord_Cell(shop->Center_Coord()) : Coord_Cell(Hero_Alive() ? Hero->Center_Coord() : 0);
	switch (r.Act) {
		case ACT_SIDE: Close_Menu(); Choose_Side((HousesType)r.Arg); return;
		case ACT_INTRO:
			Close_Menu();
			IntroDone = true;
			Open_Menu(MENU_VIEW, TARGET_NONE);
			Tell("How do you want to see the map? 1 fog of war, 2 always visible.", 10);
			return;
		case ACT_VIEW:
			Close_Menu();
			Choose_View(player, r.Arg != 0);
			Open_Menu(MENU_SIDE, TARGET_NONE);
			Tell("Pick a side to fight for. 1 GDI, 2 Nod.", 10);
			return;
		case ACT_GUN: Owned |= 1 << r.Arg; CurGun = r.Arg; sprintf(text, "%s bought. Keys 1 to 4 or Q to switch.", Guns[r.Arg].Name); break;
		case ACT_GRENADES: Grenades = min(12, Grenades + r.Arg); sprintf(text, "%d grenades.", Grenades); break;
		case ACT_ARMOUR: ArmourPoints = r.Arg; strcpy(text, "Body armour on."); break;
		case ACT_HEAL: if (Hero_Alive()) Hero->Strength = Hero->Class_Of().MaxStrength; strcpy(text, "Good as new."); break;
		case ACT_UNIT: {
			TechnoClass * t = Put(player->Class->House, UnitTypeClass::As_Reference((UnitType)r.Arg).IniName, XY_Cell(Cell_X(spot), Cell_Y(spot) + 2), MISSION_GUARD);
			if (t == NULL) { player->Refund_Money(r.Cost); strcpy(text, "No room to deliver it."); break; }
			sprintf(text, "Your %s is outside.", Name_Of(t));
			break;
		}
		case ACT_AIRCRAFT: {
			TechnoClass * t = Put(player->Class->House, AircraftTypeClass::As_Reference((AircraftType)r.Arg).IniName, XY_Cell(Cell_X(spot) + 2, Cell_Y(spot) + 1), MISSION_GUARD);
			if (t == NULL) { player->Refund_Money(r.Cost); strcpy(text, "No room to land it."); break; }
			sprintf(text, "Your %s is on the pad.", Name_Of(t));
			break;
		}
		case ACT_SUPPORT: Stock[r.Arg]++; sprintf(text, "%s ready. T to arm it, then left click.", SupportName[r.Arg]); break;
		case ACT_CONTRACT: if (Accept(Offers[r.Arg])) Roll_Offer(Offers[r.Arg]); break;
		case ACT_MARK: {
			TechnoClass * t = Alive(Officers[r.Arg].Who);
			if (t != NULL) { Ping(t->Center_Coord()); sprintf(text, "%s marked on the radar.", Officers[r.Arg].Name); }
			break;
		}
		case ACT_BRIBE:
			Change_Standing(r.Arg);
			sprintf(text, "Money changes hands. %s standing %d (%s).", Side_Name(Side), Standing, Standing_Word());
			break;
		case ACT_CLOSE: Close_Menu(); return;
		case ACT_END: Close_Menu(); End_Match(); return;
		case ACT_TIP:
			for (int i = 0; i < OfficerCount; i++) {
				Officer & o = Officers[i];
				if (o.Known || o.Dead) continue;
				o.Known = true;
				TechnoClass * t = Alive(o.Who);
				sprintf(text, "Word is %s is at %s.", o.Name, Areas[o.Area].Name);
				Ping(t != NULL ? t->Center_Coord() : Cell_Coord(Areas[o.Area].Cell));
				break;
			}
			break;
	}
	if (text[0]) Tell(text, 4);
	Sound_Effect(VOC_BUTTON);
	Build_Menu();
}

static bool Must_Choose(void) { return MenuOpen == MENU_SIDE || MenuOpen == MENU_VIEW || MenuOpen == MENU_INTRO; }		// no walking away from these

static void Menu_Input(HouseClass * player)
{
	if (MenuOpen == MENU_NONE) return;
	int digits = Input.Digits & ~PrevDigits;
	PrevDigits = Input.Digits;
	for (int n = 1; n <= OPS_MENU_ROWS; n++) if (digits & (1 << n)) { Buy(n - 1, player); return; }
	if (Input.MenuClicks != SeenClicks) {
		SeenClicks = Input.MenuClicks;
		Buy(Input.MenuClick - 1, player);
		return;
	}
	if (Must_Choose()) return;
	if (Pressed & OPS_KEY_BACK) { Close_Menu(); return; }
	if (MenuOpen == MENU_HITLIST) { Build_Menu(); return; }	// goes wherever he goes; distances kept up to date
	if (MenuOpen == MENU_END) return;	// goes wherever he goes; distances kept up to date
	TechnoClass * at = Alive(MenuAt);
	if (at == NULL || !Hero_Alive() || Distance(Hero->Center_Coord(), at->Center_Coord()) > 0x0500) Close_Menu();
}

// E: close the menu, get out, get in, hijack, open a shop, talk to an informant.
static void Use(HouseClass * player)
{
	if (MenuOpen != MENU_NONE) { if (!Must_Choose()) Close_Menu(); return; }
	if (RideTarget != TARGET_NONE) { Get_Out(false); return; }
	if (!Hero_Alive() || HijackOf != TARGET_NONE) return;
	TechnoClass * ride = Near_Ride();
	if (ride != NULL) {
		if (Friendly(ride, player)) Get_In(ride, player);
		else if (ride->What_Am_I() == RTTI_UNIT) Start_Hijack(ride);
		else Tell("You can't hijack that from the ground.", 2);
		return;
	}
	BuildingClass * post = Near_Post(player);
	if (post != NULL) { Get_In(post, player); return; }
	BuildingClass * shop = Near_Shop();
	if (shop != NULL && Outcast && Shop_Of(shop) != MENU_HOSPITAL) {
		char text[96];
		sprintf(text, "%s won't serve you. Bribe an informant to make peace.", Side_Name(Side));
		Tell(text, 3);
		return;
	}
	if (shop != NULL) { Open_Menu(Shop_Of(shop), shop->As_Target()); return; }
	InfantryClass * informant = Near_Informant();
	if (informant != NULL) { Open_Menu(MENU_TIP, informant->As_Target()); return; }
}

static void Prompt(char * out, int size, HouseClass * player)
{
	out[0] = 0;
	if (MenuOpen != MENU_NONE) {
		_snprintf(out, size, MenuOpen == MENU_INTRO ? "1, Enter or click: continue" : (MenuOpen == MENU_SIDE || MenuOpen == MENU_VIEW) ? "Pick 1 or 2" : (MenuOpen == MENU_HITLIST ? "Number or click: mark on radar   H, E or Esc: close" : (MenuOpen == MENU_END ? "5 or click: keep playing   6: end the match" : "Number or click to buy   E or Esc: close")));
		return;
	}
	TechnoClass * v = Riding();
	if (v != NULL) {
		_snprintf(out, size, Is_Flyer(v) ? "E: land and get out" : "E: get out");
		if (RepairPct >= 0) { int len = (int)strlen(out); _snprintf(out + len, size - len, "   Repairing: %d%%", RepairPct); }
		Flare_Prompt(out, size, v);
		Harvest_Prompt(out, size, v, player);
		return;
	}
	if (!Hero_Alive()) return;
	if (HijackOf != TARGET_NONE) { Hijack_Prompt(out, size); return; }
	TechnoClass * ride = Near_Ride();
	if (ride != NULL) {
		if (Friendly(ride, player)) _snprintf(out, size, "E: get in the %s", Name_Of(ride));
		else if (ride->What_Am_I() == RTTI_UNIT) _snprintf(out, size, "E: hijack the %s", Name_Of(ride));
		return;
	}
	BuildingClass * post = Near_Post(player);
	if (post != NULL) { _snprintf(out, size, "E: man the %s", Name_Of(post)); return; }
	BuildingClass * shop = Near_Shop();
	if (shop != NULL) {
		if (Outcast && Shop_Of(shop) != MENU_HOSPITAL) _snprintf(out, size, "%s won't serve you", Side_Name(Side));
		else _snprintf(out, size, "E: %s", ShopName[Shop_Of(shop)]);
		return;
	}
	if (Near_Informant() != NULL) { _snprintf(out, size, "E: talk to the informant"); return; }
}

// What the overlay shows of the war: the prompt, the menu, the jobs, the ride and the air support.
static void Hud_World(OpsView & v, HouseClass * player)
{
	v.OwnedWeapons = Owned;
	Prompt(v.Prompt, sizeof(v.Prompt), player);
	v.Prompt[sizeof(v.Prompt) - 1] = 0;
	if (Slowed()) v.Buffs |= OPS_BUFF_SLOWMO;
	if (ArmourPoints > 0) v.Buffs |= OPS_BUFF_ARMOUR;
	v.SupportCount = Support_Total();
	if (Armed >= 0) { strncpy(v.Support, SupportName[Armed], sizeof(v.Support) - 1); v.SupportArmed = 1; }
	else for (int k = 0; k < SUP_KINDS; k++) if (Stock[k] > 0) { strncpy(v.Support, SupportName[k], sizeof(v.Support) - 1); break; }
	TechnoClass * ride = Riding();
	if (ride != NULL) {
		strncpy(v.Vehicle, Name_Of(ride), sizeof(v.Vehicle) - 1);
		v.VehicleHealth = ride->Strength;
		v.VehicleMaxHealth = ride->Techno_Type_Class()->MaxStrength;
		WeaponType w = ride->Techno_Type_Class()->Primary;
		strcpy(v.Weapon, w != WEAPON_NONE ? "Main gun" : "Unarmed");
		long wait = NextRideShot[0] - Frame;
		int rof = w != WEAPON_NONE ? max(4, (int)Weapons[w].ROF) : 1;
		v.Reload = wait > 0 ? (int)min(100L, wait * 100 / rof) : 0;
		if (Has_Barrage(ride)) {
			long left = max(0L, BarrageReady - Clock), all = BARRAGE_RELOAD * Second;
			strcpy(v.Alt, "Rocket barrage");
			v.AltWait = (int)((left + Second - 1) / Second);
			v.AltReload = (int)min(100L, left * 100 / all);
		}
	}
	if (MenuOpen != MENU_NONE) {
		v.MenuCount = RowCount;
		v.MenuBreak = MenuBreakRow;
		strncpy(v.MenuBreakText, MenuBreakLabel, sizeof(v.MenuBreakText) - 1);
		strncpy(v.MenuTitle, MenuTitleText, sizeof(v.MenuTitle) - 1);
		strncpy(v.MenuNote, MenuNoteText, sizeof(v.MenuNote) - 1);
		for (int i = 0; i < RowCount; i++) {
			strncpy(v.Menu[i], Rows[i].Text, sizeof(v.Menu[i]) - 1);
			if (Rows[i].Ok) v.MenuEnabled |= 1 << i;
		}
	}
	if (Side == HOUSE_NONE) return;
	if (v.LineCount < 6) sprintf(v.Lines[v.LineCount++], "%s standing	%d, %s", Side_Name(Side), Standing, Standing_Word());
	COORDINATE from = Hero_Alive() ? Body()->Center_Coord() : 0;
	TechnoClass * wanted = Wanted.Who != TARGET_NONE ? Alive(Wanted.Who) : NULL;
	if (from) {									// the compass: the way he faces, and where things are
		TechnoClass * body = Body();
		v.Heading = Is_Flyer(body) ? (int)((AircraftClass *)body)->SecondaryFacing.Current() : (int)body->PrimaryFacing.Current();
		COORDINATE look;
		if (Aim_Point(look) && Distance(from, look) > 0x0020) v.Heading = True_Dir(from, look);	// the way the cursor points
		auto mark = [&](COORDINATE at, int kind, char const * label) {
			if (at == 0 || v.MarkerCount >= OPS_MARKERS) return;
			OpsMarker & m = v.Markers[v.MarkerCount++];
			m.Dir = True_Dir(from, at);
			m.Cells = Distance(from, at) / 256;
			m.Kind = kind;
			strncpy(m.Label, label, sizeof(m.Label) - 1);
		};
		if (wanted != NULL) mark(wanted->Center_Coord(), OPS_MARK_WANTED, "Wanted");
		for (int k = 0; k < MAX_JOBS; k++) {
			Contract const & j = Jobs[k];
			if (j.Kind == JOB_NONE) continue;
			char label[20];
			sprintf(label, j.Kind == JOB_KILL ? "Kill %d" : (j.Kind == JOB_DESTROY ? "Destroy %d" : "Clear %d"), k + 1);
			mark(Job_Where(j), OPS_MARK_CONTRACT, label);
		}
		int s = Side == HOUSE_BAD ? 1 : 0;
		if (SideStart[s]) mark(Cell_Coord(SideStart[s]), OPS_MARK_HOME, "Base");
	}
	if (wanted != NULL) {
		long secs = max(0L, (Wanted.Until - Clock) / Second);
		char * o = v.Objectives[v.ObjectiveCount++];
		if (from) _snprintf(o, 95, "MOST WANTED %s  $%d  %ld:%02ld left  (%d cells %s)", Wanted.Name, Wanted.Reward, secs / 60, secs % 60, Distance(from, wanted->Center_Coord()) / 256, Compass(from, wanted->Center_Coord()));
		else _snprintf(o, 95, "MOST WANTED %s  $%d  %ld:%02ld left", Wanted.Name, Wanted.Reward, secs / 60, secs % 60);
	}
	for (int k = 0; k < MAX_JOBS && v.ObjectiveCount < 4; k++) {
		Contract const & j = Jobs[k];
		if (j.Kind == JOB_NONE) continue;
		COORDINATE w = Job_Where(j);
		char * o = v.Objectives[v.ObjectiveCount++];
		if (from && w) _snprintf(o, 95, "%s  $%d  (%d cells %s)", j.Text, j.Reward, Distance(from, w) / 256, Compass(from, w));
		else _snprintf(o, 95, "%s  $%d", j.Text, j.Reward);
	}
	if (v.ObjectiveCount < 4) {
		char * o = v.Objectives[v.ObjectiveCount++];
		if (Won) _snprintf(o, 95, "All %s officers dead. You won.", Side_Name(Foe));
		else if (v.ObjectiveCount == 1) _snprintf(o, 95, "%d of %d %s officers dead. Contracts at your communications centre.", OfficersDead, OfficerCount, Side_Name(Foe));
		else _snprintf(o, 95, "%d of %d %s officers dead", OfficersDead, OfficerCount, Side_Name(Foe));
	}
}

// ---------------------------------------------------------------- the war, each frame
static void World_AI(HouseClass * player)
{
	Menu_Input(player);
	if ((Pressed & OPS_KEY_HITLIST) && Side != HOUSE_NONE) {		// H: the hit list, open or shut
		if (MenuOpen == MENU_HITLIST) Close_Menu();
		else if (!Must_Choose()) Open_Menu(MENU_HITLIST, TARGET_NONE);
	}
	Blasts_AI();
	Strikes_AI(player);
	if (Frame % Second == 0) Keep_Flags();
	if (Side == HOUSE_NONE) {
		if (MenuOpen == MENU_NONE) Open_Menu(!IntroDone && !ViewChosen ? MENU_INTRO : ViewChosen ? MENU_SIDE : MENU_VIEW, TARGET_NONE);
#ifndef OPS_TEST
		if (!Hud_Running() && Frame > 5 * Second) { Close_Menu(); Choose_Side(HOUSE_GOOD); }	// no overlay to choose with
#endif
		return;
	}
	Patrols();
	War_AI();
	Officers_And_Jobs(player);
	Alerts_AI();
	Standing_AI(player);
	Wanted_AI(player);
	Supply_AI(player);
	if (Won && !EndShown) {						// the end screen, once
		EndShown = true;
		Close_Menu();
		Open_Menu(MENU_END, TARGET_NONE);
	}
}

static void Start_Campaign(HouseClass * player)
{
	Place_World();
	Open_Menu(MENU_INTRO, TARGET_NONE);
	COORDINATE mid = Cell_Coord(XY_Cell(Map.MapCellX + Map.MapCellWidth / 2, Map.MapCellY + Map.MapCellHeight / 2));
	Ops_Center_Camera(player, mid);
	Tell("Mercenary: read the mission objective, then press 1 or Enter.", 10);
}

static void Reset_World(void)
{
	AreaCount = PlacementCount = 0;
	Campaign = false;
	ViewChosen = false;
	IntroDone = false;
	Side = Foe = HOUSE_NONE;
	InformantCount = 0;
	OfficerCount = OfficersDead = 0;
	Won = false;
	for (int s = 0; s < 2; s++) for (int i = 0; i < MAX_PATROL; i++) Patrol[s][i] = TARGET_NONE;
	NextPatrol = NextPing = 0;
	War_Reset();
	memset(Offers, 0, sizeof(Offers));
	memset(Jobs, 0, sizeof(Jobs));
	memset(Stock, 0, sizeof(Stock));
	Armed = -1;
	Called = SlowCount = 0;
	BlastCount = 0;
	memset(Strikes, 0, sizeof(Strikes));
	SlowCalls = 0;
	RideTarget = TARGET_NONE;
	HijackOf = TARGET_NONE;
	Market_Reset();
	NextRideShot[0] = NextRideShot[1] = 0;
	NextRunOver = 0;
	Landing = false;
	Close_Menu();
	SeenClicks = PrevDigits = PrevKeys = Pressed = 0;
	Owned = (1 << GUN_COUNT) - 1;
	ArmourPoints = 0;
	Bought = 0;
	FireLatch = false;
	EndShown = false;
	memset(&Drop, 0, sizeof(Drop));
	SuppliesTaken = 0;
	HijackFails = 0;
	IntelFound = 0;
	React_Reset();
}
