// Host test of the PC's settings and notices (doc/linux_native L14): the
// parts that need no bus, as they are in native/sys/.
//
//   the notices   linux_notify.c's store: durations from the freedesktop
//                 timeouts, ids, replacing, the order (newest first), the
//                 text the desktop reads (fields, line breaks as 0x1F, tabs
//                 as spaces, cut at a whole character), ending in time, the
//                 oldest going for a fifth, dismissing and closing, and the
//                 NotificationClosed signals owed (only for the Linux ones)
//   Wi-Fi         linux_net.c: one entry per SSID (the strongest; active and
//                 saved kept), hidden ones dropped, the order; the security a
//                 new connection gets from the access point's flags; the
//                 outcome from the device's state reason
//   Bluetooth     linux_bt.c: which devices are listed
//   the volume    sys_linux_pw.c: wpctl's and pactl's output, the steps;
//                 audio.output's sink and the card profile it switches to
//   fcitx5        linux_fcitx.c: State and CurrentInputMethod made one answer
//                 (Japanese or letters) for the kana indicator
//
// The bus parts (NetworkManager, BlueZ, the notification service) run in
// the compositor's check against stand-ins (test/native/wl/wl_settings_check.rb).
//
// Usage: native_settings_test

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "linux_bt.h"
#include "linux_fcitx.h"
#include "linux_net.h"
#include "linux_notify.h"
#include "sys_linux.h"

static int g_fail = 0;
static int g_count = 0;

#define CHECK(cond, ...)                                              \
    do {                                                              \
        g_count++;                                                    \
        if (!(cond)) {                                                \
            printf("FAIL %s:%d: ", __func__, __LINE__);               \
            printf(__VA_ARGS__);                                      \
            printf("\n");                                             \
            g_fail++;                                                 \
        }                                                             \
    } while (0)

static char g_buf[8192];

static const char *list(void)
{
    int32_t n = linux_notify_list(g_buf, sizeof(g_buf));
    if (n < 0 || (size_t)n >= sizeof(g_buf)) return "";
    return g_buf;
}

static void test_notices(void)
{
    CHECK(linux_notify_duration(-1) == 5000, "default %d", linux_notify_duration(-1));
    CHECK(linux_notify_duration(0) == 10000, "never %d", linux_notify_duration(0));
    CHECK(linux_notify_duration(500) == 2000, "short %d", linux_notify_duration(500));
    CHECK(linux_notify_duration(3000) == 3000, "3 s %d", linux_notify_duration(3000));
    CHECK(linux_notify_duration(60000) == 10000, "long %d", linux_notify_duration(60000));

    linux_notify_reset();
    uint64_t t = 1000000;
    uint32_t g0 = linux_notify_gen_at(t);
    CHECK(linux_notify_list(NULL, 0) == 0, "empty");
    uint32_t a = linux_notify_post_at("linux", "foot", "Build done", "all 12 tests\npassed", -1, 0, t);
    CHECK(a != 0 && linux_notify_gen_at(t) != g0, "posted: id %u", a);
    CHECK(strcmp(list(), "1\tlinux\tfoot\tBuild done\tall 12 tests\x1fpassed\n") == 0, "the text: [%s]", list());
    uint32_t b = linux_notify_post_at("app", "Clock", "Tab\there", "", 3000, 0, t + 10);
    CHECK(b == a + 1, "ids %u %u", a, b);
    const char *want = "2\tapp\tClock\tTab here\t\n1\tlinux";
    CHECK(strncmp(list(), want, strlen(want)) == 0, "newest first, tab as space: [%s]", list());
    // Replacing keeps the id and moves it to the top.
    uint32_t a2 = linux_notify_post_at("linux", "foot", "Build failed", "", -1, a, t + 20);
    CHECK(a2 == a && strncmp(list(), "1\tlinux\tfoot\tBuild failed", 25) == 0, "replaced: [%s]", list());
    // replaces of one that is gone: a new one with that id (the rules).
    uint32_t c = linux_notify_post_at("volume", "", "70", "", 1500, 99, t + 30);
    CHECK(c == 99, "a replaces of none: %u", c);
    // Ending in time: c (1.5 s asked, 2 s the least) first, b (3 s), a (5 s
    // from t + 20).
    uint32_t g1 = linux_notify_gen_at(t + 1000);
    CHECK(linux_notify_gen_at(t + 2100) != g1 && strstr(list(), "volume") == NULL, "the volume ended: [%s]", list());
    linux_notify_gen_at(t + 3100);
    CHECK(strstr(list(), "Clock") == NULL && strstr(list(), "Build failed") != NULL, "Clock ended: [%s]", list());
    linux_notify_gen_at(t + 5100);
    CHECK(list()[0] == '\0', "all ended: [%s]", list());
    // Closed signals owed: the Linux one only (expired, 1).
    uint32_t id = 0, reason = 0;
    int n = 0;
    bool first = linux_notify_take_closed(&id, &reason);
    while (linux_notify_take_closed(&id, &reason)) n++;
    CHECK(first && n == 0, "one closed signal (%d more)", n);
    CHECK(id == a && reason == 1, "closed %u reason %u", id, reason);

    // A fifth pushes the oldest out; dismissing and closing.
    linux_notify_reset();
    for (int i = 0; i < 5; i++) {
        char s[16];
        snprintf(s, sizeof(s), "n%d", i);
        linux_notify_post_at("linux", "x", s, "", -1, 0, t + (uint64_t)i);
    }
    CHECK(strstr(list(), "\tn0\t") == NULL && strstr(list(), "\tn4\t") != NULL, "four kept: [%s]", list());
    CHECK(linux_notify_take_closed(&id, &reason) && id == 1 && reason == 1, "the oldest closed %u %u", id, reason);
    CHECK(linux_notify_dismiss(2) && strstr(list(), "\tn1\t") == NULL, "dismissed: [%s]", list());
    CHECK(linux_notify_take_closed(&id, &reason) && id == 2 && reason == 2, "dismissed signal %u %u", id, reason);
    CHECK(linux_notify_close(3) && linux_notify_take_closed(&id, &reason) && id == 3 && reason == 3,
          "closed by a call %u %u", id, reason);
    CHECK(!linux_notify_dismiss(77), "no such notice");
    // An app's notice owes no signal.
    linux_notify_reset();
    uint32_t ap = linux_notify_post_at("app", "Game", "Hi", "", -1, 0, t);
    linux_notify_dismiss(ap);
    CHECK(!linux_notify_take_closed(&id, &reason), "no signal for an app's notice");

    // Cut at a whole character: 200 times "あ" (3 bytes) into 128 bytes.
    linux_notify_reset();
    char big[700];
    big[0] = '\0';
    for (int i = 0; i < 200; i++) strcat(big, "\xe3\x81\x82");
    linux_notify_post_at("linux", "x", big, "", -1, 0, t);
    const char *l = list();
    const char *s3 = strchr(strchr(strchr(l, '\t') + 1, '\t') + 1, '\t') + 1;
    size_t sl = (size_t)(strchr(s3, '\t') - s3);
    CHECK(sl == 126 && sl % 3 == 0, "the summary cut to %zu bytes", sl);
    // The length is asked first (more than cap: nothing written).
    char small[8] = "zzzz";
    CHECK(linux_notify_list(small, sizeof(small)) > 8 && strcmp(small, "zzzz") == 0, "too small: untouched");
    linux_notify_reset();
}

static void test_wifi(void)
{
    linux_net_ap_t ap[8];
    memset(ap, 0, sizeof(ap));
    strcpy(ap[0].ssid, "cafe");
    ap[0].strength = 40;
    strcpy(ap[1].ssid, "home");
    ap[1].strength = 60;
    ap[1].saved = true;
    strcpy(ap[2].ssid, "cafe");
    ap[2].strength = 80;
    ap[2].secured = true;
    strcpy(ap[3].ssid, "");      // hidden
    ap[3].strength = 99;
    strcpy(ap[4].ssid, "office");
    ap[4].strength = 30;
    ap[4].active = true;
    strcpy(ap[5].ssid, "home");
    ap[5].strength = 20;
    ap[5].active = false;
    strcpy(ap[6].ssid, "attic");
    ap[6].strength = 60;
    int n = linux_net_ap_tidy(ap, 7);
    CHECK(n == 4, "four networks: %d", n);
    CHECK(strcmp(ap[0].ssid, "office") == 0 && ap[0].active, "the active one first: %s", ap[0].ssid);
    CHECK(strcmp(ap[1].ssid, "cafe") == 0 && ap[1].strength == 80 && ap[1].secured, "the strongest cafe: %s %u",
          ap[1].ssid, ap[1].strength);
    CHECK(strcmp(ap[2].ssid, "attic") == 0 && strcmp(ap[3].ssid, "home") == 0 && ap[3].saved,
          "same strength by name, saved kept: %s %s", ap[2].ssid, ap[3].ssid);

    CHECK(strcmp(linux_net_key_mgmt(0, 0, 0), "") == 0, "open");
    CHECK(linux_net_key_mgmt(1, 0, 0) == NULL, "WEP not set up");
    CHECK(strcmp(linux_net_key_mgmt(1, 0, 0x188), "wpa-psk") == 0, "WPA2 PSK");
    CHECK(strcmp(linux_net_key_mgmt(1, 0x144, 0), "wpa-psk") == 0, "WPA1 PSK");
    CHECK(strcmp(linux_net_key_mgmt(1, 0, 0x588), "wpa-psk") == 0, "WPA2/3 mixed: psk");
    CHECK(strcmp(linux_net_key_mgmt(1, 0, 0x488), "sae") == 0, "WPA3 only: sae");
    CHECK(linux_net_key_mgmt(1, 0, 0x288) == NULL, "802.1X not set up");

    CHECK(strcmp(linux_net_failure_code(7, false), "need_password") == 0, "no secrets, none given");
    CHECK(strcmp(linux_net_failure_code(7, true), "auth_failed") == 0, "no secrets, one given");
    CHECK(strcmp(linux_net_failure_code(8, true), "auth_failed") == 0, "supplicant");
    CHECK(strcmp(linux_net_failure_code(53, false), "no_network") == 0, "ssid not found");
    CHECK(strcmp(linux_net_failure_code(36, false), "failed") == 0, "other");
}

static void test_bt(void)
{
    CHECK(linux_bt_known(true, false, false) && linux_bt_known(false, true, false) &&
          linux_bt_known(false, false, true), "paired, bonded or trusted");
    CHECK(!linux_bt_known(false, false, false), "a device only seen");
}

static void test_volume(void)
{
    double v = 0;
    bool m = true;
    CHECK(sys_linux_pw_parse_wpctl("Volume: 0.40\n", &v, &m) && v > 0.39 && v < 0.41 && !m, "wpctl %.2f %d", v, m);
    CHECK(sys_linux_pw_parse_wpctl("Volume: 1.00 [MUTED]\n", &v, &m) && v > 0.99 && m, "wpctl muted");
    CHECK(!sys_linux_pw_parse_wpctl("Could not connect to PipeWire\n", &v, &m), "wpctl error");
    int pc = 0;
    CHECK(sys_linux_pw_parse_pactl_volume("Volume: front-left: 26214 /  40% / -23.88 dB,   front-right: 26214 /  40% "
                                          "/ -23.88 dB\n        balance 0.00\n", &pc) && pc == 40, "pactl %d", pc);
    CHECK(sys_linux_pw_parse_pactl_volume("Volume: mono: 65536 / 100% / 0.00 dB\n", &pc) && pc == 100, "pactl mono");
    CHECK(!sys_linux_pw_parse_pactl_volume("Connection failure\n", &pc), "pactl error");
    CHECK(sys_linux_pw_parse_pactl_mute("Mute: yes\n", &m) && m, "pactl mute yes");
    CHECK(sys_linux_pw_parse_pactl_mute("Mute: no\n", &m) && !m, "pactl mute no");
    CHECK(sys_linux_pw_step(0.4, 10) == 4 && sys_linux_pw_step(0.0, 10) == 0 && sys_linux_pw_step(1.5, 10) == 10 &&
          sys_linux_pw_step(0.66, 10) == 7, "steps");
}

/* audio.output: `pactl list sinks` as PipeWire's pipewire-pulse prints it
 * (cut to the lines read), a laptop with a UCM card: speakers and three
 * HDMI sinks, the second one with a monitor plugged in. */
static const char k_sinks_ucm[] =
    "Sink #50\n"
    "\tState: SUSPENDED\n"
    "\tName: alsa_output.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.HiFi__Speaker__sink\n"
    "\tDescription: Alder Lake PCH-P High Definition Audio Controller Speaker\n"
    "\tPorts:\n"
    "\t\t[Out] Speaker: Speaker (type: Speaker, priority: 100, availability unknown)\n"
    "\tActive Port: [Out] Speaker\n"
    "\n"
    "Sink #51\n"
    "\tName: alsa_output.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.HiFi__HDMI1__sink\n"
    "\tDescription: Alder Lake PCH-P High Definition Audio Controller HDMI / DisplayPort 1 Output\n"
    "\tPorts:\n"
    "\t\t[Out] HDMI1: HDMI / DisplayPort 1 Output (type: HDMI, priority: 1100, not available)\n"
    "\tActive Port: [Out] HDMI1\n"
    "\n"
    "Sink #52\n"
    "\tName: alsa_output.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.HiFi__HDMI2__sink\n"
    "\tDescription: Alder Lake PCH-P High Definition Audio Controller HDMI / DisplayPort 2 Output\n"
    "\tPorts:\n"
    "\t\t[Out] HDMI2: HDMI / DisplayPort 2 Output (type: HDMI, priority: 1200, available)\n"
    "\tActive Port: [Out] HDMI2\n"
    "\n"
    "Sink #53\n"
    "\tName: alsa_output.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.HiFi__HDMI3__sink\n"
    "\tDescription: Alder Lake PCH-P High Definition Audio Controller HDMI / DisplayPort 3 Output\n"
    "\tPorts:\n"
    "\t\t[Out] HDMI3: HDMI / DisplayPort 3 Output (type: HDMI, priority: 1300, not available)\n"
    "\tActive Port: [Out] HDMI3\n";

/* PulseAudio's legacy profiles: one analog and one HDMI sink whose
 * availability is not known. */
static const char k_sinks_legacy[] =
    "Sink #0\n"
    "\tName: alsa_output.pci-0000_00_1f.3.analog-stereo\n"
    "\tDescription: Built-in Audio Analog Stereo\n"
    "\tPorts:\n"
    "\t\tanalog-output-speaker: Speakers (type: Speaker, priority: 10000, availability unknown)\n"
    "\tActive Port: analog-output-speaker\n"
    "\n"
    "Sink #1\n"
    "\tName: alsa_output.pci-0000_00_1f.3.hdmi-stereo-extra1\n"
    "\tDescription: Built-in Audio Digital Stereo (HDMI 2)\n"
    "\tPorts:\n"
    "\t\thdmi-output-1: HDMI / DisplayPort 2 (type: HDMI, priority: 5800, availability unknown)\n"
    "\tActive Port: hdmi-output-1\n";

static void test_sink_pick(void)
{
    char sink[128], why[320];
    CHECK(sys_linux_pw_pick_sink(k_sinks_ucm, "display", "HDMI-A-1", sink, sizeof(sink), why, sizeof(why)) &&
          strstr(sink, "HDMI2__sink") != NULL, "the available HDMI sink over the numbered one: %s", sink);
    CHECK(sys_linux_pw_pick_sink(k_sinks_ucm, "display", "DP-2", sink, sizeof(sink), why, sizeof(why)) &&
          strstr(sink, "HDMI2__sink") != NULL, "DP-2: %s", sink);
    CHECK(!sys_linux_pw_pick_sink(k_sinks_ucm, "display", "eDP-1", sink, sizeof(sink), why, sizeof(why)) &&
          sink[0] == '\0' && strstr(why, "eDP-1") != NULL, "the panel has no sound: %s", why);
    CHECK(!sys_linux_pw_pick_sink(k_sinks_ucm, "display", NULL, sink, sizeof(sink), why, sizeof(why)),
          "no output: %s", why);
    CHECK(!sys_linux_pw_pick_sink(k_sinks_ucm, "display", "WL-1", sink, sizeof(sink), why, sizeof(why)),
          "a nested output: %s", why);
    CHECK(sys_linux_pw_pick_sink(k_sinks_legacy, "display", "HDMI-A-2", sink, sizeof(sink), why, sizeof(why)) &&
          strcmp(sink, "alsa_output.pci-0000_00_1f.3.hdmi-stereo-extra1") == 0, "legacy, unknown: %s", sink);
    CHECK(sys_linux_pw_pick_sink(k_sinks_legacy, "display", "HDMI-A-1", sink, sizeof(sink), why, sizeof(why)) &&
          strcmp(sink, "alsa_output.pci-0000_00_1f.3.hdmi-stereo-extra1") == 0, "legacy, the only one: %s", sink);
    /* Only the speakers and a sink that says not available: none. */
    char one[2048];
    snprintf(one, sizeof(one), "%.*s", (int)(strstr(k_sinks_ucm, "Sink #52") - k_sinks_ucm), k_sinks_ucm);
    CHECK(!sys_linux_pw_pick_sink(one, "display", "HDMI-A-1", sink, sizeof(sink), why, sizeof(why)) &&
          strstr(why, "not available") != NULL, "not available: %s", why);
    snprintf(one, sizeof(one), "%.*s", (int)(strstr(k_sinks_ucm, "Sink #51") - k_sinks_ucm), k_sinks_ucm);
    CHECK(!sys_linux_pw_pick_sink(one, "display", "HDMI-A-1", sink, sizeof(sink), why, sizeof(why)) &&
          strstr(why, "no HDMI") != NULL, "speakers only: %s", why);
    CHECK(!sys_linux_pw_pick_sink("", "display", "HDMI-A-1", sink, sizeof(sink), why, sizeof(why)), "no sinks");
    /* A sink by its name, whatever the output. */
    CHECK(sys_linux_pw_pick_sink(k_sinks_legacy, "alsa_output.pci-0000_00_1f.3.analog-stereo", NULL, sink,
                                 sizeof(sink), why, sizeof(why)) &&
          strcmp(sink, "alsa_output.pci-0000_00_1f.3.analog-stereo") == 0, "by name: %s", sink);
    CHECK(!sys_linux_pw_pick_sink(k_sinks_legacy, "alsa_output.nothing", NULL, sink, sizeof(sink), why,
                                  sizeof(why)) && strstr(why, "no sink named") != NULL, "an unknown name: %s", why);
}

/* `pactl list cards` (cut to the lines read) on a PC whose card is on the
 * analog profile, so no HDMI sink exists, with a monitor on the first HDMI
 * (as a GPD MicroPC 2 on Ubuntu 26.04 showed it). */
static const char k_cards_analog[] =
    "Card #42\n"
    "\tName: alsa_card.pci-0000_00_1f.3\n"
    "\tDriver: alsa\n"
    "\tOwner Module: n/a\n"
    "\tProperties:\n"
    "\t\tdevice.description = \"Built-in Audio\"\n"
    "\tProfiles:\n"
    "\t\toff: Off (sinks: 0, sources: 0, priority: 0, available: yes)\n"
    "\t\toutput:analog-stereo+input:analog-stereo: Analog Stereo Duplex (sinks: 1, sources: 1, priority: 6565, "
    "available: yes)\n"
    "\t\toutput:analog-stereo: Analog Stereo Output (sinks: 1, sources: 0, priority: 6500, available: yes)\n"
    "\t\toutput:hdmi-stereo+input:analog-stereo: Digital Stereo (HDMI) Output + Analog Stereo Input (sinks: 1, "
    "sources: 1, priority: 5965, available: yes)\n"
    "\t\toutput:hdmi-stereo: Digital Stereo (HDMI) Output (sinks: 1, sources: 0, priority: 5900, available: yes)\n"
    "\t\toutput:hdmi-surround+input:analog-stereo: Digital Surround 5.1 (HDMI) Output + Analog Stereo Input "
    "(sinks: 1, sources: 1, priority: 865, available: yes)\n"
    "\t\toutput:hdmi-stereo-extra1+input:analog-stereo: Digital Stereo (HDMI 2) Output + Analog Stereo Input "
    "(sinks: 1, sources: 1, priority: 5765, available: no)\n"
    "\t\toutput:hdmi-stereo-extra1: Digital Stereo (HDMI 2) Output (sinks: 1, sources: 0, priority: 5700, "
    "available: no)\n"
    "\t\toutput:hdmi-stereo-extra2: Digital Stereo (HDMI 3) Output (sinks: 1, sources: 0, priority: 5700, "
    "available: no)\n"
    "\t\toutput:hdmi-stereo-extra3: Digital Stereo (HDMI 4) Output (sinks: 1, sources: 0, priority: 5700, "
    "available: no)\n"
    "\t\tpro-audio: Pro Audio (sinks: 4, sources: 1, priority: 1, available: yes)\n"
    "\tActive Profile: output:analog-stereo+input:analog-stereo\n"
    "\tPorts:\n"
    "\t\tanalog-output-speaker: Speakers (type: Speaker, priority: 10000, latency offset: 0 usec, "
    "availability unknown)\n"
    "\t\t\tPart of profile(s): output:analog-stereo+input:analog-stereo, output:analog-stereo\n"
    "\t\thdmi-output-0: HDMI / DisplayPort (type: HDMI, priority: 5900, latency offset: 0 usec, available)\n"
    "\t\t\tPart of profile(s): output:hdmi-stereo+input:analog-stereo, output:hdmi-stereo\n";

static void test_profile_pick(void)
{
    char card[128], prof[128], act[128];
    CHECK(sys_linux_pw_pick_profile(k_cards_analog, "HDMI-A-1", card, sizeof(card), prof, sizeof(prof), act,
                                    sizeof(act)) &&
          strcmp(card, "alsa_card.pci-0000_00_1f.3") == 0 &&
          strcmp(prof, "output:hdmi-stereo+input:analog-stereo") == 0 &&
          strcmp(act, "output:analog-stereo+input:analog-stereo") == 0,
          "HDMI-A-1: the HDMI stereo keeping the analog input: %s (was %s)", prof, act);
    /* HDMI 2 says not available: the available first one, whatever the number. */
    CHECK(sys_linux_pw_pick_profile(k_cards_analog, "HDMI-A-2", card, sizeof(card), prof, sizeof(prof), act,
                                    sizeof(act)) &&
          strcmp(prof, "output:hdmi-stereo+input:analog-stereo") == 0, "HDMI-A-2 not available: %s", prof);
    CHECK(sys_linux_pw_pick_profile(k_cards_analog, "DP-1", card, sizeof(card), prof, sizeof(prof), act,
                                    sizeof(act)) &&
          strcmp(prof, "output:hdmi-stereo+input:analog-stereo") == 0, "DP-1: %s", prof);
    CHECK(!sys_linux_pw_pick_profile(k_cards_analog, "eDP-1", card, sizeof(card), prof, sizeof(prof), act,
                                     sizeof(act)) && prof[0] == '\0', "the panel switches nothing");
    CHECK(!sys_linux_pw_pick_profile(k_cards_analog, NULL, card, sizeof(card), prof, sizeof(prof), act,
                                     sizeof(act)), "no output switches nothing");
    /* The monitor on HDMI 2, now available: its own profile, the input kept. */
    char two[sizeof(k_cards_analog) + 16];
    const char *x = strstr(k_cards_analog, "priority: 5765, available: no)");
    const char *y = strstr(k_cards_analog, "priority: 5965, available: yes)");
    CHECK(x != NULL && y != NULL && y < x, "the sample has HDMI 1 and 2");
    if (x != NULL && y != NULL) {
        snprintf(two, sizeof(two), "%.*spriority: 5965, available: no)%.*spriority: 5765, available: yes)%s",
                 (int)(y - k_cards_analog), k_cards_analog, (int)(x - (y + 31)), y + 31, x + 30);
    }
    CHECK(sys_linux_pw_pick_profile(two, "HDMI-A-2", card, sizeof(card), prof, sizeof(prof), act, sizeof(act)) &&
          strcmp(prof, "output:hdmi-stereo-extra1+input:analog-stereo") == 0, "HDMI-A-2 available: %s", prof);
    /* No input in the card's profiles: output only, stereo over surround. */
    static const char k_out_only[] =
        "Card #1\n"
        "\tName: alsa_card.pci-0000_01_00.1\n"
        "\tProfiles:\n"
        "\t\toutput:hdmi-surround: Digital Surround 5.1 (HDMI) Output (sinks: 1, sources: 0, priority: 9000, "
        "available: yes)\n"
        "\t\toutput:hdmi-stereo: Digital Stereo (HDMI) Output (sinks: 1, sources: 0, priority: 5900, "
        "available: yes)\n"
        "\t\toff: Off (sinks: 0, sources: 0, priority: 0, available: yes)\n"
        "\tActive Profile: off\n";
    CHECK(sys_linux_pw_pick_profile(k_out_only, "HDMI-A-1", card, sizeof(card), prof, sizeof(prof), act,
                                    sizeof(act)) &&
          strcmp(card, "alsa_card.pci-0000_01_00.1") == 0 && strcmp(prof, "output:hdmi-stereo") == 0 &&
          strcmp(act, "off") == 0, "stereo over surround: %s", prof);
    /* Already on the HDMI profile: nothing to switch to but the others. */
    static const char k_on_hdmi[] =
        "Card #1\n"
        "\tName: c\n"
        "\tProfiles:\n"
        "\t\toutput:hdmi-stereo: Digital Stereo (HDMI) Output (sinks: 1, sources: 0, priority: 5900, available: yes)\n"
        "\tActive Profile: output:hdmi-stereo\n";
    CHECK(!sys_linux_pw_pick_profile(k_on_hdmi, "HDMI-A-1", card, sizeof(card), prof, sizeof(prof), act,
                                     sizeof(act)), "the active profile is not switched to");
    CHECK(!sys_linux_pw_pick_profile("", "HDMI-A-1", card, sizeof(card), prof, sizeof(prof), act, sizeof(act)),
          "no cards");
}

/* audio.output "display" while running (the HDMI monitor unplugged and
 * plugged back): what is done for each change of the picture's output. */
static void test_follow_plan(void)
{
    static const char card[] = "alsa_card.pci-0000_00_1f.3";
    static const char ours[] = "output:hdmi-stereo+input:analog-stereo";
    /* The card as we left it: on the HDMI profile we switched it to. */
    static char on_hdmi[sizeof(k_cards_analog) + 64];
    const char *act = strstr(k_cards_analog, "\tActive Profile: ");
    const char *act_end = act != NULL ? strchr(act + 1, '\n') : NULL;
    CHECK(act != NULL && act_end != NULL, "the sample has an active profile");
    if (act == NULL || act_end == NULL) return;
    snprintf(on_hdmi, sizeof(on_hdmi), "%.*s\tActive Profile: %s%s", (int)(act - k_cards_analog), k_cards_analog,
             ours, act_end);
    /* Only the analog sink (the card on its analog profile). */
    char analog_only[1024];
    snprintf(analog_only, sizeof(analog_only), "%.*s", (int)(strstr(k_sinks_legacy, "Sink #1") - k_sinks_legacy),
             k_sinks_legacy);
    sys_linux_pw_plan_t p;

    /* Unplugged: the panel is the main output. */
    sys_linux_pw_plan(analog_only, on_hdmi, "DSI-1", card, ours, &p);
    CHECK(p.restore && p.sink[0] == '\0' && p.profile[0] == '\0', "unplugged, the card ours: back, the default (%s)",
          p.why);
    sys_linux_pw_plan(analog_only, k_cards_analog, "DSI-1", card, ours, &p);
    CHECK(!p.restore && p.sink[0] == '\0' && p.profile[0] == '\0',
          "unplugged, the profile changed since (by the user): left, the default (%s)", p.why);
    sys_linux_pw_plan(k_sinks_ucm, k_cards_analog, "eDP-1", "", "", &p);
    CHECK(!p.restore && p.sink[0] == '\0' && p.profile[0] == '\0', "unplugged, nothing switched: the default (%s)",
          p.why);
    sys_linux_pw_plan(k_sinks_ucm, NULL, "DSI-1", card, ours, &p);
    CHECK(!p.restore && p.sink[0] == '\0', "unplugged, no cards known: nothing restored");

    /* Plugged back: an HDMI sink there (the card has one already). */
    sys_linux_pw_plan(k_sinks_ucm, k_cards_analog, "HDMI-A-1", "", "", &p);
    CHECK(!p.restore && strstr(p.sink, "HDMI2__sink") != NULL && p.profile[0] == '\0',
          "plugged back, a sink: %s (%s)", p.sink, p.why);
    /* Plugged back, the card on its analog profile (restored when it was
     * unplugged): to HDMI again, the analog one recorded as before. */
    sys_linux_pw_plan(analog_only, k_cards_analog, "HDMI-A-1", "", "", &p);
    CHECK(!p.restore && p.sink[0] == '\0' && strcmp(p.card, card) == 0 && strcmp(p.profile, ours) == 0 &&
          strcmp(p.active, "output:analog-stereo+input:analog-stereo") == 0,
          "plugged back, no HDMI sink: card %s to %s from %s", p.card, p.profile, p.active);
    sys_linux_pw_plan(analog_only, "", "HDMI-A-1", "", "", &p);
    CHECK(p.sink[0] == '\0' && p.profile[0] == '\0' && strstr(p.why, "default") != NULL,
          "plugged back, no sink and no profile: the default (%s)", p.why);
    sys_linux_pw_plan(NULL, NULL, "HDMI-A-1", "", "", &p);
    CHECK(p.sink[0] == '\0' && p.profile[0] == '\0', "pactl gave nothing: the default");

    /* Family mruby's own streams among `pactl list sink-inputs`. */
    static const char k_inputs[] =
        "Sink Input #71\n"
        "\tDriver: PipeWire\n"
        "\tSink: 52\n"
        "\tProperties:\n"
        "\t\tapplication.name = \"fmruby-native\"\n"
        "\t\tapplication.process.id = \"4242\"\n"
        "\n"
        "Sink Input #75\n"
        "\tSink: 52\n"
        "\tProperties:\n"
        "\t\tapplication.name = \"Firefox\"\n"
        "\t\tapplication.process.id = \"5151\"\n"
        "\n"
        "Sink Input #80\n"
        "\tSink: 50\n"
        "\tProperties:\n"
        "\t\tapplication.process.id = \"4242\"\n";
    int ids[4] = { 0 };
    int n = sys_linux_pw_our_inputs(k_inputs, 4242, ids, 4);
    CHECK(n == 2 && ids[0] == 71 && ids[1] == 80, "ours: %d (%d %d)", n, ids[0], ids[1]);
    CHECK(sys_linux_pw_our_inputs(k_inputs, 424, ids, 4) == 0, "a pid that is a prefix of ours: none");
    CHECK(sys_linux_pw_our_inputs(k_inputs, 5151, ids, 1) == 1 && ids[0] == 75, "another program's");
    CHECK(sys_linux_pw_our_inputs("", 4242, ids, 4) == 0, "no streams");
}

static void test_fcitx(void)
{
    CHECK(linux_fcitx_judge(2, "mozc") == LINUX_FCITX_JAPANESE, "mozc active");
    CHECK(linux_fcitx_judge(1, "keyboard-us") == LINUX_FCITX_LETTERS, "keyboard-us inactive");
    CHECK(linux_fcitx_judge(2, "keyboard-jp") == LINUX_FCITX_LETTERS, "a layout is letters whatever the state");
    CHECK(linux_fcitx_judge(1, "anthy") == LINUX_FCITX_JAPANESE, "an engine as the only input method");
    CHECK(linux_fcitx_judge(2, "") == LINUX_FCITX_JAPANESE, "no name: active");
    CHECK(linux_fcitx_judge(1, NULL) == LINUX_FCITX_LETTERS, "no name: inactive");
    CHECK(linux_fcitx_judge(0, "") == LINUX_FCITX_NO_CONTEXT, "no input context");
}

int main(void)
{
    test_notices();
    test_wifi();
    test_bt();
    test_volume();
    test_sink_pick();
    test_profile_pick();
    test_follow_plan();
    test_fcitx();
    printf("native settings: %d/%d checks passed\n", g_count - g_fail, g_count);
    return g_fail == 0 ? 0 : 1;
}
