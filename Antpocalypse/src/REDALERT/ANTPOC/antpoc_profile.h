/*
** What carries over between runs: best scores and the furthest wave reached, which drives unlocks.
** Kept in %APPDATA%\Antpocalypse\profile.ini on the host.
*/
#ifndef ANTPOC_PROFILE_H
#define ANTPOC_PROFILE_H

namespace Antpoc {

enum { PROFILE_TOP = 5 };

struct RunScore { int Wave, Kills, Level, Seconds; };

int Profile_Best_Wave(void);
void Profile_Reached_Wave(int wave);
int Profile_Record(char const * table, RunScore const & score);		// place in the table, 1 is best, 0 = not placed
int Profile_Top(char const * table, RunScore out[PROFILE_TOP]);

}

#endif
