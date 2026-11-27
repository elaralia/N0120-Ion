/* Kernel initialisation vector for the STM32H725 (Cortex-M7).
 *
 * INITIALISATION_VECTOR_SIZE (config/boot.h) is 0x91 = 145 entries: the 16
 * Cortex-M system exceptions plus IRQ 0..128 (up to DMAMUX2_OVR). It is the
 * size upstream reserves, and it must stay in sync with the alignment
 * assertion in flash/kernel_shared.ld.
 *
 * The table is linked in SRAM and loaded in flash right after the kernel
 * header. start() copies it to SRAM and points VTOR at it.
 *
 * To hook a peripheral interrupt, define a handler and put it at
 * [16 + IRQn] below. IRQ numbers are in the STM32H725 SVD (and RM0468,
 * table "NVIC"). */

#include <config/boot.h>

#include "isr.h"

typedef void (*ISR)(void);

extern const void* _main_stack_start;

ISR InitialisationVector[INITIALISATION_VECTOR_SIZE]
    __attribute__((section(".isr_vector_table"), used)) = {
        [0] = (ISR)&_main_stack_start,  // Initial main stack pointer
        [1] = start,                    // Reset
        [2] = nmi_handler,              // NMI
        [3] = hard_fault_handler,       // HardFault
        [4] = mem_manage_handler,       // MemManage
        [5] = bus_fault_handler,        // BusFault
        [6] = usage_fault_handler,      // UsageFault
        [7 ... 10] = 0,                 // Reserved
        [11] = svcall_handler_as,       // SVCall (userland -> kernel ABI)
        [12] = debug_monitor_handler,   // DebugMonitor
        [13] = 0,                       // Reserved
        [14] = pendsv_handler,          // PendSV
        [15] = systick_handler,         // SysTick
        [16 ...(INITIALISATION_VECTOR_SIZE - 1)] = default_irq_handler,
        /* IRQ 115 (SWPMI1, unused by the calculator) is the kernel's
         * software-triggered deferred-work interrupt: see drivers/nvic.h. */
        [16 + 115] = deferred_irq_handler,
};
