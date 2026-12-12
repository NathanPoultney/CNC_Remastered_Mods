/*
** Antpocalypse: Endless Survival -- hooks called from the stock engine.
**
** The Remastered DLL runs ONE simulation on the host, so nothing here needs lockstep handling. All
** gameplay randomness still goes through Scen.RandomNumber so a run is reproducible from its seed.
*/
#ifndef ANTPOC_H
#define ANTPOC_H

class CCINIClass;
class HouseClass;
class TechnoClass;
class FootClass;
class UnitClass;

namespace Antpoc {

enum { CARD_ID_BASE = 200 };		// sidebar BuildableIDs at or above this are upgrade cards

enum AntRoleType { ROLE_NONE, ROLE_WARRIOR, ROLE_FIRE, ROLE_SCOUT, ROLE_SAPPER, ROLE_QUEEN, ROLE_COUNT };

// Lifecycle
bool Active(void);							// is this match on a survival map?
void Read_Scenario(CCINIClass & ini);		// before the map's own rules, so the map can override ours
void Reapply_Rules(void);					// after a saved game re-reads the stock rules
void Start_Match(void);
bool Pause_Tick(void);						// once per frame, before AI: true = hold the simulation still
void AI(void);								// once per game frame
void Save_State(unsigned char * buffer, int size);
void Load_State(unsigned char const * buffer, int size);

// Engine rules
int Humans_Alive(void);
bool Run_Over(void);						// the last human is out: true = the end is held back for the summary screen
bool Both_Tech(HouseClass const * house);
void Adjust_Power(HouseClass const * house, int & power, int & drain);
int Scale_Damage(TechnoClass * victim, int damage, int warhead, TechnoClass const * source = 0);
int Scale_Sight(HouseClass const * house, int range);
void On_Kill(TechnoClass * victim, TechnoClass * source);
void On_Fire(TechnoClass * shooter, unsigned long target_coord, int warhead);
bool Is_Ruin(TechnoClass const * building);			// part of the old base, still waiting for an Engineer
bool Ant_Can_Hunt_Air(TechnoClass const * ant, TechnoClass const * aircraft);	// true for anything that is not an ant
bool Ant_Ignores(TechnoClass const * ant, void const * object);
int Rearm(TechnoClass const * t, int delay);		// upgraded defences fire faster
bool Coils_Overcharged(TechnoClass const * building);	// Overcharged Coils: this Tesla Coil ignores low power
int Wall_Damage(int cell, int damage, TechnoClass const * source);	// an ant biting a wall: Hardened Walls, Napalm Moat
void On_Exit(TechnoClass * object);				// a unit leaves a factory: Veteran Corps		// ants leave harvesters alone (object: an ObjectClass)
bool Air_Shot_Misses(void);
void Hunt_Fallback(FootClass * unit);
bool Engineer_Entered(TechnoClass * engineer, TechnoClass * building);		// true = this was a capture, not a repair
char const * Drop_Asset(HouseClass const * house);			// the card a banked drop shows as in the sidebar
bool Drop_Banked(HouseClass const * house);					// the sonar slot is holding a reinforcement drop
bool Use_Drop(HouseClass * house, int cell);
int XP_Pips(TechnoClass const * object);		// filled segments of a ten-segment bar, or -1 for no bar
char const * Commander_Name(TechnoClass const * object);	// hover name with the current level, or NULL
int Nest_Scale(TechnoClass const * building);			// drawing scale of a nest, 0 = not one
void Ant_Look(UnitClass const * unit, int & scale, int & color);

// Cards
enum { MAX_SIDEBAR_CARDS = 6 };
int Offered_Cards(HouseClass const * house, int ids[MAX_SIDEBAR_CARDS]);
int Card_Cost(HouseClass const * house, int buildable_id);
char const * Card_Asset(int buildable_id);
bool Pick_Card(HouseClass * house, int buildable_id);
void Hotkey(HouseClass * house, int index);

}

#endif
