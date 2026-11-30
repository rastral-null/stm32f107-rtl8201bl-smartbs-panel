#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

int main(void);
void Reset_Handler(void);

__attribute__((section(".isr_vector"), used))
static void (*const g_vectors[])(void) = {
    (void (*)(void))&_estack,
    Reset_Handler,
};

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;

    while (dst < &_edata)
        *dst++ = *src++;

    for (dst = &_sbss; dst < &_ebss; )
        *dst++ = 0;

    main();

    for (;;)
        __asm__ volatile ("nop");
}
