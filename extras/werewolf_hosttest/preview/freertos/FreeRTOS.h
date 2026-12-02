#pragma once
#include <stdint.h>
#include <stddef.h>
typedef void* QueueHandle_t; typedef uint32_t TickType_t; typedef int BaseType_t;
#define pdTRUE 1
#define pdMS_TO_TICKS(x) ((TickType_t)(x))
QueueHandle_t xQueueCreate(int, size_t); BaseType_t xQueueSend(QueueHandle_t, const void*, TickType_t); BaseType_t xQueueReceive(QueueHandle_t, void*, TickType_t);
void vTaskDelay(TickType_t); void vTaskDelayUntil(TickType_t*, TickType_t); TickType_t xTaskGetTickCount();
