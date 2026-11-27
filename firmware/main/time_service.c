#include "time_service.h"

#include "esp_log.h"
#include "host/ble_hs.h"

#include "datetime.h"
#include "wallclock.h"

#define UUID_CURRENT_TIME_SERVICE 0x1805
#define UUID_CURRENT_TIME 0x2A2B

static const char *TAG = "time_service";

/* 상대 기기가 시각을 써 넣었다 (블루투스 호스트 태스크) */
static int on_write(struct os_mbuf *om)
{
    /* ble_hs_mbuf_to_flat()은 긴 값을 말없이 잘라 낸다. 길이는 먼저 직접 확인한다. */
    const uint16_t written = OS_MBUF_PKTLEN(om);
    if (written < DATETIME_CTS_MIN_LEN || written > DATETIME_CTS_LEN) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint8_t data[DATETIME_CTS_LEN];
    uint16_t length = 0;
    if (ble_hs_mbuf_to_flat(om, data, sizeof(data), &length) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    datetime_t now;
    if (!datetime_from_cts(data, length, &now) || !wallclock_set(&now)) {
        ESP_LOGW(TAG, "받은 시각을 쓸 수 없음 (길이 %d)", length);
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    }
    ESP_LOGI(TAG, "시각 맞춤: %04d-%02d-%02d %02d:%02d:%02d", now.year, now.month, now.day, now.hour, now.minute,
             now.second);
    return 0;
}

/* 지금 시각을 돌려준다. 맞춘 적이 없으면 0으로 채운 값이다 (연도 0 = 모름). */
static int on_read(struct os_mbuf *om)
{
    uint8_t data[DATETIME_CTS_LEN] = {0};
    datetime_t now;
    if (wallclock_get(&now)) {
        datetime_to_cts(&now, data);
    }
    return os_mbuf_append(om, data, sizeof(data)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int on_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    switch (ctxt->op) {
    case BLE_GATT_ACCESS_OP_WRITE_CHR:
        return on_write(ctxt->om);
    case BLE_GATT_ACCESS_OP_READ_CHR:
        return on_read(ctxt->om);
    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
}

/* NimBLE이 가리키기만 하므로 계속 남아 있어야 한다 */
static const struct ble_gatt_svc_def SERVICES[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(UUID_CURRENT_TIME_SERVICE),
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = BLE_UUID16_DECLARE(UUID_CURRENT_TIME),
                .access_cb = on_access,
                /* 등록된 기기만 읽고 쓸 수 있다 */
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_WRITE |
                         BLE_GATT_CHR_F_WRITE_ENC,
            },
            {0},
        },
    },
    {0},
};

esp_err_t time_service_register(void)
{
    int rc = ble_gatts_count_cfg(SERVICES);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(SERVICES);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "시간 서비스 등록 실패: rc=%d", rc);
        return ESP_FAIL;
    }
    return ESP_OK;
}
