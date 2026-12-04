#pragma once

#include <stdio.h>

// @brief logging macro, app can define its own LOG...
#ifndef LOG
#define LOG printf
#endif
