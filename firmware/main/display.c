#include "display.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st7796.h"
#include "esp_lcd_touch_ft5x06.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_lvgl_port.h"

/* 화면 모듈("3.5 TFT SPI 480X320 V1.0, Capacitive Touch")과 보드를 잇는 핀 */
#define PIN_LCD_CS GPIO_NUM_10
#define PIN_LCD_RST GPIO_NUM_14
#define PIN_LCD_DC GPIO_NUM_9
#define PIN_LCD_MOSI GPIO_NUM_11
#define PIN_LCD_SCK GPIO_NUM_12
#define PIN_LCD_MISO GPIO_NUM_13
#define PIN_LCD_BACKLIGHT GPIO_NUM_21
#define PIN_TOUCH_SCL GPIO_NUM_5
#define PIN_TOUCH_SDA GPIO_NUM_4
#define PIN_TOUCH_RST GPIO_NUM_6
#define PIN_TOUCH_INT GPIO_NUM_7

#define LCD_SPI_HOST SPI2_HOST
/* 점퍼선으로 이은 상태에서 안정적인 속도. 기판으로 옮기면 올릴 수 있다. */
#define LCD_PIXEL_CLOCK_HZ (20 * 1000 * 1000)
/* 패널 자체의 방향은 세로(320x480)다 */
#define PANEL_NATIVE_WIDTH 320
#define PANEL_NATIVE_HEIGHT 480
/* LVGL이 한 번에 그리는 줄 수 */
#define DRAW_BUFFER_LINES 40

/*
 * 가로 방향으로 쓰기 위한 회전 설정.
 * 화면이 거꾸로 보이면 MIRROR_X와 MIRROR_Y를 둘 다 뒤집는다.
 */
#define ROTATE_SWAP_XY true
#define ROTATE_MIRROR_X false
#define ROTATE_MIRROR_Y false

/*
 * 터치 좌표의 회전 설정. 뒤집기는 패널 본래 방향(세로 320x480)의 축에 먼저 적용되고, 그 뒤 X와 Y가 바뀐다.
 * 이 모듈은 터치의 세로 방향(가로로 눕힌 화면 기준)이 화면과 반대라서 본래의 X축을 뒤집는다.
 * 뒤집지 않으면 화면 위쪽을 눌렀을 때 아래쪽 좌표가 나온다.
 */
#define TOUCH_SWAP_XY true
#define TOUCH_MIRROR_X true
#define TOUCH_MIRROR_Y false

/* 백라이트 밝기는 PWM으로 조절한다 */
#define BACKLIGHT_LEDC_MODE LEDC_LOW_SPEED_MODE
#define BACKLIGHT_LEDC_TIMER LEDC_TIMER_0
#define BACKLIGHT_LEDC_CHANNEL LEDC_CHANNEL_0
#define BACKLIGHT_PWM_HZ 5000
#define BACKLIGHT_DUTY_BITS LEDC_TIMER_10_BIT
#define BACKLIGHT_DUTY_MAX ((1 << 10) - 1)

#define TOUCH_RESET_HOLD_MS 20
#define TOUCH_BOOT_TIMEOUT_MS 3000
#define TOUCH_PROBE_PERIOD_MS 50
#define TOUCH_I2C_HZ 100000
/* 읽기 실패 뒤 건너뛰는 횟수. LVGL이 약 30ms마다 읽으므로 3초쯤 된다. */
#define TOUCH_READS_SKIPPED_AFTER_ERROR 100

static const char *TAG = "display";

/* 지금 백라이트 밝기(%). LVGL 태스크에서만 읽고 쓴다. -1은 아직 PWM을 켜지 않았다는 뜻이다. */
static int s_brightness = -1;
/*
 * 마지막 활동 시각 (부팅 뒤 마이크로초). LVGL 태스크에서만 읽고 쓴다.
 * LVGL의 lv_display_get_inactive_time()은 32비트 밀리초라 49.7일 뒤 0으로 돌아가서,
 * 꺼져 있던 화면이 다시 켜진다. 그래서 쓰지 않는다.
 */
static int64_t s_last_activity_us;

void display_note_activity(void)
{
    s_last_activity_us = esp_timer_get_time();
}

uint32_t display_idle_seconds(void)
{
    const int64_t idle_seconds = (esp_timer_get_time() - s_last_activity_us) / 1000000;
    return idle_seconds > UINT32_MAX ? UINT32_MAX : (uint32_t)idle_seconds;
}

static esp_err_t panel_start(esp_lcd_panel_io_handle_t *io, esp_lcd_panel_handle_t *panel)
{
    const spi_bus_config_t bus = {
        .sclk_io_num = PIN_LCD_SCK,
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = PIN_LCD_MISO,
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
        .max_transfer_sz = DISPLAY_WIDTH * DRAW_BUFFER_LINES * sizeof(uint16_t),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI 버스 초기화 실패");

    const esp_lcd_panel_io_spi_config_t io_config = {
        .cs_gpio_num = PIN_LCD_CS,
        .dc_gpio_num = PIN_LCD_DC,
        .spi_mode = 0,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_config, io), TAG,
                        "화면 IO 생성 실패");

    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7796(*io, &panel_config, panel), TAG, "화면 드라이버 생성 실패");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(*panel), TAG, "화면 리셋 실패");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(*panel), TAG, "화면 초기화 실패");
    /* 이 패널은 색 반전을 켜야 색이 맞게 나온다 */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(*panel, true), TAG, "색 반전 설정 실패");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(*panel, true), TAG, "화면 켜기 실패");
    return ESP_OK;
}

static esp_err_t backlight_start(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = BACKLIGHT_LEDC_MODE,
        .timer_num = BACKLIGHT_LEDC_TIMER,
        .duty_resolution = BACKLIGHT_DUTY_BITS,
        .freq_hz = BACKLIGHT_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "백라이트 타이머 설정 실패");

    const ledc_channel_config_t channel = {
        .gpio_num = PIN_LCD_BACKLIGHT,
        .speed_mode = BACKLIGHT_LEDC_MODE,
        .channel = BACKLIGHT_LEDC_CHANNEL,
        .timer_sel = BACKLIGHT_LEDC_TIMER,
        .duty = BACKLIGHT_DUTY_MAX,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "백라이트 채널 설정 실패");
    s_brightness = 100;
    display_note_activity();
    return ESP_OK;
}

void display_set_brightness(int percent)
{
    if (s_brightness < 0) {
        return;
    }
    percent = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
    if (percent == s_brightness) {
        return;
    }
    const uint32_t duty = (uint32_t)percent * BACKLIGHT_DUTY_MAX / 100;
    if (ledc_set_duty(BACKLIGHT_LEDC_MODE, BACKLIGHT_LEDC_CHANNEL, duty) == ESP_OK &&
        ledc_update_duty(BACKLIGHT_LEDC_MODE, BACKLIGHT_LEDC_CHANNEL) == ESP_OK) {
        s_brightness = percent;
        ESP_LOGI(TAG, "백라이트 %d%%", percent);
    }
}

/*
 * LVGL이 터치 상태를 물을 때 불린다 (LVGL 태스크).
 * esp_lvgl_port의 터치 연결은 I2C 읽기가 한 번만 실패해도 펌웨어를 멈추므로 쓰지 않는다.
 * 읽기에 실패하면 손을 뗀 것으로 본다. 키보드 전달은 계속되어야 한다.
 */
static void on_touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    esp_lcd_touch_handle_t touch = lv_indev_get_user_data(indev);
    esp_lcd_touch_point_data_t point;
    uint8_t count = 0;

    /* 읽기에 실패하면 한동안 읽지 않는다. 칩이 죽었을 때 오류 로그가 쏟아지는 것을 막는다. */
    static uint32_t skip_reads;
    /* 화면이 꺼진 상태에서 시작된 터치는 화면만 깨우고, 손을 뗄 때까지 버튼에 전달하지 않는다. */
    static bool wake_only;

    data->state = LV_INDEV_STATE_RELEASED;
    if (skip_reads > 0) {
        skip_reads--;
        return;
    }
    if (esp_lcd_touch_read_data(touch) != ESP_OK) {
        skip_reads = TOUCH_READS_SKIPPED_AFTER_ERROR;
        /* 읽지 못하는 동안 손을 뗐을 수 있다. 다음 터치를 삼키지 않도록 되돌린다. */
        wake_only = false;
        return;
    }
    const bool touched = esp_lcd_touch_get_data(touch, &point, &count, 1) == ESP_OK && count > 0;
    if (!touched) {
        wake_only = false;
        return;
    }
    display_note_activity();
    if (s_brightness == 0) {
        wake_only = true;
    }
    if (wake_only) {
        return;
    }
    data->point.x = point.x;
    data->point.y = point.y;
    data->state = LV_INDEV_STATE_PRESSED;
}

static esp_err_t touch_register(lv_display_t *display, esp_lcd_touch_handle_t touch)
{
    if (!lvgl_port_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }
    lv_indev_t *indev = lv_indev_create();
    if (indev != NULL) {
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(indev, display);
        lv_indev_set_user_data(indev, touch);
        lv_indev_set_read_cb(indev, on_touch_read);
    }
    lvgl_port_unlock();
    return indev != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t touch_start(esp_lcd_touch_handle_t *touch)
{
    /*
     * INT 핀이 떠 있거나 낮은 채로 리셋하면 칩이 응답하지 않는 일이 있었다.
     * 리셋 전에 풀업을 걸어 둔다. 터치는 주기적으로 읽으므로 인터럽트로는 쓰지 않는다.
     */
    const gpio_config_t int_pin = {
        .pin_bit_mask = BIT64(PIN_TOUCH_INT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&int_pin), TAG, "터치 INT 핀 설정 실패");

    /* 리셋은 직접 하고, 칩이 응답할 때까지 기다린다 (드라이버의 리셋은 10ms만 기다린다) */
    const gpio_config_t reset_pin = {
        .pin_bit_mask = BIT64(PIN_TOUCH_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&reset_pin), TAG, "터치 리셋 핀 설정 실패");
    gpio_set_level(PIN_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(TOUCH_RESET_HOLD_MS));
    gpio_set_level(PIN_TOUCH_RST, 1);

    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_TOUCH_SDA,
        .scl_io_num = PIN_TOUCH_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_config, &bus), TAG, "I2C 버스 초기화 실패");

    /* 칩이 리셋에서 깨어나 응답할 때까지 기다린다 */
    esp_err_t probe = ESP_ERR_TIMEOUT;
    for (int waited_ms = 0; waited_ms < TOUCH_BOOT_TIMEOUT_MS; waited_ms += TOUCH_PROBE_PERIOD_MS) {
        vTaskDelay(pdMS_TO_TICKS(TOUCH_PROBE_PERIOD_MS));
        probe = i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_FT5x06_ADDRESS, TOUCH_PROBE_PERIOD_MS);
        if (probe == ESP_OK) {
            ESP_LOGI(TAG, "터치 칩 응답 (리셋 후 약 %dms)", waited_ms + TOUCH_PROBE_PERIOD_MS);
            break;
        }
    }
    ESP_RETURN_ON_ERROR(probe, TAG, "터치 칩이 응답하지 않음");

    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG();
    io_config.scl_speed_hz = TOUCH_I2C_HZ;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_config, &io), TAG, "터치 IO 생성 실패");

    const esp_lcd_touch_config_t touch_config = {
        .x_max = PANEL_NATIVE_WIDTH - 1,
        .y_max = PANEL_NATIVE_HEIGHT - 1,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
        .flags = {
            .swap_xy = TOUCH_SWAP_XY,
            .mirror_x = TOUCH_MIRROR_X,
            .mirror_y = TOUCH_MIRROR_Y,
        },
    };
    return esp_lcd_touch_new_i2c_ft5x06(io, &touch_config, touch);
}

esp_err_t display_start(void)
{
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(panel_start(&io, &panel), TAG, "화면 시작 실패");

    const lvgl_port_cfg_t port_config = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_config), TAG, "LVGL 시작 실패");

    const lvgl_port_display_cfg_t display_config = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = DISPLAY_WIDTH * DRAW_BUFFER_LINES,
        .double_buffer = false,
        .hres = DISPLAY_WIDTH,
        .vres = DISPLAY_HEIGHT,
        .rotation = {
            .swap_xy = ROTATE_SWAP_XY,
            .mirror_x = ROTATE_MIRROR_X,
            .mirror_y = ROTATE_MIRROR_Y,
        },
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = true,
            .swap_bytes = true,
        },
    };
    lv_display_t *display = lvgl_port_add_disp(&display_config);
    ESP_RETURN_ON_FALSE(display != NULL, ESP_FAIL, TAG, "LVGL 화면 등록 실패");

    esp_lcd_touch_handle_t touch = NULL;
    if (touch_start(&touch) == ESP_OK) {
        if (touch_register(display, touch) != ESP_OK) {
            ESP_LOGW(TAG, "LVGL 터치 등록 실패, 화면만 사용");
        }
    } else {
        ESP_LOGW(TAG, "터치 칩 응답 없음, 화면만 사용");
    }

    ESP_RETURN_ON_ERROR(backlight_start(), TAG, "백라이트 켜기 실패");
    ESP_LOGI(TAG, "화면 시작됨 (%dx%d)", DISPLAY_WIDTH, DISPLAY_HEIGHT);
    return ESP_OK;
}
