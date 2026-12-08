/**
 * ==========================================================================
 * ssd1306_oled.c - Driver cho màn hình OLED SSD1306 128x64 (I2C)
 * ==========================================================================
 *
 * SSD1306 là chip điều khiển OLED phổ biến, giao tiếp I2C (địa chỉ 0x3C).
 * Độ phân giải: 128×64 pixel, đơn sắc (1 bit/pixel).
 *
 * KIẾN TRÚC:
 *   - Framebuffer: mảng 1024 byte (128×64/8) lưu toàn bộ pixel trong RAM
 *   - Tất cả thao tác vẽ (draw_char, draw_string, draw_hline) chỉ sửa framebuffer
 *   - ssd1306_display() mới thực sự gửi toàn bộ framebuffer lên OLED qua I2C
 *   - Cách này giảm số lần giao tiếp I2C, tăng tốc độ vẽ
 *
 * FONT CHỮ:
 *   - Dùng font 5×7 (rộng 5px, cao 7px) từ file font5x7.h
 *   - Hỗ trợ 96 ký tự ASCII (32-127)
 *   - Mỗi ký tự chiếm 6×8 pixel (có 1px padding)
 * ==========================================================================
 */

#include "ssd1306_oled.h"
#include "font5x7.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "SSD1306";
static i2c_port_t s_port;       // Cổng I2C được lưu sau khi init
static uint8_t    s_addr;       // Địa chỉ I2C của SSD1306 (thường là 0x3C)

// Framebuffer: 128 cột × (64 hàng / 8 bit mỗi byte) = 1024 byte
// Mỗi byte chứa 8 pixel theo chiều dọc (bit 0 = hàng trên cùng của block 8px)
static uint8_t s_framebuf[SSD1306_WIDTH * (SSD1306_HEIGHT / 8)];

/**
 * @brief Gửi 1 byte lệnh (command) đến SSD1306
 *
 * Control byte = 0x00 báo hiệu đây là lệnh (không phải dữ liệu pixel).
 */
static esp_err_t ssd1306_write_cmd(uint8_t cmd)
{
    uint8_t buf[2] = {0x00, cmd};
    return i2c_master_write_to_device(s_port, s_addr, buf, sizeof(buf), pdMS_TO_TICKS(100));
}

/**
 * @brief Gửi dữ liệu pixel đến SSD1306 theo từng chunk 128 byte
 *
 * Control byte = 0x40 báo hiệu đây là dữ liệu hiển thị.
 * Chia nhỏ thành chunk vì I2C buffer có giới hạn.
 */
static esp_err_t ssd1306_write_data(const uint8_t *data, size_t len)
{
    const size_t CHUNK = 128;
    uint8_t buf[CHUNK + 1];
    buf[0] = 0x40;

    for (size_t offset = 0; offset < len; offset += CHUNK) {
        size_t remaining = len - offset;
        size_t chunk_len = (remaining < CHUNK) ? remaining : CHUNK;
        memcpy(buf + 1, data + offset, chunk_len);

        esp_err_t err = i2c_master_write_to_device(s_port, s_addr, buf, chunk_len + 1, pdMS_TO_TICKS(100));
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

/**
 * @brief Khởi tạo SSD1306 với chuỗi lệnh cấu hình
 *
 * Các lệnh khởi tạo (theo thứ tự):
 *   0xAE: Display OFF
 *   0xD5,0x80: Set oscillator frequency
 *   0xA8,0x3F: Set multiplex ratio (64 rows)
 *   0xD3,0x00: Set display offset
 *   0x40: Set start line
 *   0x8D,0x14: Enable charge pump
 *   0x20,0x00: Horizontal addressing mode
 *   0xA1: Segment remap (left-right mirror)
 *   0xC8: COM scan direction (top-bottom mirror)
 *   0xDA,0x12: COM pins configuration
 *   0x81,0xCF: Set contrast
 *   0xD9,0xF1: Set pre-charge period
 *   0xDB,0x40: Set VCOMH voltage
 *   0xA4: Display follows RAM
 *   0xA6: Normal display (not inverted)
 *   0xAF: Display ON
 */
esp_err_t ssd1306_init(i2c_port_t port, uint8_t addr)
{
    s_port = port;
    s_addr = addr;

    static const uint8_t init_cmds[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };

    esp_err_t err;
    for (size_t i = 0; i < sizeof(init_cmds); i++) {
        err = ssd1306_write_cmd(init_cmds[i]);
        if (err != ESP_OK) return err;
    }

    ssd1306_clear();
    err = ssd1306_display();
    return err;
}

/**
 * @brief Xóa toàn bộ framebuffer (tất cả pixel = 0 = tắt)
 */
void ssd1306_clear(void)
{
    memset(s_framebuf, 0x00, sizeof(s_framebuf));
}

/**
 * @brief Bật 1 pixel tại vị trí (x, y) trong framebuffer
 *
 * Cách tổ chức framebuffer:
 *   Mỗi byte quản lý 8 pixel theo chiều dọc.
 *   Byte tại vị trí [x + (y/8)*128] có bit (y%8) tương ứng với pixel (x,y).
 */
static void set_pixel(int x, int y)
{
    if (x < 0 || x >= SSD1306_WIDTH || y < 0 || y >= SSD1306_HEIGHT) return;
    s_framebuf[x + (y / 8) * SSD1306_WIDTH] |= (1 << (y % 8));
}

/**
 * @brief Vẽ 1 ký tự vào framebuffer tại vị trí (x, y)
 *
 * Sử dụng font 5×7: mỗi ký tự rộng 5 cột, cao 7 hàng.
 * Ký tự cách nhau 6px (5px glyph + 1px padding).
 */
void ssd1306_draw_char(int x, int y, char c)
{
    if (c < 32 || c > 127) c = '?';
    const uint8_t *glyph = font5x7[(int)c - 32];
    for (int col = 0; col < 5; col++) {
        uint8_t column_data = glyph[col];
        for (int row = 0; row < 7; row++) {
            if (column_data & (1 << row)) {
                set_pixel(x + col, y + row);
            }
        }
    }
}

void ssd1306_draw_string(int x, int y, const char *str)
{
    if (!str) return;
    int cursor_x = x;
    while (*str) {
        if (cursor_x + 5 > SSD1306_WIDTH) break;
        ssd1306_draw_char(cursor_x, y, *str);
        cursor_x += 6;
        str++;
    }
}

void ssd1306_draw_hline(int x, int y, int width)
{
    for (int i = 0; i < width; i++) {
        set_pixel(x + i, y);
    }
}

/**
 * @brief Gửi toàn bộ framebuffer ra màn hình OLED qua I2C
 *
 * Thiết lập column range (0-127) và page range (0-7),
 * sau đó gửi toàn bộ 1024 byte framebuffer.
 */
esp_err_t ssd1306_display(void)
{
    esp_err_t err;
    err = ssd1306_write_cmd(0x21);
    if (err != ESP_OK) return err;
    err = ssd1306_write_cmd(0x00);
    if (err != ESP_OK) return err;
    err = ssd1306_write_cmd(0x7F);
    if (err != ESP_OK) return err;

    err = ssd1306_write_cmd(0x22);
    if (err != ESP_OK) return err;
    err = ssd1306_write_cmd(0x00);
    if (err != ESP_OK) return err;
    err = ssd1306_write_cmd(0x07);
    if (err != ESP_OK) return err;

    return ssd1306_write_data(s_framebuf, sizeof(s_framebuf));
}
