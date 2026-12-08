/**
 * ==========================================================================
 * i2c_bus.c - Quản lý bus I2C dùng chung (Singleton pattern)
 * ==========================================================================
 *
 * Mục đích: Tránh việc nhiều component cùng khởi tạo I2C driver dẫn đến
 * lỗi "driver already installed". Module này đảm bảo mỗi cổng I2C chỉ
 * được khởi tạo MỘT LẦN duy nhất.
 *
 * CƠ CHẾ:
 *   - Dùng static flag s_initialized[port] để theo dõi trạng thái
 *   - Dùng Mutex (s_init_mutex) bảo vệ critical section khi khởi tạo
 *   - Nếu đã khởi tạo → trả về ESP_OK ngay, không làm gì thêm
 *   - Thread-safe: an toàn khi gọi từ nhiều task cùng lúc
 *
 * LƯU Ý: Hiện tại firmware KHÔNG dùng module này mà mỗi component
 *        (DS3231, AHT2x, SSD1306) tự khởi tạo I2C riêng. Module này
 *        được chuẩn bị sẵn cho việc tái cấu trúc sau này.
 * ==========================================================================
 */

#include "i2c_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "i2c_bus";

// Trạng thái khởi tạo cho 2 cổng I2C
static bool s_initialized[I2C_NUM_MAX] = {false, false};

// Mutex bảo vệ thao tác khởi tạo (tránh race khi 2 component cùng gọi init)
static SemaphoreHandle_t s_init_mutex = NULL;

esp_err_t i2c_bus_init(const i2c_bus_config_t *cfg) {
    if (!cfg) {
        ESP_LOGE(TAG, "Cấu hình NULL!");
        return ESP_ERR_INVALID_ARG;
    }

    if (cfg->i2c_port >= I2C_NUM_MAX) {
        ESP_LOGE(TAG, "Cổng I2C không hợp lệ: %d", cfg->i2c_port);
        return ESP_ERR_INVALID_ARG;
    }

    // Tạo mutex nếu chưa có (chỉ một lần)
    if (!s_init_mutex) {
        s_init_mutex = xSemaphoreCreateMutex();
        if (!s_init_mutex) {
            ESP_LOGE(TAG, "Không thể tạo mutex!");
            return ESP_ERR_NO_MEM;
        }
    }

    // Bảo vệ critical section
    xSemaphoreTake(s_init_mutex, portMAX_DELAY);

    esp_err_t ret = ESP_OK;

    // Nếu đã khởi tạo, trả về OK ngay
    if (s_initialized[cfg->i2c_port]) {
        ESP_LOGI(TAG, "Bus I2C port %d đã khởi tạo trước đó, dùng lại.", cfg->i2c_port);
        xSemaphoreGive(s_init_mutex);
        return ESP_OK;
    }

    // Cấu hình I2C
    i2c_config_t i2c_conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = cfg->sda_pin,
        .scl_io_num = cfg->scl_pin,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = cfg->clk_speed_hz,
    };

    ret = i2c_param_config(cfg->i2c_port, &i2c_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2c_param_config thất bại: %s", esp_err_to_name(ret));
        xSemaphoreGive(s_init_mutex);
        return ret;
    }

    ret = i2c_driver_install(cfg->i2c_port, i2c_conf.mode, 0, 0, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2c_driver_install thất bại: %s", esp_err_to_name(ret));
        xSemaphoreGive(s_init_mutex);
        return ret;
    }

    s_initialized[cfg->i2c_port] = true;
    ESP_LOGI(TAG, "Khởi tạo bus I2C port %d thành công (SDA=%d, SCL=%d, %lu Hz)",
             cfg->i2c_port, cfg->sda_pin, cfg->scl_pin, cfg->clk_speed_hz);

    xSemaphoreGive(s_init_mutex);
    return ESP_OK;
}

esp_err_t i2c_bus_deinit(i2c_port_t port) {
    if (port >= I2C_NUM_MAX) return ESP_ERR_INVALID_ARG;

    if (!s_init_mutex) {
        s_init_mutex = xSemaphoreCreateMutex();
        if (!s_init_mutex) return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(s_init_mutex, portMAX_DELAY);
    if (s_initialized[port]) {
        i2c_driver_delete(port);
        s_initialized[port] = false;
    }
    xSemaphoreGive(s_init_mutex);
    return ESP_OK;
}

bool i2c_bus_is_initialized(i2c_port_t port) {
    if (port >= I2C_NUM_MAX) return false;
    return s_initialized[port];
}
