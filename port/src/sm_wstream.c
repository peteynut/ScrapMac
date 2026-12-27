// The MSVC wide stream ABI uses the same field layout as the framework's
// basic_streambuf<char> and basic_ios<char>, but its character unit is 16 bits.
#include "rt.h"
#include <pthread.h>

#define MS(name) I_msvcp140_dll_##name
#define W(prefix, signature) MS(prefix##__WU__char_traits__W_std___std__##signature)
#define N(prefix, signature) MS(prefix##_DU__char_traits_D_std___std__##signature)
#define SHARED(prefix, signature)                           \
    extern void N(prefix, signature)(CPU *);                 \
    void W(prefix, signature)(CPU *c) { N(prefix, signature)(c); }

enum { IN_NEXT=56, OUT_NEXT=64, IN_COUNT=80, OUT_COUNT=88 };
enum { V_OVERFLOW=3, V_UNDERFLOW=6, UFLOW=7, GETN=8, PUTN=9, SLOT_COUNT=15 };
enum { IN_CHARS=8, STATE=0x10, FLAGS=0x18, WIDTH=0x28, BUFFER=0x48, TIE=0x50, FILL=0x58 };
enum { AT_END=1, FAILED=2, BAD=4 };
enum {
    SKIP_WS=1, UNITBUF=2, UPPER=4, SHOWBASE=8, SHOWPOS=0x20,
    LEFT=0x40, INTERNAL=0x100, OCT=0x400, HEX=0x800
};
enum { END_CHAR=0xffff };

// These operations don't read characters, so use the existing implementations.
SHARED(__0__basic_ios, IEAA_XZ)
SHARED(__1__basic_ios, UEAA_XZ)
SHARED(__1__basic_iostream, UEAA_XZ)
SHARED(__1__basic_streambuf, UEAA_XZ)
SHARED(_clear___basic_ios, QEAAXH_N_Z)
SHARED(_setstate___basic_ios, QEAAXH_N_Z)
SHARED(__Lock___basic_streambuf, UEAAXXZ)
SHARED(__Unlock___basic_streambuf, UEAAXXZ)
SHARED(_sync___basic_streambuf, MEAAHXZ)
SHARED(_showmanyc___basic_streambuf, MEAA_JXZ)
SHARED(_imbue___basic_streambuf, MEAAXAEBVlocale_2__Z)
SHARED(_flush___basic_ostream, QEAAAEAV12_XZ)
SHARED(__Osfx___basic_ostream, QEAAXXZ)
SHARED(__6__basic_ostream, QEAAAEAV01_P6AAEAVios_base_1_AEAV21__Z_Z)

static uint64_t ios_of(uint64_t stream) {
    return stream + (int32_t)rd32(rd64(stream) + 4);
}

void MS(__0__basic_iostream__WU__char_traits__W_std___std__QEAA_PEAV__basic_streambuf__WU__char_traits__W_std___1__Z)(CPU *c) {
    extern void MS(_init___basic_ios_DU__char_traits_D_std___std__IEAAXPEAV__basic_streambuf_DU__char_traits_D_std___2__N_Z)(CPU *);
    uint64_t stream = A0;
    uint64_t buffer = A1;
    if ((uint32_t)A2) {
        // A complete iostream object owns one shared virtual base. Derived
        // objects have already initialized their virtual base pointers.
        static const int32_t input_base[2] = { 0, 24 };
        static const int32_t output_base[2] = { 0, 8 };
        wr64(stream, G(input_base));
        wr64(stream + 16, G(output_base));
        A0 = stream + 24;
        W(__0__basic_ios, IEAA_XZ)(c);
    }
    wr64(stream + IN_CHARS, 0);
    uint64_t ios = ios_of(stream);
    A0 = ios;
    A1 = buffer;
    A2 = 0;
    MS(_init___basic_ios_DU__char_traits_D_std___std__IEAAXPEAV__basic_streambuf_DU__char_traits_D_std___2__N_Z)(c);
    wr16(ios + FILL, ' ');
    RET(stream);
}

static uint64_t virtual_call(CPU *c, uint64_t buf, unsigned slot, int argc, uint64_t src, uint64_t count) {
    const uint64_t args[] = { buf, src, count };
    return guest_call(c, rd64(rd64(buf) + 8 * slot), argc + 1, args);
}

// The counts are code units, whereas the guest pointers are byte addresses.
// Indirection through _IG* and _IP* is required for derived stream buffers.
static int32_t available(uint64_t buf, int count_slot) {
    return (int32_t)rd32(rd64(buf + count_slot));
}

static uint64_t advance(uint64_t buf, int next_slot, int count_slot, uint32_t n) {
    uint64_t ptr = rd64(buf + next_slot);
    uint64_t count = rd64(buf + count_slot);
    uint64_t old = rd64(ptr);
    wr64(ptr, old + 2ull * n);
    wr32(count, rd32(count) - n);
    return old;
}

static uint16_t read_unit(CPU *c, uint64_t buf, int consume) {
    if (available(buf, IN_COUNT) <= 0)
        return (uint16_t)virtual_call(c, buf, consume ? UFLOW : V_UNDERFLOW, 0, 0, 0);
    uint64_t next = consume ? advance(buf, IN_NEXT, IN_COUNT, 1) : rd64(rd64(buf + IN_NEXT));
    return rd16(next);
}

void W(_sgetc___basic_streambuf, QEAAGXZ)(CPU *c) {
    RET(read_unit(c, A0, 0));
}

void W(_snextc___basic_streambuf, QEAAGXZ)(CPU *c) {
    const uint64_t buf = A0;
    RET(read_unit(c, buf, 1) == END_CHAR ? END_CHAR : read_unit(c, buf, 0));
}

void W(_uflow___basic_streambuf, MEAAGXZ)(CPU *c) {
    const uint64_t buf = A0;
    uint16_t result = (uint16_t)virtual_call(c, buf, V_UNDERFLOW, 0, 0, 0);
    if (result != END_CHAR && available(buf, IN_COUNT) > 0)
        result = rd16(advance(buf, IN_NEXT, IN_COUNT, 1));
    RET(result);
}

void W(__Pninc___basic_streambuf, IEAAPEA_WXZ)(CPU *c) {
    RET(advance(A0, OUT_NEXT, OUT_COUNT, 1));
}

static uint16_t write_unit(CPU *c, uint64_t buf, uint16_t ch) {
    if (available(buf, OUT_COUNT) <= 0)
        return (uint16_t)virtual_call(c, buf, V_OVERFLOW, 1, ch, 0);
    wr16(advance(buf, OUT_NEXT, OUT_COUNT, 1), ch);
    return ch;
}

void W(_sputc___basic_streambuf, QEAAG_W_Z)(CPU *c) {
    RET(write_unit(c, A0, (uint16_t)A1));
}

void W(_setbuf___basic_streambuf, MEAAPEAV12_PEA_W_J_Z)(CPU *c) {
    RET(A0);
}

void W(_xsgetn___basic_streambuf, MEAA_JPEA_W_J_Z)(CPU *c) {
    const uint64_t buf = A0, dst = A1;
    const int64_t want = (int64_t)A2;
    int64_t got = 0;
    while (got < want) {
        int32_t count = available(buf, IN_COUNT);
        if (count > 0) {
            uint32_t n = count < want - got ? count : (uint32_t)(want - got);
            uint64_t from = advance(buf, IN_NEXT, IN_COUNT, n);
            memmove(PTR(dst + 2ull * got), PTR(from), 2ull * n);
            got += n;
        } else {
            uint16_t ch = read_unit(c, buf, 1);
            if (ch == END_CHAR)
                break;
            wr16(dst + 2ull * got, ch);
            ++got;
        }
    }
    RET(got);
}

void W(_xsputn___basic_streambuf, MEAA_JPEB_W_J_Z)(CPU *c) {
    const uint64_t buf = A0, src = A1;
    const int64_t want = (int64_t)A2;
    int64_t put = 0;
    while (put < want) {
        int32_t count = available(buf, OUT_COUNT);
        if (count > 0) {
            uint32_t n = count < want - put ? count : (uint32_t)(want - put);
            uint64_t to = advance(buf, OUT_NEXT, OUT_COUNT, n);
            memmove(PTR(to), PTR(src + 2ull * put), 2ull * n);
            put += n;
        } else {
            if (write_unit(c, buf, rd16(src + 2ull * put)) == END_CHAR)
                break;
            ++put;
        }
    }
    RET(put);
}

void W(_sputn___basic_streambuf, QEAA_JPEB_W_J_Z)(CPU *c) {
    RET(virtual_call(c, A0, PUTN, 2, A1, A2));
}

void W(__0__basic_streambuf, IEAA_XZ)(CPU *c) {
    extern void N(__0__basic_streambuf, IEAA_XZ)(CPU *);
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static uint64_t slots[SLOT_COUNT];
    uint64_t buf = A0;
    pthread_mutex_lock(&lock);
    N(__0__basic_streambuf, IEAA_XZ)(c);
    if (!slots[0]) {
        // The other slots are character-independent or return EOF in their
        // low 16 bits. Any derived class can replace this base table.
        memcpy(slots, PTR(rd64(buf)), sizeof slots);
        slots[UFLOW] = rt_host_fn(W(_uflow___basic_streambuf, MEAAGXZ), "wstreambuf::uflow");
        slots[GETN] = rt_host_fn(W(_xsgetn___basic_streambuf, MEAA_JPEA_W_J_Z), "wstreambuf::xsgetn");
        slots[PUTN] = rt_host_fn(W(_xsputn___basic_streambuf, MEAA_JPEB_W_J_Z), "wstreambuf::xsputn");
    }
    pthread_mutex_unlock(&lock);
    wr64(buf, G(slots));
    RET(buf);
}

static void flush(CPU *c, uint64_t stream) {
    A0 = stream;
    W(_flush___basic_ostream, QEAAAEAV12_XZ)(c);
}

static int input_ready(CPU *c, uint64_t stream, int noskip) {
    uint64_t ios = ios_of(stream);
    uint64_t buf = rd64(ios + BUFFER);
    if (!buf || rd32(ios + STATE)) {
        wr32(ios + STATE, rd32(ios + STATE) | FAILED | (buf ? 0 : BAD));
        return 0;
    }
    uint64_t tie = rd64(ios + TIE);
    if (tie)
        flush(c, tie);
    if (!noskip && (rd32(ios + FLAGS) & SKIP_WS)) {
        for (;;) {
            uint16_t ch = read_unit(c, buf, 0);
            if (ch != END_CHAR && ch != ' ' && !(ch >= 9 && ch <= 13))
                break;
            if (ch == END_CHAR || read_unit(c, buf, 1) == END_CHAR) {
                wr32(ios + STATE, rd32(ios + STATE) | AT_END | FAILED);
                return 0;
            }
        }
    }
    return 1;
}

void W(__Ipfx___basic_istream, QEAA_N_N_Z)(CPU *c) {
    RET(input_ready(c, A0, (uint8_t)A1));
}

void W(_get___basic_istream, QEAAAEAV12_AEA_W_Z)(CPU *c) {
    const uint64_t stream = A0, dst = A1, ios = ios_of(stream);
    wr64(stream + IN_CHARS, 0);
    if (input_ready(c, stream, 1)) {
        uint16_t ch = read_unit(c, rd64(ios + BUFFER), 1);
        if (ch == END_CHAR)
            wr32(ios + STATE, rd32(ios + STATE) | AT_END | FAILED);
        else {
            wr16(dst, ch);
            wr64(stream + IN_CHARS, 1);
        }
    }
    RET(stream);
}

static int write_span(CPU *c, uint64_t buf, const uint16_t *src, size_t n) {
    return !n || virtual_call(c, buf, PUTN, 2, G(src), n) == n;
}

static int write_fill(CPU *c, uint64_t buf, uint16_t fill, int64_t count) {
    if (count <= 0)
        return 1;
    uint16_t block[64];
    for (size_t i = 0; i < 64; i++)
        block[i] = fill;
    while (count > 0) {
        size_t n = count > 64 ? 64 : (size_t)count;
        if (!write_span(c, buf, block, n))
            return 0;
        count -= n;
    }
    return 1;
}

// operator<<(long). long is 32 bits on Windows, including signed hex/octal.
void W(__6__basic_ostream, QEAAAEAV01_J_Z)(CPU *c) {
    uint64_t stream = A0, ios = ios_of(stream), buf = rd64(ios + BUFFER);
    uint32_t value = (uint32_t)A1;
    uint32_t flags = rd32(ios + FLAGS);
    if (!buf || rd32(ios + STATE)) {
        wr32(ios + STATE, rd32(ios + STATE) | FAILED | (buf ? 0 : BAD));
        RET(stream);
        return;
    }
    uint64_t tie = rd64(ios + TIE);
    if (tie && tie != stream)
        flush(c, tie);
    char digits[20];
    int len;
    if (flags & HEX) {
        const char *fmt = (flags & UPPER) ? (flags & SHOWBASE ? "%#X" : "%X")
                                         : (flags & SHOWBASE ? "%#x" : "%x");
        len = snprintf(digits, sizeof digits, fmt, value);
    } else if (flags & OCT) {
        len = snprintf(digits, sizeof digits, flags & SHOWBASE ? "%#o" : "%o", value);
    } else {
        len = snprintf(digits, sizeof digits, flags & SHOWPOS ? "%+d" : "%d", (int32_t)value);
    }
    uint16_t wide[20];
    for (int i = 0; i < len; i++)
        wide[i] = (uint8_t)digits[i];
    int64_t width = (int64_t)rd64(ios + WIDTH);
    int64_t padding = width > len ? width - len : 0;
    uint16_t fill = rd16(ios + FILL);
    unsigned prefix = 0;
    if ((flags & INTERNAL) && !(flags & LEFT)) {
        if (digits[0] == '+' || digits[0] == '-')
            prefix = 1;
        else if (digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X'))
            prefix = 2;
    }
    wr64(ios + WIDTH, 0);
    if (!write_span(c, buf, wide, prefix) ||
        (!(flags & LEFT) && !write_fill(c, buf, fill, padding)) ||
        !write_span(c, buf, wide + prefix, len - prefix) ||
        ((flags & LEFT) && !write_fill(c, buf, fill, padding))) {
        wr32(ios + STATE, rd32(ios + STATE) | BAD);
    } else if (flags & UNITBUF) {
        flush(c, stream);
    }
    RET(stream);
}

// Only is(mask, wchar_t) is imported for the classic wide facet. Reuse the
// runtime's Microsoft mask conversion rather than Darwin's ctype masks.
void MS(_is___ctype__W_std__QEBA_NF_W_Z)(CPU *c) {
    extern void I_api_ms_win_crt_string_l1_1_0_dll_iswctype(CPU *);
    A0 = (uint16_t)A2;
    A1 = (uint16_t)A1;
    I_api_ms_win_crt_string_l1_1_0_dll_iswctype(c);
}

void MS(__Getcat___ctype__W_std__SA_KPEAPEBVfacet_locale_2_PEBV42__Z)(CPU *c) {
    // Keep a distinct process-lifetime wide facet. The common facet lifetime
    // methods are the only virtual calls needed by this build.
    extern void MS(__0facet_locale_std__IEAA__K_Z)(CPU *);
    static uint64_t facet[8];
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    const uint64_t target = A0;
    if (target && !rd64(target)) {
        pthread_mutex_lock(&lock);
        if (!facet[0]) {
            A0 = G(facet);
            A1 = 1;
            MS(__0facet_locale_std__IEAA__K_Z)(c);
        }
        pthread_mutex_unlock(&lock);
        wr64(target, G(facet));
    }
    RET(2);
}
