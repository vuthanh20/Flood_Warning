#pragma once

#include "esp_err.h"
#include "driver/i2c.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Cấu hình bus I2C dùng chung
 */
typedef struct {
    i2c_port_t i2c_port;      // Cổng I2C (I2C_NUM_0 hoặc I2C_NUM_1)
    gpio_num_t sda_pin;       // Chân SDA
    gpio_num_t scl_pin;       // Chân SCL
    uint32_t   clk_speed_hz;  // Tốc độ clock (Hz), mặc định 100000
} i2c_bus_config_t;

/**
 * @brief Khởi tạo bus I2C một lần duy nhất.
 *        Nếu bus đã được khởi tạo trước đó, hàm trả về ESP_OK và không làm gì thêm.
 *        THREAD-SAFE: an toàn khi gọi từ nhiều component.
 *
 * @param cfg  Cấu hình bus I2C
 * @return     ESP_OK nếu thành công, ESP_ERR_INVALID_ARG nếu cfg NULL,
 *             hoặc lỗi từ i2c_driver_install nếu khởi tạo mới thất bại.
 */
esp_err_t i2c_bus_init(const i2c_bus_config_t *cfg);

/**
 * @brief Giải phóng bus I2C (nếu cần shutdown)
 *
 * @param port  Cổng I2C cần giải phóng
 * @return      ESP_OK
 */
esp_err_t i2c_bus_deinit(i2c_port_t port);

/**
 * @brief Kiểm tra bus I2C đã được khởi tạo chưa
 *
 * @param port  Cổng I2C
 * @return      true nếu đã khởi tạo
 */
bool i2c_bus_is_initialized(i2c_port_t port);

#ifdef __cplusplus
}
#endif
