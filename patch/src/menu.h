#pragma once
#include "types.h"

// menu.cpp
bool MenuCanSkate();        // the menu of a section for one or more local players, and there are animations
bool MenuShowsSkateboard(); // ... and in the chosen mode there are skateboards
// The picture on a battle's vehicle button becomes a skateboard in the team's colour.
void ShowBoardIcon(u8* control, const char* pane, bool blue);

// vehicles.cpp. The player's vehicle is the skateboard, not the Standard Kart: chosen, under the cursor,
// and for the message that is being looked up.
bool PicksSkateboard(u32 player);
bool ShowsSkateboard(u32 player);
bool NamesSkateboard();
bool TakesBoardPicture(u8* model); // MenuKartModel of the Standard Kart; once per frame
void ForgetVehiclePages();
