#include "ff.h"
#include "diskio.h"
#include "hardware/sd_spi.h"
#include "core/storage.h"

/* Worker only. Keep the first SD diagnosis even when FatFs retries. */
uint8_t storage_disk_error;

static DRESULT record(uint8_t error)
{
    if (!storage_disk_error) storage_disk_error = error;
    return error ? RES_ERROR : RES_OK;
}

DSTATUS disk_status(BYTE drive)
{
    return drive || storage_cancelled() || storage_disk_error || !sd_sector_count()
        ? STA_NOINIT : 0;
}

DSTATUS disk_initialize(BYTE drive)
{
    /* MOUNT has already explicitly probed the card. Never auto-reprobe. */
    return disk_status(drive);
}

static bool in_range(LBA_t lba, UINT n)
{
    uint32_t capacity = sd_sector_count();
    return n && lba < capacity && n <= capacity - lba;
}

DRESULT disk_read(BYTE drive, BYTE *p, LBA_t lba, UINT n)
{
    if (!p || !in_range(lba, n)) return RES_PARERR;
    while (n--) {
        if (disk_status(drive)) return RES_NOTRDY;
        if (record(sd_read_sector(lba++, p))) return RES_ERROR;
        p += 512;
    }
    return RES_OK;
}

DRESULT disk_write(BYTE drive, const BYTE *p, LBA_t lba, UINT n)
{
    if (!p || !in_range(lba, n)) return RES_PARERR;
    while (n--) {
        if (disk_status(drive)) return RES_NOTRDY;
        if (record(sd_write_sector(lba++, p))) return RES_ERROR;
        p += 512;
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE drive, BYTE cmd, void *p)
{
    if (disk_status(drive)) return RES_NOTRDY;
    if (cmd == CTRL_SYNC) return record(sd_sync());
    if (!p) return RES_PARERR;
    switch (cmd) {
    case GET_SECTOR_SIZE: *(WORD *)p = 512; break;
    case GET_SECTOR_COUNT: *(LBA_t *)p = sd_sector_count(); break;
    case GET_BLOCK_SIZE: *(DWORD *)p = 1; break;
    default: return RES_PARERR;
    }
    return RES_OK;
}
