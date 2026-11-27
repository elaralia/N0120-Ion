# GDB helpers for the N0120-Ion kernel port.
# Loaded by tools/n0120/gdb.sh; can also be sourced by hand:
#   (gdb) source tools/n0120/gdb/n0120-kernel.gdb

set pagination off
set confirm off
set print pretty on
# The kernel is linked at 0x9xxxxxxx and its RAM at 0x2403F000: let GDB
# read anything, OpenOCD has no memory map (gdb_memory_map disable).
set mem inaccessible-by-default off
# Code runs from the external flash: only hardware breakpoints work. OpenOCD
# already forces them (gdb_breakpoint_override hard); this keeps GDB honest.
set breakpoint auto-hw on

define n0120-help
  echo n0120-attach          halt without reset and show slot headers\n
  echo n0120-reset-kernel    reset, run the bootloader, stop at kernel start()\n
  echo n0120-fault           decode the last fault recorded by the kernel\n
  echo n0120-svc-report      SVCs the userland called that are still stubs\n
  echo n0120-launch          why the userland was / was not started\n
  echo n0120-status          clocks, flash, circuit breaker, events, launch, MPU\n
  echo n0120-suspend         Stop-mode statistics\n
  echo n0120-userland-syms   load userland.A.elf symbols (slot A)\n
  echo n0120-regs            load STM32H725 register helpers (showRCC_CR, ...)\n
end
document n0120-help
List the N0120 kernel helper commands.
end

define n0120-attach
  monitor n0120_attach
end
document n0120-attach
Halt the core without resetting it (keeps the bootloader's clock and OCTOSPI
setup) and print the kernel/userland header magics of both slots.
end

define n0120-reset-kernel
  # The FPB on Cortex-M7 can match 0x9xxxxxxx addresses, so this hardware
  # breakpoint survives the reset even though the external flash is not
  # mapped yet when the bootloader starts.
  hbreak start
  monitor reset run
  echo Waiting for the bootloader to jump to the kernel...\n
  continue
end
document n0120-reset-kernel
Reset the calculator, let the bootloader run and stop at the kernel reset
handler (start). Equivalent to: hbreak start; monitor reset run; continue.
end

define n0120-fault
  set $f = 'Ion::Device::Debug::g_lastFault'
  if $f.kind == 0
    echo No fault recorded.\n
  else
    printf "kind %u (2 NMI 3 Hard 4 MemManage 5 Bus 6 Usage 11 SVC-misuse 165 assert 255 unhandled IRQ)\n", $f.kind
    printf "IPSR %u (IRQn = IPSR-16)   EXC_RETURN 0x%08x  (bit2: %s stack)\n", $f.ipsr, $f.excReturn, ($f.excReturn & 4) ? "process/userland" : "main/kernel"
    printf "pc 0x%08x  lr 0x%08x  xpsr 0x%08x  sp 0x%08x\n", $f.pc, $f.lr, $f.xpsr, $f.stackPointer
    printf "r0 0x%08x  r1 0x%08x  r2 0x%08x  r3 0x%08x  r12 0x%08x\n", $f.r0, $f.r1, $f.r2, $f.r3, $f.r12
    printf "CFSR 0x%08x  HFSR 0x%08x  MMFAR 0x%08x  BFAR 0x%08x\n", $f.cfsr, $f.hfsr, $f.mmfar, $f.bfar
    if $f.cfsr & 0x01
      echo   MemManage: IACCVIOL instruction access violation\n
    end
    if $f.cfsr & 0x02
      echo   MemManage: DACCVIOL data access violation\n
    end
    if $f.cfsr & 0x80
      echo   MemManage: MMFAR valid\n
    end
    if $f.cfsr & 0x100
      echo   BusFault: IBUSERR instruction bus error\n
    end
    if $f.cfsr & 0x200
      echo   BusFault: PRECISERR precise data bus error\n
    end
    if $f.cfsr & 0x400
      echo   BusFault: IMPRECISERR imprecise data bus error\n
    end
    if $f.cfsr & 0x8000
      echo   BusFault: BFAR valid\n
    end
    if $f.cfsr & 0x10000
      echo   UsageFault: UNDEFINSTR\n
    end
    if $f.cfsr & 0x20000
      echo   UsageFault: INVSTATE (Thumb bit clear?)\n
    end
    if $f.cfsr & 0x40000
      echo   UsageFault: INVPC\n
    end
    if $f.cfsr & 0x80000
      echo   UsageFault: NOCP (FPU disabled?)\n
    end
    if $f.cfsr & 0x2000000
      echo   UsageFault: DIVBYZERO\n
    end
    if $f.hfsr & 0x40000000
      echo   HardFault: FORCED (escalated configurable fault)\n
    end
    if $f.kind == 0xA5
      printf "Assertion failed: %s (%s:%d)\n", $f.assertExpression, $f.assertFile, $f.assertLine
    else
      info symbol $f.pc
    end
  end
end
document n0120-fault
Print Ion::Device::Debug::g_lastFault (filled by the kernel fault handlers
and by failed assertions) with the CFSR/HFSR bits decoded.
end

define n0120-svc-report
  set $i = 0
  set $any = 0
  while $i < sizeof(g_unimplementedSVCHits)
    if g_unimplementedSVCHits[$i] != 0
      printf "SVC %2d called %3u time(s) (255 = saturated)\n", $i, g_unimplementedSVCHits[$i]
      set $any = 1
    end
    set $i = $i + 1
  end
  if $any == 0
    echo No unimplemented SVC called yet.\n
  end
  printf "Last SVC: %u. Numbers: epsilon/shared/ion/src/device/shared/drivers/svcall.h\n", g_currentSVC
  if g_invalidSVCNumber != 0xFFFFFFFF
    printf "Out-of-range SVC number seen: %u\n", g_invalidSVCNumber
  end
end
document n0120-svc-report
List the SVC numbers the userland invoked that still hit svc_unimplemented.
end

define n0120-launch
  p 'Ion::Device::Userland::g_launchStatus'
end
document n0120-launch
Show whether the kernel started the userland, or why it refused.
end

define n0120-status
  echo --- clocks (how the core frequency was found)\n
  p 'Ion::Device::Clocks::g_clockSource'
  printf "core %u Hz, hclk %u Hz, apb1 %u Hz, measured %u Hz, inferred HSE %u Hz\n", 'Ion::Device::Clocks::g_coreHz', 'Ion::Device::Clocks::g_hclkHz', 'Ion::Device::Clocks::g_apb1Hz', 'Ion::Device::Clocks::g_measuredCoreHz', 'Ion::Device::Clocks::g_hseHz'
  echo --- external flash: last erase/program outcome\n
  p 'Ion::Device::Flash::g_lastStatus'
  echo --- circuit breaker\n
  p 'Ion::Device::CircuitBreaker::s_status'
  p 'Ion::Device::CircuitBreaker::s_locks'
  echo --- events / stall detection\n
  p 'Ion::Device::Events::s_stalling'
  p 'Ion::Device::Events::s_waitingForEvent'
  echo --- userland launch\n
  p 'Ion::Device::Userland::g_launchStatus'
  printf "bootloader trampoline entries valid: %u / 15 (userland memcpy & co. need them)\n", 'Ion::Device::Userland::g_validTrampolineEntries'
  echo --- MPU (needs a live target)\n
  printf "MPU_CTRL 0x%x (5 = enabled with default map for privileged code)\n", *(unsigned int*)0xE000ED94
end
document n0120-status
Print the kernel's diagnostic globals: clock source and frequencies, the
last external-flash operation result, circuit-breaker state and whether the
userland is considered stalling.
end

define n0120-suspend
  printf "Stop-mode periods %u, clock restore timeouts %u\n", 'Ion::Device::StopMode::g_stopCount', 'Ion::Device::StopMode::g_clockRestoreFailures'
end
document n0120-suspend
Stop-mode statistics (only linked once the keyboard is configured: Stop
mode needs the ON/OFF key as wake-up source).
end

define n0120-userland-syms
  add-symbol-file epsilon/epsilon/output/release/n0120/userland.A.elf
end
document n0120-userland-syms
Add the slot A userland symbols (release build) on top of the kernel's.
Use add-symbol-file by hand for slot B or debug builds.
end

define n0120-regs
  source epsilon/tools/gdb/stm32h725.gdb
end
document n0120-regs
Source upstream's generated STM32H725 register helpers
(getRCC_CR / setRCC_CR / showRCC_CR ...). Large: takes a few seconds.
end
