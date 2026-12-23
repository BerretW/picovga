#include "hardware/sd_spi.h"
#include "core/storage.h"

typedef uint8_t (*Transfer)(unsigned, uint32_t, uint8_t *);
static Transfer transfer;
static uint32_t capacity, ready;
void fake_card(uint32_t n, Transfer fn) { capacity = n; transfer = fn; }
uint32_t sd_sector_count(void) { return ready; }
void sd_forget(void) { ready = 0; }
uint8_t sd_probe(void) { ready = capacity; return ready ? SD_OK : SD_ERR_TIMEOUT; }
uint8_t sd_read_sector(uint32_t lba, uint8_t out[512]) { return transfer(0, lba, out); }
uint8_t sd_write_sector(uint32_t lba, const uint8_t in[512]) { return transfer(1, lba, (uint8_t *)in); }
uint8_t sd_sync(void) { return transfer(2, 0, 0); }
