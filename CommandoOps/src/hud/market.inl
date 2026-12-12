/*
** market.inl -- the stock market's panel, drawn as in Tiberium Bloom. Shut, it is a small Stock Market button above the stats
** panel; open, the whole table grows up from there, with the price graph under it if asked for. Included by ops_hud.cpp.
*/
namespace Market {

static const COLORREF STEEL = RGB(10, 18, 12), STEEL2 = RGB(22, 36, 25), TRIM = RGB(54, 138, 40), BRIGHT = RGB(150, 232, 70), ALERT = RGB(232, 76, 52);
static const COLORREF GOLD = RGB(236, 196, 72), TEXT = RGB(208, 228, 200), DIM = RGB(128, 156, 122), AMBER = RGB(214, 170, 52);

static void Frame_Box(HDC dc, int x, int y, int w, int h, int t, COLORREF c)
{
	Fill(dc, x, y, w, t, c);
	Fill(dc, x, y + h - t, w, t, c);
	Fill(dc, x, y, t, h, c);
	Fill(dc, x + w - t, y, t, h, c);
}

static int Label(HDC dc, const char * s, int x, int y, int w, int h, int size, COLORREF c, UINT flags, int weight = FW_SEMIBOLD)
{
	HFONT f = CreateFontA(-size, 0, 0, 0, weight, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, "Bahnschrift");
	HGDIOBJ old = SelectObject(dc, f);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, c);
	RECT r = {x, y, x + w, y + h};
	int used = DrawTextA(dc, s, -1, &r, flags | DT_NOPREFIX);
	SelectObject(dc, old);
	DeleteObject(f);
	return used;
}

/* ---------------------------------------------------------------- layout, relative to the window; its size gives the unit */
struct Layout { int W, H, Unit; RECT MarketHead, Buy[5], Sell[5], SellAll[5], GraphBtn, Chips[5]; };
enum { WIDE = 80, HIGH = 11 + 5 * 4 + 8, GRAPH_HIGH = 28, SHUT_WIDE = 16, SHUT_HIGH = 4 };		// units

static Layout Make_Layout(int w, int h, const OpsView & v)
{
	Layout l;
	memset(&l, 0, sizeof(l));
	int u = l.Unit = max(1, v.MarketOpen ? w / WIDE : w / SHUT_WIDE);
	l.W = w; l.H = h;
	SetRect(&l.MarketHead, 0, 0, w, 4 * u);
	if (!v.MarketOpen) return l;
	for (int i = 0; i < OPS_STOCKS; i++) {
		int y = 11 * u + i * 4 * u;
		SetRect(&l.Buy[i], w - 24 * u, y + u / 3, w - 18 * u - u / 3, y + 4 * u - u / 3);
		SetRect(&l.Sell[i], w - 18 * u, y + u / 3, w - 12 * u - u / 3, y + 4 * u - u / 3);
		SetRect(&l.SellAll[i], w - 12 * u, y + u / 3, w - u - u / 3, y + 4 * u - u / 3);
	}
	int fy = 11 * u + OPS_STOCKS * 4 * u + 4 * u;			// the footer line under the totals
	SetRect(&l.GraphBtn, w - 16 * u, fy + u / 3, w - u - u / 3, fy + 4 * u - u / 3);
	int cw = (w - 3 * u) / 5;
	for (int i = 0; i < OPS_STOCKS && v.GraphOpen; i++) SetRect(&l.Chips[i], u + u / 2 + i * cw, fy + 4 * u + u / 2, u + u / 2 + (i + 1) * cw - u / 2, fy + 8 * u);
	return l;
}

static int At(const OpsView & v, int w, int h, int x, int y)
{
	Layout l = Make_Layout(w, h, v);
	POINT p = {x, y};
	if (PtInRect(&l.MarketHead, p)) return OPS_MARKET_OPEN;
	if (!v.MarketOpen) return -1;
	if (PtInRect(&l.GraphBtn, p)) return OPS_MARKET_GRAPH;
	for (int i = 0; i < OPS_STOCKS; i++) {
		if (PtInRect(&l.Buy[i], p)) return OPS_MARKET_BUY + i;
		if (PtInRect(&l.Sell[i], p)) return OPS_MARKET_SELL + i;
		if (PtInRect(&l.SellAll[i], p)) return OPS_MARKET_SELL_ALL + i;
		if (v.GraphOpen && PtInRect(&l.Chips[i], p)) return OPS_MARKET_LINE + i;
	}
	return -1;
}

static int Hover = -1;

/* ---------------------------------------------------------------- drawing */
static void Button(HDC dc, const RECT & r, const char * label, int u, bool enabled, bool hot)
{
	int w = r.right - r.left, h = r.bottom - r.top;
	Fill(dc, r.left, r.top, w, h, enabled && hot ? RGB(36, 84, 30) : RGB(16, 40, 18));
	Frame_Box(dc, r.left, r.top, w, h, 1, enabled ? (hot ? BRIGHT : TRIM) : RGB(46, 64, 46));
	Label(dc, label, r.left, r.top, w, h, u * 17 / 10, enabled ? (hot ? GOLD : TEXT) : RGB(96, 112, 94), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static char * Money(char * out, long n, bool sign = false);

// One colour per company, for the graph's lines and filter buttons.
static const COLORREF StockColor[5] = {RGB(110, 225, 90), RGB(245, 145, 45), RGB(80, 200, 235), RGB(235, 205, 80), RGB(230, 105, 205)};

// Price lines for the companies switched on, oldest on the left. Each filter button switches one company.
static void Draw_Graph(HDC dc, const Layout & l, const OpsView & v, int hover, int top)
{
	int w = l.W, u = l.Unit, n = v.MarketCount < 5 ? v.MarketCount : 5;
	char s[48];
	for (int i = 0; i < n; i++) {
		const RECT & c = l.Chips[i];
		bool on = (v.GraphMask >> i & 1) != 0;
		Fill(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, hover == OPS_MARKET_LINE + i ? STEEL2 : RGB(16, 40, 18));
		Frame_Box(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, 1, on ? StockColor[i] : RGB(46, 64, 46));
		Fill(dc, c.left + u, c.top + u, u + u / 2, c.bottom - c.top - 2 * u, on ? StockColor[i] : RGB(46, 64, 46));
		Label(dc, v.Stocks[i].Name, c.left + 3 * u, c.top, c.right - c.left - 3 * u - u / 2, c.bottom - c.top, u * 3 / 2, on ? TEXT : RGB(96, 112, 94), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	// The plot, with room on the left for the price scale and underneath for the time.
	int px = u + 8 * u, py = top + 5 * u, pw = w - px - 2 * u, ph = 18 * u;
	Fill(dc, px, py, pw, ph, RGB(10, 26, 12));
	Frame_Box(dc, px, py, pw, ph, 1, RGB(46, 64, 46));
	int count = v.GraphCount < 60 ? v.GraphCount : 60;
	long lo = 0x7FFFFFFF, hi = 0;
	for (int i = 0; i < n; i++) if (v.GraphMask >> i & 1) for (int k = 0; k < count; k++) { lo = min(lo, (long)v.Graph[i][k]); hi = max(hi, (long)v.Graph[i][k]); }
	if (count < 2 || hi <= 0) {
		Label(dc, count < 2 ? "Prices are drawn as they come in." : "Pick a company to draw.", px, py, pw, ph, u * 8 / 5, DIM, DT_CENTER | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
		return;
	}
	long pad = max(10L, (hi - lo) / 10);
	lo = max(0L, lo - pad); hi += pad;
	for (int g = 0; g <= 2; g++) {				// three guide lines with their prices
		int y = py + ph * g / 2;
		if (g == 1) Fill(dc, px + 1, y, pw - 2, 1, RGB(30, 52, 32));
		Label(dc, Money(s, hi - (hi - lo) * g / 2), u / 2, y - 2 * u, px - u, 4 * u, u * 13 / 10, DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	}
	int minutes = (count - 1) * v.GraphSeconds / 60;
	if (minutes > 0) sprintf(s, "%d min ago", minutes); else sprintf(s, "%d s ago", (count - 1) * v.GraphSeconds);
	Label(dc, s, px, py + ph, 20 * u, 3 * u, u * 13 / 10, DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	Label(dc, "now", px + pw - 10 * u, py + ph, 10 * u, 3 * u, u * 13 / 10, DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	POINT pts[60];
	for (int i = 0; i < n; i++) {
		if (!(v.GraphMask >> i & 1)) continue;
		for (int k = 0; k < count; k++) {
			pts[k].x = px + 2 + (pw - 4) * k / (count - 1);
			pts[k].y = py + ph - 2 - (int)((long)(ph - 4) * (v.Graph[i][k] - lo) / (hi - lo));
		}
		HPEN pen = CreatePen(PS_SOLID, max(2, u / 4), StockColor[i]);
		HGDIOBJ was = SelectObject(dc, pen);
		Polyline(dc, pts, count);
		SelectObject(dc, was);
		DeleteObject(pen);
	}
}

// "$12,345" or "-$1,234"; sign forces a + on gains.
static char * Money(char * out, long n, bool sign)
{
	char d[24], g[32];
	unsigned long a = n < 0 ? (unsigned long)-n : (unsigned long)n;
	sprintf(d, "%lu", a);
	int len = (int)strlen(d), k = 0;
	for (int i = 0; i < len; i++) { if (i && (len - i) % 3 == 0) g[k++] = ','; g[k++] = d[i]; }
	g[k] = 0;
	sprintf(out, "%s$%s", n < 0 ? "-" : sign && n > 0 ? "+" : "", g);
	return out;
}

static void Draw_Market(HDC dc, const Layout & l, const OpsView & v, int hover)
{
	int w = l.W, h = l.H, u = l.Unit;
	char s[128];
	Fill(dc, 0, 0, w, h, STEEL);
	Frame_Box(dc, 0, 0, w, h, max(2, u / 4), TRIM);
	if (!v.MarketOpen) {
		int t = max(2, u / 4);
		if (hover == OPS_MARKET_OPEN) Fill(dc, t, t, w - 2 * t, h - 2 * t, STEEL2);
		Label(dc, "Stock Market", 0, 0, w, h, u * 2, hover == OPS_MARKET_OPEN ? BRIGHT : GOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
		return;
	}
	if (hover == OPS_MARKET_OPEN) Fill(dc, max(2, u / 4), max(2, u / 4), w - 2 * max(2, u / 4), 4 * u - 2 * max(2, u / 4), STEEL2);
	Label(dc, "STOCK MARKET  -", u + u / 2, 0, 24 * u, 4 * u, u * 2, hover == OPS_MARKET_OPEN ? BRIGHT : GOLD, DT_LEFT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	char m1[32];
	sprintf(s, "Banked profit %s", Money(m1, v.MarketProfit));
	Label(dc, s, 26 * u, 0, w - 27 * u - u / 2, 4 * u, u * 17 / 10, v.MarketProfit < 0 ? ALERT : v.MarketProfit > 0 ? BRIGHT : TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	Label(dc, v.MarketNews, u + u / 2, 4 * u, w - 3 * u, 4 * u, u * 3 / 2, AMBER, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS, FW_NORMAL);
	int n = v.MarketCount < 5 ? v.MarketCount : 5;
	// Columns: name, price, change, held, average paid, worth now, gain or loss.
	static const int colx[7] = {0, 12, 19, 24, 29, 36, 45}, colw[7] = {0, 7, 5, 5, 7, 9, 9};
	static const char * const head[7] = {"", "Price", "Day", "Held", "Avg paid", "Worth", "Gain"};
	for (int c = 1; c < 7; c++) Label(dc, head[c], colx[c] * u, 8 * u, colw[c] * u, 3 * u, u * 13 / 10, DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	long worth = 0, paid = 0;
	for (int i = 0; i < n; i++) {
		const OpsStock & st = v.Stocks[i];
		int y = 11 * u + i * 4 * u;
		long value = (long)st.Price * st.Held, gain = value - st.Paid;
		worth += value; paid += st.Paid;
		if (i % 2 == 0) Fill(dc, u / 2, y, w - u, 4 * u, STEEL2);
		Label(dc, st.Name, u + u / 2, y, 11 * u, 4 * u, u * 17 / 10, TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		Label(dc, Money(m1, st.Price), colx[1] * u, y, colw[1] * u, 4 * u, u * 17 / 10, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		sprintf(s, "%+d%%", st.Change);
		Label(dc, s, colx[2] * u, y, colw[2] * u, 4 * u, u * 3 / 2, st.Change > 0 ? BRIGHT : st.Change < 0 ? ALERT : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		sprintf(s, "%d", st.Held);
		Label(dc, s, colx[3] * u, y, colw[3] * u, 4 * u, u * 3 / 2, st.Held ? GOLD : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		if (st.Held > 0) {
			Label(dc, Money(m1, st.Paid / st.Held), colx[4] * u, y, colw[4] * u, 4 * u, u * 3 / 2, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
			Label(dc, Money(m1, value), colx[5] * u, y, colw[5] * u, 4 * u, u * 3 / 2, GOLD, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
			Label(dc, Money(m1, gain, true), colx[6] * u, y, colw[6] * u, 4 * u, u * 3 / 2, gain > 0 ? BRIGHT : gain < 0 ? ALERT : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		}
		long cost = (long)st.Price * v.MarketLot;
		cost += cost * v.MarketFee / 100 > 0 ? cost * v.MarketFee / 100 : 1;
		Button(dc, l.Buy[i], "Buy", u, v.Cash >= cost && st.Held + v.MarketLot <= v.MarketCap, hover == OPS_MARKET_BUY + i);
		Button(dc, l.Sell[i], "Sell", u, st.Held >= v.MarketLot, hover == OPS_MARKET_SELL + i);
		Button(dc, l.SellAll[i], "SELL ALL", u, st.Held >= v.MarketLot, hover == OPS_MARKET_SELL_ALL + i);
	}
	// Totals for the whole portfolio.
	int ty = 11 * u + n * 4 * u;
	Fill(dc, u / 2, ty, w - u, 1, TRIM);
	char m2[32], m3[32];
	Label(dc, "Portfolio", u + u / 2, ty, 11 * u, 4 * u, u * 17 / 10, GOLD, DT_LEFT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	sprintf(s, "Paid %s", Money(m1, paid));
	Label(dc, s, 12 * u, ty, 22 * u, 4 * u, u * 3 / 2, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	Label(dc, Money(m2, worth), colx[5] * u, ty, colw[5] * u, 4 * u, u * 3 / 2, GOLD, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	Label(dc, Money(m3, worth - paid, true), colx[6] * u, ty, colw[6] * u, 4 * u, u * 3 / 2, worth - paid > 0 ? BRIGHT : worth - paid < 0 ? ALERT : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	sprintf(s, "Trades are %d shares, %d%% fee, at most %d of each. Avg paid includes fees.", v.MarketLot, v.MarketFee, v.MarketCap);
	Label(dc, s, u + u / 2, ty + 4 * u, w - 19 * u, 4 * u, u * 3 / 2, DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, FW_NORMAL);
	Button(dc, l.GraphBtn, v.GraphOpen ? "HIDE GRAPH" : "VIEW GRAPH", u, true, hover == OPS_MARKET_GRAPH);
	if (v.GraphOpen) Draw_Graph(dc, l, v, hover, ty + 8 * u);
}

static void Draw(HDC dc, int w, int h, const OpsView & v) { Draw_Market(dc, Make_Layout(w, h, v), v, Hover); }

}	// namespace Market
