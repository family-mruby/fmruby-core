/*
 * audio_sdl.c - the SDL audio device as a sink (native_backends.h), and the
 * sink that plays nothing.
 *
 * SDL's audio thread calls back for samples and takes them from the ring
 * (native_audio.h); SDL converts the APU's 15720 Hz to the device's rate.
 * Headless runs use SDL_AUDIODRIVER=disk (tools/fmrb_native.rb). As in L1, a
 * machine without a working SDL audio device runs silent with a warning
 * rather than not at all: this is the development sink, used on PCs whose
 * sound setup is not the point.
 */

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>

#include "native_audio.h"
#include "native_backends.h"

static SDL_AudioDeviceID s_audio = 0;

static void audio_callback(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    native_audio_read((int16_t *)stream, len / (int)sizeof(int16_t));
}

static bool sdl_audio_open(const native_machine_t *m, char *why, size_t why_len)
{
    (void)why;
    (void)why_len;
    /* audio.output is set: SDL's PulseAudio driver, to the sink it chose
     * (main_native.c sets PULSE_SINK; PipeWire's own driver would not read
     * it, pipewire-pulse serves the PulseAudio one) or the default one, a
     * stream the sound server can move when the picture moves to another
     * output ("display", sys_linux_pw_follow). Else SDL's choice. */
    const char *forced = getenv("SDL_AUDIODRIVER");
    bool pulse = m->audio.output[0] != '\0' && (forced == NULL || forced[0] == '\0');
    int rc = -1;
    if (pulse) {
        setenv("SDL_AUDIODRIVER", "pulseaudio", 1);
        rc = SDL_InitSubSystem(SDL_INIT_AUDIO);
        unsetenv("SDL_AUDIODRIVER");
        if (rc != 0) fprintf(stderr, "native: audio: no PulseAudio driver (%s); the sink chosen is not used\n", SDL_GetError());
    }
    if (rc != 0) rc = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (rc != 0) {
        fprintf(stderr, "native: no audio (%s); running silent\n", SDL_GetError());
        return true;
    }
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = NATIVE_AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    /* No allowed changes: SDL converts the APU's rate to the device's. */
    s_audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (s_audio == 0) {
        fprintf(stderr, "native: cannot open audio (%s); running silent\n", SDL_GetError());
        return true;
    }
    SDL_PauseAudioDevice(s_audio, 0);
    fprintf(stderr, "native: audio on '%s' (%d Hz from %d Hz)\n",
            SDL_GetCurrentAudioDriver(), have.freq, NATIVE_AUDIO_RATE);
    return true;
}

static void sdl_audio_close(void)
{
    if (s_audio != 0) SDL_CloseAudioDevice(s_audio);
    s_audio = 0;
}

const native_audio_sink_t native_audio_sdl = {
    .name  = "sdl",
    .open  = sdl_audio_open,
    .close = sdl_audio_close,
};

/* ---- none: the ring fills and wraps; the APU never waits for it -------- */

static bool none_open(const native_machine_t *m, char *why, size_t why_len)
{
    (void)m;
    (void)why;
    (void)why_len;
    fprintf(stderr, "native: audio none (silent)\n");
    return true;
}

static void none_close(void)
{
}

const native_audio_sink_t native_audio_none = {
    .name  = "none",
    .open  = none_open,
    .close = none_close,
};
