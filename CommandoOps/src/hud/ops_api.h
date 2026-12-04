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
};

enum { OPS_TOGGLE_CAMERA, OPS_TOGGLE_SIGHT, OPS_TOGGLE_CALIBRATE, OPS_TOGGLES };	// F5, F6, F7

struct OpsInput {
	int Size;					// sizeof(OpsInput)
	int Focused;				// the game window is in front
	int Keys;					// OPS_KEY_ bits, only while focused
	int CursorX, CursorY;		// cursor in the game window's client area, pixels
	int Width, Height;			// the client area
	int Toggles[OPS_TOGGLES];	// presses so far of each toggle key
};

struct OpsView {
	int Size;					// sizeof(OpsView)
	int Health, MaxHealth;		// 0 max hides the bar
	char Weapon[24];
	int Kills;
	int LineCount;
	char Lines[6][96];			// status and test readouts
};
#pragma pack(pop)

typedef int (__cdecl * Ops_Start_Proc)(void);
typedef void (__cdecl * Ops_Update_Proc)(const OpsView * view);
typedef int (__cdecl * Ops_Input_Proc)(OpsInput * input);		// 1 when filled in
typedef void (__cdecl * Ops_End_Proc)(int ended);				// 1: the match is over, hide now; 0: a new match
typedef int (__cdecl * Ops_Alive_Proc)(void);					// overlay running and game window found

#endif
