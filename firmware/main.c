/*
 * M0 display test for the Smart BS queue display (STM32F107 + HUB75 64x32).
 *
 * Reconstructed from the stock firmware:
 *   - 64x32 HUB75, 1/16 scan, RGB444 (4 bitplanes), 256-entry palette
 *   - data:  PE0..PE5 = R1,G1,B1,R2,G2,B2
 *   - CLK:   PE14
 *   - LAT:   PE7
 *   - OE:    PE6 (active low, held low like the stock firmware)
 *   - addr:  PD12..PD15 = A..D, PD2 = extra (stock sets it = A)
 *   - PA9 is NOT touched (the stock firmware never configures it)
 *
 * Test image:
 *   top half    - 8 vertical colour bars
 *   bottom half - palette gradient (all 256 indices)
 */

#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Registers                                                          */
/* ------------------------------------------------------------------ */

#define REG32(a) (*(volatile uint32_t *)(a))

#define FLASH_ACR   REG32(0x40022000u)

#define RCC_CR      REG32(0x40021000u)
#define RCC_CFGR    REG32(0x40021004u)
#define RCC_APB2ENR REG32(0x40021018u)

#define GPIOA_BASE  0x40010800u
#define GPIOD_BASE  0x40011400u
#define GPIOE_BASE  0x40011800u

#define GPIO_CRL(p)  REG32((p) + 0x00u)
#define GPIO_CRH(p)  REG32((p) + 0x04u)
#define GPIO_ODR(p)  REG32((p) + 0x0Cu)
#define GPIO_BSRR(p) REG32((p) + 0x10u)
#define GPIO_BRR(p)  REG32((p) + 0x14u)

#define GPIOA_CRL  GPIO_CRL(GPIOA_BASE)
#define GPIOA_CRH  GPIO_CRH(GPIOA_BASE)
#define GPIOA_BSRR GPIO_BSRR(GPIOA_BASE)

#define GPIOD_CRL  GPIO_CRL(GPIOD_BASE)
#define GPIOD_CRH  GPIO_CRH(GPIOD_BASE)
#define GPIOD_ODR  GPIO_ODR(GPIOD_BASE)
#define GPIOD_BSRR GPIO_BSRR(GPIOD_BASE)
#define GPIOD_BRR  GPIO_BRR(GPIOD_BASE)

#define GPIOE_CRL  GPIO_CRL(GPIOE_BASE)
#define GPIOE_CRH  GPIO_CRH(GPIOE_BASE)
#define GPIOE_ODR  GPIO_ODR(GPIOE_BASE)
#define GPIOE_BSRR GPIO_BSRR(GPIOE_BASE)
#define GPIOE_BRR  GPIO_BRR(GPIOE_BASE)

#define SCB_VTOR    REG32(0xE000ED08u)

/* ------------------------------------------------------------------ */
/* Display constants                                                  */
/* ------------------------------------------------------------------ */

#define PANEL_W 64u
#define PANEL_H 32u
#define ROWS    16u
#define PLANES  4u

#define PIN_OE   6u
#define PIN_LAT  7u
#define PIN_CLK  14u

static uint8_t framebuffer[PANEL_W * PANEL_H];
static uint8_t palette[256][PLANES];

static const uint16_t plane_delay[PLANES] = { 100, 250, 500, 750 };

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static inline void delay_iters(uint32_t n)
{
    while (n--)
        __asm__ volatile ("nop");
}

static void pal_set(uint32_t idx, uint32_t r, uint32_t g, uint32_t b)
{
    for (uint32_t p = 0; p < PLANES; p++) {
        /* The panel is wired B,G,R (PE0=B, PE1=G, PE2=R). */
        palette[idx][p] = (uint8_t)(((b >> p) & 1u) |
                                    (((g >> p) & 1u) << 1) |
                                    (((r >> p) & 1u) << 2));
    }
}

/* ------------------------------------------------------------------ */
/* Clocks: HSE 8 MHz -> PLL x9 -> 72 MHz, APB1 /2                    */
/* ------------------------------------------------------------------ */

static void clock_init(void)
{
    /* 2 wait states for 72 MHz + prefetch */
    FLASH_ACR = 0x12u;

    /* HSE on */
    RCC_CR |= (1u << 16);
    while (!(RCC_CR & (1u << 17)))
        ;

    /* PPRE1 = /2, PLLSRC = HSE, PLLMUL = x9 */
    uint32_t cfgr = RCC_CFGR;
    cfgr &= ~((0xFu << 4) | (0x7u << 8) | (0x7u << 11) |
              (0x3u << 14) | (1u << 16) | (1u << 17) | (0xFu << 18));
    cfgr |= (4u << 8) | (1u << 16) | (7u << 18);
    RCC_CFGR = cfgr;

    /* PLL on */
    RCC_CR |= (1u << 24);
    while (!(RCC_CR & (1u << 25)))
        ;

    /* switch SYSCLK to PLL */
    RCC_CFGR = (RCC_CFGR & ~3u) | 2u;
    while ((RCC_CFGR & 0xCu) != 0x8u)
        ;

    SCB_VTOR = 0x08000000u;
}

/* ------------------------------------------------------------------ */
/* GPIO                                                               */
/* ------------------------------------------------------------------ */

static void gpio_init(void)
{
    /* GPIOD, GPIOE clocks */
    RCC_APB2ENR |= (1u << 5) | (1u << 6);

    /* PD2 + PD12..PD15 output push-pull 50 MHz */
    GPIOD_CRL = (GPIOD_CRL & ~(0xFu << 8)) | (0x3u << 8);
    GPIOD_CRH = (GPIOD_CRH & 0x0000FFFFu) | 0x33330000u;
    GPIOD_BRR = (1u << 2) | (0xFu << 12);

    /* PE0..PE7 + PE14 output push-pull 50 MHz */
    GPIOE_CRL = 0x33333333u;
    GPIOE_CRH = (GPIOE_CRH & ~(0xFu << 24)) | (0x3u << 24);

    /* OE enabled (low), LAT low, CLK low */
    GPIOE_BRR = (1u << PIN_OE) | (1u << PIN_LAT) | (1u << PIN_CLK);
}

/* ------------------------------------------------------------------ */
/* Test image                                                         */
/* ------------------------------------------------------------------ */

static void init_palette(void)
{
    /* 0..7: classic colours */
    pal_set(0,  0,  0,  0);
    pal_set(1, 15,  0,  0);   /* red     */
    pal_set(2,  0, 15,  0);   /* green   */
    pal_set(3, 15, 15,  0);   /* yellow  */
    pal_set(4,  0,  0, 15);   /* blue    */
    pal_set(5, 15,  0, 15);   /* magenta */
    pal_set(6,  0, 15, 15);   /* cyan    */
    pal_set(7, 15, 15, 15);   /* white   */

    /* 8..255: 8x8x4 RGB cube (a colourful gradient) */
    for (uint32_t i = 8; i < 256; i++) {
        uint32_t j = i - 8;
        uint32_t r = ((j >> 5) & 7u) * 2u;
        uint32_t g = ((j >> 2) & 7u) * 2u;
        uint32_t b = (j & 3u) * 5u;
        pal_set(i, r, g, b);
    }
}

static void fill_test_image(void)
{
    static const uint8_t bars[8] = { 1, 2, 4, 3, 5, 6, 7, 0 };

    for (uint32_t y = 0; y < 16; y++) {
        for (uint32_t x = 0; x < PANEL_W; x++) {
            framebuffer[y * PANEL_W + x] = bars[x / 8u];
        }
    }

    for (uint32_t y = 0; y < 16; y++) {
        for (uint32_t x = 0; x < PANEL_W; x++) {
            uint32_t v = (x * 4u + y * 16u) & 0xF7u;
            framebuffer[(y + 16u) * PANEL_W + x] = (uint8_t)(8u + v);
        }
    }
}

/* ------------------------------------------------------------------ */
/* HUB75 scan                                                         */
/* ------------------------------------------------------------------ */

static void scan_row(uint32_t row)
{
    uint32_t addr = 0;

    /* Stock firmware behaviour: PD2 = A, PD12 = A, PD13 = B,
       PD14 = C, PD15 = D. */
    if (row & 1u)  addr |= (1u << 2) | (1u << 12);
    if (row & 2u)  addr |= (1u << 13);
    if (row & 4u)  addr |= (1u << 14);
    if (row & 8u)  addr |= (1u << 15);

    /* The panel is mounted upside-down/backwards relative to the usual
       HUB75 convention: the PE0..PE2 group is the visible bottom half and
       the shift register is loaded right-to-left; PE3..PE5 is the visible
       top half.  Read the frame buffer mirrored so the rest of the
       firmware can use normal top-left coordinates. */
    const uint8_t *lo = &framebuffer[(row + ROWS) * PANEL_W]; /* visible bottom -> PE0..PE2 */
    const uint8_t *hi = &framebuffer[row * PANEL_W];          /* visible top    -> PE3..PE5 */

    for (uint32_t plane = 0; plane < PLANES; plane++) {
        /* LAT low; OE stays low (enabled) like the stock firmware */
        GPIOE_BSRR = (1u << (PIN_LAT + 16)) | (1u << (PIN_OE + 16));

        for (uint32_t x = 0; x < PANEL_W; x++) {
            uint32_t c0 = lo[PANEL_W - 1u - x];
            uint32_t c1 = hi[PANEL_W - 1u - x];

            uint32_t d = (c0 ? palette[c0][plane] : 0u) |
                         ((c1 ? palette[c1][plane] : 0u) << 3);

            GPIOE_ODR = d;                 /* CLK low, data valid */
            GPIOE_ODR = d | (1u << PIN_CLK); /* CLK high */
        }

        GPIOE_ODR = 0;                     /* CLK low, data 0 */

        /* row address */
        GPIOD_BSRR = ((1u << 2) | (0xFu << 12)) << 16;
        GPIOD_BSRR = addr;

        /* stock-like settling / brightness delay */
        delay_iters(plane_delay[plane]);

        /* latch */
        GPIOE_BSRR = (1u << PIN_LAT);
        delay_iters(10);
        GPIOE_BSRR = (1u << (PIN_LAT + 16));
    }
}

int main(void)
{
    clock_init();
    gpio_init();
    init_palette();
    fill_test_image();

    for (;;) {
        for (uint32_t row = 0; row < ROWS; row++)
            scan_row(row);
    }
}
