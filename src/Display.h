#pragma once


//Includes
#include "Shared.h"
struct HINSTANCE__;


//The window. Runs on the program's first thread (the window thread):
//turns key presses into input events for the game thread, and 60 times
//per second reads the shared numbers and draws what each thread is doing.
//Returns when the window is closed.
int RunDisplay(HINSTANCE__* Instance, SharedChannels& Channels, SharedStats& Stats);
