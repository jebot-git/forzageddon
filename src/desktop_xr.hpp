#pragma once
#include "game.hpp"
#include <filesystem>

namespace fz {
// Returns -1 if desktop fallback was requested and no XR session was available.
int playOpenXR(const std::filesystem::path& assets, Mode mode, bool strict, int frameLimit = 0, const Environment& initialEnvironment = {}, int route = 0, int garage = -1, bool startMap = false, bool startMenu = true, bool startService = false, bool startOnline = false);
}
