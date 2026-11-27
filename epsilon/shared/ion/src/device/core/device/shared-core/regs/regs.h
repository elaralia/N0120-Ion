#pragma once

/* Compatibility header: the public n0120/config/ headers include
 * <regs/regs.h>, which lives in NumWorks' unpublished tree. The port uses
 * the SVD-generated classes in stm32h725/ instead (see drivers/mmio.h), so
 * this only provides the shared register base class those configs may
 * refer to. */

#include <shared/regs/register.h>
