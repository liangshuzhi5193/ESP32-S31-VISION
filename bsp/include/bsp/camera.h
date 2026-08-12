/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bsp_camera_t *bsp_camera_handle_t;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t buffer_count;
    uint32_t frame_timeout_ms;
} bsp_camera_config_t;

#define BSP_CAMERA_DEFAULT_CONFIG() { \
    .width = 1280,                    \
    .height = 720,                    \
    .buffer_count = 4,                \
    .frame_timeout_ms = 1000,         \
}

typedef struct {
    const void *data;
    size_t size;
    uint32_t index;
    uint32_t width;
    uint32_t height;
    uint32_t bytes_per_line;
    uint32_t pixel_format;
} bsp_camera_frame_t;

/** Power, detect and start the fixed SC101IOT DVP camera connector. */
esp_err_t bsp_camera_new(const bsp_camera_config_t *config,
                         bsp_camera_handle_t *ret_camera);
esp_err_t bsp_camera_get_frame(bsp_camera_handle_t camera,
                               bsp_camera_frame_t *ret_frame);
esp_err_t bsp_camera_return_frame(bsp_camera_handle_t camera,
                                  const bsp_camera_frame_t *frame);
esp_err_t bsp_camera_restart(bsp_camera_handle_t camera);
esp_err_t bsp_camera_del(bsp_camera_handle_t camera);

#ifdef __cplusplus
}
#endif
