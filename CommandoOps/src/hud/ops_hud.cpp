/*
** OpsHud.dll -- overlay for Mercenary: Playground of Tiberium (Commando Ops), adapted from the Tiberium Bloom overlay.
**
** Windows over the game window, all owned by this thread:
**   Capture  a nearly invisible window over the battlefield. It takes the mouse from the game, so holding a button
**            never starts a selection box, and it shows our own crosshair instead of the game's cursors. Mouse
**            wheel turns are passed on to the game. F7 or Esc hands the mouse back to the game; F7 or a movement
**            key takes it again. It also steps aside whenever the game stops sending updates (paused, menus).
**   Panel    click-through status panel in the bottom-left corner.
**   Bar      click-through hotbar along the bottom: weapon and reload, grenades, cash, air support.
**   Hint     click-through line above the hotbar: what E does here.
**   Goals    click-through list of contracts, top left.
**   Trade    the stock market, above the panel: a small SM button, or the whole table once clicked.
**   Choice   a menu in the middle of the battlefield (shops, contracts, the side to fight for); rows can be clicked.
** Reads W A S D, Shift, G, Q, E, T, the number keys and the mouse buttons while the game window is in front, and keeps
** them from the game (they are its hotkeys too) while the Commando has the mouse. It never reads the game's memory.
**
** Once loaded it stays loaded: TiberianDawn.dll can come and go between matches without this thread losing its code.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "ops_api.h"

static CRITICAL_SECTION Lock;
static OpsView View;				// guarded by Lock
static OpsInput Latest;				// guarded by Lock
static DWORD LastUpdate;
static bool Ended;
static volatile LONG Running;
static HWND Panel, Bar, Capture, Game, Hint, Goals, Choice, Compass, Trade;
static volatile LONG MenuShown;		// a menu is up: Esc closes it instead of freeing the mouse
static int MenuClick, MenuClicks;	// guarded by Lock
static int MarketClick, MarketClicks;	// guarded by Lock
static HCURSOR Crosshair;
static const COLORREF KEY = RGB(1, 0, 1);
static const COLORREF BACK = RGB(12, 16, 12), TRIM = RGB(70, 120, 60), TEXT = RGB(214, 226, 204), DIM = RGB(140, 156, 132);
static const COLORREF GOOD = RGB(90, 210, 80), WARN = RGB(232, 190, 60), BAD = RGB(226, 70, 52), SLOT = RGB(24, 30, 24);

// The battlefield: left of the sidebar, below the top strip of buttons.
static const int FIELD_RIGHT = 78, FIELD_TOP = 6;		// percent of the window

static void Fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
	RECT r = {x, y, x + w, y + h};
	HBRUSH b = CreateSolidBrush(c);
	FillRect(dc, &r, b);
	DeleteObject(b);
}

static HFONT Font(int size, int weight) { return CreateFontA(-size, 0, 0, 0, weight, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI"); }

static int Text_Width(HDC dc, const char * s, int size, int weight)
{
	HFONT f = Font(size, weight);
	HGDIOBJ old = SelectObject(dc, f);
	SIZE z = {0, 0};
	GetTextExtentPoint32A(dc, s, (int)strlen(s), &z);
	SelectObject(dc, old);
	DeleteObject(f);
	return z.cx;
}

// One line of text. Too long for its box, it is drawn smaller until it fits; only past two thirds is it cut short.
static void Text(HDC dc, const char * s, int x, int y, int w, int h, int size, COLORREF c, int weight = FW_SEMIBOLD, UINT align = DT_LEFT)
{
	int full = size;
	while (size > full * 2 / 3 && size > 8 && Text_Width(dc, s, size, weight) > w) { size--; }
	y += (full - size) / 2;
	HFONT f = Font(size, weight);
	HGDIOBJ old = SelectObject(dc, f);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, c);
	RECT r = {x, y, x + w, y + h};
	DrawTextA(dc, s, -1, &r, align | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	SelectObject(dc, old);
	DeleteObject(f);
}

static OpsView Snapshot(void)
{
	EnterCriticalSection(&Lock);
	OpsView v = View;
	LeaveCriticalSection(&Lock);
	return v;
}

static bool Game_Rect(RECT & r)
{
	if (Game == NULL || !IsWindow(Game) || IsIconic(Game) || !GetClientRect(Game, &r)) return false;
	POINT p = {0, 0};
	ClientToScreen(Game, &p);
	OffsetRect(&r, p.x, p.y);
	return r.right > r.left && r.bottom > r.top;
}

static int Unit(const RECT & g) { return max(8, (int)(g.bottom - g.top) / 100); }

static RECT Panel_Rect(const RECT & g)
{
	int u = Unit(g);
	int w = 34 * u, h = 15 * u;
	RECT r = {g.left + u, g.bottom - h - u, g.left + u + w, g.bottom - u};
	return r;
}

static const int SLOT_WIDE = 20;		// units: one hotbar slot
static const int BADGE_ROW = 4;		// units above the slots for buff badges

static RECT Bar_Rect(const RECT & g)
{
	int u = Unit(g);
	int w = 4 * SLOT_WIDE * u + 3 * u, h = 9 * u + BADGE_ROW * u;
	int cx = max((g.left + g.right) / 2, Panel_Rect(g).right + u + w / 2);		// clear of the panel on a narrow screen
	RECT r = {cx - w / 2, g.bottom - h - u, cx - w / 2 + w, g.bottom - u};
	return r;
}

static RECT Hint_Rect(const RECT & g)
{
	int u = Unit(g);
	RECT bar = Bar_Rect(g);
	int w = 44 * u, h = 3 * u, cx = (bar.left + bar.right) / 2;
	RECT r = {cx - w / 2, bar.top - h - u / 2, cx + w / 2, bar.top - u / 2};
	return r;
}

// The compass: across the top of the battlefield, clear of the contracts list on the left.
static RECT Compass_Rect(const RECT & g)
{
	int u = Unit(g);
	int field_right = g.left + (g.right - g.left) * FIELD_RIGHT / 100;
	int w = min(70 * u, field_right - g.left - 62 * u);
	int cx = max(g.left + 59 * u + w / 2, (g.left + field_right) / 2);
	int top = g.top + (g.bottom - g.top) * FIELD_TOP / 100 + u / 2;
	RECT r = {cx - w / 2, top, cx + w / 2, top + 5 * u};
	return r;
}

static RECT Goals_Rect(const RECT & g, int count)
{
	int u = Unit(g);
	int top = g.top + (g.bottom - g.top) * (FIELD_TOP + 7) / 100;		// below the game's own messages
	RECT r = {g.left + u, top, g.left + u + 56 * u, top + (3 + 2 * max(1, count)) * u};
	return r;
}

static const int MENU_TOP = 7, MENU_ROW = 3, MENU_GAP = 3;	// units: title and note above the rows; one row's height; a heading
// The menu's height in units, and where row i starts: rows from the heading on sit a heading's height lower.
static int Menu_Units(const OpsView & v) { return MENU_TOP + MENU_ROW * max(1, v.MenuCount) + 3 + (v.MenuBreak > 0 ? MENU_GAP : 0); }
static int Row_Top(const OpsView & v, int i) { return MENU_TOP + i * MENU_ROW + (v.MenuBreak > 0 && i >= v.MenuBreak - 1 ? MENU_GAP : 0); }
static int Row_At(const OpsView & v, int y, int u)
{
	for (int i = 0; i < v.MenuCount && i < OPS_MENU_ROWS; i++) if (y >= Row_Top(v, i) * u && y < (Row_Top(v, i) + MENU_ROW) * u) return i;
	return -1;
}

static RECT Choice_Rect(const RECT & g, const OpsView & v)
{
	int u = Unit(g);
	int w = 64 * u, h = Menu_Units(v) * u;
	int cx = g.left + (g.right - g.left) * FIELD_RIGHT / 200, cy = (g.top + g.bottom) / 2;
	RECT r = {cx - w / 2, cy - h / 2, cx + w / 2, cy - h / 2 + h};
	return r;
}

#include "market.inl"

// Its foot stays put: the table grows up from where the button is, clear of the stats panel and the hotbar's hint.
static RECT Trade_Rect(const RECT & g, const OpsView & v)
{
	int u = Unit(g), foot = Panel_Rect(g).top - 2 * u;
	int w = (v.MarketOpen ? (int)Market::WIDE : (int)Market::SHUT_WIDE) * u;
	int h = (!v.MarketOpen ? (int)Market::SHUT_HIGH : Market::HIGH + (v.GraphOpen ? (int)Market::GRAPH_HIGH : 0)) * u;
	int top = max(foot - h, (int)(g.top + (g.bottom - g.top) * FIELD_TOP / 100));	// a short window: clear of the top strip
	RECT r = {g.left + u, top, g.left + u + w, top + h};
	return r;
}

// The player has closed the game's sidebar: the battlefield runs to the window's right edge. See Sidebar_Watch.
static bool Wide;

static RECT Field_Rect(const RECT & g)
{
	int w = g.right - g.left, h = g.bottom - g.top;
	RECT r = {g.left, g.top + h * FIELD_TOP / 100, Wide ? g.right : g.left + w * FIELD_RIGHT / 100, g.bottom};
	return r;
}

/*
** Nothing says whether the sidebar is open, but the game reports a click to the mod only when it lands on the
** battlefield. So: a click of the player's own in the sidebar's place that reaches the map means it is closed, and the
** crosshair takes that strip too. There, each click the overlay sends waits for the last to be answered; one that is
** not means the sidebar is open again, and the strip goes back to the game.
*/
static DWORD StripSince, StripAsked, LastPost;		// the cursor came into the strip; a click sent there, unanswered; any click sent
static int StripCount;
static void Sidebar_Watch(bool in_strip, bool flowing, int map_clicks, DWORD now)
{
	static int seen;
	bool answered = map_clicks > seen;
	seen = map_clicks;
	if (!in_strip || !flowing) { StripSince = 0; StripAsked = 0; return; }
	if (StripSince == 0) StripSince = now;
	if (!Wide) {								// long enough in there that the click can't be one sent from outside it
		if (answered && now - StripSince > 350 && now - LastPost > 350) Wide = true;
		return;
	}
	if (StripAsked != 0 && map_clicks != StripCount) StripAsked = 0;
	if (StripAsked != 0 && now - StripAsked > 600) { Wide = false; StripAsked = 0; }
}

/* ---------------------------------------------------------------- drawing */
static void Draw_Panel(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(8, h / 15);
	Fill(dc, 0, 0, w, h, BACK);
	Fill(dc, 0, 0, w, max(2, u / 4), TRIM);
	Text(dc, "MERCENARY", u, u / 2, w / 2, 2 * u, 3 * u / 2, TEXT, FW_BOLD);
	bool riding = v.Vehicle[0] != 0;
	Text(dc, riding ? v.Vehicle : v.Weapon, w / 2, u / 2, w / 2 - u, 2 * u, 3 * u / 2, riding ? WARN : DIM, FW_SEMIBOLD, DT_RIGHT);
	// Health bar: his, or his ride's
	int health = riding ? v.VehicleHealth : v.Health, most = riding ? v.VehicleMaxHealth : v.MaxHealth;
	int bx = u, by = 5 * u / 2, bw = w - 2 * u, bh = 3 * u / 2;
	Fill(dc, bx, by, bw, bh, RGB(40, 44, 40));
	if (most > 0) {
		int fill = bw * max(0, health) / most;
		COLORREF c = health * 3 > most * 2 ? GOOD : (health * 3 > most ? WARN : BAD);
		Fill(dc, bx, by, fill, bh, c);
		char hp[48];
		sprintf(hp, riding ? "VEHICLE %d / %d" : "%d / %d", health, most);
		Text(dc, hp, bx + u / 2, by, bw, bh, u, RGB(10, 10, 10), FW_BOLD);
	}
	// The stats: "label<tab>value" rows, the label dim on the left and the value bright on the right.
	for (int i = 0; i < v.LineCount && i < 6; i++) {
		char label[96];
		strncpy(label, v.Lines[i], sizeof(label) - 1);
		label[sizeof(label) - 1] = 0;
		char * value = strchr(label, '	');
		int y = 9 * u / 2 + i * 2 * u;
		if (value != NULL) {
			*value++ = 0;
			Text(dc, label, u, y, w - 2 * u, 2 * u, u * 6 / 5, DIM, FW_NORMAL);
			Text(dc, value, u, y, w - 2 * u, 2 * u, u * 6 / 5, TEXT, FW_SEMIBOLD, DT_RIGHT);
		} else Text(dc, label, u, y, w - 2 * u, 2 * u, u * 6 / 5, DIM, FW_NORMAL);
	}
}

// One hotbar slot: key hint, name, a big value, and a bar along the bottom (reload, or ammunition left).
static void Slot(HDC dc, int x, int y, int w, int h, int u, const char * key, const char * name, const char * value, COLORREF value_colour, int bar, int bar_of, COLORREF bar_colour, bool dim)
{
	Fill(dc, x, y, w, h, SLOT);
	Fill(dc, x, y, w, max(2, u / 5), dim ? RGB(60, 60, 60) : TRIM);
	Text(dc, key, x + u / 2, y + u / 2, w - u, 3 * u / 2, u, DIM, FW_BOLD);
	Text(dc, name, x + u / 2, y + 2 * u, w - 3 * u / 2 - Text_Width(dc, value, 3 * u / 2, FW_BOLD), 2 * u, 3 * u / 2, dim ? DIM : TEXT, FW_SEMIBOLD);
	Text(dc, value, x + u / 2, y + 2 * u, w - u, 2 * u, 3 * u / 2, value_colour, FW_BOLD, DT_RIGHT);
	if (bar_of > 0) {
		int bx = x + u / 2, by = y + h - 2 * u, bw = w - u, bh = u;
		Fill(dc, bx, by, bw, bh, RGB(40, 44, 40));
		Fill(dc, bx, by, bw * max(0, min(bar, bar_of)) / bar_of, bh, bar_colour);
	}
}

// A small badge: a coloured chip with a word, for a buff that is on.
static int Badge(HDC dc, int x, int y, int u, const char * label, COLORREF colour)
{
	int tw = Text_Width(dc, label, 3 * u / 2, FW_BOLD) + 2;
	int w = tw + 2 * u, h = 3 * u;				// as wide as its words
	Fill(dc, x, y, w, h, SLOT);
	Fill(dc, x, y, max(3, u / 2), h, colour);
	Fill(dc, x, y + h - max(2, u / 5), w, max(2, u / 5), colour);
	Text(dc, label, x + u, y + u / 2, tw, 2 * u, 3 * u / 2, colour, FW_BOLD);
	return w + u / 2;
}

static void Draw_Bar(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(8, h / (9 + BADGE_ROW));
	int sw = SLOT_WIDE * u, gap = u, x = 0;
	char value[32];
	// Buff badges along the top, over the first slot
	int bx = 0;
	if (v.Buffs & OPS_BUFF_SPRINT) bx += Badge(dc, bx, 0, u, ">> SPRINT", RGB(90, 190, 240));
	if (v.Buffs & OPS_BUFF_ARMOUR) bx += Badge(dc, bx, 0, u, "ARMOUR", RGB(200, 200, 210));
	if (v.Buffs & OPS_BUFF_SLOWMO) bx += Badge(dc, bx, 0, u, "SLOW-MO", RGB(230, 120, 230));
	if (v.Buffs & OPS_BUFF_PRONE) bx += Badge(dc, bx, 0, u, "PRONE: STEADY AIM", RGB(150, 210, 120));
	int top = BADGE_ROW * u;
	h -= top;
	// Weapon: the bar fills as it reloads
	char keys[48] = "LEFT MOUSE   ";
	for (int i = 0; i < v.WeaponCount && i < 6; i++) {
		bool have = v.OwnedWeapons == 0 || (v.OwnedWeapons & (1 << i)) != 0;
		sprintf(keys + strlen(keys), i == v.WeaponSlot ? "[%d]" : (have ? " %d " : " - "), i + 1);
	}
	Slot(dc, x, top, sw, h, u, keys, v.Weapon, v.Reload > 0 ? "..." : "READY", v.Reload > 0 ? WARN : GOOD, 100 - v.Reload, 100, v.Reload > 0 ? WARN : GOOD, false);
	x += sw + gap;
	// Grenades: count, and a bar for the wait between throws
	sprintf(value, "x%d", v.Grenades);
	bool none = v.Grenades <= 0;
	if (v.Alt[0]) {								// the vehicle's own second fire instead
		sprintf(value, v.AltWait > 0 ? "%d s" : "READY", v.AltWait);
		Slot(dc, x, top, sw, h, u, "RIGHT MOUSE / G", v.Alt, value, v.AltWait > 0 ? WARN : GOOD, 100 - v.AltReload, 100, v.AltWait > 0 ? WARN : GOOD, false);
	} else Slot(dc, x, top, sw, h, u, "RIGHT MOUSE / G", "Grenades", value, none ? BAD : TEXT, none ? 0 : 100 - v.GrenadeReload, 100, v.GrenadeReload > 0 ? WARN : GOOD, none);
	x += sw + gap;
	// Cash and kills
	sprintf(value, "$%d", v.Cash);
	char kills[32];
	sprintf(kills, "%d KILLS", v.Kills);
	Slot(dc, x, top, sw, h, u, kills, "Cash", value, GOOD, 0, 0, 0, false);
	x += sw + gap;
	// Air support: the next one in stock, and how many in all
	bool any = v.SupportCount > 0;
	sprintf(value, v.SupportArmed ? "ARMED" : "x%d", v.SupportCount);
	Slot(dc, x, top, sw, h, u, v.SupportArmed ? "LEFT MOUSE: CALL IN" : "T  AIR SUPPORT", any ? v.Support : "None", value,
		v.SupportArmed ? WARN : (any ? TEXT : DIM), 0, 0, 0, !any);
}

static void Draw_Hint(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(8, h / 3);
	if (!v.Prompt[0]) return;
	int tw = min(w, (int)strlen(v.Prompt) * u * 3 / 4 + 4 * u), tx = (w - tw) / 2;
	Fill(dc, tx, 0, tw, h, BACK);
	Fill(dc, tx, h - max(2, u / 5), tw, max(2, u / 5), WARN);
	Text(dc, v.Prompt, tx, u / 2, tw, 2 * u, 3 * u / 2, WARN, FW_BOLD, DT_CENTER);
}

static void Draw_Goals(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(8, h / (3 + 2 * max(1, v.ObjectiveCount)));
	Fill(dc, 0, 0, w, h, BACK);
	Fill(dc, 0, 0, max(3, u / 3), h, TRIM);
	Text(dc, "CONTRACTS", u, u / 2, w - 2 * u, 2 * u, 3 * u / 2, TEXT, FW_BOLD);
	for (int i = 0; i < v.ObjectiveCount && i < 4; i++) Text(dc, v.Objectives[i], u, 3 * u + i * 2 * u, w - 2 * u, 2 * u, u * 6 / 5, i == v.ObjectiveCount - 1 && v.ObjectiveCount > 1 ? DIM : TEXT, FW_NORMAL);
}

// Half a turn of compass, centred on the way he faces: N, NE, E... and a marker for each contract, the most wanted and
// home, with how far. Markers off either end sit at that end.
static void Draw_Compass(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(6, h / 5);
	Fill(dc, 0, 0, w, h, BACK);
	Fill(dc, 0, h - max(2, u / 4), w, max(2, u / 4), TRIM);
	static const char * const names[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
	int span = 64;							// each side of the middle, of 256
	for (int d = 0; d < 256; d += 8) {
		int rel = (int)(signed char)(d - v.Heading);
		if (rel < -span || rel > span) continue;
		int x = w / 2 + rel * (w / 2 - u) / span;
		bool major = d % 32 == 0;
		Fill(dc, x, major ? h - 2 * u : h - u, max(1, u / 5), major ? 2 * u : u, major ? TEXT : DIM);
		if (major) Text(dc, names[d / 32], x - 2 * u, h - 4 * u, 4 * u, 2 * u, u * 3 / 2, d == 0 ? WARN : TEXT, FW_BOLD, DT_CENTER);
	}
	Fill(dc, w / 2 - max(1, u / 4), 0, max(2, u / 2), u, WARN);		// the way he faces
	for (int i = 0; i < v.MarkerCount && i < OPS_MARKERS; i++) {
		const OpsMarker & m = v.Markers[i];
		int rel = (int)(signed char)(m.Dir - v.Heading);
		bool off = rel < -span || rel > span;
		rel = max(-span, min(span, rel));
		int x = w / 2 + rel * (w / 2 - u) / span;
		COLORREF c = m.Kind == OPS_MARK_WANTED ? BAD : (m.Kind == OPS_MARK_HOME ? GOOD : WARN);
		Fill(dc, x - u / 2, u, u, u, c);
		char text[40];
		_snprintf(text, sizeof(text), off ? "%s%s %d" : "%s%s %d", off ? (rel < 0 ? "< " : "") : "", m.Label, m.Cells);
		if (off && rel > 0) strncat(text, " >", sizeof(text) - strlen(text) - 1);
		Text(dc, text, x - 8 * u, 2 * u, 16 * u, 2 * u, u, c, FW_SEMIBOLD, DT_CENTER);
	}
}

static void Draw_Choice(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(8, h / Menu_Units(v));
	Fill(dc, 0, 0, w, h, BACK);
	Fill(dc, 0, 0, w, max(2, u / 3), TRIM);
	Text(dc, v.MenuTitle, 2 * u, u, w - 4 * u, 3 * u, 2 * u, TEXT, FW_BOLD);
	Text(dc, v.MenuNote, 2 * u, 4 * u, w - 4 * u, 2 * u, u * 6 / 5, DIM, FW_NORMAL);
	POINT c;
	int hover = -1;
	if (GetCursorPos(&c) && WindowFromPoint(c) == Choice) {
		ScreenToClient(Choice, &c);
		hover = Row_At(v, c.y, u);
	}
	if (v.MenuBreak > 0 && v.MenuBreak <= v.MenuCount) {		// a heading between sections
		int y = (Row_Top(v, v.MenuBreak - 1) - MENU_GAP) * u;
		Fill(dc, u, y + u / 2, w - 2 * u, max(2, u / 6), TRIM);
		Text(dc, v.MenuBreakText, 2 * u, y + u, w - 4 * u, 2 * u, u * 7 / 5, WARN, FW_BOLD);
	}
	for (int i = 0; i < v.MenuCount && i < OPS_MENU_ROWS; i++) {
		int y = Row_Top(v, i) * u;
		bool ok = (v.MenuEnabled & (1 << i)) != 0;
		Fill(dc, u, y, w - 2 * u, MENU_ROW * u - u / 3, i == hover && ok ? RGB(36, 52, 36) : SLOT);
		char key[8];
		sprintf(key, "%d", i + 1);
		if (ok) Text(dc, key, 2 * u, y + u / 2, 2 * u, 2 * u, 3 * u / 2, WARN, FW_BOLD);		// rows that cannot be picked are information
		Text(dc, v.Menu[i], 5 * u, y + u / 2, w - 7 * u, 2 * u, 3 * u / 2, ok ? TEXT : DIM, ok ? FW_SEMIBOLD : FW_NORMAL);
	}
	Text(dc, "Number key or click to choose.   E or Esc closes a shop", 2 * u, h - 5 * u / 2, w - 4 * u, 2 * u, u, DIM, FW_NORMAL);
}

static void Paint(HWND wnd)
{
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(wnd, &ps);
	RECT c;
	GetClientRect(wnd, &c);
	if (c.right > 0 && c.bottom > 0) {
		OpsView v = Snapshot();
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, c.right, c.bottom);
		HGDIOBJ old = SelectObject(mem, bmp);
		Fill(mem, 0, 0, c.right, c.bottom, KEY);
		if (wnd == Bar) Draw_Bar(mem, c.right, c.bottom, v);
		else if (wnd == Panel) Draw_Panel(mem, c.right, c.bottom, v);
		else if (wnd == Hint) Draw_Hint(mem, c.right, c.bottom, v);
		else if (wnd == Goals) Draw_Goals(mem, c.right, c.bottom, v);
		else if (wnd == Compass) Draw_Compass(mem, c.right, c.bottom, v);
		else if (wnd == Trade) Market::Draw(mem, c.right, c.bottom, v);
		else if (wnd == Choice) Draw_Choice(mem, c.right, c.bottom, v);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, old);
		DeleteObject(bmp);
		DeleteDC(mem);
	}
	EndPaint(wnd, &ps);
}

/* ---------------------------------------------------------------- crosshair */
static HCURSOR Make_Crosshair(int size)
{
	BITMAPV5HEADER bi;
	memset(&bi, 0, sizeof(bi));
	bi.bV5Size = sizeof(bi);
	bi.bV5Width = size;
	bi.bV5Height = -size;				// top-down
	bi.bV5Planes = 1;
	bi.bV5BitCount = 32;
	bi.bV5Compression = BI_BITFIELDS;
	bi.bV5RedMask = 0x00FF0000;
	bi.bV5GreenMask = 0x0000FF00;
	bi.bV5BlueMask = 0x000000FF;
	bi.bV5AlphaMask = 0xFF000000;
	void * bits = NULL;
	HDC screen = GetDC(NULL);
	HBITMAP colour = CreateDIBSection(screen, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
	ReleaseDC(NULL, screen);
	if (colour == NULL) return LoadCursor(NULL, IDC_CROSS);
	DWORD * px = (DWORD *)bits;
	memset(px, 0, size * size * 4);
	int c = size / 2, gap = size / 8, arm = size / 2 - 1, thick = max(1, size / 32);
	const DWORD WHITE = 0xFFFFFFFF, EDGE = 0xFF101010, RED = 0xFFE04030;
	// Dark outline first, then the white arms over it, then the red ring and dot.
	for (int pass = 0; pass < 2; pass++) {
		int t = pass == 0 ? thick + 1 : thick;
		DWORD colour_now = pass == 0 ? EDGE : WHITE;
		for (int d = gap - (pass == 0 ? 1 : 0); d <= arm - (pass == 0 ? 0 : 1); d++) {
			for (int k = -t; k <= t; k++) {
				int pts[4][2] = {{c + d, c + k}, {c - d, c + k}, {c + k, c + d}, {c + k, c - d}};
				for (int i = 0; i < 4; i++) {
					int x = pts[i][0], y = pts[i][1];
					if (x >= 0 && y >= 0 && x < size && y < size) px[y * size + x] = colour_now;
				}
			}
		}
	}
	double ring = size * 0.30;
	for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
		double d = sqrt((double)(x - c) * (x - c) + (double)(y - c) * (y - c));
		if (fabs(d - ring) <= thick * 0.75) px[y * size + x] = RED;
		if (d <= thick + 0.5) px[y * size + x] = RED;
	}
	HBITMAP mask = CreateBitmap(size, size, 1, 1, NULL);
	ICONINFO ii;
	ii.fIcon = FALSE;
	ii.xHotspot = c;
	ii.yHotspot = c;
	ii.hbmMask = mask;
	ii.hbmColor = colour;
	HCURSOR cur = (HCURSOR)CreateIconIndirect(&ii);
	DeleteObject(mask);
	DeleteObject(colour);
	return cur != NULL ? cur : LoadCursor(NULL, IDC_CROSS);
}

/* ---------------------------------------------------------------- windows */
static LRESULT CALLBACK Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
		case WM_PAINT: Paint(wnd); return 0;
		case WM_ERASEBKGND: if (wnd == Capture) break; return 1;
		case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
		case WM_SETCURSOR:
			if (wnd == Capture) { SetCursor(Crosshair); return TRUE; }
			if (wnd == Choice || wnd == Trade) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
			break;
		case WM_MOUSEMOVE:
			if (wnd == Choice) InvalidateRect(wnd, NULL, FALSE);		// the row under the cursor lights up
			if (wnd == Trade) {
				RECT c;
				GetClientRect(wnd, &c);
				int s = Market::At(Snapshot(), c.right, c.bottom, (short)LOWORD(lp), (short)HIWORD(lp));
				if (s != Market::Hover) {
					Market::Hover = s;
					InvalidateRect(wnd, NULL, FALSE);
					TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, wnd, 0};
					TrackMouseEvent(&t);
				}
			}
			break;
		case WM_MOUSELEAVE:
			if (wnd == Trade && Market::Hover >= 0) { Market::Hover = -1; InvalidateRect(wnd, NULL, FALSE); }
			return 0;
		case WM_MOUSEWHEEL:
		case WM_MOUSEHWHEEL:
			if (Game != NULL) PostMessageA(Game, msg, wp, lp);		// zoom stays with the game
			return 0;
		case WM_LBUTTONDOWN:
			if (wnd == Trade) {
				RECT c;
				GetClientRect(wnd, &c);
				int s = Market::At(Snapshot(), c.right, c.bottom, (short)LOWORD(lp), (short)HIWORD(lp));
				if (s >= 0) {
					EnterCriticalSection(&Lock);
					MarketClick = s;
					MarketClicks++;
					LeaveCriticalSection(&Lock);
				}
				return 0;
			}
			if (wnd == Choice) {							// a menu row: the DLL picks it up from the next input
				RECT c;
				GetClientRect(wnd, &c);
				OpsView v = Snapshot();
				int u = max(8, (int)c.bottom / Menu_Units(v));
				int y = (short)HIWORD(lp);
				int row = Row_At(v, y, u);
				if (row >= 0 && row < v.MenuCount) {
					EnterCriticalSection(&Lock);
					MenuClick = row + 1;
					MenuClicks++;
					LeaveCriticalSection(&Lock);
				}
			}
			return 0;
		case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
		case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
		case WM_MBUTTONDOWN: case WM_MBUTTONUP:
			return 0;										// the mod reads the buttons itself; the game never sees them
	}
	return DefWindowProcA(wnd, msg, wp, lp);
}

static BOOL CALLBACK Find_Game(HWND wnd, LPARAM out)
{
	if (!IsWindowVisible(wnd) || GetWindow(wnd, GW_OWNER) != NULL) return TRUE;
	DWORD pid = 0;
	GetWindowThreadProcessId(wnd, &pid);
	HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (p == NULL) return TRUE;
	char path[MAX_PATH] = "";
	DWORD n = sizeof(path);
	QueryFullProcessImageNameA(p, 0, path, &n);
	CloseHandle(p);
	const char * leaf = strrchr(path, '\\');
	if (leaf == NULL || _stricmp(leaf + 1, "ClientG.exe") != 0) return TRUE;
	RECT r;
	if (!IsIconic(wnd) && (!GetClientRect(wnd, &r) || r.right < 320 || r.bottom < 200)) return TRUE;
	*(HWND *)out = wnd;
	return FALSE;
}

static bool Is_Topmost(HWND wnd) { return (GetWindowLongA(wnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

static bool Ours(HWND w) { return w == Panel || w == Bar || w == Capture || w == Hint || w == Goals || w == Choice || w == Compass || w == Trade; }

static bool Covered(const RECT & r)
{
	DWORD game_pid = 0;
	GetWindowThreadProcessId(Game, &game_pid);
	for (HWND w = GetWindow(Game, GW_HWNDPREV); w != NULL; w = GetWindow(w, GW_HWNDPREV)) {
		if (Ours(w) || !IsWindowVisible(w) || IsIconic(w)) continue;
		if (GetWindowLongA(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT) continue;
		DWORD pid = 0;
		GetWindowThreadProcessId(w, &pid);
		RECT o, both;
		if (pid == game_pid || !GetWindowRect(w, &o) || !IntersectRect(&both, &o, &r)) continue;
		return true;
	}
	return false;
}

// The game came back to the front (Alt+Tab) above one of ours that still has its topmost flag: clicks would go to the
// game. Windows that let clicks through can't be checked this way and keep their flag.
static bool Buried(HWND wnd, const RECT & r)
{
	if (GetWindowLongA(wnd, GWL_EXSTYLE) & WS_EX_TRANSPARENT) return false;
	POINT mid = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
	HWND top = WindowFromPoint(mid);
	return top != NULL && top != wnd && (!Ours(top) || top == Capture);	// the capture window, shown again, lands over our buttons
}

static void Place(HWND wnd, bool show, const RECT & r, bool focused)
{
	if (show && !focused && Covered(r)) show = false;
	if (!show) { if (IsWindowVisible(wnd)) ShowWindow(wnd, SW_HIDE); return; }
	RECT now;
	GetWindowRect(wnd, &now);
	if (!IsWindowVisible(wnd) || !EqualRect(&now, &r)) {
		SetWindowPos(wnd, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
		InvalidateRect(wnd, NULL, FALSE);
	} else if (!Is_Topmost(wnd) || (focused && Buried(wnd, r))) {
		SetWindowPos(wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
}

static bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

/*
** The Commando's keys (W A S D G) are also the game's own hotkeys (Stop, Guard and others), which beep with nothing
** selected. While the Commando has the mouse and the game is in front, a keyboard hook takes those keys before the
** game sees them. Since a key taken that way never reaches GetAsyncKeyState, the hook keeps its own record of them.
** A key whose press went to the game also gets its release, so the game never thinks a key is stuck.
*/
static HHOOK KeyHook;
static volatile LONG TakeKeys;					// set by the thread loop: the Commando has the mouse
static volatile LONG HookDown[256];			// keys held, as the hook saw them
static bool Taken[256];						// that key's press was kept from the game

static bool Commando_Key(DWORD vk)
{
	return vk == 'W' || vk == 'A' || vk == 'S' || vk == 'D' || vk == 'G' || vk == 'Q' || vk == 'E' || vk == 'T' || vk == 'H' || vk == 'C' || vk == 'F' || (vk >= '1' && vk <= '8') || vk == VK_ESCAPE;
}

static bool Game_In_Front(void)
{
	HWND front = GetForegroundWindow();
	if (front == NULL || Game == NULL) return false;
	DWORD a = 0, b = 0;
	GetWindowThreadProcessId(front, &a);
	GetWindowThreadProcessId(Game, &b);
	return a == b;
}

static LRESULT CALLBACK Key_Hook(int code, WPARAM wp, LPARAM lp)
{
	if (code == HC_ACTION) {
		KBDLLHOOKSTRUCT const * k = (KBDLLHOOKSTRUCT const *)lp;
		DWORD vk = k->vkCode & 0xFF;
		bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
		if (Commando_Key(vk)) {
			InterlockedExchange(&HookDown[vk], down ? 1 : 0);
			bool take;
			if (down) {
				take = TakeKeys && Game_In_Front() && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000);
				if (vk == VK_ESCAPE && !MenuShown) take = false;	// Esc is the game's, unless it closes our menu
				if (take) Taken[vk] = true;
				else if (Taken[vk]) take = true;			// auto-repeat of a key already taken
			} else {
				take = Taken[vk];
				Taken[vk] = false;
			}
			if (take) return 1;
		}
	}
	return CallNextHookEx(KeyHook, code, wp, lp);
}

/*
** The hook gets a thread of its own that does nothing but wait for keys. Windows hands a low-level hook each key and
** waits only so long: on the overlay's busy thread a slow moment let a key's release go by unseen, and the key stayed
** held for good (the Commando walked on with nothing pressed).
*/
static DWORD WINAPI Hook_Thread(LPVOID module)
{
	KeyHook = SetWindowsHookExA(WH_KEYBOARD_LL, Key_Hook, (HINSTANCE)module, 0);	// NULL: keys simply also reach the game
	MSG msg;
	while (GetMessageA(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageA(&msg); }
	return 0;
}

// Forget every key held: the game lost the keyboard, so their releases may go elsewhere.
static void Forget_Keys(void)
{
	for (int i = 0; i < 256; i++) { InterlockedExchange(&HookDown[i], 0); Taken[i] = false; }
}

// A Commando key held: the hook's record when the hook is running, otherwise the system's.
static bool Held(int vk) { return KeyHook != NULL ? (HookDown[vk & 0xFF] != 0 || Down(vk)) : Down(vk); }

static HWND Make_Window(HINSTANCE inst, bool click_through)
{
	DWORD ex = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (click_through ? WS_EX_TRANSPARENT : 0);
	HWND w = CreateWindowExA(ex, "OpsHud", "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, inst, NULL);
	if (w == NULL) return NULL;
	if (click_through) SetLayeredWindowAttributes(w, KEY, 230, LWA_COLORKEY | LWA_ALPHA);
	else SetLayeredWindowAttributes(w, 0, 1, LWA_ALPHA);		// alpha 1: unseen, but it still gets the mouse
	return w;
}

static DWORD WINAPI Thread(LPVOID module)
{
	typedef void * (WINAPI * SetDpi)(void *);
	SetDpi set = (SetDpi)GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext");
	if (set != NULL) set((void *)(LONG_PTR)-4);		// per-monitor v2, so rectangles and the cursor are real pixels

	WNDCLASSA wc;
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = Proc;
	wc.hInstance = (HINSTANCE)module;
	wc.lpszClassName = "OpsHud";
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	RegisterClassA(&wc);
	Capture = Make_Window(wc.hInstance, false);
	Panel = Make_Window(wc.hInstance, true);
	Bar = Make_Window(wc.hInstance, true);
	Hint = Make_Window(wc.hInstance, true);
	Goals = Make_Window(wc.hInstance, true);
	Compass = Make_Window(wc.hInstance, true);
	Trade = Make_Window(wc.hInstance, false);
	if (Trade != NULL) SetLayeredWindowAttributes(Trade, 0, 235, LWA_ALPHA);
	Choice = Make_Window(wc.hInstance, false);
	if (Choice != NULL) SetLayeredWindowAttributes(Choice, 0, 235, LWA_ALPHA);	// seen, and clickable
	if (Capture == NULL || Panel == NULL || Bar == NULL || Hint == NULL || Goals == NULL || Choice == NULL || Compass == NULL || Trade == NULL) { InterlockedExchange(&Running, 0); return 0; }
	int cursor_size = 32;
	HANDLE hook_thread = CreateThread(NULL, 0, Hook_Thread, module, 0, NULL);
	if (hook_thread != NULL) CloseHandle(hook_thread);
	bool focused_was = false;

	OpsView drawn;
	memset(&drawn, 0, sizeof(drawn));
	DWORD looked = 0;
	bool was[OPS_TOGGLES] = {false, false, false};
	int toggles[OPS_TOGGLES] = {0, 0, 0};
	static const int toggle_key[OPS_TOGGLES] = {VK_F5, VK_F6, VK_F7};
	bool mouse_free = false, esc_was = false;
	DWORD last_click = 0;
	POINT clicked = {0, 0};
	for (;;) {
		MSG msg;
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
		DWORD now = GetTickCount();
		if ((Game == NULL || !IsWindow(Game)) && now - looked > 1000) {
			looked = now;
			HWND found = NULL;
			EnumWindows(Find_Game, (LPARAM)&found);
			Game = found;
		}
		bool focused = false;
		HWND front = GetForegroundWindow();
		if (front != NULL && Game != NULL) {
			DWORD a = 0, b = 0;
			GetWindowThreadProcessId(front, &a);
			GetWindowThreadProcessId(Game, &b);
			focused = a == b || Ours(front);
		}
		RECT g;
		bool usable = Game_Rect(g);
		if (usable) {
			int want = (g.bottom - g.top) >= 1800 ? 64 : ((g.bottom - g.top) >= 1200 ? 48 : 32);
			if (Crosshair == NULL || want != cursor_size) {
				HCURSOR old = Crosshair;
				cursor_size = want;
				Crosshair = Make_Crosshair(cursor_size);
				if (old != NULL && old != Crosshair) DestroyCursor(old);
			}
		}

		EnterCriticalSection(&Lock);
		bool live = !Ended && LastUpdate != 0 && now - LastUpdate < 2500;
		bool flowing = !Ended && LastUpdate != 0 && now - LastUpdate < 400;		// not paused
		OpsView v = View;
		LeaveCriticalSection(&Lock);

		OpsInput in;
		memset(&in, 0, sizeof(in));
		in.Size = sizeof(in);
		in.Focused = focused && usable;
		if (focused_was && !focused) Forget_Keys();
		focused_was = focused;
		POINT at = {0, 0};
		bool have_cursor = usable && GetCursorPos(&at) != 0;
		if (usable) {
			in.Width = g.right - g.left;
			in.Height = g.bottom - g.top;
			if (have_cursor) { in.CursorX = at.x - g.left; in.CursorY = at.y - g.top; }
			double dx = in.CursorX - in.Width / 2.0, dy = in.CursorY - in.Height / 2.0;
			in.AimDistance = in.Height > 0 ? (int)(sqrt(dx * dx + dy * dy) * 256.0 / (in.Height / 2.0)) : 0;
		}

		// Toggles. F7 hands the mouse over; Esc (the game's menu) gives it to the game; moving takes it back.
		for (int i = 0; i < OPS_TOGGLES; i++) {
			bool d = in.Focused && Down(toggle_key[i]);
			if (d && !was[i]) {
				toggles[i]++;
				if (i == OPS_TOGGLE_MOUSE) mouse_free = !mouse_free;
			}
			was[i] = d;
			in.Toggles[i] = toggles[i];
		}
		bool menu = live && v.MenuCount > 0;
		InterlockedExchange(&MenuShown, menu ? 1 : 0);
		bool esc = in.Focused && Held(VK_ESCAPE);
		if (esc && menu) in.Keys |= OPS_KEY_BACK;			// Esc closes the menu
		else if (esc && !esc_was && !mouse_free) { mouse_free = true; toggles[OPS_TOGGLE_MOUSE]++; in.Toggles[OPS_TOGGLE_MOUSE] = toggles[OPS_TOGGLE_MOUSE]; }
		esc_was = esc;

		if (in.Focused) {
			if (Held('W')) in.Keys |= OPS_KEY_UP;
			if (Held('A')) in.Keys |= OPS_KEY_LEFT;
			if (Held('S')) in.Keys |= OPS_KEY_DOWN;
			if (Held('D')) in.Keys |= OPS_KEY_RIGHT;
			if (Down(VK_SHIFT)) in.Keys |= OPS_KEY_RUN;
			if (mouse_free && flowing && (in.Keys & (OPS_KEY_UP | OPS_KEY_LEFT | OPS_KEY_DOWN | OPS_KEY_RIGHT))) {
				mouse_free = false;
				toggles[OPS_TOGGLE_MOUSE]++;
				in.Toggles[OPS_TOGGLE_MOUSE] = toggles[OPS_TOGGLE_MOUSE];
			}
		}
		in.MouseFree = mouse_free;

		bool in_strip = have_cursor && at.x >= g.left + (g.right - g.left) * FIELD_RIGHT / 100 && at.x < g.right && at.y >= g.top + (g.bottom - g.top) * FIELD_TOP / 100 && at.y < g.bottom;
		bool capture = live && flowing && usable && in.Focused && !mouse_free;
		Sidebar_Watch(in_strip && capture && !menu, flowing, v.MapClicks, now);
		InterlockedExchange(&TakeKeys, capture ? 1 : 0);
		Place(Capture, capture, usable ? Field_Rect(g) : g, focused);
		// Whatever covers the cursor over the battlefield (the game raising a window of its own, say after a ride lands)
		// takes the crosshair away: put the capture window back on top, and the crosshair back on the cursor.
		if (capture && have_cursor && focused) {
			RECT field = Field_Rect(g);
			if (PtInRect(&field, at)) {
				HWND under = WindowFromPoint(at);
				if (under != Capture && !Ours(under)) SetWindowPos(Capture, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
				else if (under == Capture && Crosshair != NULL && GetCursor() != Crosshair) SetCursor(Crosshair);
			}
		}
		// Buttons count only over the capture window: never over the sidebar, menus or other programs.
		if (capture && have_cursor && WindowFromPoint(at) == Capture) {
			bool swap = GetSystemMetrics(SM_SWAPBUTTON) != 0;
			if (Down(swap ? VK_RBUTTON : VK_LBUTTON)) in.Keys |= OPS_KEY_FIRE;
			if (Down(swap ? VK_LBUTTON : VK_RBUTTON)) in.Keys |= OPS_KEY_GRENADE;
		}
		if (in.Focused && !mouse_free) {
			if (Held('G')) in.Keys |= OPS_KEY_GRENADE;
			if (Held('1')) in.Keys |= OPS_KEY_WEAPON1;
			if (Held('2')) in.Keys |= OPS_KEY_WEAPON2;
			if (Held('3')) in.Keys |= OPS_KEY_WEAPON3;
			if (Held('4')) in.Keys |= OPS_KEY_WEAPON4;
			if (Held('Q')) in.Keys |= OPS_KEY_NEXT_WEAPON;
			if (Held('E')) in.Keys |= OPS_KEY_USE;
			if (Held('T')) in.Keys |= OPS_KEY_SUPPORT;
			if (Held('H')) in.Keys |= OPS_KEY_HITLIST;
			if (Held('C')) in.Keys |= OPS_KEY_PRONE;
			if (Held('F')) in.Keys |= OPS_KEY_FLARE;
			for (int d = 1; d <= 8; d++) if (Held('0' + d)) in.Digits |= 1 << d;
			if (menu && Held(VK_RETURN)) in.Digits |= 1 << 1;		// Enter picks the first row
		}
		// While firing, tap the game with a click at the cursor every 100 ms: the game works out where on the map that
		// is and tells the mod, which swallows the click. No button is held in the game, so no selection box.
		// Between shots a click now and then keeps the aim ready, so the first shot of a burst is as true as the rest.
		bool shooting = (in.Keys & (OPS_KEY_FIRE | OPS_KEY_GRENADE)) != 0;
		if (capture && have_cursor && !menu && (shooting || WindowFromPoint(at) == Capture) && now - last_click >= (shooting ? 100u : 120u) && !(in_strip && StripAsked != 0)) {
			last_click = LastPost = now;
			if (in_strip) { StripAsked = now; StripCount = v.MapClicks; }
			clicked.x = in.CursorX; clicked.y = in.CursorY;
			// The game window may scale for the screen's DPI differently from this thread: read the cursor in its terms.
			POINT c = at;
			typedef void * (WINAPI * GetWinDpi)(HWND);
			static GetWinDpi win_dpi = (GetWinDpi)GetProcAddress(GetModuleHandleA("user32.dll"), "GetWindowDpiAwarenessContext");
			void * old = (set != NULL && win_dpi != NULL) ? set(win_dpi(Game)) : NULL;
			GetCursorPos(&c);
			ScreenToClient(Game, &c);
			if (old != NULL) set(old);
			LPARAM pos = MAKELPARAM(c.x, c.y);
			PostMessageA(Game, WM_MOUSEMOVE, 0, pos);
			PostMessageA(Game, WM_LBUTTONDOWN, MK_LBUTTON, pos);
			PostMessageA(Game, WM_LBUTTONUP, 0, pos);
		}

		EnterCriticalSection(&Lock);
		in.ClickX = clicked.x; in.ClickY = clicked.y;
		in.MenuClick = MenuClick;
		in.MenuClicks = MenuClicks;
		in.MarketClick = MarketClick;
		in.MarketClicks = MarketClicks;
		Latest = in;
		LeaveCriticalSection(&Lock);
		Place(Panel, live && usable, usable ? Panel_Rect(g) : g, focused);
		Place(Bar, live && usable, usable ? Bar_Rect(g) : g, focused);
		Place(Hint, live && usable && v.Prompt[0], usable ? Hint_Rect(g) : g, focused);
		RECT goals = usable ? Goals_Rect(g, v.ObjectiveCount) : g, trade = usable ? Trade_Rect(g, v) : g, both;
		bool trading = live && usable && v.MarketCount > 0 && !menu;
		Place(Trade, trading, trade, focused);
		Place(Goals, live && usable && v.ObjectiveCount > 0 && !(trading && IntersectRect(&both, &goals, &trade)), goals, focused);		// the graph, open, takes the contracts' place
		Place(Compass, live && usable && v.Heading >= 0 && !menu, usable ? Compass_Rect(g) : g, focused);
		Place(Choice, menu && usable, usable ? Choice_Rect(g, v) : g, focused);
		if (memcmp(&drawn, &v, sizeof(v)) != 0) {
			drawn = v;
			InvalidateRect(Panel, NULL, FALSE); InvalidateRect(Bar, NULL, FALSE);
			InvalidateRect(Hint, NULL, FALSE); InvalidateRect(Goals, NULL, FALSE); InvalidateRect(Choice, NULL, FALSE); InvalidateRect(Compass, NULL, FALSE); InvalidateRect(Trade, NULL, FALSE);
		}
		MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
	}
}

/* ---------------------------------------------------------------- interface */
extern "C" __declspec(dllexport) int __cdecl Ops_Start(void)
{
	if (InterlockedCompareExchange(&Running, 1, 0) == 0) {
		HMODULE self = NULL;
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&Ops_Start, &self);
		HANDLE t = CreateThread(NULL, 0, Thread, self, 0, NULL);
		if (t == NULL) { InterlockedExchange(&Running, 0); return 0; }
		CloseHandle(t);
	}
	return 1;
}

extern "C" __declspec(dllexport) void __cdecl Ops_Update(const OpsView * view)
{
	if (view == NULL || view->Size != sizeof(OpsView)) return;
	EnterCriticalSection(&Lock);
	View = *view;
	LastUpdate = GetTickCount();
	Ended = false;
	LeaveCriticalSection(&Lock);
}

extern "C" __declspec(dllexport) int __cdecl Ops_Input(OpsInput * input)
{
	if (input == NULL || input->Size != sizeof(OpsInput)) return 0;
	EnterCriticalSection(&Lock);
	*input = Latest;
	LeaveCriticalSection(&Lock);
	return 1;
}

extern "C" __declspec(dllexport) void __cdecl Ops_End(int ended)
{
	EnterCriticalSection(&Lock);
	Ended = ended != 0;
	if (Ended) LastUpdate = 0;
	LeaveCriticalSection(&Lock);
}

extern "C" __declspec(dllexport) int __cdecl Ops_Alive(void)
{
	return Running && Game != NULL && IsWindow(Game);
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH) InitializeCriticalSection(&Lock);
	return TRUE;
}
