// Renders the overlay to BMP files: hudpreview <BloomHud.dll> <art dir> <out prefix>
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
	strcpy(v.WaveNote, "Blooming from the north-east"); strcpy(v.Field, "Tiberium covers 34%"); strcpy(v.PowerName, "Scorch");
	strcpy(v.ShopTitle, "REFINERY"); strcpy(v.ShopNote, "Heat 62%   Last load 112% pure"); v.ShopCount = 3; v.Credits = 900;
	strcpy(v.ShopItem[0], "Coolant Loop: Cools twice as fast"); v.ShopCost[0] = 800;
	strcpy(v.ShopItem[1], "Purifier: Low-grade loads sell as standard"); v.ShopCost[1] = 1000;
	strcpy(v.ShopItem[2], "Storage Tanks: +1000 storage"); v.ShopCost[2] = 600;
	strcpy(v.Alert, "Tunnel breach to the south-west  0:12"); v.AlertDir = 5; v.Credits = 800; v.RerollCost = 300; v.BanishCost = 750; v.Cards[2].Rarity = 4;
	std::string p = argv[3];
	int ok = render(&v, argv[2], (p + "_1440.bmp").c_str(), 2560, 1440, 1, 1);
	ok &= render(&v, argv[2], (p + "_1080.bmp").c_str(), 1920, 1080, -1, 5);
	{ HudView f = v; f.CardCount = 0; f.OfferSerial = 0; strcpy(f.ShopTitle, "REFINERY"); strcpy(f.ShopNote, "Heat 104% HOT   Purity 112%"); f.ShopCount = 2;
	  strcpy(f.ShopItem[0], "Fitted: Purifier"); strcpy(f.ShopItem[1], "Low-grade loads sell as standard"); f.ShopCost[0] = f.ShopCost[1] = 0;
	  ok &= render(&f, argv[2], (p + "_fitted.bmp").c_str(), 1920, 1080, -1, -1); }
	{ HudView m = v; m.CardCount = 0; m.OfferSerial = 0; m.ShopTitle[0] = 0; m.Credits = 12400;
	  static const char * const names[5] = {"Verdant", "Cinder", "BioShield", "Meridian", "Blossom Fut."};
	  static const int price[5] = {560, 435, 1025, 655, 320}, change[5] = {8, -12, 41, 0, -27}, held[5] = {20, 0, 10, 100, 0}, paid[5] = {10210, 0, 7340, 68900, 0};
	  m.MarketCount = 5; m.MarketOpen = 1; m.MarketProfit = 3850; m.MarketLot = 10; m.MarketCap = 100; m.MarketFee = 2;
	  strcpy(m.MarketNews, "Word is Cinder Corp has won an army contract.");
	  for (int i = 0; i < 5; i++) { strcpy(m.Stocks[i].Name, names[i]); m.Stocks[i].Price = price[i]; m.Stocks[i].Change = change[i]; m.Stocks[i].Held = held[i]; m.Stocks[i].Paid = paid[i]; }
	  ok &= render(&m, argv[2], (p + "_market.bmp").c_str(), 1920, 1080, HUD_BUY + 1, -1);
	  { HudView gr = m; gr.GraphOpen = 1; gr.GraphMask = 31 & ~2; gr.GraphCount = 60; gr.GraphSeconds = 6;
	    for (int i = 0; i < 5; i++) { double x = price[i]; for (int k = 0; k < 60; k++) { x *= 1.0 + ((k * 37 + i * 11) % 17 - 8) / 200.0 + (i == 2 && k == 40 ? 0.6 : 0); gr.Graph[i][k] = (int)x; } }
	    ok &= render(&gr, argv[2], (p + "_graph.bmp").c_str(), 1920, 1080, HUD_GRAPH_STOCK + 3, -1); }
	  { HudView d = m; d.MarketOpen = 0; strcpy(d.ShopTitle, "ADVANCED GUARD TOWER"); strcpy(d.ShopNote, "Level 2 of 3   +50% attack speed"); d.ShopCount = 1;
	    strcpy(d.ShopItem[0], "Level 3: +50% damage"); d.ShopCost[0] = 750;
	    strcpy(d.ShopTips[0].Name, "Advanced Guard Tower"); strcpy(d.ShopTips[0].Effect, "Level 2 of 3");
	    strcpy(d.ShopTips[0].Desc, "Now: +50% attack speed. Next: +50% speed, +50% damage"); d.ShopTips[0].Rarity = 1; d.ShopTips[0].Stacks = 1;
	    ok &= render(&d, argv[2], (p + "_defence.bmp").c_str(), 1920, 1080, 0, 100); }
	  m.MarketOpen = 0; strcpy(m.ShopTitle, "SILO"); strcpy(m.ShopNote, "Storage 1000"); m.ShopCount = 0;
	  ok &= render(&m, argv[2], (p + "_market_closed.bmp").c_str(), 1920, 1080, -1, -1); }
	v.CardCount = 4; strcpy(v.Title, "CHOOSE A CURSE");
	Card(v.Cards[3], "AP_CNONE", "No Curse", "decline", "Carry on as normal, with no bonus and no penalty.", 3);
	ok &= render(&v, argv[2], (p + "_43.bmp").c_str(), 1280, 960, 0, 7);
	v.CardCount = 2; v.RerollCost = v.BanishCost = 0; strcpy(v.Title, "CHOOSE AN ECONOMY"); v.AlertDir = -1; v.ShopTitle[0] = 0;
	Card(v.Cards[0], "B_ORIGINAL", "Original Economy", "Classic refineries and silos", "Refineries and silos work as they always have. Economy cards and the market stay.", 5);
	Card(v.Cards[1], "B_COMPLEX", "Complex Economy", "Purity, heat and building upgrades", "Purity, refinery heat, building upgrades, linked silos and overflow. Economy cards and the market stay.", 5);
	ok &= render(&v, argv[2], (p + "_setup.bmp").c_str(), 1920, 1080, -1, -1);
	ok &= render(&v, argv[2], (p + "_setup43.bmp").c_str(), 1280, 960, -1, -1);
	{ HudView br = v; br.CardCount = 0; br.BriefingActive = 1; strcpy(br.Title, "MISSION OBJECTIVE");
	  const char * text[] = {"Tiberium blooms from blossom trees and spreads toward", "your base. Visceroids hatch from dense fields. Survive", "as many blooms as you can and keep the Tiberium back.", "You lose when your base is destroyed. Clear Tiberium", "and kill Visceroids to level up and pick cards."};
	  for (int i = 0; i < 5; i++) strcpy(br.Lines[br.LineCount++], text[i]);
	  ok &= render(&br, argv[2], (p + "_briefing.bmp").c_str(), 1920, 1080, -1, -1);
	  ok &= render(&br, argv[2], (p + "_briefing43.bmp").c_str(), 1280, 960, HUD_CLOSE, -1); }
	v.CardCount = 0; v.SummaryActive = 1; strcpy(v.Title, "RUN OVER: WAVE 12");
	const char * lines[] = {"Veteran", "Survived 14:32", "Level 9", "312 ants killed, 48 by your Commander", "2 Queens, 1 nests destroyed", "3 objectives completed"};
	for (int i = 0; i < 6; i++) strcpy(v.Lines[v.LineCount++], lines[i]);
	for (int i = 0; i < 5; i++) sprintf(v.Best[v.BestCount++], "%d. Wave %d, %d kills, 14:32", i + 1, 12 - i, 312 - 30 * i);
	v.BestRank = 1;
	const char * more[] = {"AP_CHAIN","AP_BURN","AP_BOUNTY","AP_TANKS","AP_NUKE","AP_ELITE","AP_MAMMOTH","AP_HSPRINT"};
	for (int i = 0; i < 8; i++) { v.Buffs[v.BuffCount] = v.Buffs[0]; strcpy(v.Buffs[v.BuffCount].Asset, more[i]); v.Buffs[v.BuffCount].Rarity = i < 3 ? 4 : 0; v.Buffs[v.BuffCount++].Stacks = 1; }
	ok &= render(&v, argv[2], (p + "_summary.bmp").c_str(), 2560, 1440, -1, -1);
	printf("rendered=%d\n", ok);
	return !ok;
}
