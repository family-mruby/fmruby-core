// Audio command dispatch for the Modern (P4) target. Parses the packed
// command bytes produced by the kernel (audio_handler.rb) and routes
// them to the local APU engine. Ported from fmruby-graphics-audio
// main/audio/audio_handler_esp32.c, plus LOAD_FMSQ_FILE support (reads
// the FMSQ blob from the local /flash LittleFS).

#include "audio_p4_internal.h"

#include "fmrb_attr.h"
#include "fmrb_log.h"

#include "apu_if.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const char *TAG = "audio_p4";

typedef struct {
    uint32_t music_id;
    uint8_t *data;
    uint32_t size;
} music_track_t;

// PSRAM: an id -> blob lookup table used by the audio command handler. The
// blobs themselves are separate allocations (apuemu_malloc).
FMRB_EXT_RAM_BSS_ATTR static music_track_t s_tracks[FMRB_MAX_MUSIC_TRACKS];
static int s_track_count = 0;

// Store an FMSQ blob into a slot keyed by music_id (PSRAM).
int audio_p4_store_track(uint32_t music_id, const uint8_t *data, uint32_t size) {
    int idx = -1;
    for (int i = 0; i < s_track_count; i++) {
        if (s_tracks[i].music_id == music_id) {
            idx = i;
            break;
        }
    }
    if (idx == -1) {
        if (s_track_count >= FMRB_MAX_MUSIC_TRACKS) {
            FMRB_LOGE(TAG, "Maximum music tracks reached");
            return -1;
        }
        idx = s_track_count++;
    } else if (s_tracks[idx].data) {
        apuemu_free(s_tracks[idx].data);
        s_tracks[idx].data = NULL;
    }

    s_tracks[idx].music_id = music_id;
    s_tracks[idx].size = size;
    s_tracks[idx].data = (uint8_t *)apuemu_malloc(size);
    if (!s_tracks[idx].data) {
        FMRB_LOGE(TAG, "Failed to allocate music data (%lu bytes)", (unsigned long)size);
        s_tracks[idx].size = 0;
        return -1;
    }
    memcpy(s_tracks[idx].data, data, size);

    FMRB_LOGI(TAG, "Loaded music track %lu (%lu bytes)",
              (unsigned long)music_id, (unsigned long)size);
    return 0;
}

int audio_p4_get_track(uint32_t music_id, const uint8_t **out_data, uint32_t *out_size) {
    for (int i = 0; i < s_track_count; i++) {
        if (s_tracks[i].music_id == music_id && s_tracks[i].data) {
            *out_data = s_tracks[i].data;
            *out_size = s_tracks[i].size;
            return 0;
        }
    }
    return -1;
}

static int process_play_command(const fmrb_audio_play_cmd_t *cmd, size_t total_size) {
    if (total_size < sizeof(fmrb_audio_play_cmd_t) + cmd->path_len) {
        FMRB_LOGE(TAG, "Play command too short");
        return -1;
    }

    char path[128];
    int len = cmd->path_len < sizeof(path) - 1 ? cmd->path_len : (int)sizeof(path) - 1;
    memcpy(path, cmd->path, len);
    path[len] = '\0';

    int track = 0;
    if (total_size > sizeof(fmrb_audio_play_cmd_t) + cmd->path_len) {
        track = (int)((uint8_t)cmd->path[cmd->path_len]);
    }

    return audio_p4_engine_nsf_play(path, track);
}

// Read an FMSQ file from the local filesystem into a track slot
/* Chunked slot load (FMRB_AUDIO_CMD_LOAD_BINARY_CHUNK).
 *
 * One assembly at a time: BASIC's PLAY streams a sequence that does not fit
 * the inline payload, then plays it. Chunks must arrive in order; anything
 * else discards the assembly so a lost chunk cannot corrupt a slot. */
static uint8_t *s_chunk_buf = NULL;
static uint32_t s_chunk_id = 0;
static uint16_t s_chunk_total = 0;
static uint16_t s_chunk_have = 0;

static void chunk_reset(void) {
    if (s_chunk_buf) {
        free(s_chunk_buf);
        s_chunk_buf = NULL;
    }
    s_chunk_total = 0;
    s_chunk_have = 0;
}

static int process_load_chunk(const fmrb_audio_load_chunk_cmd_t *cmd, size_t total_size) {
    if (total_size < sizeof(*cmd) + cmd->chunk_len) {
        FMRB_LOGE(TAG, "load_chunk: payload too short");
        chunk_reset();
        return -1;
    }
    if (cmd->total_size == 0 || cmd->total_size > FMRB_AUDIO_CHUNK_MAX_TOTAL ||
        cmd->chunk_len > FMRB_AUDIO_CHUNK_MAX_DATA) {
        FMRB_LOGE(TAG, "load_chunk: bad sizes (total=%u chunk=%u)",
                  (unsigned)cmd->total_size, (unsigned)cmd->chunk_len);
        chunk_reset();
        return -1;
    }

    if (cmd->offset == 0) {
        chunk_reset();
        s_chunk_buf = (uint8_t *)malloc(cmd->total_size);
        if (!s_chunk_buf) {
            FMRB_LOGE(TAG, "load_chunk: malloc %u failed", (unsigned)cmd->total_size);
            return -1;
        }
        s_chunk_id = cmd->music_id;
        s_chunk_total = cmd->total_size;
        s_chunk_have = 0;
    } else if (!s_chunk_buf || cmd->music_id != s_chunk_id ||
               cmd->total_size != s_chunk_total || cmd->offset != s_chunk_have) {
        FMRB_LOGE(TAG, "load_chunk: out of sequence (offset=%u have=%u)",
                  (unsigned)cmd->offset, (unsigned)s_chunk_have);
        chunk_reset();
        return -1;
    }

    if ((uint32_t)cmd->offset + cmd->chunk_len > s_chunk_total) {
        chunk_reset();
        return -1;
    }
    memcpy(s_chunk_buf + cmd->offset, (const uint8_t *)cmd + sizeof(*cmd), cmd->chunk_len);
    s_chunk_have = (uint16_t)(cmd->offset + cmd->chunk_len);

    if (s_chunk_have < s_chunk_total) {
        return 0;  /* more to come */
    }

    const int ret = audio_p4_store_track(s_chunk_id, s_chunk_buf, s_chunk_total);
    FMRB_LOGI(TAG, "load_chunk: slot %lu complete (%u bytes)",
              (unsigned long)s_chunk_id, (unsigned)s_chunk_total);
    chunk_reset();
    return ret;
}

static int process_load_fmsq_file(const fmrb_audio_load_fmsq_file_cmd_t *cmd, size_t total_size) {
    if (total_size < sizeof(fmrb_audio_load_fmsq_file_cmd_t) + cmd->path_len) {
        FMRB_LOGE(TAG, "load_fmsq_file command too short");
        return -1;
    }

    char full_path[256];
    int len = cmd->path_len < 128 ? cmd->path_len : 127;
    audio_p4_resolve_path(cmd->path, len, full_path, sizeof(full_path));

    FILE *fp = fopen(full_path, "rb");
    if (!fp) {
        FMRB_LOGE(TAG, "load_fmsq_file: cannot open %s", full_path);
        return -1;
    }
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize <= 0 || fsize > 256 * 1024) {
        FMRB_LOGE(TAG, "load_fmsq_file: invalid size %ld for %s", fsize, full_path);
        fclose(fp);
        return -1;
    }

    uint8_t *buf = (uint8_t *)apuemu_malloc((uint32_t)fsize);
    if (!buf) {
        FMRB_LOGE(TAG, "load_fmsq_file: malloc failed (%ld bytes)", fsize);
        fclose(fp);
        return -1;
    }
    size_t rd = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);
    if (rd != (size_t)fsize) {
        FMRB_LOGE(TAG, "load_fmsq_file: short read %zu/%ld", rd, fsize);
        apuemu_free(buf);
        return -1;
    }

    int ret = audio_p4_store_track(cmd->music_id, buf, (uint32_t)fsize);
    apuemu_free(buf);
    if (ret == 0) {
        FMRB_LOGI(TAG, "load_fmsq_file: %s -> slot %lu",
                  full_path, (unsigned long)cmd->music_id);
    }
    return ret;
}

// ---- Output settings (doc/reference/audio_output.md) ----

uint32_t audio_p4_gain_q16(int16_t db_x10) {
    if (db_x10 >= 0) return 65536;
    return (uint32_t)(65536.0f * powf(10.0f, (float)db_x10 / 200.0f) + 0.5f);
}

// Mute and volume, as the core sent them. Silence goes in at the output stage
// (the frame loop writes zeros), and the level is the codec's own volume on
// the device -- a hardware attenuator keeps quiet settings clean -- or a
// software gain in the browser. Runs in the display task, like every command,
// which is where codec I2C belongs.
static void apply_output(const fmrb_audio_output_cmd_t *cmd) {
    bool silent = cmd->muted || cmd->volume == 0;
#if defined(FMRB_HW_MODERN)
    audio_p4_out_set(silent, 0);
    // Muting the codec too, so the speaker is quiet for certain; the level is
    // set either way, so unmuting comes back at the volume asked for.
    audio_p4_hw_set_out_db(cmd->level_db_x10 / 10.0f);
    audio_p4_hw_set_out_mute(silent);
#else
    audio_p4_out_set(silent, audio_p4_gain_q16(cmd->level_db_x10));
#endif
    FMRB_LOGI(TAG, "output: volume %u, %d.%d dB%s", cmd->volume,
              cmd->level_db_x10 / 10, abs(cmd->level_db_x10 % 10),
              cmd->muted ? ", muted" : "");
}

size_t audio_p4_nsf_status(uint8_t *out, size_t out_size) {
    fmrb_audio_nsf_status_t st;
    if (!out || out_size < sizeof(st)) return 0;
    audio_p4_engine_nsf_status(&st);
    memcpy(out, &st, sizeof(st));
    return sizeof(st);
}

int audio_p4_process_command(const uint8_t *data, size_t size) {
    if (!data || size == 0) {
        return -1;
    }

    uint8_t cmd_type = data[0];

    switch (cmd_type) {
        case FMRB_AUDIO_CMD_LOAD_BINARY:
            if (size >= sizeof(fmrb_audio_load_cmd_t)) {
                const fmrb_audio_load_cmd_t *cmd = (const fmrb_audio_load_cmd_t *)data;
                if (size >= sizeof(fmrb_audio_load_cmd_t) + cmd->data_size) {
                    return audio_p4_store_track(cmd->music_id,
                                                data + sizeof(fmrb_audio_load_cmd_t),
                                                cmd->data_size);
                }
            }
            break;

        case FMRB_AUDIO_CMD_LOAD_BINARY_CHUNK:
            if (size >= sizeof(fmrb_audio_load_chunk_cmd_t)) {
                return process_load_chunk((const fmrb_audio_load_chunk_cmd_t *)data, size);
            }
            break;

        case FMRB_AUDIO_CMD_PLAY:
            if (size >= sizeof(fmrb_audio_play_cmd_t)) {
                return process_play_command((const fmrb_audio_play_cmd_t *)data, size);
            }
            break;

        case FMRB_AUDIO_CMD_STOP:
            audio_p4_engine_stop_all();
            return 0;

        case FMRB_AUDIO_CMD_PAUSE:
        case FMRB_AUDIO_CMD_RESUME:
            audio_p4_engine_hold_main(cmd_type == FMRB_AUDIO_CMD_PAUSE);
            return 0;

        case FMRB_AUDIO_CMD_SET_VOLUME:
            // The level belongs to SET_OUTPUT now (doc/reference/audio_output.md); a bare
            // volume from elsewhere would undo the user's setting.
            return 0;

        case FMRB_AUDIO_CMD_SET_OUTPUT:
            if (size >= sizeof(fmrb_audio_output_cmd_t)) {
                fmrb_audio_output_cmd_t cmd;
                memcpy(&cmd, data, sizeof(cmd));
                apply_output(&cmd);
                return 0;
            }
            break;

        case FMRB_AUDIO_CMD_SET_MAIN_VOLUME:
            if (size >= sizeof(fmrb_audio_main_volume_cmd_t)) {
                const fmrb_audio_main_volume_cmd_t *cmd =
                    (const fmrb_audio_main_volume_cmd_t *)data;
                audio_p4_main_volume_set(cmd->percent);
                FMRB_LOGI(TAG, "main volume: %u%%", cmd->percent > 100 ? 100 : cmd->percent);
                return 0;
            }
            break;

        case FMRB_AUDIO_CMD_PLAY_SLOT:
            // The trailing instance byte is optional on the wire: a payload
            // that stops after music_id is an older sender and means MAIN.
            if (size >= FMRB_AUDIO_PLAY_SLOT_CMD_LEGACY_SIZE) {
                const fmrb_audio_play_slot_cmd_t *cmd = (const fmrb_audio_play_slot_cmd_t *)data;
                uint8_t instance =
                    (size >= sizeof(fmrb_audio_play_slot_cmd_t)) ? cmd->instance : 0;
                return audio_p4_engine_fmsq_play_slot(cmd->music_id, instance);
            }
            break;

        case FMRB_AUDIO_CMD_NOTE_ON:
            if (size >= sizeof(fmrb_audio_note_on_cmd_t)) {
                const fmrb_audio_note_on_cmd_t *cmd = (const fmrb_audio_note_on_cmd_t *)data;
                return audio_p4_engine_note_on(cmd->channel, cmd->freq, cmd->volume,
                                               cmd->duty, cmd->sweep);
            }
            break;

        case FMRB_AUDIO_CMD_NOTE_OFF:
            if (size >= sizeof(fmrb_audio_note_off_cmd_t)) {
                const fmrb_audio_note_off_cmd_t *cmd = (const fmrb_audio_note_off_cmd_t *)data;
                return audio_p4_engine_note_off(cmd->channel);
            }
            break;

        case FMRB_AUDIO_CMD_PLAY_WAV:
            if (size >= sizeof(fmrb_audio_play_wav_cmd_t)) {
                const fmrb_audio_play_wav_cmd_t *cmd =
                    (const fmrb_audio_play_wav_cmd_t *)data;
                if (size >= sizeof(*cmd) + cmd->path_len) {
                    char path[128];
                    int len = cmd->path_len < sizeof(path) - 1
                                  ? cmd->path_len : (int)sizeof(path) - 1;
                    memcpy(path, cmd->path, len);
                    path[len] = '\0';
                    return audio_p4_engine_play_wav(path);
                }
            }
            break;

        case FMRB_AUDIO_CMD_STOP_WAV:
            audio_p4_engine_stop_wav();
            return 0;

        case FMRB_AUDIO_CMD_LOAD_FMSQ_FILE:
            if (size >= sizeof(fmrb_audio_load_fmsq_file_cmd_t)) {
                return process_load_fmsq_file(
                    (const fmrb_audio_load_fmsq_file_cmd_t *)data, size);
            }
            break;

        default:
            FMRB_LOGE(TAG, "Unknown audio command: 0x%02x", cmd_type);
            return -1;
    }

    FMRB_LOGE(TAG, "Invalid command size for audio type 0x%02x", cmd_type);
    return -1;
}
