#ifndef PICOVGA_AUDIO_H
#define PICOVGA_AUDIO_H

#include <stdint.h>

/* Core 0 only. Initialize once before enabling the bus IRQ.
 * Packets written to BA+0: ESC,9,op,N, followed by exactly N bytes.
 *   0 ALL_OFF []                 reset everything, including master enable
 *   1 VOICE   [v,hzLo,hzHi,LR,flags]  v=0..5, hz=0(off)..16000,
 *             LR=left|(right<<4); flags bits 0=tone,1=noise,2=group envelope
 *   2 NOISE   [g,hzLo,hzHi]      LFSR clock 1..16000 Hz (default 1000)
 *   3 ENV     [g,shape,lo,hi]   restart; 1..65535 samples per step (default 320)
 *             0=rise,1=fall,2=triangle; bit7=repeat; one-shot holds endpoint
 *   4 TRIGGER [g]               restart group envelope without changing shape
 *   5 MASTER  [0|1]             mute/pause or enable/resume
 * Groups 0/1 cover voices 0..2/3..5. Integer fields little-endian.
 * Normal command changes coalesce at 32-sample boundaries (<=2 ms to output
 * when deadlines are met); reset/all-off park both PWM channels at midpoint.
 * Selected bank 7 at BA+14: low nibble is latest command result (0 OK,
 * 1 unknown op, 2 length, 3 argument); high nibble counts observed refill
 * deadline misses, saturates at 15, cleared by reset/all-off.
 */
void audio_init(void);
void audio_reset(void);
void audio_command(uint8_t op, const uint8_t *payload, unsigned n);
uint8_t audio_status(void);

#endif
