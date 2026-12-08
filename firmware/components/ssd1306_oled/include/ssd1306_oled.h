/**
 * @file ssd1306_oled.h
 * @brief API cho màn hình OLED SSD1306 128×64 (giao tiếp I2C)
 *
 * Độ phân giải: 128×64 pixel, đơn sắc
 * Địa chỉ I2C mặc định: 0x3C
 */

#ifndef SSD1306_OLED_H
#define SSD1306_OLED_H

#include "esp_err.h"
#include "driver/i2c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSD1306_WIDTH   128   // Chiều rộng màn hình (pixel)
#define SSD1306_HEIGHT  64    // Chiều cao màn hình (pixel)

/** @brief Khởi tạo SSD1306, gửi chuỗi lệnh cấu hình */
esp_err_t ssd1306_init(i2c_port_t port, uint8_t addr);

/** @brief Xóa toàn bộ framebuffer */
void ssd1306_clear(void);

/** @brief Vẽ 1 ký tự ASCII vào framebuffer tại (x,y) */
void ssd1306_draw_char(int x, int y, char c);

/** @brief Vẽ chuỗi ký tự vào framebuffer */
void ssd1306_draw_string(int x, int y, const char *str);

/** @brief Vẽ đường kẻ ngang từ (x,y) dài width pixel */
void ssd1306_draw_hline(int x, int y, int width);

/** @brief Gửi toàn bộ framebuffer lên OLED (cập nhật màn hình) */
esp_err_t ssd1306_display(void);

#ifdef __cplusplus
}
#endif

#endif // SSD1306_OLED_H
