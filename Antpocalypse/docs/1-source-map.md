# 1. Source file map

All new code is in `src/REDALERT/ANTPOC/`. Stock files carry only small calls into the `Antpoc` namespace. Every hook does nothing unless the map has an `[Antpocalypse]` section, so other maps play as stock.

| System | File | Hook |
|---|---|---|
| Activate, ant stats | `SCENARIO.CPP` (after Aftermath rules) | `Antpoc::Read_Scenario` |
| Match start, solo/co-op | `DLLInterface.cpp`, both start paths | `Antpoc::Start_Match` |
| Frame tick | `DLLInterface.cpp`, after `Logic.AI()` | `Antpoc::AI` |
| Upgrade cards | `DLLInterface.cpp` sidebar export and `CNC_Handle_Sidebar_Request` | `Antpoc_Export_Cards`, `Antpoc::Pick_Card` |
| Hotkeys | `DLLInterface.cpp` mod commands 1-4 | `Antpoc::Hotkey` |
| Ant size and color | `DLLInterface.cpp` object export (`Scale`, `RemapColor`) | `Antpoc::Ant_Look` |
| Messages, pings | `DLLInterface.cpp` | `Antpoc_Message`, `Antpoc_Ping` |
| Save/load | `DLLInterface.cpp` padding block; `SAVELOAD.CPP` | `Save_State`, `Load_State`, `Reapply_Rules` |
| Kills, XP, acid | `TECHNO.CPP` `Record_The_Kill` (also reached when crushed) | `Antpoc::On_Kill` |
| Armor scaling | `TECHNO.CPP` `Take_Damage` | `Antpoc::Scale_Damage` |
| Hero rockets, chain lightning | `TECHNO.CPP` `Fire_At` | `Antpoc::On_Fire` |
| Engineer captures | `INFANTRY.CPP`, where engineers repair | `Antpoc::Engineer_Entered` |
| Ruins that are normally not capturable (pillboxes) | `BUILDING.CPP` `Can_Capture`; `INFANTRY.CPP` `What_Action` | `Antpoc::Is_Ruin` |
| Banked drops | `HOUSE.CPP` `Place_Special_Blast`; `DLLInterface.cpp` special weapon export | `Antpoc::Use_Drop`, `Drop_Banked` |
| Run summary | `HOUSE.CPP` `MPlayer_Defeated` | `Antpoc::Run_Over` |
| Dual tech | `HOUSE.CPP` `Can_Build`; `OBJECT.CPP`, `VDATA.CPP` `Who_Can_Build_Me` | `Antpoc::Both_Tech` |
| Shared power | `HOUSE.CPP` `Power_Fraction` | `Antpoc::Adjust_Power` |
| Defeat | `HOUSE.CPP` `MPlayer_Defeated`, `Check_Pertinent_Structures` | `Antpoc::Humans_Alive` |
| Night sight | `MAP.CPP` `Sight_From` | `Antpoc::Scale_Sight` |
| Unreachable targets | `FOOT.CPP` `Mission_Hunt` | `Antpoc::Hunt_Fallback` |
| Nest size | `DLLInterface.cpp` object export (`Scale`) | `Antpoc::Nest_Scale` |
| Which aircraft ants hunt | `TECHNO.CPP` `Evaluate_Object` | `Antpoc::Ant_Can_Hunt_Air` |
| Missed shots at aircraft | `BULLET.CPP` `Bullet_Explodes` | `Antpoc::Air_Shot_Misses` |
| Ant roles, nest ants | `UNIT.H` `AntRole`, `AntNest` (two bytes of save padding) | |
| Ant weapons, projectile, warhead | `DEFINES.H`, `RULES.CPP`, `BBDATA.CPP` | `AntSpit`, `AntZap`, `AntFlak`, `AntFlame`, `AntBite` |

## Stock bugs fixed on the way
- Ants, Queen and larvae wrote past `HouseClass::UQuantity` / `BQuantity`.
- `1L << type` aliased for structures numbered 32 and up (a Queen set the Hospital bit).
- Sidebar strip allowed 76 entries in a 75-entry array.
- `KEYFBUFF.ASM`: `sub ecx, [offset x]` is assembled as a memory read by newer MASM and crashed the classic renderer.

## Found by testing
`HOUSE_BAD` never gets `Assign_Handicap`, so its speed, firepower and armor multipliers start at zero. `Start_Match` sets them.
