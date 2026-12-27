// The Tab5's camera (fmrb_camera.h).
//
//   SC202CS --MIPI-CSI--> ISP (RAW8 -> RGB565) --> three frames in PSRAM
//                          |  statistics            |  PPA: scale
//                          v                        v
//                    exposure, white balance      picture --> gray / RGB332 / BMP
//
// The sensor sends 1280x720 at 30 frames a second for as long as an app has
// the camera. No task belongs to it: the interrupts keep the newest frame and
// the newest statistics, and the app's own calls do the rest, one step of the
// exposure and the white balance included.
//
// The owner alone calls in; fmrb_camera_release_owner comes after its last
// call. So the state needs no lock but the interrupt's spinlock, and
// fmrb_camera_hold keeps a task from being deleted halfway through a call (in
// one of the drivers' critical regions, or with the I2C bus's mutex).
#include "fmrb_camera.h"

#include <math.h>
#include <string.h>

#include "driver/isp.h"
#include "driver/ppa.h"
#include "esp_cam_ctlr.h"
#include "esp_cam_ctlr_csi.h"
#include "esp_heap_caps.h"
#include "esp_ldo_regulator.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include "esp_cam_sensor.h"
#include "esp_sccb_io_interface.h"
#include "sc202cs.h"

#include "display_local_task.h"
#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_log.h"

static const char *TAG = "camera";

#define SENSOR_W 1280
#define SENSOR_H 720
#define LANE_MBPS 576
#define SCCB_FREQ 400000
#define MIPI_LDO_CHANNEL 3  // the DSI panel's too; the driver counts its users
#define MIPI_LDO_MV 2500

#define FRAMES 3
#define FRAME_BYTES (SENSOR_W * SENSOR_H * 2)
#define FRAME_TIMEOUT_MS 400  // about twelve frames

// The exposure: lines of 26.67 us, 1244 at most in a frame
#define EXPOSURE_MIN 8
#define EXPOSURE_MAX 1244
#define EXPOSURE_10MS 375        // lamps flicker at 100 Hz: whole periods
#define GAIN_ONE 1000            // the sensor's table counts in thousandths
#define GAIN_MAX 16000           // more is mostly noise
#define LUMA_TARGET 62           // of the linear picture, before the gamma
#define SETTLE_FRAMES 3          // from a write to a frame made with it
#define OPEN_STEPS 8
#define FRAME_AGE_MS 100         // the oldest frame that an app is given

typedef struct {
    fmrb_task_handle_t owner;
    int w, h;

    esp_ldo_channel_handle_t ldo;
    esp_cam_sensor_device_t *sensor;
    bool streaming;
    const uint32_t *gains;  // of the sensor, by index
    uint32_t gain_count;

    esp_cam_ctlr_handle_t csi;
    bool csi_enabled, csi_started;
    isp_proc_handle_t isp;
    bool isp_enabled;
    isp_ae_ctlr_t ae;
    bool ae_enabled, ae_running;
    isp_awb_ctlr_t awb;
    bool awb_enabled, awb_running;
    ppa_client_handle_t ppa;

    uint8_t *frame[FRAMES];
    uint16_t *picture;  // w x h, RGB565, upright
    size_t picture_bytes;
    bool have_picture;

    // By the interrupts, under s_mux
    int filling;            // being written by the DMA
    int ready;              // the newest whole frame to show, -1: read already
    int64_t ready_at;       // when it came
    int reading;            // the PPA's input, -1: none
    volatile uint32_t frames;
    uint32_t luma;          // mean of the frame
    uint32_t luma_count;    // of the statistics so far
    uint32_t white_n, white_r, white_g, white_b;

    // Exposure and white balance
    uint32_t exposure, gain_index;
    uint32_t set_at;        // the frame count of the last write
    float red, blue;        // gains, green is 1
} camera_t;

// In PSRAM, but for the spinlock: internal RAM is for the whole machine
FMRB_EXT_RAM_BSS_ATTR static camera_t *s_cam;             // NULL: nobody has it
FMRB_EXT_RAM_BSS_ATTR static fmrb_task_handle_t s_busy;   // a call is under way
FMRB_EXT_RAM_BSS_ATTR static bool s_held;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// ---- one call at a time, and none while a task is being deleted ----------

static void enter(void)
{
    for (;;) {
        bool in = false;
        portENTER_CRITICAL(&s_mux);
        if (!s_held && !s_busy) {
            s_busy = fmrb_task_get_current();
            in = true;
        }
        portEXIT_CRITICAL(&s_mux);
        if (in) return;
        fmrb_task_delay(1);
    }
}

static void leave(void)
{
    portENTER_CRITICAL(&s_mux);
    s_busy = NULL;
    portEXIT_CRITICAL(&s_mux);
}

void fmrb_camera_hold(void)
{
    for (;;) {
        bool held = false;
        portENTER_CRITICAL(&s_mux);
        if (!s_held && !s_busy) held = s_held = true;
        portEXIT_CRITICAL(&s_mux);
        if (held) return;
        fmrb_task_delay(1);  // a call ends within a second or two
    }
}

void fmrb_camera_unhold(void)
{
    portENTER_CRITICAL(&s_mux);
    s_held = false;
    portEXIT_CRITICAL(&s_mux);
}

bool fmrb_camera_mine(void)
{
    return s_cam && s_cam->owner == fmrb_task_get_current();
}

static bool stopping(void)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    return ctx && ctx->should_exit;
}

// ---- the sensor's registers ----------------------------------------------

// The sensor is on the Tab5's internal I2C bus, which LovyanGFX drives at
// register level (doc/reference/tab5_i2c_bus_notes.md): through the display's
// service, not i2c_master.
static esp_err_t sccb_write(esp_sccb_io_t *io, const uint8_t *data, size_t size, int timeout_ms)
{
    (void)io;
    (void)timeout_ms;
    return display_local_i2c_write(SC202CS_SCCB_ADDR, data, size, SCCB_FREQ) == FMRB_OK ? ESP_OK : ESP_FAIL;
}

static esp_err_t sccb_read(esp_sccb_io_t *io, const uint8_t *out, size_t out_size,
                           uint8_t *in, size_t in_size, int timeout_ms)
{
    esp_err_t err = sccb_write(io, out, out_size, timeout_ms);
    if (err != ESP_OK) return err;
    return display_local_i2c_read(SC202CS_SCCB_ADDR, in, in_size, SCCB_FREQ) == FMRB_OK ? ESP_OK : ESP_FAIL;
}

static const esp_sccb_io_t s_sccb = {
    .transmit_reg_a16v8 = sccb_write,
    .transmit_receive_reg_a16v8 = sccb_read,
};

static esp_err_t sensor_reg(camera_t *c, uint16_t reg, uint8_t value)
{
    esp_cam_sensor_reg_val_t r = { .regaddr = reg, .value = value };
    return esp_cam_sensor_ioctl(c->sensor, ESP_CAM_SENSOR_IOC_S_REG, &r);
}

static esp_err_t sensor_stream(camera_t *c, int on)
{
    esp_err_t err = esp_cam_sensor_ioctl(c->sensor, ESP_CAM_SENSOR_IOC_S_STREAM, &on);
    if (err == ESP_OK) c->streaming = on;
    return err;
}

static esp_err_t sensor_exposure(camera_t *c, uint32_t lines, uint32_t gain_index)
{
    const esp_cam_sensor_gh_exp_gain_t v = { .exposure_val = lines, .gain_index = gain_index };
    esp_err_t err = esp_cam_sensor_set_para_value(c->sensor, ESP_CAM_SENSOR_GROUP_EXP_GAIN, &v, sizeof(v));
    c->exposure = lines;
    c->gain_index = gain_index;
    c->set_at = c->frames;
    return err;
}

static const char *sensor_start(camera_t *c)
{
    esp_cam_sensor_config_t conf = {
        .sccb_handle = (esp_sccb_io_handle_t)&s_sccb,
        .reset_pin = -1,  // on the I/O expander; released at boot
        .pwdn_pin = -1,
        .xclk_pin = -1,
        .sensor_port = ESP_CAM_SENSOR_MIPI_CSI,
    };
    c->sensor = sc202cs_detect(&conf);
    if (!c->sensor) return "the camera's sensor does not answer";

    esp_cam_sensor_format_array_t formats = { 0 };
    const esp_cam_sensor_format_t *format = NULL;
    esp_cam_sensor_query_format(c->sensor, &formats);
    for (uint32_t i = 0; i < formats.count; i++) {
        const esp_cam_sensor_format_t *f = &formats.format_array[i];
        if (f->width == SENSOR_W && f->height == SENSOR_H && f->format == ESP_CAM_SENSOR_PIXFORMAT_RAW8) format = f;
    }
    if (!format || esp_cam_sensor_set_format(c->sensor, format) != ESP_OK) return "cannot set up the camera's sensor";

    // The sensor adds a black level that this revision of the ISP (below
    // v3.0) cannot take off again: ask for 0.
    sensor_reg(c, 0x3907, 0);
    sensor_reg(c, 0x3908, 0);

    esp_cam_sensor_param_desc_t gain = { .id = ESP_CAM_SENSOR_GAIN };
    if (esp_cam_sensor_query_para_desc(c->sensor, &gain) != ESP_OK || !gain.enumeration.count) {
        return "cannot set up the camera's sensor";
    }
    c->gains = gain.enumeration.elements;
    c->gain_count = gain.enumeration.count;
    return sensor_exposure(c, 2 * EXPOSURE_10MS, 0) == ESP_OK ? NULL : "cannot set up the camera's sensor";
}

// ---- the interrupts ------------------------------------------------------

// Before a frame starts: where it goes. Not the frame that has just ended (it
// becomes the ready one next, on_frame) nor the one being read.
static bool on_next(esp_cam_ctlr_handle_t ctlr, esp_cam_ctlr_trans_t *trans, void *arg)
{
    (void)ctlr;
    camera_t *c = arg;
    portENTER_CRITICAL_SAFE(&s_mux);
    int next = -1;
    for (int i = 0; i < FRAMES; i++) {
        if (i == c->filling || i == c->reading) continue;
        if (next < 0 || i != c->ready) next = i;
    }
    if (next == c->ready) c->ready = -1;
    c->filling = next;
    portEXIT_CRITICAL_SAFE(&s_mux);
    trans->buffer = c->frame[next];
    trans->buflen = FRAME_BYTES;
    return false;
}

static bool on_frame(esp_cam_ctlr_handle_t ctlr, esp_cam_ctlr_trans_t *trans, void *arg)
{
    (void)ctlr;
    camera_t *c = arg;
    portENTER_CRITICAL_SAFE(&s_mux);
    c->frames++;
    // The sensor's black is a little (0.7 of 255) higher in every other frame,
    // whatever its black level correction is set to; as a square root that is
    // a red and blue flicker one can see. Only one kind is shown.
    if (c->frames % 2 == 0) {
        for (int i = 0; i < FRAMES; i++) {
            if (c->frame[i] == trans->buffer) c->ready = i;
        }
        c->ready_at = esp_timer_get_time();
    }
    portEXIT_CRITICAL_SAFE(&s_mux);
    return false;
}

static bool on_luma(isp_ae_ctlr_t ae, const esp_isp_ae_env_detector_evt_data_t *data, void *arg)
{
    (void)ae;
    camera_t *c = arg;
    uint32_t sum = 0;
    for (int x = 0; x < ISP_AE_BLOCK_X_NUM; x++) {
        for (int y = 0; y < ISP_AE_BLOCK_Y_NUM; y++) sum += data->ae_result.luminance[x][y];
    }
    portENTER_CRITICAL_SAFE(&s_mux);
    c->luma = sum / (ISP_AE_BLOCK_X_NUM * ISP_AE_BLOCK_Y_NUM);
    c->luma_count++;
    portEXIT_CRITICAL_SAFE(&s_mux);
    return false;
}

static bool on_white(isp_awb_ctlr_t awb, const esp_isp_awb_evt_data_t *data, void *arg)
{
    (void)awb;
    camera_t *c = arg;
    portENTER_CRITICAL_SAFE(&s_mux);
    c->white_n = data->awb_result.white_patch_num;
    c->white_r = data->awb_result.sum_r;
    c->white_g = data->awb_result.sum_g;
    c->white_b = data->awb_result.sum_b;
    portEXIT_CRITICAL_SAFE(&s_mux);
    return false;
}

// ---- the ISP -------------------------------------------------------------

// The colors: the sensor's matrix for daylight (esp_cam_sensor's tuning for
// 5040 K, mixed with 0.3 of the identity so that the products stay in the
// ISP's range of 4) times the white balance, which this revision of the ISP
// has no stage of its own for.
static esp_err_t isp_colors(camera_t *c)
{
    static const float m[3][3] = {
        {  1.742f, -0.548f, -0.194f },
        { -0.282f,  1.440f, -0.158f },
        { -0.219f, -0.356f,  1.575f },
    };
    esp_isp_ccm_config_t conf = { .saturation = true };
    for (int i = 0; i < 3; i++) {
        conf.matrix[i][0] = m[i][0] * c->red;
        conf.matrix[i][1] = m[i][1];
        conf.matrix[i][2] = m[i][2] * c->blue;
    }
    return esp_isp_ccm_configure(c->isp, &conf);
}

static uint32_t gamma_curve(uint32_t x)
{
    return (uint32_t)(powf(x / 255.0f, 1 / 2.0f) * 255.0f + 0.5f);
}

static esp_err_t isp_start(camera_t *c)
{
    const esp_isp_processor_cfg_t conf = {
        .clk_hz = 80 * 1000 * 1000,
        .input_data_source = ISP_INPUT_DATA_SOURCE_CSI,
        .input_data_color_type = ISP_COLOR_RAW8,
        .output_data_color_type = ISP_COLOR_RGB565,
        .h_res = SENSOR_W,
        .v_res = SENSOR_H,
        .bayer_order = COLOR_RAW_ELEMENT_ORDER_BGGR,
    };
    esp_err_t err = esp_isp_new_processor(&conf, &c->isp);
    if (err != ESP_OK) return err;

    const esp_isp_bf_config_t bf = {
        .denoising_level = 5,
        .bf_template = { { 1, 2, 1 }, { 2, 4, 2 }, { 1, 2, 1 } },
    };
    if ((err = esp_isp_bf_configure(c->isp, &bf)) != ESP_OK) return err;
    if ((err = esp_isp_bf_enable(c->isp)) != ESP_OK) return err;
    const esp_isp_demosaic_config_t demosaic = { .grad_ratio = { .integer = 2, .decimal = 5 } };
    if ((err = esp_isp_demosaic_configure(c->isp, &demosaic)) != ESP_OK) return err;
    if ((err = esp_isp_demosaic_enable(c->isp)) != ESP_OK) return err;
    if ((err = isp_colors(c)) != ESP_OK) return err;
    if ((err = esp_isp_ccm_enable(c->isp)) != ESP_OK) return err;
    isp_gamma_curve_points_t curve;
    if ((err = esp_isp_gamma_fill_curve_points(gamma_curve, &curve)) != ESP_OK) return err;
    for (int i = 0; i < 3; i++) {
        static const color_component_t part[3] = { COLOR_COMPONENT_R, COLOR_COMPONENT_G, COLOR_COMPONENT_B };
        if ((err = esp_isp_gamma_configure(c->isp, part[i], &curve)) != ESP_OK) return err;
    }
    if ((err = esp_isp_gamma_enable(c->isp)) != ESP_OK) return err;

    const isp_window_t middle = {
        .top_left = { SENSOR_W / 10, SENSOR_H / 10 },
        .btm_right = { SENSOR_W * 9 / 10 - 1, SENSOR_H * 9 / 10 - 1 },
    };
    const esp_isp_ae_config_t ae = {
        .sample_point = ISP_AE_SAMPLE_POINT_AFTER_DEMOSAIC, .window = middle,
    };
    if ((err = esp_isp_new_ae_controller(c->isp, &ae, &c->ae)) != ESP_OK) return err;
    const esp_isp_ae_env_detector_evt_cbs_t on_ae = { .on_env_statistics_done = on_luma };
    if ((err = esp_isp_ae_env_detector_register_event_callbacks(c->ae, &on_ae, c)) != ESP_OK) return err;
    const esp_isp_awb_config_t awb = {
        .sample_point = ISP_AWB_SAMPLE_POINT_BEFORE_CCM,
        .window = middle,
        .subwindow = middle,
        // What the sensor gives for grey between a lamp and the shade
        .white_patch = {
            .luminance = { .min = 60, .max = 600 },
            .red_green_ratio = { .min = 0.38f, .max = 0.88f },
            .blue_green_ratio = { .min = 0.29f, .max = 0.80f },
        },
    };
    if ((err = esp_isp_new_awb_controller(c->isp, &awb, &c->awb)) != ESP_OK) return err;
    const esp_isp_awb_cbs_t on_awb = { .on_statistics_done = on_white };
    if ((err = esp_isp_awb_register_event_callbacks(c->awb, &on_awb, c)) != ESP_OK) return err;

    if ((err = esp_isp_enable(c->isp)) != ESP_OK) return err;
    c->isp_enabled = true;
    if ((err = esp_isp_ae_controller_enable(c->ae)) != ESP_OK) return err;
    c->ae_enabled = true;
    if ((err = esp_isp_awb_controller_enable(c->awb)) != ESP_OK) return err;
    c->awb_enabled = true;
    if ((err = esp_isp_ae_controller_start_continuous_statistics(c->ae)) != ESP_OK) return err;
    c->ae_running = true;
    if ((err = esp_isp_awb_controller_start_continuous_statistics(c->awb)) != ESP_OK) return err;
    c->awb_running = true;
    return ESP_OK;
}

static void isp_stop(camera_t *c)
{
    if (c->awb_running) esp_isp_awb_controller_stop_continuous_statistics(c->awb);
    if (c->ae_running) esp_isp_ae_controller_stop_continuous_statistics(c->ae);
    if (c->awb_enabled) esp_isp_awb_controller_disable(c->awb);
    if (c->ae_enabled) esp_isp_ae_controller_disable(c->ae);
    c->awb_running = c->ae_running = c->awb_enabled = c->ae_enabled = false;
    if (c->awb) esp_isp_del_awb_controller(c->awb);
    if (c->ae) esp_isp_del_ae_controller(c->ae);
    c->awb = NULL;
    c->ae = NULL;
    if (c->isp_enabled) esp_isp_disable(c->isp);
    c->isp_enabled = false;
    if (c->isp) {
        esp_isp_gamma_disable(c->isp);
        esp_isp_ccm_disable(c->isp);
        esp_isp_demosaic_disable(c->isp);
        esp_isp_bf_disable(c->isp);
        esp_isp_del_processor(c->isp);
    }
    c->isp = NULL;
}

// ---- the pipeline --------------------------------------------------------

static void pipeline_stop(camera_t *c)
{
    if (c->streaming) sensor_stream(c, 0);
    if (c->csi_started) esp_cam_ctlr_stop(c->csi);
    if (c->csi_enabled) esp_cam_ctlr_disable(c->csi);
    c->csi_started = c->csi_enabled = false;
    if (c->csi) esp_cam_ctlr_del(c->csi);
    c->csi = NULL;
    isp_stop(c);
}

static const char *pipeline_start(camera_t *c)
{
    static const char *const failed = "cannot start the camera's receiver";
    c->filling = c->ready = c->reading = -1;
    const esp_cam_ctlr_csi_config_t conf = {
        .ctlr_id = 0,
        .h_res = SENSOR_W,
        .v_res = SENSOR_H,
        .data_lane_num = 1,
        .lane_bit_rate_mbps = LANE_MBPS,
        .input_data_color_type = CAM_CTLR_COLOR_RAW8,
        .output_data_color_type = CAM_CTLR_COLOR_RGB565,
        .queue_items = 1,
        .bk_buffer_dis = true,  // on_next always has a frame to give
    };
    esp_err_t err = esp_cam_new_csi_ctlr(&conf, &c->csi);
    if (err != ESP_OK) goto fail;
    const esp_cam_ctlr_evt_cbs_t cbs = { .on_get_new_trans = on_next, .on_trans_finished = on_frame };
    if ((err = esp_cam_ctlr_register_event_callbacks(c->csi, &cbs, c)) != ESP_OK) goto fail;
    if ((err = esp_cam_ctlr_enable(c->csi)) != ESP_OK) goto fail;
    c->csi_enabled = true;
    if ((err = isp_start(c)) != ESP_OK) goto fail;
    if ((err = esp_cam_ctlr_start(c->csi)) != ESP_OK) goto fail;
    c->csi_started = true;
    if ((err = sensor_stream(c, 1)) != ESP_OK) goto fail;
    return NULL;
fail:
    FMRB_LOGE(TAG, "pipeline: %s", esp_err_to_name(err));
    pipeline_stop(c);
    return failed;
}

// Waits until n more frames are in.
static bool wait_frames(camera_t *c, uint32_t n)
{
    uint32_t last = c->frames;
    const uint32_t goal = last + n;
    int64_t since = esp_timer_get_time();
    while ((int32_t)(c->frames - goal) < 0) {
        if (c->frames != last) {
            last = c->frames;
            since = esp_timer_get_time();
        } else if (esp_timer_get_time() - since > FRAME_TIMEOUT_MS * 1000) {
            return false;
        }
        fmrb_task_delay_ms(2);
    }
    return true;
}

// A frame that has not been read and is not from before a pause of the frames
static bool wait_ready(camera_t *c)
{
    for (;;) {
        portENTER_CRITICAL(&s_mux);
        if (c->ready >= 0 && esp_timer_get_time() - c->ready_at > FRAME_AGE_MS * 1000) c->ready = -1;
        const bool ready = c->ready >= 0;
        portEXIT_CRITICAL(&s_mux);
        if (ready) return true;
        if (!wait_frames(c, 1)) return false;
    }
}

// ---- exposure and white balance ------------------------------------------

static uint32_t gain_index_of(const camera_t *c, uint32_t gain)
{
    uint32_t i = 0;
    while (i + 1 < c->gain_count && c->gains[i + 1] <= gain && c->gains[i + 1] <= GAIN_MAX) i++;
    return i;
}

// One step towards a middle brightness. The time first (in whole flickers of
// a lamp, once it is that long), then the gain. True when it was near enough.
static bool step_exposure(camera_t *c)
{
    const uint32_t luma = c->luma;
    if (luma >= LUMA_TARGET * 85 / 100 && luma <= LUMA_TARGET * 118 / 100) return true;
    float ratio = (float)LUMA_TARGET / (luma ? luma : 1);
    if (luma > 200) ratio = 0.2f;  // mostly clipped: the mean says too little
    if (ratio > 8) ratio = 8;
    const float want = (float)c->exposure * c->gains[c->gain_index] / GAIN_ONE * ratio;
    uint32_t lines = want < EXPOSURE_MIN ? EXPOSURE_MIN : want > EXPOSURE_MAX ? EXPOSURE_MAX : (uint32_t)want;
    if (lines > EXPOSURE_10MS) lines -= lines % EXPOSURE_10MS;
    const uint32_t index = gain_index_of(c, (uint32_t)(want / lines * GAIN_ONE));
    if (lines == c->exposure && index == c->gain_index) return true;  // at the end of the range
    sensor_exposure(c, lines, index);
    return false;
}

static void step_white(camera_t *c, float weight)
{
    portENTER_CRITICAL(&s_mux);
    const uint32_t n = c->white_n, r = c->white_r, g = c->white_g, b = c->white_b;
    portEXIT_CRITICAL(&s_mux);
    if (n < SENSOR_W * SENSOR_H / 200 || !r || !b) return;  // nothing grey in sight
    const float red = (float)g / r, blue = (float)g / b;
    // Nothing is written for a difference that nobody sees
    if (fabsf(red - c->red) < c->red * 0.02f && fabsf(blue - c->blue) < c->blue * 0.02f) return;
    c->red += (red - c->red) * weight;
    c->blue += (blue - c->blue) * weight;
    isp_colors(c);
}

// ---- open and close ------------------------------------------------------

static void close_camera(camera_t *c)
{
    pipeline_stop(c);
    if (c->sensor) esp_cam_sensor_del_dev(c->sensor);
    if (c->ldo) esp_ldo_release_channel(c->ldo);
    if (c->ppa) {
        // The owner may have been deleted while it waited for the PPA
        for (int i = 0; i < 100 && ppa_unregister_client(c->ppa) == ESP_ERR_INVALID_STATE; i++) fmrb_task_delay_ms(1);
    }
    for (int i = 0; i < FRAMES; i++) heap_caps_free(c->frame[i]);
    heap_caps_free(c->picture);
    portENTER_CRITICAL(&s_mux);
    s_cam = NULL;
    portEXIT_CRITICAL(&s_mux);
    heap_caps_free(c);
    FMRB_LOGI(TAG, "closed");
}

static const char *start(camera_t *c)
{
    static const char *const no_memory = "not enough memory for the camera";
    const size_t line = CONFIG_CACHE_L2_CACHE_LINE_SIZE;  // the DMA writes past the cache
    for (int i = 0; i < FRAMES; i++) {
        c->frame[i] = heap_caps_aligned_alloc(line, FRAME_BYTES, MALLOC_CAP_SPIRAM);
        if (!c->frame[i]) return no_memory;
    }
    c->picture_bytes = ((size_t)c->w * c->h * 2 + line - 1) / line * line;
    c->picture = heap_caps_aligned_alloc(line, c->picture_bytes, MALLOC_CAP_SPIRAM);
    if (!c->picture) return no_memory;
    const ppa_client_config_t ppa = { .oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = 1 };
    if (ppa_register_client(&ppa, &c->ppa) != ESP_OK) return no_memory;

    const esp_ldo_channel_config_t ldo = { .chan_id = MIPI_LDO_CHANNEL, .voltage_mv = MIPI_LDO_MV };
    if (esp_ldo_acquire_channel(&ldo, &c->ldo) != ESP_OK) return "the camera has no power";

    const char *err = sensor_start(c);
    if (!err) err = pipeline_start(c);
    if (err) return err;

    for (int i = 0; i < OPEN_STEPS && !stopping(); i++) {
        if (!wait_frames(c, SETTLE_FRAMES)) return "no picture comes from the camera";
        const bool settled = step_exposure(c);
        step_white(c, 1);
        if (settled) break;
    }
    return NULL;
}

const char *fmrb_camera_open(int w, int h)
{
    if (w < FMRB_CAMERA_MIN_SIDE || h < FMRB_CAMERA_MIN_SIDE || w > FMRB_CAMERA_MAX_W || h > FMRB_CAMERA_MAX_H) {
        return "the size is 16x16 to 1280x720";
    }
    enter();
    camera_t *c = heap_caps_calloc(1, sizeof(*c), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!c) {
        leave();
        return "not enough memory for the camera";
    }
    c->owner = fmrb_task_get_current();
    c->w = w;
    c->h = h;
    c->red = 1.8f;
    c->blue = 2.0f;
    portENTER_CRITICAL(&s_mux);
    const bool taken = s_cam != NULL;
    if (!taken) s_cam = c;
    portEXIT_CRITICAL(&s_mux);
    if (taken) {
        const bool mine = fmrb_camera_mine();
        heap_caps_free(c);
        leave();
        return mine ? "the camera is open already" : "another app is using the camera";
    }
    const int64_t t0 = esp_timer_get_time();
    const char *err = start(c);
    if (err) {
        close_camera(c);
    } else {
        FMRB_LOGI(TAG, "open: %dx%d in %d ms, exposure %u lines, gain x%.2f, white r %.2f b %.2f",
                  w, h, (int)((esp_timer_get_time() - t0) / 1000), (unsigned)c->exposure,
                  c->gains[c->gain_index] / 1000.0, c->red, c->blue);
    }
    leave();
    return err;
}

void fmrb_camera_close(void)
{
    enter();
    if (fmrb_camera_mine()) close_camera(s_cam);
    leave();
}

void fmrb_camera_release_owner(fmrb_task_handle_t owner)
{
    portENTER_CRITICAL(&s_mux);
    const bool has = s_cam && s_cam->owner == owner;
    portEXIT_CRITICAL(&s_mux);
    if (!has) return;  // every app ends here: do not wait for another's call
    FMRB_LOGI(TAG, "its app ended");
    enter();
    close_camera(s_cam);
    leave();
}

// ---- a picture -----------------------------------------------------------

// The middle of the frame in the picture's shape, scaled by the PPA (which
// scales in sixteenths). Not mirrored: writing in it can be read.
static esp_err_t scale(camera_t *c, const uint8_t *frame)
{
    int k = (c->w * 16 + SENSOR_W - 1) / SENSOR_W;
    const int kh = (c->h * 16 + SENSOR_H - 1) / SENSOR_H;
    if (kh > k) k = kh;
    const uint32_t in_w = (c->w * 16 + k - 1) / k, in_h = (c->h * 16 + k - 1) / k;
    const ppa_srm_oper_config_t op = {
        .in = {
            .buffer = frame, .pic_w = SENSOR_W, .pic_h = SENSOR_H,
            .block_w = in_w, .block_h = in_h,
            .block_offset_x = (SENSOR_W - in_w) / 2, .block_offset_y = (SENSOR_H - in_h) / 2,
            .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
        },
        .out = {
            .buffer = c->picture, .buffer_size = c->picture_bytes, .pic_w = c->w, .pic_h = c->h,
            .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
        },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
        .scale_x = k / 16.0f,
        .scale_y = k / 16.0f,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    return ppa_do_scale_rotate_mirror(c->ppa, &op);
}

static const char *capture(camera_t *c)
{
    if (!wait_ready(c)) {
        FMRB_LOGW(TAG, "no frame for %d ms: starting the receiver again", FRAME_TIMEOUT_MS);
        pipeline_stop(c);
        const char *err = pipeline_start(c);
        if (err) return err;
        if (!wait_ready(c)) return "no picture comes from the camera";
    }
    portENTER_CRITICAL(&s_mux);
    const int i = c->reading = c->ready;
    c->ready = -1;
    portEXIT_CRITICAL(&s_mux);
    if (i < 0) return "no picture comes from the camera";
    const esp_err_t err = scale(c, c->frame[i]);
    portENTER_CRITICAL(&s_mux);
    c->reading = -1;
    portEXIT_CRITICAL(&s_mux);
    if (err != ESP_OK) return "cannot scale the camera's picture";
    c->have_picture = true;

    if (c->frames - c->set_at >= SETTLE_FRAMES) {
        step_exposure(c);
        step_white(c, 0.2f);
    }
    return NULL;
}

static const char *const s_not_open = "the camera is closed";
static const char *const s_no_picture = "no picture has been taken yet";

const char *fmrb_camera_capture(void)
{
    enter();
    const char *err = fmrb_camera_mine() ? capture(s_cam) : s_not_open;
    leave();
    return err;
}

const char *fmrb_camera_read(fmrb_camera_format_t format, uint8_t *dst)
{
    if (!fmrb_camera_mine()) return s_not_open;
    const camera_t *c = s_cam;
    if (!c->have_picture) return s_no_picture;
    const uint16_t *src = c->picture;
    if (format == FMRB_CAMERA_GRAY) {
        for (size_t n = (size_t)c->w * c->h; n > 0; n--) {
            const uint32_t p = *src++;
            const uint32_t r = p >> 11, g = p >> 5 & 63, b = p & 31;
            // 0.299, 0.587, 0.114, of the parts' own ranges
            *dst++ = (uint8_t)((r * 2519 + g * 2434 + b * 960) >> 10);
        }
        return NULL;
    }
    static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    for (int y = 0; y < c->h; y++) {
        for (int x = 0; x < c->w; x++) {
            const uint32_t p = *src++;
            const uint32_t t = bayer[y & 3][x & 3];
            // From the top step down, so that white stays white
            const uint32_t r = ((p >> 11) * 7 * 16 + t * 31 + 15) / (31 * 16);
            const uint32_t g = ((p >> 5 & 63) * 7 * 16 + t * 63 + 31) / (63 * 16);
            const uint32_t b = ((p & 31) * 3 * 16 + t * 31 + 15) / (31 * 16);
            const uint8_t v = (uint8_t)(r << 5 | g << 2 | b);
            *dst++ = v == 0x01 ? 0 : v;
        }
    }
    return NULL;
}

const char *fmrb_camera_read_bmp(int y, int n, uint8_t *dst)
{
    if (!fmrb_camera_mine()) return s_not_open;
    const camera_t *c = s_cam;
    if (!c->have_picture) return s_no_picture;
    const size_t pad = (4 - c->w * 3 % 4) % 4;
    for (int row = y; row < y + n; row++) {
        const uint16_t *src = c->picture + (size_t)(c->h - 1 - row) * c->w;
        for (int x = 0; x < c->w; x++) {
            const uint32_t p = *src++;
            const uint32_t r = p >> 11, g = p >> 5 & 63, b = p & 31;
            *dst++ = (uint8_t)(b << 3 | b >> 2);
            *dst++ = (uint8_t)(g << 2 | g >> 4);
            *dst++ = (uint8_t)(r << 3 | r >> 2);
        }
        memset(dst, 0, pad);
        dst += pad;
    }
    return NULL;
}
