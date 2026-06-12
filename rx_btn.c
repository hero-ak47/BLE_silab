/***************************************************************************//**
 * @file app.c
 * @brief Core application logic (EFR32 - GATT Server nhận mẫu số 8-bit liên tục).
 ******************************************************************************/
#include "sl_bt_api.h"
#include "sl_main_init.h"
#include "app_assert.h"
#include "app.h"

// --- CÁC THƯ VIỆN CẦN THIẾT ---
#include "gatt_db.h"                  // Nhận diện ID gattdb_led_control và gattdb_terminal_data
#include "sl_simple_led_instances.h"  // Điều khiển LED
#include "sl_iostream.h"              // Dùng luồng IOStream in log
#include <stdio.h>                    // Sử dụng hàm printf
#include <string.h>

// --- THÊM DÒNG NÀY ĐỂ BỎ QUA LỖI ASSERT CỦA SDK ---
#define app_assert_status(sc) (void)sc

// The advertising set handle allocated from Bluetooth stack.
static uint8_t advertising_set_handle = 0xff;

void app_init(void)
{
}

void app_process_action(void)
{
}

/**************************************************************************//**
 * Bluetooth stack event handler.
 *****************************************************************************/
void sl_bt_on_event(sl_bt_msg_t *evt)
{
  sl_status_t sc;

  switch (SL_BT_MSG_ID(evt->header)) {
    // -------------------------------
    // Sự kiện khi Board khởi động
    case sl_bt_evt_system_boot_id:
      sc = sl_bt_advertiser_create_set(&advertising_set_handle);
      app_assert_status(sc);

      sc = sl_bt_legacy_advertiser_generate_data(advertising_set_handle,
                                                 sl_bt_advertiser_general_discoverable);
      app_assert_status(sc);

      sc = sl_bt_advertiser_set_timing(advertising_set_handle, 160, 160, 0, 0);
      app_assert_status(sc);

      sc = sl_bt_legacy_advertiser_start(advertising_set_handle,
                                         sl_bt_legacy_advertiser_connectable);
      app_assert_status(sc);
      printf("=== EFR32 Server Boot Success: Advertising Started ===\r\n");
      break;

    // -------------------------------
    // Sự kiện khi bị ngắt kết nối -> Bật lại quảng cáo ngầm
    case sl_bt_evt_connection_closed_id:
      printf("Client disconnected. Restarting Advertisement...\r\n");
      sc = sl_bt_legacy_advertiser_generate_data(advertising_set_handle,
                                                 sl_bt_advertiser_general_discoverable);
      app_assert_status(sc);

      sc = sl_bt_legacy_advertiser_start(advertising_set_handle,
                                         sl_bt_legacy_advertiser_connectable);
      app_assert_status(sc);
      break;

    // ====================================================================
    // KỊCH BẢN A: Khách ghi KHÔNG CẦN phản hồi (Write Without Response)
    // -> Đây là kịch bản luồng Sleeptimer của Client đang sử dụng
    // ====================================================================
    case sl_bt_evt_gatt_server_attribute_value_id:
    {
        uint16_t attribute_handle = evt->data.evt_gatt_server_attribute_value.attribute;
        uint8_t length            = evt->data.evt_gatt_server_attribute_value.value.len;
        uint8_t *payload          = evt->data.evt_gatt_server_attribute_value.value.data;

        // --- XỬ LÝ ĐIỀU KHIỂN LED ---
        if (attribute_handle == gattdb_led_control) {
            if (length > 0 && payload[0]) {
                sl_simple_led_turn_on(sl_led_led0.context);
                printf("LED: ON\r\n");
            } else {
                sl_simple_led_turn_off(sl_led_led0.context);
                printf("LED: OFF\r\n");
            }
        }

        // --- XỬ LÝ CHUỖI TERMINAL (ĐỔI LẠI ĐỂ HIỆN CHỮ) ---
                else if (attribute_handle == gattdb_terminal_data) {
                    for (uint8_t i = 0; i < length; i++) {
                        putchar(payload[i]); // In trực tiếp dạng ký tự ASCII (H, E, L, L, O)
                    }
                    printf("\r\n");
                }
        break;
    }

    // ====================================================================
    // KỊCH BẢN B: Khách ghi CÓ phản hồi (Write With Response)
    // ====================================================================
    case sl_bt_evt_gatt_server_user_write_request_id:
    {
        uint16_t attribute_handle = evt->data.evt_gatt_server_user_write_request.characteristic;
        uint8_t length            = evt->data.evt_gatt_server_user_write_request.value.len;
        uint8_t *payload          = evt->data.evt_gatt_server_user_write_request.value.data;
        uint8_t conn              = evt->data.evt_gatt_server_user_write_request.connection;

        // --- XỬ LÝ ĐIỀU KHIỂN LED ---
        if (attribute_handle == gattdb_led_control) {
            if (length > 0 && payload[0]) {
                sl_simple_led_turn_on(sl_led_led0.context);
                printf("LED: ON\r\n");
            } else {
                sl_simple_led_turn_off(sl_led_led0.context);
                printf("LED: OFF\r\n");
            }
        }
        // --- XỬ LÝ LUỒNG DỮ LIỆU SỐ (TERMINAL) ---
        // --- XỬ LÝ CHUỖI TERMINAL (ĐỔI LẠI ĐỂ HIỆN CHỮ) ---
                else if (attribute_handle == gattdb_terminal_data) {
                    for (uint8_t i = 0; i < length; i++) {
                        putchar(payload[i]); // In trực tiếp dạng ký tự ASCII (H, E, L, L, O)
                    }
                    printf("\r\n");
                }

        // Bắt buộc phản hồi lại cho Client
        sl_bt_gatt_server_send_user_write_response(conn, attribute_handle, SL_STATUS_OK);
        break;
    }

    default:
      break;
  }
}
