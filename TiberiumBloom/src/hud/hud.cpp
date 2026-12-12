/*
** BloomHud.dll -- overlay for Tiberium Bloom, adapted from the Antpocalypse overlay.
**
** The game client has no hook for custom panels, so this draws two borderless layered windows over the game window:
** a click-through status strip left of the minimap, and the upgrade cards in the middle of the screen. It never reads
** the game's memory. With the game in front the windows are topmost; otherwise they sit directly above the game window, so
** they never cover another program.
**
** Once loaded it stays loaded: RedAlert.dll can come and go between matches without this thread losing its code.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include "hud_api.h"

static CRITICAL_SECTION Lock;
static HudView View;				// guarded by Lock
static DWORD LastUpdate;
static int PickSerial, PickIndex = -1;
static bool PowerPressed;
static bool Ended;			// told the match is over: stay hidden until a new one starts
static volatile LONG Running;
static HWND Strip, Panel, Tip, Banner, Shop, Market, Game;
static int ShopHover = -1, MarketHover = -1, ShopPicked = -1;		// ShopPicked: the HUD_ code of a shop or market click
static std::string ArtDir;
static std::map<std::string, HBITMAP> Art;		// overlay thread only
static int Hover = -1, TipBuff = -1, ShownSerial;
static DWORD ShownAt;
static bool Ready;						// the offer has been up long enough to accept a choice
static int Pressed = -1;				// card the mouse button went down on, once ready
static const DWORD INPUT_DELAY = 1000;	// ms that a new offer ignores clicks and keys, so it is not picked by accident
static const COLORREF KEY = RGB(1, 0, 1);

// Tiberian Dawn scheme: dark field-green metal, Tiberium-green trim, amber headings.
static const COLORREF STEEL = RGB(10, 18, 12), STEEL2 = RGB(22, 36, 25), TRIM = RGB(54, 138, 40), BRIGHT = RGB(150, 232, 70), ALERT = RGB(232, 76, 52);
static const COLORREF GOLD = RGB(236, 196, 72), TEXT = RGB(208, 228, 200), DIM = RGB(128, 156, 122), AMBER = RGB(214, 170, 52);
static const COLORREF RarityColor[7] = {RGB(150, 150, 150), RGB(70, 140, 230), RGB(236, 160, 30), RGB(180, 60, 200), RGB(40, 200, 190), RGB(214, 170, 52), RGB(80, 76, 74)};	// start choices in amber
static const char * const RarityName[7] = {"COMMON", "RARE", "LEGENDARY", "CURSE", "COMBO", "", "LOCKED"};
static int Rank(int rarity) { return rarity >= 0 && rarity < 7 ? rarity : 0; }

// Short trace of why the overlay showed or hid, in %APPDATA%/TiberiumBloom/hud.log. Starts fresh with each game session.
static void Log(const char * text)
{
	static int lines = 0;
	char path[MAX_PATH];
	const char * base = getenv("APPDATA");
	if (base == NULL || strlen(base) + 40 > sizeof(path) || lines > 500) return;
	sprintf(path, "%s/TiberiumBloom", base);
	CreateDirectoryA(path, NULL);
	strcat(path, "/hud.log");
	FILE * f = fopen(path, lines++ == 0 ? "w" : "a");
	if (f == NULL) return;
	SYSTEMTIME t;
	GetLocalTime(&t);
	fprintf(f, "%02d:%02d:%02d.%03d %s%c", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, text, 10);
	fclose(f);
}

/* ---------------------------------------------------------------- drawing helpers */
static void Fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
	RECT r = {x, y, x + w, y + h};
	HBRUSH b = CreateSolidBrush(c);
	FillRect(dc, &r, b);
	DeleteObject(b);
}

static void Frame_Box(HDC dc, int x, int y, int w, int h, int t, COLORREF c)
{
	Fill(dc, x, y, w, t, c);
	Fill(dc, x, y + h - t, w, t, c);
	Fill(dc, x, y, t, h, c);
	Fill(dc, x + w - t, y, t, h, c);
}

static int Text(HDC dc, const char * s, int x, int y, int w, int h, int size, COLORREF c, UINT flags, int weight = FW_SEMIBOLD)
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

static void Icon(HDC dc, const char * asset, int x, int y, int w, int h)
{
	std::string key = asset;
	if (Art.find(key) == Art.end()) {
		std::string path = ArtDir + "\\" + key + ".BMP";
		Art[key] = (HBITMAP)LoadImageA(NULL, path.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
	}
	HBITMAP bmp = Art[key];
	if (bmp == NULL) {
		Fill(dc, x, y, w, h, STEEL2);
		Text(dc, asset[0] ? asset + 3 : "?", x, y, w, h, h / 4, DIM, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		return;
	}
	BITMAP info;
	GetObjectA(bmp, sizeof(info), &info);
	HDC mem = CreateCompatibleDC(dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	SetStretchBltMode(dc, HALFTONE);
	SetBrushOrgEx(dc, 0, 0, NULL);
	StretchBlt(dc, x, y, w, h, mem, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
	SelectObject(mem, old);
	DeleteDC(mem);
}

/* ---------------------------------------------------------------- layout, from the game window's height */
struct Layout { int W, H, Unit; RECT StripRect, PanelRect, BannerRect, ShopRect, MarketRect, Cards[4], Banish[4], Reroll, Close, Buffs[40], Shop[3], MarketHead, Buy[5], Sell[5], SellAll[5], GraphBtn, Chips[5]; };	// the ...Rect ones are on screen, the rest relative to their window

static int Strip_Rows(const HudView & v) { return (v.WaveNote[0] != 0) + (v.Objective[0] != 0) + (v.Curse[0] != 0) + (v.Field[0] != 0) + (v.NestLine[0] != 0) + (v.Banked[0] != 0) + 1; }	// 1 = the power line

// A page of text with one button (the run summary, the mission objective) instead of cards.
static bool Page(const HudView & v) { return v.SummaryActive || v.BriefingActive; }

static Layout Make_Layout(int w, int h, const HudView & v)
{
	Layout l;
	memset(&l, 0, sizeof(l));
	l.W = w; l.H = h;
	int u = l.Unit = h / 100 > 0 ? h / 100 : 1;

	// The game's sidebar is 0.402 of the window height wide. Never let the strip leave the window.
	int sidebar = h * 402 / 1000;
	int sw = 34 * u;
	int rows = (v.BuffCount + 5) / 6;
	int sh = 9 * u + 3 * u * Strip_Rows(v) + (rows ? u + rows * 5 * u : 0);
	int sx = w - sidebar - sw - u;
	if (sx < 0) sx = 0;
	SetRect(&l.StripRect, sx, u, sx + sw, u + sh);

	int cell = (sw - 3 * u) / 6, iw = cell - u / 2, ih = iw * 3 / 4;
	int by = 8 * u + u / 2 + 3 * u * Strip_Rows(v);
	for (int i = 0; i < v.BuffCount && i < 40; i++) {
		int x = u + u / 2 + (i % 6) * cell, y = by + (i / 6) * 5 * u;
		SetRect(&l.Buffs[i], x, y, x + iw, y + ih);
	}

	int n = v.CardCount > 0 ? v.CardCount : 3;
	int cw = 28 * u, gap = 2 * u, ch = 44 * u;
	bool buttons = v.RerollCost > 0 || v.BanishCost > 0;
	int pw = n * cw + (n + 1) * gap, ph = ch + 13 * u + (buttons ? 8 * u : 0);
	if (v.SummaryActive) { pw = 92 * u; ph = 72 * u; }
	if (v.BriefingActive) { pw = 92 * u; ph = 22 * u + (v.LineCount < 8 ? v.LineCount : 8) * 7 * u / 2; }
	int area = w - sidebar;
	if (pw > area && !Page(v)) { cw = (area - (n + 1) * gap) / n; pw = n * cw + (n + 1) * gap; }
	if (pw > area) pw = area;
	int px = (area - pw) / 2, py = (h - ph) / 2;
	// Never cover the strip: move aside if there is room, otherwise below it.
	if (py < l.StripRect.bottom + u && px + pw > l.StripRect.left) {
		if (l.StripRect.left - u - pw >= 0) px = l.StripRect.left - u - pw;
		else py = l.StripRect.bottom + u;
	}
	if (py + ph > h - u) py = h - ph - u > 0 ? h - ph - u : 0;
	SetRect(&l.PanelRect, px, py, px + pw, py + ph);
	for (int i = 0; i < n && i < 4; i++) {
		int x = gap + i * (cw + gap);
		SetRect(&l.Cards[i], x, 8 * u, x + cw, 8 * u + ch);
		if (v.BanishCost > 0) SetRect(&l.Banish[i], x, 8 * u + ch + u, x + cw, 8 * u + ch + 4 * u);
	}
	if (v.RerollCost > 0) SetRect(&l.Reroll, pw / 2 - 16 * u, 8 * u + ch + 5 * u, pw / 2 + 16 * u, 8 * u + ch + 8 * u + u / 2);
	if (Page(v)) SetRect(&l.Close, pw / 2 - 12 * u, ph - 7 * u, pw / 2 + 12 * u, ph - 3 * u);

	// The building shop sits under the strip while a refinery or silo is selected.
	if (v.ShopTitle[0]) {
		int shh = 7 * u + v.ShopCount * 9 * u / 2 + u;
		SetRect(&l.ShopRect, l.StripRect.left, l.StripRect.bottom + u, l.StripRect.right, l.StripRect.bottom + u + shh);
		for (int i = 0; i < v.ShopCount && i < 3; i++) SetRect(&l.Shop[i], u, 7 * u + i * 9 * u / 2, sw - u, 7 * u + i * 9 * u / 2 + 4 * u);
	}
	// The market sits at the left edge, under the game's own message lines in the top left. Only its title bar until opened.
	if (v.MarketCount > 0) {
		int n = v.MarketCount < 5 ? v.MarketCount : 5;
		int mw = 80 * u, top = 13 * u;
		int mh = v.MarketOpen ? 11 * u + n * 4 * u + 8 * u + (v.GraphOpen ? 28 * u : 0) : 4 * u;
		int mx = u;
		SetRect(&l.MarketRect, mx, top, mx + mw, top + mh);
		SetRect(&l.MarketHead, 0, 0, mw, 4 * u);
		for (int i = 0; i < n && v.MarketOpen; i++) {
			int y = 11 * u + i * 4 * u;
			SetRect(&l.Buy[i], mw - 24 * u, y + u / 3, mw - 18 * u - u / 3, y + 4 * u - u / 3);
			SetRect(&l.Sell[i], mw - 18 * u, y + u / 3, mw - 12 * u - u / 3, y + 4 * u - u / 3);
			SetRect(&l.SellAll[i], mw - 12 * u, y + u / 3, mw - u - u / 3, y + 4 * u - u / 3);
		}
		int fy = 11 * u + n * 4 * u + 4 * u;			// the footer line under the totals
		if (v.MarketOpen) SetRect(&l.GraphBtn, mw - 16 * u, fy + u / 3, mw - u - u / 3, fy + 4 * u - u / 3);
		int cw = (mw - 3 * u) / 5;
		for (int i = 0; i < n && v.MarketOpen && v.GraphOpen; i++) SetRect(&l.Chips[i], u + u / 2 + i * cw, fy + 4 * u + u / 2, u + u / 2 + (i + 1) * cw - u / 2, fy + 8 * u);
	}
	int bw = 60 * u < area ? 60 * u : area;
	SetRect(&l.BannerRect, (area - bw) / 2, u, (area + bw) / 2, u + 7 * u);
	if (l.BannerRect.right > l.StripRect.left - u) OffsetRect(&l.BannerRect, l.StripRect.left - u - l.BannerRect.right, 0);
	return l;
}

static void Draw_Strip(HDC dc, const Layout & l, const HudView & v)
{
	int w = l.StripRect.right - l.StripRect.left, h = l.StripRect.bottom - l.StripRect.top, u = l.Unit;
	char s[96];
	Fill(dc, 0, 0, w, h, STEEL);
	Frame_Box(dc, 0, 0, w, h, max(2, u / 4), TRIM);
	int x = u + u / 2, y = u, inner = w - 3 * u;

	sprintf(s, v.Wave > 0 ? "BLOOM %d" : "PREPARE", v.Wave);
	Text(dc, s, x, y, inner, 3 * u, u * 5 / 2, GOLD, DT_LEFT | DT_SINGLELINE, FW_BOLD);
	if (v.Countdown >= 0) sprintf(s, "Next bloom %d:%02d", v.Countdown / 60, v.Countdown % 60);
	else if (v.Wave > 0) sprintf(s, "Visceroids %d", v.Ants);
	else s[0] = 0;					// the start choices: nothing to count yet
	Text(dc, s, x, y, inner, 3 * u, u * 2, TEXT, DT_RIGHT | DT_SINGLELINE);
	y += 7 * u / 2;

	int need = v.XPNeeded > 0 ? v.XPNeeded : 1;
	Fill(dc, x, y, inner, 5 * u / 2, RGB(8, 8, 8));
	Fill(dc, x, y, (int)((double)inner * min(v.XP, need) / need), 5 * u / 2, AMBER);
	Frame_Box(dc, x, y, inner, 5 * u / 2, 1, DIM);
	sprintf(s, "LEVEL %d", v.Level);
	Text(dc, s, x + u, y, inner, 5 * u / 2, u * 17 / 10, TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	sprintf(s, "%d / %d XP", v.XP, v.XPNeeded);
	Text(dc, s, x, y, inner - u, 5 * u / 2, u * 17 / 10, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	y += 7 * u / 2;

	if (v.WaveNote[0]) { Text(dc, v.WaveNote, x, y, inner, 3 * u, u * 2, GOLD, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS); y += 3 * u; }
	if (v.PowerSeconds == 0) sprintf(s, "%s ready: press `", v.PowerName);
	else if (v.PowerSeconds > 0) sprintf(s, "%s in %ds", v.PowerName, v.PowerSeconds);
	else sprintf(s, "Commander returning");
	Text(dc, s, x, y, inner, 3 * u, u * 2, v.PowerSeconds == 0 ? BRIGHT : DIM, DT_LEFT | DT_SINGLELINE);
	y += 3 * u;
	if (v.Field[0]) { Text(dc, v.Field, x, y, inner, 3 * u, u * 2, TEXT, DT_LEFT | DT_SINGLELINE); y += 3 * u; }
	if (v.NestLine[0]) { Text(dc, v.NestLine, x, y, inner, 3 * u, u * 2, RGB(236, 140, 60), DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS); y += 3 * u; }
	if (v.Banked[0]) { Text(dc, v.Banked, x, y, inner, 3 * u, u * 9 / 5, TEXT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS); y += 3 * u; }
	if (v.Objective[0]) { Text(dc, v.Objective, x, y, inner, 3 * u, u * 2, ALERT, DT_LEFT | DT_SINGLELINE); y += 3 * u; }
	if (v.Curse[0]) { Text(dc, v.Curse, x, y, inner, 3 * u, u * 2, RarityColor[3], DT_LEFT | DT_SINGLELINE); y += 3 * u; }

	for (int i = 0; i < v.BuffCount && i < 40; i++) {
		const RECT & r = l.Buffs[i];
		int bx = r.left, by = r.top, iw = r.right - r.left, ih = r.bottom - r.top;
		Icon(dc, v.Buffs[i].Asset, bx, by, iw, ih);
		Frame_Box(dc, bx, by, iw, ih, 1, DIM);
		if (v.Buffs[i].Stacks > 1) {
			sprintf(s, "x%d", v.Buffs[i].Stacks);
			Fill(dc, bx + iw - 5 * u / 2, by + ih - 7 * u / 4, 5 * u / 2, 7 * u / 4, STEEL);
			Text(dc, s, bx + iw - 5 * u / 2, by + ih - 7 * u / 4, 5 * u / 2, 7 * u / 4, u * 3 / 2, GOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
	}
}

// Tooltip for an owned upgrade. Returns its height; pass NULL to measure only.
static int Draw_Tip(HDC out, const Layout & l, const HudBuff & b, int w)
{
	int u = l.Unit, pad = u + u / 2, inner = w - 2 * pad;
	HDC dc = out != NULL ? out : CreateCompatibleDC(NULL);
	int rare = Rank(b.Rarity);
	char s[96];
	int y = pad + 3 * u + u / 2;
	int effect = Text(dc, b.Effect, 0, 0, inner, 100, u * 9 / 5, AMBER, DT_LEFT | DT_WORDBREAK | DT_CALCRECT);
	int desc = Text(dc, b.Desc, 0, 0, inner, 100, u * 17 / 10, TEXT, DT_LEFT | DT_WORDBREAK | DT_CALCRECT, FW_NORMAL);
	int h = y + effect + u / 2 + desc + pad;
	if (out != NULL) {
		Fill(dc, 0, 0, w, h, STEEL);
		Frame_Box(dc, 0, 0, w, h, max(2, u / 4), RarityColor[rare]);
		if (b.Stacks > 1) sprintf(s, "%s x%d", b.Name, b.Stacks); else sprintf(s, "%s", b.Name);
		Text(dc, s, pad, pad, inner, 3 * u, u * 23 / 10, GOLD, DT_LEFT | DT_SINGLELINE, FW_BOLD);
		Text(dc, b.Effect, pad, y, inner, effect, u * 9 / 5, AMBER, DT_LEFT | DT_WORDBREAK);
		Text(dc, b.Desc, pad, y + effect + u / 2, inner, desc, u * 17 / 10, TEXT, DT_LEFT | DT_WORDBREAK, FW_NORMAL);
	} else {
		DeleteDC(dc);
	}
	return h;
}

// Tooltips 0-39 are the owned upgrades; 100-102 the lines of the building shop.
enum { TIP_SHOP = 100 };
static const HudBuff * Tip_Buff(const HudView & v, int tip)
{
	if (tip >= 0 && tip < v.BuffCount && tip < 40) return &v.Buffs[tip];
	if (tip >= TIP_SHOP && tip < TIP_SHOP + 3 && tip - TIP_SHOP < v.ShopCount && v.ShopTips[tip - TIP_SHOP].Name[0]) return &v.ShopTips[tip - TIP_SHOP];
	return NULL;
}

// Left of the strip and level with the hovered icon, so it hides none of the icons. Below the icon if there is no room.
// A shop line's tip goes left of the shop.
static RECT Tip_Rect(const Layout & l, const HudView & v, int buff)
{
	int u = l.Unit, w = 32 * u, h = Draw_Tip(NULL, l, *Tip_Buff(v, buff), w);
	if (buff >= TIP_SHOP) {
		const RECT & line = l.Shop[buff - TIP_SHOP];
		int x = l.ShopRect.left - w - u / 2, y = l.ShopRect.top + line.top;
		if (x < 0) { x = l.ShopRect.left; y = l.ShopRect.bottom + u / 2; }
		if (y + h > l.H) y = max(0, l.H - h);
		RECT r = {x, y, x + w, y + h};
		return r;
	}
	int x = l.StripRect.left - w - u / 2, y = l.StripRect.top + l.Buffs[buff].top;
	if (x < 0) {
		x = max(0, (int)l.StripRect.right - w);
		y = l.StripRect.top + l.Buffs[buff].bottom + u / 2;
	}
	if (y + h > l.H) y = max(0, l.H - h);
	RECT r = {x, y, x + w, y + h};
	return r;
}

static void Button(HDC dc, const RECT & r, const char * label, int u, bool enabled, bool hot)
{
	int w = r.right - r.left, h = r.bottom - r.top;
	Fill(dc, r.left, r.top, w, h, enabled && hot ? RGB(36, 84, 30) : RGB(16, 40, 18));
	Frame_Box(dc, r.left, r.top, w, h, 1, enabled ? (hot ? BRIGHT : TRIM) : RGB(46, 64, 46));
	Text(dc, label, r.left, r.top, w, h, u * 17 / 10, enabled ? (hot ? GOLD : TEXT) : RGB(96, 112, 94), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void Draw_Shop(HDC dc, const Layout & l, const HudView & v, int hover)
{
	int w = l.ShopRect.right - l.ShopRect.left, h = l.ShopRect.bottom - l.ShopRect.top, u = l.Unit;
	char s[128];
	Fill(dc, 0, 0, w, h, STEEL);
	Frame_Box(dc, 0, 0, w, h, max(2, u / 4), TRIM);
	Text(dc, v.ShopTitle, u + u / 2, u / 2, w - 3 * u, 3 * u, u * 2, GOLD, DT_LEFT | DT_SINGLELINE, FW_BOLD);
	Text(dc, v.ShopNote, u + u / 2, 3 * u, w - 3 * u, 3 * u, u * 8 / 5, TEXT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
	for (int i = 0; i < v.ShopCount && i < 3; i++) {
		const RECT & line = l.Shop[i];
		if (v.ShopCost[i] == 0) {			// information, such as the upgrade already fitted
			Text(dc, v.ShopItem[i], line.left + u, line.top, line.right - line.left - 2 * u, line.bottom - line.top, u * 17 / 10, i == 0 ? BRIGHT : TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			continue;
		}
		sprintf(s, "$%d  %s", v.ShopCost[i], v.ShopItem[i]);
		bool afford = v.Credits >= v.ShopCost[i];
		const RECT & r = l.Shop[i];
		int bw = r.right - r.left, bh = r.bottom - r.top;
		Fill(dc, r.left, r.top, bw, bh, afford && hover == i ? RGB(36, 84, 30) : RGB(16, 40, 18));
		Frame_Box(dc, r.left, r.top, bw, bh, 1, afford ? (hover == i ? BRIGHT : TRIM) : RGB(46, 64, 46));
		Text(dc, s, r.left + u, r.top, bw - 2 * u, bh, u * 3 / 2, afford ? (hover == i ? GOLD : TEXT) : RGB(96, 112, 94), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
}

static char * Money(char * out, long n, bool sign = false);

// One colour per company, for the graph's lines and filter buttons.
static const COLORREF StockColor[5] = {RGB(110, 225, 90), RGB(245, 145, 45), RGB(80, 200, 235), RGB(235, 205, 80), RGB(230, 105, 205)};

// Price lines for the companies switched on, oldest on the left. Each filter button switches one company.
static void Draw_Graph(HDC dc, const Layout & l, const HudView & v, int hover, int top)
{
	int w = l.MarketRect.right - l.MarketRect.left, u = l.Unit, n = v.MarketCount < 5 ? v.MarketCount : 5;
	char s[48];
	for (int i = 0; i < n; i++) {
		const RECT & c = l.Chips[i];
		bool on = (v.GraphMask >> i & 1) != 0;
		Fill(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, hover == HUD_GRAPH_STOCK + i ? STEEL2 : RGB(16, 40, 18));
		Frame_Box(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, 1, on ? StockColor[i] : RGB(46, 64, 46));
		Fill(dc, c.left + u, c.top + u, u + u / 2, c.bottom - c.top - 2 * u, on ? StockColor[i] : RGB(46, 64, 46));
		Text(dc, v.Stocks[i].Name, c.left + 3 * u, c.top, c.right - c.left - 3 * u - u / 2, c.bottom - c.top, u * 3 / 2, on ? TEXT : RGB(96, 112, 94), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	// The plot, with room on the left for the price scale and underneath for the time.
	int px = u + 8 * u, py = top + 5 * u, pw = w - px - 2 * u, ph = 18 * u;
	Fill(dc, px, py, pw, ph, RGB(10, 26, 12));
	Frame_Box(dc, px, py, pw, ph, 1, RGB(46, 64, 46));
	int count = v.GraphCount < 60 ? v.GraphCount : 60;
	long lo = 0x7FFFFFFF, hi = 0;
	for (int i = 0; i < n; i++) if (v.GraphMask >> i & 1) for (int k = 0; k < count; k++) { lo = min(lo, (long)v.Graph[i][k]); hi = max(hi, (long)v.Graph[i][k]); }
	if (count < 2 || hi <= 0) {
		Text(dc, count < 2 ? "Prices are drawn as they come in." : "Pick a company to draw.", px, py, pw, ph, u * 8 / 5, DIM, DT_CENTER | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
		return;
	}
	long pad = max(10L, (hi - lo) / 10);
	lo = max(0L, lo - pad); hi += pad;
	for (int g = 0; g <= 2; g++) {				// three guide lines with their prices
		int y = py + ph * g / 2;
		if (g == 1) Fill(dc, px + 1, y, pw - 2, 1, RGB(30, 52, 32));
		Text(dc, Money(s, hi - (hi - lo) * g / 2), u / 2, y - 2 * u, px - u, 4 * u, u * 13 / 10, DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	}
	int minutes = (count - 1) * v.GraphSeconds / 60;
	if (minutes > 0) sprintf(s, "%d min ago", minutes); else sprintf(s, "%d s ago", (count - 1) * v.GraphSeconds);
	Text(dc, s, px, py + ph, 20 * u, 3 * u, u * 13 / 10, DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	Text(dc, "now", px + pw - 10 * u, py + ph, 10 * u, 3 * u, u * 13 / 10, DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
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

static void Draw_Market(HDC dc, const Layout & l, const HudView & v, int hover)
{
	int w = l.MarketRect.right - l.MarketRect.left, h = l.MarketRect.bottom - l.MarketRect.top, u = l.Unit;
	char s[128];
	Fill(dc, 0, 0, w, h, STEEL);
	Frame_Box(dc, 0, 0, w, h, max(2, u / 4), TRIM);
	if (hover == HUD_MARKET) Fill(dc, max(2, u / 4), max(2, u / 4), w - 2 * max(2, u / 4), 4 * u - 2 * max(2, u / 4), STEEL2);
	Text(dc, v.MarketOpen ? "STOCK MARKET  -" : "STOCK MARKET  +", u + u / 2, 0, 24 * u, 4 * u, u * 2, hover == HUD_MARKET ? BRIGHT : GOLD, DT_LEFT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	char m1[32];
	sprintf(s, "Banked profit %s", Money(m1, v.MarketProfit));
	Text(dc, s, 26 * u, 0, w - 27 * u - u / 2, 4 * u, u * 17 / 10, v.MarketProfit < 0 ? ALERT : v.MarketProfit > 0 ? BRIGHT : TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	if (!v.MarketOpen) return;
	Text(dc, v.MarketNews, u + u / 2, 4 * u, w - 3 * u, 4 * u, u * 3 / 2, AMBER, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS, FW_NORMAL);
	int n = v.MarketCount < 5 ? v.MarketCount : 5;
	// Columns: name, price, change, held, average paid, worth now, gain or loss.
	static const int colx[7] = {0, 12, 19, 24, 29, 36, 45}, colw[7] = {0, 7, 5, 5, 7, 9, 9};
	static const char * const head[7] = {"", "Price", "Bloom", "Held", "Avg paid", "Worth", "Gain"};
	for (int c = 1; c < 7; c++) Text(dc, head[c], colx[c] * u, 8 * u, colw[c] * u, 3 * u, u * 13 / 10, DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_NORMAL);
	long worth = 0, paid = 0;
	for (int i = 0; i < n; i++) {
		const HudStock & st = v.Stocks[i];
		int y = 11 * u + i * 4 * u;
		long value = (long)st.Price * st.Held, gain = value - st.Paid;
		worth += value; paid += st.Paid;
		if (i % 2 == 0) Fill(dc, u / 2, y, w - u, 4 * u, STEEL2);
		Text(dc, st.Name, u + u / 2, y, 11 * u, 4 * u, u * 17 / 10, TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		Text(dc, Money(m1, st.Price), colx[1] * u, y, colw[1] * u, 4 * u, u * 17 / 10, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		sprintf(s, "%+d%%", st.Change);
		Text(dc, s, colx[2] * u, y, colw[2] * u, 4 * u, u * 3 / 2, st.Change > 0 ? BRIGHT : st.Change < 0 ? ALERT : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		sprintf(s, "%d", st.Held);
		Text(dc, s, colx[3] * u, y, colw[3] * u, 4 * u, u * 3 / 2, st.Held ? GOLD : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		if (st.Held > 0) {
			Text(dc, Money(m1, st.Paid / st.Held), colx[4] * u, y, colw[4] * u, 4 * u, u * 3 / 2, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
			Text(dc, Money(m1, value), colx[5] * u, y, colw[5] * u, 4 * u, u * 3 / 2, GOLD, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
			Text(dc, Money(m1, gain, true), colx[6] * u, y, colw[6] * u, 4 * u, u * 3 / 2, gain > 0 ? BRIGHT : gain < 0 ? ALERT : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		}
		long cost = (long)st.Price * v.MarketLot;
		cost += cost * v.MarketFee / 100 > 0 ? cost * v.MarketFee / 100 : 1;
		Button(dc, l.Buy[i], "Buy", u, v.Credits >= cost && st.Held + v.MarketLot <= v.MarketCap, hover == HUD_BUY + i);
		Button(dc, l.Sell[i], "Sell", u, st.Held >= v.MarketLot, hover == HUD_SELL + i);
		Button(dc, l.SellAll[i], "SELL ALL", u, st.Held >= v.MarketLot, hover == HUD_SELL_ALL + i);
	}
	// Totals for the whole portfolio.
	int ty = 11 * u + n * 4 * u;
	Fill(dc, u / 2, ty, w - u, 1, TRIM);
	char m2[32], m3[32];
	Text(dc, "Portfolio", u + u / 2, ty, 11 * u, 4 * u, u * 17 / 10, GOLD, DT_LEFT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	sprintf(s, "Paid %s", Money(m1, paid));
	Text(dc, s, 12 * u, ty, 22 * u, 4 * u, u * 3 / 2, TEXT, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	Text(dc, Money(m2, worth), colx[5] * u, ty, colw[5] * u, 4 * u, u * 3 / 2, GOLD, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	Text(dc, Money(m3, worth - paid, true), colx[6] * u, ty, colw[6] * u, 4 * u, u * 3 / 2, worth - paid > 0 ? BRIGHT : worth - paid < 0 ? ALERT : DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	sprintf(s, "Trades are %d shares, %d%% fee, at most %d of each. Avg paid includes fees.", v.MarketLot, v.MarketFee, v.MarketCap);
	Text(dc, s, u + u / 2, ty + 4 * u, w - 19 * u, 4 * u, u * 3 / 2, DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, FW_NORMAL);
	Button(dc, l.GraphBtn, v.GraphOpen ? "HIDE GRAPH" : "VIEW GRAPH", u, true, hover == HUD_GRAPH);
	if (v.GraphOpen) Draw_Graph(dc, l, v, hover, ty + 8 * u);
}

static void Draw_Summary(HDC dc, const Layout & l, const HudView & v, int hover, bool ready)
{
	int w = l.PanelRect.right - l.PanelRect.left, u = l.Unit, half = w / 2;
	int y = 9 * u;
	for (int i = 0; i < v.LineCount && i < 8; i++, y += 3 * u) Text(dc, v.Lines[i], 3 * u, y, half - 4 * u, 3 * u, u * 2, TEXT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
	y = 9 * u;
	Text(dc, v.BestRank == 1 ? "NEW BEST RUN" : "BEST RUNS", half + u, y, half - 4 * u, 3 * u, u * 11 / 5, GOLD, DT_LEFT | DT_SINGLELINE, FW_BOLD);
	y += 3 * u + u / 2;
	if (v.BestCount == 0) Text(dc, "No scores saved yet", half + u, y, half - 4 * u, 3 * u, u * 2, DIM, DT_LEFT | DT_SINGLELINE);
	for (int i = 0; i < v.BestCount && i < 5; i++, y += 3 * u) Text(dc, v.Best[i], half + u, y, half - 4 * u, 3 * u, u * 2, i + 1 == v.BestRank ? AMBER : TEXT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

	y = 31 * u;
	Text(dc, v.BuffCount > 0 ? "CARDS TAKEN" : "NO CARDS TAKEN", 3 * u, y, w - 6 * u, 3 * u, u * 11 / 5, GOLD, DT_LEFT | DT_SINGLELINE, FW_BOLD);
	y += 4 * u;
	int per = 10, cell = (w - 6 * u) / per, iw = cell - u, ih = iw * 3 / 4;
	for (int i = 0; i < v.BuffCount && i < 40; i++) {
		int x = 3 * u + (i % per) * cell, by = y + (i / per) * (ih + u);
		Icon(dc, v.Buffs[i].Asset, x, by, iw, ih);
		Frame_Box(dc, x, by, iw, ih, 1, RarityColor[Rank(v.Buffs[i].Rarity)]);
		if (v.Buffs[i].Stacks > 1) {
			char s[16];
			sprintf(s, "x%d", v.Buffs[i].Stacks);
			Fill(dc, x + iw - 5 * u / 2, by + ih - 7 * u / 4, 5 * u / 2, 7 * u / 4, STEEL);
			Text(dc, s, x + iw - 5 * u / 2, by + ih - 7 * u / 4, 5 * u / 2, 7 * u / 4, u * 3 / 2, GOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
	}
	Button(dc, l.Close, "Close  [ Enter ]", u, ready, hover == HUD_CLOSE);
}

static void Draw_Briefing(HDC dc, const Layout & l, const HudView & v, int hover, bool ready)
{
	int w = l.PanelRect.right - l.PanelRect.left, h = l.PanelRect.bottom - l.PanelRect.top, u = l.Unit;
	int y = 9 * u;
	for (int i = 0; i < v.LineCount && i < 8; i++, y += 7 * u / 2) Text(dc, v.Lines[i], 4 * u, y, w - 8 * u, 7 * u / 2, u * 5 / 2, TEXT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
	Button(dc, l.Close, "Continue  [ Enter ]", u, ready, hover == HUD_CLOSE);
	Text(dc, "Game paused.", 0, h - 3 * u, w, 5 * u / 2, u * 17 / 10, DIM, DT_CENTER | DT_SINGLELINE);
}

// A bar across the top with an arrow. Up is north: the camera never rotates.
static void Draw_Banner(HDC dc, const Layout & l, const HudView & v)
{
	int w = l.BannerRect.right - l.BannerRect.left, h = l.BannerRect.bottom - l.BannerRect.top, u = l.Unit;
	Fill(dc, 0, 0, w, h, RGB(14, 46, 16));
	Frame_Box(dc, 0, 0, w, h, max(2, u / 4), ALERT);
	static const int dx[8] = {0, 7, 10, 7, 0, -7, -10, -7}, dy[8] = {-10, -7, 0, 7, 10, 7, 0, -7};
	int d = v.AlertDir & 7, cx = 5 * u, cy = h / 2, a = dx[d] * u / 4, b = dy[d] * u / 4;
	POINT arrow[4] = {{cx + a, cy + b}, {cx - a - b * 6 / 10, cy - b + a * 6 / 10}, {cx - a / 2, cy - b / 2}, {cx - a + b * 6 / 10, cy - b - a * 6 / 10}};
	HBRUSH brush = CreateSolidBrush(GOLD);
	HGDIOBJ old = SelectObject(dc, brush), pen = SelectObject(dc, GetStockObject(NULL_PEN));
	Polygon(dc, arrow, 4);
	SelectObject(dc, pen);
	SelectObject(dc, old);
	DeleteObject(brush);
	Text(dc, v.Alert, 10 * u, 0, w - 12 * u, h, u * 5 / 2, GOLD, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, FW_BOLD);
}

static void Draw_Panel(HDC dc, const Layout & l, const HudView & v, int hover, bool ready)
{
	char label[48];
	int w = l.PanelRect.right - l.PanelRect.left, h = l.PanelRect.bottom - l.PanelRect.top, u = l.Unit;
	Fill(dc, 0, 0, w, h, STEEL);
	Frame_Box(dc, 0, 0, w, h, max(3, u / 3), TRIM);
	Frame_Box(dc, u / 2, u / 2, w - u, h - u, 1, RGB(36, 92, 30));
	Fill(dc, u, u, w - 2 * u, 5 * u, RGB(14, 46, 16));
	Text(dc, v.Title, 0, u, w, 5 * u, u * 3, GOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE, FW_BOLD);
	if (v.SummaryActive) {
		Draw_Summary(dc, l, v, hover, ready);
		return;
	}
	if (v.BriefingActive) {
		Draw_Briefing(dc, l, v, hover, ready);
		return;
	}

	for (int i = 0; i < v.CardCount && i < 4; i++) {
		const HudCard & c = v.Cards[i];
		const RECT & r = l.Cards[i];
		int x = r.left, y = r.top, cw = r.right - r.left, ch = r.bottom - r.top;
		int rare = Rank(c.Rarity);
		bool locked = rare == 6;
		bool hot = ready && i == hover && !locked;
		Fill(dc, x, y, cw, ch, hot ? RGB(32, 58, 34) : STEEL2);
		Frame_Box(dc, x, y, cw, ch, hot ? max(3, u / 3) : 2, hot ? BRIGHT : RarityColor[rare]);
		Text(dc, RarityName[rare], x, y + u, cw, 2 * u, u * 3 / 2, RarityColor[rare], DT_CENTER | DT_SINGLELINE);
		int iw = 20 * u, ih = 15 * u;
		if (iw > cw - 4 * u) { iw = cw - 4 * u; ih = iw * 3 / 4; }
		Icon(dc, c.Asset, x + (cw - iw) / 2, y + 4 * u, iw, ih);
		Frame_Box(dc, x + (cw - iw) / 2, y + 4 * u, iw, ih, 1, DIM);
		int ty = y + 4 * u + ih + u;
		Text(dc, c.Name, x + u, ty, cw - 2 * u, 4 * u, u * 5 / 2, locked ? DIM : GOLD, DT_CENTER | DT_SINGLELINE, FW_BOLD);
		ty += 7 * u / 2;
		Text(dc, c.Effect, x + u, ty, cw - 2 * u, 5 * u, u * 19 / 10, locked ? ALERT : AMBER, DT_CENTER | DT_WORDBREAK);
		ty += 5 * u;
		Text(dc, c.Desc, x + 2 * u, ty, cw - 4 * u, y + ch - 4 * u - ty, u * 17 / 10, TEXT, DT_CENTER | DT_WORDBREAK, FW_NORMAL);
		char key[8];
		sprintf(key, "[ %d ]", i + 1);
		Text(dc, key, x, y + ch - 7 * u / 2, cw, 3 * u, u * 2, hot ? GOLD : (ready ? DIM : RGB(70, 88, 68)), DT_CENTER | DT_SINGLELINE);
		if (v.BanishCost > 0) {
			sprintf(label, "Banish $%d", v.BanishCost);
			Button(dc, l.Banish[i], label, u, ready && v.Credits >= v.BanishCost, hover == HUD_BANISH + i);
		}
	}
	if (v.RerollCost > 0) {
		sprintf(label, "Reroll all $%d  [ R ]", v.RerollCost);
		Button(dc, l.Reroll, label, u, ready && v.Credits >= v.RerollCost, hover == HUD_REROLL);
	}
	Text(dc, ready ? "Game paused. Click a card or press its number." : "Game paused.", 0, h - 4 * u, w, 5 * u / 2, u * 17 / 10, DIM, DT_CENTER | DT_SINGLELINE);
}

/* ---------------------------------------------------------------- windows */
static HudView Snapshot(void)
{
	EnterCriticalSection(&Lock);
	HudView v = View;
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

static void Pick(int index)
{
	EnterCriticalSection(&Lock);
	if (View.OfferSerial != 0 && index >= 0) {
		PickSerial = View.OfferSerial;
		PickIndex = index;
	}
	LeaveCriticalSection(&Lock);
}

static int Card_At(int x, int y)
{
	RECT g;
	if (!Game_Rect(g)) return -1;
	HudView v = Snapshot();
	Layout l = Make_Layout(g.right - g.left, g.bottom - g.top, v);
	POINT p = {x, y};
	if (Page(v)) return PtInRect(&l.Close, p) ? HUD_CLOSE : -1;
	for (int i = 0; i < v.CardCount && i < 4; i++) {
		if (PtInRect(&l.Cards[i], p)) return i;
		if (v.BanishCost > 0 && PtInRect(&l.Banish[i], p)) return HUD_BANISH + i;
	}
	if (v.RerollCost > 0 && PtInRect(&l.Reroll, p)) return HUD_REROLL;
	return -1;
}

static int Shop_At(int x, int y)
{
	RECT g;
	if (!Game_Rect(g)) return -1;
	HudView v = Snapshot();
	Layout l = Make_Layout(g.right - g.left, g.bottom - g.top, v);
	POINT p = {x, y};
	for (int i = 0; i < v.ShopCount && i < 3; i++) if (v.ShopCost[i] > 0 && PtInRect(&l.Shop[i], p)) return i;
	return -1;
}

static int Market_At(int x, int y)
{
	RECT g;
	if (!Game_Rect(g)) return -1;
	HudView v = Snapshot();
	Layout l = Make_Layout(g.right - g.left, g.bottom - g.top, v);
	POINT p = {x, y};
	if (PtInRect(&l.MarketHead, p)) return HUD_MARKET;
	if (v.MarketOpen && PtInRect(&l.GraphBtn, p)) return HUD_GRAPH;
	for (int i = 0; v.MarketOpen && i < v.MarketCount && i < 5; i++) {
		if (PtInRect(&l.Buy[i], p)) return HUD_BUY + i;
		if (PtInRect(&l.Sell[i], p)) return HUD_SELL + i;
		if (PtInRect(&l.SellAll[i], p)) return HUD_SELL_ALL + i;
		if (v.GraphOpen && PtInRect(&l.Chips[i], p)) return HUD_GRAPH_STOCK + i;
	}
	return -1;
}

static void Paint(HWND wnd)
{
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(wnd, &ps);
	RECT c, g;
	GetClientRect(wnd, &c);
	if (c.right > 0 && c.bottom > 0 && Game_Rect(g)) {
		HudView v = Snapshot();
		Layout l = Make_Layout(g.right - g.left, g.bottom - g.top, v);
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, c.right, c.bottom);
		HGDIOBJ old = SelectObject(mem, bmp);
		Fill(mem, 0, 0, c.right, c.bottom, KEY);
		if (wnd == Strip) Draw_Strip(mem, l, v);
		else if (wnd == Panel) Draw_Panel(mem, l, v, Hover, Ready);
		else if (wnd == Banner) Draw_Banner(mem, l, v);
		else if (wnd == Shop) Draw_Shop(mem, l, v, ShopHover);
		else if (wnd == Market) Draw_Market(mem, l, v, MarketHover);
		else if (Tip_Buff(v, TipBuff) != NULL) Draw_Tip(mem, l, *Tip_Buff(v, TipBuff), c.right);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, old);
		DeleteObject(bmp);
		DeleteDC(mem);
	}
	EndPaint(wnd, &ps);
}

static LRESULT CALLBACK Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
		case WM_PAINT: Paint(wnd); return 0;
		case WM_ERASEBKGND: return 1;
		case WM_MOUSEACTIVATE: return MA_NOACTIVATE;		// never take focus from the game
		case WM_SETCURSOR: SetCursor(LoadCursor(NULL, IDC_ARROW)); return TRUE;
		case WM_MOUSEMOVE: {
			if (wnd == Shop) {
				int s = Shop_At((short)LOWORD(lp), (short)HIWORD(lp));
				if (s != ShopHover) { ShopHover = s; InvalidateRect(wnd, NULL, FALSE); }
				return 0;
			}
			if (wnd == Market) {
				int s = Market_At((short)LOWORD(lp), (short)HIWORD(lp));
				if (s != MarketHover) {
					MarketHover = s;
					InvalidateRect(wnd, NULL, FALSE);
					TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, wnd, 0};
					TrackMouseEvent(&t);
				}
				return 0;
			}
			int h = Card_At((short)LOWORD(lp), (short)HIWORD(lp));
			if (h != Hover) { Hover = h; InvalidateRect(wnd, NULL, FALSE); }
			return 0;
		}
		case WM_LBUTTONDOWN:
			Pressed = Ready ? Card_At((short)LOWORD(lp), (short)HIWORD(lp)) : -1;
			return 0;
		case WM_MOUSELEAVE:
			if (wnd == Market && MarketHover >= 0) { MarketHover = -1; InvalidateRect(wnd, NULL, FALSE); }
			return 0;
		case WM_LBUTTONUP: {
			if (wnd == Shop) {
				int s = Shop_At((short)LOWORD(lp), (short)HIWORD(lp));
				if (s >= 0) { EnterCriticalSection(&Lock); ShopPicked = HUD_SHOP + s; LeaveCriticalSection(&Lock); }
				return 0;
			}
			if (wnd == Market) {
				int s = Market_At((short)LOWORD(lp), (short)HIWORD(lp));
				if (s >= 0) { EnterCriticalSection(&Lock); ShopPicked = s; LeaveCriticalSection(&Lock); }
				return 0;
			}
			// Both halves of the click have to land on the same card after the delay.
			int card = Card_At((short)LOWORD(lp), (short)HIWORD(lp));
			if (Ready && card >= 0 && card == Pressed) Pick(card);
			Pressed = -1;
			return 0;
		}
	}
	return DefWindowProcA(wnd, msg, wp, lp);
}

#ifndef HUD_GAME_EXE
#define HUD_GAME_EXE "ClientG.exe"
#endif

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
	if (leaf == NULL || _stricmp(leaf + 1, HUD_GAME_EXE) != 0) return TRUE;
	RECT r;
	if (!IsIconic(wnd) && (!GetClientRect(wnd, &r) || r.right < 320 || r.bottom < 200)) return TRUE;
	*(HWND *)out = wnd;
	return FALSE;
}

static bool Is_Topmost(HWND wnd) { return (GetWindowLongA(wnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

static bool Above_Game(HWND wnd)
{
	for (HWND w = GetWindow(wnd, GW_HWNDNEXT); w != NULL; w = GetWindow(w, GW_HWNDNEXT)) if (w == Game) return true;
	return false;
}

static bool Ours(HWND wnd) { return wnd == Strip || wnd == Panel || wnd == Tip || wnd == Banner || wnd == Shop || wnd == Market; }

static bool Cloaked(HWND wnd)
{
	typedef HRESULT (WINAPI * GetAttr)(HWND, DWORD, void *, DWORD);
	static GetAttr get = (GetAttr)GetProcAddress(LoadLibraryA("dwmapi.dll"), "DwmGetWindowAttribute");
	DWORD cloaked = 0;
	return get != NULL && get(wnd, 14, &cloaked, sizeof(cloaked)) >= 0 && cloaked != 0;		// DWMWA_CLOAKED
}

// Is some other program's window in front of the game at this place?
static bool Covered(const RECT & r)
{
	DWORD game_pid = 0;
	GetWindowThreadProcessId(Game, &game_pid);
	for (HWND w = GetWindow(Game, GW_HWNDPREV); w != NULL; w = GetWindow(w, GW_HWNDPREV)) {
		if (Ours(w) || !IsWindowVisible(w) || IsIconic(w)) continue;
		if (GetWindowLongA(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT) continue;		// click-through overlays
		DWORD pid = 0;
		GetWindowThreadProcessId(w, &pid);
		RECT o, both;
		if (pid == game_pid || !GetWindowRect(w, &o) || !IntersectRect(&both, &o, &r) || Cloaked(w)) continue;
		return true;
	}
	return false;
}

// The windows are created topmost and stay so for good: once given up, Windows does not reliably give it back and they
// end up behind the game. While another program has focus they are hidden where it covers the game instead.
// Windows are only touched when something changed: repositioning them every tick makes them flicker.
static bool Place_Window(HWND wnd, bool show, const RECT & r, bool focused, bool check_order)
{
	if (show && !focused && Covered(r)) show = false;
	if (!show) {
		if (IsWindowVisible(wnd)) ShowWindow(wnd, SW_HIDE);
		return true;
	}
	RECT now;
	GetWindowRect(wnd, &now);
	if (!IsWindowVisible(wnd) || !EqualRect(&now, &r)) {
		SetWindowPos(wnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
		InvalidateRect(wnd, NULL, FALSE);
		check_order = true;
	}
	if (!check_order || (Is_Topmost(wnd) && Above_Game(wnd))) return true;
	SetWindowPos(wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	return Is_Topmost(wnd) && Above_Game(wnd);
}

static bool Make_Windows(HINSTANCE inst)
{
	DWORD ex = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
	HWND * const all[6] = {&Strip, &Panel, &Banner, &Tip, &Shop, &Market};
	static const BYTE alpha[6] = {225, 248, 240, 248, 245, 245};
	for (int i = 0; i < 6; i++) {
		HWND old = *all[i];
		*all[i] = CreateWindowExA((all[i] == &Panel || all[i] == &Shop || all[i] == &Market) ? ex : ex | WS_EX_TRANSPARENT, "BloomHud", "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, inst, NULL);
		if (old != NULL) DestroyWindow(old);
		if (*all[i] == NULL) return false;
		SetLayeredWindowAttributes(*all[i], KEY, alpha[i], LWA_COLORKEY | LWA_ALPHA);
	}
	return true;
}

static DWORD WINAPI Thread(LPVOID module)
{
	typedef void * (WINAPI * SetDpi)(void *);
	SetDpi set = (SetDpi)GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext");
	if (set != NULL) set((void *)(LONG_PTR)-4);		// per-monitor v2, so rectangles are real pixels

	WNDCLASSA wc;
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = Proc;
	wc.hInstance = (HINSTANCE)module;
	wc.lpszClassName = "BloomHud";
	RegisterClassA(&wc);
	if (!Make_Windows(wc.hInstance)) { InterlockedExchange(&Running, 0); return 0; }

	HudView drawn;
	memset(&drawn, 0, sizeof(drawn));
	DWORD looked = 0;
	bool down[7] = {false, false, false, false, false, false, false};
	bool live = false, focused = false;
	DWORD last_usable = 0, last_order = 0, remade = 0;
	RECT last_rect = {0, 0, 0, 0};
	for (;;) {
		MSG msg;
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }

		DWORD now = GetTickCount();
		if ((Game == NULL || !IsWindow(Game)) && now - looked > 1000) {
			looked = now;
			Game = NULL;
			HWND found = NULL;
			EnumWindows(Find_Game, (LPARAM)&found);
			Game = found;
		}
		HudView v = Snapshot();
		EnterCriticalSection(&Lock);
		bool talking = !Ended && LastUpdate != 0 && now - LastUpdate < 1500;
		bool silent = Ended || LastUpdate == 0 || now - LastUpdate > 2500;		// quitting to the menu sends no word, so give up soon
		LeaveCriticalSection(&Lock);
		// Compare processes, not windows: the game owns more than one. No foreground window at all is a passing state.
		HWND front = GetForegroundWindow();
		bool was_focused = focused;
		if (front != NULL && Game != NULL) {
			DWORD front_pid = 0, game_pid = 0;
			GetWindowThreadProcessId(front, &front_pid);
			GetWindowThreadProcessId(Game, &game_pid);
			focused = front_pid == game_pid;
		}
		// The simulation stops both when the match is over and when the game loses focus. Only the first hides the overlay.
		if (talking) live = true;
		else if (Ended || (focused && silent)) live = false;

		RECT g;
		bool usable = Game_Rect(g);
		if (usable) { last_usable = now; last_rect = g; }
		else if (Game != NULL && IsWindow(Game) && now - last_usable < 400) { g = last_rect; usable = true; }	// ride out a blip
		else if (now - last_usable > 1000 && now - looked > 1000) Game = NULL;		// maybe the game made itself a new window
		bool show = live && usable;
		{
			static int last = -1;
			bool above = show && IsWindowVisible(Strip) && Above_Game(Strip);
			int state = (int)show + live * 2 + usable * 4 + focused * 8 + talking * 16 + above * 32;
			if (state != last) {
				char text[160];
				sprintf(text, "show=%d live=%d usable=%d focused=%d talking=%d above=%d game=%p iconic=%d topmost=%d/%d", show, live, usable, focused, talking, above,
					(void *)Game, Game != NULL && IsIconic(Game), IsWindowVisible(Strip) && Is_Topmost(Strip), Game != NULL && Is_Topmost(Game));
				Log(text);
				last = state;
			}
		}
		bool check_order = focused != was_focused || now - last_order > 250;
		if (check_order) last_order = now;
		Layout l;
		memset(&l, 0, sizeof(l));
		RECT tip = {0, 0, 0, 0};
		int buff = -1;
		if (show) {
			l = Make_Layout(g.right - g.left, g.bottom - g.top, v);
			// The strip is click-through and gets no mouse messages, so look at the cursor instead.
			POINT at;
			if (focused && GetCursorPos(&at)) {
				POINT in_shop = {at.x - g.left - l.ShopRect.left, at.y - g.top - l.ShopRect.top};
				at.x -= g.left + l.StripRect.left;
				at.y -= g.top + l.StripRect.top;
				for (int i = 0; i < v.BuffCount && i < 40; i++) if (PtInRect(&l.Buffs[i], at)) buff = i;
				bool cards_up = v.OfferSerial != 0 && (v.CardCount > 0 || Page(v));
				for (int i = 0; v.ShopTitle[0] && !cards_up && i < v.ShopCount && i < 3; i++) if (PtInRect(&l.Shop[i], in_shop) && Tip_Buff(v, TIP_SHOP + i)) buff = TIP_SHOP + i;
			}
			if (buff >= 0) {
				tip = Tip_Rect(l, v, buff);
				OffsetRect(&tip, g.left, g.top);
			}
			OffsetRect(&l.StripRect, g.left, g.top);
			OffsetRect(&l.PanelRect, g.left, g.top);
			OffsetRect(&l.BannerRect, g.left, g.top);
			OffsetRect(&l.ShopRect, g.left, g.top);
			OffsetRect(&l.MarketRect, g.left, g.top);
		}
		bool cards = show && v.OfferSerial != 0 && (v.CardCount > 0 || Page(v));
		if (cards && v.OfferSerial != ShownSerial) { ShownSerial = v.OfferSerial; ShownAt = now; Hover = Pressed = -1; }
		bool was_ready = Ready;
		Ready = cards && now - ShownAt >= INPUT_DELAY;
		if (Ready != was_ready) InvalidateRect(Panel, NULL, FALSE);
		bool changed = memcmp(&drawn, &v, sizeof(v)) != 0;
		drawn = v;
		bool fine = Place_Window(Strip, show, l.StripRect, focused, check_order);
		fine &= Place_Window(Panel, cards, l.PanelRect, focused, check_order);
		fine &= Place_Window(Banner, show && v.AlertDir >= 0, l.BannerRect, focused, check_order);
		fine &= Place_Window(Shop, show && !cards && v.ShopTitle[0] != 0, l.ShopRect, focused, check_order);
		fine &= Place_Window(Market, show && !cards && v.MarketCount > 0, l.MarketRect, focused, check_order);
		if (buff != TipBuff || changed) { TipBuff = buff; InvalidateRect(Tip, NULL, FALSE); }
		fine &= Place_Window(Tip, buff >= 0, tip, focused, check_order);			// last, so it sits above the cards
		if (!fine && now - remade > 2000) {
			// Behind the game and not allowed back up. New windows start on top.
			remade = now;
			Log("stuck behind the game, making new windows");
			if (!Make_Windows(wc.hInstance)) { InterlockedExchange(&Running, 0); return 0; }
		}
		if (changed) {
			InvalidateRect(Strip, NULL, FALSE);
			InvalidateRect(Panel, NULL, FALSE);
			InvalidateRect(Banner, NULL, FALSE);
			InvalidateRect(Shop, NULL, FALSE);
			InvalidateRect(Market, NULL, FALSE);
		}
		// Number keys, watched only while a choice is open and the game has focus.
		for (int i = 0; i < 4; i++) {
			bool pressed = cards && focused && ((GetAsyncKeyState('1' + i) | GetAsyncKeyState(VK_NUMPAD1 + i)) & 0x8000) != 0;
			if (pressed && !down[i] && Ready && i < v.CardCount) Pick(i);		// a key held since before the delay ended does not count
			if (pressed && !down[i] && Ready && i == 0 && v.BriefingActive) Pick(HUD_CLOSE);
			down[i] = pressed;
		}
		bool reroll = cards && focused && (GetAsyncKeyState('R') & 0x8000) != 0;
		if (reroll && !down[4] && Ready && v.RerollCost > 0) Pick(HUD_REROLL);
		down[4] = reroll;
		bool enter = cards && focused && (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
		if (enter && !down[5] && Ready && Page(v)) Pick(HUD_CLOSE);
		down[5] = enter;
		// The Commander's power key, the one left of 1 on most keyboards, works whenever the match is running.
		bool power = show && !cards && focused && talking && (GetAsyncKeyState(VK_OEM_3) & 0x8000) != 0;
		if (power && !down[6] && v.PowerSeconds == 0) {
			EnterCriticalSection(&Lock);
			PowerPressed = true;
			LeaveCriticalSection(&Lock);
		}
		down[6] = power;
		Sleep(15);
	}
}

/* ---------------------------------------------------------------- interface */
extern "C" __declspec(dllexport) int __cdecl Hud_Start(const char * art_dir)
{
	if (InterlockedCompareExchange(&Running, 1, 0) == 0) {
		ArtDir = art_dir;
		HMODULE self = NULL;
		// Pinned: the thread below must never lose its code when the game unloads RedAlert.dll.
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&Hud_Start, &self);
		HANDLE t = CreateThread(NULL, 0, Thread, self, 0, NULL);
		if (t == NULL) { InterlockedExchange(&Running, 0); return 0; }
		CloseHandle(t);
	}
	return 1;
}

extern "C" __declspec(dllexport) void __cdecl Hud_Update(const HudView * view)
{
	if (view == NULL || view->Size != sizeof(HudView)) return;
	EnterCriticalSection(&Lock);
	View = *view;
	LastUpdate = GetTickCount();
	LeaveCriticalSection(&Lock);
}

extern "C" __declspec(dllexport) int __cdecl Hud_Poll(int serial)
{
	int pick = -1;
	EnterCriticalSection(&Lock);
	if (serial == HUD_POWER_SERIAL) {
		if (PowerPressed) pick = HUD_POWER;
		else if (ShopPicked >= 0) pick = ShopPicked;
		PowerPressed = false;
		ShopPicked = -1;
		LeaveCriticalSection(&Lock);
		return pick;
	}
	if (PickIndex >= 0 && PickSerial == serial) pick = PickIndex;
	PickIndex = -1;
	LeaveCriticalSection(&Lock);
	return pick;
}

extern "C" __declspec(dllexport) void __cdecl Hud_End(int ended)
{
	EnterCriticalSection(&Lock);
	Ended = ended != 0;
	if (Ended) LastUpdate = 0;
	LeaveCriticalSection(&Lock);
}

extern "C" __declspec(dllexport) int __cdecl Hud_Alive(void)
{
	return Running && Game != NULL && IsWindow(Game);
}

// Draws the whole overlay to a BMP, for checking its look without the game.
extern "C" __declspec(dllexport) int __cdecl Hud_Render(const HudView * v, const char * art_dir, const char * path, int w, int h, int hover, int tip)
{
	ArtDir = art_dir;
	Layout l = Make_Layout(w, h, *v);
	BITMAPINFO bi;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	void * bits = NULL;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	HGDIOBJ old = SelectObject(dc, bmp);
	Fill(dc, 0, 0, w, h, RGB(40, 56, 46));
	Fill(dc, w - h * 402 / 1000, 0, h * 402 / 1000, h, RGB(80, 84, 92));
	SetViewportOrgEx(dc, l.StripRect.left, l.StripRect.top, NULL);
	Draw_Strip(dc, l, *v);
	if (v->AlertDir >= 0) {
		SetViewportOrgEx(dc, l.BannerRect.left, l.BannerRect.top, NULL);
		Draw_Banner(dc, l, *v);
	}
	if (v->CardCount > 0 || Page(*v)) {
		SetViewportOrgEx(dc, l.PanelRect.left, l.PanelRect.top, NULL);
		Draw_Panel(dc, l, *v, hover, hover >= 0);
	}
	if (v->ShopTitle[0]) {
		SetViewportOrgEx(dc, l.ShopRect.left, l.ShopRect.top, NULL);
		Draw_Shop(dc, l, *v, hover);
	}
	if (v->MarketCount > 0 && v->CardCount == 0 && !Page(*v)) {
		SetViewportOrgEx(dc, l.MarketRect.left, l.MarketRect.top, NULL);
		Draw_Market(dc, l, *v, hover);
	}
	if (Tip_Buff(*v, tip) != NULL) {
		RECT r = Tip_Rect(l, *v, tip);
		SetViewportOrgEx(dc, r.left, r.top, NULL);
		Draw_Tip(dc, l, *Tip_Buff(*v, tip), r.right - r.left);
	}
	GdiFlush();
	FILE * f = fopen(path, "wb");
	if (f != NULL) {
		DWORD size = w * h * 4;
		BITMAPFILEHEADER fh;
		memset(&fh, 0, sizeof(fh));
		fh.bfType = 0x4D42;
		fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
		fh.bfSize = fh.bfOffBits + size;
		fwrite(&fh, sizeof(fh), 1, f);
		fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
		fwrite(bits, size, 1, f);
		fclose(f);
	}
	SelectObject(dc, old);
	DeleteObject(bmp);
	DeleteDC(dc);
	return f != NULL;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH) InitializeCriticalSection(&Lock);
	return TRUE;
}
