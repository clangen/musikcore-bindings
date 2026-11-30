#pragma once
#include <windows.h>

// Returns a borrowed icon for the requested pixel size, shared by the WTL UI thread.
HICON AppIcon(const wchar_t* name, int size);
HICON AppIcon(const wchar_t* name, int size, COLORREF color);
