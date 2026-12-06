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
	strcpy(v.WaveNote, "Next: Sapper Siege (NE)"); strcpy(v.Banked, "Banked: 2 bombing, 1 A-bomb, 1 drop"); strcpy(v.Field, "Outposts 2/3"); strcpy(v.NestLine, "Nests: L2 NE, L4 S, L1 W"); strcpy(v.PowerName, "Demolition");
	strcpy(v.Alert, "Tunnel breach to the south-west  0:12"); v.AlertDir = 5; v.Credits = 800; v.RerollCost = 300; v.BanishCost = 750; v.Cards[2].Rarity = 4;
	std::string p = argv[3];
	int ok = render(&v, argv[2], (p + "_1440.bmp").c_str(), 2560, 1440, 1, 1);
	ok &= render(&v, argv[2], (p + "_1080.bmp").c_str(), 1920, 1080, -1, 5);
	v.CardCount = 4; strcpy(v.Title, "CHOOSE A CURSE");
	Card(v.Cards[3], "AP_CNONE", "No Curse", "decline", "Carry on as normal, with no bonus and no penalty.", 3);
	ok &= render(&v, argv[2], (p + "_43.bmp").c_str(), 1280, 960, 0, 7);
	v.CardCount = 3; v.RerollCost = v.BanishCost = 0; strcpy(v.Title, "CHOOSE A COMMANDER"); v.AlertDir = -1;
	Card(v.Cards[0], "AP_CTANYA", "Tanya", "Power: Demolition", "Fast and deadly. Demolition blasts every ant close to her.", 5);
	Card(v.Cards[1], "AP_CVOLKOV", "Volkov", "Power: Overcharge", "Tough, with heavy weapons. Overcharge makes him and nearby vehicles invulnerable for 8 seconds.", 5);
	Card(v.Cards[2], "AP_CMECH", "Combat Mechanic", "Reach wave 10 to unlock", "Repairs vehicles just by being near. Field Overhaul restores half the health of everything close by.", 6);
	ok &= render(&v, argv[2], (p + "_setup.bmp").c_str(), 2560, 1440, 0, -1);
	v.CardCount = 0; v.SummaryActive = 1; strcpy(v.Title, "RUN OVER: WAVE 12");
	const char * lines[] = {"Veteran", "Survived 14:32", "Level 9", "312 ants killed, 48 by your Commander", "2 Queens, 1 nests destroyed", "3 objectives completed"};
	for (int i = 0; i < 6; i++) strcpy(v.Lines[v.LineCount++], lines[i]);
	for (int i = 0; i < 5; i++) sprintf(v.Best[v.BestCount++], "%d. Wave %d, %d kills, 14:32", i + 1, 12 - i, 312 - 30 * i);
	v.BestRank = 1;
	const char * more[] = {"AP_CHAIN","AP_BURN","AP_BOUNTY","AP_TANKS","AP_NUKE","AP_ELITE","AP_MAMMOTH","AP_HSPRINT"};
	for (int i = 0; i < 8; i++) { v.Buffs[v.BuffCount] = v.Buffs[0]; strcpy(v.Buffs[v.BuffCount].Asset, more[i]); v.Buffs[v.BuffCount].Rarity = i < 3 ? 4 : 0; v.Buffs[v.BuffCount++].Stacks = 1; }
	ok &= render(&v, argv[2], (p + "_summary.bmp").c_str(), 2560, 1440, -1, -1);
	v.SummaryActive = 0; v.BriefingActive = 1; v.BuffCount = 0; v.LineCount = 0; strcpy(v.Title, "MISSION OBJECTIVE");
	const char * brief[] = {"Survive as many waves of giant ants as you can. The", "run ends when you have no production building or MCV", "left. Kill ants to level up and pick upgrade cards.", "Destroy nests before they grow, hold outposts, and", "take back the ruined base with Engineers. A Queen", "comes every fifth wave."};
	for (int i = 0; i < 6; i++) strcpy(v.Lines[v.LineCount++], brief[i]);
	ok &= render(&v, argv[2], (p + "_briefing.bmp").c_str(), 2560, 1440, 0, -1);
	ok &= render(&v, argv[2], (p + "_briefing_1080.bmp").c_str(), 1920, 1080, -1, -1);
	v.BriefingActive = 0; v.OfferSerial = 0; v.LineCount = 0; v.Credits = 800;
	strcpy(v.ShopTitle, "TESLA COIL"); strcpy(v.ShopNote, "Level 2 of 3   +50% attack speed"); v.ShopCount = 1;
	strcpy(v.ShopItem[0], "Level 3: +50% damage"); v.ShopCost[0] = 900;
	ok &= render(&v, argv[2], (p + "_shop.bmp").c_str(), 1920, 1080, 0, -1);
	printf("rendered=%d\n", ok);
	return !ok;
}
