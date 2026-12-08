/**
 * ==========================================================================
 * main.c - ĐIỂM KHỞI ĐẦU CỦA FIRMWARE
 * ==========================================================================
 *
 * DỰ ÁN:   Hệ thống Giám sát Lũ lụt (Flood Monitoring System)
 * MCU:     ESP32 (dual-core Xtensa LX6)
 * SDK:     ESP-IDF (Espressif IoT Development Framework)
 * RTOS:    FreeRTOS
 *
 * MÔ TẢ TỔNG QUAN:
 *   Firmware này vận hành một trạm đo mực nước từ xa với các chức năng:
 *   1. Đo khoảng cách bằng cảm biến siêu âm HC-SR04 (dùng RMT)
 *   2. Đo nhiệt độ bằng cảm biến AHT20/AHT21 (giao tiếp I2C)
 *   3. Tính toán mực nước từ khoảng cách đo được (có lọc nhiễu + hiệu chuẩn)
 *   4. Hiển thị dữ liệu lên màn hình OLED SSD1306 128x64
 *   5. Đồng bộ dữ liệu lên Firebase Realtime Database qua HTTPS
 *   6. Đồng bộ thời gian từ NTP xuống RTC DS3231
 *   7. Điều khiển còi buzzer cảnh báo theo trạng thái mực nước
 *
 * KIẾN TRÚC (Multi-Tasking trên FreeRTOS):
 *   - sensor_task  (Core 0, priority 5): Đo đạc, xử lý, hiển thị OLED, gửi dữ liệu vào queue
 *   - firebase_task (Core 1, priority 4): Đồng bộ Firebase, đồng bộ NTP→RTC, polling cấu hình
 *
 * LUỒNG DỮ LIỆU (DATA FLOW):
 *   HC-SR04 + AHT2x → water_level_processor → OLED hiển thị
 *                                            → firebase_queue → Firebase
 *                                            → buzzer (nếu vượt ngưỡng)
 *
 * GIAO TIẾP GIỮA 2 TASK:
 *   Dùng FreeRTOS Queue (firebase_queue) để sensor_task gửi dữ liệu
 *   cho firebase_task. Đây là cơ chế thread-safe, không cần mutex.
 * ==========================================================================
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"   // Cung cấp hàm example_connect() để kết nối Wi-Fi
#include "firebase_client.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"              // Bundle chứng chỉ TLS cho kết nối HTTPS
#include "cJSON.h"                        // Thư viện parse/create JSON
#include "esp_sntp.h"                     // SNTP client để đồng bộ thời gian từ Internet
#include <time.h>
#include <sys/time.h>

#include "hc_sr04_rmt.h"                 // Driver cảm biến siêu âm HC-SR04
#include "aht2x_sensor.h"                 // Driver cảm biến nhiệt độ AHT20/AHT21
#include "water_level_processor.h"        // Thuật toán lọc nhiễu & hiệu chuẩn mực nước
#include "ds3231_rtc.h"                   // Driver RTC DS3231 (đồng hồ thời gian thực)
#include "ssd1306_oled.h"                 // Driver màn hình OLED SSD1306

static const char *TAG = "The_Hidden_Gems";  // Tag dùng trong log ESP-IDF

// ============================================================
// ĐỊNH NGHĨA HẰNG SỐ (CONSTANTS)
// ============================================================

#define NODE_ID "tram_do_1"
// Firebase Realtime Database URL (Asia Southeast 1 - Singapore)
#define FIREBASE_HOST "https://flood-c8eda-default-rtdb.asia-southeast1.firebasedatabase.app"
// Khoảng cách từ cảm biến đến đáy kênh/mương (cm).
// Mực nước = SENSOR_HEIGHT_CM - khoảng cách đo được từ cảm biến đến mặt nước
#define SENSOR_HEIGHT_CM 200.0f

// Chân GPIO điều khiển buzzer (còi báo động)
#define BUZZER_PIN 33
#define BUZZER_ON  1   // Mức HIGH = bật còi (active-high)
#define BUZZER_OFF 0    // Mức LOW = tắt còi

// ============================================================
// BIẾN TOÀN CỤC (GLOBAL STATE)
// ============================================================
// Các biến này được chia sẻ giữa sensor_task và firebase_task.
// volatile: ngăn compiler tối ưu hóa sai khi biến được truy cập từ nhiều task.
// Lưu ý: volatile KHÔNG thay thế mutex/semaphore. Ở đây dữ liệu đơn giản
//        (float, bool) nên chấp nhận race condition không nghiêm trọng.

volatile float g_thresh_danger  = 12.0f;  // Ngưỡng nguy hiểm duy nhất (cm); cấu hình lại theo trạm
volatile bool g_web_alarm_enabled = false; // Trạng thái báo động bật/tắt từ web/app (Firebase)
volatile bool g_current_buzzer_state = false; // Trạng thái thực tế của chân GPIO buzzer
volatile bool g_cmd_mute = false;          // Lệnh tắt tiếng còi (mute) - firebase_task bật, sensor_task xử lý
volatile bool g_cmd_unmute = false;        // Lệnh bật lại còi (unmute) - firebase_task bật, sensor_task xử lý

// ============================================================
// CẤU TRÚC DỮ LIỆU (DATA STRUCTURES)
// ============================================================

/**
 * @brief Cấu trúc dữ liệu gửi giữa sensor_task và firebase_task qua Queue
 *
 * Queue là cơ chế giao tiếp inter-task an toàn (thread-safe) duy nhất.
 * sensor_task gửi dữ liệu vào queue, firebase_task nhận và đẩy lên Firebase.
 */
typedef struct {
    float water_level;       // Mực nước hiện tại (cm)
    char status[20];         // Trạng thái: "An toan" / "Nguy hiem"
    int buzzer_sync_cmd;     // Lệnh đồng bộ buzzer: 0=không đổi, 1=bật buzzer, 2=tắt buzzer
    char rtc_time[32];       // Thời gian từ RTC DS3231 (định dạng: HH:MM:SS - DD/MM/20YY)
} sensor_data_t;

// Queue handle - được tạo trong app_main(), dùng bởi cả 2 task
QueueHandle_t firebase_queue;

/**
 * @brief Gửi dữ liệu lịch sử lên Firebase (HTTP POST vào /lich_su/<node_id>.json)
 *
 * Firebase Realtime Database sẽ tự động sinh key duy nhất cho mỗi lần POST,
 * tạo thành danh sách lịch sử theo thời gian (không ghi đè dữ liệu cũ).
 *
 * @param node_id     ID của trạm đo (ví dụ: "tram_do_1")
 * @param water_level Mực nước (cm)
 * @param status      Trạng thái ("An toan", "Nguy hiem")
 * @param rtc_time    Thời gian từ RTC DS3231
 */
void firebase_post_history(const char* node_id, float water_level, const char* status, const char* rtc_time) {
    char url[256];
    char post_data[256];
    sprintf(url, "%s/lich_su/%s.json", FIREBASE_HOST, node_id);

    // ".sv": "timestamp" → Firebase Server Value, dùng timestamp từ máy chủ Firebase
    // để tránh sai lệch do clock của ESP32 không chính xác
    sprintf(post_data, "{\"muc_nuoc\": %.1f, \"trang_thai\": \"%s\", \"thoi_gian_rtc\": \"%s\", \"timestamp\": {\".sv\": \"timestamp\"}}",
            water_level, status, rtc_time);

    esp_http_client_config_t config = {
        .url = url, .method = HTTP_METHOD_POST, .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, post_data, strlen(post_data));
    esp_http_client_perform(client);
    esp_http_client_cleanup(client);
}

/**
 * @brief Cập nhật dữ liệu HIỆN TẠI lên Firebase (HTTP PUT vào /<node_id>.json)
 *
 * Dùng PUT để ghi đè toàn bộ dữ liệu của node. Firebase chỉ giữ 1 bản ghi
 * "hiện tại" mới nhất cho mỗi trạm đo.
 *
 * @param node_id     ID trạm đo
 * @param water_level Mực nước (cm)
 * @param status      Trạng thái
 * @param rtc_time    Thời gian RTC
 */
void firebase_put_current(const char* node_id, float water_level, const char* status, const char* rtc_time) {
    char url[256];
    char post_data[256];
    sprintf(url, "%s/%s.json", FIREBASE_HOST, node_id);

    sprintf(post_data, "{\"muc_nuoc\": %.1f, \"trang_thai\": \"%s\", \"thoi_gian_rtc\": \"%s\"}",
            water_level, status, rtc_time);

    esp_http_client_config_t config = {
        .url = url, .method = HTTP_METHOD_PUT, .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, post_data, strlen(post_data));
    esp_http_client_perform(client);
    esp_http_client_cleanup(client);
}

/**
 * @brief Cập nhật trạng thái buzzer lên Firebase (HTTP PATCH)
 *
 * Dùng PATCH để chỉ cập nhật trường "trang_thai" trong /canh_bao/<node>.json,
 * không ảnh hưởng đến các trường khác.
 *
 * @param node_id ID trạm đo
 * @param state   true = buzzer đang kêu, false = buzzer đã tắt
 */
void firebase_patch_buzzer(const char* node_id, bool state) {
    char url[256];
    char post_data[50];
    sprintf(url, "%s/canh_bao/%s.json", FIREBASE_HOST, node_id);
    sprintf(post_data, "{\"trang_thai\": %s}", state ? "true" : "false");

    esp_http_client_config_t config = {
        .url = url, .method = HTTP_METHOD_PATCH, .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, post_data, strlen(post_data));
    esp_http_client_perform(client);
    esp_http_client_cleanup(client);
}

/**
 * ==========================================================================
 * firebase_task - TASK ĐỒNG BỘ DỮ LIỆU & CẤU HÌNH VỚI FIREBASE
 * ==========================================================================
 * Chạy trên Core 1, priority 4 (thấp hơn sensor_task để ưu tiên đo đạc).
 *
 * 3 NHIỆM VỤ CHÍNH (chạy tuần tự trong vòng lặp vô hạn):
 *
 * 1. POLLING CẤU HÌNH (mỗi 2 giây):
 *    - Đọc /nguong_canh_bao/<node>.json → cập nhật g_thresh_danger
 *    - Đọc /canh_bao/<node>.json → phát hiện lệnh bật/tắt buzzer từ xa
 *
 * 2. ĐỒNG BỘ THỜI GIAN (mỗi 12 giờ):
 *    - Lấy thời gian từ NTP server (pool.ntp.org, time.nist.gov)
 *    - Ghi xuống RTC DS3231 để giữ thời gian chính xác ngay cả khi mất Wi-Fi
 *
 * 3. ĐẨY DỮ LIỆU LÊN FIREBASE (khi nhận được từ firebase_queue):
 *    - PUT dữ liệu hiện tại vào /<node>.json (ghi đè)
 *    - POST dữ liệu lịch sử vào /lich_su/<node>.json (tích lũy)
 *    - PATCH trạng thái buzzer vào /canh_bao/<node>.json (khi có thay đổi)
 *
 * @param pvParameters Không sử dụng (truyền NULL khi tạo task)
 * ==========================================================================
 */
void firebase_task(void *pvParameters) {
    // === KHỞI TẠO KẾT NỐI WI-FI & SNTP (chạy 1 lần) ===
    ESP_LOGI(TAG, "[MẠNG] Đang kết nối Wi-Fi ngầm...");
    if (example_connect() == ESP_OK) {
        ESP_LOGI(TAG, "[MẠNG] Wi-Fi OK! Bắt đầu đồng bộ Firebase.");

        // Khởi tạo đồng bộ thời gian SNTP
        // SNTP_OPMODE_POLL: tự động poll server định kỳ để duy trì đồng bộ
        // SNTP_SYNC_MODE_IMMED: đồng bộ ngay lập tức khi gọi esp_sntp_init()
        esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
        sntp_set_sync_mode(SNTP_SYNC_MODE_IMMED);
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_setservername(1, "time.nist.gov");
        esp_sntp_init();
        setenv("TZ", "UTC-7", 1); // Timezone Việt Nam (UTC+7)
        tzset();
    }

    sensor_data_t rx_data;
    char url_buffer[256];
    char json_buffer[1024];
    TickType_t last_sync_time = 0;

    // ============================================================
    // VÒNG LẶP CHÍNH CỦA FIREBASE TASK
    // ============================================================
    while (1) {
        // === NHIỆM VỤ 1: POLLING CẤU HÌNH TỪ FIREBASE (mỗi 2 giây) ===
        if (xTaskGetTickCount() - last_sync_time >= pdMS_TO_TICKS(2000)) {
            // ── Đọc ngưỡng nguy hiểm duy nhất từ /nguong_canh_bao/<node>.json ──
            sprintf(url_buffer, "%s/nguong_canh_bao/%s.json", FIREBASE_HOST, NODE_ID);
            if (firebase_get_json(url_buffer, json_buffer, sizeof(json_buffer)) == ESP_OK) {
                cJSON *root = cJSON_Parse(json_buffer);
                if (root) {

                    cJSON *c_danger = cJSON_GetObjectItem(root, "nguy_hiem");
                    if (cJSON_IsNumber(c_danger) && isfinite(c_danger->valuedouble) && c_danger->valuedouble > 0.0 && c_danger->valuedouble <= FLT_MAX) {
                        g_thresh_danger = (float)c_danger->valuedouble;
                    }
                    cJSON_Delete(root);
                }
            }

            // ── Đọc trạng thái báo động từ /canh_bao/<node>.json ──
            sprintf(url_buffer, "%s/canh_bao/%s.json", FIREBASE_HOST, NODE_ID);
            if (firebase_get_json(url_buffer, json_buffer, sizeof(json_buffer)) == ESP_OK) {
                cJSON *root = cJSON_Parse(json_buffer);
                if (root) {
                    cJSON *c_status = cJSON_GetObjectItem(root, "trang_thai");
                    if (c_status && cJSON_IsBool(c_status)) {
                        bool new_web_state = cJSON_IsTrue(c_status);
                        if (g_web_alarm_enabled == true && new_web_state == false) g_cmd_mute = true;
                        if (g_web_alarm_enabled == false && new_web_state == true) g_cmd_unmute = true;
                        g_web_alarm_enabled = new_web_state;
                    }
                    cJSON_Delete(root);
                }
            }
            last_sync_time = xTaskGetTickCount();
        }

        // === NHIỆM VỤ 2: ĐỒNG BỘ NTP → RTC DS3231 (lần đầu + mỗi 12h) ===
        // Đồng bộ thời gian DS3231 từ NTP (Lần đầu và mỗi 12 tiếng)
        static TickType_t last_ntp_sync = 0;
        time_t now = 0;
        struct tm timeinfo = { 0 };
        time(&now);
        localtime_r(&now, &timeinfo);

        // now > 1600000000 means year > 2020 (NTP is synced)
        // Unix timestamp 1600000000 ≈ 2020-09-13 → xác nhận NTP đã đồng bộ thành công
        if (now > 1600000000 &&
            (last_ntp_sync == 0 || (xTaskGetTickCount() - last_ntp_sync >= pdMS_TO_TICKS(12 * 60 * 60 * 1000)))) {

            // Chuyển đổi struct tm (POSIX) → ds3231_time_t (cấu trúc riêng của driver RTC)
            ds3231_time_t rtc_time;
            rtc_time.year   = timeinfo.tm_year % 100;
            rtc_time.month  = timeinfo.tm_mon + 1;
            rtc_time.date   = timeinfo.tm_mday;
            rtc_time.day    = timeinfo.tm_wday + 1;
            rtc_time.hour   = timeinfo.tm_hour;
            rtc_time.minute = timeinfo.tm_min;
            rtc_time.second = timeinfo.tm_sec;

            if (ds3231_set_time(&rtc_time) == ESP_OK) {
                ESP_LOGI(TAG, "RTC cap nhat tu NTP: %02d/%02d/20%02d %02d:%02d:%02d",
                         rtc_time.date, rtc_time.month, rtc_time.year,
                         rtc_time.hour, rtc_time.minute, rtc_time.second);
                last_ntp_sync = xTaskGetTickCount() ? xTaskGetTickCount() : 1; // Đảm bảo khác 0 (tránh sync lại ngay)
            } else {
                ESP_LOGW(TAG, "Loi ghi thoi gian xuong RTC!");
            }
        }

        // === NHIỆM VỤ 3: ĐẨY DỮ LIỆU LÊN FIREBASE (khi có dữ liệu từ sensor_task) ===
        // xQueueReceive timeout 100ms → không block vòng lặp, vẫn poll cấu hình đều đặn
        if (xQueueReceive(firebase_queue, &rx_data, pdMS_TO_TICKS(100)) == pdPASS) {
            ESP_LOGW(TAG, "=> FIREBASE: %s | %.1f cm | %s", rx_data.rtc_time, rx_data.water_level, rx_data.status);

            // PUT: cập nhật dữ liệu hiện tại (ghi đè)
            firebase_put_current(NODE_ID, rx_data.water_level, rx_data.status, rx_data.rtc_time);
            // POST: thêm vào lịch sử (tích lũy, không ghi đè)
            firebase_post_history(NODE_ID, rx_data.water_level, rx_data.status, rx_data.rtc_time);

            // Đồng bộ lệnh buzzer:
            // sync_cmd=1: buzzer vừa được bật (danger) → PATCH true lên Firebase
            // sync_cmd=2: buzzer vừa được tắt (hết danger) → PATCH false lên Firebase
            if (rx_data.buzzer_sync_cmd == 1) {
                firebase_patch_buzzer(NODE_ID, true);
                g_web_alarm_enabled = true;
            } else if (rx_data.buzzer_sync_cmd == 2) {
                firebase_patch_buzzer(NODE_ID, false);
                g_web_alarm_enabled = false;
            }
        }
    }
}

/**
 * ==========================================================================
 * sensor_task - TASK ĐO ĐẠC, XỬ LÝ & HIỂN THỊ
 * ==========================================================================
 * Chạy trên Core 0, priority 5 (cao hơn firebase_task để ưu tiên đo đạc real-time).
 *
 * CHU KỲ: 500ms mỗi lần đo.
 *
 * QUY TRÌNH MỖI CHU KỲ (10 bước):
 *   1. Đọc nhiệt độ từ AHT20/AHT21
 *   2. Phát xung siêu âm HC-SR04, đo thời gian echo (ToF - Time of Flight)
 *   3. Tính khoảng cách thô (vận tốc âm thanh hiệu chỉnh theo nhiệt độ)
 *   4. Lọc nhiễu: Median Filter (cửa sổ 5) → EMA Filter (alpha=0.15)
 *   5. Hiệu chuẩn tuyến tính: dist = A*raw + B
 *   6. Tính mực nước: water_level = SENSOR_HEIGHT_CM - distance
 *   7. Xác định trạng thái (An toan / Nguy hiem)
 *   8. Điều khiển buzzer theo logic cảnh báo + mute/unmute
 *   9. Hiển thị lên OLED: thời gian, mực nước, nhiệt độ, trạng thái
 *  10. Gửi dữ liệu vào firebase_queue nếu đến thời điểm gửi
 *
 * LOGIC BUZZER:
 *   - Danger:  Buzzer kêu LIÊN TỤC (trừ khi bị mute 30s)
 *   - Warning: Buzzer kêu nếu được bật từ web (g_web_alarm_enabled)
 *   - Safe:    Buzzer tắt
 *   - Mute:    Tạm tắt còi 30 giây khi có lệnh từ xa, sau đó tự unmute
 *
 * LOGIC GỬI DỮ LIỆU LÊN FIREBASE:
 *   - Trạng thái thay đổi (an toàn ↔ nguy hiểm): gửi NGAY
 *   - Đang báo động: gửi mỗi 5 giây (ALERT_INTERVAL)
 *   - Bình thường:   gửi mỗi 10 giây (NORMAL_INTERVAL)
 *   - Có lệnh đồng bộ buzzer: gửi NGAY
 *
 * @param pvParameters Không sử dụng
 * ==========================================================================
 */
void sensor_task(void *pvParameters) {
    // ================================================================
    // BIẾN TRẠNG THÁI CỤC BỘ (static = giữ giá trị qua các chu kỳ)
    // ================================================================
    TickType_t last_sent_time = 0;

    // was_danger: chu kỳ trước có nguy hiểm không (để biết khi nào hết danger)
    // is_muted: đang trong trạng thái mute tạm thời không
    static bool was_danger = false, is_muted = false;
    static TickType_t mute_start_time = 0;  // Thời điểm bắt đầu mute (để tính 30s)

    // Tần suất gửi dữ liệu lên Firebase
    const TickType_t NORMAL_INTERVAL = pdMS_TO_TICKS(10000);  // 10 giây khi bình thường
    const TickType_t ALERT_INTERVAL = pdMS_TO_TICKS(5000);    // 5 giây khi đang báo động

    // ============================================================
    // VÒNG LẶP CHÍNH - Mỗi chu kỳ 500ms
    // ============================================================
    while (1) {
        // ── Bước 1+2: Đọc nhiệt độ & đo siêu âm ──
        float temp_c = 25.0f;   // Giá trị mặc định nếu sensor lỗi
        int64_t tof_us = 0;     // Time of Flight (microseconds)

        aht2x_read_temperature(&temp_c);
        esp_err_t r = hc_sr04_rmt_measure_us(&tof_us);

        if (r == ESP_OK) {
            // ── Bước 3-5: Pipeline xử lý tín hiệu ──
            float raw_dist = wl_processor_compute_raw(tof_us, temp_c);       // (3) Khoảng cách thô (cm)
            float filtered_dist = wl_processor_apply_filter(raw_dist);        // (4) Lọc Median + EMA
            float final_dist = wl_processor_apply_calibration(filtered_dist); // (5) Hiệu chuẩn tuyến tính
            // ── Bước 6: Tính mực nước (cm) ──
            float current_water_level = SENSOR_HEIGHT_CM - final_dist;

            // ── Bước 7: Xác định trạng thái ──
            bool is_danger = (current_water_level >= g_thresh_danger);


            char current_status[20];
            if (is_danger) strcpy(current_status, "Nguy hiem");

            else strcpy(current_status, "An toan");

            // ── Bước 8: Logic điều khiển buzzer ──
            // Xử lý lệnh mute/unmute từ firebase_task (g_cmd_mute, g_cmd_unmute)
            if (g_cmd_mute) { is_muted = true; mute_start_time = xTaskGetTickCount(); g_cmd_mute = false; }
            if (g_cmd_unmute) { is_muted = false; g_cmd_unmute = false; }
            // Tự động unmute sau 30 giây (tránh quên tắt mute)
            if (is_muted && (xTaskGetTickCount() - mute_start_time >= pdMS_TO_TICKS(30000))) is_muted = false;

            // Xác định trạng thái buzzer mục tiêu dựa trên mức nguy hiểm & lệnh từ xa
            bool target_buzzer_state = false;
            int sync_cmd = 0;  // 0=không thay đổi, 1=cần bật buzzer, 2=cần tắt buzzer
            if (is_danger) {
                // Nguy hiểm: luôn bật buzzer (trừ khi đang bị mute)
                target_buzzer_state = !is_muted;
            } else {
                // Không còn nguy hiểm → reset trạng thái mute
                is_muted = false;
                // Dưới ngưỡng nguy hiểm: buzzer theo lệnh từ web (g_web_alarm_enabled)
                target_buzzer_state = g_web_alarm_enabled;
                // Nếu vừa hết danger → tắt buzzer ngay (ưu tiên an toàn)
                if (was_danger) target_buzzer_state = false;
            }

            // Chỉ ghi GPIO khi trạng thái thực sự thay đổi (tránh thao tác dư thừa)
            if (target_buzzer_state != g_current_buzzer_state) {
                gpio_set_level(BUZZER_PIN, target_buzzer_state ? BUZZER_ON : BUZZER_OFF);
                g_current_buzzer_state = target_buzzer_state;
                // Đồng bộ trạng thái buzzer với Firebase:
                // - Buzzer bật nhưng web chưa bật → gửi lệnh bật (sync_cmd=1)
                // - Buzzer tắt nhưng web đang bật + vừa hết danger → gửi lệnh tắt (sync_cmd=2)
                if (target_buzzer_state == true && g_web_alarm_enabled == false) sync_cmd = 1;
                if (target_buzzer_state == false && g_web_alarm_enabled == true && was_danger) sync_cmd = 2;
            }

            // ── Bước 9: Hiển thị OLED ──
            // Đọc thời gian từ RTC DS3231
            ds3231_time_t rtc_now;
            bool rtc_ok = (ds3231_get_time(&rtc_now) == ESP_OK);

            // Vẽ lên framebuffer (chưa gửi ra OLED)
            ssd1306_clear();
            char oled_buf[32];
            // Dòng 1: Ngày giờ (DD/MM/YYYY HH:MM)
            if (rtc_ok) {
                sprintf(oled_buf, "%02d/%02d/20%02d %02d:%02d", rtc_now.date, rtc_now.month, rtc_now.year, rtc_now.hour, rtc_now.minute);
            } else {
                strcpy(oled_buf, "--/--/---- --:--");  // Hiển thị lỗi nếu RTC không phản hồi
            }
            ssd1306_draw_string(0, 0, oled_buf);
            ssd1306_draw_hline(0, 10, 128);  // Đường kẻ ngang phân cách header

            // Dòng 2: Mực nước (cm)
            sprintf(oled_buf, "Muc nuoc: %.1f cm", current_water_level);
            ssd1306_draw_string(0, 16, oled_buf);

            // Dòng 3: Nhiệt độ (°C)
            sprintf(oled_buf, "Nhiet do: %.1f C", temp_c);
            ssd1306_draw_string(0, 28, oled_buf);

            // Dòng 4: Trạng thái (An toan / Nguy hiem)
            ssd1306_draw_string(0, 44, current_status);
            // Gửi toàn bộ framebuffer ra màn hình OLED
            ssd1306_display();

            // ── Bước 10: Quyết định gửi dữ liệu lên Firebase ──
            bool should_send = false;
            bool is_alert = is_danger;
            // Logic gửi:
            // - Vừa chuyển sang trạng thái báo động → gửi NGAY
            // - Đang trong trạng thái báo động → gửi mỗi 5 giây
            // - Trạng thái bình thường → gửi mỗi 10 giây
            // - Có lệnh đồng bộ buzzer → gửi NGAY
            if (is_danger != was_danger) should_send = true; // Gửi ngay cả khi nước dâng và rút qua ngưỡng
            else if (is_alert && (xTaskGetTickCount() - last_sent_time >= ALERT_INTERVAL)) should_send = true;
            else if (!is_alert && (xTaskGetTickCount() - last_sent_time >= NORMAL_INTERVAL)) should_send = true;
            if (sync_cmd != 0) should_send = true;

            // Đóng gói dữ liệu và gửi qua Queue
            if (should_send) {
                sensor_data_t tx_data;
                tx_data.water_level = current_water_level;
                strcpy(tx_data.status, current_status);
                tx_data.buzzer_sync_cmd = sync_cmd;

                if (rtc_ok) {
                    sprintf(tx_data.rtc_time, "%02d:%02d:%02d - %02d/%02d/20%02d",
                            rtc_now.hour, rtc_now.minute, rtc_now.second,
                            rtc_now.date, rtc_now.month, rtc_now.year);
                } else {
                    strcpy(tx_data.rtc_time, "Loi_Mat_Ket_Noi_RTC");
                }

                // xQueueSend với timeout=0: nếu queue đầy, bỏ qua (không block sensor_task)
                if (xQueueSend(firebase_queue, &tx_data, 0) == pdPASS) {
                    last_sent_time = xTaskGetTickCount();
                }
            }
            // Lưu trạng thái cho chu kỳ sau (để phát hiện thay đổi)

            was_danger = is_danger;
        }
        // Nghỉ 500ms trước chu kỳ tiếp theo
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/**
 * ==========================================================================
 * app_main() - HÀM KHỞI TẠO CHÍNH (ENTRY POINT CỦA ESP-IDF)
 * ==========================================================================
 *
 * ESP-IDF gọi app_main() sau khi khởi tạo FreeRTOS và các thành phần cơ bản.
 * Đây là nơi khởi tạo tất cả phần cứng và tạo các task.
 *
 * QUY TRÌNH KHỞI TẠO (theo thứ tự):
 *   1. NVS (Non-Volatile Storage) - lưu cấu hình Wi-Fi, calibration...
 *   2. TCP/IP stack (esp_netif) & Event loop - nền tảng cho Wi-Fi/HTTP
 *   3. GPIO buzzer - cấu hình chân output
 *   4. HC-SR04 (RMT) - cảm biến siêu âm đo khoảng cách
 *   5. AHT2x (I2C) - cảm biến nhiệt độ
 *   6. DS3231 (I2C) - đồng hồ thời gian thực
 *   7. SSD1306 (I2C) - màn hình OLED
 *   8. Water Level Processor - bộ lọc & hiệu chuẩn (dùng mặc định nếu cfg=NULL)
 *   9. FreeRTOS Queue - kênh giao tiếp sensor_task → firebase_task
 *  10. Tạo 2 task và gán vào 2 core riêng biệt
 *
 * PHÂN CHIA CPU:
 *   - Core 0 (PRO_CPU): sensor_task, priority 5, stack 4KB
 *   - Core 1 (APP_CPU): firebase_task, priority 4, stack 8KB (cần nhiều vì HTTP/TLS)
 * ==========================================================================
 */
void app_main(void) {
    // ── 1. Khởi tạo NVS (Non-Volatile Storage) ──
    // NVS lưu cấu hình Wi-Fi và dữ liệu calibration
    esp_err_t ret = nvs_flash_init();
    // Nếu phân vùng NVS bị lỗi (hết trang hoặc phiên bản mới), xóa và tạo lại
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // ── 2. Khởi tạo TCP/IP stack & Event loop (nền tảng mạng) ──
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // ── 3. Cấu hình GPIO buzzer ──
    gpio_reset_pin(BUZZER_PIN);
    gpio_set_direction(BUZZER_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(BUZZER_PIN, BUZZER_OFF);  // Mặc định: tắt buzzer

    // ── 4. Khởi tạo cảm biến siêu âm HC-SR04 (dùng RMT peripheral) ──
    // RMT (Remote Control) cho phép đo xung với độ phân giải cao (1MHz = 1µs)
    hc_sr04_rmt_config_t hc_cfg = { .trig_gpio = 18, .echo_gpio = 19, .rmt_resolution_hz = 1000000, .max_distance_cm = 400 };
    hc_sr04_rmt_init(&hc_cfg);

    // ── 5. Khởi tạo cảm biến nhiệt độ AHT20/AHT21 ──
    aht2x_config_t aht_cfg = { .i2c_port = I2C_NUM_0, .sda_pin = 25, .scl_pin = 26 };
    aht2x_init(&aht_cfg);

    // ── 6. Khởi tạo RTC DS3231 ──
    if (ds3231_init() == ESP_OK) {
        ESP_LOGI(TAG, "Khoi tao RTC DS3231 thanh cong!");
    } else {
        ESP_LOGE(TAG, "Loi khoi tao RTC DS3231!");
    }

    // ── 7. Khởi tạo OLED SSD1306 (địa chỉ I2C mặc định: 0x3C) ──
    if (ssd1306_init(I2C_NUM_0, 0x3C) == ESP_OK) {
        ESP_LOGI(TAG, "Khoi tao OLED SSD1306 thanh cong!");
    } else {
        ESP_LOGE(TAG, "Loi khoi tao OLED SSD1306!");
    }

    // ── 8. Khởi tạo bộ xử lý mực nước (NULL = dùng hệ số hiệu chuẩn mặc định) ──
    wl_processor_init(NULL);

    // ── 9. Tạo FreeRTOS Queue (giao tiếp inter-task thread-safe) ──
    // Queue chứa tối đa 10 phần tử sensor_data_t
    firebase_queue = xQueueCreate(10, sizeof(sensor_data_t));

    // ── 10. Tạo 2 FreeRTOS task, mỗi task gán vào 1 core riêng ──
    ESP_LOGI(TAG, "Hệ thống đã khởi động. Đang chạy đo đạc cục bộ...");
    xTaskCreatePinnedToCore(sensor_task, "sensor_task", 4096, NULL, 5, NULL, 0);
    xTaskCreatePinnedToCore(firebase_task, "firebase_task", 8192, NULL, 4, NULL, 1);
}
