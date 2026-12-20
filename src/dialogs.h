#pragma once
#include "catalog.h"
#include <windows.h>
#include <optional>

Text controlText(HWND h);
Text trim(Text s);
void showError(HWND owner, const std::exception &error);
std::optional<Text> collectionDialog(HWND owner, const Text &initial, bool section = false);
bool movieDialog(HWND owner, Catalog &catalog, Movie &movie, const std::filesystem::path &dataDir);
void episodeDialog(HWND owner, Catalog &catalog, const Movie &movie);
