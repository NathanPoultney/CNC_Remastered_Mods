// Draws the hotbar and the stats panel to hud_bar.bmp and hud_panel.bmp, without the game: to check that the words fit.
// Usage: hudpreview SCREEN_WIDTH SCREEN_HEIGHT
#include "../../src/hud/ops_hud.cpp"
#include <stdio.h>

static void Save(const char * file, int w, int h, void (*draw)(HDC, int, int, const OpsView &), const OpsView & v)
{
	BITMAPINFO bi;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	void * bits = NULL;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	SelectObject(dc, bmp);
	Fill(dc, 0, 0, w, h, KEY);
	draw(dc, w, h, v);
	GdiFlush();
	BITMAPFILEHEADER fh;
	memset(&fh, 0, sizeof(fh));
	fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader); fh.bfSize = fh.bfOffBits + w * h * 4;
	FILE * f = fopen(file, "wb");
	fwrite(&fh, sizeof(fh), 1, f); fwrite(&bi.bmiHeader, sizeof(bi.bmiHeader), 1, f); fwrite(bits, w * h * 4, 1, f);
	fclose(f);
}

// The sidebar's strip: a stray click sent from outside it changes nothing, the player's own click that reaches the map
// opens it, answered clicks keep it, one left unanswered hands it back.
static bool Strip_Check(void)
{
	DWORD t = 100000;
	LastPost = t;
	Sidebar_Watch(false, true, 5, t);
	Sidebar_Watch(true, true, 5, t += 20);
	Sidebar_Watch(true, true, 6, t += 60);
	if (Wide) return false;
	Sidebar_Watch(true, true, 6, t += 2000);
	if (Wide) return false;
	Sidebar_Watch(true, true, 7, t += 20);
	if (!Wide) return false;
	int clicks = 7;
	for (int i = 0; i < 50; i++) {
		StripAsked = LastPost = t; StripCount = clicks;
		Sidebar_Watch(true, true, clicks, t += 60);
		Sidebar_Watch(true, true, ++clicks, t += 60);
		if (!Wide || StripAsked != 0) return false;
	}
	StripAsked = LastPost = t; StripCount = clicks;
	Sidebar_Watch(true, true, clicks, t += 500);
	if (!Wide) return false;
	Sidebar_Watch(true, true, clicks, t += 200);
	return !Wide;
}

int main(int argc, char ** argv)
{
	RECT g = {0, 0, argc > 1 ? atoi(argv[1]) : 1920, argc > 2 ? atoi(argv[2]) : 1080};
	printf("sidebar strip: %s\n", Strip_Check() ? "ok" : "WRONG");
	OpsView v;
	memset(&v, 0, sizeof(v));
	v.Size = sizeof(v);
	v.Health = 150; v.MaxHealth = 200; v.Kills = 1234; v.Cash = 123456; v.Grenades = 12; v.MaxGrenades = 12;
	strcpy(v.Weapon, "Rocket launcher");
	v.WeaponCount = 6; v.WeaponSlot = 4; v.SupportCount = 12; v.SupportArmed = 1; v.Reload = 40;
	strcpy(v.Support, "A-10 napalm strike");
	v.Buffs = OPS_BUFF_SPRINT | OPS_BUFF_ARMOUR | OPS_BUFF_SLOWMO | OPS_BUFF_PRONE;
	strcpy(v.Lines[v.LineCount++], "Cash earned\t$123456");
	strcpy(v.Lines[v.LineCount++], "GDI standing\t-100, hated");
	if (argc > 3) { strcpy(v.Alt, "Rocket barrage"); v.AltWait = 5; v.AltReload = 60; strcpy(v.Weapon, "Main gun"); strcpy(v.Vehicle, "Orca"); }
	RECT b = Bar_Rect(g), p = Panel_Rect(g);
	printf("bar %ld..%ld panel %ld..%ld\n", b.left, b.right, p.left, p.right);
	Save("hud_bar.bmp", b.right - b.left, b.bottom - b.top, Draw_Bar, v);
	Save("hud_panel.bmp", p.right - p.left, p.bottom - p.top, Draw_Panel, v);
	return 0;
}
