#ifndef PICOVGA_STORAGE_H
#define PICOVGA_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

enum { STORAGE_MAX_PAYLOAD = 130 };
enum storage_op {
    ST_ACK, ST_CURSOR, ST_NEXT, ST_META,
    ST_PROBE = 0x10, ST_CLAIM_RAW, ST_RELEASE_RAW, ST_RAW_READ, ST_RAW_WRITE,
    ST_BEGIN = 0x18, ST_UPLOAD,
    ST_MOUNT = 0x20, ST_UNMOUNT, ST_OPEN_READ, ST_CREATE, ST_APPEND, ST_READ,
    ST_WRITE, ST_SEEK, ST_SYNC, ST_CLOSE, ST_STAT, ST_DIR_OPEN, ST_DIR_NEXT, ST_DIR_END,
    ST_REMOVE, ST_RENAME, ST_MKDIR, ST_RMDIR
};
enum storage_phase { ST_IDLE, ST_BUSY, ST_DONE, ST_ERROR };
enum storage_owner { ST_NONE, ST_RAW, ST_FILE };
enum storage_error {
    ST_OK, ST_BAD_PACKET, ST_WRONG_OWNER, ST_RANGE, ST_INCOMPLETE, ST_BAD_PATH,
    ST_HANDLE, ST_IO, ST_FILESYSTEM, ST_UNSUPPORTED, ST_FULL, ST_SHORT_WRITE, ST_IS_DIRECTORY
};

void storage_init(void);
void storage_reset(void);
void storage_command(uint8_t op, const uint8_t *payload, unsigned n);
bool storage_poll(void); /* True when a current-generation result is published. */
uint8_t storage_response(uint8_t bank);
bool storage_cancelled(void);

#endif
