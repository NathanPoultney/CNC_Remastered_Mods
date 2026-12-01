// Renders the overlay to BMP files: hudpreview <AntpocHud.dll> <art dir> <out prefix>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "../../src/hud/hud_api.h"
typedef int (__cdecl * Render)(const HudView *, const char *, const char *, int, int, int, int);
static void Card(HudCard & c, const char * a, const char * n, const char * e, const char * d, int r)
{ strcpy(c.Asset, a); strcpy(c.Name, n); strcpy(c.Effect, e); strcpy(c.Desc, d); c.Rarity = r; }
int main(int argc, char ** argv)
{
	if (argc < 4) return 2;
	HMODULE dll = LoadLibraryA(argv[1]);
	Render render = dll ? (Render)GetProcAddress(dll, "Hud_Render") : NULL;
	if (!render) { printf("cannot load\n"); return 2; }
	static HudView v;
	v.Size = sizeof v; v.Wave = 12; v.Ants = 41; v.Level = 7; v.XP = 130; v.XPNeeded = 388; v.Countdown = -1;
	strcpy(v.Objective, "Evacuation  0:48"); strcpy(v.Curse, "Curse: Frenzy"); strcpy(v.Title, "CHOOSE AN UPGRADE");
	v.OfferSerial = 1; v.CardCount = 3;
	Card(v.Cards[0], "AP_FIRE", "Hot Loads", "+10% firepower", "Everything you own deals more damage for the rest of the run. Stacks.", 0);
	Card(v.Cards[1], "AP_HAURA", "Repair Aura", "Commander repairs nearby vehicles", "Vehicles near your Commander repair themselves every second. Stacks.", 1);
	Card(v.Cards[2], "AP_NUKE", "A-Bomb", "one free launch", "One ready atom bomb appears with your special weapons. Aim it wherever you like.", 2);
	const char * b[] = {"AP_FIRE","AP_ARMOR","AP_SPEED","AP_INCOME","AP_GEN","AP_HROCKET","AP_HPLATE","AP_ROF"};
	for (int i = 0; i < 8; i++) { strcpy(v.Buffs[i].Asset, b[i]); v.Buffs[i].Stacks = i % 3 + 1; strcpy(v.Buffs[i].Name, "Body Armor"); strcpy(v.Buffs[i].Effect, "Commander -25% damage taken"); strcpy(v.Buffs[i].Desc, "Teleports up to eight of your vehicles to your partner's beacon, or their base if there is none."); v.Buffs[i].Rarity = i % 3; }
	v.BuffCount = 8;
	std::string p = argv[3];
	int ok = render(&v, argv[2], (p + "_1440.bmp").c_str(), 2560, 1440, 1, 1);
	ok &= render(&v, argv[2], (p + "_1080.bmp").c_str(), 1920, 1080, -1, 5);
	v.CardCount = 4; strcpy(v.Title, "CHOOSE A CURSE");
	Card(v.Cards[3], "AP_CNONE", "No Curse", "decline", "Carry on as normal, with no bonus and no penalty.", 3);
	ok &= render(&v, argv[2], (p + "_43.bmp").c_str(), 1280, 960, 0, 7);
	printf("rendered=%d\n", ok);
	return !ok;
}
