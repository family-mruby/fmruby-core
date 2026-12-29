// The camera (stackchan_camera.h): a GC0308 on the S3's parallel camera port,
// through ESP-IDF's driver for it. The sensor's clock is on the board.
//
// Why not esp32-camera: its DMA buffer (32 KB of internal RAM) and its list of
// sensors are set in the sdkconfig alone, and it would be a new entry in
// every board's dependencies. ESP-IDF's driver writes the frames straight to
// external RAM; the sensor's own settings are taken from there
// (stackchan_gc0308.h).
//
// The external RAM is shared with the display, so the sensor's pixel clock is
// halved, and a frame that lost bytes all the same is noticed by its end: the
// last byte is still the mark that was put there before.
//
// Both buffers are from here, at multiples of 64: the DMA moves blocks of 64
// bytes, and the driver takes its own at multiples of 32, a line of the cache.
// With such a one no frame ends, and memory next to it was overwritten.
//
// The sensor is on the display's I2C bus. Each register is a transaction of
// its own there, so the display and the servos' power get in between.

#include "stackchan_camera.h"
#include "stackchan_gc0308.h"
#include "stackchan_jpeg.h"

#include "display_local_task.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_pin_assign.h"
#include "fmrb_rtos.h"

#include "esp_cache.h"
#include "esp_cam_ctlr.h"
#include "esp_cam_ctlr_dvp.h"
#include "esp_heap_caps.h"
#include "esp_private/gdma.h"

#include <inttypes.h>
#include <string.h>

static const char *TAG = "stackchan";

#define GC0308_ADDR   0x21
#define GC0308_ID     0x9B
#define GC0308_HZ     100000
#define CAM_W         320
#define CAM_H         240
#define DMA_BLOCK     64
#define FRAME_BYTES   (CAM_W * CAM_H * 2)
#define SETTLE_FRAMES 12      // of the automatic exposure and white balance
#define FRAME_WAIT_MS 4000
#define TRIES         3
#define END_MARK      0x01    // no Cr of a picture is near it
#define JPEG_QUALITY  85
#define JPEG_CAP      (100 * 1024)

/* ---- the sensor ---- */

static bool put(uint8_t reg, uint8_t value)
{
    return display_local_i2c_write_reg8(GC0308_ADDR, reg, value, GC0308_HZ) == FMRB_OK;
}

static bool get(uint8_t reg, uint8_t *value)
{
    return display_local_i2c_write(GC0308_ADDR, &reg, 1, GC0308_HZ) == FMRB_OK &&
           display_local_i2c_read(GC0308_ADDR, value, 1, GC0308_HZ) == FMRB_OK;
}

static bool set_bits(uint8_t reg, uint8_t bits)
{
    uint8_t v;
    return get(reg, &v) && put(reg, v | bits);
}

static bool put_all(const uint8_t (*regs)[2], size_t n)
{
    bool ok = true;
    for (size_t i = 0; ok && i < n; i++) ok = put(regs[i][0], regs[i][1]);
    return ok;
}
#define PUT_ALL(regs) put_all(regs, sizeof(regs) / sizeof(regs[0]))

static const char *sensor_start(bool test)
{
    uint8_t id = 0;
    if (!stackchan_camera_reset(false)) return "the camera's reset line does not answer";
    fmrb_task_delay_ms(20);
    if (!put(0xFE, 0x00) || !get(0x00, &id)) return "the camera does not answer";
    if (id != GC0308_ID) {
        FMRB_LOGE(TAG, "camera: id %02x", id);
        return "not the camera it should be";
    }
    bool ok = put(0xFE, 0xF0);                    // all registers to their defaults
    fmrb_task_delay_ms(80);
    ok = ok && PUT_ALL(GC0308_SETTINGS) && PUT_ALL(GC0308_QVGA);
    ok = ok && set_bits(0x53, 0x80) && set_bits(0x55, 0x01) && put(0xFE, 0x00);
    ok = ok && put(0x28, 0x10);                   // the pixel clock, halved
    ok = ok && put(0x24, 0xA2);                   // Y Cb Y Cr
    if (test) ok = ok && set_bits(0x2E, 0x01);
    return ok ? NULL : "the camera does not take its settings";
}

/* ---- the port ---- */

typedef struct {
    fmrb_semaphore_t done;
    uint8_t         *frame;
    uint8_t         *rest;      // the frames that nobody wants
    volatile int     begun;     // frames the port has begun
    volatile bool    want;      // the next one after the settling goes to frame
} shot_t;

static bool next_buffer(esp_cam_ctlr_handle_t h, esp_cam_ctlr_trans_t *t, void *arg)
{
    (void)h;
    shot_t *s = arg;
    s->begun = s->begun + 1;
    const bool now = s->want && s->begun > SETTLE_FRAMES;
    if (now) s->want = false;
    t->buffer = now ? s->frame : s->rest;
    t->buflen = FRAME_BYTES;
    return false;
}

static bool frame_done(esp_cam_ctlr_handle_t h, esp_cam_ctlr_trans_t *t, void *arg)
{
    (void)h;
    shot_t *s = arg;
    BaseType_t woken = pdFALSE;
    if (t->buffer == s->frame) xSemaphoreGiveFromISR(s->done, &woken);
    return woken == pdTRUE;
}

static const char *take_frame(shot_t *s)
{
    for (int i = 0; i < TRIES; i++) {
        uint8_t *line = s->frame + FRAME_BYTES - 64;
        memset(line, END_MARK, 64);
        esp_cache_msync(line, 64, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
        s->want = true;
        if (fmrb_semaphore_take(s->done, FMRB_MS_TO_TICKS(FRAME_WAIT_MS)) != FMRB_TRUE) {
            FMRB_LOGE(TAG, "camera: no picture, %d frame(s) begun", s->begun);
            return "the camera sends no picture";
        }
        if (s->frame[FRAME_BYTES - 1] != END_MARK) return NULL;
        FMRB_LOGW(TAG, "camera: frame %d is not whole", s->begun - 1);
    }
    return "the camera's picture was not whole";
}

// The camera's driver has its DMA channel check who owns a buffer, and neither
// it nor ESP-IDF's DMA driver takes that back. The I2S driver, which gets the
// same channel next (the first free one), does not expect it: the microphones
// would stop after one turn of their ring.
static void plain_dma_again(void)
{
    static const gdma_channel_alloc_config_t rx = { .direction = GDMA_CHANNEL_DIRECTION_RX };
    static const gdma_strategy_config_t strategy = { 0 };
    static const gdma_transfer_config_t transfer = { 0 };
    gdma_channel_handle_t c = NULL;
    if (gdma_new_ahb_channel(&rx, &c) == ESP_OK) {
        gdma_apply_strategy(c, &strategy);
        gdma_config_transfer(c, &transfer);
        gdma_del_channel(c);
    }
}

static const char *receive(shot_t *s)
{
    static const esp_cam_ctlr_dvp_pin_config_t pins = {
        .data_width = CAM_CTLR_DATA_WIDTH_8,
        .data_io = { FMRB_PIN_CAM_D0, FMRB_PIN_CAM_D1, FMRB_PIN_CAM_D2, FMRB_PIN_CAM_D3,
                     FMRB_PIN_CAM_D4, FMRB_PIN_CAM_D5, FMRB_PIN_CAM_D6, FMRB_PIN_CAM_D7 },
        .vsync_io = FMRB_PIN_CAM_VSYNC,
        .de_io = FMRB_PIN_CAM_HREF,
        .pclk_io = FMRB_PIN_CAM_PCLK,
        .xclk_io = GPIO_NUM_NC,
    };
    const esp_cam_ctlr_dvp_config_t cfg = {
        .ctlr_id = 0,
        .clk_src = CAM_CLK_SRC_DEFAULT,
        .h_res = CAM_W,
        .v_res = CAM_H,
        .input_data_color_type = CAM_CTLR_COLOR_RGB565,   // for its size: two bytes a pixel
        .cam_data_width = 8,
        .external_xtal = 1,
        .dma_burst_size = DMA_BLOCK,
        .bk_buffer_dis = 1,
        .pin = &pins,
    };
    const esp_cam_ctlr_evt_cbs_t cbs = { .on_get_new_trans = next_buffer, .on_trans_finished = frame_done };
    esp_cam_ctlr_handle_t h = NULL;
    if (esp_cam_new_dvp_ctlr(&cfg, &h) != ESP_OK) return "no memory for the camera";
    const char *why = "the camera port does not start";
    if (esp_cam_ctlr_register_event_callbacks(h, &cbs, s) == ESP_OK && esp_cam_ctlr_enable(h) == ESP_OK) {
        if (esp_cam_ctlr_start(h) == ESP_OK) {
            why = take_frame(s);
            esp_cam_ctlr_stop(h);
        }
        esp_cam_ctlr_disable(h);
    }
    FMRB_LOGI(TAG, "camera: internal RAM free %u B while it runs", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    esp_cam_ctlr_del(h);
    plain_dma_again();
    return why;
}

/* ---- a photograph ---- */

static const char *encode(const uint8_t *frame, uint8_t **jpeg, size_t *len)
{
    sc_jpeg_t *work = heap_caps_malloc(sizeof(*work), MALLOC_CAP_SPIRAM);
    uint8_t *out = heap_caps_malloc(JPEG_CAP, MALLOC_CAP_SPIRAM);
    const size_t n = work && out ? sc_jpeg_yuyv(work, frame, CAM_W, CAM_H, JPEG_QUALITY, out, JPEG_CAP) : 0;
    heap_caps_free(work);
    if (!n) {
        heap_caps_free(out);
        return "no room for the picture";
    }
    *jpeg = out;
    *len = n;
    return NULL;
}

const char *stackchan_camera_shoot(bool test, uint8_t **jpeg, size_t *len)
{
    const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
    shot_t s = { .frame = heap_caps_aligned_alloc(DMA_BLOCK, FRAME_BYTES, MALLOC_CAP_SPIRAM),
                 .rest = heap_caps_aligned_alloc(DMA_BLOCK, FRAME_BYTES, MALLOC_CAP_SPIRAM),
                 .done = fmrb_semaphore_create_binary() };
    const char *why = s.frame && s.rest && s.done ? sensor_start(test) : "no memory for the camera";
    if (!why) why = receive(&s);
    if (!stackchan_camera_reset(true)) FMRB_LOGE(TAG, "camera: its reset is NOT CONFIRMED");
    const uint32_t t1 = (uint32_t)fmrb_hal_time_get_ms();
    if (!why) why = encode(s.frame, jpeg, len);
    if (why) {
        FMRB_LOGE(TAG, "camera: %s", why);
    } else {
        FMRB_LOGI(TAG, "camera: frame %d after %" PRIu32 " ms, a JPEG of %u B in %" PRIu32 " ms", s.begun - 1,
                  t1 - t0, (unsigned)*len, (uint32_t)fmrb_hal_time_get_ms() - t1);
    }
    if (s.done) fmrb_semaphore_delete(s.done);
    heap_caps_free(s.frame);
    heap_caps_free(s.rest);
    return why;
}
