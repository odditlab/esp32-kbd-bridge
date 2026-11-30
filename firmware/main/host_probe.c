/*
 * 상대 기기가 어떤 기기인지 물어본다.
 *
 * 키보드는 보통 묻지 않고 답만 하는 쪽이지만, 상대 기기(PC, 폰)도 자기 정보를 블루투스로 내놓는다.
 * 그 가운데 Appearance, 제조사 이름, 모델 번호를 읽어 기기 종류를 짐작하는 데 쓴다.
 */
#include "host_probe.h"

#include <string.h>
#include "esp_log.h"
#include "host/ble_hs.h"

#define UUID_APPEARANCE 0x2A01
#define UUID_MANUFACTURER_NAME 0x2A29
#define UUID_MODEL_NUMBER 0x2A24

static const char *TAG = "host_probe";

/* 물어보는 순서 */
static const uint16_t QUESTIONS[] = {UUID_APPEARANCE, UUID_MANUFACTURER_NAME, UUID_MODEL_NUMBER};
#define QUESTION_COUNT ((int)(sizeof(QUESTIONS) / sizeof(QUESTIONS[0])))

/* 한 번에 한 연결만 조회한다. 모두 블루투스 태스크에서만 건드린다. */
static host_info_t s_info;
static int s_slot;
static int s_index;
static bool s_answered; /* 지금 묻는 항목의 첫 값을 받았는지 */
static host_probe_done_cb_t s_done;
/* 조회마다 올리는 번호. 버려진 조회의 응답이 늦게 와도 섞이지 않게 한다. */
static uintptr_t s_generation;
/* 조회가 진행 중인 연결. 없으면 BLE_HS_CONN_HANDLE_NONE. */
static uint16_t s_busy_conn = BLE_HS_CONN_HANDLE_NONE;
/*
 * 조회에 답하지 않은 슬롯 (비트 n이 슬롯 n). 답이 없으면 블루투스 스택이 30초 뒤 연결을 끊는다.
 * 그런 기기에 연결할 때마다 다시 물으면 계속 끊기므로, 전원을 껐다 켤 때까지 그 슬롯에는 묻지 않는다.
 */
static uint32_t s_silent_slots;

static void ask_next(uint16_t conn_handle);

/* 글자가 아닌 바이트는 버리고 문자열로 담는다 */
static void copy_text(char *out, const uint8_t *data, uint16_t length)
{
    int written = 0;
    for (int i = 0; i < length && written < HOST_INFO_TEXT_LEN - 1; i++) {
        if (data[i] >= 0x20 && data[i] <= 0x7e) {
            out[written++] = (char)data[i];
        }
    }
    out[written] = '\0';
}

static void store_answer(const struct os_mbuf *om)
{
    uint8_t data[HOST_INFO_TEXT_LEN];
    uint16_t length = 0;
    /* 버퍼보다 긴 값은 앞부분만 담긴다 (돌려주는 값은 오류지만 length만큼은 쓸 수 있다) */
    ble_hs_mbuf_to_flat(om, data, sizeof(data), &length);
    if (length == 0) {
        return;
    }
    switch (QUESTIONS[s_index]) {
    case UUID_APPEARANCE:
        if (length >= 2) {
            s_info.appearance = (uint16_t)(data[0] | (data[1] << 8));
            s_info.has_appearance = true;
        }
        break;
    case UUID_MANUFACTURER_NAME:
        copy_text(s_info.manufacturer, data, length);
        break;
    case UUID_MODEL_NUMBER:
        copy_text(s_info.model, data, length);
        break;
    default:
        break;
    }
}

static int on_read(uint16_t conn_handle, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    if ((uintptr_t)arg != s_generation) {
        return 0; /* 버려진 조회의 응답 */
    }
    if (error->status == 0 && attr != NULL) {
        /* 같은 특성이 여러 개면 첫 값만 쓴다 */
        if (!s_answered) {
            s_answered = true;
            store_answer(attr->om);
        }
        return 0;
    }
    /*
     * 한 항목이 끝났다. 상대가 그 항목을 모른다고 답한 경우(ATT 오류)와 정상 종료는 다음 항목으로 간다.
     * 그 밖의 오류(연결 끊김, 시간 초과)는 조회를 그만둔다.
     */
    const bool att_error = error->status >= BLE_HS_ERR_ATT_BASE && error->status < BLE_HS_ERR_ATT_BASE + 0x100;
    if (error->status != BLE_HS_EDONE && !att_error) {
        ESP_LOGW(TAG, "슬롯 %d 조회 중단: status=%d", s_slot + 1, error->status);
        if (error->status == BLE_HS_ETIMEOUT && s_slot >= 0 && s_slot < 32) {
            s_silent_slots |= 1u << s_slot;
        }
        s_generation++;
        s_busy_conn = BLE_HS_CONN_HANDLE_NONE;
        return 0;
    }
    s_index++;
    ask_next(conn_handle);
    return 0;
}

static void ask_next(uint16_t conn_handle)
{
    while (s_index < QUESTION_COUNT) {
        const ble_uuid16_t uuid = BLE_UUID16_INIT(QUESTIONS[s_index]);
        s_answered = false;
        if (ble_gattc_read_by_uuid(conn_handle, 1, 0xffff, &uuid.u, on_read, (void *)s_generation) == 0) {
            return; /* 응답은 on_read로 온다 */
        }
        s_index++; /* 요청을 보내지 못한 항목은 건너뛴다 */
    }
    s_generation++; /* 끝난 조회. 늦게 오는 응답은 버린다. */
    s_busy_conn = BLE_HS_CONN_HANDLE_NONE;
    if (s_done != NULL) {
        s_done(s_slot, &s_info);
    }
}

void host_probe_start(uint16_t conn_handle, int slot, host_probe_done_cb_t done)
{
    if (slot < 0 || slot >= 32 || (s_silent_slots & (1u << slot)) != 0) {
        return;
    }
    /* 같은 연결에서 암호화 이벤트가 또 와도 진행 중인 조회 위에 겹쳐 보내지 않는다 */
    if (s_busy_conn == conn_handle) {
        return;
    }
    s_generation++;
    s_busy_conn = conn_handle;
    memset(&s_info, 0, sizeof(s_info));
    s_slot = slot;
    s_index = 0;
    s_done = done;
    ask_next(conn_handle);
}
