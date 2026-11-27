#pragma once
#include <windows.h>

class Spectrum;

void DrawSummaryBar(HDC target, RECT bounds, HFONT font, const wchar_t* caption, const Spectrum* spectrum, bool playing,
    int shadowOffset);
