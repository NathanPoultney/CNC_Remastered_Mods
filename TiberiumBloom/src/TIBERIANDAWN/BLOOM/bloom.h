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

}

void Bloom_Message(HouseClass * house, const char * text, float seconds);
void On_Ping(const HouseClass * player_ptr, COORDINATE coord);

#endif
