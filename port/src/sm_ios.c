#include "rt.h"

// Win64 layout shared with the runtime's msvcp.c.
enum { STREAM_STATE = 0x10, EOF_BIT = 1, FAIL_BIT = 2, BAD_BIT = 4 };
void I_msvcp140_dll__eof_ios_base_std__QEBA_NXZ(CPU *c) {
    RET((rd32(A0 + STREAM_STATE) & EOF_BIT) != 0);
}
void I_msvcp140_dll__fail_ios_base_std__QEBA_NXZ(CPU *c) {
    RET((rd32(A0 + STREAM_STATE) & (FAIL_BIT | BAD_BIT)) != 0);
}
void I_msvcp140_dll___1__basic_ios_DU__char_traits_D_std___std__UEAA_XZ(CPU *c);
void I_msvcp140_dll___1__basic_ostream_DU__char_traits_D_std___std__UEAA_XZ(CPU *c);
void I_msvcp140_dll____D__basic_ostream_DU__char_traits_D_std___std__QEAAXXZ(CPU *c) {
    uint64_t ios = A0 + (int32_t)rd32(rd64(A0) + 4);
    I_msvcp140_dll___1__basic_ostream_DU__char_traits_D_std___std__UEAA_XZ(c);
    A0 = ios;
    I_msvcp140_dll___1__basic_ios_DU__char_traits_D_std___std__UEAA_XZ(c);
}
