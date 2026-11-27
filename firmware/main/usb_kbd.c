/*
 * USB 쪽: 키보드와 마우스를 호스트로서 읽는다.
 * ESP-IDF 예제 examples/peripherals/usb/host/hid 의 흐름을 따른다.
 */
#include "usb_kbd.h"

#include <stdatomic.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "usb/usb_host.h"
#include "usb/hid_host.h"
#include "usb/hid_usage_keyboard.h"

/* 동시에 열어 둘 수 있는 HID 인터페이스 수 (키보드와 마우스를 합쳐서) */
#define MAX_OPEN_IFACES 4

/* 한 번에 모아서 처리하는 새 인터페이스 수와, 더 오는지 기다리는 시간 */
#define MAX_PENDING_IFACES 8
#define IFACE_BATCH_WAIT_MS 300

/* 해석할 리포트 디스크립터의 최대 길이. 더 길면 앞부분만 본다. */
#define MAX_REPORT_DESC_LEN 512

static const char *TAG = "usb_kbd";

typedef struct {
    bool leds_changed; /* true면 표시등 상태를 키보드에 다시 보내라는 요청이다. 나머지 필드는 쓰지 않는다. */
    hid_host_device_handle_t handle;
    hid_host_driver_event_t event;
} device_event_t;

/* 새로 나타났지만 아직 처리하지 않은 인터페이스 */
typedef struct {
    hid_host_device_handle_t handle;
    hid_host_dev_params_t params;
} pending_iface_t;

/* 열어 둔 인터페이스 하나 */
typedef struct {
    volatile bool used;
    hid_host_device_handle_t handle;
    uint8_t addr; /* USB 장치 주소. 같은 장치의 인터페이스끼리는 같다 */
    bool is_mouse;
    hid_mouse_layout_t layout; /* is_mouse일 때 리포트 형식 */
} open_iface_t;

static usb_kbd_report_cb_t s_report_cb;
static usb_mouse_event_cb_t s_mouse_cb;
/* 키보드에 켜 둘 표시등. 블루투스 태스크가 쓰고 장치 이벤트 태스크가 읽는다. */
static volatile uint8_t s_leds;
/* 표시등 요청이 큐에 들어 있는지. 요청이 쌓여 장치 연결 이벤트를 밀어내지 않게 한다. */
static atomic_bool s_leds_pending;
/* 키보드를 연 뒤 표시등을 늦게 보내기 위한 타이머 */
static esp_timer_handle_t s_leds_timer;
#define LEDS_AFTER_OPEN_DELAY_US (1500 * 1000)
/* 키보드로 넘기는 표시등: Caps Lock(0x02), Scroll Lock(0x04) */
#define LEDS_FORWARDED 0x06
/* 폴링을 멈춘 뒤 제어 전송을 보내기 전에 기다리는 시간 */
#define LEDS_POLL_SETTLE_MS 4
static QueueHandle_t s_event_queue;
static open_iface_t s_ifaces[MAX_OPEN_IFACES];

static open_iface_t *alloc_iface(void)
{
    for (int i = 0; i < MAX_OPEN_IFACES; i++) {
        if (!s_ifaces[i].used) {
            return &s_ifaces[i];
        }
    }
    return NULL;
}

/*
 * 키가 눌린 채로 분리되어도 상대 기기에 눌린 상태가 남지 않게 "모두 뗌"을 보낸다.
 * 실제로 쓰던 인터페이스일 때만 보낸다. 확인만 하고 닫는 인터페이스에서 보내면
 * 다른 마우스나 키보드가 누르고 있던 버튼까지 떼어 버린다.
 */
static void send_released(const open_iface_t *iface)
{
    if (!iface->used) {
        return;
    }
    if (iface->is_mouse) {
        const hid_mouse_event_t released = {0};
        if (s_mouse_cb) {
            s_mouse_cb(&released);
        }
    } else {
        const uint8_t released[USB_KBD_REPORT_LEN] = {0};
        if (s_report_cb) {
            s_report_cb(released);
        }
    }
}

/* 열린 인터페이스에서 오는 이벤트 (입력 리포트, 분리 등). arg는 open_iface_t */
static void interface_callback(hid_host_device_handle_t handle,
                               const hid_host_interface_event_t event,
                               void *arg)
{
    open_iface_t *iface = (open_iface_t *)arg;
    uint8_t data[64] = {0};
    size_t length = 0;

    switch (event) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT:
        if (hid_host_device_get_raw_input_report_data(handle, data, sizeof(data), &length) != ESP_OK) {
            return;
        }
        if (iface->is_mouse) {
            hid_mouse_event_t mouse_event;
            /* 같은 인터페이스로 오는 다른 리포트(미디어 키 등)는 decode가 걸러낸다 */
            if (s_mouse_cb && hid_mouse_decode(&iface->layout, data, length, &mouse_event)) {
                s_mouse_cb(&mouse_event);
            }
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
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        /* 확인만 하고 닫는 인터페이스(used가 아님)에서도 이 이벤트가 온다 */
        if (iface->used) {
            ESP_LOGI(TAG, "%s 분리됨", iface->is_mouse ? "마우스" : "키보드");
        }
        send_released(iface);
        hid_host_device_close(handle);
        iface->used = false;
        break;
    case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
        ESP_LOGW(TAG, "전송 오류");
        break;
    default:
        break;
    }
}

static bool device_has_open_mouse(uint8_t addr)
{
    for (int i = 0; i < MAX_OPEN_IFACES; i++) {
        if (s_ifaces[i].used && s_ifaces[i].is_mouse && s_ifaces[i].addr == addr) {
            return true;
        }
    }
    return false;
}

/*
 * 키보드 하나에 표시등 상태를 보낸다 (부트 키보드의 출력 리포트 1바이트).
 *
 * 보내는 동안 키보드의 입력 폴링을 잠깐 멈춘다. ESP32-S3의 USB 컨트롤러는 허브 뒤의 저속 장치로 가는
 * 전송(프리앰블이 붙는 전송)을 한 프레임(1ms)에 두 번 처리하지 못한다 (ESP-IDF hcd_dwc.c의
 * "The HW can't handle two transactions with preamble in one frame", IDF-12986).
 * 키 입력 폴링과 이 제어 전송이 같은 프레임에 겹치면 컨트롤러가 포트 오류를 내고 루트 포트를 꺼서,
 * 허브와 그 뒤의 장치가 모두 끊겼다 다시 붙는다. 폴링을 멈추면 겹칠 전송이 없다.
 * 멈춘 사이의 키 입력은 키보드가 들고 있다가 폴링이 다시 시작되면 보낸다.
 */
static void send_leds(hid_host_device_handle_t handle, uint8_t leds)
{
    esp_err_t err = hid_host_device_stop(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "표시등 설정 전 폴링 정지 실패: %s", esp_err_to_name(err));
        return;
    }
    /* 이미 나가고 있던 폴링 전송이 끝나기를 기다린다 */
    vTaskDelay(pdMS_TO_TICKS(LEDS_POLL_SETTLE_MS));

    err = hid_class_request_set_report(handle, HID_REPORT_TYPE_OUTPUT, 0, &leds, sizeof(leds));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "표시등 설정 실패: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "표시등 설정됨: 0x%02x", leds);
    }

    err = hid_host_device_start(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "표시등 설정 후 폴링 재개 실패: %s", esp_err_to_name(err));
    }
}

/* 열려 있는 모든 키보드에 지금의 표시등 상태를 보낸다. 장치 이벤트 태스크에서 부른다. */
static void apply_leds(void)
{
    /* 읽기 전에 내린다. 그 뒤에 값이 또 바뀌면 새 요청이 들어온다. */
    atomic_store(&s_leds_pending, false);
    const uint8_t leds = s_leds;
    for (int i = 0; i < MAX_OPEN_IFACES; i++) {
        if (s_ifaces[i].used && !s_ifaces[i].is_mouse) {
            send_leds(s_ifaces[i].handle, leds);
        }
    }
}

/* 표시등을 다시 보내라는 요청을 큐에 넣는다. 이미 하나가 기다리고 있으면 넣지 않는다. */
static void request_leds_update(void)
{
    if (s_event_queue == NULL || atomic_exchange(&s_leds_pending, true)) {
        return;
    }
    const device_event_t evt = {.leds_changed = true};
    if (xQueueSend(s_event_queue, &evt, 0) != pdTRUE) {
        atomic_store(&s_leds_pending, false);
        ESP_LOGW(TAG, "이벤트 큐가 가득 차 표시등 요청을 버림");
    }
}

static void on_leds_timer(void *arg)
{
    request_leds_update();
}

void usb_kbd_set_leds(uint8_t leds)
{
    /*
     * 표시등 명령은 꼭 필요할 때만 보낸다. 허브 뒤의 저속 키보드에 이 명령(데이터가 붙은 제어 전송)을
     * 보내면 가끔 USB 전체가 끊겼다 다시 붙는다 (시험에서 약 30번에 1번, 1.5초쯤 입력이 멈춘다).
     * 그래서 Caps Lock과 Scroll Lock만 넘기고, 값이 그대로면 보내지 않는다. 윈도우는 연결할 때
     * Num Lock 켜짐(0x01)을 알려 주는데, 이를 거르지 않으면 시작할 때마다 명령이 한 번 나간다.
     */
    leds &= LEDS_FORWARDED;
    if (leds == s_leds) {
        return;
    }
    s_leds = leds;
    request_leds_update();
}

static void open_keyboard(hid_host_device_handle_t handle, uint8_t addr)
{
    open_iface_t *iface = alloc_iface();
    if (!iface) {
        ESP_LOGW(TAG, "열 수 있는 인터페이스 수를 넘어 키보드를 건너뜀");
        return;
    }
    iface->handle = handle;
    iface->addr = addr;
    iface->is_mouse = false;

    const hid_host_device_config_t config = {
        .callback = interface_callback,
        .callback_arg = iface,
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

    iface->used = true;
    err = hid_host_device_start(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "키보드 시작 실패: %s", esp_err_to_name(err));
        iface->used = false;
        hid_host_device_close(handle);
        return;
    }
    ESP_LOGI(TAG, "키보드 연결됨");
    /*
     * 이미 켜져 있어야 하는 표시등이 있으면 새로 꽂은 키보드에도 켠다. 바로 보내지 않고 조금 뒤에 보낸다.
     * 키보드를 연 직후, 허브의 다른 장치가 인식되는 중에 제어 전송을 하나 더 보내면 전송이 깨져
     * USB 스택이 assert로 멈춘 적이 있다.
     */
    if (s_leds != 0 && s_leds_timer != NULL) {
        esp_timer_stop(s_leds_timer); /* 돌고 있지 않으면 오류를 돌려주지만 상관없다 */
        esp_timer_start_once(s_leds_timer, LEDS_AFTER_OPEN_DELAY_US);
    }
}

/*
 * 마우스라고 알려 온 인터페이스를 열어 본다. 실제 마우스여서 열어 두었으면 true.
 * 인터페이스의 종류 표시는 믿을 수 없다 (FC750R은 미디어 키용 인터페이스를 마우스로 표시한다).
 * 그래서 리포트 디스크립터에 실제로 마우스(X, Y 값)가 있을 때만 마우스로 쓴다.
 */
static bool try_open_mouse(hid_host_device_handle_t handle, uint8_t addr)
{
    open_iface_t *iface = alloc_iface();
    if (!iface) {
        ESP_LOGW(TAG, "열 수 있는 인터페이스 수를 넘어 마우스를 건너뜀");
        return false;
    }
    iface->handle = handle;
    iface->addr = addr;
    iface->is_mouse = true;

    const hid_host_device_config_t config = {
        .callback = interface_callback,
        .callback_arg = iface,
    };
    esp_err_t err = hid_host_device_open(handle, &config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "마우스 표시 인터페이스를 열지 못함 (USB 통로 부족일 수 있음): %s", esp_err_to_name(err));
        return false;
    }

    /*
     * 디스크립터는 HID 드라이버가 가진 메모리다. 해석하는 사이 장치가 뽑히면 해제되므로
     * 먼저 우리 버퍼로 복사한다. 이 함수는 한 태스크에서만 불리므로 static 버퍼를 쓴다.
     */
    static uint8_t desc_copy[MAX_REPORT_DESC_LEN];
    size_t desc_len = 0;
    const uint8_t *desc = hid_host_get_report_descriptor(handle, &desc_len);
    if (desc) {
        desc_len = desc_len < sizeof(desc_copy) ? desc_len : sizeof(desc_copy);
        memcpy(desc_copy, desc, desc_len);
    }
    if (!desc || !hid_mouse_parse_descriptor(desc_copy, desc_len, &iface->layout)) {
        ESP_LOGI(TAG, "마우스로 표시됐지만 마우스가 아닌 인터페이스는 건너뜀");
        hid_host_device_close(handle);
        return false;
    }
    ESP_LOGI(TAG, "마우스 형식: 버튼 %d개, X %d비트, Y %d비트, 휠 %d비트, 가로 스크롤 %d비트, 리포트 ID %s",
             iface->layout.buttons.bits, iface->layout.x.bits, iface->layout.y.bits,
             iface->layout.wheel.bits, iface->layout.pan.bits, iface->layout.has_report_id ? "있음" : "없음");

    /* 디스크립터에 적힌 형식(리포트 프로토콜)으로 받는다. 대부분 기본값이라 실패해도 계속한다. */
    err = hid_class_request_set_protocol(handle, HID_REPORT_PROTOCOL_REPORT);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "마우스 프로토콜 설정 실패: %s", esp_err_to_name(err));
    }

    iface->used = true;
    err = hid_host_device_start(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "마우스 시작 실패: %s", esp_err_to_name(err));
        iface->used = false;
        hid_host_device_close(handle);
        return false;
    }
    ESP_LOGI(TAG, "마우스 연결됨");
    return true;
}

/*
 * 새로 나타난 HID 인터페이스 묶음을 처리한다.
 *
 * 한 장치의 인터페이스들은 거의 동시에 나타난다. 마우스 후보를 먼저 열어 보고,
 * 그 장치에 실제 마우스가 있으면 같은 장치의 키보드 인터페이스는 열지 않는다
 * (무선 수신기처럼 둘 다 가진 장치는 마우스만 쓴다. USB 통로가 8개뿐이라
 * 둘 다 열면 다른 키보드가 들어올 자리가 없어진다).
 * 마우스 후보를 먼저 보는 이유: 키보드를 먼저 열면 통로가 차서 마우스를 확인조차 못 한다.
 */
static void process_new_interfaces(const pending_iface_t *pending, int count)
{
    for (int i = 0; i < count; i++) {
        if (pending[i].params.proto == HID_PROTOCOL_MOUSE) {
            try_open_mouse(pending[i].handle, pending[i].params.addr);
        }
    }
    for (int i = 0; i < count; i++) {
        const hid_host_dev_params_t *params = &pending[i].params;
        if (params->proto == HID_PROTOCOL_MOUSE) {
            continue;
        }
        if (params->sub_class != HID_SUBCLASS_BOOT_INTERFACE || params->proto != HID_PROTOCOL_KEYBOARD) {
            ESP_LOGI(TAG, "쓰지 않는 HID 인터페이스는 건너뜀 (proto=%d)", params->proto);
            continue;
        }
        if (device_has_open_mouse(params->addr)) {
            ESP_LOGI(TAG, "마우스가 있는 장치의 키보드 통로는 건너뜀");
            continue;
        }
        open_keyboard(pending[i].handle, params->addr);
    }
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
    pending_iface_t pending[MAX_PENDING_IFACES];
    int count = 0;
    device_event_t evt;

    while (true) {
        /* 모아 둔 것이 있으면 잠깐만 기다리고, 더 오지 않으면 한꺼번에 처리한다 */
        const TickType_t wait = count > 0 ? pdMS_TO_TICKS(IFACE_BATCH_WAIT_MS) : portMAX_DELAY;
        if (xQueueReceive(s_event_queue, &evt, wait) == pdTRUE) {
            if (evt.leds_changed) {
                apply_leds();
                continue;
            }
            if (evt.event != HID_HOST_DRIVER_EVENT_CONNECTED) {
                continue;
            }
            if (hid_host_device_get_params(evt.handle, &pending[count].params) != ESP_OK) {
                continue;
            }
            pending[count].handle = evt.handle;
            count++;
            if (count < MAX_PENDING_IFACES) {
                continue;
            }
        }
        process_new_interfaces(pending, count);
        count = 0;
    }
}

esp_err_t usb_kbd_start(usb_kbd_report_cb_t keyboard_cb, usb_mouse_event_cb_t mouse_cb)
{
    s_report_cb = keyboard_cb;
    s_mouse_cb = mouse_cb;
    s_event_queue = xQueueCreate(10, sizeof(device_event_t));
    if (!s_event_queue) {
        return ESP_ERR_NO_MEM;
    }
    /* 표시등 타이머는 없어도 키보드 전달에는 지장이 없다. 실패하면 늦게 꽂은 키보드의 표시등만 안 켜진다. */
    const esp_timer_create_args_t leds_timer_args = {
        .callback = on_leds_timer,
        .name = "kbd_leds",
    };
    if (esp_timer_create(&leds_timer_args, &s_leds_timer) != ESP_OK) {
        s_leds_timer = NULL;
        ESP_LOGW(TAG, "표시등 타이머 생성 실패");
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
    ESP_LOGI(TAG, "USB 키보드와 마우스를 기다리는 중");
    return ESP_OK;
}
