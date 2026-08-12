/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>

#include "bsp/esp32_s31_vision.h"
#include "driver/gpio.h"

static bool s_initialized;

void bsp_board_init(void)
{
    if (s_initialized) {
        return;
    }

    const gpio_config_t output_config = {
        .pin_bit_mask = BIT64(BSP_LCD_POWER) | BIT64(BSP_CAMERA_POWER),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&output_config));
    gpio_set_level(BSP_LCD_POWER, BSP_LCD_POWER_OFF_LEVEL);
    gpio_set_level(BSP_CAMERA_POWER, BSP_CAMERA_POWER_OFF_LEVEL);
    s_initialized = true;
}

void bsp_camera_power_set(bool enable)
{
    bsp_board_init();
    gpio_set_level(BSP_CAMERA_POWER,
                   enable ? BSP_CAMERA_POWER_ON_LEVEL : BSP_CAMERA_POWER_OFF_LEVEL);
}

void bsp_display_power_set(bool enable)
{
    bsp_board_init();
    gpio_set_level(BSP_LCD_POWER,
                   enable ? BSP_LCD_POWER_ON_LEVEL : BSP_LCD_POWER_OFF_LEVEL);
}
