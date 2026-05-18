/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */
#pragma once

#include <atomic>
#include <cstdint>

#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

class BoardControls {
public:
    static BoardControls &get_instance()
    {
        static BoardControls instance;
        return instance;
    }

    bool start();

private:
    struct AccelSample {
        int16_t x = 0;
        int16_t y = 0;
        int16_t z = 0;
    };

    BoardControls() = default;
    ~BoardControls() = default;
    BoardControls(const BoardControls &) = delete;
    BoardControls &operator=(const BoardControls &) = delete;

    bool init_button();
    bool init_qmi8658();
    esp_err_t qmi_read_reg(uint8_t reg, uint8_t *data, size_t len);
    esp_err_t qmi_write_reg(uint8_t reg, uint8_t value);
    bool read_accel_sample(AccelSample &sample);
    void poll_button(uint64_t now_ms);
    void poll_motion(uint64_t now_ms);
    void trigger_button_wakeup(uint64_t now_ms);
    void trigger_shake_animation(uint64_t now_ms, int delta);
    void run_task();

    static void task_entry(void *arg);

    std::atomic<bool> started_{false};
    TaskHandle_t task_handle_ = nullptr;

    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    i2c_master_dev_handle_t qmi_dev_ = nullptr;
    uint8_t qmi_address_ = 0;

    bool button_pressed_ = false;
    uint64_t last_button_trigger_ms_ = 0;

    bool has_last_accel_ = false;
    AccelSample last_accel_{};
    uint64_t last_shake_ms_ = 0;
    uint64_t last_motion_sample_ms_ = 0;
    uint64_t last_motion_log_ms_ = 0;
};
