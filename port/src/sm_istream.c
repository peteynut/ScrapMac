// Project-local MSVCP140 narrow-stream imports. Keep the framework's sentry
// and streambuf operations so file refills and tied streams use guest vtables.
#include "rt.h"
#include <float.h>
#include <string.h>
#include <math.h>

#define STREAM_OP(tag) I_msvcp140_dll___5__basic_istream_DU__char_traits_D_std___std__QEAAAEAV01_##tag##_Z
#define ISTREAM(tag) I_msvcp140_dll__##tag
#define BUFFER_OP(op) I_msvcp140_dll__##op##___basic_streambuf_DU__char_traits_D_std___std__QEAAHXZ
extern void ISTREAM(_Ipfx___basic_istream_DU__char_traits_D_std___std__QEAA_N_N_Z)(CPU *);
extern void BUFFER_OP(sgetc)(CPU *);
extern void BUFFER_OP(snextc)(CPU *);
extern void BUFFER_OP(sbumpc)(CPU *);
extern void STREAM_OP(AEAN)(CPU *);

enum { IS_COUNT = 8, IOS_STATE = 0x10, IOS_FLAGS = 0x18, IOS_BUFFER = 0x48 };
enum { IS_EOF = 1, IS_FAIL = 2, IS_BAD = 4, IS_DEC = 0x200, IS_OCT = 0x400, IS_HEX = 0x800 };

static uint64_t input_ios(uint64_t in) {
    return in + (int64_t)(int32_t)rd32(rd64(in) + 4);
}
static void input_state(uint64_t ios, uint32_t bits) {
    wr32(ios + IOS_STATE, rd32(ios + IOS_STATE) | bits);
}
static int input_prefix(CPU *c, uint64_t in, int unformatted) {
    c->rcx = in;
    c->rdx = unformatted;
    ISTREAM(_Ipfx___basic_istream_DU__char_traits_D_std___std__QEAA_N_N_Z)(c);
    return (uint8_t)c->rax;
}
static int input_char(CPU *c, uint64_t buf, gfn method) {
    c->rcx = buf;
    method(c);
    return (int32_t)c->rax;
}
static int digit_value(int ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return 16;
}

static void extract_integer(CPU *c, int signed_value, int wide) {
    const uint64_t in = A0, dst = A1, ios = input_ios(in);
    if (input_prefix(c, in, 0)) {
        const uint64_t buf = rd64(ios + IOS_BUFFER);
        const uint32_t flags = rd32(ios + IOS_FLAGS) & (IS_DEC | IS_OCT | IS_HEX);
        int base = flags == IS_DEC ? 10 : flags == IS_HEX ? 16 : flags == IS_OCT ? 8 : 0;
        int ch = input_char(c, buf, BUFFER_OP(sgetc));
        const int negative = ch == '-';
        if (negative || ch == '+') ch = input_char(c, buf, BUFFER_OP(snextc));
        int have_digit = 0, overflow = 0;
        if (ch == '0' && (!base || base == 16)) {
            ch = input_char(c, buf, BUFFER_OP(snextc));
            if (ch == 'x' || ch == 'X') {
                base = 16;
                ch = input_char(c, buf, BUFFER_OP(snextc));
            } else {
                if (!base) base = 8;
                have_digit = 1;
            }
        }
        if (!base) base = 10;
        const uint64_t max = signed_value ? (uint64_t)INT32_MAX + negative : wide ? UINT64_MAX : UINT32_MAX;
        uint64_t value = 0;
        for (int d; (d = digit_value(ch)) < base; ch = input_char(c, buf, BUFFER_OP(snextc))) {
            have_digit = 1;
            if (value > (max - d) / base) overflow = 1;
            if (!overflow) value = value * base + d;
        }
        if (overflow) value = max;
        if (negative && (signed_value || !overflow)) value = 0 - value;
        if (wide) wr64(dst, value);
        else wr32(dst, (uint32_t)value);
        input_state(ios, (ch == EOF ? IS_EOF : 0) | ((!have_digit || overflow) ? IS_FAIL : 0));
    }
    RET(in);
}

void STREAM_OP(AEAI)(CPU *c) { extract_integer(c, 0, 0); } // unsigned int
void STREAM_OP(AEAH)(CPU *c) { extract_integer(c, 1, 0); } // int
void STREAM_OP(AEA_K)(CPU *c) { extract_integer(c, 0, 1); } // unsigned long long

void STREAM_OP(AEAM)(CPU *c) {
    const uint64_t in = A0, dst = A1, ios = input_ios(in);
    double d = 0;
    c->rdx = G(&d);
    STREAM_OP(AEAN)(c); // framework's C-locale double parser
    if (!(rd32(ios + IOS_STATE) & (IS_FAIL | IS_BAD))) {
        if (fabs(d) > FLT_MAX) {
            d = copysign(FLT_MAX, d);
            input_state(ios, IS_FAIL);
        }
        float value = (float)d;
        memcpy(PTR(dst), &value, sizeof value);
    }
    RET(in);
}

void STREAM_OP(P6AAEAVios_base_1_AEAV21__Z)(CPU *c) {
    const uint64_t in = A0, manip = A1, ios = input_ios(in);
    guest_call(c, manip, 1, &ios);
    RET(in);
}

// Unformatted input. _Chcount belongs to the istream subobject, not the
// shared virtual basic_ios. A delimiter counts as extracted in getline.
#define INPUT_METHOD(name, tag) I_msvcp140_dll__##name##___basic_istream_DU__char_traits_D_std___std__##tag
enum { V_XSGETN = 8, V_SEEKOFF = 10, V_SEEKPOS = 11, MODE_IN = 1, DIR_CUR = 1 };

static int read_one(CPU *c, int consume) {
    const uint64_t in = A0, ios = input_ios(in);
    wr64(in + IS_COUNT, 0);
    if (!input_prefix(c, in, 1)) return EOF;
    int ch = input_char(c, rd64(ios + IOS_BUFFER), consume ? BUFFER_OP(sbumpc) : BUFFER_OP(sgetc));
    if (ch == EOF) input_state(ios, IS_EOF | (consume ? IS_FAIL : 0));
    else if (consume) wr64(in + IS_COUNT, 1);
    return ch;
}

void INPUT_METHOD(peek, QEAAHXZ)(CPU *c) { RET((uint32_t)read_one(c, 0)); }
void INPUT_METHOD(get, QEAAHXZ)(CPU *c) { RET((uint32_t)read_one(c, 1)); }

void INPUT_METHOD(read, QEAAAEAV12_PEAD_J_Z)(CPU *c) {
    const uint64_t in = A0, dst = A1, ios = input_ios(in);
    const int64_t want = (int64_t)A2;
    wr64(in + IS_COUNT, 0);
    if (input_prefix(c, in, 1) && want > 0) {
        const uint64_t buf = rd64(ios + IOS_BUFFER);
        const uint64_t args[] = { buf, dst, (uint64_t)want };
        uint64_t got = guest_call(c, rd64(rd64(buf) + 8 * V_XSGETN), 3, args);
        wr64(in + IS_COUNT, got);
        if (got != (uint64_t)want) input_state(ios, IS_EOF | IS_FAIL);
    }
    RET(in);
}

void INPUT_METHOD(getline, QEAAAEAV12_PEAD_J_Z)(CPU *c) {
    const uint64_t in = A0, dst = A1, ios = input_ios(in);
    const int64_t capacity = (int64_t)A2;
    int64_t length = 0, extracted = 0;
    wr64(in + IS_COUNT, 0);
    if (input_prefix(c, in, 1)) {
        const uint64_t buf = rd64(ios + IOS_BUFFER);
        int ch = input_char(c, buf, BUFFER_OP(sgetc));
        while (ch != EOF && ch != '\n' && capacity > length + 1) {
            wr8(dst + length++, (uint8_t)ch);
            ch = input_char(c, buf, BUFFER_OP(snextc));
        }
        extracted = length;
        if (ch == '\n') {
            input_char(c, buf, BUFFER_OP(sbumpc));
            ++extracted;
        } else if (ch == EOF) input_state(ios, IS_EOF);
        else input_state(ios, IS_FAIL);
    }
    if (!extracted) input_state(ios, IS_FAIL);
    if (capacity > 0) wr8(dst + length, 0);
    wr64(in + IS_COUNT, extracted);
    RET(in);
}

// MSVC fpos is a 24-byte structure with offset, file position and state.
// The streambuf virtuals take an implicit return pointer directly after this.
static void input_seek(CPU *c, int by_position) {
    const uint64_t in = A0, ios = input_ios(in), target = A1, direction = A2;
    wr32(ios + IOS_STATE, rd32(ios + IOS_STATE) & ~(uint32_t)IS_EOF);
    if (input_prefix(c, in, 1)) {
        const uint64_t buf = rd64(ios + IOS_BUFFER);
        uint64_t result[3] = {UINT64_MAX, 0, 0};
        if (by_position) {
            const uint64_t args[] = {buf, G(result), target, MODE_IN};
            guest_call(c, rd64(rd64(buf) + 8 * V_SEEKPOS), 4, args);
        } else {
            const uint64_t args[] = {buf, G(result), target, direction, MODE_IN};
            guest_call(c, rd64(rd64(buf) + 8 * V_SEEKOFF), 5, args);
        }
        if (result[0] + result[1] == UINT64_MAX) input_state(ios, IS_FAIL);
    }
    RET(in);
}
void INPUT_METHOD(seekg, QEAAAEAV12_V__fpos_U_Mbstatet___2__Z)(CPU *c) { input_seek(c, 1); }
void INPUT_METHOD(seekg, QEAAAEAV12__JH_Z)(CPU *c) { input_seek(c, 0); }

void INPUT_METHOD(tellg, QEAA_AV__fpos_U_Mbstatet___2_XZ)(CPU *c) {
    const uint64_t in = A0, result = A1, ios = input_ios(in);
    wr64(result, UINT64_MAX);
    wr64(result + 8, 0);
    wr64(result + 16, 0);
    if (input_prefix(c, in, 1)) {
        const uint64_t buf = rd64(ios + IOS_BUFFER);
        const uint64_t args[] = {buf, result, 0, DIR_CUR, MODE_IN};
        guest_call(c, rd64(rd64(buf) + 8 * V_SEEKOFF), 5, args);
    }
    RET(result);
}

// ??_D is the complete destructor, including the virtual basic_ios base.
extern void I_msvcp140_dll___1__basic_istream_DU__char_traits_D_std___std__UEAA_XZ(CPU *);
extern void I_msvcp140_dll___1__basic_ios_DU__char_traits_D_std___std__UEAA_XZ(CPU *);
void I_msvcp140_dll____D__basic_istream_DU__char_traits_D_std___std__QEAAXXZ(CPU *c) {
    const uint64_t ios = input_ios(A0);
    I_msvcp140_dll___1__basic_istream_DU__char_traits_D_std___std__UEAA_XZ(c);
    c->rcx = ios;
    I_msvcp140_dll___1__basic_ios_DU__char_traits_D_std___std__UEAA_XZ(c);
}
