/*
** OpsHud.dll -- overlay for Commando Ops, adapted from the Tiberium Bloom overlay.
**
** Reads W A S D, Shift, the left mouse button and the cursor while the game window is in front, for TiberianDawn.dll
** to drive the Commando with. Draws one click-through status panel in the bottom-left corner of the game window. It
** never reads the game's memory. With the game in front the panel is topmost; otherwise it hides where another
** program covers the game.
**
** Once loaded it stays loaded: TiberianDawn.dll can come and go between matches without this thread losing its code.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "ops_api.h"

static CRITICAL_SECTION Lock;
static OpsView View;				// guarded by Lock
static OpsInput Latest;				// guarded by Lock
static DWORD LastUpdate;
static bool Ended;
static volatile LONG Running;
static HWND Panel, Game;
static const COLORREF KEY = RGB(1, 0, 1);
static const COLORREF BACK = RGB(12, 16, 12), TRIM = RGB(70, 120, 60), TEXT = RGB(214, 226, 204), DIM = RGB(140, 156, 132);
static const COLORREF GOOD = RGB(90, 210, 80), WARN = RGB(232, 190, 60), BAD = RGB(226, 70, 52);

static void Fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
	RECT r = {x, y, x + w, y + h};
	HBRUSH b = CreateSolidBrush(c);
	FillRect(dc, &r, b);
	DeleteObject(b);
}

static void Text(HDC dc, const char * s, int x, int y, int w, int h, int size, COLORREF c, int weight = FW_SEMIBOLD)
{
	HFONT f = CreateFontA(-size, 0, 0, 0, weight, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
	HGDIOBJ old = SelectObject(dc, f);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, c);
	RECT r = {x, y, x + w, y + h};
	DrawTextA(dc, s, -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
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

static RECT Panel_Rect(const RECT & g)
{
	int u = max(8, (int)(g.bottom - g.top) / 100);
	int w = 34 * u, h = 19 * u;
	RECT r = {g.left + u, g.bottom - h - u, g.left + u + w, g.bottom - u};
	return r;
}

static void Draw(HDC dc, int w, int h, const OpsView & v)
{
	int u = max(8, h / 19);
	Fill(dc, 0, 0, w, h, BACK);
	Fill(dc, 0, 0, w, max(2, u / 4), TRIM);
	Text(dc, "COMMANDO", u, u / 2, w / 2, 2 * u, 3 * u / 2, TEXT, FW_BOLD);
	char kills[32];
	sprintf(kills, "%d kills", v.Kills);
	Text(dc, kills, w / 2, u / 2, w / 2 - u, 2 * u, 3 * u / 2, DIM);
	// Health bar
	int bx = u, by = 5 * u / 2, bw = w - 2 * u, bh = 3 * u / 2;
	Fill(dc, bx, by, bw, bh, RGB(40, 44, 40));
	if (v.MaxHealth > 0) {
		int fill = bw * max(0, v.Health) / v.MaxHealth;
		COLORREF c = v.Health * 3 > v.MaxHealth * 2 ? GOOD : (v.Health * 3 > v.MaxHealth ? WARN : BAD);
		Fill(dc, bx, by, fill, bh, c);
		char hp[32];
		sprintf(hp, "%d / %d", v.Health, v.MaxHealth);
		Text(dc, hp, bx + u / 2, by, bw, bh, u, RGB(10, 10, 10), FW_BOLD);
	}
	Text(dc, v.Weapon, u, 9 * u / 2, w - 2 * u, 2 * u, 3 * u / 2, TEXT);
	for (int i = 0; i < v.LineCount && i < 6; i++) Text(dc, v.Lines[i], u, 13 * u / 2 + i * 2 * u, w - 2 * u, 2 * u, u * 6 / 5, DIM, FW_NORMAL);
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
		Draw(mem, c.right, c.bottom, v);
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
		case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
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

static bool Covered(const RECT & r)
{
	DWORD game_pid = 0;
	GetWindowThreadProcessId(Game, &game_pid);
	for (HWND w = GetWindow(Game, GW_HWNDPREV); w != NULL; w = GetWindow(w, GW_HWNDPREV)) {
		if (w == Panel || !IsWindowVisible(w) || IsIconic(w)) continue;
		if (GetWindowLongA(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT) continue;
		DWORD pid = 0;
		GetWindowThreadProcessId(w, &pid);
		RECT o, both;
		if (pid == game_pid || !GetWindowRect(w, &o) || !IntersectRect(&both, &o, &r)) continue;
		return true;
	}
	return false;
}

static void Place(bool show, const RECT & r, bool focused)
{
	if (show && !focused && Covered(r)) show = false;
	if (!show) { if (IsWindowVisible(Panel)) ShowWindow(Panel, SW_HIDE); return; }
	RECT now;
	GetWindowRect(Panel, &now);
	if (!IsWindowVisible(Panel) || !EqualRect(&now, &r)) {
		SetWindowPos(Panel, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
		InvalidateRect(Panel, NULL, FALSE);
	} else if (!Is_Topmost(Panel)) {
		SetWindowPos(Panel, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
}

static bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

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
	RegisterClassA(&wc);
	Panel = CreateWindowExA(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, "OpsHud", "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, wc.hInstance, NULL);
	if (Panel == NULL) { InterlockedExchange(&Running, 0); return 0; }
	SetLayeredWindowAttributes(Panel, KEY, 230, LWA_COLORKEY | LWA_ALPHA);

	OpsView drawn;
	memset(&drawn, 0, sizeof(drawn));
	DWORD looked = 0;
	bool was[OPS_TOGGLES] = {false, false, false};
	int toggles[OPS_TOGGLES] = {0, 0, 0};
	static const int toggle_key[OPS_TOGGLES] = {VK_F5, VK_F6, VK_F7};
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
			focused = a == b;
		}
		RECT g;
		bool usable = Game_Rect(g);
		OpsInput in;
		memset(&in, 0, sizeof(in));
		in.Size = sizeof(in);
		in.Focused = focused && usable;
		if (usable) {
			in.Width = g.right - g.left;
			in.Height = g.bottom - g.top;
			POINT at;
			if (GetCursorPos(&at)) { in.CursorX = at.x - g.left; in.CursorY = at.y - g.top; }
		}
		if (in.Focused) {
			if (Down('W')) in.Keys |= OPS_KEY_UP;
			if (Down('A')) in.Keys |= OPS_KEY_LEFT;
			if (Down('S')) in.Keys |= OPS_KEY_DOWN;
			if (Down('D')) in.Keys |= OPS_KEY_RIGHT;
			if (Down(VK_SHIFT)) in.Keys |= OPS_KEY_RUN;
			// The left button fires only over the battlefield, not over the sidebar on the right.
			bool over_map = in.CursorX >= 0 && in.CursorY >= 0 && in.CursorX < in.Width * 78 / 100 && in.CursorY < in.Height;
			if (over_map && Down(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON)) in.Keys |= OPS_KEY_FIRE;
		}
		for (int i = 0; i < OPS_TOGGLES; i++) {
			bool d = in.Focused && Down(toggle_key[i]);
			if (d && !was[i]) toggles[i]++;
			was[i] = d;
			in.Toggles[i] = toggles[i];
		}
		EnterCriticalSection(&Lock);
		Latest = in;
		bool live = !Ended && LastUpdate != 0 && now - LastUpdate < 2500;
		OpsView v = View;
		LeaveCriticalSection(&Lock);
		Place(live && usable, usable ? Panel_Rect(g) : g, focused);
		if (memcmp(&drawn, &v, sizeof(v)) != 0) { drawn = v; InvalidateRect(Panel, NULL, FALSE); }
		Sleep(10);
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
