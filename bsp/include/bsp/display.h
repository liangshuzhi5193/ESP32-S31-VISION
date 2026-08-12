/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BSP_LCD_H_RES          480
#define BSP_LCD_V_RES          480
#define BSP_LCD_BITS_PER_PIXEL 16

/** Initialize the onboard QSPI CO5300 display. Calls are idempotent. */
esp_err_t bsp_display_new(esp_lcd_panel_handle_t *ret_panel);

/** Return the panel IO created by bsp_display_new(). */
esp_lcd_panel_io_handle_t bsp_display_get_panel_io(void);

#ifdef __cplusplus
}
#endif
