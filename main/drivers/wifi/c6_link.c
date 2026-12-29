#include "c6_link.h"

#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_hosted.h"
#include "esp_timer.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"
#ifdef FMRB_C6_UPDATER
#include "c6_update.h"
#endif

// Only 2.x has the version header (main/idf_component.yml: one line per board).
#if defined(ESP_HOSTED_VERSION_MAJOR_1)
#define HOST_LINE ESP_HOSTED_VERSION_MAJOR_1
#else
#define HOST_LINE 1
#include "driver/sdmmc_host.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
// host/drivers/transport/transport_drv.h, which is not on the include path
extern esp_err_t transport_drv_reconfigure(void);
#endif
extern uint8_t is_transport_tx_ready(void);

// The CoreP4X's C6 is an add-on; the others have it on the board.
#ifdef FMRB_HW_COREP4X
#define C6_OPTIONAL true
#else
#define C6_OPTIONAL false
#endif

static const char *TAG = "c6_link";

// Plain flags, each set once and read whenever: no lock.
EXT_RAM_BSS_ATTR static volatile c6_facts_t s_facts;
EXT_RAM_BSS_ATTR static volatile bool s_told;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static c6_state_t state_now(void)
{
    c6_facts_t f = s_facts;
    return c6_judge(&f, HOST_LINE, now_ms());
}

#if HOST_LINE < 2
// esp-hosted 1.4.0's read task returns when no C6 is found on the bus, which
// a FreeRTOS task must not: the board restarted for ever. It stops here
// instead (main/CMakeLists.txt wraps the two). The failed probe also shuts
// the whole SDMMC peripheral down, the SD card's slot included; only the
// C6's slot goes.
extern int __real_hosted_sdio_card_init(void *ctx);
extern esp_err_t __real_sdmmc_host_deinit(void);
EXT_RAM_BSS_ATTR static TaskHandle_t volatile s_probing;

int __wrap_hosted_sdio_card_init(void *ctx)
{
    s_probing = xTaskGetCurrentTaskHandle();
    int ret = __real_hosted_sdio_card_init(ctx);
    s_probing = NULL;
    if (ret != 0) {
        FMRB_LOGE(TAG, "no C6 on the SDIO bus");
        s_facts.link = C6_LINK_FAILED;
        for (;;) vTaskSuspend(NULL);
    }
    return ret;
}

esp_err_t __wrap_sdmmc_host_deinit(void)
{
    if (s_probing == xTaskGetCurrentTaskHandle()) {
        return sdmmc_host_deinit_slot(SDMMC_HOST_SLOT_1);
    }
    return __real_sdmmc_host_deinit();
}
#endif

#if HOST_LINE >= 2
EXT_RAM_BSS_ATTR static fmrb_semaphore_t s_rpc_lock;

static void rpc_lock_init(void)
{
    if (!s_rpc_lock) s_rpc_lock = fmrb_semaphore_create_mutex();
}

void c6_link_lock(void)
{
    rpc_lock_init();
    if (s_rpc_lock) fmrb_semaphore_take(s_rpc_lock, FMRB_TICK_MAX);
}

void c6_link_unlock(void)
{
    if (s_rpc_lock) fmrb_semaphore_give(s_rpc_lock);
}
#endif

static bool connect_c6(void)
{
#if HOST_LINE >= 2
    FMRB_LOGI(TAG, "Connecting to C6 via esp_hosted %d.%d (SDIO)...",
              ESP_HOSTED_VERSION_MAJOR_1, ESP_HOSTED_VERSION_MINOR_1);
    esp_hosted_connect_to_slave();
#else
    // The call nimble_port_init() makes through ble_transport_ll_init(), but
    // without that one's abort, and before NimBLE is there: a C6 of another
    // line must not be given HCI commands.
    FMRB_LOGI(TAG, "Connecting to C6 via esp_hosted 1.4 (SDIO)...");
    transport_drv_reconfigure();
#endif
    return is_transport_tx_ready();
}

// What there is to know about the C6 in this boot is known.
static void looked_for(void)
{
#if defined(FMRB_C6_UPDATER) && HOST_LINE >= 2
    c6_update_boot();
#endif
}

fmrb_err_t c6_link_up(void)
{
#if HOST_LINE >= 2
    rpc_lock_init();
#endif
    if (!is_transport_tx_ready()) {
        if (s_facts.link != C6_LINK_FAILED) {   /* a retry stays "missing" */
            s_facts.connect_ms = now_ms();
            s_facts.link = C6_LINK_CONNECTING;
        }
        if (!connect_c6()) {
            FMRB_LOGE(TAG, "C6 did not answer over SDIO");
            s_facts.link = C6_LINK_FAILED;
            looked_for();
            return FMRB_ERR_FAILED;
        }
    }
    if (!s_facts.asked) {
        esp_hosted_coprocessor_fwver_t ver = {0};
        if (esp_hosted_get_coprocessor_fwversion(&ver) == ESP_OK) {
            s_facts.major = ver.major1;
            s_facts.minor = ver.minor1;
            s_facts.patch = ver.patch1;
            s_facts.answered = true;
            FMRB_LOGI(TAG, "C6 coprocessor fw: %u.%u.%u", (unsigned)ver.major1,
                      (unsigned)ver.minor1, (unsigned)ver.patch1);
        } else {
            FMRB_LOGW(TAG, "C6 fw version query failed (continuing)");
        }
        s_facts.asked = true;
    }
    s_facts.link = C6_LINK_UP;
    looked_for();
    if (c6_link_blocked()) {
        FMRB_LOGW(TAG, "C6 firmware %u.x, this firmware needs %d.x: WiFi and Bluetooth stay off",
                  (unsigned)s_facts.major, HOST_LINE);
        return FMRB_ERR_NOT_SUPPORTED;
    }
    return FMRB_OK;
}

bool c6_link_blocked(void)
{
    return c6_judge_blocks(state_now());
}

void c6_link_wifi_refused(void)
{
    s_facts.wifi_refused = true;
}

void c6_link_wifi_starting(void)
{
    s_facts.wifi_start_ms = now_ms();
    s_facts.wifi_starting = true;
}

void c6_link_wifi_started(void)
{
    s_facts.wifi_started = true;
}

void c6_link_scan_failed(void)
{
    s_facts.scan_failed = true;
}

void c6_link_connect_failed(void)
{
    s_facts.connect_failed = true;
}

void c6_link_wifi_alive(void)
{
    s_facts.wifi_alive = true;
}

int c6_link_state(void)
{
    return (int)state_now();
}

int c6_link_line(void)
{
    return HOST_LINE;
}

void c6_link_version(char *buf, size_t cap)
{
    if (cap == 0) return;
    buf[0] = '\0';
    if (!s_facts.answered || s_facts.link != C6_LINK_UP) return;
    snprintf(buf, cap, "%u.%u.%u", (unsigned)s_facts.major, (unsigned)s_facts.minor,
             (unsigned)s_facts.patch);
}

int c6_link_take_notice(void)
{
    if (s_told) return 0;
    c6_state_t st = state_now();
    if (!c6_judge_tells(st, C6_OPTIONAL)) return 0;
    s_told = true;
    return (int)st;
}
