/*
** Interface between RedAlert.dll (the simulation) and AntpocHud.dll (the overlay drawn over the game window).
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
	int Rarity;				// 0 common, 1 rare, 2 legendary, 3 curse
};

struct HudBuff {
	char Asset[16];
	char Name[32];
	char Effect[48];
	char Desc[200];
	int Rarity;
	int Stacks;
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
};
#pragma pack(pop)

typedef int (__cdecl * Hud_Start_Proc)(const char * art_dir);
typedef void (__cdecl * Hud_Update_Proc)(const HudView * view);
typedef int (__cdecl * Hud_Poll_Proc)(int serial);			// picked card index for that offer, or -1
typedef int (__cdecl * Hud_Alive_Proc)(void);				// overlay running and game window found

#endif
