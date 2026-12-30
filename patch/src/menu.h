#pragma once
#include "types.h"

// menu.cpp: the picture on a battle's vehicle button becomes a skateboard in the team's colour.
void ShowBoardIcon(u8* control, const char* pane, bool blue);

// battle.cpp, only for battles. The player's vehicle is the skateboard, not the Standard Kart: chosen,
// under the cursor, and for the message that is being looked up.
bool PicksSkateboard(u32 player);
bool ShowsSkateboard(u32 player);
bool NamesSkateboard();
