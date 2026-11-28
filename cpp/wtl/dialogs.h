#pragma once
#include <windows.h>
#include <optional>
#include <string>
std::optional<std::wstring> PlaylistName(HWND parent, std::wstring initial);
#include <musikcore/playback.hpp>
void AudioSettings(HWND parent, musik::core::api::Playback& playback);

void EqualizerSettings(HWND parent);
HWND CreateDockedEqualizer(HWND parent);
void ConfigurePlugins(HWND parent);

#include <musikcore/indexer.hpp>
void ManageFolders(HWND parent, musik::core::api::Indexer& indexer);
