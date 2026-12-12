// Commando Ops: you are the Commando, moved with W A S D and firing where the mouse points.
// Every hook does nothing unless the map has a [CommandoOps] section.
#ifndef OPS_H
#define OPS_H

class HouseClass;
class TechnoClass;
class ObjectClass;
class FileClass;

namespace Ops {

bool Active(void);
void Read_Scenario(char const * ini_buffer);		// from Read_Scenario_Ini_File, before anything is placed
void AI(void);										// once per game frame, after Logic.AI()
#ifdef OPS_AIMLOG
void Log_Move(COORDINATE where);
#endif
bool Mouse(int input_event, COORDINATE where);		// a mouse input from the game; true: used here, the game ignores it
bool Sight_Blocked(TechnoClass const * shooter, TARGET target);	// enemies only fire with a clear line
int Scale_Damage(TechnoClass const * target, int damage, TechnoClass const * source);
int Weapon_Range(TechnoClass const * shooter, int range);	// longer ranges for a top-down shooter
TARGET Aim(TechnoClass const * shooter, TARGET target, WeaponType weapon);	// enemy fire can miss the Commando
bool Radar_On(HouseClass const * house);
bool Own_Turret(TechnoClass const * t);				// the turret of his ride follows the cursor: the game leaves it alone
bool Own_Posture(TechnoClass const * t);			// the Commando lies down and gets up only when told
bool Keep_Building(TechnoClass const * building);	// the player's radar post: no damage, no selling			// the radar map shows without a communications centre
bool Keep_House(HouseClass const * house);			// the player owns no buildings: never defeated for that
bool Slow_Skip(void);								// slow motion: true to skip this game update
bool Run_Over(TechnoClass * by, ObjectClass * victim);	// a vehicle drives over someone: true, spared (the Commando)
void Match_Ended(bool ended);
bool Save(FileClass & file);						// the mod's state, at the end of a saved game
bool Load(FileClass & file);

}

void Ops_Message(HouseClass * house, const char * text, float seconds);
void Ops_Center_Camera(HouseClass * house, COORDINATE where);

#endif
