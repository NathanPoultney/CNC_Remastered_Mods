/*
** Interface between TiberianDawn.dll (the simulation) and OpsHud.dll (the overlay over the game window).
** The overlay reads the keyboard and mouse for the Commando and draws his status. Plain data only, packing pinned.
*/
#ifndef OPS_API_H
#define OPS_API_H

#pragma pack(push, 1)
enum {
	OPS_KEY_UP = 1, OPS_KEY_LEFT = 2, OPS_KEY_DOWN = 4, OPS_KEY_RIGHT = 8,
	OPS_KEY_RUN = 16,			// Shift
	OPS_KEY_FIRE = 32,			// left mouse button held over the battlefield
	OPS_KEY_GRENADE = 64,		// right mouse button over the battlefield, or G
	OPS_KEY_WEAPON1 = 128,		// 1 2 3 4: pick a weapon
	OPS_KEY_WEAPON2 = 256,
	OPS_KEY_WEAPON3 = 512,
	OPS_KEY_WEAPON4 = 1024,
	OPS_KEY_NEXT_WEAPON = 2048,	// Q: the next weapon
	OPS_KEY_USE = 4096,			// E: shops, vehicles, informants
	OPS_KEY_SUPPORT = 8192,		// T: ready the next air support for the next left click
	OPS_KEY_BACK = 16384,		// Esc while a menu is open
	OPS_KEY_HITLIST = 32768,	// H: the officers' hit list, open or shut
	OPS_KEY_PRONE = 65536,		// C: lie down, or get up
	OPS_KEY_FLARE = 131072,		// F: flares, in the air
};

enum { OPS_TOGGLE_CAMERA, OPS_TOGGLE_SIGHT, OPS_TOGGLE_MOUSE, OPS_TOGGLES };	// F5, F6, F7

struct OpsInput {
	int Size;					// sizeof(OpsInput)
	int Focused;				// the game window is in front
	int Keys;					// OPS_KEY_ bits, only while focused
	int CursorX, CursorY;		// cursor in the game window's client area, pixels
	int Width, Height;			// the client area
	int Toggles[OPS_TOGGLES];	// presses so far of each toggle key
	int MouseFree;				// F7: the mouse is the game's again (menus, the sidebar)
	int AimDistance;			// cursor distance from the window centre, 1/256ths of half the window height
	int Digits;					// bit N: digit key N (1-9) held
	int ClickX, ClickY;			// the cursor pixel of the last click sent to the game for aiming
	int MenuClick, MenuClicks;	// the menu row last clicked (1 = first), and how many clicks so far
	int MarketClick, MarketClicks;	// the OPS_MARKET_ button last clicked, and how many clicks so far
};

enum { OPS_MENU_ROWS = 8, OPS_MARKERS = 8 };
enum { OPS_MARK_CONTRACT, OPS_MARK_WANTED, OPS_MARK_HOME };

struct OpsMarker {
	int Dir;					// bearing from the Commando, 0 north, 64 east (of 256)
	int Cells;					// how far
	int Kind;					// OPS_MARK_
	char Label[20];
};
enum { OPS_BUFF_SPRINT = 1, OPS_BUFF_SLOWMO = 2, OPS_BUFF_ARMOUR = 4, OPS_BUFF_PRONE = 8 };

enum { OPS_STOCKS = 5, OPS_GRAPH_POINTS = 60 };
// The stock market's buttons; those from OPS_MARKET_BUY on are one per company, added to the number.
enum { OPS_MARKET_OPEN = 400, OPS_MARKET_BUY = 410, OPS_MARKET_SELL = 420, OPS_MARKET_SELL_ALL = 430, OPS_MARKET_GRAPH = 440, OPS_MARKET_LINE = 450 };

struct OpsStock {
	char Name[20];
	int Price;					// per share
	int Change;					// percent since the market day began
	int Held;					// shares
	int Paid;					// what the shares held cost, fees included
};

struct OpsView {
	int Size;					// sizeof(OpsView)
	int Health, MaxHealth;		// 0 max hides the bar
	char Weapon[24];
	int Kills;
	int LineCount;
	char Lines[6][96];			// status and test readouts
	// The hotbar along the bottom
	int Cash;
	int Grenades, MaxGrenades;
	int Reload, GrenadeReload;	// percent of the wait still to go: 0 is ready
	int Buffs;					// OPS_BUFF_ bits, shown as badges above the hotbar
	int WeaponSlot, WeaponCount;	// which weapon is in hand, of how many
	int OwnedWeapons;			// bit N: weapon N can be picked
	char Support[32];			// the next air support ready to call ("" for none), and how many of all kinds
	int SupportCount;
	int SupportArmed;			// the next left click calls it in
	char Prompt[64];			// "E: weapons shop" and the like, above the hotbar
	// Vehicle the Commando is in
	char Vehicle[24];			// "" on foot
	int VehicleHealth, VehicleMaxHealth;
	// Objectives, top left
	int ObjectiveCount;
	char Objectives[4][96];
	// A menu in the middle of the screen: shops, contracts, the side to fight for
	int MenuCount;				// 0: no menu
	char MenuTitle[48];
	char MenuNote[96];
	char Menu[OPS_MENU_ROWS][72];
	int MenuEnabled;			// bit N: row N can be picked
	int MenuBreak;				// a heading goes above this row (1 = first); 0 for none
	char MenuBreakText[48];
	// The compass along the top: the way he faces, and where the contracts are
	int Heading;				// 0 north, 64 east (of 256); -1 hides the compass
	int MarkerCount;
	OpsMarker Markers[OPS_MARKERS];
	char Alt[24];				// what the right mouse button fires in this vehicle; "" for grenades
	int AltWait, AltReload;		// seconds until it is ready, and percent of the wait still to go
	int MapClicks;				// clicks the game has reported on the battlefield so far: one over the sidebar never is
	// The stock market: a small SM button until opened
	int MarketCount;			// companies listed; 0 hides the market
	int MarketOpen;
	int MarketProfit;			// realised profit and dividends
	int MarketLot, MarketCap, MarketFee;	// shares per trade, most held of one company, fee percent
	char MarketNews[96];
	OpsStock Stocks[OPS_STOCKS];
	int GraphOpen;				// the price graph is shown under the table
	int GraphMask;				// bit per company: its line is drawn
	int GraphCount;				// points in Graph, oldest first
	int GraphSeconds;			// time between points
	int Graph[OPS_STOCKS][OPS_GRAPH_POINTS];
};
#pragma pack(pop)

typedef int (__cdecl * Ops_Start_Proc)(void);
typedef void (__cdecl * Ops_Update_Proc)(const OpsView * view);
typedef int (__cdecl * Ops_Input_Proc)(OpsInput * input);		// 1 when filled in
typedef void (__cdecl * Ops_End_Proc)(int ended);				// 1: the match is over, hide now; 0: a new match
typedef int (__cdecl * Ops_Alive_Proc)(void);					// overlay running and game window found

#endif
