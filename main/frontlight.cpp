#include "frontlight.h"
#include "frontlight_levels.h"
#include "hardware.h"

#include <cstdio>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
constexpr gpio_num_t FRONTLIGHT_PIN = GPIO_NUM_11;
constexpr unsigned PWM_STEPS = 1024;
constexpr ledc_mode_t MODE = LEDC_LOW_SPEED_MODE;
constexpr ledc_channel_t CHANNEL = LEDC_CHANNEL_0;

bool set_level(unsigned percent)
{
    unsigned duty = (PWM_STEPS * percent + 50) / 100;
    return ledc_set_duty(MODE, CHANNEL, duty) == ESP_OK &&
           ledc_update_duty(MODE, CHANNEL) == ESP_OK;
}

void watch_button(void *)
{
    FrontlightLevels levels;
    while (true) {
        bool pressed;
        if (hardware_function_pressed(pressed) && levels.sample(pressed)) {
            if (set_level(levels.percent()))
                printf("KoRoFo frontlight: %u%%.\n", levels.percent());
            else
                puts("KoRoFo frontlight PWM update failed.");
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
}

bool frontlight_start()
{
    ledc_timer_config_t timer = {};
    timer.speed_mode = MODE;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.timer_num = LEDC_TIMER_0;
    timer.freq_hz = 500;
    timer.clk_cfg = LEDC_AUTO_CLK;
    if (ledc_timer_config(&timer) != ESP_OK) return false;

    ledc_channel_config_t channel = {};
    channel.gpio_num = FRONTLIGHT_PIN;
    channel.speed_mode = MODE;
    channel.channel = CHANNEL;
    channel.timer_sel = LEDC_TIMER_0;
    channel.duty = 0;
    channel.hpoint = 0;
    if (ledc_channel_config(&channel) != ESP_OK) return false;
    return xTaskCreate(watch_button, "korofo_frontlight", 3072, nullptr, 3, nullptr) == pdPASS;
}
