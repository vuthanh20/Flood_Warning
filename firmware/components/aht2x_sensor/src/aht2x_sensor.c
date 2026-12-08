/**
 * ==========================================================================
 * aht2x_sensor.c - Driver cho cảm biến nhiệt độ & độ ẩm AHT20/AHT21
 * ==========================================================================
 *
 * AHT20/AHT21 là cảm biến nhiệt độ & độ ẩm kỹ thuật số, giao tiếp I2C.
 * Địa chỉ I2C cố định: 0x38.
 *
 * QUY TRÌNH ĐỌC NHIỆT ĐỘ:
 *   1. Khởi tạo: gửi lệnh 0xBE (Soft Reset) + 0x08, 0x00 (Init)
 *   2. Trigger đo: gửi lệnh 0xAC, 0x33, 0x00
 *   3. Chờ 80ms cho quá trình đo hoàn tất
 *   4. Đọc 6 byte dữ liệu, kiểm tra bit busy (bit 7 của byte 0)
 *   5. Trích xuất 20-bit raw temperature từ byte 3,4,5
 *   6. Công thức: °C = (raw / 2^20) * 200 - 50
 *
 * ĐỘ CHÍNH XÁC: ±0.3°C (AHT20), ±0.5°C (AHT21)
 * ==========================================================================
 */

#include "aht2x_sensor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static i2c_port_t s_i2c_port;  // Lưu cổng I2C để dùng lại ở các lần đọc sau

/**
 * @brief Khởi tạo cảm biến AHT2x
 *
 * 1. Cấu hình và cài đặt I2C driver
 * 2. Gửi lệnh khởi tạo: 0xBE (soft reset), 0x08 (calibrate), 0x00
 *
 * @param cfg Cấu hình I2C (port, chân SDA, chân SCL)
 */
esp_err_t aht2x_init(const aht2x_config_t *cfg) {
    s_i2c_port = cfg->i2c_port;

    i2c_config_t i2c_conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = cfg->sda_pin,
        .scl_io_num = cfg->scl_pin,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = 100000,
    };
    i2c_param_config(s_i2c_port, &i2c_conf);
    i2c_driver_install(s_i2c_port, i2c_conf.mode, 0, 0, 0);

    uint8_t init_cmd[3] = {0xBE, 0x08, 0x00};
    return i2c_master_write_to_device(s_i2c_port, AHT2X_I2C_ADDR, init_cmd, 3, pdMS_TO_TICKS(100));
}

/**
 * @brief Đọc nhiệt độ từ AHT2x
 *
 * @param temperature_c [OUT] Con trỏ nhận giá trị nhiệt độ (°C)
 * @return ESP_OK nếu thành công
 */
esp_err_t aht2x_read_temperature(float *temperature_c) {
    // Gửi lệnh trigger đo: 0xAC, 0x33, 0x00
    uint8_t measure_cmd[3] = {0xAC, 0x33, 0x00};
    esp_err_t err = i2c_master_write_to_device(s_i2c_port, AHT2X_I2C_ADDR, measure_cmd, 3, pdMS_TO_TICKS(100));
    if (err != ESP_OK) return err;

    // Chờ 80ms để cảm biến hoàn tất quá trình đo (theo datasheet)
    vTaskDelay(pdMS_TO_TICKS(80));

    // Đọc 6 byte kết quả: [Status, Humidity_MSB, Humidity_LSB, Humidity+Temp, Temp_MSB, Temp_LSB]
    uint8_t data[6];
    err = i2c_master_read_from_device(s_i2c_port, AHT2X_I2C_ADDR, data, 6, pdMS_TO_TICKS(100));
    if (err != ESP_OK) return err;

    // Kiểm tra bit busy (bit 7 của byte 0): nếu = 1 → cảm biến đang bận
    if ((data[0] & 0x80) != 0) return ESP_ERR_INVALID_RESPONSE;

    // Trích xuất 20-bit raw temperature từ data[3] (4 bit thấp) + data[4] + data[5]
    uint32_t raw_temp = ((uint32_t)(data[3] & 0x0F) << 16) | ((uint32_t)data[4] << 8) | (uint32_t)data[5];
    // Công thức chuyển đổi từ datasheet: °C = (raw / 1048576) * 200 - 50
    *temperature_c = ((float)raw_temp / 1048576.0f) * 200.0f - 50.0f;

    return ESP_OK;
}
