/* QEMU harness: userland SVC stubs, written exactly like Epsilon's
 * (shared/ion/src/device/userland/drivers/*.cpp) with the macros of
 * shared/drivers/svcall.h. Kept in their own translation unit, as upstream
 * does (-fno-lto for its stub files): see test_userland.cpp. */

#include <kandinsky/rect.h>
#include <stdint.h>

#include "../../../epsilon/shared/ion/src/device/userland/drivers/svcall.h"
#include "test_shared.h"

namespace U {
int SVC_ATTRIBUTES add4(int a, int b, int c, int d) { SVC_RETURNING_R0(0, int) }
uint64_t SVC_ATTRIBUTES big() { SVC_RETURNING_R0R1(1, uint64_t) }
float SVC_ATTRIBUTES mulf(float a, float b) { SVC_RETURNING_S0(2, float) }
uint32_t SVC_ATTRIBUTES rectArea(KDRect r, const uint16_t* p) { SVC_RETURNING_R0(3, uint32_t) }
// Same pattern as userland/drivers/keyboard.cpp: R0R1 into a class type
uint64_t SVC_ATTRIBUTES scanLike() { SVC_RETURNING_R0R1(4, TestState) }
void SVC_ATTRIBUTES clobber() { SVC_RETURNING_VOID(5) }
uint32_t SVC_ATTRIBUTES unimplementedHits(int n) { SVC_RETURNING_R0(6, uint32_t) }
uint32_t SVC_ATTRIBUTES invalidNumber() { SVC_RETURNING_R0(7, uint32_t) }
float SVC_ATTRIBUTES mixed(uint16_t a, float b, int c, float d) { SVC_RETURNING_S0(15, float) }
bool SVC_ATTRIBUTES keyBit(TestState s, bool flag) { SVC_RETURNING_R0(16, bool) }
uint64_t SVC_ATTRIBUTES unimplemented25() { SVC_RETURNING_R0R1(25, uint64_t) }
void SVC_ATTRIBUTES outOfRange() { SVC_RETURNING_VOID(61) }
void SVC_ATTRIBUTES armAsyncLoad(int ticks) { SVC_RETURNING_VOID(17) }
}  // namespace U

