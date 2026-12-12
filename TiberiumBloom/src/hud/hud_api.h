/*
** Interface between TiberianDawn.dll (the simulation) and BloomHud.dll (the overlay drawn over the game window).
** Plain data only. Both sides are built with different packing, so it is pinned here.
*/
#ifndef ANTPOC_HUD_API_H
#define ANTPOC_HUD_API_H

#pragma pack(push, 1)
struct HudCard {
	char Asset[16];
	char Name[32];
	char Effect[48];
	char Desc[200];
	int Rarity;				// 0 common, 1 rare, 2 legendary, 3 curse, 4 combo, 5 start choice, 6 locked
};

struct HudBuff {
	char Asset[16];
	char Name[32];
	char Effect[48];
	char Desc[200];
	int Rarity;
	int Stacks;
};

struct HudStock {
	char Name[20];
	int Price;				// per share
	int Change;				// percent since the last bloom began
	int Held;				// shares
	int Paid;				// what the shares held cost, fees included
};

struct HudView {
	int Size;				// sizeof(HudView), checked by the overlay
	int Wave, Ants, Level, XP, XPNeeded;
	int Countdown;			// seconds to the next wave, -1 while one is running
	char Objective[64];
	char Curse[32];
	int OfferSerial;		// changes with every new offer; 0 = nothing on offer
	char Title[48];
	int CardCount;
	HudCard Cards[4];
	int BuffCount;
	HudBuff Buffs[40];
	char WaveNote[64];		// what the coming or current wave is
	char Field[48];			// outposts
	char NestLine[64];		// level and direction of each nest
	char Banked[96];		// special weapons in reserve
	char PowerName[32];
	int PowerSeconds;		// until the Commander's power is ready, 0 = ready, -1 = no Commander
	char Alert[64];
	int AlertDir;			// 0-7 clockwise from north, -1 = no alert
	int Credits, RerollCost, BanishCost;		// a cost of 0 hides the button
	int SummaryActive;
	int BriefingActive;		// the mission objective at the start: Lines and a Continue button, answered with HUD_CLOSE
	int LineCount;
	char Lines[8][56];
	int BestCount, BestRank;
	char Best[5][48];
	char ShopTitle[24];		// the selected refinery or silo (Complex Economy); empty hides the shop
	char ShopNote[96];
	int ShopCount;
	char ShopItem[3][80];
	int ShopCost[3];
	HudBuff ShopTips[3];	// shown while the cursor is over a shop line; an empty name shows none
	int MarketCount;		// companies listed; 0 hides the market
	int MarketOpen;			// 0 shows only the title bar
	int MarketProfit;		// realised profit and dividends this run
	int MarketLot, MarketCap, MarketFee;		// shares per trade, most held of one company, fee percent
	char MarketNews[96];
	HudStock Stocks[5];
	int GraphOpen;			// the price graph is shown under the table
	int GraphMask;			// bit per company: its line is drawn
	int GraphCount;			// points in Graph, oldest first
	int GraphSeconds;		// time between points
	int Graph[5][60];
};

// What Hud_Poll returns besides a card index.
enum { HUD_REROLL = 100, HUD_BANISH = 200, HUD_SHOP = 300, HUD_MARKET = 400, HUD_BUY = 410, HUD_SELL = 420, HUD_SELL_ALL = 430, HUD_GRAPH = 440, HUD_GRAPH_STOCK = 450, HUD_CLOSE = 900, HUD_POWER = 901, HUD_POWER_SERIAL = -2 };	// shop and market clicks come back on the power serial
#pragma pack(pop)

typedef int (__cdecl * Hud_Start_Proc)(const char * art_dir);
typedef void (__cdecl * Hud_Update_Proc)(const HudView * view);
typedef int (__cdecl * Hud_Poll_Proc)(int serial);			// picked card index for that offer, or -1
typedef void (__cdecl * Hud_End_Proc)(int ended);			// 1: the match is over, hide now; 0: a new match is starting
typedef int (__cdecl * Hud_Alive_Proc)(void);				// overlay running and game window found

#endif
