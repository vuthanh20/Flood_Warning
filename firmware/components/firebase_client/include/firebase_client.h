/**
 * @file firebase_client.h
 * @brief HTTP client đơn giản cho Firebase Realtime Database
 *
 * Hỗ trợ 2 thao tác cơ bản qua HTTPS:
 *   - firebase_push_data: Đẩy dữ liệu lên Firebase (HTTP PATCH)
 *   - firebase_get_json:  Tải dữ liệu JSON từ Firebase về (HTTP GET)
 *
 * LƯU Ý: Các hàm mới hơn (firebase_put_current, firebase_post_history,
 *        firebase_patch_buzzer) được định nghĩa trực tiếp trong main.c
 *        để tận dụng cấu hình Firebase URL và xử lý JSON linh hoạt hơn.
 */

#ifndef FIREBASE_CLIENT_H
#define FIREBASE_CLIENT_H

#include "esp_err.h"
#include <stddef.h> // Để dùng size_t

/**
 * @brief Đẩy dữ liệu lên Firebase bằng HTTP PATCH
 * @param db_url     URL đầy đủ đến node Firebase
 * @param muc_nuoc   Mực nước (cm)
 * @param trang_thai Trạng thái ("An toan", "Nguy hiem")
 * @return ESP_OK nếu thành công
 */
// Hàm đẩy dữ liệu lên Firebase (Lưu tức thời)
esp_err_t firebase_push_data(const char* db_url, int muc_nuoc, const char* trang_thai);

/**
 * @brief Tải dữ liệu JSON từ Firebase về ESP32 bằng HTTP GET
 * @param url             URL Firebase cần đọc
 * @param response_buffer [OUT] Buffer chứa kết quả JSON
 * @param max_len         Kích thước tối đa của buffer
 * @return ESP_OK nếu thành công
 */
// HÀM MỚI: Tải dữ liệu JSON từ Firebase về ESP32
esp_err_t firebase_get_json(const char* url, char* response_buffer, size_t max_len);

#endif // FIREBASE_CLIENT_H
