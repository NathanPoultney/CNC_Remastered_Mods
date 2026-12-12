/*
** market.inl -- the stock market: five invented companies whose prices follow the war, as in Tiberium Bloom. Optional, a
** side bet for spare cash, and open wherever the Commando is. Included by ops.cpp, inside namespace Ops.
** It has its own random numbers, so trading never changes the rest of the match, and runs on the real-time clock.
*/
enum { STOCKS = OPS_STOCKS, MARKET_LOT = 10, MARKET_CAP = 100, MARKET_FEE = 2, MARKET_TICK = 3, SHOCK_SECONDS = 20, MARKET_DAY = 240 };	// times in seconds
enum { GRAPH_EVERY = 2 };		// a point every second market tick: six minutes of prices
struct Share { int Price, Held, Open; long Paid; };		// Open: the price when the market day began; Paid: cost of the shares held
static Share Shares[STOCKS];
static bool MarketLive;						// prices are set: from the side choice on
static bool MarketOpen, GraphOpen;			// what the overlay shows
static int GraphMask = (1 << STOCKS) - 1;
static unsigned long MarketState = 1;
static long MarketNext, MarketDay, ShockAt;	// on the clock: the next tick, the day's end, the crash or boom
static int MarketTicks, Shock;				// Shock: company + 1 to boom, minus that to crash, 0 for none
static int MarketProfit;
static char MarketNews[96];
static int PriceHistory[STOCKS][OPS_GRAPH_POINTS], HistoryCount;
static int SeenMarket;						// panel clicks already answered
static char const * const ShareName[STOCKS] = {"Verdant Extraction", "Cinder Corp", "BioShield Labs", "Meridian Construction", "Blossom Futures"};
static char const * const ShareShort[STOCKS] = {"Verdant", "Cinder", "BioShield", "Meridian", "Blossom Fut."};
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

static void Market_Reset(void)
{
	MarketLive = MarketOpen = GraphOpen = false;
	GraphMask = (1 << STOCKS) - 1;
	HistoryCount = 0;
}

static void Record_Prices(void)
{
	if (HistoryCount == OPS_GRAPH_POINTS) {
		for (int i = 0; i < STOCKS; i++) memmove(PriceHistory[i], PriceHistory[i] + 1, (OPS_GRAPH_POINTS - 1) * sizeof(int));
		HistoryCount--;
	}
	for (int i = 0; i < STOCKS; i++) PriceHistory[i][HistoryCount] = Shares[i].Price;
	HistoryCount++;
}

static int Market_Roll(int lo, int hi)
{
	MarketState ^= MarketState << 13; MarketState ^= MarketState >> 17; MarketState ^= MarketState << 5;
	return hi <= lo ? lo : lo + (int)(MarketState % (unsigned long)(hi - lo + 1));
}

// What each company is worth right now; prices drift toward it. Officers dead is how far the war has come.
static int Fair_Price(int i)
{
	int stage = OfficersDead;
	switch (i) {
		case 0: {								// more Tiberium, more to mine
			int fields = 0;
			for (CELL c = 0; c < MAP_CELL_TOTAL; c++) fields += Map.In_Radar(c) && Map[c].Land_Type() == LAND_TIBERIUM;
			long cells = (long)Map.MapCellWidth * Map.MapCellHeight;
			return 300 + (cells ? (int)(fields * 2000L / cells) : 0) + 25 * stage;
		}
		case 1: return 250 + 4 * min(Kills, 150) + 40 * stage;			// flamethrowers sell while the fighting is heavy
		case 2: {								// the wounded need medicine
			int hurt = 0;
			for (int k = 0; k < Infantry.Count(); k++) {
				InfantryClass * f = Infantry.Ptr(k);
				hurt += !f->IsInLimbo && f->Strength > 0 && f->Strength < f->Class_Of().MaxStrength;
			}
			return 350 + 25 * min(hurt, 40) + 15 * stage;
		}
		case 3: return 400 + 40 * min(PaidBuildings, 25) + 25 * stage;	// what is flattened has to be rebuilt
		default: return 200 + 100 * stage;		// rides on the war, with wild swings
	}
}

static void Market_Start(void)
{
	MarketLive = true;
	MarketState = RollState ^ 0xA5A5A5A5UL;
	if (MarketState == 0) MarketState = 1;
	for (int i = 0; i < STOCKS; i++) {
		Share & s = Shares[i];
		s.Price = s.Open = Fair_Price(i);
		s.Held = 0;
		s.Paid = 0;
	}
	Shock = MarketTicks = MarketProfit = 0;
	MarketNext = Clock + MARKET_TICK * Second;
	MarketDay = Clock + MARKET_DAY * Second;
	strcpy(MarketNews, "Prices follow the war. Rumours come before crashes and booms.");
	HistoryCount = 0;
	Record_Prices();
}

// A market day ends: the steady companies pay a dividend on every share, and changes are shown against today's prices.
static void End_Day(HouseClass * h)
{
	MarketDay = Clock + MARKET_DAY * Second;
	for (int i = 0; i < STOCKS; i++) Shares[i].Open = Shares[i].Price;
	int paid = Shares[0].Held * 15 + Shares[3].Held * 10;
	if (paid <= 0) return;
	h->Refund_Money(paid);
	MarketProfit += paid;
	if (Shock == 0) sprintf(MarketNews, "Verdant and Meridian pay dividends: $%d.", paid);		// never over a rumour
	char text[80];
	sprintf(text, "Stock market: $%d in dividends.", paid);
	Tell(text, 4);
}

static void Tick_Market(HouseClass * h)
{
	if (Clock < MarketNext) return;
	MarketNext = Clock + MARKET_TICK * Second;
	for (int i = 0; i < STOCKS; i++) {
		Share & s = Shares[i];
		int vol = i == 4 ? 12 : i == 1 ? 6 : 4;			// how far a tick can move by chance, in percent
		long p = s.Price + (Fair_Price(i) - s.Price) / 8 + (long)s.Price * Market_Roll(-vol, vol) / 100;
		s.Price = (int)max(25L, min(25000L, p));
	}
	// Now and then a rumour, and a little later the crash or boom it hinted at.
	if (Shock != 0) {
		if (Clock >= ShockAt) {
			int i = abs(Shock) - 1;
			bool boom = Shock > 0;
			Shares[i].Price = max(25, Shares[i].Price * (boom ? 160 : 55) / 100);
			sprintf(MarketNews, boom ? "%s soars 60%%." : "%s crashes 45%%.", ShareName[i]);
			Shock = 0;
		}
	} else if (Market_Roll(0, 29) == 0) {
		int i = Market_Roll(0, STOCKS - 1);
		bool boom = Market_Roll(0, 1) == 0;
		Shock = boom ? i + 1 : -(i + 1);
		ShockAt = Clock + SHOCK_SECONDS * Second;
		strcpy(MarketNews, boom ? BoomRumour[i] : CrashRumour[i]);
	}
	if (++MarketTicks % GRAPH_EVERY == 0) Record_Prices();
	if (Clock >= MarketDay) End_Day(h);
}

static bool Trade(HouseClass * h, int i, bool buy)
{
	Share & s = Shares[i];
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
	MarketProfit += value - fee - basis;
	return true;
}

static void Market_Click(HouseClass * h, int code)
{
	bool done = true;
	if (code == OPS_MARKET_OPEN) MarketOpen = !MarketOpen;
	else if (code == OPS_MARKET_GRAPH) GraphOpen = !GraphOpen;
	else if (code >= OPS_MARKET_BUY && code < OPS_MARKET_BUY + STOCKS) done = Trade(h, code - OPS_MARKET_BUY, true);
	else if (code >= OPS_MARKET_SELL && code < OPS_MARKET_SELL + STOCKS) done = Trade(h, code - OPS_MARKET_SELL, false);
	else if (code >= OPS_MARKET_SELL_ALL && code < OPS_MARKET_SELL_ALL + STOCKS) { done = false; while (Trade(h, code - OPS_MARKET_SELL_ALL, false)) done = true; }
	else if (code >= OPS_MARKET_LINE && code < OPS_MARKET_LINE + STOCKS) GraphMask ^= 1 << (code - OPS_MARKET_LINE);
	else return;
	Sound_Effect(done ? VOC_BUTTON : VOC_SCOLD);
}

// Every frame, on foot, in a vehicle or waiting to come back.
static void Market_AI(HouseClass * h)
{
	if (!MarketLive) Market_Start();
	if (Input.MarketClicks != SeenMarket) {
		SeenMarket = Input.MarketClicks;
		Market_Click(h, Input.MarketClick);
	}
	Tick_Market(h);
}

static void Market_View(OpsView & v)
{
	if (!MarketLive) return;
	v.MarketCount = STOCKS;
	v.MarketOpen = MarketOpen;
	v.MarketProfit = MarketProfit;
	v.MarketLot = MARKET_LOT;
	v.MarketCap = MARKET_CAP;
	v.MarketFee = MARKET_FEE;
	strncpy(v.MarketNews, MarketNews, sizeof(v.MarketNews) - 1);
	for (int i = 0; i < STOCKS; i++) {
		Share const & s = Shares[i];
		strncpy(v.Stocks[i].Name, ShareShort[i], sizeof(v.Stocks[i].Name) - 1);
		v.Stocks[i].Price = s.Price;
		v.Stocks[i].Change = s.Open > 0 ? (s.Price - s.Open) * 100 / s.Open : 0;
		v.Stocks[i].Held = s.Held;
		v.Stocks[i].Paid = (int)s.Paid;
	}
	v.GraphOpen = GraphOpen;
	v.GraphMask = GraphMask;
	v.GraphCount = HistoryCount;
	v.GraphSeconds = GRAPH_EVERY * MARKET_TICK;
	memcpy(v.Graph, PriceHistory, sizeof(v.Graph));
}
