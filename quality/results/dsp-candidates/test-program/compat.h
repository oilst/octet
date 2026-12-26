#pragma once
#include <cstdio>
#include <cstring>
inline void strcpy_s(char* d, int n, const char* s) { snprintf(d, size_t(n), "%s", s); }
#define sprintf_s snprintf
