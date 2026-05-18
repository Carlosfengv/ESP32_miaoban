/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "esp_log.h"
#include "driver/i2c_master.h"
#include "esp_board_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "private/utils.hpp"
#include "brookesia/lib_utils.hpp"
#include "brookesia/service_manager.hpp"
#include "brookesia/service_helper.hpp"
#include "brookesia/hal_interface.hpp"
#include "brookesia/hal_adaptor.hpp"
#include "modules/wifi_provisioning.hpp"
#include "modules/ai_agents.hpp"
#include "modules/general_services.hpp"
#include "modules/profiler.hpp"
#include "modules/display/display.hpp"
#include "modules/board_controls.hpp"

using namespace esp_brookesia;
using AudioHelper = esp_brookesia::service::helper::Audio;

namespace {
constexpr const char *BOARD_DIAG_TAG = "BoardDiag";
constexpr uint8_t QMI8658_WHOAMI_REG = 0x00;
constexpr uint8_t QMI8658_WHOAMI_VALUE = 0x05;
constexpr uint8_t QMI8658_CTRL1_REG = 0x02;
constexpr uint8_t QMI8658_CTRL2_REG = 0x03;
constexpr uint8_t QMI8658_CTRL3_REG = 0x04;
constexpr uint8_t QMI8658_CTRL5_REG = 0x06;
constexpr uint8_t QMI8658_CTRL7_REG = 0x08;
constexpr uint8_t QMI8658_AX_L_REG = 0x35;

esp_err_t i2c_read_reg(i2c_master_bus_handle_t bus, uint8_t address, uint8_t reg, uint8_t *data, size_t len)
{
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t dev = nullptr;
    auto ret = i2c_master_bus_add_device(bus, &dev_cfg, &dev);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = i2c_master_transmit_receive(dev, &reg, 1, data, len, pdMS_TO_TICKS(100));
    i2c_master_bus_rm_device(dev);
    return ret;
}

esp_err_t i2c_write_reg(i2c_master_bus_handle_t bus, uint8_t address, uint8_t reg, uint8_t value)
{
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t dev = nullptr;
    auto ret = i2c_master_bus_add_device(bus, &dev_cfg, &dev);
    if (ret != ESP_OK) {
        return ret;
    }

    const uint8_t data[] = {reg, value};
    ret = i2c_master_transmit(dev, data, sizeof(data), pdMS_TO_TICKS(100));
    i2c_master_bus_rm_device(dev);
    return ret;
}

int16_t read_i16_le(const uint8_t *data)
{
    return static_cast<int16_t>((static_cast<uint16_t>(data[1]) << 8) | data[0]);
}

void log_qmi8658_diagnostics(i2c_master_bus_handle_t bus)
{
    for (uint8_t address : {static_cast<uint8_t>(0x6a), static_cast<uint8_t>(0x6b)}) {
        uint8_t whoami = 0;
        auto ret = i2c_read_reg(bus, address, QMI8658_WHOAMI_REG, &whoami, 1);
        if (ret != ESP_OK) {
            ESP_LOGI(BOARD_DIAG_TAG, "QMI8658 not found at 0x%02x: %s", address, esp_err_to_name(ret));
            continue;
        }

        ESP_LOGI(
            BOARD_DIAG_TAG, "QMI8658 found at 0x%02x, WHOAMI=0x%02x%s", address, whoami,
            (whoami == QMI8658_WHOAMI_VALUE) ? "" : " (unexpected)"
        );

        i2c_write_reg(bus, address, QMI8658_CTRL1_REG, 0x60);
        i2c_write_reg(bus, address, QMI8658_CTRL2_REG, 0x24);
        i2c_write_reg(bus, address, QMI8658_CTRL3_REG, 0x43);
        i2c_write_reg(bus, address, QMI8658_CTRL5_REG, 0x03);
        i2c_write_reg(bus, address, QMI8658_CTRL7_REG, 0x03);
        vTaskDelay(pdMS_TO_TICKS(20));

        uint8_t sample[12] = {};
        ret = i2c_read_reg(bus, address, QMI8658_AX_L_REG, sample, sizeof(sample));
        if (ret == ESP_OK) {
            ESP_LOGI(
                BOARD_DIAG_TAG, "QMI8658 raw accel=(%d,%d,%d), gyro=(%d,%d,%d)",
                read_i16_le(&sample[0]), read_i16_le(&sample[2]), read_i16_le(&sample[4]),
                read_i16_le(&sample[6]), read_i16_le(&sample[8]), read_i16_le(&sample[10])
            );
        } else {
            ESP_LOGW(BOARD_DIAG_TAG, "QMI8658 sample read failed: %s", esp_err_to_name(ret));
        }
        return;
    }
}

void log_board_diagnostics()
{
    void *i2c_handle = nullptr;
    auto ret = esp_board_manager_get_periph_handle("i2c_master", &i2c_handle);
    if ((ret != ESP_OK) || (i2c_handle == nullptr)) {
        ESP_LOGW(BOARD_DIAG_TAG, "I2C diagnostics skipped: %s", esp_err_to_name(ret));
        return;
    }

    auto bus = reinterpret_cast<i2c_master_bus_handle_t>(i2c_handle);
    const uint8_t expected_addresses[] = {0x30, 0x34, 0x5a, 0x6a, 0x6b};
    for (uint8_t address : expected_addresses) {
        ret = i2c_master_probe(bus, address, pdMS_TO_TICKS(100));
        ESP_LOGI(
            BOARD_DIAG_TAG, "I2C probe 0x%02x: %s", address,
            (ret == ESP_OK) ? "OK" : esp_err_to_name(ret)
        );
    }

    log_qmi8658_diagnostics(bus);
}
} // namespace

extern "C" void app_main(void)
{
    BROOKESIA_LOGI("\n\n=== Agent Chatbot Example ===\n");

    // Set log level to warning for some components to reduce log output
    esp_log_level_set("ESP_GMF_TASK", ESP_LOG_WARN);
    esp_log_level_set("ESP_GMF_FILE", ESP_LOG_WARN);
    esp_log_level_set("ESP_GMF_PORT", ESP_LOG_WARN);
    esp_log_level_set("ESP_GMF_POOL", ESP_LOG_WARN);
    esp_log_level_set("ESP_ES_PARSER", ESP_LOG_WARN);
    esp_log_level_set("GMF_AFE", ESP_LOG_WARN);
    esp_log_level_set("ESP_GMF_AENC", ESP_LOG_WARN);
    esp_log_level_set("AFE_MANAGER", ESP_LOG_WARN);
    esp_log_level_set("AUD_RENDER", ESP_LOG_WARN);
    esp_log_level_set("AUDIO_PROCESSOR", ESP_LOG_WARN);
    esp_log_level_set("AUD_SIMP_PLAYER", ESP_LOG_WARN);
    esp_log_level_set("AUD_SDEC", ESP_LOG_WARN);
    esp_log_level_set("AFE_CONFIG", ESP_LOG_WARN);
    esp_log_level_set("NEW_DATA_BUS", ESP_LOG_WARN);
    esp_log_level_set("ESP_XIAOZHI_MQTT", ESP_LOG_WARN);
    esp_log_level_set("ESP_XIAOZHI_CHAT", ESP_LOG_WARN);
    esp_log_level_set("AFE", ESP_LOG_ERROR);

    /* Initialize all devices from HAL adaptor */
#if CONFIG_SOC_CPU_CORES_NUM > 1
    {
        // For SPI LCDs, bus initialization and data transmission operations must be performed on the same core;
        // otherwise, a crash may occur.
        BROOKESIA_THREAD_CONFIG_GUARD({
            .core_id = 1,
        });
        std::thread([&]() {
            hal::init_device(hal::DisplayDevice::DEVICE_NAME);
        }).join();
    }
#endif
    hal::init_all_devices();
    log_board_diagnostics();

    /* Start ServiceManager */
    auto &service_manager = service::ServiceManager::get_instance();
    BROOKESIA_CHECK_FALSE_EXIT(service_manager.start(), "Failed to start ServiceManager");

    /* Create a task scheduler for backend usage */
    std::shared_ptr<lib_utils::TaskScheduler> backend_scheduler;
    BROOKESIA_CHECK_EXCEPTION_EXIT(
        backend_scheduler = std::make_shared<lib_utils::TaskScheduler>(), "Failed to create task scheduler"
    );
    auto start_result = backend_scheduler->start({
        .worker_configs = {
            {
                .name = "BackendWorker1",
                .core_id = 0,
                .priority = 1,
                .stack_size = 10 * 1024,
            },
            {
                .name = "BackendWorker2",
                .core_id = 1,
                .priority = 1,
                .stack_size = 10 * 1024,
            },
        }
    });
    BROOKESIA_CHECK_FALSE_EXIT(start_result, "Failed to start task scheduler");

    auto setup_task = [backend_scheduler]() {
        /* Initialize general services */
        GeneralServices::get_instance().init(backend_scheduler);
        GeneralServices::get_instance().init_audio();
        GeneralServices::get_instance().start_nvs();
        GeneralServices::get_instance().start_sntp();

        /* Initialize AI agents */
        AI_Agents::get_instance().init({
            .task_scheduler = backend_scheduler,
        });
        AI_Agents::get_instance().init_coze();
        AI_Agents::get_instance().init_openai();
        AI_Agents::get_instance().init_xiaozhi();

        /* Start display UI */
        Display::get_instance().start({
            .task_scheduler = backend_scheduler,
#if CONFIG_SOC_CPU_CORES_NUM > 1
            .lvgl_task_core = 1,
            .emote_task_core = 1,
#endif
        });

        /* Start board-level controls: BOOT wake-up and QMI8658 shake expression */
        BoardControls::get_instance().start();

        auto volume_result = backend_scheduler->post_delayed([]() {
            if (!AudioHelper::is_running()) {
                BROOKESIA_LOGW("Audio helper is not running, skip startup volume adjustment");
                return;
            }
            auto result = AudioHelper::call_function_async(AudioHelper::FunctionId::SetVolume, 45.0);
            if (!result) {
                BROOKESIA_LOGW("Failed to set startup volume");
            }
        }, 3000);
        if (!volume_result) {
            BROOKESIA_LOGW("Failed to schedule startup volume adjustment");
        }

        /* Start WiFi provisioning module */
        WifiProvisioning::get_instance().init({
            .task_scheduler = backend_scheduler,
        });
        WifiProvisioning::get_instance().start();

        /* Start profiler */
        Profiler::get_instance().init({
            .task_scheduler = backend_scheduler,
            .thread_idle_cpu_usage_threshold = 1,
            .thread_stack_usage_threshold = 128,
            .mem_internal_largest_free_threshold = 10 * 1024,
            .mem_internal_free_percent_threshold = 10,
            .mem_external_largest_free_threshold = 500 * 1024,
            .mem_external_free_percent_threshold = 20,
        });
        Profiler::get_instance().start_thread_profiler(false);
        Profiler::get_instance().start_memory_profiler(false);
    };
    auto post_result = backend_scheduler->post(std::move(setup_task));
    BROOKESIA_CHECK_FALSE_EXIT(post_result, "Failed to post setup task");
}
