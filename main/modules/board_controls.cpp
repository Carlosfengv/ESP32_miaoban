/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */
#include <cstdlib>

#include "driver/gpio.h"
#include "esp_board_manager.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "brookesia/agent_helper.hpp"
#include "brookesia/lib_utils/describe_helpers.hpp"
#include "brookesia/service_helper.hpp"
#include "board_controls.hpp"

using AgentHelper = esp_brookesia::agent::helper::Manager;
using EmoteHelper = esp_brookesia::service::helper::ExpressionEmote;

namespace {
constexpr const char *TAG = "BoardControls";
constexpr gpio_num_t BOOT_BUTTON_GPIO = GPIO_NUM_0;
constexpr uint32_t TASK_STACK_SIZE = 4096;
constexpr UBaseType_t TASK_PRIORITY = 4;
constexpr uint32_t POLL_PERIOD_MS = 20;
constexpr uint32_t MOTION_PERIOD_MS = 80;
constexpr uint32_t BUTTON_COOLDOWN_MS = 600;
constexpr uint32_t SHAKE_COOLDOWN_MS = 1800;
constexpr int SHAKE_DELTA_THRESHOLD = 2200;

constexpr uint8_t QMI8658_WHOAMI_REG = 0x00;
constexpr uint8_t QMI8658_WHOAMI_VALUE = 0x05;
constexpr uint8_t QMI8658_CTRL1_REG = 0x02;
constexpr uint8_t QMI8658_CTRL2_REG = 0x03;
constexpr uint8_t QMI8658_CTRL3_REG = 0x04;
constexpr uint8_t QMI8658_CTRL5_REG = 0x06;
constexpr uint8_t QMI8658_CTRL7_REG = 0x08;
constexpr uint8_t QMI8658_AX_L_REG = 0x35;

uint64_t now_ms()
{
    return static_cast<uint64_t>(esp_timer_get_time() / 1000);
}

int16_t read_i16_le(const uint8_t *data)
{
    return static_cast<int16_t>((static_cast<uint16_t>(data[1]) << 8) | data[0]);
}
} // namespace

bool BoardControls::start()
{
    if (started_.load()) {
        ESP_LOGW(TAG, "Board controls already started");
        return true;
    }

    if (!init_button()) {
        ESP_LOGE(TAG, "Failed to initialize BOOT button");
        return false;
    }

    if (!init_qmi8658()) {
        ESP_LOGW(TAG, "QMI8658 runtime motion detection disabled");
    }

    started_.store(true);
    auto ret = xTaskCreatePinnedToCore(
                   task_entry, "BoardControls", TASK_STACK_SIZE, this, TASK_PRIORITY, &task_handle_, tskNO_AFFINITY
               );
    if (ret != pdPASS) {
        started_.store(false);
        ESP_LOGE(TAG, "Failed to create board controls task");
        return false;
    }

    ESP_LOGI(TAG, "Board controls started: BOOT wake=%s, shake emote=%s", "enabled", qmi_dev_ ? "enabled" : "disabled");
    return true;
}

bool BoardControls::init_button()
{
    gpio_config_t config = {};
    config.pin_bit_mask = (1ULL << static_cast<uint32_t>(BOOT_BUTTON_GPIO));
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;

    auto ret = gpio_config(&config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "GPIO%d config failed: %s", BOOT_BUTTON_GPIO, esp_err_to_name(ret));
        return false;
    }

    return true;
}

bool BoardControls::init_qmi8658()
{
    void *i2c_handle = nullptr;
    auto ret = esp_board_manager_get_periph_handle("i2c_master", &i2c_handle);
    if ((ret != ESP_OK) || (i2c_handle == nullptr)) {
        ESP_LOGW(TAG, "I2C bus unavailable: %s", esp_err_to_name(ret));
        return false;
    }
    i2c_bus_ = reinterpret_cast<i2c_master_bus_handle_t>(i2c_handle);

    for (uint8_t address : {static_cast<uint8_t>(0x6a), static_cast<uint8_t>(0x6b)}) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address,
            .scl_speed_hz = 400000,
        };
        i2c_master_dev_handle_t dev = nullptr;
        ret = i2c_master_bus_add_device(i2c_bus_, &dev_cfg, &dev);
        if (ret != ESP_OK) {
            ESP_LOGD(TAG, "QMI8658 add device 0x%02x failed: %s", address, esp_err_to_name(ret));
            continue;
        }

        qmi_dev_ = dev;
        uint8_t whoami = 0;
        ret = qmi_read_reg(QMI8658_WHOAMI_REG, &whoami, 1);
        if ((ret == ESP_OK) && (whoami == QMI8658_WHOAMI_VALUE)) {
            qmi_address_ = address;
            qmi_write_reg(QMI8658_CTRL1_REG, 0x60);
            qmi_write_reg(QMI8658_CTRL2_REG, 0x24);
            qmi_write_reg(QMI8658_CTRL3_REG, 0x43);
            qmi_write_reg(QMI8658_CTRL5_REG, 0x03);
            qmi_write_reg(QMI8658_CTRL7_REG, 0x03);
            vTaskDelay(pdMS_TO_TICKS(20));
            ESP_LOGI(TAG, "QMI8658 runtime enabled at 0x%02x, WHOAMI=0x%02x", qmi_address_, whoami);
            return true;
        }

        ESP_LOGD(
            TAG, "QMI8658 not usable at 0x%02x: ret=%s, WHOAMI=0x%02x", address, esp_err_to_name(ret), whoami
        );
        i2c_master_bus_rm_device(dev);
        qmi_dev_ = nullptr;
    }

    return false;
}

esp_err_t BoardControls::qmi_read_reg(uint8_t reg, uint8_t *data, size_t len)
{
    if (qmi_dev_ == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    return i2c_master_transmit_receive(qmi_dev_, &reg, 1, data, len, pdMS_TO_TICKS(100));
}

esp_err_t BoardControls::qmi_write_reg(uint8_t reg, uint8_t value)
{
    if (qmi_dev_ == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t data[] = {reg, value};
    return i2c_master_transmit(qmi_dev_, data, sizeof(data), pdMS_TO_TICKS(100));
}

bool BoardControls::read_accel_sample(AccelSample &sample)
{
    uint8_t data[6] = {};
    auto ret = qmi_read_reg(QMI8658_AX_L_REG, data, sizeof(data));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "QMI8658 accel read failed: %s", esp_err_to_name(ret));
        return false;
    }

    sample = {
        .x = read_i16_le(&data[0]),
        .y = read_i16_le(&data[2]),
        .z = read_i16_le(&data[4]),
    };
    return true;
}

void BoardControls::poll_button(uint64_t current_ms)
{
    const bool pressed = (gpio_get_level(BOOT_BUTTON_GPIO) == 0);
    if (pressed && !button_pressed_ && ((current_ms - last_button_trigger_ms_) >= BUTTON_COOLDOWN_MS)) {
        button_pressed_ = true;
        trigger_button_wakeup(current_ms);
    } else if (!pressed) {
        button_pressed_ = false;
    }
}

void BoardControls::poll_motion(uint64_t current_ms)
{
    if ((qmi_dev_ == nullptr) || ((current_ms - last_motion_sample_ms_) < MOTION_PERIOD_MS)) {
        return;
    }
    last_motion_sample_ms_ = current_ms;

    AccelSample sample;
    if (!read_accel_sample(sample)) {
        return;
    }

    if ((current_ms - last_motion_log_ms_) >= 5000) {
        last_motion_log_ms_ = current_ms;
        ESP_LOGI(TAG, "QMI8658 accel sample=(%d,%d,%d)", sample.x, sample.y, sample.z);
    }

    if (!has_last_accel_) {
        last_accel_ = sample;
        has_last_accel_ = true;
        return;
    }

    const int delta = std::abs(static_cast<int>(sample.x) - static_cast<int>(last_accel_.x)) +
                      std::abs(static_cast<int>(sample.y) - static_cast<int>(last_accel_.y)) +
                      std::abs(static_cast<int>(sample.z) - static_cast<int>(last_accel_.z));
    last_accel_ = sample;

    if ((delta >= SHAKE_DELTA_THRESHOLD) && ((current_ms - last_shake_ms_) >= SHAKE_COOLDOWN_MS)) {
        trigger_shake_animation(current_ms, delta);
    }
}

void BoardControls::trigger_button_wakeup(uint64_t current_ms)
{
    last_button_trigger_ms_ = current_ms;
    ESP_LOGI(TAG, "BOOT button pressed, trigger WakeUp");

    auto result = AgentHelper::call_function_async(
                      AgentHelper::FunctionId::TriggerGeneralAction,
                      BROOKESIA_DESCRIBE_TO_STR(AgentHelper::GeneralAction::WakeUp)
                  );
    if (!result) {
        ESP_LOGW(TAG, "WakeUp trigger failed");
    }
}

void BoardControls::trigger_shake_animation(uint64_t current_ms, int delta)
{
    last_shake_ms_ = current_ms;
    ESP_LOGI(TAG, "Shake detected, delta=%d, insert winking animation", delta);

    auto result = EmoteHelper::call_function_async(EmoteHelper::FunctionId::InsertAnimation, "winking", 1800U);
    if (!result) {
        ESP_LOGW(TAG, "Shake animation failed");
    }
}

void BoardControls::run_task()
{
    while (started_.load()) {
        const uint64_t current_ms = now_ms();
        poll_button(current_ms);
        poll_motion(current_ms);
        vTaskDelay(pdMS_TO_TICKS(POLL_PERIOD_MS));
    }

    task_handle_ = nullptr;
    vTaskDelete(nullptr);
}

void BoardControls::task_entry(void *arg)
{
    static_cast<BoardControls *>(arg)->run_task();
}
