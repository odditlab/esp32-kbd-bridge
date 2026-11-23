/*
 * USB 쪽: 키보드를 호스트로서 읽는다.
 * ESP-IDF 예제 examples/peripherals/usb/host/hid 의 흐름을 따른다.
 */
#include "usb_kbd.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "usb/usb_host.h"
#include "usb/hid_host.h"
#include "usb/hid_usage_keyboard.h"

static const char *TAG = "usb_kbd";

typedef struct {
    hid_host_device_handle_t handle;
    hid_host_driver_event_t event;
} device_event_t;

static usb_kbd_report_cb_t s_report_cb;
static QueueHandle_t s_event_queue;

/* 열린 인터페이스에서 오는 이벤트 (입력 리포트, 분리 등) */
static void interface_callback(hid_host_device_handle_t handle,
                               const hid_host_interface_event_t event,
                               void *arg)
{
    uint8_t data[64] = {0};
    size_t length = 0;

    switch (event) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT:
        if (hid_host_device_get_raw_input_report_data(handle, data, sizeof(data), &length) != ESP_OK) {
            return;
        }
        /* 부트 프로토콜 리포트는 정확히 8바이트다. 다른 형식은 잘못 해석될 수 있어 버린다. */
        if (length != USB_KBD_REPORT_LEN) {
            ESP_LOGD(TAG, "길이가 다른 리포트 버림: %d", (int)length);
            return;
        }
        if (s_report_cb) {
            s_report_cb(data);
        }
        break;
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED: {
        ESP_LOGI(TAG, "키보드 분리됨");
        /* 눌린 채로 뽑혀도 키가 계속 눌린 상태로 남지 않게 빈 리포트를 보낸다 */
        const uint8_t released[USB_KBD_REPORT_LEN] = {0};
        if (s_report_cb) {
            s_report_cb(released);
        }
        hid_host_device_close(handle);
        break;
    }
    case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
        ESP_LOGW(TAG, "전송 오류");
        break;
    default:
        break;
    }
}

/* 새 HID 인터페이스가 나타났을 때: 부트 키보드만 연다 */
static void handle_device_event(hid_host_device_handle_t handle, hid_host_driver_event_t event)
{
    if (event != HID_HOST_DRIVER_EVENT_CONNECTED) {
        return;
    }

    hid_host_dev_params_t params;
    if (hid_host_device_get_params(handle, &params) != ESP_OK) {
        return;
    }
    if (params.sub_class != HID_SUBCLASS_BOOT_INTERFACE || params.proto != HID_PROTOCOL_KEYBOARD) {
        ESP_LOGI(TAG, "키보드가 아닌 HID 인터페이스는 건너뜀 (proto=%d)", params.proto);
        return;
    }

    const hid_host_device_config_t config = {
        .callback = interface_callback,
        .callback_arg = NULL,
    };
    esp_err_t err = hid_host_device_open(handle, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "키보드 열기 실패: %s", esp_err_to_name(err));
        return;
    }

    /* 부트 프로토콜(6키)로 고정한다. 일부 키보드는 이 요청을 거절하지만 치명적이지 않다. */
    err = hid_class_request_set_protocol(handle, HID_REPORT_PROTOCOL_BOOT);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "부트 프로토콜 설정 실패: %s", esp_err_to_name(err));
    }
    err = hid_class_request_set_idle(handle, 0, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "idle 설정 실패: %s", esp_err_to_name(err));
    }

    err = hid_host_device_start(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "키보드 시작 실패: %s", esp_err_to_name(err));
        hid_host_device_close(handle);
        return;
    }
    ESP_LOGI(TAG, "키보드 연결됨");
}

/* HID 드라이버 태스크에서 불린다. 처리는 우리 태스크로 넘긴다. */
static void device_callback(hid_host_device_handle_t handle,
                            const hid_host_driver_event_t event,
                            void *arg)
{
    const device_event_t evt = {.handle = handle, .event = event};
    if (xQueueSend(s_event_queue, &evt, 0) != pdTRUE) {
        ESP_LOGW(TAG, "이벤트 큐가 가득 참");
    }
}

/*
 * 받지 않을 USB 장치 목록 (제조사 ID, 제품 ID).
 *
 * ESP32-S3는 USB 통로(호스트 채널)가 8개뿐이고, 붙은 장치마다 최소 1개를 계속 차지한다.
 * 6-in-1 멀티허브는 허브 칩 2개(통로 4개)에 내장 장치 2개(통로 2개)가 더 있어서,
 * 내장 장치를 받으면 키보드와 마우스가 함께 들어올 자리가 없다.
 */
typedef struct {
    uint16_t vid;
    uint16_t pid;
} usb_id_t;

static const usb_id_t REJECTED_DEVICES[] = {
    {0x0bda, 0x8153}, /* Realtek 랜 어댑터 (멀티허브 내장) */
    {0x0bda, 0x8151}, /* 같은 랜 어댑터가 다른 모드로 붙을 때의 ID */
    {0x25a4, 0x9311}, /* 멀티허브 내장 장치, 종류 미확인 (HID 아님) */
};

/* 새 USB 장치가 붙을 때마다 불린다. false를 돌려주면 그 장치는 쓰지 않고 통로도 차지하지 않는다. */
static bool enum_filter(const usb_device_desc_t *desc, uint8_t *config_value)
{
    bool reject = false;
    for (size_t i = 0; i < sizeof(REJECTED_DEVICES) / sizeof(REJECTED_DEVICES[0]); i++) {
        if (desc->idVendor == REJECTED_DEVICES[i].vid && desc->idProduct == REJECTED_DEVICES[i].pid) {
            reject = true;
            break;
        }
    }
    ESP_LOGI(TAG, "USB 장치 %04x:%04x 클래스=0x%02x -> %s",
             desc->idVendor, desc->idProduct, desc->bDeviceClass, reject ? "무시" : "사용");
    *config_value = 1;
    return !reject;
}

static void usb_lib_task(void *arg)
{
    const usb_host_config_t host_config = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
        .enum_filter_cb = enum_filter,
    };
    ESP_ERROR_CHECK(usb_host_install(&host_config));
    xTaskNotifyGive((TaskHandle_t)arg);

    while (true) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
    }
}

static void device_event_task(void *arg)
{
    device_event_t evt;
    while (true) {
        if (xQueueReceive(s_event_queue, &evt, portMAX_DELAY)) {
            handle_device_event(evt.handle, evt.event);
        }
    }
}

esp_err_t usb_kbd_start(usb_kbd_report_cb_t cb)
{
    s_report_cb = cb;
    s_event_queue = xQueueCreate(10, sizeof(device_event_t));
    if (!s_event_queue) {
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreatePinnedToCore(usb_lib_task, "usb_lib", 4096,
                                xTaskGetCurrentTaskHandle(), 2, NULL, 0) != pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    /* USB 호스트 라이브러리가 설치될 때까지 기다린다 */
    ulTaskNotifyTake(pdFALSE, pdMS_TO_TICKS(1000));

    const hid_host_driver_config_t driver_config = {
        .create_background_task = true,
        .task_priority = 5,
        .stack_size = 4096,
        .core_id = 0,
        .callback = device_callback,
        .callback_arg = NULL,
    };
    esp_err_t err = hid_host_install(&driver_config);
    if (err != ESP_OK) {
        return err;
    }

    if (xTaskCreate(device_event_task, "usb_kbd_evt", 4096, NULL, 4, NULL) != pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "USB 키보드를 기다리는 중");
    return ESP_OK;
}
