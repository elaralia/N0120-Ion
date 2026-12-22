#pragma once

#include <config/port_board.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace PWM {

/* Hardware PWM on an STM32H725 timer channel (RM0468 §38-41).
 * Supported: TIM1/8 (advanced, incl. CHxN outputs), TIM2-5/23/24 (32-bit or
 * 16-bit general purpose), TIM12-17. The channel's pin is switched to its
 * alternate function (see the datasheet's AF table, or the snapshot's
 * AFRL/AFRH for the official firmware's choice). */
using Output = Port::Board::PWMOutput;

bool isValid(const Output& o);
/* Start the timer at `frequencyHz` (if not already running at another
 * frequency on another channel, the first init wins) with duty 0. */
bool init(const Output& o, uint32_t frequencyHz);
/* duty in [0, 1] */
void setDuty(const Output& o, float duty);
/* Output off, pin back to analog. Stops the timer if no channel is left. */
void shutdown(const Output& o);

}  // namespace PWM
}  // namespace Device
}  // namespace Ion
