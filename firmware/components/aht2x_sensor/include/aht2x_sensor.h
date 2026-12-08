/**
 * @file aht2x_sensor.h
 * @brief Cấu hình và API cho cảm biến nhiệt độ & độ ẩm AHT20/AHT21 (I2C)
 *
 * Địa chỉ I2C mặc định: 0x38
 * Độ chính xác: ±0.3°C (AHT20), ±0.5°C (AHT21)
 */

#pragma once
#include "esp_err.h"
#include "driver/i2c.h"

#define AHT2X_I2C_ADDR 0x38    // Địa chỉ I2C cố định của AHT20/AHT21

/**
 * @brief Cấu hình I2C cho cảm biến AHT2x
 */
typedef struct {
    i2c_port_t i2c_port;  // Cổng I2C (I2C_NUM_0 hoặc I2C_NUM_1)
    int sda_pin;          // Chân SDA
    int scl_pin;          // Chân SCL
} aht2x_config_t;

/**
 * @brief Khởi tạo cảm biến AHT2x
 * @param cfg Cấu hình I2C
 * @return ESP_OK nếu thành công
 */
esp_err_t aht2x_init(const aht2x_config_t *cfg);

/**
 * @brief Đọc nhiệt độ từ cảm biến
 * @param temperature_c [OUT] Con trỏ nhận nhiệt độ (°C)
 * @return ESP_OK nếu thành công
 */
esp_err_t aht2x_read_temperature(float *temperature_c);
