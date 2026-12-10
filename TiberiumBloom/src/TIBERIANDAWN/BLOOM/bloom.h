// Tiberium Bloom: singleplayer survival where the Tiberium is the enemy.
// Every hook does nothing unless the map has a [TiberiumBloom] section.
#ifndef BLOOM_H
#define BLOOM_H

class HouseClass;

namespace Bloom {

bool Active(void);
void Read_Scenario(char const * ini_buffer);		// from Read_Scenario_Ini_File, before anything is placed
void AI(void);										// once per game frame, after Logic.AI()
int Tiberium_Shape(int cell, int shape);			// the frame drawn for a Tiberium cell
bool Pause_Tick(void);								// every frame before the game logic; true holds the game still
void On_Kill(class TechnoClass * victim, class TechnoClass * source);
void On_Harvest(class TechnoClass * harvester, int density, int amount);	// Complex Economy hooks
int Refinery_Bail(class BuildingClass * refinery, class TechnoClass * harvester, int bail);
void Overflow(class HouseClass * house, long lost);
int Scale_Damage(class TechnoClass const * target, int damage);
void Match_Ended(bool ended);						// tells the overlay to hide now, or that a new match is starting
bool Run_Over(void);								// the player is beaten; true holds the match open for the summary
void Save_State(unsigned char * buffer, int size);	// the run, inside the save game's spare room
void Load_State(unsigned char const * buffer, int size);
int Rearm(class TechnoClass const * shooter, int delay);		// upgraded defences fire faster
int Defence_Damage(class TechnoClass const * source, int damage);	// and hit harder
int Hero_Damage(class TechnoClass const * target, class TechnoClass const * source, WarheadType warhead, int damage);
bool Ignores(class TechnoClass const * attacker, class ObjectClass const * object);	// Visceroids leave harvesters alone: no targeting, no damage
int Blast_Damage(class TechnoClass const * target, class TechnoClass const * source, int damage);	// Chain Reaction
bool Toxic_Immune(class TechnoClass const * soldier);	// Toxic Immunity: no harm from walking through Tiberium
int Repair_Cost(class TechnoClass const * building, int cost);	// Rapid Response: free repairs
void On_Air_Strike(class HouseClass * house, CELL cell);	// Defoliant Run

}

void Bloom_Message(HouseClass * house, const char * text, float seconds);
void On_Ping(const HouseClass * player_ptr, COORDINATE coord);

#endif
