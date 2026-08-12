/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#include <inttypes.h>
#include <stdint.h>

#include "bsp/camera.h"
#include "bsp/display.h"
#include "driver/ppa.h"
#include "esp_attr.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"

#define PREVIEW_WIDTH            BSP_LCD_H_RES
#define PREVIEW_HEIGHT           BSP_LCD_V_RES
#define PREVIEW_CROP_WIDTH       640
#define PREVIEW_CROP_HEIGHT      640
#define PREVIEW_SCALE            0.75f
#define BUFFER_ALIGNMENT         128
#define CAPTURE_FAILURE_LIMIT    3
#define LCD_TRANSFER_WARN_MS     100
#define STATS_FRAME_INTERVAL     120

static const char *TAG = "camera_lcd";

typedef struct {
    bsp_camera_handle_t camera;
    ppa_client_handle_t ppa;
    esp_lcd_panel_handle_t panel;
    SemaphoreHandle_t lcd_done;
    uint16_t *ppa_buffer;
    uint16_t *lcd_buffer;
    size_t buffer_size;
} preview_context_t;

static preview_context_t s_preview;

static bool IRAM_ATTR lcd_transfer_done(esp_lcd_panel_io_handle_t panel_io,
                                        esp_lcd_panel_io_event_data_t *event_data,
                                        void *user_ctx)
{
    (void)panel_io;
    (void)event_data;
    BaseType_t task_woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)user_ctx, &task_woken);
    return task_woken == pdTRUE;
}

static esp_err_t preview_init(void)
{
    ESP_RETURN_ON_ERROR(bsp_display_new(&s_preview.panel), TAG,
                        "initialize display failed");
    esp_lcd_panel_io_handle_t panel_io = bsp_display_get_panel_io();
    ESP_RETURN_ON_FALSE(panel_io, ESP_ERR_INVALID_STATE, TAG,
                        "LCD panel IO is unavailable");

    s_preview.buffer_size = PREVIEW_WIDTH * PREVIEW_HEIGHT * sizeof(uint16_t);
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
    s_preview.ppa_buffer = heap_caps_aligned_calloc(
        BUFFER_ALIGNMENT, 1, s_preview.buffer_size, caps);
    s_preview.lcd_buffer = heap_caps_aligned_calloc(
        BUFFER_ALIGNMENT, 1, s_preview.buffer_size, caps);
    ESP_RETURN_ON_FALSE(s_preview.ppa_buffer && s_preview.lcd_buffer,
                        ESP_ERR_NO_MEM, TAG, "allocate preview buffers failed");

    s_preview.lcd_done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_preview.lcd_done, ESP_ERR_NO_MEM, TAG,
                        "create LCD semaphore failed");
    const esp_lcd_panel_io_callbacks_t callbacks = {
        .on_color_trans_done = lcd_transfer_done,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_register_event_callbacks(
                            panel_io, &callbacks, s_preview.lcd_done),
                        TAG, "register LCD callback failed");

    const ppa_client_config_t ppa_config = {
        .oper_type = PPA_OPERATION_SRM,
        .max_pending_trans_num = 1,
    };
    return ppa_register_client(&ppa_config, &s_preview.ppa);
}

static esp_err_t preview_convert(const bsp_camera_frame_t *frame)
{
    ESP_RETURN_ON_FALSE(frame && frame->data, ESP_ERR_INVALID_ARG, TAG,
                        "invalid camera frame");
    ESP_RETURN_ON_FALSE(frame->pixel_format == V4L2_PIX_FMT_UYVY,
                        ESP_ERR_NOT_SUPPORTED, TAG,
                        "camera did not produce UYVY");
    ESP_RETURN_ON_FALSE(frame->width >= PREVIEW_CROP_WIDTH &&
                            frame->height >= PREVIEW_CROP_HEIGHT,
                        ESP_ERR_INVALID_SIZE, TAG, "camera frame is too small");

    const uint32_t stride = frame->bytes_per_line
                                ? frame->bytes_per_line
                                : frame->width * sizeof(uint16_t);
    ESP_RETURN_ON_ERROR(esp_cache_msync(
                            (void *)frame->data, frame->size,
                            ESP_CACHE_MSYNC_FLAG_DIR_M2C |
                                ESP_CACHE_MSYNC_FLAG_INVALIDATE),
                        TAG, "invalidate camera cache failed");

    const ppa_srm_oper_config_t operation = {
        .in = {
            .buffer = frame->data,
            .pic_w = stride / 2,
            .pic_h = frame->height,
            .block_w = PREVIEW_CROP_WIDTH,
            .block_h = PREVIEW_CROP_HEIGHT,
            .block_offset_x = ((frame->width - PREVIEW_CROP_WIDTH) / 2) & ~1U,
            .block_offset_y = ((frame->height - PREVIEW_CROP_HEIGHT) / 2) & ~1U,
            .srm_cm = PPA_SRM_COLOR_MODE_YUV422_UYVY,
            .yuv_range = PPA_COLOR_RANGE_LIMIT,
            .yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT601,
        },
        .out = {
            .buffer = s_preview.ppa_buffer,
            .buffer_size = s_preview.buffer_size,
            .pic_w = PREVIEW_WIDTH,
            .pic_h = PREVIEW_HEIGHT,
            .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
        },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
        .scale_x = PREVIEW_SCALE,
        .scale_y = PREVIEW_SCALE,
        .mirror_x = true,
        .mirror_y = true,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    ESP_RETURN_ON_ERROR(ppa_do_scale_rotate_mirror(s_preview.ppa, &operation),
                        TAG, "PPA conversion failed");
    ESP_RETURN_ON_ERROR(esp_cache_msync(
                            s_preview.ppa_buffer, s_preview.buffer_size,
                            ESP_CACHE_MSYNC_FLAG_DIR_M2C |
                                ESP_CACHE_MSYNC_FLAG_INVALIDATE),
                        TAG, "invalidate PPA cache failed");

    for (size_t i = 0; i < PREVIEW_WIDTH * PREVIEW_HEIGHT; ++i) {
        s_preview.lcd_buffer[i] = __builtin_bswap16(s_preview.ppa_buffer[i]);
    }
    return ESP_OK;
}

static esp_err_t preview_draw(void)
{
    ESP_RETURN_ON_ERROR(esp_cache_msync(
                            s_preview.lcd_buffer, s_preview.buffer_size,
                            ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                                ESP_CACHE_MSYNC_FLAG_UNALIGNED),
                        TAG, "clean LCD buffer failed");
    (void)xSemaphoreTake(s_preview.lcd_done, 0);
    ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(
                            s_preview.panel, 0, 0, PREVIEW_WIDTH,
                            PREVIEW_HEIGHT, s_preview.lcd_buffer),
                        TAG, "submit LCD frame failed");
    while (xSemaphoreTake(s_preview.lcd_done,
                          pdMS_TO_TICKS(LCD_TRANSFER_WARN_MS)) != pdTRUE) {
        ESP_LOGW(TAG, "LCD transfer exceeds %d ms", LCD_TRANSFER_WARN_MS);
    }
    return ESP_OK;
}

void app_main(void)
{
    ESP_LOGI(TAG, "ESP32-S31-VISION camera LCD preview");
    ESP_ERROR_CHECK(preview_init());

    bsp_camera_config_t camera_config = BSP_CAMERA_DEFAULT_CONFIG();
    esp_err_t camera_ret;
    while ((camera_ret =
                bsp_camera_new(&camera_config, &s_preview.camera)) != ESP_OK) {
        ESP_LOGE(TAG, "camera initialization failed: %s; retrying in 2 seconds",
                 esp_err_to_name(camera_ret));
        vTaskDelay(pdMS_TO_TICKS(2000));
    }

    uint32_t frame_count = 0;
    uint32_t failures = 0;
    TickType_t stats_start = xTaskGetTickCount();
    while (true) {
        bsp_camera_frame_t frame = {0};
        esp_err_t ret = bsp_camera_get_frame(s_preview.camera, &frame);
        if (ret != ESP_OK) {
            if (++failures >= CAPTURE_FAILURE_LIMIT) {
                ESP_LOGW(TAG, "restarting camera after %u capture failures",
                         failures);
                ESP_ERROR_CHECK(bsp_camera_restart(s_preview.camera));
                failures = 0;
            }
            continue;
        }
        failures = 0;

        ret = preview_convert(&frame);
        const esp_err_t return_ret =
            bsp_camera_return_frame(s_preview.camera, &frame);
        ESP_ERROR_CHECK(return_ret);
        ESP_ERROR_CHECK(ret);
        ESP_ERROR_CHECK(preview_draw());

        ++frame_count;
        if (frame_count == 1) {
            ESP_LOGI(TAG, "first camera frame displayed");
        } else if ((frame_count % STATS_FRAME_INTERVAL) == 0) {
            const TickType_t now = xTaskGetTickCount();
            const uint32_t elapsed_ms =
                (uint32_t)((now - stats_start) * portTICK_PERIOD_MS);
            ESP_LOGI(TAG, "frames=%" PRIu32 " rate=%.1f fps", frame_count,
                     elapsed_ms ? (float)STATS_FRAME_INTERVAL * 1000.0f /
                                      (float)elapsed_ms
                                : 0.0f);
            stats_start = now;
        }
    }
}
