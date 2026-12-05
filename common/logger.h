#pragma once

#include <stdio.h>

// @brief logging macro, app can define its own LOG...
#ifndef LOG

static void log_printf(const char *fmt, ...)
{
    static char line[320];
    va_list args;
    va_start(args, fmt);
    // vsnprintf returns the number of characters that would have been written if enough space had been available
    int n = vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);

    if (n > 0) {
        if (n >= (int)sizeof(line)) {
            n = sizeof(line) - 1;
        }

        HAL_UART_Transmit(&huart2, (uint8_t *)line, (uint16_t)n, 100);
    }
}

#define LOG log_printf
#endif
