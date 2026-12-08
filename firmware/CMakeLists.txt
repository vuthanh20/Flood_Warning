# ============================================================================
# CMakeLists.txt - Cấu hình build ESP-IDF cho Firmware Giám sát Lũ lụt
# ============================================================================
#
# Dự án: Flood Monitoring System
# Target: ESP32
# SDK: ESP-IDF (Espressif IoT Development Framework)
#
# LƯU Ý:
# - EXTRA_COMPONENT_DIRS: thêm thư mục protocol_examples_common của ESP-IDF
#   để dùng hàm example_connect() (kết nối Wi-Fi đơn giản)
# - Các component tự động được phát hiện từ thư mục components/
# ============================================================================

cmake_minimum_required(VERSION 3.16)

# Thêm dòng này nếu bạn dùng hàm example_connect() của ESP-IDF
set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(flood_monitoring_system)
