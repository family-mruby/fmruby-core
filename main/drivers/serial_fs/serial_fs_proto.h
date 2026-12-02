#pragma once

// Files over the serial console (doc/archive/serial_fs/plan.md): the line protocol,
// without the port. Pure C over libc's file calls and the file HAL's path
// resolution, so the host tests run it as it is (test/serial_fs/); the board's
// side (serial_fs_esp32.c) feeds it the bytes from the console UART and gives
// it the five port functions below.
//
// Every line of ours starts with "@f" / "@F", so the log lines that share the
// wire are told apart and skipped by the PC. A command line and a status line
// end in " #<crc32 of the text before it>"; a data line carries base64 and is
// covered by the CRC32 of the whole payload in the status line that follows
// it. A line spoiled by a log line written over it fails its check and the PC
// asks again; every command is safe to repeat.
//
//   PC    @fs <seq> <cmd> [args] #<crc>        a command
//   PC    @fd <base64>                         data of a write
//   board @FD <seq> <base64>                   data of an answer (list, read)
//   board @FS <seq> OK|ERR [fields] #<crc>     the answer
//
// Serial is the owner's line: whoever is plugged in reads and writes every
// file, the WiFi password and the keys included. The WiFi and BLE paths keep
// their own rules (doc/remote_guard); nothing here changes them.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SERIAL_FS_VERSION     1
#define SERIAL_FS_LINE_MAX    1100   /* one line in; a data line holds 768 bytes of base64 */
#define SERIAL_FS_OUT_MAX     800    /* one line out */
#define SERIAL_FS_DATA_RAW    512    /* bytes per data line out */
#define SERIAL_FS_CHUNK_MAX   8192   /* the largest write */
#define SERIAL_FS_CHUNK_USB   2048   /* the write a USB line asks for: its base64 fits the 4 KB receive ring */
#define SERIAL_FS_READ_MAX    65536  /* the largest read */
#define SERIAL_FS_PATH_MAX    256
#define SERIAL_FS_RPATH_MAX   300
#define SERIAL_FS_IDLE_MS     15000  /* a session with no command for this long ends */
#define SERIAL_FS_BAUD_TRY_MS 2500   /* a new speed nobody uses for this long is undone */
#define SERIAL_FS_BAUD_IDLE_MS 5000  /* a faster speed with no command for this long goes back to the start's */

/* Why a session ended, and what the port may want to log. */
enum {
    SERIAL_FS_END_NONE = 0,
    SERIAL_FS_END_BYE,
    SERIAL_FS_END_REBOOT,
    SERIAL_FS_END_IDLE,
};

/** The session's state. Big (about 11 KB): the caller puts it in PSRAM. */
typedef struct {
    char line[SERIAL_FS_LINE_MAX];
    size_t line_len;
    bool line_over;                 /* the line ran past line[]; dropped at its end */
    char out[SERIAL_FS_OUT_MAX];
    uint8_t io[SERIAL_FS_DATA_RAW];
    size_t io_len;
    uint32_t pay_crc;
    uint32_t pay_len;
    uint32_t seq;                   /* of the answer being written */
    char vpath[SERIAL_FS_PATH_MAX];
    char rpath[SERIAL_FS_RPATH_MAX];
    /* The write in progress: wopen, then write chunks, then wclose. */
    FILE *wf;
    char wpath[SERIAL_FS_RPATH_MAX];
    uint32_t wsize;
    /* The chunk being received after a write command. */
    uint8_t chunk[SERIAL_FS_CHUNK_MAX];
    bool collecting;
    uint32_t c_seq, c_off, c_len, c_crc, c_got;
    uint32_t c_ms;
    /* Speeds. */
    uint32_t baud;
    uint32_t baud_start;            /* the console's own speed */
    uint32_t baud_old;
    uint32_t baud_backs;            /* times the speed went back for lack of commands (the port logs it) */
    uint32_t baud_deadline;         /* 0: the speed is settled */
    uint32_t last_ms;
    bool end;                       /* bye, reboot, or idle */
    int end_why;                    /* SERIAL_FS_END_* */
    bool reboot;                    /* reboot asked: the port restarts after the session */
} serial_fs_t;

/* ---- what the port provides ---- */

/** Write one whole line (with its newline) so no log line lands inside it. */
void serial_fs_port_write(const char *s, size_t n);
/** Whether the line has a speed to change (a UART; not USB-Serial-JTAG). */
bool serial_fs_port_has_baud(void);
/** Change the line's speed once what was written has gone out. */
bool serial_fs_port_set_baud(uint32_t baud);
/** " board=<name> host=fmruby-<mac 3 bytes> fw=<version> line=uart|usb" for hello. */
size_t serial_fs_port_ident(char *out, size_t cap);
/** MD5 of an open file read to its end through buf; returns its size. */
uint32_t serial_fs_port_md5(FILE *f, uint8_t *buf, size_t cap, uint8_t out[16]);

/* ---- the protocol ---- */

/** Start a session at the line's current speed (0: a line without one, USB). */
void serial_fs_init(serial_fs_t *s, uint32_t baud, uint32_t now_ms);
/** Bytes from the line. */
void serial_fs_feed(serial_fs_t *s, const uint8_t *data, size_t n, uint32_t now_ms);
/** One whole line (without its newline). */
void serial_fs_line(serial_fs_t *s, char *line, uint32_t now_ms);
/** Time passing: undoes an unconfirmed speed, goes back to the start's speed after a silence, ends an idle session. */
void serial_fs_tick(serial_fs_t *s, uint32_t now_ms);
/** Close what the session left open (a write not finished is dropped). */
void serial_fs_finish(serial_fs_t *s);

/** True when line (without its newline) is a well-formed hello: it starts a session. */
bool serial_fs_is_hello(const char *line);

/** CRC-32 as zlib computes it (crc 0 to start). */
uint32_t serial_fs_crc32(uint32_t crc, const void *data, size_t n);

#ifdef __cplusplus
}
#endif
