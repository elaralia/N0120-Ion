#pragma once

/* N0120 board description for the kernel port.
 *
 * Everything that depends on the PCB lives here: pins, which ADC channel
 * measures the battery, how the LCD is wired, and so on. NumWorks does not
 * publish the N0120 schematics, so these values have to be recovered from
 * the running official firmware (`make snapshot`, see PORTING.md) and by
 * probing.
 *
 * SAFETY: every subsystem has a `Configured` flag. While it is false, the
 * driver is compiled (and type-checked) but never touches the hardware: it
 * reports neutral values (no key pressed, battery full, ...). This avoids
 * driving pins as outputs before we know what they are connected to.
 * Flip a flag to true only after filling in and checking that section.
 *
 * N0120_PORT_FAKE_BOARD=1 (make kernel-fakeboard) builds with plausible but
 * INVENTED values and every flag set, only to measure code size. Such a
 * kernel must never be flashed; tools/n0120/check-kernel.py refuses it. */

#include <stddef.h>
#include <stdint.h>

#ifndef N0120_PORT_FAKE_BOARD
#define N0120_PORT_FAKE_BOARD 0
#endif
#ifndef N0120_PORT_FAKE_DISPLAY_SPI
#define N0120_PORT_FAKE_DISPLAY_SPI 0
#endif

namespace Ion {
namespace Device {
namespace Port {
namespace Board {

constexpr bool FakeBoard = N0120_PORT_FAKE_BOARD;

/* GPIO pin. Ports A..K map to 0..10 (STM32H725 has no port I on the
 * packages NumWorks could use, but the index is kept for addressing). */
struct Pin {
  uint8_t port;
  uint8_t number;
  constexpr bool operator==(const Pin& o) const {
    return port == o.port && number == o.number;
  }
};
enum Port : uint8_t { PA = 0, PB, PC, PD, PE, PF, PG, PH, PI, PJ, PK };
constexpr Pin NoPin = {0xFF, 0xFF};
constexpr bool isValid(Pin p) { return p.port <= PK && p.number < 16; }

/* A timer PWM output (drivers/pwm.cpp): timer number (1, 2, 3, ... 24),
 * channel 1-4, whether the pin is the complementary CHxN output, output
 * polarity, the pin and its alternate function number (datasheet AF table). */
struct PWMOutput {
  uint8_t timer;
  uint8_t channel;
  bool complementary;
  bool activeLow;
  Pin pin;
  uint8_t alternateFunction;
};
constexpr PWMOutput NoPWM = {0, 0, false, false, NoPin, 0};

// Clocks ---------------------------------------------------------------------

namespace Clocks {
/* HSE crystal frequency, only needed if the bootloader clocks the PLL from
 * HSE (RCC_PLLCKSELR.PLLSRC = 2 in the snapshot). 0 = unknown: the kernel
 * then measures the core clock against the internal 64 MHz HSI. */
constexpr uint32_t HSEFrequency = 0;
}  // namespace Clocks

// Keyboard -------------------------------------------------------------------

namespace Keyboard {
constexpr bool Configured = FakeBoard;
constexpr int NumberOfRows = 9;     // ION_KEYBOARD_ROWS
constexpr int NumberOfColumns = 6;  // ION_KEYBOARD_COLUMNS

/* Rows are driven (one at a time) and columns are read. Row r / column c is
 * the key at (r, c) in shared/ion/include/ion/keyboard/epsilon/ion/keys.inc,
 * e.g. row 1 column 0 is Home.
 * In the snapshot, rows are typically outputs (MODER=01, open-drain OTYPER=1)
 * and columns inputs with pull-ups (MODER=00, PUPDR=01). */
#if N0120_PORT_FAKE_BOARD
constexpr Pin RowPins[NumberOfRows] = {{PB, 1}, {PB, 2}, {PB, 3}, {PB, 4}, {PB, 5},
                                       {PB, 6}, {PB, 7}, {PB, 8}, {PB, 9}};
constexpr Pin ColumnPins[NumberOfColumns] = {{PC, 0}, {PC, 1}, {PC, 2},
                                             {PC, 3}, {PC, 4}, {PC, 5}};
#else
constexpr Pin RowPins[NumberOfRows] = {NoPin, NoPin, NoPin, NoPin, NoPin,
                                       NoPin, NoPin, NoPin, NoPin};
constexpr Pin ColumnPins[NumberOfColumns] = {NoPin, NoPin, NoPin,
                                             NoPin, NoPin, NoPin};
#endif
/* Active level: rows are pulled low to select them and a pressed key reads
 * low on its column (pull-up). Set false if the board uses the opposite. */
constexpr bool ActiveLow = true;
/* Some boards wire ON/OFF to its own pin (e.g. a wake-up capable pin)
 * instead of the matrix. NoPin = OnOff is in the matrix at (1, 2). */
constexpr Pin DedicatedOnOffPin = NoPin;
constexpr bool DedicatedOnOffActiveLow = true;
}  // namespace Keyboard

// Display --------------------------------------------------------------------

namespace Display {
constexpr bool Configured = FakeBoard;

/* Bus between the MCU and the LCD controller (drivers/display_link.cpp):
 *   FMC8080  8080-style parallel bus on the FMC, 16- or 8-bit (the N0110)
 *   SPI4Wire MIPI DBI type C option 3: SCK, MOSI (+ optional MISO for
 *            read-back), a D/CX GPIO and an optional chip-select GPIO
 * Either way the controller is driven with MIPI DCS commands. */
enum class Bus : uint8_t { FMC8080, SPI4Wire };
#if N0120_PORT_FAKE_DISPLAY_SPI
constexpr Bus PanelBus = Bus::SPI4Wire;
#else
constexpr Bus PanelBus = Bus::FMC8080;
#endif

/* FMC: the bootloader has already configured the FMC bank and its pins (the
 * logo is on screen). The command/data selection (D/CX) is an address line:
 * writes to CommandAddress send commands, writes to DataAddress send data.
 * In the snapshot: FMC_BCR1 (bank 1 = 0x60000000), and which FMC_Ax pin is in
 * alternate function 12. For a 16-bit bus, Ax selects address bit (x + 1). */
constexpr uint32_t CommandAddress = FakeBoard ? 0x60000000 : 0;
constexpr uint32_t DataAddress = FakeBoard ? 0x60020000 : 0;
constexpr bool BusIs16Bit = true;

/* SPI: instance 1..6. If the bootloader left that SPI enabled as a master,
 * its configuration (clock, mode) is kept and only the GPIOs below are used;
 * otherwise it is set up from these values. */
constexpr int SPIInstance = FakeBoard ? 4 : 0;
constexpr Pin SPISCKPin = FakeBoard ? Pin{PE, 12} : NoPin;
constexpr Pin SPIMOSIPin = FakeBoard ? Pin{PE, 14} : NoPin;
constexpr Pin SPIMISOPin = NoPin;  // read-back (pullRect) only if wired
constexpr uint8_t SPIAlternateFunction = 5;
constexpr uint8_t SPIBaudRateExponent = 2;  // f = spi_ker_ck / 2^(n + 1), MBR
constexpr bool SPIMode3 = false;            // CPOL = CPHA = 1 (else mode 0)
constexpr Pin DataCommandPin = FakeBoard ? Pin{PE, 15} : NoPin;  // D/CX
constexpr Pin ChipSelectPin = FakeBoard ? Pin{PE, 11} : NoPin;   // active low

/* Pixel read-back (pullRect: screenshots, POST). MIPI DCS controllers send
 * dummy data first, then either RGB565 (2 bytes) or RGB666 (3 bytes, 6-bit
 * components left-aligned) per pixel. On a 16-bit FMC bus RGB666 comes as
 * 2 pixels in 3 words. */
enum class ReadFormat : uint8_t { RGB565, RGB666Packed };
constexpr ReadFormat PixelReadFormat = ReadFormat::RGB666Packed;
constexpr int DummyReadsBeforePixels = 1;  // bus reads (words or bytes)

/* Tearing effect output of the panel (vblank), NoPin if not wired. */
constexpr Pin TearingEffectPin = FakeBoard ? Pin{PB, 11} : NoPin;

/* Optional hardware reset line (active low), used only by the init
 * sequence below. */
constexpr Pin ResetPin = NoPin;

/* The bootloader normally initialises the panel (it draws the logo), so the
 * kernel does not. Set RunInitSequence for a bootloader that does not, or
 * to change the panel setup. Format: command, number of data bytes, data
 * bytes..., delay in ms after the command. This default is the generic
 * part of every DCS panel bring-up; real panels usually also want their
 * vendor power/gamma commands. */
constexpr bool RunInitSequence = false;
constexpr uint8_t InitSequence[] = {
    0x01, 0, 150,                 // SWRESET
    0x11, 0, 120,                 // SLPOUT
    0x3A, 1, 0x55, 0,             // COLMOD: 16 bits per pixel
    0x36, 1, 0x60, 0,             // MADCTL: landscape (MV | MX), RGB order
    0x21, 0, 0,                   // INVON (most IPS panels need it)
    0x29, 0, 20,                  // DISPON
};

/* Panel geometry as seen by the controller. If the controller is natively
 * portrait (240x320), the bootloader's MADCTL rotation already makes it
 * 320x240; the driver just uses column = x, row = y. */
constexpr int Width = 320;
constexpr int Height = 240;
}  // namespace Display

// Backlight ------------------------------------------------------------------

namespace Backlight {
constexpr bool Configured = FakeBoard;
/* GPIOOnOff: a single enable pin (on/off only).
 * PulseCount: 1-wire "pulse to step" LED drivers (RT9365/AW9364-like, used
 * on the N0110): N falling edges select the N-th lower level, wrapping.
 * PWM: a timer channel drives the LED driver's enable/dimming input. */
enum class Mode : uint8_t { GPIOOnOff, PulseCount, PWM };
constexpr Mode DriverMode = Mode::PulseCount;
constexpr Pin EnablePin = FakeBoard ? Pin{PC, 6} : NoPin;  // GPIOOnOff, PulseCount
constexpr int NumberOfLevels = 16;                           // PulseCount
constexpr PWMOutput PWMChannel = NoPWM;                      // PWM
constexpr uint32_t PWMFrequency = 20000;                     // PWM, Hz
}  // namespace Backlight

// LED --------------------------------------------------------------------------

namespace LED {
constexpr bool Configured = FakeBoard;
/* RGB LED, either:
 *   GPIO: one GPIO per channel, 16-level software PWM from SysTick;
 *   TimerPWM: one timer channel per colour (smooth, no CPU cost). */
enum class Drive : uint8_t { GPIO, TimerPWM };
constexpr Drive LEDDrive = FakeBoard ? Drive::TimerPWM : Drive::GPIO;
constexpr Pin RedPin = FakeBoard ? Pin{PB, 0} : NoPin;
constexpr Pin GreenPin = FakeBoard ? Pin{PB, 12} : NoPin;
constexpr Pin BluePin = FakeBoard ? Pin{PB, 13} : NoPin;
constexpr bool ActiveHigh = true;  // GPIO drive
constexpr PWMOutput RedPWM = FakeBoard ? PWMOutput{3, 3, false, false, {PB, 0}, 2} : NoPWM;
constexpr PWMOutput GreenPWM = FakeBoard ? PWMOutput{3, 2, false, false, {PB, 5}, 2} : NoPWM;
constexpr PWMOutput BluePWM = FakeBoard ? PWMOutput{3, 4, false, false, {PB, 1}, 2} : NoPWM;
constexpr uint32_t PWMFrequency = 1000;  // Hz
}  // namespace LED

// Battery ----------------------------------------------------------------------

namespace Battery {
constexpr bool Configured = FakeBoard;
/* ADC instance (1, 2 or 3) and input channel measuring Vbat through a
 * divider. In the snapshot: the ADCx_SQR1.SQ1 / PCSEL bits the official
 * kernel left behind, and which GPIO is in analog mode (MODER=11). */
constexpr int ADCInstance = 1;
constexpr int ADCChannel = FakeBoard ? 3 : 0;
/* Vbat = ADC voltage * DividerRatio. Calibrate with a multimeter. */
constexpr float DividerRatio = 2.0f;
constexpr float ADCReferenceVoltage = 3.3f;  // VREF+ (usually VDDA)
constexpr Pin ChargingPin = FakeBoard ? Pin{PE, 3} : NoPin;
constexpr bool ChargingActiveLow = true;  // typical charger "CHG" open drain
}  // namespace Battery

// USB --------------------------------------------------------------------------

namespace USB {
/* OTG_HS with its embedded full-speed PHY: PA11 = DM, PA12 = DP (AF10) are
 * fixed by the STM32H725. VBUS sensing is usually PA9 (as on the N0110):
 * check it is an input in the snapshot before enabling. */
constexpr bool Configured = FakeBoard;
constexpr Pin VbusPin = {PA, 9};
constexpr Pin DMPin = {PA, 11};
constexpr Pin DPPin = {PA, 12};
}  // namespace USB

// Power ------------------------------------------------------------------------

namespace Power {
constexpr bool Configured = FakeBoard;
/* Wake-up pin used to leave Standby with the ON/OFF key: WKUP1..6 of the
 * STM32H725 (PA0, PA2, PI8, PC13, PI11, PC1). 0 = none: standby falls back
 * to the (less frugal) suspend loop. */
constexpr int WakeUpPinIndex = FakeBoard ? 1 : 0;
constexpr bool WakeUpOnRisingEdge = false;
}  // namespace Power

// Device identity ----------------------------------------------------------------

namespace Identity {
/* FCC identifier string returned by Ion::fccId(). NumWorks' grantee code is
 * 2ALWP; check the label on the back of your calculator. */
constexpr const char FCCID[] = "2ALWP-N0120";
/* PCB revision reported by Ion::pcbVersion() ("xx.yy" from 4 digits).
 * Upstream reads it from OTP; 0 means "unknown". */
constexpr uint32_t PCBVersion = 0;
}  // namespace Identity

}  // namespace Board
}  // namespace Port
}  // namespace Device
}  // namespace Ion
