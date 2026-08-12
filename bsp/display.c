/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bsp/display.h"

#include "bsp/esp32_s31_vision.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_co5300.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "S31-VISION-LCD";
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_panel_io;
static bool s_spi_initialized;

static const co5300_lcd_init_cmd_t s_panel_init[] = {
    {0x11, NULL, 0, 600},
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x29, NULL, 0, 600},
};

esp_err_t bsp_display_new(esp_lcd_panel_handle_t *ret_panel)
{
    ESP_RETURN_ON_FALSE(ret_panel, ESP_ERR_INVALID_ARG, TAG,
                        "panel output is null");
    if (s_panel) {
        *ret_panel = s_panel;
        return ESP_OK;
    }

    bsp_display_power_set(true);
    vTaskDelay(pdMS_TO_TICKS(10));

    const spi_bus_config_t bus_config = CO5300_PANEL_BUS_QSPI_CONFIG(
        BSP_LCD_SCL, BSP_LCD_DATA0, BSP_LCD_DATA1, BSP_LCD_DATA2,
        BSP_LCD_DATA3,
        BSP_LCD_H_RES * BSP_LCD_V_RES * BSP_LCD_BITS_PER_PIXEL / 8);
    esp_err_t ret = spi_bus_initialize(BSP_LCD_SPI_HOST, &bus_config,
                                       SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        return ret;
    }
    s_spi_initialized = true;

    esp_lcd_panel_io_spi_config_t io_config =
        CO5300_PANEL_IO_QSPI_CONFIG(BSP_LCD_CS, NULL, NULL);
    io_config.flags.psram_dma_direct = true;
    ret = esp_lcd_new_panel_io_spi(
        (esp_lcd_spi_bus_handle_t)BSP_LCD_SPI_HOST, &io_config, &s_panel_io);
    if (ret != ESP_OK) {
        goto fail_bus;
    }

    const co5300_vendor_config_t vendor_config = {
        .init_cmds = s_panel_init,
        .init_cmds_size = sizeof(s_panel_init) / sizeof(s_panel_init[0]),
        .flags.use_qspi_interface = true,
    };
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = BSP_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = BSP_LCD_BITS_PER_PIXEL,
        .vendor_config = (void *)&vendor_config,
    };
    ret = esp_lcd_new_panel_co5300(s_panel_io, &panel_config, &s_panel);
    if (ret != ESP_OK) {
        goto fail_io;
    }
    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(s_panel), fail_panel, TAG,
                      "reset CO5300 failed");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(s_panel), fail_panel, TAG,
                      "initialize CO5300 failed");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), fail_panel, TAG,
                      "turn on CO5300 failed");

    *ret_panel = s_panel;
    ESP_LOGI(TAG, "CO5300 ready: %dx%d QSPI pins CS=%d CLK=%d D0..D3=%d,%d,%d,%d",
             BSP_LCD_H_RES, BSP_LCD_V_RES, BSP_LCD_CS, BSP_LCD_SCL,
             BSP_LCD_DATA0, BSP_LCD_DATA1, BSP_LCD_DATA2, BSP_LCD_DATA3);
    return ESP_OK;

fail_panel:
    esp_lcd_panel_del(s_panel);
    s_panel = NULL;
fail_io:
    esp_lcd_panel_io_del(s_panel_io);
    s_panel_io = NULL;
fail_bus:
    if (s_spi_initialized) {
        spi_bus_free(BSP_LCD_SPI_HOST);
        s_spi_initialized = false;
    }
    bsp_display_power_set(false);
    return ret;
}

esp_lcd_panel_io_handle_t bsp_display_get_panel_io(void)
{
    return s_panel_io;
}
