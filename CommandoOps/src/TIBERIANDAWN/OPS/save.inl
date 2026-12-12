/*
** save.inl -- the mod's state goes into saved games, after the game's own. Included at the end of ops.cpp, inside
** namespace Ops. Objects are kept as TARGETs, which stay the same across a save and load; the Commando's pointer is
** found again from his TARGET.
*/
enum { SAVE_MAGIC = 0x3153504F, SAVE_VERSION = 4 };		// "OPS1"

struct SaveItem { void * At; int Size; };
#define SAVE_ITEM(x) { (void *)&(x), (int)sizeof(x) }

static SaveItem const SaveItems[] = {
	SAVE_ITEM(Tune), SAVE_ITEM(Enabled), SAVE_ITEM(Started), SAVE_ITEM(Campaign),
	SAVE_ITEM(CurGun), SAVE_ITEM(Owned), SAVE_ITEM(ArmourPoints), SAVE_ITEM(HeroTarget), SAVE_ITEM(RideTarget),
	SAVE_ITEM(Earned), SAVE_ITEM(ContractsDone), SAVE_ITEM(StartFrame), SAVE_ITEM(RespawnAt), SAVE_ITEM(StartCell),
	SAVE_ITEM(RollState), SAVE_ITEM(CameraMode), SAVE_ITEM(SightMode), SAVE_ITEM(Kills), SAVE_ITEM(Shots),
	SAVE_ITEM(Hits), SAVE_ITEM(Misses), SAVE_ITEM(Grenades), SAVE_ITEM(Thrown), SAVE_ITEM(PaidKills),
	SAVE_ITEM(PaidBuildings), SAVE_ITEM(EnemyStart), SAVE_ITEM(EnemyList), SAVE_ITEM(BuildingList),
	// world.inl
	SAVE_ITEM(Areas), SAVE_ITEM(AreaCount), SAVE_ITEM(Placements), SAVE_ITEM(PlacementCount), SAVE_ITEM(Informants),
	SAVE_ITEM(InformantCount), SAVE_ITEM(Side), SAVE_ITEM(Foe), SAVE_ITEM(SideStart), SAVE_ITEM(Officers),
	SAVE_ITEM(OfficerCount), SAVE_ITEM(OfficersDead), SAVE_ITEM(Won), SAVE_ITEM(Patrol), SAVE_ITEM(NextPatrol),
	SAVE_ITEM(Offers), SAVE_ITEM(Jobs), SAVE_ITEM(NextPing), SAVE_ITEM(IntelFound),
	// react.inl
	SAVE_ITEM(Alerts), SAVE_ITEM(NextGunNoise), SAVE_ITEM(NextReinforce), SAVE_ITEM(Standing), SAVE_ITEM(Outcast),
	SAVE_ITEM(SeenSide), SAVE_ITEM(SeenSideBuildings), SAVE_ITEM(SeenCivilians), SAVE_ITEM(SeenFoe),
	SAVE_ITEM(CiviliansKilled), SAVE_ITEM(Wanted), SAVE_ITEM(NextWanted), SAVE_ITEM(WantedPaid),
	// war.inl
	SAVE_ITEM(Holds), SAVE_ITEM(Retakes), SAVE_ITEM(NextRefill), SAVE_ITEM(NextHoldCheck), SAVE_ITEM(NextRetake),
	// vehicle.inl, support.inl, menu.inl
	SAVE_ITEM(RideLast), SAVE_ITEM(Landing), SAVE_ITEM(Stock), SAVE_ITEM(Blasts), SAVE_ITEM(BlastCount),
	SAVE_ITEM(Strikes), SAVE_ITEM(Drop), SAVE_ITEM(EndShown), SAVE_ITEM(Prone), SAVE_ITEM(Clock), SAVE_ITEM(FlareUntil), SAVE_ITEM(FlareReady), SAVE_ITEM(ViewChosen),
	// market.inl, SAVE_MARKET of them: a save from before the market ends above and starts one afresh
	SAVE_ITEM(Shares), SAVE_ITEM(MarketLive), SAVE_ITEM(MarketState), SAVE_ITEM(MarketNext), SAVE_ITEM(MarketDay), SAVE_ITEM(ShockAt),
	SAVE_ITEM(MarketTicks), SAVE_ITEM(Shock), SAVE_ITEM(MarketProfit), SAVE_ITEM(MarketNews), SAVE_ITEM(PriceHistory), SAVE_ITEM(HistoryCount),
};
enum { SAVE_MARKET = 12, SAVE_COUNT = sizeof(SaveItems) / sizeof(SaveItems[0]) };

bool Save(FileClass & file)
{
	long head[3] = {SAVE_MAGIC, SAVE_VERSION, (long)(sizeof(SaveItems) / sizeof(SaveItems[0]))};
	if (file.Write(head, sizeof(head)) != sizeof(head)) return false;
	for (int i = 0; i < (int)(sizeof(SaveItems) / sizeof(SaveItems[0])); i++) {
		SaveItem const & s = SaveItems[i];
		if (file.Write(&s.Size, sizeof(s.Size)) != sizeof(s.Size)) return false;
		if (file.Write(s.At, s.Size) != s.Size) return false;
	}
	return true;
}

// After a load: what the save can't hold.
static void Loaded(void)
{
	Hero = NULL;
	TechnoClass * t = HeroTarget != TARGET_NONE && Is_Target_Infantry(HeroTarget) ? As_Techno(HeroTarget) : NULL;
	if (t != NULL && t->IsActive) Hero = (InfantryClass *)t;
	for (int i = 0; i < MAX_STRIKES; i++) Strikes[i].Bomb = NULL;	// the nuke's slow motion is skipped after a load
	HijackOf = TARGET_NONE;
	MenuOpen = MENU_NONE; MenuAt = TARGET_NONE; RowCount = 0;
	FireLatch = false;
	Armed = -1;
	SlowCalls = 0;
	PrevKeys = Pressed = 0;
	ToggleSynced = false;
	NextShot = NextGrenade = 0;
	NextRideShot[0] = NextRideShot[1] = 0;
	Barrage_Reset();
	LastHp = Hero != NULL ? Hero->Strength : 0;
	CameraAt = LastCamera = LastBody = 0;
	ClockTick = 0;
	Commando_Health();
}

bool Load(FileClass & file)
{
	long head[3] = {0, 0, 0};
	Enabled = false;
	if (file.Read(head, sizeof(head)) != sizeof(head) || head[0] != SAVE_MAGIC) return true;	// a save without the mod's state
	if (head[1] != SAVE_VERSION || (head[2] != SAVE_COUNT && head[2] != SAVE_COUNT - SAVE_MARKET)) return true;
	Market_Reset();
	for (int i = 0; i < head[2]; i++) {
		SaveItem const & s = SaveItems[i];
		int size = 0;
		if (file.Read(&size, sizeof(size)) != sizeof(size) || size != s.Size) { Enabled = false; return true; }
		if (file.Read(s.At, s.Size) != s.Size) { Enabled = false; return true; }
	}
	Loaded();
	return true;
}
