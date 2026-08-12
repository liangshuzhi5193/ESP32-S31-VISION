/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bsp/camera.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>

#include "bsp/esp32_s31_vision.h"
#include "driver/gpio.h"
#include "esp_cam_ctlr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linux/videodev2.h"

#define CAMERA_MAX_BUFFERS 8
#define CAMERA_POWER_OFF_DELAY_MS 10
#define CAMERA_POWER_DELAY_MS 100
/* SC101IOT supports at most a 20 MHz input clock. */
#define CAMERA_XCLK_HZ 20000000
#define CAMERA_SCCB_HZ 100000

static const char *TAG = "S31-VISION-CAM";

static esp_err_t camera_power_up(void)
{
    /* Keep the sensor inactive while CAM_2V8 rises.  Without this ordering the
     * RESET/PWDN inputs float until the sensor driver configures them, which can
     * leave SC101IOT unresponsive on SCCB after a warm reset. */
    bsp_camera_power_set(false);

    const gpio_config_t control_config = {
        .pin_bit_mask = BIT64(BSP_CAMERA_RESET) | BIT64(BSP_CAMERA_PWDN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&control_config), TAG,
                        "configure camera control pins failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(BSP_CAMERA_RESET, 0), TAG,
                        "assert camera reset failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(BSP_CAMERA_PWDN, 1), TAG,
                        "assert camera power-down failed");
    vTaskDelay(pdMS_TO_TICKS(CAMERA_POWER_OFF_DELAY_MS));

    bsp_camera_power_set(true);
    vTaskDelay(pdMS_TO_TICKS(CAMERA_POWER_DELAY_MS));

    ESP_LOGI(TAG,
             "SC101IOT power ready: EN=%d RESET=%d PWDN=%d, SCCB SCL=%d SDA=%d",
             gpio_get_level(BSP_CAMERA_POWER),
             gpio_get_level(BSP_CAMERA_RESET),
             gpio_get_level(BSP_CAMERA_PWDN), gpio_get_level(BSP_I2C_SCL),
             gpio_get_level(BSP_I2C_SDA));
    return ESP_OK;
}

struct bsp_camera_t {
    int fd;
    uint32_t width;
    uint32_t height;
    uint32_t bytes_per_line;
    uint32_t pixel_format;
    uint8_t buffer_count;
    void *buffers[CAMERA_MAX_BUFFERS];
    size_t lengths[CAMERA_MAX_BUFFERS];
    bool outstanding[CAMERA_MAX_BUFFERS];
    bool video_initialized;
    bool streaming;
};

static esp_err_t camera_ioctl(int fd, unsigned long request, void *arg,
                              const char *name)
{
    if (ioctl(fd, request, arg) == 0) {
        return ESP_OK;
    }
    const esp_err_t ret = (errno == ETIMEDOUT || errno == EAGAIN ||
                           (request == VIDIOC_DQBUF && errno == EPERM))
                              ? ESP_ERR_TIMEOUT
                              : ESP_FAIL;
    ESP_LOGE(TAG, "%s failed: errno=%d (%s)", name, errno, strerror(errno));
    return ret;
}

static esp_err_t queue_all_buffers(bsp_camera_handle_t camera)
{
    for (uint32_t i = 0; i < camera->buffer_count; ++i) {
        struct v4l2_buffer buffer = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
            .memory = V4L2_MEMORY_MMAP,
            .index = i,
        };
        ESP_RETURN_ON_ERROR(camera_ioctl(camera->fd, VIDIOC_QBUF, &buffer,
                                         "VIDIOC_QBUF"),
                            TAG, "queue camera buffer failed");
    }
    return ESP_OK;
}

static esp_err_t stream_start(bsp_camera_handle_t camera)
{
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ESP_RETURN_ON_ERROR(camera_ioctl(camera->fd, VIDIOC_STREAMON, &type,
                                     "VIDIOC_STREAMON"),
                        TAG, "start camera stream failed");
    camera->streaming = true;
    return ESP_OK;
}

static esp_err_t stream_stop(bsp_camera_handle_t camera)
{
    if (!camera->streaming) {
        return ESP_OK;
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ESP_RETURN_ON_ERROR(camera_ioctl(camera->fd, VIDIOC_STREAMOFF, &type,
                                     "VIDIOC_STREAMOFF"),
                        TAG, "stop camera stream failed");
    camera->streaming = false;
    memset(camera->outstanding, 0, sizeof(camera->outstanding));
    return ESP_OK;
}

static void release_camera(bsp_camera_handle_t camera)
{
    if (!camera) {
        return;
    }
    if (camera->fd >= 0) {
        (void)stream_stop(camera);
        for (uint32_t i = 0; i < camera->buffer_count; ++i) {
            if (camera->buffers[i] && camera->buffers[i] != MAP_FAILED) {
                munmap(camera->buffers[i], camera->lengths[i]);
            }
        }
        close(camera->fd);
        camera->fd = -1;
    }
    if (camera->video_initialized) {
        (void)esp_video_deinit_with_flags(ESP_VIDEO_INIT_FLAGS_DVP);
        camera->video_initialized = false;
    }
    bsp_camera_power_set(false);
}

esp_err_t bsp_camera_new(const bsp_camera_config_t *config,
                         bsp_camera_handle_t *ret_camera)
{
    ESP_RETURN_ON_FALSE(ret_camera, ESP_ERR_INVALID_ARG, TAG,
                        "camera output is null");
    *ret_camera = NULL;
    const bsp_camera_config_t active =
        config ? *config : (bsp_camera_config_t)BSP_CAMERA_DEFAULT_CONFIG();
    ESP_RETURN_ON_FALSE(active.width && active.height &&
                            active.buffer_count >= 2 &&
                            active.buffer_count <= CAMERA_MAX_BUFFERS &&
                            active.frame_timeout_ms,
                        ESP_ERR_INVALID_ARG, TAG, "invalid camera configuration");

    bsp_camera_handle_t camera = heap_caps_calloc(
        1, sizeof(*camera), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_RETURN_ON_FALSE(camera, ESP_ERR_NO_MEM, TAG,
                        "allocate camera context failed");
    camera->fd = -1;

    esp_err_t ret = camera_power_up();
    if (ret != ESP_OK) {
        goto fail;
    }

    const esp_video_init_dvp_config_t dvp_config = {
        .sccb_config = {
            .init_sccb = true,
            .i2c_config = {
                .port = BSP_I2C_PORT,
                .scl_pin = BSP_I2C_SCL,
                .sda_pin = BSP_I2C_SDA,
            },
            .freq = CAMERA_SCCB_HZ,
        },
        .reset_pin = BSP_CAMERA_RESET,
        .pwdn_pin = BSP_CAMERA_PWDN,
        .dvp_pin = {
            .data_width = CAM_CTLR_DATA_WIDTH_8,
            .data_io = {
                BSP_CAMERA_D0, BSP_CAMERA_D1, BSP_CAMERA_D2, BSP_CAMERA_D3,
                BSP_CAMERA_D4, BSP_CAMERA_D5, BSP_CAMERA_D6, BSP_CAMERA_D7,
            },
            .vsync_io = BSP_CAMERA_VSYNC,
            .de_io = BSP_CAMERA_HREF,
            .pclk_io = BSP_CAMERA_PCLK,
            .xclk_io = BSP_CAMERA_XCLK,
        },
        .xclk_freq = CAMERA_XCLK_HZ,
    };
    const esp_video_init_config_t video_config = {.dvp = &dvp_config};
    ret = esp_video_init_with_flags(&video_config, ESP_VIDEO_INIT_FLAGS_DVP);
    if (ret != ESP_OK) {
        goto fail;
    }
    camera->video_initialized = true;

    camera->fd = open(ESP_VIDEO_DVP_DEVICE_NAME, O_RDWR);
    if (camera->fd < 0) {
        ret = ESP_ERR_NOT_FOUND;
        ESP_LOGE(TAG,
                 "SC101IOT was not detected at SCCB address 0x68; check CAM_2V8, "
                 "FPC orientation, XCLK and the logged SCL/SDA idle levels");
        goto fail;
    }
    struct v4l2_format format = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .fmt.pix = {
            .width = active.width,
            .height = active.height,
            .pixelformat = V4L2_PIX_FMT_UYVY,
        },
    };
    ret = camera_ioctl(camera->fd, VIDIOC_S_FMT, &format, "VIDIOC_S_FMT");
    if (ret != ESP_OK) {
        goto fail;
    }
    camera->width = format.fmt.pix.width;
    camera->height = format.fmt.pix.height;
    camera->bytes_per_line = format.fmt.pix.bytesperline;
    camera->pixel_format = format.fmt.pix.pixelformat;

    struct timeval timeout = {
        .tv_sec = active.frame_timeout_ms / 1000,
        .tv_usec = (active.frame_timeout_ms % 1000) * 1000,
    };
    ret = camera_ioctl(camera->fd, VIDIOC_S_DQBUF_TIMEOUT, &timeout,
                       "VIDIOC_S_DQBUF_TIMEOUT");
    if (ret != ESP_OK) {
        goto fail;
    }
    struct v4l2_requestbuffers request = {
        .count = active.buffer_count,
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .memory = V4L2_MEMORY_MMAP,
    };
    ret = camera_ioctl(camera->fd, VIDIOC_REQBUFS, &request,
                       "VIDIOC_REQBUFS");
    if (ret != ESP_OK || request.count == 0 || request.count > CAMERA_MAX_BUFFERS) {
        ret = ret == ESP_OK ? ESP_FAIL : ret;
        goto fail;
    }
    camera->buffer_count = request.count;
    for (uint32_t i = 0; i < request.count; ++i) {
        struct v4l2_buffer buffer = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
            .memory = V4L2_MEMORY_MMAP,
            .index = i,
        };
        ret = camera_ioctl(camera->fd, VIDIOC_QUERYBUF, &buffer,
                           "VIDIOC_QUERYBUF");
        if (ret != ESP_OK) {
            goto fail;
        }
        camera->buffers[i] = mmap(NULL, buffer.length, PROT_READ | PROT_WRITE,
                                  MAP_SHARED, camera->fd, buffer.m.offset);
        if (camera->buffers[i] == MAP_FAILED) {
            ret = ESP_ERR_NO_MEM;
            goto fail;
        }
        camera->lengths[i] = buffer.length;
    }
    ret = queue_all_buffers(camera);
    if (ret != ESP_OK) {
        goto fail;
    }
    ret = stream_start(camera);
    if (ret != ESP_OK) {
        goto fail;
    }

    ESP_LOGI(TAG, "SC101IOT ready: %lux%lu UYVY, buffers=%u",
             (unsigned long)camera->width, (unsigned long)camera->height,
             camera->buffer_count);
    *ret_camera = camera;
    return ESP_OK;

fail:
    release_camera(camera);
    heap_caps_free(camera);
    return ret;
}

esp_err_t bsp_camera_get_frame(bsp_camera_handle_t camera,
                               bsp_camera_frame_t *ret_frame)
{
    ESP_RETURN_ON_FALSE(camera && ret_frame, ESP_ERR_INVALID_ARG, TAG,
                        "invalid frame request");
    struct v4l2_buffer buffer = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .memory = V4L2_MEMORY_MMAP,
    };
    ESP_RETURN_ON_ERROR(camera_ioctl(camera->fd, VIDIOC_DQBUF, &buffer,
                                     "VIDIOC_DQBUF"),
                        TAG, "capture frame failed");
    ESP_RETURN_ON_FALSE(buffer.index < camera->buffer_count,
                        ESP_ERR_INVALID_RESPONSE, TAG,
                        "invalid frame index");
    camera->outstanding[buffer.index] = true;
    *ret_frame = (bsp_camera_frame_t) {
        .data = camera->buffers[buffer.index],
        .size = buffer.bytesused ? buffer.bytesused : camera->lengths[buffer.index],
        .index = buffer.index,
        .width = camera->width,
        .height = camera->height,
        .bytes_per_line = camera->bytes_per_line,
        .pixel_format = camera->pixel_format,
    };
    return ESP_OK;
}

esp_err_t bsp_camera_return_frame(bsp_camera_handle_t camera,
                                  const bsp_camera_frame_t *frame)
{
    ESP_RETURN_ON_FALSE(camera && frame && frame->index < camera->buffer_count,
                        ESP_ERR_INVALID_ARG, TAG, "invalid returned frame");
    ESP_RETURN_ON_FALSE(camera->outstanding[frame->index],
                        ESP_ERR_INVALID_STATE, TAG, "frame is not outstanding");
    struct v4l2_buffer buffer = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .memory = V4L2_MEMORY_MMAP,
        .index = frame->index,
    };
    ESP_RETURN_ON_ERROR(camera_ioctl(camera->fd, VIDIOC_QBUF, &buffer,
                                     "VIDIOC_QBUF"),
                        TAG, "return frame failed");
    camera->outstanding[frame->index] = false;
    return ESP_OK;
}

esp_err_t bsp_camera_restart(bsp_camera_handle_t camera)
{
    ESP_RETURN_ON_FALSE(camera, ESP_ERR_INVALID_ARG, TAG,
                        "camera handle is null");
    for (uint32_t i = 0; i < camera->buffer_count; ++i) {
        ESP_RETURN_ON_FALSE(!camera->outstanding[i], ESP_ERR_INVALID_STATE, TAG,
                            "return all frames before restart");
    }
    ESP_RETURN_ON_ERROR(stream_stop(camera), TAG, "stop stream failed");
    ESP_RETURN_ON_ERROR(queue_all_buffers(camera), TAG, "requeue buffers failed");
    return stream_start(camera);
}

esp_err_t bsp_camera_del(bsp_camera_handle_t camera)
{
    if (!camera) {
        return ESP_OK;
    }
    release_camera(camera);
    heap_caps_free(camera);
    return ESP_OK;
}
