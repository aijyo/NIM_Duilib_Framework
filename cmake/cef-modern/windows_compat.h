#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <algorithm>

// Windows GDI+ and the legacy UI headers use these names without qualification.
using std::max;
using std::min;
