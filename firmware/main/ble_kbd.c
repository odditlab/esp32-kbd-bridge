/*
 * 블루투스 쪽: BLE HID 키보드로 동작한다 (NimBLE).
 * ESP-IDF 예제 examples/bluetooth/esp_hid_device 의 흐름을 따르고,
 * 광고·보안 설정은 그 예제의 esp_hid_gap.c를 그대로 쓴다.
 */
#include "ble_kbd.h"
#include "time_service.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "esp_hidd.h"
#include "esp_hid_gap.h"
#include "host/ble_att.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/util/util.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "os/os_mbuf.h"

#define REPORT_ID_KEYBOARD 1
#define REPORT_ID_MOUSE 2

/* 마우스 리포트: 버튼 1 + X 2 + Y 2 + 휠 1 바이트 */
#define MOUSE_REPORT_LEN 7
/* 리포트 맵에 선언한 버튼 5개만 보낸다 */
#define MOUSE_BUTTON_MASK 0x1F

/*
 * 마우스 리포트는 앞서 보낸 것이 거의 다 나간 뒤에만 보낸다. 전송 버퍼에 마우스 리포트가
 * MOUSE_MAX_QUEUED_REPORTS개를 넘게 줄 서지 않게 한다. 기다리는 동안의 움직임은 mouse_relay가 합쳐 둔다.
 * 여기서 세는 것은 호스트 쪽 버퍼뿐이다. 블루투스 칩 안의 버퍼로 넘어간 리포트는 세지 못한다.
 *
 * 이유 1. 상대 기기가 받는 속도에 맞춘다. 마우스는 초당 100번 보내려 하는데, 윈도우 노트북은
 * 연결 간격 15ms에 한 번에 하나씩만 가져가서 초당 약 66개만 받았다 (2026-12-04 측정). 남는 것을
 * 버퍼에 쌓으면 포인터가 그만큼 늦게 따라오고, 전달이 잠깐 멈췄다 풀릴 때 한꺼번에 나가 튄다.
 *
 * 이유 2. 키보드 몫을 남긴다. NimBLE의 버퍼는 작은 묶음(MSYS_1)과 큰 묶음(MSYS_2)으로 나뉘고,
 * 키와 마우스 리포트는 작은 묶음만 쓴다. 작은 묶음이 비어도 큰 묶음에서 빌려 오지 않는다
 * (os_mbuf.c의 _os_msys_find_pool). 리포트 하나가 2칸을 쓴다. 신호가 약해 전달이 멈추면 리포트가
 * 여기에 쌓이므로, 마우스가 다 써 버리면 키 리포트를 보낼 수 없다 (esp_hid가 "Unable to fetch
 * protocol_mode"를 찍고 실패한다). 버퍼가 바닥나면 ESP-IDF의 HID 코드가 assert로 보드를
 * 재시작시키기도 한다. 작은 묶음은 sdkconfig.defaults에서 48칸으로 늘렸고, 마우스가 쓰는
 * 몇 칸을 뺀 나머지는 키보드가 쓴다.
 *
 * 작은 묶음을 키 리포트나 다른 통신이 쓰고 있을 때도 마우스는 쉰다. 키보드가 먼저다.
 */
#define MOUSE_MAX_QUEUED_REPORTS 2
#define MBUFS_PER_REPORT 2
#define MOUSE_MIN_FREE_SMALL_MBUFS \
    (CONFIG_BT_NIMBLE_MSYS_1_BLOCK_COUNT - (MOUSE_MAX_QUEUED_REPORTS - 1) * MBUFS_PER_REPORT)
_Static_assert(MOUSE_MIN_FREE_SMALL_MBUFS > 0 && MOUSE_MIN_FREE_SMALL_MBUFS <= CONFIG_BT_NIMBLE_MSYS_1_BLOCK_COUNT,
               "마우스가 보낼 수 있으려면 기준이 작은 버퍼 묶음의 크기 안에 있어야 한다");

/*
 * 작은 묶음에 남은 칸 수. os_msys_num_free()는 두 묶음을 합쳐 세므로 큰 묶음의 전체 칸 수를 뺀다.
 * 큰 묶음을 누가 쓰고 있으면 그만큼 실제보다 적게 나온다. 키보드에는 안전한 쪽이지만, 마우스는 기준이 빠듯해서
 * 큰 묶음이 3칸 이상 쓰이는 동안에는 쉰다. 큰 묶음은 240바이트가 넘는 쓰기에만 쓰여서 이 펌웨어에서는 드물다.
 */
static int free_small_mbufs(void)
{
    return os_msys_num_free() - CONFIG_BT_NIMBLE_MSYS_2_BLOCK_COUNT;
}

/*
 * 블루투스 HID 기기는 배터리 잔량을 알려 주는데 기본값이 0%라 윈도우가 경고를 띄운다.
 * 이 보드는 USB 전원으로 동작하므로 항상 100%로 알린다.
 */
#define REPORTED_BATTERY_PERCENT 100

/* 예제의 광고는 180초 뒤 스스로 멈춘다. 이 주기로 확인해 다시 켠다. */
#define ADV_CHECK_PERIOD_US (20 * 1000 * 1000)

/* 슬롯 전환 때 기존 연결이 끊기기를 기다리는 최대 시간 */
#define DISCONNECT_WAIT_MS 2000

static const char *TAG = "ble_kbd";

static esp_hidd_dev_t *s_hid_dev;
static volatile bool s_connected;

/* 슬롯 전환 중에는 자동 광고 재시작을 막는다 */
static volatile bool s_switching;
static volatile int s_slot;
static volatile uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
/* 현재 슬롯의 주소가 컨트롤러에 적용되었는지. 적용되지 않았으면 광고하지 않는다. */
static volatile bool s_addr_ready;
static SemaphoreHandle_t s_disconnect_sem;
/* 광고 시작과 슬롯 전환은 여러 태스크(이벤트, 타이머, 버튼)에서 부르므로 한 번에 하나만 들어오게 한다 */
static SemaphoreHandle_t s_adv_mutex;

/*
 * 슬롯마다 등록된 상대 기기의 주소 (종류 1바이트 + 주소 6바이트). 슬롯 하나만 지울 때 쓴다.
 * 블루투스 스택은 등록 정보를 상대 주소로만 찾을 수 있고, 어느 슬롯에서 등록했는지는 알려 주지 않는다.
 * 암호화 연결이 맺어질 때마다 적어 둔다. 블루투스 태스크가 쓰고 버튼 태스크가 읽고 지운다.
 */
#define PEER_RECORD_LEN 7
#define PEER_TYPE_NONE 0xff
#define PEERS_NVS_NAMESPACE "ble_kbd"
#define PEERS_NVS_KEY "peers"
static uint8_t s_peers[BLE_KBD_SLOT_COUNT][PEER_RECORD_LEN];
static portMUX_TYPE s_peers_lock = portMUX_INITIALIZER_UNLOCKED;
/* 저장을 한 번에 하나씩 한다. 두 태스크의 저장이 엇갈려 예전 내용이 나중에 쓰이지 않게 한다. */
static SemaphoreHandle_t s_peers_save_mutex;

static void save_peers(void)
{
    uint8_t stored[sizeof(s_peers)];
    if (s_peers_save_mutex != NULL) {
        xSemaphoreTake(s_peers_save_mutex, portMAX_DELAY);
    }
    portENTER_CRITICAL(&s_peers_lock);
    memcpy(stored, s_peers, sizeof(stored));
    portEXIT_CRITICAL(&s_peers_lock);

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(PEERS_NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, PEERS_NVS_KEY, stored, sizeof(stored));
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (s_peers_save_mutex != NULL) {
        xSemaphoreGive(s_peers_save_mutex);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "상대 기기 주소 저장 실패: %s", esp_err_to_name(err));
    }
}

static void load_peers(void)
{
    memset(s_peers, PEER_TYPE_NONE, sizeof(s_peers));
    if (s_peers_save_mutex == NULL) {
        s_peers_save_mutex = xSemaphoreCreateMutex();
    }
    nvs_handle_t nvs;
    if (nvs_open(PEERS_NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    uint8_t stored[sizeof(s_peers)];
    size_t length = sizeof(stored);
    if (nvs_get_blob(nvs, PEERS_NVS_KEY, stored, &length) == ESP_OK && length == sizeof(stored)) {
        memcpy(s_peers, stored, sizeof(stored));
    }
    nvs_close(nvs);
}

/* 연결할 때마다 바뀌는 임시 주소(resolvable private address)인지 */
static bool is_temporary_address(const ble_addr_t *addr)
{
    return addr->type == BLE_ADDR_RANDOM && (addr->val[5] & 0xc0) == 0x40;
}

/* 그 주소의 등록 정보가 블루투스 스택에 있는지 */
static bool has_bond(const ble_addr_t *addr)
{
    struct ble_store_key_sec key = {0};
    struct ble_store_value_sec value;
    key.peer_addr = *addr;
    return ble_store_read_peer_sec(&key, &value) == 0;
}

/*
 * 슬롯에 등록된 상대 기기의 주소를 적어 둔다. 바뀌었을 때만 저장한다.
 * 처음 페어링할 때는 암호화가 먼저 끝나고 상대의 고정 주소는 그 뒤에 온다. 그 사이의 임시 주소는 적지 않는다
 * (등록 정보는 고정 주소로 저장되므로 임시 주소로는 찾을 수 없다). 고정 주소를 받으면 다시 불린다.
 */
static void remember_peer(int slot, const ble_addr_t *addr)
{
    if (is_temporary_address(addr)) {
        return;
    }
    uint8_t record[PEER_RECORD_LEN];
    record[0] = addr->type;
    memcpy(&record[1], addr->val, 6);

    bool changed = false;
    portENTER_CRITICAL(&s_peers_lock);
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        const bool same = memcmp(s_peers[i], record, PEER_RECORD_LEN) == 0;
        if (i == slot && !same) {
            memcpy(s_peers[i], record, PEER_RECORD_LEN);
            changed = true;
        } else if (i != slot && same) {
            /*
             * 같은 기기를 다른 슬롯에 다시 등록했다. 블루투스 스택은 한 기기의 등록 정보를 하나만 두므로
             * 예전 슬롯의 등록은 이미 무효다. 예전 슬롯을 지울 때 지금 슬롯의 등록이 지워지지 않게 기록을 뺀다.
             */
            memset(s_peers[i], PEER_TYPE_NONE, PEER_RECORD_LEN);
            changed = true;
        }
    }
    portEXIT_CRITICAL(&s_peers_lock);
    if (changed) {
        ESP_LOGI(TAG, "슬롯 %d에 등록된 기기의 주소를 기록함", slot + 1);
        save_peers();
    }
}
static struct ble_gap_event_listener s_gap_listener;

/* esp_hid_gap.c에 추가한 변수: 광고와 연결에 쓰는 우리 쪽 주소 종류 */
extern uint8_t esp_hid_gap_own_addr_type;

/* 표준 6키 키보드 리포트: 조합키 8비트, 예약 1바이트, LED 출력 5비트, 키 6개 */
static const uint8_t s_report_map[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x85, REPORT_ID_KEYBOARD, //   Report ID
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0xE0,        //   Usage Minimum (Left Control)
    0x29, 0xE7,        //   Usage Maximum (Right GUI)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x08,        //   Report Count (8)
    0x81, 0x02,        //   Input (Data,Var,Abs)   조합키
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x81, 0x03,        //   Input (Const)          예약
    0x95, 0x05,        //   Report Count (5)
    0x75, 0x01,        //   Report Size (1)
    0x05, 0x08,        //   Usage Page (LEDs)
    0x19, 0x01,        //   Usage Minimum (Num Lock)
    0x29, 0x05,        //   Usage Maximum (Kana)
    0x91, 0x02,        //   Output (Data,Var,Abs)  LED
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x03,        //   Report Size (3)
    0x91, 0x03,        //   Output (Const)         LED 채움
    0x95, 0x06,        //   Report Count (6)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)  한/영, 한자 등 0x65 이후 키 포함
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0x00,        //   Usage Minimum (0)
    0x29, 0xFF,        //   Usage Maximum (255)
    0x81, 0x00,        //   Input (Data,Array)     키 6개
    0xC0,              // End Collection

    /* 마우스: 버튼 5개, X/Y 16비트 상대값, 휠 8비트, 가로 스크롤 8비트 */
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x85, REPORT_ID_MOUSE, //   Report ID
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (1)
    0x29, 0x05,        //     Usage Maximum (5)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x05,        //     Report Count (5)
    0x75, 0x01,        //     Report Size (1)
    0x81, 0x02,        //     Input (Data,Var,Abs)  버튼
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x03,        //     Report Size (3)
    0x81, 0x03,        //     Input (Const)         채움
    0x05, 0x01,        //     Usage Page (Generic Desktop)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x16, 0x01, 0x80,  //     Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,  //     Logical Maximum (32767)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x06,        //     Input (Data,Var,Rel)  X, Y
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x06,        //     Input (Data,Var,Rel)  휠
    0x05, 0x0C,        //     Usage Page (Consumer)
    0x0A, 0x38, 0x02,  //     Usage (AC Pan)
    0x81, 0x06,        //     Input (Data,Var,Rel)  가로 스크롤 (크기와 범위는 휠과 같다)
    0xC0,              //   End Collection
    0xC0,              // End Collection
};

static esp_hid_raw_report_map_t s_report_maps[] = {
    {.data = s_report_map, .len = sizeof(s_report_map)},
};

/*
 * 슬롯에 맞는 블루투스 주소를 고른다.
 * 슬롯 0은 보드의 원래(공개) 주소를 쓰고, 나머지는 거기서 만든 고정 임의 주소를 쓴다.
 * 주소가 다르면 상대 기기는 서로 다른 키보드로 인식하므로, 슬롯마다 다른 기기를 페어링할 수 있다.
 * 광고 중이거나 연결된 상태에서는 부르면 안 된다.
 */
static esp_err_t apply_slot_address(int slot)
{
    if (slot == 0) {
        esp_hid_gap_own_addr_type = BLE_OWN_ADDR_PUBLIC;
        return ESP_OK;
    }

    uint8_t addr[6];
    int rc = ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, addr, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "공개 주소 읽기 실패: %d", rc);
        return ESP_FAIL;
    }
    addr[0] += (uint8_t)slot;
    addr[5] |= 0xC0; /* 최상위 두 비트가 11이면 고정 임의 주소 */

    rc = ble_hs_id_set_rnd(addr);
    if (rc != 0) {
        ESP_LOGE(TAG, "슬롯 주소 설정 실패: %d", rc);
        return ESP_FAIL;
    }
    esp_hid_gap_own_addr_type = BLE_OWN_ADDR_RANDOM;
    return ESP_OK;
}

/* s_adv_mutex를 잡은 상태에서 부른다. 조건이 맞으면 현재 슬롯의 주소로 광고를 시작한다. */
static void start_advertising_locked(void)
{
    if (s_switching || s_conn_handle != BLE_HS_CONN_HANDLE_NONE || ble_gap_adv_active()) {
        return;
    }
    /* 주소 적용이 실패한 적이 있으면 다시 시도한다. 엉뚱한 슬롯의 주소로는 광고하지 않는다. */
    if (!s_addr_ready) {
        s_addr_ready = apply_slot_address(s_slot) == ESP_OK;
        if (!s_addr_ready) {
            return;
        }
    }
    esp_err_t err = esp_hid_ble_gap_adv_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "광고 시작 실패: %d", err);
        return;
    }
    /* 광고를 켜는 사이에 연결 이벤트가 처리됐으면 도로 끈다 */
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_adv_stop();
        return;
    }
    /* 어느 주소로 광고하는지 남긴다. 상대 기기가 연결하지 못할 때 주소부터 확인할 수 있다. */
    uint8_t addr[6] = {0};
    const bool is_random = esp_hid_gap_own_addr_type == BLE_OWN_ADDR_RANDOM;
    ble_hs_id_copy_addr(is_random ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC, addr, NULL);
    ESP_LOGI(TAG, "광고 시작: 슬롯 %d, 주소 %02X:%02X:%02X:%02X:%02X:%02X (%s)", s_slot + 1, addr[5], addr[4], addr[3],
             addr[2], addr[1], addr[0], is_random ? "고정 임의" : "공개");
}

/* 연결되어 있지 않고 광고도 꺼져 있으면 다시 광고를 시작한다 */
static void ensure_advertising(void)
{
    if (s_hid_dev == NULL) {
        return;
    }
    xSemaphoreTake(s_adv_mutex, portMAX_DELAY);
    start_advertising_locked();
    xSemaphoreGive(s_adv_mutex);
}

static void adv_check_timer_cb(void *arg)
{
    ensure_advertising();
}

void ble_hid_task_start_up(void);

/* 연결 핸들을 추적한다. 슬롯 전환 때 현재 연결을 끊는 데 필요하다. */
static int gap_listener_cb(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            /*
             * 연결된 동안에는 광고하지 않는다. 상대 기기가 광고 직후 바로 연결하면, 이 이벤트가
             * 오기 전의 틈에 start_advertising_locked()가 광고를 한 번 더 켤 수 있다.
             */
            if (ble_gap_adv_active()) {
                ble_gap_adv_stop();
            }
            /*
             * 상대 기기에 암호화(페어링)를 요청한다. 윈도우와 안드로이드는 HID 장치에 연결하면
             * 스스로 페어링을 시작하지만, 맥은 그러지 않는다. 연결하고 알림까지 구독한 뒤
             * 암호화 없이 그대로 머물러서, 입력을 보낼 수 없는 채로 남는다 (입력은 암호화된
             * 연결에서만 보낸다). 이미 스스로 시작한 기기에서는 이 요청이 오류를 돌려주는데
             * 문제가 되지 않는다.
             *
             * 이미 암호화된 연결에는 요청하지 않는다. 등록된 맥은 다시 연결할 때 이 이벤트가
             * 오기도 전에 암호화를 마친다. 그 상태에서 요청하면 맥이 답하지 않아서 NimBLE가
             * 30초 뒤 시간 초과로 끝낼 때까지 입력이 막힌다. 암호화 이벤트는 연결 핸들을
             * 알기 전에 지나갔으므로, 입력 전송도 여기서 켠다.
             */
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(s_conn_handle, &desc) == 0 && desc.sec_state.encrypted) {
                ble_hid_task_start_up();
                break;
            }
            const int rc = ble_gap_security_initiate(event->connect.conn_handle);
            if (rc != 0 && rc != BLE_HS_EALREADY) {
                ESP_LOGW(TAG, "페어링 요청 실패: %d", rc);
            }
        }
        break;
    case BLE_GAP_EVENT_IDENTITY_RESOLVED: {
        /* 처음 페어링한 상대의 고정 주소를 이제 알았다 */
        struct ble_gap_conn_desc desc;
        if (event->identity_resolved.conn_handle == s_conn_handle &&
            ble_gap_conn_find(s_conn_handle, &desc) == 0) {
            remember_peer(s_slot, &desc.peer_id_addr);
        }
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
        s_connected = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        xSemaphoreGive(s_disconnect_sem);
        break;
    default:
        break;
    }
    return 0;
}

static ble_kbd_leds_cb_t s_leds_cb;

void ble_kbd_set_leds_callback(ble_kbd_leds_cb_t callback)
{
    s_leds_cb = callback;
}

static ble_kbd_host_info_wanted_cb_t s_host_info_wanted;
static host_probe_done_cb_t s_on_host_info;

void ble_kbd_set_host_info_callbacks(ble_kbd_host_info_wanted_cb_t wanted, host_probe_done_cb_t on_info)
{
    s_host_info_wanted = wanted;
    s_on_host_info = on_info;
}

static void notify_leds(uint8_t leds)
{
    if (s_leds_cb) {
        s_leds_cb(leds);
    }
}

/*
 * 표시등 상태 읽기.
 *
 * 상대 기기는 표시등 상태를 키보드 출력 리포트 특성에 써넣는다. NimBLE용 esp_hid는 이 쓰기를
 * ESP_HIDD_OUTPUT_EVENT로 알려 주지 않고(Bluedroid용만 알려 준다), NimBLE의 HID 서비스가 값을
 * 저장만 한다. 그래서 그 특성의 값을 주기적으로 직접 읽어 바뀌었는지 본다.
 */
#define LEDS_POLL_PERIOD_US (100 * 1000)
#define HID_REPORT_CHR_UUID16 0x2A4D
#define LEDS_HANDLE_UNKNOWN 0

/* 출력 리포트 특성의 값 핸들. 한 번 찾으면 바뀌지 않는다. */
static uint16_t s_leds_handle = LEDS_HANDLE_UNKNOWN;
/* 마지막으로 키보드에 알린 표시등 상태 */
static uint8_t s_leds_last;
#define LED_CAPS_LOCK 0x02

/* 출력 리포트 특성의 값을 읽는다. 1바이트를 읽었으면 true. */
static bool read_leds(uint8_t *leds)
{
    struct os_mbuf *om = NULL;
    if (ble_att_svr_read_local(s_leds_handle, &om) != 0) {
        return false;
    }
    uint16_t length = 0;
    const int rc = ble_hs_mbuf_to_flat(om, leds, sizeof(*leds), &length);
    os_mbuf_free_chain(om);
    return rc == 0 && length == sizeof(*leds);
}

/*
 * GATT 서버가 특성을 등록할 때마다 불린다. 키보드 출력 리포트 특성의 핸들을 여기서 얻는다.
 * 리포트 특성(0x2A4D) 가운데 알림이 없고 쓰기가 되는 것이 출력 리포트다. 리포트 맵에 출력 리포트는
 * 표시등 하나뿐이다. 다른 특성을 읽어 가며 찾으면 안 된다: 쓰기 전용 특성은 읽으면 assert로 멈춘다.
 * esp_hid가 걸어 둔 콜백을 먼저 부른다.
 */
static ble_gatt_register_fn *s_hid_register_cb;

static void on_gatt_register(struct ble_gatt_register_ctxt *ctxt, void *arg)
{
    if (s_hid_register_cb) {
        s_hid_register_cb(ctxt, arg);
    }
    if (ctxt->op != BLE_GATT_REGISTER_OP_CHR) {
        return;
    }
    const struct ble_gatt_chr_def *chr = ctxt->chr.chr_def;
    const bool is_report = ble_uuid_cmp(chr->uuid, BLE_UUID16_DECLARE(HID_REPORT_CHR_UUID16)) == 0;
    const bool is_output = (chr->flags & BLE_GATT_CHR_F_WRITE) && !(chr->flags & BLE_GATT_CHR_F_NOTIFY);
    if (is_report && is_output && s_leds_handle == LEDS_HANDLE_UNKNOWN) {
        s_leds_handle = ctxt->chr.val_handle;
    }
}

/* 연결이 끊겼을 때: 저장된 값을 지워 다음 기기가 예전 기기의 상태를 물려받지 않게 한다 */
static void clear_leds(void)
{
    if (s_leds_handle != LEDS_HANDLE_UNKNOWN) {
        const uint8_t off = 0;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(&off, sizeof(off));
        if (om != NULL) {
            ble_att_svr_write_local(s_leds_handle, om); /* om은 함수가 해제한다 */
        }
    }
    s_leds_last = 0;
    notify_leds(0);
}

/* 주기적으로 불린다 (esp_timer 태스크) */
static void on_leds_poll(void *arg)
{
    if (!s_connected) {
        return;
    }
    if (s_leds_handle == LEDS_HANDLE_UNKNOWN) {
        return;
    }
    uint8_t leds;
    if (!read_leds(&leds)) {
        return;
    }
    if (leds != s_leds_last) {
        s_leds_last = leds;
        ESP_LOGI(TAG, "표시등 상태: 0x%02x", leds);
        notify_leds(leds);
    }
}

static void hidd_event_callback(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{

    switch ((esp_hidd_event_t)id) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "시작됨, 슬롯 %d에서 페어링 대기(광고) 시작", s_slot + 1);
        ensure_advertising();
        break;
    case ESP_HIDD_CONNECT_EVENT:
        /* 입력 전송은 암호화 연결이 맺어진 뒤(ble_hid_task_start_up)부터 허용한다 */
        ESP_LOGI(TAG, "상대 기기 연결됨");
        break;
    case ESP_HIDD_DISCONNECT_EVENT:
        /* s_connected는 gap_listener_cb가 이미 내렸다. 여기서 내리면 새 연결의 상태를 지울 수 있다. */
        ESP_LOGI(TAG, "상대 기기 연결 끊김");
        /* 표시등은 연결된 기기의 상태다. 끊기면 끈다. 다시 연결되면 그 기기가 상태를 알려 준다. */
        clear_leds();
        ensure_advertising();
        break;
    case ESP_HIDD_OUTPUT_EVENT:
        /* NimBLE용 esp_hid는 이 이벤트를 보내지 않는다. 표시등 상태는 on_leds_poll()이 읽는다. */
        break;
    default:
        break;
    }
}

/*
 * esp_hid_gap.c(예제에서 가져온 파일)가 암호화 연결이 맺어졌을 때 부르는 함수.
 * 예제에서는 데모 태스크를 시작하지만, 여기서는 USB 입력이 올 때만 보내므로 할 일이 없다.
 */
void ble_hid_task_start_up(void)
{
    /* 연결 이벤트보다 먼저 온 암호화 이벤트다. 연결 이벤트(gap_listener_cb)가 이어서 처리한다. */
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    /* 암호화가 실패했을 때도 불리므로, 실제로 암호화된 연결인지 확인한다 */
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(s_conn_handle, &desc) != 0 || !desc.sec_state.encrypted) {
        ESP_LOGW(TAG, "암호화되지 않은 연결, 입력을 보내지 않음");
        return;
    }
    ESP_LOGI(TAG, "암호화 연결 완료, 입력 전송 시작");
    s_connected = true;
    remember_peer(s_slot, &desc.peer_id_addr);
    /* 연결된 기기에 잔량을 다시 알린다 */
    esp_hidd_dev_battery_set(s_hid_dev, REPORTED_BATTERY_PERCENT);
    /* 기기 종류를 자동으로 고르는 슬롯이면 상대 기기에게 어떤 기기인지 물어본다 */
    if (s_host_info_wanted != NULL && s_on_host_info != NULL && s_host_info_wanted(s_slot)) {
        host_probe_start(s_conn_handle, s_slot, s_on_host_info);
    }
}

static void nimble_host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_store_config_init(void);

esp_err_t ble_kbd_start(const char *device_name, int slot)
{
    if (slot < 0 || slot >= BLE_KBD_SLOT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    s_slot = slot;
    s_disconnect_sem = xSemaphoreCreateBinary();
    s_adv_mutex = xSemaphoreCreateMutex();
    if (!s_disconnect_sem || !s_adv_mutex) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_hid_gap_init(HID_DEV_MODE);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_hid_ble_gap_adv_init(ESP_HID_APPEARANCE_KEYBOARD, device_name);
    if (err != ESP_OK) {
        return err;
    }

    /*
     * 예제 기본값은 "기기 화면에 표시된 번호를 입력"하는 페어링이다.
     * 이 보드에는 번호를 보여 줄 화면이 아직 없으므로 번호 없는 페어링(Just Works)으로 바꾼다.
     */
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_mitm = 0;

    const esp_hid_device_config_t config = {
        .vendor_id = 0x16C0,
        .product_id = 0x05DF,
        .version = 0x0100,
        .device_name = device_name,
        .manufacturer_name = "odditlab",
        .serial_number = "0001",
        .report_maps = s_report_maps,
        .report_maps_len = 1,
    };
    err = esp_hidd_dev_init(&config, ESP_HID_TRANSPORT_BLE, hidd_event_callback, &s_hid_dev);
    if (err != ESP_OK) {
        return err;
    }
    /*
     * 연결된 뒤 상대 기기가 읽어 가는 이름(GAP 서비스). 기본값이 "nimble"이라
     * 설정하지 않으면 검색할 때의 이름과 다르게 표시된다.
     */
    if (ble_svc_gap_device_name_set(device_name) != 0) {
        ESP_LOGW(TAG, "기기 이름 설정 실패");
    }
    if (ble_gap_event_listener_register(&s_gap_listener, gap_listener_cb, NULL) != 0) {
        return ESP_FAIL;
    }

    ble_store_config_init();
    load_peers();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    /* 시간을 받는 서비스. 없어도 키보드는 동작하므로 실패해도 계속한다. HID 서비스 뒤에 등록한다. */
    if (time_service_register() != ESP_OK) {
        ESP_LOGW(TAG, "시간 서비스 없이 계속함");
    }
    /* esp_hid의 등록 콜백 앞에 우리 것을 끼운다. 특성 등록은 호스트가 시작될 때 일어난다. */
    s_hid_register_cb = ble_hs_cfg.gatts_register_cb;
    ble_hs_cfg.gatts_register_cb = on_gatt_register;
    err = esp_nimble_enable(nimble_host_task);
    if (err != ESP_OK) {
        return err;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = adv_check_timer_cb,
        .name = "adv_check",
    };
    esp_timer_handle_t timer;
    err = esp_timer_create(&timer_args, &timer);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_timer_start_periodic(timer, ADV_CHECK_PERIOD_US);
    if (err != ESP_OK) {
        return err;
    }

    const esp_timer_create_args_t leds_timer_args = {
        .callback = on_leds_poll,
        .name = "leds_poll",
    };
    esp_timer_handle_t leds_timer;
    err = esp_timer_create(&leds_timer_args, &leds_timer);
    if (err != ESP_OK) {
        return err;
    }
    return esp_timer_start_periodic(leds_timer, LEDS_POLL_PERIOD_US);
}

bool ble_kbd_connected(void)
{
    return s_connected;
}

bool ble_kbd_link_up(void)
{
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE;
}

int ble_kbd_slot(void)
{
    return s_slot;
}

/* 연결을 끊기 전에 "모두 뗌"이 상대 기기로 나가기를 기다리는 최대 시간 */
#define RELEASE_FLUSH_TIMEOUT_MS 200
/* 다른 태스크가 보내던 리포트가 끝나기를 기다리는 시간, 그리고 버퍼가 비었는지 다시 보는 간격 */
#define RELEASE_SETTLE_MS 10
/* 버퍼를 떠난 리포트가 실제로 전파를 타는 데 주는 시간. 우리가 요청하는 연결 간격(15ms)의 두 배.
 * 상대 기기가 더 긴 간격을 고르면 모자랄 수 있다 (그때는 "모두 뗌"이 전달되지 않은 채 끊긴다). */
#define RELEASE_AIR_MS 30

/*
 * 상대 기기에 키와 마우스 버튼을 모두 뗀 것으로 알린다. 연결을 끊기 직전에 부른다.
 *
 * 슬롯을 바꾸는 순간에 눌려 있던 키나 버튼은 상대 기기에 눌린 것으로 전달돼 있고, 손을 떼는 것은
 * 연결을 끊은 뒤라 전달되지 않는다. 윈도우는 그것을 눌린 채로 기억하고 있다가 이 슬롯으로 돌아왔을
 * 때도 Shift가 눌린 것으로 다뤘다 (2026-12-04 사용자 확인. 그때는 단축키의 Ctrl과 Shift도 전달했다).
 *
 * 지금은 단축키의 조합키를 보내지 않지만(hotkey.c) 이 정리는 여전히 필요하다. 오른쪽 Ctrl보다 먼저 누른
 * Shift, 이미 전달이 정해진 조합키, 누르고 있던 다른 키와 마우스 버튼, 화면에서 슬롯을 바꾸는 경우가 남는다.
 *
 * s_connected를 끈 뒤에 부른다. 그래야 다른 태스크가 이 뒤에 눌린 상태를 다시 보내지 못한다.
 */
static void release_inputs_before_leaving(void)
{
    /* 끄기 직전에 검사를 통과한 다른 태스크의 전송이 먼저 나가게 한다 */
    vTaskDelay(pdMS_TO_TICKS(RELEASE_SETTLE_MS));

    uint8_t keys[BLE_KBD_REPORT_LEN] = {0};
    uint8_t mouse[MOUSE_REPORT_LEN] = {0};
    const esp_err_t key_err = esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_KEYBOARD, keys, sizeof(keys));
    const esp_err_t mouse_err = esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_MOUSE, mouse, sizeof(mouse));
    if (key_err != ESP_OK || mouse_err != ESP_OK) {
        /* 버퍼가 가득 찼거나 연결이 막 끊겼다. 더 할 수 있는 것이 없다. */
        ESP_LOGW(TAG, "모두 뗌 전송 실패: 키 %s, 마우스 %s", esp_err_to_name(key_err), esp_err_to_name(mouse_err));
        return;
    }

    /* 버퍼가 비면 리포트가 블루투스 칩으로 넘어간 것이다. 신호가 약하면 다 못 나갈 수 있어 기다림에 끝을 둔다. */
    for (int waited = 0; waited < RELEASE_FLUSH_TIMEOUT_MS; waited += RELEASE_SETTLE_MS) {
        if (free_small_mbufs() >= CONFIG_BT_NIMBLE_MSYS_1_BLOCK_COUNT) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(RELEASE_SETTLE_MS));
    }
    vTaskDelay(pdMS_TO_TICKS(RELEASE_AIR_MS));
}

/*
 * 현재 연결을 끊고 광고를 멈춘다. s_adv_mutex를 잡고 s_switching을 켠 상태에서 부른다.
 * 연결도 광고도 없는 상태가 되면 true. 광고를 멈추는 사이 들어온 연결까지 한 번 더 정리한다.
 */
static bool go_idle(void)
{
    const bool was_connected = s_connected;
    s_connected = false;
    if (was_connected && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        release_inputs_before_leaving();
    }

    for (int attempt = 0; attempt < 2; attempt++) {
        const uint16_t handle = s_conn_handle;
        if (handle != BLE_HS_CONN_HANDLE_NONE) {
            xSemaphoreTake(s_disconnect_sem, 0); /* 이전에 남은 신호를 비운다 */
            if (ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM) == 0) {
                xSemaphoreTake(s_disconnect_sem, pdMS_TO_TICKS(DISCONNECT_WAIT_MS));
            }
        }
        if (ble_gap_adv_active()) {
            ble_gap_adv_stop();
        }
        if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE && !ble_gap_adv_active()) {
            return true;
        }
    }
    return false;
}

esp_err_t ble_kbd_switch_slot(int slot)
{
    if (slot < 0 || slot >= BLE_KBD_SLOT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_hid_dev) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_adv_mutex, portMAX_DELAY);
    s_switching = true;

    if (!go_idle()) {
        /* 기존 연결이 아직 살아 있다. 슬롯을 바꾸면 표시와 실제 연결이 어긋나므로 그대로 둔다. */
        ESP_LOGW(TAG, "기존 연결을 끊지 못해 슬롯을 바꾸지 않음");
        err = ESP_ERR_TIMEOUT;
    } else if (apply_slot_address(slot) == ESP_OK) {
        s_slot = slot;
        s_addr_ready = true;
        ESP_LOGI(TAG, "슬롯 %d로 전환", slot + 1);
    } else {
        /* 새 주소 적용 실패: 슬롯은 그대로 두고, 원래 슬롯의 주소는 광고 전에 다시 적용한다 */
        s_addr_ready = false;
        err = ESP_FAIL;
    }

    s_switching = false;
    start_advertising_locked();
    xSemaphoreGive(s_adv_mutex);
    return err;
}

esp_err_t ble_kbd_forget_slot(int slot)
{
    if (slot < 0 || slot >= BLE_KBD_SLOT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_hid_dev) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_adv_mutex, portMAX_DELAY);
    /* 다른 슬롯을 지울 때는 지금 연결과 광고를 건드리지 않는다 */
    const bool current = slot == s_slot;
    ble_addr_t peer = {.type = PEER_TYPE_NONE};

    if (current) {
        s_switching = true;
        /* 연결돼 있으면 지금 연결된 기기의 주소가 가장 확실하다 */
        struct ble_gap_conn_desc desc;
        if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE && ble_gap_conn_find(s_conn_handle, &desc) == 0 &&
            desc.sec_state.encrypted && !is_temporary_address(&desc.peer_id_addr)) {
            peer = desc.peer_id_addr;
        }
        if (!go_idle()) {
            ESP_LOGW(TAG, "기존 연결을 끊지 못해 슬롯 %d의 페어링 정보를 지우지 않음", slot + 1);
            err = ESP_ERR_TIMEOUT;
        }
    }
    if (err == ESP_OK) {
        portENTER_CRITICAL(&s_peers_lock);
        if (peer.type == PEER_TYPE_NONE && s_peers[slot][0] != PEER_TYPE_NONE) {
            peer.type = s_peers[slot][0];
            memcpy(peer.val, &s_peers[slot][1], 6);
        }
        const bool had_record = s_peers[slot][0] != PEER_TYPE_NONE;
        portEXIT_CRITICAL(&s_peers_lock);

        if (peer.type == PEER_TYPE_NONE || !has_bond(&peer)) {
            ESP_LOGW(TAG, "슬롯 %d에 등록된 기기의 페어링 정보를 찾지 못함 (주소 기록 %s)", slot + 1,
                     peer.type == PEER_TYPE_NONE ? "없음" : "있음");
            err = ESP_ERR_NOT_FOUND;
        } else {
            const int rc = ble_store_util_delete_peer(&peer);
            ESP_LOGW(TAG, "슬롯 %d의 페어링 정보를 지움 (rc=%d)", slot + 1, rc);
            err = rc == 0 ? ESP_OK : ESP_FAIL;
        }
        /* 지우지 못했으면 다시 시도할 수 있게 주소 기록을 남겨 둔다 */
        if (err != ESP_FAIL && had_record) {
            portENTER_CRITICAL(&s_peers_lock);
            memset(s_peers[slot], PEER_TYPE_NONE, PEER_RECORD_LEN);
            portEXIT_CRITICAL(&s_peers_lock);
            save_peers();
        }
    }
    if (current) {
        s_switching = false;
        start_advertising_locked();
    }
    xSemaphoreGive(s_adv_mutex);
    return err;
}

esp_err_t ble_kbd_forget_all(void)
{
    if (!s_hid_dev) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_adv_mutex, portMAX_DELAY);
    s_switching = true;

    if (!go_idle()) {
        ESP_LOGW(TAG, "기존 연결을 끊지 못해 페어링 정보를 지우지 않음");
        err = ESP_ERR_TIMEOUT;
    } else {
        const int rc = ble_store_clear();
        portENTER_CRITICAL(&s_peers_lock);
        memset(s_peers, PEER_TYPE_NONE, sizeof(s_peers));
        portEXIT_CRITICAL(&s_peers_lock);
        save_peers();
        ESP_LOGW(TAG, "모든 페어링 정보를 지움 (rc=%d)", rc);
        err = rc == 0 ? ESP_OK : ESP_FAIL;
    }

    s_switching = false;
    start_advertising_locked();
    xSemaphoreGive(s_adv_mutex);
    return err;
}

bool ble_kbd_caps_lock_on(void)
{
    return s_connected && (s_leds_last & LED_CAPS_LOCK) != 0;
}

uint32_t ble_kbd_conn_interval_ms(void)
{
    struct ble_gap_conn_desc desc;
    const uint16_t handle = s_conn_handle;
    if (handle == BLE_HS_CONN_HANDLE_NONE || ble_gap_conn_find(handle, &desc) != 0) {
        return 0;
    }
    /* 간격의 단위는 1.25ms다. 올림한다. */
    return ((uint32_t)desc.conn_itvl * 5 + 3) / 4;
}

esp_err_t ble_kbd_send_report(const uint8_t *report)
{
    if (!s_connected || !s_hid_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buffer[BLE_KBD_REPORT_LEN];
    memcpy(buffer, report, sizeof(buffer));
    return esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_KEYBOARD, buffer, sizeof(buffer));
}

esp_err_t ble_kbd_send_mouse(uint8_t buttons, int16_t dx, int16_t dy, int8_t wheel, int8_t pan)
{
    if (!s_connected || !s_hid_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (free_small_mbufs() < MOUSE_MIN_FREE_SMALL_MBUFS) {
        return ESP_ERR_NO_MEM;
    }
    uint8_t buffer[MOUSE_REPORT_LEN] = {
        buttons & MOUSE_BUTTON_MASK,
        (uint8_t)(dx & 0xFF), (uint8_t)((uint16_t)dx >> 8),
        (uint8_t)(dy & 0xFF), (uint8_t)((uint16_t)dy >> 8),
        (uint8_t)wheel,
        (uint8_t)pan,
    };
    return esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_MOUSE, buffer, sizeof(buffer));
}
