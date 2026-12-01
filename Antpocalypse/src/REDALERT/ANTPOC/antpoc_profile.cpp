#include "../function.h"		// win32lib has a function.h too
#include "antpoc_profile.h"

namespace Antpoc {

// Empty when there is nowhere to keep a profile; everything below then behaves as if nothing was ever saved.
static char const * Path(void)
{
	static char path[MAX_PATH];
	path[0] = 0;
#ifdef ANTPOC_TEST
	char const * test = getenv("ANTPOC_PROFILE");
	if (test != NULL && strlen(test) < sizeof(path)) strcpy(path, test);
#else
	char const * base = getenv("APPDATA");
	if (base != NULL && strlen(base) + 32 < sizeof(path)) {
		sprintf(path, "%s\\Antpocalypse", base);
		CreateDirectoryA(path, NULL);
		strcat(path, "\\profile.ini");
	}
#endif
	return path;
}

int Profile_Best_Wave(void)
{
	char const * path = Path();
	return path[0] ? GetPrivateProfileIntA("Unlocks", "BestWave", 0, path) : 0;
}

void Profile_Reached_Wave(int wave)
{
	char const * path = Path();
	if (path[0] == 0 || wave <= Profile_Best_Wave()) return;
	char text[16];
	sprintf(text, "%d", wave);
	WritePrivateProfileStringA("Unlocks", "BestWave", text, path);
}

int Profile_Top(char const * table, RunScore out[PROFILE_TOP])
{
	char const * path = Path();
	int count = 0;
	for (int i = 0; i < PROFILE_TOP && path[0]; i++) {
		char key[8], text[64];
		sprintf(key, "%d", i + 1);
		GetPrivateProfileStringA(table, key, "", text, sizeof(text), path);
		RunScore s;
		if (sscanf(text, "%d %d %d %d", &s.Wave, &s.Kills, &s.Level, &s.Seconds) != 4) break;
		out[count++] = s;
	}
	return count;
}

static bool Better(RunScore const & a, RunScore const & b)
{
	return a.Wave != b.Wave ? a.Wave > b.Wave : a.Kills > b.Kills;
}

int Profile_Record(char const * table, RunScore const & score)
{
	char const * path = Path();
	if (path[0] == 0) return 0;
	RunScore top[PROFILE_TOP + 1];
	int count = Profile_Top(table, top);
	int at = 0;
	while (at < count && !Better(score, top[at])) at++;
	if (at >= PROFILE_TOP) return 0;
	for (int i = min(count, PROFILE_TOP - 1); i > at; i--) top[i] = top[i - 1];
	top[at] = score;
	count = min(count + 1, (int)PROFILE_TOP);
	for (int i = 0; i < count; i++) {
		char key[8], text[64];
		sprintf(key, "%d", i + 1);
		sprintf(text, "%d %d %d %d", top[i].Wave, top[i].Kills, top[i].Level, top[i].Seconds);
		WritePrivateProfileStringA(table, key, text, path);
	}
	return at + 1;
}

}
