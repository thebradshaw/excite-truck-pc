// Stand-in for WiiCompiled's runtime_log.h, so the launcher can build the Wii Remote platform code
// (wiimote_platform_*.cpp, copied unchanged from WiiCompiled's runtime/src/wiimote, GPL-3.0) on its
// own. Its log lines go to stderr.
#pragma once

#include <iostream>

#define RT_TAG_HLE 0
#define RT_LOG(tag) (std::clog << "[wiimote] ")
