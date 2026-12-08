/**
 * @file water_level_processor.h
 * @brief API xử lý tín hiệu mực nước: tính toán, lọc nhiễu, hiệu chuẩn
 *
 * Pipeline xử lý:
 *   1. compute_raw()       - Tính khoảng cách thô từ ToF & nhiệt độ
 *   2. apply_filter()      - Lọc Cascade (Median + EMA)
 *   3. apply_calibration() - Hiệu chuẩn tuyến tính (A*x + B)
 */

#pragma once
#include <stdint.h>

/**
 * @brief Cấu hình hiệu chuẩn (tùy chọn)
 *
 * Nếu không truyền cfg (NULL), dùng hệ số mặc định đã đo đạc.
 */
typedef struct {
    float calib_scale_a;   // Hệ số scale A: distance_thực = A * distance_đo + B
    float calib_offset_b;  // Hệ số offset B
} wl_processor_config_t;

/**
 * @brief Khởi tạo bộ xử lý, truyền NULL để dùng hệ số mặc định
 */
void wl_processor_init(const wl_processor_config_t *cfg);

/**
 * @brief Tính khoảng cách thô (cm) từ thời gian echo và nhiệt độ
 * @param tof_us Thời gian echo (microseconds)
 * @param temp_c Nhiệt độ không khí (°C)
 * @return Khoảng cách thô (cm)
 */
float wl_processor_compute_raw(int64_t tof_us, float temp_c);

/**
 * @brief Lọc nhiễu tín hiệu (Median + EMA)
 * @param raw_distance Khoảng cách thô (cm)
 * @return Khoảng cách đã lọc (cm)
 */
float wl_processor_apply_filter(float raw_distance);

/**
 * @brief Hiệu chuẩn tuyến tính
 * @param filtered_distance Khoảng cách đã lọc (cm)
 * @return Khoảng cách đã hiệu chuẩn (cm)
 */
float wl_processor_apply_calibration(float filtered_distance);
