#if 0
#include <stdint.h>
#include "stm32f0xx.h"
#include "stm32f0xx_led_driver.h"
#include "stm32f0xx_gpio_driver.h"
#include "stm32f0xx_rcc_driver.h"
#include "core_cm0.h"
#define RAM_BASE        0x20000000U
#define APP_BASE        0x20000000U   // Where app image will be stored

#define RCC_SYSCFG_EN   (1 << 0)    // SYSCFG clock enable in APB2 ENR
#define MEM_MODE_SRAM   (3 << 0)    // MEM_MODE = 0b11 = SRAM @ 0x0000 0000
//#define SCB_VTOR        (*(volatile uint32_t *)0xE000ED08)

//#define SYSCFG          ((SYSCFG_TypeDef *)SYSCFG_BASE)

//#define USART1          ((USART_TypeDef *)UART1_BASE)
//#define RCC             ((RCC_TypeDef *)0x40021000U)
//#define GPIOA           ((GPIO_TypeDef *)0x48000000U)
//#define FLASH           ((FLASH_TypeDef*)0x40022000U)

extern void __disable_irq(void);
extern void __enable_irq(void);

/* ---------------- UART low level ---------------- */
static inline void uart_init(void)
{
    RCC->AHBENR |= (1 << 17);     // IOPAEN
    RCC->APB2ENR |= (1 << 14);    // USART1EN

    // PA9 = AF1 (TX)
    GPIOA->MODER &= ~(3 << (9*2));
    GPIOA->MODER |=  (2 << (9*2));
    GPIOA->AFR[1]  &= ~(0xF << 4);
    GPIOA->AFR[1]  |=  (1 << 4);

    // PA10 = AF1 (RX)
    GPIOA->MODER &= ~(3 << (10*2));
    GPIOA->MODER |=  (2 << (10*2));
    GPIOA->AFR[1]  &= ~(0xF << 8);
    GPIOA->AFR[1] |=  (1 << 8);

    
    //USART1->BRR = 833;  /**< 9600 baud at 8 MHz clock */
    USART1->BRR = 48000000 / 115200;   // APB clock is 48 MHz
    USART1->CR1 = (1 << 3) | (1 << 2) | (1 << 0); // TE | RE | UE
}

static inline void uart_putchar(char c)
{
    while (!(USART1->ISR & (1 << 7))); // TXE
    USART1->TDR = c;
}

static inline void uart_puts(const char *s)
{
    while (*s)
        uart_putchar(*s++);
}

static inline uint8_t uart_getchar(void)
{
    while (!(USART1->ISR & (1 << 5))); // RXNE
    return (uint8_t)(USART1->RDR);
}

/* ---------------- Receive block ---------------- */
void recv_bytes(uint8_t *ptr, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
        ptr[i] = uart_getchar();
}

void usart1_irqhandler(void)
{
    if (USART1->ISR & USART_ISR_RXNE)
    {
        uint8_t b = USART1->RDR;
        // store byte / set flag
    }
}


/* ---------------- Jump to app ---------------- */
typedef void (*fn_ptr)(void);

/*static inline void jump_to_app(uint32_t addr)
{
    uint32_t app_sp = *((uint32_t *)addr);
    uint32_t app_reset = *((uint32_t *)(addr + 4));

    __disable_irq();

    SCB_VTOR = addr;          // relocate vector table to RAM
    __asm volatile ("msr msp, %0" : : "r"(app_sp) : );

    func_t app_entry = (func_t)app_reset;
    app_entry();
}*/

/* --------- NEW jump_to_app using SYSFG SRAM remap --------- */
/*static inline void jump_to_app(uint32_t app_flash_addr)
{
    __disable_irq();

    uint32_t *src = (uint32_t *)app_flash_addr;   // vector table in flash
    uint32_t *dst = (uint32_t *)0x20000000;       // vector table dest in SRAM

    // ---- Copy vector table to SRAM ---- */
    /*for (int i = 0; i < 48; i++)   // enough for STM32F0
        dst[i] = src[i];*/

    /* ---- Enable SYSCFG clock ---- */
    /*RCC->APB2ENR |= RCC_SYSCFG_EN;

    // ---- Remap SRAM to 0x0000 0000 ---- */
    //SYSCFG->CFGR1 &= ~(3 << 0);        // Clear MEM_MODE
    //SYSCFG->CFGR1 |=  MEM_MODE_SRAM;   // SRAM @ 0x0000 0000

    /* ---- Set MSP from relocated vector table ---- */
    //uint32_t app_sp = dst[0];
    //uint32_t app_reset = dst[1];

    /*__asm volatile ("msr msp, %0" : : "r"(app_sp) : );

    // ---- Jump ---- */
    /*((void (*)(void))app_reset)();
}*/

void jump_to_ram(void)
{
    uint32_t app_sp   = *(uint32_t*)RAM_BASE;       // Stack pointer
    uint32_t app_entry= *(uint32_t*)(RAM_BASE + 4); // Reset handler
 
    __disable_irq();
    // 1. Remap 0x00000000 → SRAM
    RCC->APB2ENR |= (1 << 0);
    //SYSCFG->CFGR1 = (3 << 0);
    SYSCFG->CFGR1 |= (3 << 0);
 
    // 2. Set MSP
    __set_MSP(app_sp);
    //__asm volatile("msr msp, %0" : : "r"(app_sp));
    //__asm volatile("msr msp, %0" : : "r"(app_sp) : "memory");

 
    // 3. Jump!
    fn_ptr app = (fn_ptr)app_entry;
    app();
}
/* ---------------- Main bootloader ---------------- */
int main(void)
{
    LED_Blink();
    uart_init();
    uart_puts("\r\nBOOTLOADER READY\r\n");
    

    // Receive application size (4 bytes, little endian)
    uint32_t app_len = 0;
    app_len  |= uart_getchar();
    app_len |= uart_getchar() << 8;
    app_len |= uart_getchar() << 16;
    app_len |= uart_getchar() << 24;

    if (app_len == 0 || app_len > 7000)
    {
        uart_puts("INVALID SIZE!\r\n");
        //LED_On();
        while (1);
    }

    uint8_t *app_ram = (uint8_t *)APP_BASE;
    recv_bytes(app_ram, app_len);
    //LED_Blink();

    uart_puts("JUMPING...\r\n");

    jump_to_ram();

    while (1);
}
/*int main(void)
{
    LED_Blink();
    uart_init();
    uart_puts("\r\nBOOTLOADER READY\r\n");
    
    // ... receive code ...
    
    uart_puts("JUMPING...\r\n");
    
    // Wait for UART to finish
    while (!(USART1->ISR & (1 << 6)));  // Wait for TC (Transmission Complete)
    for(volatile int i = 0; i < 500000; i++);
    
    __disable_irq();
    
    // Disable SysTick
    SysTick->CTRL = 0;
    
    // Clear all interrupts
    for(int i = 0; i < 8; i++) {
        NVIC->ICER[i] = 0xFFFFFFFF;
        NVIC->ICPR[i] = 0xFFFFFFFF;
    }
    
    // Enable SYSCFG clock
    RCC->APB2ENR |= (1 << 0);
    for(volatile int i = 0; i < 10; i++);
    
    // Remap SRAM to address 0x0
    SYSCFG->CFGR1 &= ~0x03;
    SYSCFG->CFGR1 |= 0x03;
    
    // Memory barriers
    __DSB();
    __ISB();
    
    // Load SP and PC from RAM and jump
    uint32_t *app = (uint32_t *)0x20000000;
    __set_MSP(app[0]);
    
    void (*reset_handler)(void) = (void (*)(void))(app[1]);
    reset_handler();
    
    while(1);
}*/
#endif
#if 0
//Working with polling method
#include "stm32f0xx.h"
#include "stm32f0xx_gpio_driver.h"
#include "stm32f0xx_rcc_driver.h"
#include "stm32f0xx_led_driver.h"

#define RAM_APP_ADDR  0x20000000   // start of SRAM on STM32F051

/* ============================================================
   UART DRIVER - EMBEDDED (COMPLETE FOR BOOTLOADER)
   ============================================================ */

// USART Flag definitions
#define USART_FLAG_TXE   (1U << 7)   // Transmit data register empty
#define USART_FLAG_RXNE  (1U << 5)   // Read data register not empty
#define USART_FLAG_TC    (1U << 6)   // Transmission complete

// USART Configuration structure
typedef struct {
    uint8_t USART_Mode;           // TX, RX, or both
    uint32_t USART_Baud;          // Baud rate
    uint8_t USART_NoOfStopBits;   // Number of stop bits (1 or 2)
    uint8_t USART_WordLength;     // Word length (8 or 9 bits)
    uint8_t USART_ParityControl;  // Parity control (0=none, 1=even, 2=odd)
} USART_Config_t;

// USART Handle structure
typedef struct {
    USART_TypeDef *pUSARTx;       // Pointer to USART peripheral
    USART_Config_t USART_Config;  // USART configuration
} USART_Handle_t;

// Global USART handle
USART_Handle_t usart1Handle;

/* ============================================================
   UART DRIVER FUNCTIONS
   ============================================================ */

/* Peripheral clock control using RCC driver */
void USART_PeriClockControl(USART_TypeDef *pUSARTx, uint8_t EnOrDi)
{
    RCC_PClkControl_USART(pUSARTx, EnOrDi);
}

/* Simple BRR computation for oversampling by 16 */
static uint32_t USART_ComputeBRR(uint32_t pclk, uint32_t baud)
{
    if (baud == 0) return 0;
    return (pclk + (baud/2U)) / baud;
}

/* Get flag status from ISR register */
uint8_t USART_GetFlagStatus(USART_TypeDef *pUSARTx, uint32_t FlagName)
{
    return ((pUSARTx->ISR & FlagName) ? 1U : 0U);
}

/* USART Initialization */
void USART_Init(USART_Handle_t *pUSARTHandle)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;
    USART_Config_t *cfg = &pUSARTHandle->USART_Config;

    /* 1. Enable peripheral clock */
    USART_PeriClockControl(pUSARTx, ENABLE);

    /* 2. Disable USART before configuration */
    pUSARTx->CR1 &= ~USART_CR1_UE;

    /* 3. Configure word length */
    if (cfg->USART_WordLength == 9)
        pUSARTx->CR1 |= (1U << 12); /* M bit for 9-bit word length */
    else
        pUSARTx->CR1 &= ~(1U << 12);

    /* 4. Configure parity control */
    if (cfg->USART_ParityControl == 0)
    {
        pUSARTx->CR1 &= ~USART_CR1_PCE;  // No parity
    }
    else
    {
        pUSARTx->CR1 |= USART_CR1_PCE;   // Enable parity
        /* PS bit for odd parity (bit 9) */
        if (cfg->USART_ParityControl == 2)
        {
            pUSARTx->CR1 |= (1U << 9);   // Odd parity
        }
        else
        {
            pUSARTx->CR1 &= ~(1U << 9);  // Even parity
        }
    }

    /* 5. Configure stop bits: CR2 STOP[13:12] */
    if (cfg->USART_NoOfStopBits == 2)
    {
        pUSARTx->CR2 |= (0x2U << 12);    // 2 stop bits
    }
    else
    {
        pUSARTx->CR2 &= ~(0x3U << 12);   // 1 stop bit
    }

    /* 6. Configure baud rate */
    uint32_t pclk = RCC_GetPCLK1Value();
    if (pUSARTx == USART1) 
        pclk = RCC_GetHCLKValue(); // USART1 is on APB2 in STM32F0
    pUSARTx->BRR = USART_ComputeBRR(pclk, cfg->USART_Baud);

    /* 7. Enable transmitter and receiver */
    pUSARTx->CR1 |= (USART_CR1_TE | USART_CR1_RE);

    /* 8. Enable USART */
    pUSARTx->CR1 |= USART_CR1_UE;
}

/* USART Receive Data (Polling mode) */
void USART_ReceiveData(USART_Handle_t *pUSARTHandle, uint8_t *pRxBuffer, uint32_t Len)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;

    for (uint32_t i = 0; i < Len; ++i)
    {
        /* Wait until RXNE (Receive data register not empty) */
        while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_RXNE)) 
        {
            // Polling wait
        }

        /* Read from RDR (16-bit register, read lower 8 bits) */
        pRxBuffer[i] = (uint8_t)(pUSARTx->RDR & 0xFFU);
    }
}

/* USART Send Data (Polling mode) - Optional, for debugging */
void USART_SendData(USART_Handle_t *pUSARTHandle, uint8_t *pTxBuffer, uint32_t Len)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;

    for (uint32_t i = 0; i < Len; ++i)
    {
        /* Wait for TXE (Transmit data register empty) */
        while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_TXE)) 
        {
            // Polling wait
        }

        /* Write to TDR (16-bit register) */
        pUSARTx->TDR = (uint16_t)(pTxBuffer[i] & 0xFFU);
    }

    /* Optionally wait for TC (Transmission complete) */
    while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_TC)) 
    {
        // Polling wait
    }
}

/* ============================================================
   FORWARD DECLARATIONS
   ============================================================ */
void USART1_GPIOInit(void);
void jump_to_application(uint32_t app_addr);

/* ============================================================
   MAIN: POLLING BOOTLOADER
   ============================================================ */
int main(void)
{
    /* -------- 1. Init GPIO + LED ---------- */
    USART1_GPIOInit();
    LED_Init();
    LED_Blink();
    
    /* -------- 2. Init UART1 (polling mode) ---------- */
    usart1Handle.pUSARTx = USART1;
    usart1Handle.USART_Config.USART_Baud          = 115200;
    usart1Handle.USART_Config.USART_Mode          = 3;     // TX+RX
    usart1Handle.USART_Config.USART_WordLength    = 8;
    usart1Handle.USART_Config.USART_ParityControl = 0;     // No parity
    usart1Handle.USART_Config.USART_NoOfStopBits  = 1;
    
    USART_Init(&usart1Handle);
    
    /* -------- 3. Receive firmware size (4 bytes) ---------- */
    uint32_t fw_size = 0;
    USART_ReceiveData(&usart1Handle, (uint8_t*)&fw_size, 4);
    
    /* Basic sanity check */
    if (fw_size == 0 || fw_size > 800)
    {
        LED_On();
        while(1);  // invalid size - halt with LED on
    }
    
    /* -------- 4. Receive firmware into RAM ---------- */
    uint8_t *ram = (uint8_t*)RAM_APP_ADDR;
    USART_ReceiveData(&usart1Handle, ram, fw_size);
    
    LED_Blink();  // indicate done receiving
    
    /* -------- 5. Jump to application in RAM ---------- */
    jump_to_application(RAM_APP_ADDR);
    
    while(1);  // should never reach here
}

/* ============================================================
   JUMP TO APPLICATION IN RAM
   ============================================================ */
void jump_to_application(uint32_t app_addr)
{
    /* -------- A. Remap SRAM to 0x00000000 ---------- */
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    SYSCFG->CFGR1 = (3 << SYSCFG_CFGR1_MEM_MODE_Pos);
    
    /* -------- B. Load new MSP & PC from RAM vector table ---------- */
    uint32_t new_msp = *(uint32_t*)app_addr;        // First word: stack pointer
    uint32_t new_pc  = *(uint32_t*)(app_addr + 4);  // Second word: reset handler
    
    /* -------- C. Disable interrupts (recommended) ---------- */
    __disable_irq();
    
    /* -------- D. Set new stack pointer and jump to application ---------- */
    __set_MSP(new_msp);
    ((void (*)(void))new_pc)();  // Jump to application reset handler
}

/* ============================================================
   USART1 GPIO Initialization
   PA9  -> USART1_TX (Alternate Function 1)
   PA10 -> USART1_RX (Alternate Function 1)
   ============================================================ */
void USART1_GPIOInit(void)
{
    GPIO_PinConfig_t gpio;
    
    // Enable GPIOA clock
    RCC_PClkControl_GPIO(GPIOA, ENABLE);
    
    /* PA9 -> USART1_TX (AF1) */
    gpio.GPIO_PinNumber = 9;
    gpio.GPIO_PinMode   = 2;  // Alternate function mode
    gpio.GPIO_PinSpeed  = 3;  // High speed
    gpio.GPIO_PinPuPd   = 0;  // No pull-up/pull-down
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetAltFunction(GPIOA, 9, 1);  // AF1 for USART1_TX
    
    /* PA10 -> USART1_RX (AF1) */
    gpio.GPIO_PinNumber = 10;
    gpio.GPIO_PinMode   = 2;  // Alternate function mode
    gpio.GPIO_PinSpeed  = 3;  // High speed
    gpio.GPIO_PinPuPd   = 0;  // No pull-up/pull-down
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetAltFunction(GPIOA, 10, 1);  // AF1 for USART1_RX
}
#endif
#if 0
//ymodem sample1 
#include "stm32f0xx.h"
#include "stm32f0xx_gpio_driver.h"
#include "stm32f0xx_rcc_driver.h"
#include "stm32f0xx_led_driver.h"
#include <stdio.h>
#define RAM_APP_ADDR  0x20001000   // start of SRAM on STM32F051
#define MAX_FIRMWARE_SIZE   (6 * 1024U)   // 6 KB safety limit
/* ============================================================
   UART DRIVER - EMBEDDED (COMPLETE FOR BOOTLOADER)
   ============================================================ */

// USART Flag definitions
#define USART_FLAG_TXE   (1U << 7)   // Transmit data register empty
#define USART_FLAG_RXNE  (1U << 5)   // Read data register not empty
#define USART_FLAG_TC    (1U << 6)   // Transmission complete

// USART Configuration structure
typedef struct {
    uint8_t USART_Mode;           // TX, RX, or both
    uint32_t USART_Baud;          // Baud rate
    uint8_t USART_NoOfStopBits;   // Number of stop bits (1 or 2)
    uint8_t USART_WordLength;     // Word length (8 or 9 bits)
    uint8_t USART_ParityControl;  // Parity control (0=none, 1=even, 2=odd)
} USART_Config_t;

// USART Handle structure
typedef struct {
    USART_TypeDef *pUSARTx;       // Pointer to USART peripheral
    USART_Config_t USART_Config;  // USART configuration
} USART_Handle_t;

// Global USART handle
USART_Handle_t usart1Handle;

/* ============================================================
   UART DRIVER FUNCTIONS
   ============================================================ */

/* Peripheral clock control using RCC driver */
void USART_PeriClockControl(USART_TypeDef *pUSARTx, uint8_t EnOrDi)
{
    RCC_PClkControl_USART(pUSARTx, EnOrDi);
}

/* Simple BRR computation for oversampling by 16 */
static uint32_t USART_ComputeBRR(uint32_t pclk, uint32_t baud)
{
    if (baud == 0) return 0;
    return (pclk + (baud/2U)) / baud;
}

/* Get flag status from ISR register */
uint8_t USART_GetFlagStatus(USART_TypeDef *pUSARTx, uint32_t FlagName)
{
    return ((pUSARTx->ISR & FlagName) ? 1U : 0U);
}

/* USART Initialization */
void USART_Init(USART_Handle_t *pUSARTHandle)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;
    USART_Config_t *cfg = &pUSARTHandle->USART_Config;

    /* 1. Enable peripheral clock */
    USART_PeriClockControl(pUSARTx, ENABLE);

    /* 2. Disable USART before configuration */
    pUSARTx->CR1 &= ~USART_CR1_UE;

    /* 3. Configure word length */
    if (cfg->USART_WordLength == 9)
        pUSARTx->CR1 |= (1U << 12); /* M bit for 9-bit word length */
    else
        pUSARTx->CR1 &= ~(1U << 12);

    /* 4. Configure parity control */
    if (cfg->USART_ParityControl == 0)
    {
        pUSARTx->CR1 &= ~USART_CR1_PCE;  // No parity
    }
    else
    {
        pUSARTx->CR1 |= USART_CR1_PCE;   // Enable parity
        /* PS bit for odd parity (bit 9) */
        if (cfg->USART_ParityControl == 2)
        {
            pUSARTx->CR1 |= (1U << 9);   // Odd parity
        }
        else
        {
            pUSARTx->CR1 &= ~(1U << 9);  // Even parity
        }
    }

    /* 5. Configure stop bits: CR2 STOP[13:12] */
    if (cfg->USART_NoOfStopBits == 2)
    {
        pUSARTx->CR2 |= (0x2U << 12);    // 2 stop bits
    }
    else
    {
        pUSARTx->CR2 &= ~(0x3U << 12);   // 1 stop bit
    }

    /* 6. Configure baud rate */
    uint32_t pclk = RCC_GetPCLK1Value();
    if (pUSARTx == USART1) 
        pclk = RCC_GetHCLKValue(); // USART1 is on APB2 in STM32F0
    pUSARTx->BRR = USART_ComputeBRR(pclk, cfg->USART_Baud);

    /* 7. Enable transmitter and receiver */
    pUSARTx->CR1 |= (USART_CR1_TE | USART_CR1_RE);

    /* 8. Enable USART */
    pUSARTx->CR1 |= USART_CR1_UE;
}

/* USART Receive Data (Polling mode) */
void USART_ReceiveData(USART_Handle_t *pUSARTHandle, uint8_t *pRxBuffer, uint32_t Len)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;

    for (uint32_t i = 0; i < Len; ++i)
    {
        /* Wait until RXNE (Receive data register not empty) */
        while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_RXNE)) 
        {
            // Polling wait
        }

        /* Read from RDR (16-bit register, read lower 8 bits) */
        pRxBuffer[i] = (uint8_t)(pUSARTx->RDR & 0xFFU);
    }
}

/* USART Send Data (Polling mode) - Optional, for debugging */
void USART_SendData(USART_Handle_t *pUSARTHandle, uint8_t *pTxBuffer, uint32_t Len)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;

    for (uint32_t i = 0; i < Len; ++i)
    {
        /* Wait for TXE (Transmit data register empty) */
        while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_TXE)) 
        {
            // Polling wait
        }

        /* Write to TDR (16-bit register) */
        pUSARTx->TDR = (uint16_t)(pTxBuffer[i] & 0xFFU);
    }

    /* Optionally wait for TC (Transmission complete) */
    while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_TC)) 
    {
        // Polling wait
    }
}
//uart helper functions
static void uart_putc(uint8_t c)
{
    USART_SendData(&usart1Handle, &c, 1);
}
static uint8_t uart_getc(void)
{
    uint8_t c;
    USART_ReceiveData(&usart1Handle, &c, 1);
    return c;
}
static void uart_puts(const char *s)
{
    while (*s) uart_putc((uint8_t)*s++);
}

/* ================= YMODEM implementation (receiver -> RAM) ================= */

#define SOH 0x01
#define STX 0x02
#define EOT 0x04
#define ACK 0x06
#define NAK 0x15
#define CAN 0x18
#define CRC_REQ 'C'

#define PACKET_SIZE    128
#define PACKET_1K_SIZE 1024

/* CRC-16/CCITT (poly 0x1021) */
static uint16_t crc16(const uint8_t *buf, int len)
{
    uint16_t crc = 0;
    while (len--) {
        crc ^= (uint16_t)(*buf++) << 8;
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

int uart_available(void) {
    return (USART1->ISR & USART_ISR_RXNE) != 0;
}


/* ymodem receiver: stores file to dst_addr (RAM) up to max_size
   Returns received size (>0) on success, 0 on error/cancel */
int ymodem_receive_to_ram(uint8_t *dst_addr, uint32_t max_size, uint32_t *received_size)
{
    uint8_t packet[1031]; // SOH/STX + SEQ + SEQ_INV + DATA + CRC
    uint8_t filename[64];
    uint32_t filesize = 0;
    uint32_t offset = 0;

    //while (uart_available()) {
      //  uart_getc();
    //}

   // uart_puts("\r\nYMODEM: Press 'Send File' -> YMODEM(1k)\r\n");

    uint32_t timeout = 0;

    while (1)
    {
    uart_putc('C');   // Request CRC mode
    for (volatile uint32_t i = 0; i < 14400000; i++); // ~3 sec delay at 48 MHz

   // if (uart_available()) 
     //   break;        // Sender responded → continue YMODEM

    //timeout++;
    //if (timeout > 5)  // ~15 seconds timeout
    {
      //  uart_puts("\r\nTimeout waiting for YMODEM sender.\r\n");
      //  return -1;
    }
    }


    while (1)
    {
       uart_putc('C');   // Request CRC mode
         for (volatile uint32_t i = 0; i < 8000000; i++);
        uint8_t first = uart_getc();

        if (first == SOH || first == STX)
        {
            uint32_t block_len = (first == SOH) ? PACKET_SIZE  : PACKET_1K_SIZE;

            packet[0] = first;
            for (uint32_t i = 1; i < block_len + 5; i++)
                packet[i] = uart_getc();

            uint8_t blk_no = packet[1];
            uint8_t blk_inv = packet[2];

            // Verify block number
            if ((blk_no + blk_inv) != 0xFF) {
        //        uart_puts("Error: invalid block number\r\n");
                uart_putc(NAK);
                continue;
            }

            // CRC check
            uint16_t crc_recv = (packet[block_len + 3] << 8) | packet[block_len + 4];
            uint16_t crc_calc = crc16(&packet[3], block_len);
            if (crc_recv != crc_calc) {
          //       uart_puts("Error: CRC mismatch\r\n");
                uart_putc(NAK);
                continue;
            }

            // Block 0 = header
            if (blk_no == 0)
            {
                //sscanf((char*)&packet[3], "%s %lu", filename, &filesize);
                // parse filename
            char *p = (char *)&packet[3];
            int i = 0;
            while (i < 63 && *p != 0) {
                filename[i++] = *p++;
            }
            filename[i] = '\0';
            p++;

            // parse filesize
            filesize = 0;
            while (*p >= '0' && *p <= '9') {
            filesize = filesize * 10 + (*p - '0');
            p++;
            }

                if (filesize > max_size){ 
            //        uart_puts("Error: filesize too large\r\n");
                    return -1;
                }
                uart_putc(ACK);
                uart_putc(CRC_REQ);
            }
            else
            {
                // Copy data to RAM
                for (uint32_t i = 0; i < block_len && offset < filesize; i++)
                    dst_addr[offset++] = packet[3 + i];

                uart_putc(ACK);
            }
        }
        else if (first == EOT)
        {
            uart_putc(NAK);
            uart_getc(); // second EOT
            uart_putc(ACK);
            uart_putc(CRC_REQ); // request last empty packet
        }
        else if (first == 0x00)
        {
            uart_putc(ACK);
            break;
        }
        else if (first == CAN)
        {
            return -2; // canceled
        }
    }

    if (received_size) *received_size = offset;
    return 0;
}

/* ============================================================
   FORWARD DECLARATIONS
   ============================================================ */
void USART1_GPIOInit(void);
void jump_to_application(uint32_t app_addr);

/* ============================================================
   MAIN: POLLING BOOTLOADER
   ============================================================ */
int main(void)
{
    /* -------- 1. Init GPIO + LED ---------- */
    USART1_GPIOInit();
   
    /* -------- 2. Init UART1 (polling mode) ---------- */
    usart1Handle.pUSARTx = USART1;
    usart1Handle.USART_Config.USART_Baud          = 115200;
    usart1Handle.USART_Config.USART_Mode          = 3;     // TX+RX
    usart1Handle.USART_Config.USART_WordLength    = 8;
    usart1Handle.USART_Config.USART_ParityControl = 0;     // No parity
    usart1Handle.USART_Config.USART_NoOfStopBits  = 1;
    
    USART_Init(&usart1Handle);
    
    /* -------- 3. Receive firmware size (4 bytes) ---------- */
    //uint32_t fw_size = 0;
    //USART_ReceiveData(&usart1Handle, (uint8_t*)&fw_size, 4);
    uint32_t received_size=0;
   /* -------- 4. Receive firmware into RAM ---------- */
    uint8_t *ram = (uint8_t*)RAM_APP_ADDR;
    uart_puts("Starting...\r\n");
     unsigned long rcv = ymodem_receive_to_ram(ram, MAX_FIRMWARE_SIZE,&received_size);
    if (rcv == 0) {
        uart_puts("Bootloader: receive failed or canceled. Halting.\r\n");
        while (1);
    }
    
    /* -------- 5. Jump to application in RAM ---------- */
    jump_to_application(RAM_APP_ADDR);
    
    while(1);  // should never reach here
}

/* ============================================================
   JUMP TO APPLICATION IN RAM
   ============================================================ */
void jump_to_application(uint32_t app_addr)
{
    /* -------- A. Remap SRAM to 0x00000000 ---------- */
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    SYSCFG->CFGR1 = (3 << SYSCFG_CFGR1_MEM_MODE_Pos);
    
    /* -------- B. Load new MSP & PC from RAM vector table ---------- */
    uint32_t new_msp = *(uint32_t*)app_addr;        // First word: stack pointer
    uint32_t new_pc  = *(uint32_t*)(app_addr + 4);  // Second word: reset handler
    
    /* -------- C. Disable interrupts (recommended) ---------- */
    __disable_irq();
    
    /* -------- D. Set new stack pointer and jump to application ---------- */
    __set_MSP(new_msp);
    ((void (*)(void))new_pc)();  // Jump to application reset handler
}

/* ============================================================
   USART1 GPIO Initialization
   PA9  -> USART1_TX (Alternate Function 1)
   PA10 -> USART1_RX (Alternate Function 1)
   ============================================================ */
void USART1_GPIOInit(void)
{
    GPIO_PinConfig_t gpio;
    
    // Enable GPIOA clock
    RCC_PClkControl_GPIO(GPIOA, ENABLE);
    
    /* PA9 -> USART1_TX (AF1) */
    gpio.GPIO_PinNumber = 9;
    gpio.GPIO_PinMode   = 2;  // Alternate function mode
    gpio.GPIO_PinSpeed  = 3;  // High speed
    gpio.GPIO_PinPuPd   = 0;  // No pull-up/pull-down
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetAltFunction(GPIOA, 9, 1);  // AF1 for USART1_TX
    
    /* PA10 -> USART1_RX (AF1) */
    gpio.GPIO_PinNumber = 10;
    gpio.GPIO_PinMode   = 2;  // Alternate function mode
    gpio.GPIO_PinSpeed  = 3;  // High speed
    gpio.GPIO_PinPuPd   = 0;  // No pull-up/pull-down
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetAltFunction(GPIOA, 10, 1);  // AF1 for USART1_RX
}
#endif
#if 1
//working on ymodem polling method
#include "stm32f0xx.h"
#include "stm32f0xx_gpio_driver.h"
#include "stm32f0xx_rcc_driver.h"
#include "stm32f0xx_led_driver.h"
#include <stdio.h>
#define RAM_APP_ADDR  0x20001000   // start of SRAM on STM32F051
#define MAX_FIRMWARE_SIZE   (6 * 1024U)   // 6 KB safety limit
/* ============================================================
   UART DRIVER - EMBEDDED (COMPLETE FOR BOOTLOADER)
   ============================================================ */

// USART Flag definitions
#define USART_FLAG_TXE   (1U << 7)   // Transmit data register empty
#define USART_FLAG_RXNE  (1U << 5)   // Read data register not empty
#define USART_FLAG_TC    (1U << 6)   // Transmission complete

// USART Configuration structure
typedef struct {
    uint8_t USART_Mode;           // TX, RX, or both
    uint32_t USART_Baud;          // Baud rate
    uint8_t USART_NoOfStopBits;   // Number of stop bits (1 or 2)
    uint8_t USART_WordLength;     // Word length (8 or 9 bits)
    uint8_t USART_ParityControl;  // Parity control (0=none, 1=even, 2=odd)
} USART_Config_t;

// USART Handle structure
typedef struct {
    USART_TypeDef *pUSARTx;       // Pointer to USART peripheral
    USART_Config_t USART_Config;  // USART configuration
} USART_Handle_t;

// Global USART handle
USART_Handle_t usart1Handle;

/* ============================================================
   UART DRIVER FUNCTIONS
   ============================================================ */

/* Peripheral clock control using RCC driver */
void USART_PeriClockControl(USART_TypeDef *pUSARTx, uint8_t EnOrDi)
{
    RCC_PClkControl_USART(pUSARTx, EnOrDi);
}

/* Simple BRR computation for oversampling by 16 */
static uint32_t USART_ComputeBRR(uint32_t pclk, uint32_t baud)
{
    if (baud == 0) return 0;
    return (pclk + (baud/2U)) / baud;
}

/* Get flag status from ISR register */
uint8_t USART_GetFlagStatus(USART_TypeDef *pUSARTx, uint32_t FlagName)
{
    return ((pUSARTx->ISR & FlagName) ? 1U : 0U);
}

/* USART Initialization */
void USART_Init(USART_Handle_t *pUSARTHandle)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;
    USART_Config_t *cfg = &pUSARTHandle->USART_Config;

    /* 1. Enable peripheral clock */
    USART_PeriClockControl(pUSARTx, ENABLE);

    /* 2. Disable USART before configuration */
    pUSARTx->CR1 &= ~USART_CR1_UE;

    /* 3. Configure word length */
    if (cfg->USART_WordLength == 9)
        pUSARTx->CR1 |= (1U << 12); /* M bit for 9-bit word length */
    else
        pUSARTx->CR1 &= ~(1U << 12);

    /* 4. Configure parity control */
    if (cfg->USART_ParityControl == 0)
    {
        pUSARTx->CR1 &= ~USART_CR1_PCE;  // No parity
    }
    else
    {
        pUSARTx->CR1 |= USART_CR1_PCE;   // Enable parity
        /* PS bit for odd parity (bit 9) */
        if (cfg->USART_ParityControl == 2)
        {
            pUSARTx->CR1 |= (1U << 9);   // Odd parity
        }
        else
        {
            pUSARTx->CR1 &= ~(1U << 9);  // Even parity
        }
    }

    /* 5. Configure stop bits: CR2 STOP[13:12] */
    if (cfg->USART_NoOfStopBits == 2)
    {
        pUSARTx->CR2 |= (0x2U << 12);    // 2 stop bits
    }
    else
    {
        pUSARTx->CR2 &= ~(0x3U << 12);   // 1 stop bit
    }

    /* 6. Configure baud rate */
    uint32_t pclk = RCC_GetPCLK1Value();
    if (pUSARTx == USART1) 
        pclk = RCC_GetHCLKValue(); // USART1 is on APB2 in STM32F0
    pUSARTx->BRR = USART_ComputeBRR(pclk, cfg->USART_Baud);

    /* 7. Enable transmitter and receiver */
    pUSARTx->CR1 |= (USART_CR1_TE | USART_CR1_RE);

    /* 8. Enable USART */
    pUSARTx->CR1 |= USART_CR1_UE;
}

/* USART Receive Data (Polling mode) */
void USART_ReceiveData(USART_Handle_t *pUSARTHandle, uint8_t *pRxBuffer, uint32_t Len)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;

    for (uint32_t i = 0; i < Len; ++i)
    {
        /* Wait until RXNE (Receive data register not empty) */
        while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_RXNE)) 
        {
            // Polling wait
        }

        /* Read from RDR (16-bit register, read lower 8 bits) */
        pRxBuffer[i] = (uint8_t)(pUSARTx->RDR & 0xFFU);
    }
}

/* USART Send Data (Polling mode) - Optional, for debugging */
void USART_SendData(USART_Handle_t *pUSARTHandle, uint8_t *pTxBuffer, uint32_t Len)
{
    USART_TypeDef *pUSARTx = pUSARTHandle->pUSARTx;

    for (uint32_t i = 0; i < Len; ++i)
    {
        /* Wait for TXE (Transmit data register empty) */
        while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_TXE)) 
        {
            // Polling wait
        }

        /* Write to TDR (16-bit register) */
        pUSARTx->TDR = (uint16_t)(pTxBuffer[i] & 0xFFU);
    }

    /* Optionally wait for TC (Transmission complete) */
    while (!USART_GetFlagStatus(pUSARTx, USART_FLAG_TC)) 
    {
        // Polling wait
    }
}

//uart helper functions
static void uart_putc(uint8_t c)
{
    USART_SendData(&usart1Handle, &c, 1);
}

static uint8_t uart_getc(void)
{
    uint8_t c;
    USART_ReceiveData(&usart1Handle, &c, 1);
    return c;
}

/* ============================================================
   ADDED TIMEOUT VERSION (ONLY NEW CODE)
   ============================================================ */


static void uart_puts(const char *s)
{
    while (*s) uart_putc((uint8_t)*s++);
}

static int uart_putc_timeout_C(uint8_t c, uint32_t timeout)
{
    USART_TypeDef *u = usart1Handle.pUSARTx;

    while (timeout--)
    {
        if (USART_GetFlagStatus(u, USART_FLAG_TXE))
        {
            u->TDR = c;
            return 1;   // success
        }
    }
    return 0;           // timeout
}
static int uart_getc_timeout(uint8_t *c, uint32_t timeout)
{
    USART_TypeDef *u = usart1Handle.pUSARTx;

    while (timeout--)
    {
        if (USART_GetFlagStatus(u, USART_FLAG_RXNE))
        {
            *c = (uint8_t)(u->RDR & 0xFFU);
            return 1;   // success
        }
    }
    return 0;           // timeout
}

static void delay_cycles(volatile uint32_t n)
{
    while (n--) __NOP();
}


/* ================= YMODEM implementation (receiver -> RAM) ================= */

#define SOH 0x01
#define STX 0x02
#define EOT 0x04
#define ACK 0x06
#define NAK 0x15
#define CAN 0x18
#define CRC_REQ 'C'

#define PACKET_SIZE    128
#define PACKET_1K_SIZE 1024

/* CRC-16/CCITT (poly 0x1021) */
static uint16_t crc16(const uint8_t *buf, int len)
{
    uint16_t crc = 0;
    while (len--) {
        crc ^= (uint16_t)(*buf++) << 8;
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

#define MAX_RETRIES 10

int ymodem_receive_to_ram(uint8_t *dst_addr,
                          uint32_t max_size,
                          uint32_t *received_size)
{
    uint8_t packet[1031];
    uint8_t filename[64];
    uint32_t filesize = 0;
    uint32_t offset = 0;
    uint8_t expected_blk = 1;
    uint32_t retry_count = 0;
    uint8_t eot_count = 0;  // Track EOT received count

    /* Send initial 'C' to request CRC mode */
    uart_putc(CRC_REQ);

    while (1)
    {
        uint8_t first;

        /* Wait for packet start with timeout */
        if (!uart_getc_timeout(&first, 200000))
        {
            /* Timeout - resend CRC request but limit retries */
            if (++retry_count > MAX_RETRIES)
            {
                uart_putc(CAN);
                uart_putc(CAN);
                return -10; // Timeout - too many retries
            }
            uart_putc(CRC_REQ);
            delay_cycles(800000);
            continue;
        }

        retry_count = 0; // Reset on successful byte receive

        /* ===== PACKET RECEPTION (SOH/STX) ===== */
        if (first == SOH || first == STX)
        {
            uint32_t block_len = (first == SOH) ? PACKET_SIZE : PACKET_1K_SIZE;
            packet[0] = first;

            /* Receive rest of packet: blk_no + blk_inv + data + CRC (2 bytes) */
            for (uint32_t i = 1; i < block_len + 5; i++)
            {
                if (!uart_getc_timeout(&packet[i], 100000))
                {
                    uart_putc(NAK);
                    goto retry;
                }
            }

            uint8_t blk_no  = packet[1];
            uint8_t blk_inv = packet[2];

            /* Validate sequence numbers are complement */
            if ((blk_no + blk_inv) != 0xFF)
            {
                uart_putc(NAK);
                goto retry;
            }

            /* Validate CRC */
            uint16_t crc_recv = (packet[block_len + 3] << 8) | packet[block_len + 4];
            uint16_t crc_calc = crc16(&packet[3], block_len);

            if (crc_recv != crc_calc)
            {
                uart_putc(NAK);
                goto retry;
            }

            /* ===== BLOCK 0: FILENAME + SIZE ===== */
            if (blk_no == 0)
            {
                /* Check for empty filename (end of YMODEM batch) */
                if (packet[3] == 0x00)
                {
                    if (offset > 0)
                    {
                        /* File already received, this is end of batch */
                        uart_putc(ACK);
                        break; // Success - exit loop
                    }
                    else
                    {
                        /* Empty filename at start - no file to send */
                        uart_putc(ACK);
                        return -6; // No file
                    }
                }

                /* Parse filename */
                char *p = (char *)&packet[3];
                int i = 0;
                while (i < 63 && *p && (p < (char*)&packet[block_len + 3]))
                {
                    filename[i++] = *p++;
                }
                filename[i] = '\0';
                p++; // Skip null terminator

                /* Parse file size */
                filesize = 0;
                while (*p >= '0' && *p <= '9' && (p < (char*)&packet[block_len + 3]))
                {
                    filesize = filesize * 10 + (*p++ - '0');
                }

                /* Validate file size */
                if (filesize > max_size)
                {
                    uart_putc(CAN);
                    uart_putc(CAN);
                    return -1; // File too large
                }

                /* ACK block 0 and request first data block */
                uart_putc(ACK);
                uart_putc(CRC_REQ);
                expected_blk = 1; // Reset for data blocks
            }
            /* ===== DATA BLOCKS ===== */
            else
            {
                if (blk_no == expected_blk)
                {
                    /* Expected block - copy data */
                    for (uint32_t i = 0; i < block_len && offset < filesize; i++)
                    {
                        dst_addr[offset++] = packet[3 + i];
                    }

                    /* Increment with wraparound at 256 */
                    expected_blk = (expected_blk + 1) & 0xFF;
                    uart_putc(ACK);
                }
                else if (blk_no == ((expected_blk - 1) & 0xFF))
                {
                    /* Duplicate of previous block (sender didn't get our ACK) */
                    uart_putc(ACK); // Re-ACK without copying data
                }
                else
                {
                    /* Out of sequence - NAK to request retransmit */
                    uart_putc(NAK);
                }
            }

            eot_count = 0; // Reset EOT counter on packet receive
        }
        /* ===== END OF TRANSMISSION (EOT) ===== */
        else if (first == EOT)
        {
            eot_count++;

            if (eot_count == 1)
            {
                /* First EOT - NAK to request confirmation */
                uart_putc(NAK);
            }
            else if (eot_count == 2)
            {
                /* Second EOT confirms end of file */
                uart_putc(ACK);
                uart_putc(CRC_REQ); // Request final empty packet (block 0)
                /* Continue loop to receive final packet */
            }
            else
            {
                /* Unexpected multiple EOTs */
                return -7; // Protocol error
            }
        }
        /* ===== CANCEL/ABORT ===== */
        else if (first == CAN)
        {
            uint8_t second;
            /* Check for second CAN to confirm abort */
            if (uart_getc_timeout(&second, 100000) && second == CAN)
            {
                return -3; // Transfer cancelled by sender
            }
        }
        /* ===== UNKNOWN CHARACTER ===== */
        else
        {
            /* Ignore unknown characters or send NAK */
            uart_putc(NAK);
        }

    retry:
        continue;
    }

    /* Transfer complete */
    if (received_size)
        *received_size = offset;

    return 0; // Success
}

/* ============================================================
   FORWARD DECLARATIONS
   ============================================================ */
void USART1_GPIOInit(void);
void jump_to_application(uint32_t app_addr);

/* ============================================================
   MAIN: POLLING BOOTLOADER
   ============================================================ */
int main(void)
{
    USART1_GPIOInit();
   
    usart1Handle.pUSARTx = USART1;
    usart1Handle.USART_Config.USART_Baud          = 115200;
    usart1Handle.USART_Config.USART_Mode          = 3;
    usart1Handle.USART_Config.USART_WordLength    = 8;
    usart1Handle.USART_Config.USART_ParityControl = 0;
    usart1Handle.USART_Config.USART_NoOfStopBits  = 1;
    
    USART_Init(&usart1Handle);
    LED_Init();
    uart_puts("starting");
    
    uint32_t received_size=0;
    uint8_t *ram = (uint8_t*)RAM_APP_ADDR;

    unsigned long rcv = ymodem_receive_to_ram(ram, MAX_FIRMWARE_SIZE,&received_size);
    uart_puts("copied the data\r\n");
    if (rcv != 0) {
        uart_puts("Bootloader:c receive failed or canceled. Halting.error\r\n");
        while (1);
    }
    
    jump_to_application(RAM_APP_ADDR);
    
    while(1);
}

/* ============================================================
   JUMP TO APPLICATION IN RAM
   ============================================================ */
void jump_to_application(uint32_t app_addr)
{
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    SYSCFG->CFGR1 = (3 << SYSCFG_CFGR1_MEM_MODE_Pos);
    
    uint32_t new_msp = *(uint32_t*)app_addr;
    uint32_t new_pc  = *(uint32_t*)(app_addr + 4);
    
    __disable_irq();
    
    __set_MSP(new_msp);
    ((void (*)(void))new_pc)();
}

/* ============================================================
   USART1 GPIO Initialization
   PA9  -> USART1_TX (Alternate Function 1)
   PA10 -> USART1_RX (Alternate Function 1)
   ============================================================ */
void USART1_GPIOInit(void)
{
    GPIO_PinConfig_t gpio;
    
    RCC_PClkControl_GPIO(GPIOA, ENABLE);
    
    gpio.GPIO_PinNumber = 9;
    gpio.GPIO_PinMode   = 2;
    gpio.GPIO_PinSpeed  = 3;
    gpio.GPIO_PinPuPd   = 0;
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetAltFunction(GPIOA, 9, 1);
    
    gpio.GPIO_PinNumber = 10;
    gpio.GPIO_PinMode   = 2;
    gpio.GPIO_PinSpeed  = 3;
    gpio.GPIO_PinPuPd   = 0;
    GPIO_Init(GPIOA, &gpio);
    GPIO_SetAltFunction(GPIOA, 10, 1);
}
#endif
    
