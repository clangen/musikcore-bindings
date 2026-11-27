#pragma once
#include <windows.h>
#include <commctrl.h>

void ConfigureTransportBar(HWND bar);
LRESULT DrawTransportBar(const NMCUSTOMDRAW& draw, bool centered = false);
