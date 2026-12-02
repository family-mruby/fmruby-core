/*
 * sys_linux.h - the native program's Linux OS services (doc/linux_native,
 * L6): the table (platform_sys_linux.c) and the ALSA mixer behind its volume
 * (sys_linux_mixer.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Install the Linux table (fmrb_platform_sys_install). main_native.c, for
 * system.services = "linux", after the audio output is open. */
void sys_linux_install(void);

/* Open the mixer element the machine names (audio.mixer: "auto", "none" or
 * an element name) on the card of audio.device. Only for the ALSA output;
 * false (and the reason in why) when there is none to open -- the internal
 * volume then stays in charge. */
bool sys_linux_mixer_open(const char *device, const char *element, char *why, size_t cap);
void sys_linux_mixer_close(void);
/* "Master on default", or "none". */
const char *sys_linux_mixer_name(void);

/* The volume as internal steps 0..max_step and the mute; false without a
 * mixer. */
bool sys_linux_mixer_get(int *step, bool *muted, int max_step);
bool sys_linux_mixer_set(int step, int max_step);
bool sys_linux_mixer_mute(bool on);

/* The desktop's sound server (sys_linux_pw.c, L14): PipeWire's wpctl,
 * else PulseAudio's pactl, on the default output, on the PC's machines
 * (system.settings). open runs the tool once to see that one answers (at
 * start, before the kernel: at most a few seconds when the server hangs)
 * and starts the thread that runs it from then on; false (and the reason)
 * when none answers. Then get answers from the last value known, and set
 * and mute take effect in it at once and in the server shortly after. */
bool sys_linux_pw_open(char *why, size_t cap);
bool sys_linux_pw_active(void);
const char *sys_linux_pw_name(void);
bool sys_linux_pw_get(int *step, bool *muted, int max_step);
bool sys_linux_pw_set(int step, int max_step);
bool sys_linux_pw_mute(bool on);
/* The pure parts, for the host tests. */
bool sys_linux_pw_parse_wpctl(const char *out, double *volume, bool *muted);
bool sys_linux_pw_parse_pactl_volume(const char *out, int *percent);
bool sys_linux_pw_parse_pactl_mute(const char *out, bool *muted);
int sys_linux_pw_step(double volume, int max_step);
/* audio.output (native_machine.h): the sink for want ("display", or a
 * sink's name) when the picture is on output (a DRM connector's name,
 * "HDMI-A-1"; NULL or "" none), from `pactl list sinks`; true with its name
 * in sink and what it is in why, else false and the reason. choose runs
 * pactl and, when one is found, makes it the sink the volume moves (call
 * it before sys_linux_pw_open); pick is the pure part over pactl's text. */
bool sys_linux_pw_choose_sink(const char *want, const char *output, char *sink, size_t cap, char *why, size_t why_cap);
bool sys_linux_pw_pick_sink(const char *list, const char *want, const char *output, char *sink, size_t cap,
                            char *why, size_t why_cap);
/* With "display" and no such sink (the card's profile is the analog one,
 * which leaves the HDMI sinks out), choose first switches a card to an
 * HDMI profile from `pactl list cards` (pick_profile, the pure part):
 * available, the connector's number (HDMI-A-1 hdmi-stereo, HDMI-A-n
 * hdmi-stereo-extra(n-1)), the card's input kept, stereo over surround,
 * then the card's priority; true with the card, the profile and the
 * active one. restore_profile puts the old profile back at a clean exit,
 * when the card still has ours (nothing when choose switched none). */
bool sys_linux_pw_pick_profile(const char *cards, const char *output, char *card, size_t card_cap, char *profile,
                               size_t profile_cap, char *active, size_t active_cap);
void sys_linux_pw_restore_profile(void);
/* audio.output "display" while running: the picture moved to output (the
 * HDMI monitor unplugged, the panel the main output now; or plugged back).
 * On a thread of its own (pactl takes a moment): the sink for the new
 * output (sys_linux_pw_plan), the card switched back to the profile it had
 * before (when we switched it and it is still ours) or to HDMI, Family
 * mruby's own streams moved there (pactl move-sink-input), the volume keys
 * on it; one line says what. first is the output the start chose for.
 * follow_env hands the main thread the new PULSE_SINK ("" none) once, for
 * the programs started after. */
void sys_linux_pw_follow(const char *first, const char *output);
bool sys_linux_pw_follow_env(char *sink, size_t cap);
/* The pure part: what to do for output, from `pactl list sinks` and
 * `pactl list cards`, the card switched before and the profile we gave it
 * ("" none). A digital output: its sink, or (none) a card to switch to
 * an HDMI profile, or the default sink. Not digital (the panel): the
 * default sink, restore when the switched card still has our profile. */
typedef struct {
    bool restore;            /* put the switched card back to its old profile first */
    char card[128];          /* switch this card... */
    char profile[128];       /* ...to this profile ("" no switch) */
    char active[128];        /* ...whose profile is this now */
    char sink[128];          /* the sink ("" the default; after a switch, picked again) */
    char why[640];
} sys_linux_pw_plan_t;
void sys_linux_pw_plan(const char *sinks, const char *cards, const char *output, const char *switched_card,
                       const char *switched_profile, sys_linux_pw_plan_t *p);
/* The sink inputs of `pactl list sink-inputs` whose
 * application.process.id is pid, into ids (at most max); the count. */
int sys_linux_pw_our_inputs(const char *list, long pid, int *ids, int max);

/* The PC's settings and notices (L14), from main_native.c after install:
 * start the Wi-Fi and Bluetooth threads (they connect when first asked),
 * serve the notifications, and post the session's "restarted" notice when
 * FMRB_SESSION_RESTARTED says how the last run ended. */
void sys_linux_settings_start(void);

#ifdef __cplusplus
}
#endif
