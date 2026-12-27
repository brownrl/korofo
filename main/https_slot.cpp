#include "https_slot.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace {
StaticSemaphore_t storage;
SemaphoreHandle_t slot = nullptr;
}

bool https_slot_init()
{
    if (!slot) slot = xSemaphoreCreateMutexStatic(&storage);
    return slot != nullptr;
}

bool https_slot_take() { return slot && xSemaphoreTake(slot, portMAX_DELAY) == pdTRUE; }
void https_slot_give() { xSemaphoreGive(slot); }
