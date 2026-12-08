/**
 * @file hc_sr04_rmt.h
 * @brief Cấu hình và API cho cảm biến siêu âm HC-SR04 (dùng RMT peripheral)
 *
 * Cảm biến hoạt động bằng cách phát xung TRIG 10µs, sau đó đo độ rộng
 * xung ECHO để tính thời gian sóng siêu âm đi-về.
 */

#pragma once

#include "esp_err.h"
#include "driver/gpio.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Cấu hình chân và thông số RMT cho HC-SR04
 */
typedef struct {
    gpio_num_t trig_gpio;         // Chân GPIO kết nối với TRIG
    gpio_num_t echo_gpio;         // Chân GPIO kết nối với ECHO
    uint32_t rmt_resolution_hz;   // Độ phân giải RMT (Hz), thường là 1,000,000 = 1µs
    uint32_t max_distance_cm;     // Khoảng cách tối đa cần đo (cm)
} hc_sr04_rmt_config_t;

/**
 * @brief Khởi tạo module HC-SR04 với RMT
 *
 * @param cfg Cấu hình chân TRIG, ECHO và thông số RMT
 * @return ESP_OK nếu thành công
 */
esp_err_t hc_sr04_rmt_init(const hc_sr04_rmt_config_t *cfg);

/**
 * @brief Đo thời gian echo (không tính khoảng cách)
 *
 * Hàm trả về thời gian HIGH của chân ECHO (microseconds).
 * Việc chuyển đổi sang cm được thực hiện ở water_level_processor.
 *
 * @param time_us [OUT] Con trỏ nhận thời gian echo (µs)
 * @return ESP_OK nếu thành công, ESP_ERR_TIMEOUT nếu không nhận được echo
 */
// Đã đổi thành trả về thời gian sóng dội (microseconds)
esp_err_t hc_sr04_rmt_measure_us(int64_t *time_us);

#ifdef __cplusplus
}
#endif
