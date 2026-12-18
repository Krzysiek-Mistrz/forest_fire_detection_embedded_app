/**
 * @file logger.h
 * @brief LOG() macro, STM32 (HAL) -> UART2 (ST-LINK VCP), anything else -> printf
 */
#pragma once

#include <stdio.h>

// an app can define its own LOG b4 including this
#ifndef LOG

#if defined(USE_HAL_DRIVER)
#include <stdarg.h>
#include "usart.h"

/**
 * @brief printf over UART2
 * @param fmt printf format, max 160 B per call
 */
static void log_printf(const char *fmt, ...)
{
    char line[160]; // on stack, so 2 tasks dont overwrite each others line
    va_list args;
    va_start(args, fmt);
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
#else
#define LOG printf
#endif

#endif
