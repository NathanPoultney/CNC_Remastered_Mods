// Headless driver for RedAlert.dll: plays the part InstanceServerG.exe plays, with no client.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <algorithm>
#include <vector>
typedef unsigned __int64 uint64;
typedef __int64 int64;
#include "../../src/REDALERT/DLLInterface.h"

typedef void(__cdecl* Callback)(const EventCallbackStruct&);
static HMODULE Dll;
static int Messages, GameOvers, CurFrame;
static bool Verbose, Events;

template <class T> static T Sym(const char* n, bool required = true)
{
	T p = reinterpret_cast<T>(GetProcAddress(Dll, n));
	if (!p && required) { printf("FATAL missing export %s\n", n); exit(2); }
	return p;
}

static void __cdecl OnEvent(const EventCallbackStruct& e)
{
	switch (e.EventType) {
	case CALLBACK_EVENT_MESSAGE:
		++Messages;
		if (Verbose) printf("[f%d] MSG p=%lld id=%lld: %s\n", CurFrame, e.GlyphXPlayerID, e.Message.MessageParam1, e.Message.Message);
		break;
	case CALLBACK_EVENT_GAME_OVER:
		++GameOvers;
		printf("[f%d] GAME OVER mp=%d", CurFrame, e.GameOver.Multiplayer);
		for (int i = 0; i < e.GameOver.MultiPlayerTotalPlayers && i < GAME_OVER_MULTIPLAYER_MAX_PLAYERS_TRACKED; ++i)
			printf(" [%d win=%d]", i, (int)e.GameOver.MultiPlayerPlayersData[i].IsWinner);
		printf("\n");
		break;
	case CALLBACK_EVENT_DEBUG_PRINT:
		if (Verbose) printf("DBG %s\n", e.DebugPrint.PrintString);
		break;
	case CALLBACK_EVENT_SOUND_EFFECT:
		if (Events) printf("[f%d] SOUND %.16s at %d,%d\n", CurFrame, e.SoundEffect.SoundEffectName, e.SoundEffect.PixelX, e.SoundEffect.PixelY);
		break;
	case CALLBACK_EVENT_SPEECH:
		if (Events) printf("[f%d] SPEECH %.16s\n", CurFrame, e.Speech.SpeechName);
		break;
	default:
		break;
	}
}

static LONG WINAPI OnCrash(EXCEPTION_POINTERS* x)
{
	DWORD a = (DWORD)x->ExceptionRecord->ExceptionAddress;
	printf("CRASH code=%08lx addr=%08lx rva=%08lx frame=%d\nstack rvas:", x->ExceptionRecord->ExceptionCode, a, a - (DWORD)Dll, CurFrame);
	DWORD* sp = (DWORD*)x->ContextRecord->Esp;
	for (int i = 0, n = 0; i < 400 && n < 24; ++i) {
		DWORD v = sp[i];
		if (v > (DWORD)Dll + 0x1000 && v < (DWORD)Dll + 0x120000) { printf(" %08lx", v - (DWORD)Dll); ++n; }
	}
	printf("\n");
	fflush(stdout);
	ExitProcess(3);
}

struct Step { int frame; std::string cmd; int a, b; bool done; };

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	std::string dll, data, dir, map, script;
	int humans = 1, ais = 0, frames = 1000, house0 = 0, house1 = 2, credits = 10000, stateEvery = 15, mustEnd = 0, slowMs = 0;
	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		if (a == "-v") { Verbose = true; continue; }
		if (i + 1 >= argc) { printf("missing value for %s\n", a.c_str()); return 2; }
		std::string v = argv[++i];
		if (a == "--dll") dll = v;
		else if (a == "--data") data = v;
		else if (a == "--dir") dir = v;
		else if (a == "--map") map = v;
		else if (a == "--script") script = v;
		else if (a == "--humans") humans = atoi(v.c_str());
		else if (a == "--ai") ais = atoi(v.c_str());
		else if (a == "--frames") frames = atoi(v.c_str());
		else if (a == "--house") house0 = atoi(v.c_str());
		else if (a == "--house2") house1 = atoi(v.c_str());
		else if (a == "--credits") credits = atoi(v.c_str());
		else if (a == "--end") mustEnd = atoi(v.c_str());	// 1 = the match must reach game over
		else if (a == "--times") slowMs = atoi(v.c_str());
		else if (a == "--events") Events = atoi(v.c_str()) != 0;	// 1 = print sounds, speech and each new kind of object
		else if (a == "--state") stateEvery = atoi(v.c_str());
		else { printf("unknown arg %s\n", a.c_str()); return 2; }
	}
	SetUnhandledExceptionFilter(OnCrash);
	Dll = LoadLibraryA(dll.c_str());
	if (!Dll) { printf("FATAL LoadLibrary %lu\n", GetLastError()); return 2; }
	auto Version = Sym<unsigned(__cdecl*)(unsigned)>("CNC_Version");
	auto Init = Sym<void(__cdecl*)(const char*, Callback)>("CNC_Init");
	auto SetMP = Sym<bool(__cdecl*)(int, CNCMultiplayerOptionsStruct&, int, CNCPlayerInfoStruct*, int)>("CNC_Set_Multiplayer_Data");
	auto StartCustom = Sym<bool(__cdecl*)(const char*, const char*, const char*, int, bool)>("CNC_Start_Custom_Instance");
	auto Advance = Sym<bool(__cdecl*)(uint64)>("CNC_Advance_Instance");
	auto GetState = Sym<bool(__cdecl*)(GameStateRequestEnum, uint64, unsigned char*, unsigned)>("CNC_Get_Game_State");
	auto Sidebar = Sym<void(__cdecl*)(SidebarRequestEnum, uint64, int, int, short, short)>("CNC_Handle_Sidebar_Request");
	auto SwitchAI = Sym<void(__cdecl*)(uint64)>("CNC_Handle_Player_Switch_To_AI");
	auto SaveLoad = Sym<bool(__cdecl*)(bool, const char*, const char*)>("CNC_Save_Load");
	auto Test = Sym<int(__cdecl*)(const char*, int, int, char*, int)>("ANTPOC_Test_Command", false);
	printf("api %x\n", Version(CNC_DLL_API_VERSION));
	auto Config = Sym<void(__cdecl*)(const CNCRulesDataStruct&)>("CNC_Config");
	Init(("-CD" + data).c_str(), OnEvent);

	// The server supplies difficulty multipliers; without this every house bias is zero and nothing can be hurt.
	CNCRulesDataStruct rules;
	memset(&rules, 0, sizeof rules);
	for (int i = 0; i < 3; ++i) {
		CNCDifficultyDataStruct& d = rules.Difficulties[i];
		d.FirepowerBias = d.GroundspeedBias = d.AirspeedBias = d.ArmorBias = d.ROFBias = d.CostBias = d.BuildSpeedBias = 1.0f;
		d.RepairDelay = 0.02f; d.BuildDelay = 0.03f; d.IsWallDestroyer = d.IsContentScan = true;
	}
	Config(rules);

	CNCMultiplayerOptionsStruct o;
	memset(&o, 0, sizeof o);
	o.MPlayerCount = humans; o.MPlayerBases = 1; o.MPlayerCredits = credits; o.MPlayerTiberium = 1;
	o.EnableSuperweapons = true; o.MPlayerAftermathUnits = true; o.IsMCVDeploy = true; o.MPlayerUnitCount = 1;
	static CNCPlayerInfoStruct p[8];
	for (int i = 0; i < humans + ais; ++i) {
		sprintf(p[i].Name, "%s%d", i < humans ? "Player" : "AI", i);
		p[i].House = (unsigned char)(i == 0 ? house0 : house1);
		p[i].ColorIndex = i; p[i].GlyphxPlayerID = 1000 + i; p[i].Team = i;
		p[i].StartLocationIndex = i; p[i].IsAI = i >= humans;
	}
	if (!SetMP(0, o, humans + ais, p, 8)) { printf("FATAL SetMP\n"); return 2; }
	if (!StartCustom(data.c_str(), dir.c_str(), map.c_str(), 7, true)) { printf("FATAL StartCustom\n"); return 2; }
	printf("started\n");

	std::vector<Step> steps;
	if (!script.empty()) {
		FILE* f = fopen(script.c_str(), "r");
		char line[256];
		if (!f) { printf("FATAL script\n"); return 2; }
		while (fgets(line, sizeof line, f)) {
			char cmd[64]; int fr, a = 0, b = 0;
			if (line[0] != '#' && sscanf(line, "%d %63s %d %d", &fr, cmd, &a, &b) >= 2) {
				Step s; s.frame = fr; s.cmd = cmd; s.a = a; s.b = b; s.done = false; steps.push_back(s);
			}
		}
		fclose(f);
	}

	const unsigned BUF = 4 * 1024 * 1024;
	std::vector<unsigned char> buf(BUF);
	int fails = 0, maxObj = 0;
	std::vector<std::pair<double, int>> times;		// --times 1: how long each game frame took
	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	for (CurFrame = 0; CurFrame < frames; ++CurFrame) {
		for (size_t si = 0; si < steps.size(); ++si) {
			Step& s = steps[si];
			if (s.frame != CurFrame) continue;
			s.done = true;
			if (s.cmd == "card" || s.cmd == "list") {		// card P SLOT: click the SLOTth card on offer, through the real sidebar path
				if (!GetState(GAME_STATE_SIDEBAR, 1000 + s.a, &buf[0], BUF)) { ++fails; continue; }
				CNCSidebarStruct* sb = (CNCSidebarStruct*)&buf[0];
				int n = sb->EntryCount[0] + sb->EntryCount[1], slot = 0, type = -1, id = -1;
				if (s.cmd == "list") printf("[f%d] sidebar p%d:", CurFrame, s.a);
				for (int k = 0; k < n; ++k) {
					CNCSidebarEntryStruct& e = sb->Entries[k];
					if (s.cmd == "list") printf(" %.16s(%d/%d $%d)", e.AssetName, e.BuildableType, e.BuildableID, e.Cost);
					else if (e.BuildableID >= 200 && slot++ == s.b) { type = e.BuildableType; id = e.BuildableID; printf("[f%d] click p%d %.16s\n", CurFrame, s.a, e.AssetName); }
				}
				if (s.cmd == "list") printf(" credits=%d timer=%d\n", sb->Credits, sb->MissionTimer);
				else if (id >= 0) Sidebar(SIDEBAR_REQUEST_START_CONSTRUCTION, 1000 + s.a, type, id, 0, 0);
				else printf("[f%d] no card in slot %d\n", CurFrame, s.b);
			}
			else if (s.cmd == "switchai") SwitchAI(1000 + s.a);
			else if (s.cmd == "save") printf("[f%d] save=%d\n", CurFrame, SaveLoad(true, "harness.sav", "GAME_GLYPHX_MULTIPLAYER"));
			else if (s.cmd == "load") printf("[f%d] load=%d\n", CurFrame, SaveLoad(false, "harness.sav", "GAME_GLYPHX_MULTIPLAYER"));
			else if (Test) {
				char out[4096] = "";
				int r = Test(s.cmd.c_str(), s.a, s.b, out, sizeof out);
				printf("[f%d] %s %d %d -> %d %s\n", CurFrame, s.cmd.c_str(), s.a, s.b, r, out);
				if (s.cmd.compare(0, 6, "expect") == 0 && !r) ++fails;
			}
			else { printf("no test export for %s\n", s.cmd.c_str()); ++fails; }
		}
		LARGE_INTEGER t0, t1;
		QueryPerformanceCounter(&t0);
		bool going = Advance(0);
		QueryPerformanceCounter(&t1);
		if (slowMs) times.push_back(std::make_pair((t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart, CurFrame));
		if (!going) { printf("[f%d] advance returned false\n", CurFrame); break; }
		if (stateEvery && CurFrame % stateEvery == 0) {
			for (int h = 0; h < humans; ++h) {
				if (!GetState(GAME_STATE_LAYERS, 1000 + h, &buf[0], BUF)) { printf("[f%d] LAYERS failed p%d\n", CurFrame, h); ++fails; }
				else { int n = ((CNCObjectListStruct*)&buf[0])->Count; if (n > maxObj) maxObj = n;
					CNCObjectListStruct* ol = (CNCObjectListStruct*)&buf[0];
					for (int k = 0; Events && k < n; ++k) {
						static std::vector<std::string> seen;
						std::string name(ol->Objects[k].AssetName, strnlen(ol->Objects[k].AssetName, CNC_OBJECT_ASSET_NAME_LENGTH));
						if (std::find(seen.begin(), seen.end(), name) == seen.end()) { seen.push_back(name); printf("[f%d] NEW %s type=%d\n", CurFrame, name.c_str(), (int)ol->Objects[k].Type); }
					} }
				if (!GetState(GAME_STATE_SIDEBAR, 1000 + h, &buf[0], BUF)) { printf("[f%d] SIDEBAR failed p%d\n", CurFrame, h); ++fails; }
				GetState(GAME_STATE_SHROUD, 1000 + h, &buf[0], BUF);
				GetState(GAME_STATE_PLAYER_INFO, 1000 + h, &buf[0], BUF);
			}
		}
	}
	for (size_t si = 0; si < steps.size(); ++si)
		if (!steps[si].done) { printf("SKIPPED step failed: frame %d %s\n", steps[si].frame, steps[si].cmd.c_str()); ++fails; }
	if (!times.empty()) {
		std::sort(times.begin(), times.end());
		size_t n = times.size();
		double sum = 0;
		for (size_t i = 0; i < n; ++i) sum += times[i].first;
		printf("TIMES ms mean=%.2f p50=%.2f p95=%.2f p99=%.2f p99.9=%.2f worst:", sum / n, times[n / 2].first, times[n * 95 / 100].first, times[n * 99 / 100].first, times[n * 999 / 1000].first);
		for (size_t i = n; i-- > 0 && i + 8 >= n; ) printf(" %.1f@%d", times[i].first, times[i].second);
		printf("\n");
	}
	if ((mustEnd != 0) != (GameOvers > 0)) { printf("game over failed: expected %d\n", mustEnd); ++fails; }
	printf("DONE frames=%d messages=%d gameovers=%d maxobjects=%d objbytes=%u fails=%d\n", CurFrame, Messages, GameOvers, maxObj, (unsigned)(maxObj * sizeof(CNCObjectStruct)), fails);
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), fails ? 1 : 0);	// skip DLL static teardown
}
