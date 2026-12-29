#include "core/storage.h"
#include "hardware/sd_spi.h"
#include "hardware/sync.h"
#include "ff.h"
#include <string.h>
#if PICO_ON_DEVICE
#include "pico/platform.h"
#define IRQ_FN(name) __not_in_flash_func(name)
#else
#define IRQ_FN(name) name
#endif

enum { SECTOR = 512, PATH_MAX_BYTES = 96 };
typedef struct { uint8_t op, n, p[STORAGE_MAX_PAYLOAD + 1]; } Request;
typedef struct {
    uint16_t length, count;
    uint8_t flags, fr, sd;
} Result;

/* IRQ and worker are on the SAME core. Worker swaps producer slots with
 * interrupts masked, never copying the packet or touching the card there. */
static Request slots[2];
static volatile uint8_t producer, phase, owner_view, error_view, data_view, rejected;
static volatile bool queued, cleanup;
static volatile uint32_t generation;
static uint32_t executing;
static uint16_t cursor;
static Result result;

/* Only worker touches these, except the IRQ reads block/result while terminal. */
static uint8_t block[SECTOR], coverage[SECTOR / 8], owner;
static bool uploading, file_open, dir_open, writable, append_only;
static FATFS fs;
static FIL file;
static DIR dir;
extern uint8_t storage_disk_error;

static unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }
static void put32(uint8_t *p, uint32_t x)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(x >> (8 * i));
}

void IRQ_FN(storage_reset)(void)
{
    uint32_t irq = save_and_disable_interrupts();
    ++generation;
    cleanup = true;
    queued = false;
    phase = ST_IDLE;
    owner_view = error_view = data_view = rejected = 0;
    restore_interrupts(irq);
}

void storage_init(void) { storage_reset(); }
bool storage_cancelled(void) { return executing != generation; }

uint8_t IRQ_FN(storage_response)(uint8_t bank)
{
    if (bank == 4) return (uint8_t)(phase | owner_view << 2 | rejected);
    if (bank == 5) return error_view;
    return bank == 6 ? data_view : 0;
}

static uint8_t IRQ_FN(meta)(unsigned index)
{
    switch (index) {
    case 0: return (uint8_t)result.length;
    case 1: return (uint8_t)(result.length >> 8);
    case 2: return (uint8_t)result.count;
    case 3: return (uint8_t)(result.count >> 8);
    case 4: return result.flags;
    case 5: return result.fr;
    default: return result.sd;
    }
}

void IRQ_FN(storage_command)(uint8_t op, const uint8_t *p, unsigned n)
{
    if (phase == ST_DONE || phase == ST_ERROR) {
        if (op == ST_ACK && n == 0) {
            phase = ST_IDLE;
            rejected = data_view = error_view = 0;
        } else if (op == ST_META && n == 1 && p && p[0] <= 6) {
            data_view = meta(p[0]);
        } else if (op == ST_CURSOR && n == 2 && p && le16(p) < result.length) {
            cursor = (uint16_t)le16(p);
            data_view = block[cursor];
        } else if (op == ST_NEXT && n == 0 && cursor + 1 < result.length) {
            data_view = block[++cursor];
        } else {
            rejected = 0x80;
        }
        return;
    }
    if (phase != ST_IDLE) {
        rejected = 0x80;
        return;
    }
    Request *q = &slots[producer];
    q->op = op;
    q->n = n <= STORAGE_MAX_PAYLOAD && (!n || p) ? (uint8_t)n : 255;
    if (q->n && q->n <= STORAGE_MAX_PAYLOAD) memcpy(q->p, p, n);
    queued = true;
    phase = ST_BUSY;
}

static void abandon(void)
{
    /* No flush on reset/removal: never apply old cache to replacement media. */
    f_mount(NULL, "", 0);
    sd_forget();
    owner = ST_NONE;
    uploading = file_open = dir_open = writable = append_only = false;
}

static uint8_t sd_result(uint8_t code)
{
    if (!code) return ST_OK;
    result.sd = code;
    return ST_IO;
}

static uint8_t fat_result(FRESULT code)
{
    result.fr = (uint8_t)code;
    if (storage_disk_error) return sd_result(storage_disk_error);
    if (code == FR_DISK_ERR || code == FR_NOT_READY || code == FR_INT_ERR) return ST_IO;
    return code == FR_OK ? ST_OK : ST_FILESYSTEM;
}

static uint8_t close_file(void)
{
    uint8_t e = fat_result(f_sync(&file));
    if (!e) e = fat_result(f_close(&file));
    if (!e) file_open = false;
    return e;
}

static bool path_bytes_valid(const uint8_t *p, unsigned n, bool root)
{
    if (!n || n > PATH_MAX_BYTES || p[0] != '/') return false;
    if (n == 1) return root;
    unsigned base = 0, ext = 0;
    bool dotted = false;
    for (unsigned i = 1; i < n; ++i) {
        uint8_t c = p[i];
        if (c == '/') {
            if (!base || (dotted && !ext)) return false;
            base = ext = 0;
            dotted = false;
        } else if (c == '.') {
            if (!base || dotted) return false;
            dotted = true;
        } else {
            if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
                !(c >= '0' && c <= '9') && !(c && strchr("_-$~!#%&'()@^`{}", c))) return false;
            if (dotted ? ++ext > 3 : ++base > 12) return false;
        }
    }
    return base && (!dotted || ext);
}

static bool path_valid(Request *q)
{
    if (!path_bytes_valid(q->p, q->n, q->op == ST_DIR_OPEN)) return false;
    q->p[q->n] = 0;
    return true;
}

static bool covered(unsigned n)
{
    if (!uploading) return false;
    for (unsigned i = 0; i < n; ++i)
        if (!(coverage[i >> 3] & (1u << (i & 7)))) return false;
    return true;
}

static bool portable_name(const char *name)
{
    Request q = {0};
    size_t n = strlen(name);
    if (!n || n > 16) return false;
    q.n = (uint8_t)(n+1);
    q.p[0] = '/';
    memcpy(q.p+1, name, n);
    return path_valid(&q);
}

static void entry(const FILINFO *info)
{
    block[0] = info->fattrib;
    put32(block + 1, info->fsize);
    const char *name = portable_name(info->fname) ? info->fname : info->altname;
    // Out-of-contract VFAT names are returned by short alias, never truncated.
    if (!name[0]) name = info->fname; // SFN-only entry
    unsigned i = 0;
    while (name[i]) {
        block[5 + i] = (uint8_t)name[i];
        ++i;
    }
    result.length = (uint16_t)(5 + i);
}

static uint8_t execute(Request *q)
{
    const unsigned n = q->n;
    uint8_t *p = q->p;
    uint8_t e;
    if (n > STORAGE_MAX_PAYLOAD) return ST_BAD_PACKET;
    switch (q->op) {
    case ST_PROBE: case ST_CLAIM_RAW: case ST_MOUNT:
        if (n) return ST_BAD_PACKET;
        if (owner != ST_NONE) return ST_WRONG_OWNER;
        if ((e = sd_result(sd_probe())) != 0) return e;
        if (q->op == ST_MOUNT) {
            e = fat_result(f_mount(&fs, "", 1));
            if (!e && fs.fs_type != FS_FAT16 && fs.fs_type != FS_FAT32) e = ST_UNSUPPORTED;
            if (e) { abandon(); return e; }
            owner = ST_FILE;
        } else if (q->op == ST_CLAIM_RAW) owner = ST_RAW;
        put32(block, sd_sector_count());
        result.length = 4;
        return ST_OK;
    case ST_RELEASE_RAW:
        if (n) return ST_BAD_PACKET;
        if (owner != ST_RAW) return ST_WRONG_OWNER;
        if ((e = sd_result(sd_sync())) != 0) return e;
        abandon();
        return ST_OK;
    case ST_RAW_READ: case ST_RAW_WRITE: {
        if (n != 4) return ST_BAD_PACKET;
        if (owner != ST_RAW) return ST_WRONG_OWNER;
        uint32_t lba = le32(p);
        if (lba >= sd_sector_count()) return ST_RANGE;
        if (q->op == ST_RAW_WRITE) {
            if (!covered(SECTOR)) return ST_INCOMPLETE;
            uploading = false;
            e = sd_result(sd_write_sector(lba, block));
        } else {
            uploading = false;
            e = sd_result(sd_read_sector(lba, block));
            if (!e) result.length = SECTOR;
        }
        if (!e) result.count = SECTOR;
        return e;
    }
    case ST_BEGIN:
        if (n) return ST_BAD_PACKET;
        if (owner == ST_NONE) return ST_WRONG_OWNER;
        memset(coverage, 0, sizeof coverage);
        uploading = true;
        return ST_OK;
    case ST_UPLOAD: {
        if (n < 3) return ST_BAD_PACKET;
        if (owner == ST_NONE) return ST_WRONG_OWNER;
        if (!uploading) return ST_INCOMPLETE;
        unsigned i = le16(p), len = n - 2;
        if (i > SECTOR - len) return ST_RANGE;
        memcpy(block + i, p + 2, len);
        for (unsigned end = i + len; i < end; ++i) coverage[i >> 3] |= (uint8_t)(1u << (i & 7));
        return ST_OK;
    }
    default: break;
    }
    if (q->op < ST_UNMOUNT || q->op > ST_RMDIR) return ST_BAD_PACKET;
    if (owner != ST_FILE) return ST_WRONG_OWNER;
    switch (q->op) {
    case ST_OPEN_READ: case ST_CREATE: case ST_APPEND: case ST_STAT: case ST_DIR_OPEN:
    case ST_REMOVE: case ST_MKDIR: case ST_RMDIR:
        if (!path_valid(q)) return ST_BAD_PATH;
        break;
    case ST_RENAME:
        break; /* Two validated paths separated by one NUL. */
    case ST_READ: case ST_WRITE:
        if (n != 2) return ST_BAD_PACKET;
        if (!le16(p) || le16(p) > SECTOR) return ST_RANGE;
        break;
    case ST_SEEK:
        if (n != 4) return ST_BAD_PACKET;
        break;
    default:
        if (n) return ST_BAD_PACKET;
        break;
    }
    FILINFO info;
    switch (q->op) {
    case ST_UNMOUNT:
        if (file_open && (e = close_file()) != 0) return e;
        if (dir_open && (e = fat_result(f_closedir(&dir))) != 0) return e;
        dir_open = false;
        if ((e = sd_result(sd_sync())) != 0) return e;
        abandon();
        return ST_OK;
    case ST_OPEN_READ: case ST_CREATE: case ST_APPEND: {
        if (file_open) return ST_HANDLE;
        BYTE mode = q->op == ST_OPEN_READ ? FA_READ :
            FA_WRITE | (q->op == ST_CREATE ? FA_CREATE_NEW : FA_OPEN_APPEND);
        e = fat_result(f_open(&file, (char *)p, mode));
        if (!e) {
            file_open = true;
            writable = q->op != ST_OPEN_READ;
            append_only = q->op == ST_APPEND;
            uploading = false;
        }
        return e;
    }
    case ST_STAT:
        if ((e = fat_result(f_stat((char *)p, &info))) != 0) return e;
        uploading = false;
        entry(&info);
        return ST_OK;
    case ST_REMOVE:
        if (file_open || dir_open) return ST_HANDLE;
        if ((e = fat_result(f_stat((char *)p, &info))) != 0) return e;
        if (info.fattrib & AM_DIR) return ST_IS_DIRECTORY;
        uploading = false;
        return fat_result(f_unlink((char *)p));
    case ST_MKDIR:
        if (file_open || dir_open) return ST_HANDLE;
        uploading = false;
        return fat_result(f_mkdir((char *)p));
    case ST_RMDIR:
        if (file_open || dir_open) return ST_HANDLE;
        if ((e = fat_result(f_stat((char *)p, &info))) != 0) return e;
        if (!(info.fattrib & AM_DIR)) return ST_BAD_PATH;
        uploading = false;
        return fat_result(f_unlink((char *)p)); /* FatFs refuses nonempty directories. */
    case ST_RENAME: {
        if (file_open || dir_open) return ST_HANDLE;
        const uint8_t *sep = memchr(p, 0, n);
        if (!sep) return ST_BAD_PATH;
        unsigned old_len = (unsigned)(sep - p), new_len = n - old_len - 1;
        if (!path_bytes_valid(p, old_len, false) ||
            !path_bytes_valid(sep + 1, new_len, false)) return ST_BAD_PATH;
        q->p[n] = 0;
        if ((e = fat_result(f_stat((char *)p, &info))) != 0) return e;
        if (info.fattrib & AM_DIR) return ST_IS_DIRECTORY;
        if (info.fattrib & AM_RDO) return fat_result(FR_DENIED);
        FRESULT dst = f_stat((char *)sep + 1, &info);
        if (dst == FR_OK) return fat_result(FR_EXIST);
        if (dst != FR_NO_FILE) return fat_result(dst);
        uploading = false;
        return fat_result(f_rename((char *)p, (char *)sep + 1));
    }
    case ST_DIR_OPEN:
        if (dir_open) return ST_HANDLE;
        e = fat_result(f_opendir(&dir, (char *)p));
        if (!e) dir_open = true;
        return e;
    case ST_DIR_NEXT:
        if (!dir_open) return ST_HANDLE;
        if ((e = fat_result(f_readdir(&dir, &info))) != 0) return e;
        uploading = false;
        if (!info.fname[0]) result.flags = 2;
        else entry(&info);
        return ST_OK;
    case ST_DIR_END:
        if (!dir_open) return ST_HANDLE;
        e = fat_result(f_closedir(&dir));
        if (!e) dir_open = false;
        return e;
    default: break;
    }
    if (!file_open) return ST_HANDLE;
    UINT transferred = 0;
    unsigned len;
    switch (q->op) {
    case ST_READ:
        if (writable) return ST_HANDLE;
        uploading = false;
        e = fat_result(f_read(&file, block, le16(p), &transferred));
        result.count = (uint16_t)transferred;
        if (!e) {
            result.length = result.count;
            if (f_eof(&file)) result.flags = 1;
        }
        return e;
    case ST_WRITE:
        if (!writable) return ST_HANDLE;
        len = le16(p);
        if (!covered(len)) return ST_INCOMPLETE;
        if (UINT32_MAX - f_tell(&file) < len) return ST_RANGE;
        uploading = false;
        e = fat_result(f_write(&file, block, len, &transferred));
        result.count = (uint16_t)transferred;
        if (!e && transferred < len) return transferred ? ST_SHORT_WRITE : ST_FULL;
        return e;
    case ST_SEEK: {
        uint32_t pos = le32(p);
        if (pos > f_size(&file) || (append_only && pos != f_size(&file))) return ST_RANGE;
        return fat_result(f_lseek(&file, pos));
    }
    case ST_SYNC:
        if ((e = fat_result(f_sync(&file))) != 0) return e;
        return sd_result(sd_sync());
    case ST_CLOSE:
        e = close_file();
        if (!e) uploading = false;
        return e;
    default: return ST_BAD_PACKET;
    }
}

bool storage_poll(void)
{
    uint32_t irq = save_and_disable_interrupts();
    if (cleanup) {
        cleanup = false;
        restore_interrupts(irq);
        abandon();
        return false;
    }
    if (!queued) { restore_interrupts(irq); return false; }
    Request *q = &slots[producer];
    producer ^= 1;
    executing = generation;
    queued = false;
    restore_interrupts(irq);

    memset(&result, 0, sizeof result);
    storage_disk_error = 0;
    uint8_t e = execute(q);
    if (e == ST_IO) abandon();

    irq = save_and_disable_interrupts();
    bool completed = !storage_cancelled();
    if (completed) {
        owner_view = owner;
        error_view = e;
        cursor = 0;
        data_view = result.length ? block[0] : 0;
        phase = e ? ST_ERROR : ST_DONE;
    }
    restore_interrupts(irq);
    return completed;
}
