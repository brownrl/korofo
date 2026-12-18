#include "touch_input.h"
#include "boot_button.h"

#include <cstdio>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

namespace {
i2c_master_dev_handle_t touch = nullptr;
bool home_down = false;
unsigned previous_count = 0;
QueueHandle_t events = nullptr;
KoRoFoInput poll();
void input_task(void *)
{
    BootButton boot;
    while (true) {
        KoRoFoInput event = poll();
        event.clean_screen = boot.sample(gpio_get_level(GPIO_NUM_0) == 0);
        if (event.home || event.touch || event.clean_screen) xQueueSend(events, &event, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
}

bool touch_input_init(i2c_master_bus_handle_t bus)
{
    // BOOT is GPIO0. Configure it only after the application has started.
    gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
    gpio_set_pull_mode(GPIO_NUM_0, GPIO_PULLUP_ONLY);
    events = xQueueCreate(8, sizeof(KoRoFoInput));
    if (!events) return false;

    // Match the GT911 reset/address selection used by the LilyGO prototype.
    gpio_set_level(GPIO_NUM_9, 0);
    gpio_set_level(GPIO_NUM_3, 0);
    gpio_set_direction(GPIO_NUM_9, GPIO_MODE_OUTPUT);
    gpio_set_direction(GPIO_NUM_3, GPIO_MODE_OUTPUT);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(GPIO_NUM_9, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_direction(GPIO_NUM_3, GPIO_MODE_INPUT);
    vTaskDelay(pdMS_TO_TICKS(60));
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = 0x5d;
    config.scl_speed_hz = 100000;
    bool touch_ready = i2c_master_probe(bus, 0x5d, 50) == ESP_OK &&
        i2c_master_bus_add_device(bus, &config, &touch) == ESP_OK;
    if (xTaskCreate(input_task, "korofo_input", 3072, nullptr, 3, nullptr) != pdPASS) return false;
    return touch_ready;
}

namespace {
KoRoFoInput poll()
{
    KoRoFoInput event = {};
    if (!touch) return event;
    const uint8_t reg[] = {0x81, 0x4e};
    uint8_t status;
    if (i2c_master_transmit_receive(touch, reg, sizeof(reg), &status, 1, 50) != ESP_OK || !(status & 0x80))
        return event;
    unsigned count = status & 0x0f;
    bool home = status & 0x10;
    event.home = home && !home_down;
    home_down = home;
    if (count && !previous_count) {
        const uint8_t point_reg[] = {0x81, 0x4f};
        uint8_t point[8];
        if (i2c_master_transmit_receive(touch, point_reg, sizeof(point_reg), point, sizeof(point), 50) == ESP_OK) {
            event.x = point[1] | (point[2] << 8);
            event.y = point[3] | (point[4] << 8);
            event.touch = event.x < 540 && event.y < 960;
        }
    }
    const uint8_t ack[] = {0x81, 0x4e, 0};
    i2c_master_transmit(touch, ack, sizeof(ack), 50);
    previous_count = count;
    return event;
}

}

bool touch_input_take(KoRoFoInput &event)
{
    return events && xQueueReceive(events, &event, 0) == pdTRUE;
}
