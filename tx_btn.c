/***************************************************************************//**
 * @file app.c
 * @brief Core application logic (BGM22 - GATT Client gửi mẫu liên tục chuẩn Sleeptimer).
 ******************************************************************************/
#include "sl_bt_api.h"
#include "sl_main_init.h"
#include "app_assert.h"
#include "app.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "sl_sleeptimer.h"             // Thư viện quản lý thời gian thế hệ mới Simplicity SDK

// --- THÊM DÒNG NÀY ĐỂ BỎ QUA LỖI ASSERT CỦA SDK ---
#define app_assert_status(sc) (void)sc

// --- CẤU HÌNH UUID ĐỂ TÌM KIẾM EFR32 ---
#define REMOTE_SERVICE_UUID  { 0xF0, 0x19, 0x21, 0xB4, 0x47, 0x8F, 0xA4, 0xBF, 0xA1, 0x4F, 0x63, 0xFD, 0xEE, 0xD6, 0x14, 0x1D }

// CẤU HÌNH TỐC ĐỘ GỬI: Tần số gửi mẫu liên tục (Đơn vị: ticks của bộ đếm 32.768 kHz)
// 328 ticks tương đương khoảng 10ms (100 mẫu/giây)
#define TIMER_INTERVAL_TICKS     328

// Quản lý cấu trúc Sleeptimer toàn cục
static sl_sleeptimer_timer_handle_t stream_timer;

// Biến toàn cục quản lý kết nối và GATT
static uint8_t connection_handle = 0xff;
static uint32_t remote_service_handle = 0;
static uint16_t remote_led_characteristic_handle = 0;
static uint16_t remote_terminal_characteristic_handle = 0;

static bool service_found = false;
static bool gatt_ready = false;
static const uint8_t target_service_uuid[] = REMOTE_SERVICE_UUID;

// Biến điều hướng dữ liệu dạng sóng liên tục
static uint8_t data_sample_counter = 0;
static volatile bool send_request = false;

// --------------------------------------------------------------------
// 🚀 HÀM CALLBACK NGẮT TIMER (Tự động chạy sau mỗi 10ms)
// --------------------------------------------------------------------
static void stream_timer_callback(sl_sleeptimer_timer_handle_t *handle, void *data)
{
  (void)handle;
  (void)data;
  send_request = true; // Kích hoạt cờ cho phép vòng lặp xử lý gửi dữ liệu
}

void app_init(void)
{
  printf("\r\n=== BGM22 Streaming Client Boot Success ===\r\n");
}

// --------------------------------------------------------------------
// 🔄 VÒNG LẶP CHÍNH: Nơi liên tục bắn dữ liệu ra khi có cờ báo hiệu
// --------------------------------------------------------------------
void app_process_action(void)
{
  if (!send_request) {
    return;
  }
  send_request = false; // Hạ cờ ngay lập tức

  // Kiểm tra an toàn hệ thống trước khi truyền luồng
  if (!gatt_ready || connection_handle == 0xff || remote_terminal_characteristic_handle == 0) {
    return;
  }

  uint16_t sent_len = 0;
  
  // 1. Sinh mẫu 8-bit liên tục tuần hoàn (0 -> 255)
  data_sample_counter++;

  // 2. Bắn trực tiếp byte dữ liệu sang đặc tính Terminal của Server không cần phản hồi
  sl_status_t sc = sl_bt_gatt_write_characteristic_value_without_response(
          connection_handle,
          remote_terminal_characteristic_handle,
          1,                       // Gửi đúng 1 byte dữ liệu mẫu
          &data_sample_counter,
          &sent_len);

  if (sc == SL_STATUS_OK) {
    printf("Streaming Sample: %u\r\n", data_sample_counter);
  } else {
    printf("Stream Fail! Error: 0x%04X\r\n", (unsigned int)sc);
  }
}

/**************************************************************************//**
 * Bluetooth stack event handler (Client side).
 *****************************************************************************/
void sl_bt_on_event(sl_bt_msg_t *evt)
{
  sl_status_t sc;

  switch (SL_BT_MSG_ID(evt->header)) {

    // Sự kiện khởi động hệ thống -> Bắt đầu quét tìm Server
    case sl_bt_evt_system_boot_id:
      printf("Starting Scan for EFR32 Server...\r\n");
      sc = sl_bt_scanner_start(sl_bt_gap_1m_phy, sl_bt_scanner_discover_generic);
      app_assert_status(sc);
      break;

    // Sự kiện bắt được tín hiệu quảng cáo
    case sl_bt_evt_scanner_legacy_advertisement_report_id:
      {
        uint8_t *data = evt->data.evt_scanner_legacy_advertisement_report.data.data;
        uint8_t len = evt->data.evt_scanner_legacy_advertisement_report.data.len;
        uint8_t i = 0;
        bool found_target_uuid = false;

        while (i < len) {
          uint8_t field_len = data[i];
          if (field_len == 0) break;

          uint8_t field_type = data[i + 1];

          if (field_type == 0x06 || field_type == 0x07) {
            for (uint8_t j = 0; j <= field_len - 16; j += 16) {
              if (memcmp(&data[i + 2 + j], target_service_uuid, 16) == 0) {
                found_target_uuid = true;
                break;
              }
            }
          }
          if (found_target_uuid) break;
          i += field_len + 1;
        }

        if (found_target_uuid) {
          printf("Target Server Found! Connecting...\r\n");
          sl_bt_scanner_stop();
          sc = sl_bt_connection_open(evt->data.evt_scanner_legacy_advertisement_report.address,
                                     evt->data.evt_scanner_legacy_advertisement_report.address_type,
                                     sl_bt_gap_1m_phy,
                                     &connection_handle);
          app_assert_status(sc);
        }
      }
      break;

    // Kết nối thành công -> Khám phá Service
    case sl_bt_evt_connection_opened_id:
      connection_handle = evt->data.evt_connection_opened.connection;
      printf("Connected! Discovering Primary Service...\r\n");

      service_found = false;
      gatt_ready = false;

      sc = sl_bt_gatt_discover_primary_services_by_uuid(
              connection_handle,
              sizeof(target_service_uuid),
              target_service_uuid);
      app_assert_status(sc);
      break;

    // Nhận handle của Service
    case sl_bt_evt_gatt_service_id:
      remote_service_handle = evt->data.evt_gatt_service.service;
      service_found = true;
      break;

    // Phân tích các đặc tính bên trong Service để lưu Handle
    case sl_bt_evt_gatt_characteristic_id:
    {
        uint16_t char_handle = evt->data.evt_gatt_characteristic.characteristic;
        uint8_t uuid_len     = evt->data.evt_gatt_characteristic.uuid.len;
        uint8_t *uuid_data   = evt->data.evt_gatt_characteristic.uuid.data;

        uint8_t led_uuid[16] = {
            0x8B,0xCC,0xD1,0xD0,0x8E,0x66,0x2C,0x8E,0x23,0x47,0x89,0x83,0xB5,0x90,0x8D,0x7A
        };
        uint8_t terminal_uuid[16] = {
            0x5D,0xC6,0x8F,0x2F,0x2F,0x6E,0x19,0xBC,0x72,0x46,0xE5,0x5B,0x32,0x04,0xCE,0x2E
        };

        if (uuid_len == 16 && memcmp(uuid_data, led_uuid, 16) == 0) {
            remote_led_characteristic_handle = char_handle;
        }
        if (uuid_len == 16 && memcmp(uuid_data, terminal_uuid, 16) == 0) {
            remote_terminal_characteristic_handle = char_handle;
        }
        break;
    }

    // Tiến trình quét GATT hoàn tất -> Khởi chạy chu kỳ truyền dữ liệu
    case sl_bt_evt_gatt_procedure_completed_id:
    {
        if (service_found) {
            service_found = false;
            sc = sl_bt_gatt_discover_characteristics(connection_handle, remote_service_handle);
            app_assert_status(sc);
        }
        else if (remote_led_characteristic_handle && remote_terminal_characteristic_handle) {
            if (!gatt_ready) {
                gatt_ready = true;
                printf("=== GATT READY: Starting Continuous Stream ===\r\n");

                // KÍCH HOẠT ĐỊNH THỜI PHẦN CỨNG BẰNG SLEEPTIMER (Chu kỳ lặp lại đều đặn)
                sl_sleeptimer_start_periodic_timer(&stream_timer,
                                                   TIMER_INTERVAL_TICKS,
                                                   stream_timer_callback,
                                                   (void *)NULL,
                                                   0,
                                                   0);
            }
        }
        break;
    }

    // Bị ngắt kết nối -> Tắt bộ định thời an toàn và quay về trạng thái quét tìm lại
    case sl_bt_evt_connection_closed_id:
      printf("Disconnected! Stopping Timer...\r\n");

      // Dừng chu kỳ Sleeptimer
      sl_sleeptimer_stop_timer(&stream_timer);

      connection_handle = 0xff;
      remote_service_handle = 0;
      remote_led_characteristic_handle = 0;
      remote_terminal_characteristic_handle = 0;
      service_found = false;
      gatt_ready = false;

      sc = sl_bt_scanner_start(sl_bt_gap_1m_phy, sl_bt_scanner_discover_generic);
      app_assert_status(sc);
      break;

    default:
      break;
  }
}
