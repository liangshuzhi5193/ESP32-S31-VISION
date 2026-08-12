/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "driver/gpio.h"
#include "driver/i2c_types.h"
#include "driver/spi_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BSP_BOARD_ESP32_S31_VISION

#define BSP_CAPS_DISPLAY 1
#define BSP_CAPS_TOUCH   1
#define BSP_CAPS_CAMERA  1
#define BSP_CAPS_SDCARD  1
#define BSP_CAPS_IMU     1
#define BSP_CAPS_AUDIO   1

/* Shared board I2C/SCCB bus. */
#define BSP_I2C_PORT             I2C_NUM_0
#define BSP_I2C_SCL              GPIO_NUM_6
#define BSP_I2C_SDA              GPIO_NUM_7

/* CO5300 QSPI LCD and CST9217-compatible touch connector. */
#define BSP_LCD_SPI_HOST         SPI2_HOST
#define BSP_LCD_POWER            GPIO_NUM_5
#define BSP_LCD_POWER_ON_LEVEL   0
#define BSP_LCD_POWER_OFF_LEVEL  1
#define BSP_LCD_TE               GPIO_NUM_48
#define BSP_LCD_RST              GPIO_NUM_44
#define BSP_LCD_CS               GPIO_NUM_49
#define BSP_LCD_SCL              GPIO_NUM_50
#define BSP_LCD_DATA0            GPIO_NUM_45
#define BSP_LCD_DATA1            GPIO_NUM_43
#define BSP_LCD_DATA2            GPIO_NUM_60
#define BSP_LCD_DATA3            GPIO_NUM_42
#define BSP_TOUCH_INT            GPIO_NUM_46

/* 8-bit DVP camera connector. */
#define BSP_CAMERA_POWER             GPIO_NUM_0
#define BSP_CAMERA_POWER_ON_LEVEL    1
#define BSP_CAMERA_POWER_OFF_LEVEL   0
#define BSP_CAMERA_RESET             GPIO_NUM_35
#define BSP_CAMERA_PCLK              GPIO_NUM_51
#define BSP_CAMERA_XCLK              GPIO_NUM_13
#define BSP_CAMERA_HREF              GPIO_NUM_17
#define BSP_CAMERA_VSYNC             GPIO_NUM_14
#define BSP_CAMERA_PWDN              GPIO_NUM_15
#define BSP_CAMERA_D0                GPIO_NUM_53
#define BSP_CAMERA_D1                GPIO_NUM_9
#define BSP_CAMERA_D2                GPIO_NUM_8
#define BSP_CAMERA_D3                GPIO_NUM_10
#define BSP_CAMERA_D4                GPIO_NUM_52
#define BSP_CAMERA_D5                GPIO_NUM_11
#define BSP_CAMERA_D6                GPIO_NUM_12
#define BSP_CAMERA_D7                GPIO_NUM_16
#define BSP_CAMERA_FLASH             GPIO_NUM_3

/* Other board-level signals documented by the V0.1 schematic. */
#define BSP_RGB_LED_CTRL         GPIO_NUM_NC
#define BSP_AUDIO_POWER          GPIO_NUM_4
#define BSP_IMU_INT              GPIO_NUM_1
#define BSP_SD_D0                GPIO_NUM_20
#define BSP_SD_D1                GPIO_NUM_21
#define BSP_SD_D2                GPIO_NUM_22
#define BSP_SD_D3                GPIO_NUM_23
#define BSP_SD_CLK               GPIO_NUM_24
#define BSP_SD_CMD               GPIO_NUM_25

/** Configure the board's controllable power rails to safe levels. */
void bsp_board_init(void);

/** Enable or disable the camera's 2.8 V rail. */
void bsp_camera_power_set(bool enable);

/** Enable or disable the LCD 3.3 V rail. */
void bsp_display_power_set(bool enable);

#ifdef __cplusplus
}
#endif
