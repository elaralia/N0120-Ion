#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Reset handler (boot/rt0.cpp). */
void start(void);

/* SVCall entry point (drivers/svcall_handler_as.S). */
void svcall_handler_as(void);

/* Fault and default handlers (drivers/debug.cpp). */
void hard_fault_handler(void);
void mem_manage_handler(void);
void bus_fault_handler(void);
void usage_fault_handler(void);
void default_irq_handler(void);

/* Weak defaults in debug.cpp (record a fault and halt). */
void nmi_handler(void);
void debug_monitor_handler(void);

void pendsv_handler(void);   // circuit breaker, drivers/circuit_breaker_as.S
void systick_handler(void);  // time base, drivers/timing.cpp

/* Deferred-work software interrupt (drivers/events.cpp, NVIC::DeferredIRQn). */
void deferred_irq_handler(void);

#ifdef __cplusplus
}
#endif
