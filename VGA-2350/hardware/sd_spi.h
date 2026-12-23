#ifndef PICOVGA_SD_SPI_H
#define PICOVGA_SD_SPI_H

#include <stdint.h>

enum sd_error {
    SD_OK = 0,
    SD_ERR_NOT_READY,
    SD_ERR_RANGE,
    SD_ERR_TIMEOUT,
    SD_ERR_PROTOCOL,
    SD_ERR_UNSUPPORTED,
    SD_ERR_DATA_REJECTED,
    SD_ERR_CANCELLED,
    SD_ERR_ARGUMENT
};

/* PGA2350 only. Single main-context owner; never call from an IRQ.
 * Link pico_stdlib and hardware_spi, and provide bool storage_cancelled(void).
 * SPI0: SCK GP34, MOSI GP35, MISO GP32, active-low CS GP33. Use a 3.3 V
 * supply and 3.3 V signaling ONLY. Provide an external CS pull-up at reset.
 * Probe is read-only and initializes the pins on demand. All commands run
 * at <=400 kHz pending board measurements. No card-detect signal.
 * CRC checking uses SPI's default off mode (CMD0/CMD8 CRCs still required).
 * No writes are retried; a failed/cancelled write may have reached media.
 */
uint8_t sd_probe(void);
uint8_t sd_read_sector(uint32_t lba, uint8_t out[512]);
uint8_t sd_write_sector(uint32_t lba, const uint8_t data[512]);
uint8_t sd_sync(void);
/* Zero before a successful probe, after transport errors or sd_forget(). */
uint32_t sd_sector_count(void);
void sd_forget(void);

#endif
