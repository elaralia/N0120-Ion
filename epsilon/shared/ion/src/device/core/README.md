# N0120-Ion kernel port (`shared/ion/src/device/core`)

NumWorks does not publish this directory. Here it holds a from-scratch Ion
kernel for the N0120 (STM32H725). It is included from
`shared/ion/epsilon.device.mak` through `port.kernel.mak`.

- `port.kernel.mak`: sources, linker scripts and include paths of the
  `kernel` goal (`make -C epsilon PLATFORM=n0120 kernel.A.elf`)
- `device/kernel/`: reset path, vector table, SVC dispatch and table,
  every driver, userland launch, fault capture
- `device/include/n0120/config/port_board.h`: pins and other board facts;
  each driver stays inert until its section is marked `Configured`
- `device/shared-core/regs/`: generated STM32H725 register classes
  (`tools/n0120/gen-registers.sh`)

The directory names follow the include paths upstream's makefiles already
pass (`-I.../core/device`, `-I.../core/device/shared-core`), so code can be
organised the way NumWorks' private tree is.

See `PORTING.md` at the repository root.
