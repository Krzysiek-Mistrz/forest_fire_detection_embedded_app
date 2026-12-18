/**
 * @file lora_app.h
 * @brief STM32 node radio task
 */
#ifndef LORA_APP_H
#define LORA_APP_H

/**
 * @brief radio task: mesh rx & forwarding, sends measurements & positions 4m the sensor task
 * @param argument unused
 * @note logs go 2 USART2 (ST-LINK VCP, 115200)
 */
void LoraAppTask(void *argument);

#endif
