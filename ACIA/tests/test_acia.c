#include "../acia.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    acia_t acia;
    acia_init(&acia);
    assert(acia_value(&acia, ACIA_STATUS) ==
           (ACIA_STATUS_TDRE | ACIA_STATUS_DSR | ACIA_STATUS_DCD));
    assert(acia_value(&acia, ACIA_COMMAND) == 0);
    assert(acia_value(&acia, ACIA_CONTROL) == 0);

    acia_set_connected(&acia, true);
    acia_write(&acia, ACIA_CONTROL, 0x1f);
    acia_write(&acia, ACIA_COMMAND, 0x0b);
    assert(acia_value(&acia, ACIA_CONTROL) == 0x1f);
    assert(acia_value(&acia, ACIA_COMMAND) == 0x0b);
    assert(acia_receive(&acia, 0x00));
    assert(acia_value(&acia, ACIA_DATA) == 0x00);
    uint32_t first_response = acia_read_word(&acia, ACIA_DATA);
    assert((first_response & 0x00ffffffu) == 0x0000ff00u);
    assert(acia_value(&acia, ACIA_STATUS) == (ACIA_STATUS_TDRE | ACIA_STATUS_RDRF));
    assert(!acia_receive(&acia, 0xff));
    assert(acia_value(&acia, ACIA_DATA) == 0x00);
    assert(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_OVERRUN);
    acia_read_complete(&acia, (uint8_t)(first_response >> 24));
    assert(!(acia_value(&acia, ACIA_STATUS) & (ACIA_STATUS_RDRF | ACIA_STATUS_OVERRUN)));
    assert(acia_receive(&acia, 0xff));
    assert(acia_value(&acia, ACIA_DATA) == 0xff);
    assert((acia_read_word(&acia, ACIA_DATA) & 0x00ffffffu) == 0x0000ffffu);
    acia_read_complete(&acia, (uint8_t)(first_response >> 24));
    assert(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_RDRF);

    acia_write(&acia, ACIA_COMMAND, 0xe1);
    assert(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_IRQ);
    acia_read_complete(&acia, acia_read_tag(&acia, ACIA_STATUS));
    assert(!(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_IRQ));
    assert(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_RDRF);
    acia_read_complete(&acia, acia_read_tag(&acia, ACIA_DATA));
    assert(acia_receive(&acia, 0x80));
    assert(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_IRQ);

    uint8_t stale_data = acia_read_tag(&acia, ACIA_DATA);
    uint8_t stale_status = acia_read_tag(&acia, ACIA_STATUS);
    acia_read_complete(&acia, stale_data);
    acia_read_complete(&acia, stale_status);
    assert(acia_receive(&acia, 0x42));
    acia_read_complete(&acia, stale_data);
    acia_read_complete(&acia, stale_status);
    assert(acia_value(&acia, ACIA_DATA) == 0x42);
    assert((acia_value(&acia, ACIA_STATUS) & (ACIA_STATUS_RDRF | ACIA_STATUS_IRQ)) ==
           (ACIA_STATUS_RDRF | ACIA_STATUS_IRQ));

    acia_set_tx_ready(&acia, false);
    assert(!(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_TDRE));
    acia_set_tx_ready(&acia, true);
    assert(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_TDRE);
    acia_write(&acia, ACIA_STATUS, 0);
    assert(acia_value(&acia, ACIA_COMMAND) == 0xe0);
    assert(acia_value(&acia, ACIA_CONTROL) == 0x1f);
    assert(!(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_IRQ));
    acia_set_connected(&acia, false);
    assert((acia_value(&acia, ACIA_STATUS) & (ACIA_STATUS_DSR | ACIA_STATUS_DCD)) ==
           (ACIA_STATUS_DSR | ACIA_STATUS_DCD));
    acia_reset(&acia);
    assert(acia_value(&acia, ACIA_CONTROL) == 0);
    assert(!(acia_value(&acia, ACIA_STATUS) & ACIA_STATUS_RDRF));

    puts("ACIA register tests passed");
    return 0;
}
