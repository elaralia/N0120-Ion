#include "keyboard.h"

#include <config/port_board.h>
#include <ion/src/shared/keyboard.h>

#include "gpio.h"
#include "nvic.h"
#include "timing.h"

namespace Ion {
namespace Device {
namespace Keyboard {

namespace Config = Port::Board::Keyboard;
using Ion::Keyboard::State;

static_assert(Config::NumberOfRows == ION_KEYBOARD_ROWS, "keys.inc row count");
static_assert(Config::NumberOfColumns == ION_KEYBOARD_COLUMNS,
              "keys.inc column count");

constexpr uint32_t k_scanPeriodMs = 5;
/* A state must be seen on two consecutive scans (5-10 ms) to be reported. */
constexpr int k_debounceScans = 2;
/* Settling time between selecting a row and reading the columns. */
constexpr uint32_t k_rowSettleMicroseconds = 2;

static volatile bool s_pollingEnabled = false;
static uint64_t s_candidate = 0;
static int s_candidateCount = 0;

static bool configured() {
  if constexpr (!Config::Configured) {
    return false;
  }
  for (const auto& p : Config::RowPins) {
    if (!Port::Board::isValid(p)) {
      return false;
    }
  }
  for (const auto& p : Config::ColumnPins) {
    if (!Port::Board::isValid(p)) {
      return false;
    }
  }
  return true;
}

static void selectRow(int row, bool selected) {
  // Active low: a selected row is driven low, otherwise released (open drain)
  GPIO::write(Config::RowPins[row], selected != Config::ActiveLow);
}

void init() {
  if (!configured()) {
    return;
  }
  for (const auto& p : Config::RowPins) {
    GPIO::configureOutput(p, Config::ActiveLow, /*openDrain*/ true);
  }
  for (const auto& p : Config::ColumnPins) {
    GPIO::configureInput(p, Config::ActiveLow ? GPIO::Pull::Up : GPIO::Pull::Down);
  }
  if (Port::Board::isValid(Config::DedicatedOnOffPin)) {
    GPIO::configureInput(Config::DedicatedOnOffPin, Config::DedicatedOnOffActiveLow
                                                        ? GPIO::Pull::Up
                                                        : GPIO::Pull::Down);
  }
  Ion::Keyboard::resetMemoizedState();
  s_pollingEnabled = true;
}

void shutdown() {
  s_pollingEnabled = false;
  if (!configured()) {
    return;
  }
  for (const auto& p : Config::RowPins) {
    GPIO::configureAnalog(p);
  }
  for (const auto& p : Config::ColumnPins) {
    GPIO::configureAnalog(p);
  }
}

void setPollingEnabled(bool enabled) { s_pollingEnabled = enabled && configured(); }

State scanRaw() {
  if (!configured()) {
    return State(0);
  }
  uint64_t bits = 0;
  NVIC::CriticalSection cs;  // SVC scans and SysTick scans share the rows
  for (int r = 0; r < Config::NumberOfRows; r++) {
    selectRow(r, true);
    Ion::Timing::usleep(k_rowSettleMicroseconds);
    for (int c = 0; c < Config::NumberOfColumns; c++) {
      bool level = GPIO::read(Config::ColumnPins[c]);
      if (level != Config::ActiveLow) {
        bits |= uint64_t(1) << (r * Config::NumberOfColumns + c);
      }
    }
    selectRow(r, false);
  }
  if (Port::Board::isValid(Config::DedicatedOnOffPin)) {
    bool level = GPIO::read(Config::DedicatedOnOffPin);
    if (level != Config::DedicatedOnOffActiveLow) {
      bits |= uint64_t(1) << static_cast<int>(Ion::Keyboard::Key::OnOff);
    }
  }
  return State(bits & Ion::Keyboard::k_validMatrixKeysState);
}

void tick(uint32_t nowMs) {
  if (!s_pollingEnabled || (nowMs % k_scanPeriodMs) != 0) {
    return;
  }
  uint64_t state = scanRaw();
  if (state != s_candidate) {
    s_candidate = state;
    s_candidateCount = 1;
    return;
  }
  if (s_candidateCount < k_debounceScans) {
    s_candidateCount++;
    if (s_candidateCount == k_debounceScans) {
      // Pushes onto the queue only if it differs from the last pushed state,
      // and records Home/Back/OnOff for preemption.
      Ion::Keyboard::keyboardWasScanned(State(state));
    }
  }
}

bool prepareOnOffWakeUp(Port::Board::Pin* pin, bool* activeLow) {
  if (!configured()) {
    return false;
  }
  if (Port::Board::isValid(Config::DedicatedOnOffPin)) {
    *pin = Config::DedicatedOnOffPin;
    *activeLow = Config::DedicatedOnOffActiveLow;
    return true;
  }
  constexpr int key = static_cast<int>(Ion::Keyboard::Key::OnOff);
  constexpr int row = key / Config::NumberOfColumns;
  constexpr int column = key % Config::NumberOfColumns;
  for (int r = 0; r < Config::NumberOfRows; r++) {
    selectRow(r, r == row);
  }
  *pin = Config::ColumnPins[column];
  *activeLow = Config::ActiveLow;
  return true;
}

void endOnOffWakeUp() {
  if (!configured()) {
    return;
  }
  for (int r = 0; r < Config::NumberOfRows; r++) {
    selectRow(r, false);
  }
}

uint64_t scanSVC() { return static_cast<uint64_t>(Ion::Keyboard::scan()); }

uint64_t popStateSVC() { return static_cast<uint64_t>(Ion::Keyboard::popState()); }

}  // namespace Keyboard
}  // namespace Device
}  // namespace Ion

namespace Ion {
namespace Keyboard {

/* Fresh scan for the userland (Python's ion.keydown, the hardware test). The
 * result also feeds the queue so no transition is lost. */
State scan(bool forPython) {
  (void)forPython;
  State state = Device::Keyboard::scanRaw();
  keyboardWasScanned(state);
  return state;
}

}  // namespace Keyboard
}  // namespace Ion
