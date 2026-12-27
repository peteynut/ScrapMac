// The Win64 C++ runtime's classic locale. The framework keeps its locale
// facets alive for the process and uses nonthrowing streams (msvcp.c).
#include <pthread.h>
#include <string.h>
#include "rt.h"

#define CP(name) void I_msvcp140_dll_##name(CPU *c)

enum { IB_EXCEPT = 0x14, STATE_MASK = 0x17, CTYPE_CATEGORY = 2 };

// The host runtime owns the process lifetime _Locimp and its virtual methods.
// Keep one stable locale object referring to it for locale::classic().
void I_msvcp140_dll___Getgloballocale_locale_std__CAPEAV_Locimp_12_XZ(CPU *c);
static pthread_once_t locale_once = PTHREAD_ONCE_INIT;
static uint64_t classic_locale[2];

static void init_classic_locale(void) {
    CPU cpu = {0};
    I_msvcp140_dll___Getgloballocale_locale_std__CAPEAV_Locimp_12_XZ(&cpu);
    classic_locale[1] = cpu.rax;
}

CP(__Init_locale_std__CAPEAV_Locimp_12__N_Z) {
    pthread_once(&locale_once, init_classic_locale);
    RET(classic_locale[1]);
}

CP(_classic_locale_std__SAAEBV12_XZ) {
    pthread_once(&locale_once, init_classic_locale);
    RET(G(classic_locale));
}

CP(_exceptions_ios_base_std__QEAAXH_Z) {
    // The setter changes the exception mask without clearing the stream state.
    wr32(A0 + IB_EXCEPT, (uint32_t)A1 & STATE_MASK);
}

static uint8_t lower_byte(uint8_t ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static uint8_t upper_byte(uint8_t ch) {
    return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}

CP(_tolower___ctype_D_std__QEBADD_Z) {
    RET(lower_byte((uint8_t)A1));
}

CP(_toupper___ctype_D_std__QEBADD_Z) {
    RET(upper_byte((uint8_t)A1));
}

CP(_tolower___ctype_D_std__QEBAPEBDPEADPEBD_Z) {
    for (uint64_t at = A1; at < A2; ++at)
        wr8(at, lower_byte(rd8(at)));
    RET(A2);
}

static void upper_range(CPU *c) {
    for (uint64_t at = A1; at < A2; ++at)
        wr8(at, upper_byte(rd8(at)));
    RET(A2);
}

CP(_widen___ctype_D_std__QEBAPEBDPEBD0PEAD_Z) {
    if (A2 > A1)
        memmove(PTR(A3), PTR(A1), A2 - A1);
    RET(A2);
}

static void narrow_range(CPU *c) {
    // A3 holds the default replacement character. char to char never needs it.
    if (A2 > A1)
        memmove(PTR(AN(4)), PTR(A1), A2 - A1);
    RET(A2);
}

static void same_byte(CPU *c) {
    RET((uint8_t)A1);
}

static void facet_destroy(CPU *c) {
    RET(A0);
}

static void facet_add_ref(CPU *c) {
    (void)c;
}

static void facet_release(CPU *c) {
    RET(0);
}

// The masks in a Microsoft CRT classic locale differ from Darwin's ctype.h.
static uint16_t classify_byte(int ch) {
    if (ch >= 'A' && ch <= 'Z')
        return 0x101 | (ch <= 'F' ? 0x80 : 0);
    if (ch >= 'a' && ch <= 'z')
        return 0x102 | (ch <= 'f' ? 0x80 : 0);
    if (ch >= '0' && ch <= '9')
        return 0x84;
    if (ch == ' ')
        return 0x48;
    if (ch >= '\t' && ch <= '\r')
        return 0x28;
    if (ch < 32 || ch == 127)
        return 0x20;
    return ch < 127 ? 0x10 : 0;
}

static pthread_once_t classic_once = PTHREAD_ONCE_INIT;
static uint64_t classic_facet[6];

static void init_classic_facet(void) {
    // In the Microsoft ABI each overloaded pair has the range form first.
    static uint64_t methods[11];
    methods[0] = rt_host_fn(facet_destroy, "ctype<char>::~ctype");
    methods[1] = rt_host_fn(facet_add_ref, "ctype<char>::_Incref");
    methods[2] = rt_host_fn(facet_release, "ctype<char>::_Decref");
    methods[3] = rt_host_fn(I_msvcp140_dll__tolower___ctype_D_std__QEBAPEBDPEADPEBD_Z, "ctype<char>::do_tolower range");
    methods[4] = rt_host_fn(I_msvcp140_dll__tolower___ctype_D_std__QEBADD_Z, "ctype<char>::do_tolower");
    methods[5] = rt_host_fn(upper_range, "ctype<char>::do_toupper range");
    methods[6] = rt_host_fn(I_msvcp140_dll__toupper___ctype_D_std__QEBADD_Z, "ctype<char>::do_toupper");
    methods[7] = rt_host_fn(I_msvcp140_dll__widen___ctype_D_std__QEBAPEBDPEBD0PEAD_Z, "ctype<char>::do_widen range");
    methods[8] = rt_host_fn(same_byte, "ctype<char>::do_widen");
    methods[9] = rt_host_fn(narrow_range, "ctype<char>::do_narrow range");
    methods[10] = rt_host_fn(same_byte, "ctype<char>::do_narrow");

    static uint16_t masks[256];
    for (int ch = 0; ch < 256; ch++)
        masks[ch] = classify_byte(ch);

    // The first 16 bytes are locale::facet. The _Ctypevec that follows
    // is {code page, table, deletion flag, locale name} with Win64 alignment.
    classic_facet[0] = G(methods);
    classic_facet[1] = 1;
    classic_facet[3] = G(masks);
}

CP(__Getcat___ctype_D_std__SA_KPEAPEBVfacet_locale_2_PEBV42__Z) {
    if (A0 && !rd64(A0)) {
        pthread_once(&classic_once, init_classic_facet);
        wr64(A0, G(classic_facet));
    }
    RET(CTYPE_CATEGORY);
}

// The runtime supplies a single immutable C locale. No process-wide locale
// switch, heap allocation, or subsequent restore is needed for _Locinfo.
CP(__0_Locinfo_std__QEAA_PEBD_Z) {
    RET(A0);
}

CP(__1_Locinfo_std__QEAA_XZ) {
    (void)c;
}

CP(__Getcoll__Locinfo_std__QEBA_AU_Collvec__XZ) {
    // Win64 returns the collation descriptor via a hidden result pointer.
    // In the classic locale the code page is CP_ACP and the locale name null.
    wr64(A1, 0);
    wr64(A1 + 8, 0);
    RET(A1);
}

CP(__Gettrue__Locinfo_std__QEBAPEBDXZ) {
    RET(G("true"));
}

CP(__Getfalse__Locinfo_std__QEBAPEBDXZ) {
    RET(G("false"));
}

CP(__Getlconv__Locinfo_std__QEBAPEBUlconv__XZ) {
    static const uint16_t dot[] = {'.', 0};
    static const uint16_t empty[] = {0};
    static const struct {
        const char *narrow[10];
        uint8_t monetary[8];
        const uint16_t *wide[8];
    } values = {
        {".", "", "", "", "", "", "", "", "", ""},
        {127, 127, 127, 127, 127, 127, 127, 127},
        {dot, empty, empty, empty, empty, empty, empty, empty}
    };
    RET(G(&values));
}

// Unlike the singleton facets above, facets created by translated code own
// their reference counts. The caller invokes the destructor on the last release.
CP(__Incref_facet_locale_std__UEAAXXZ) {
    __atomic_add_fetch((uint32_t *)PTR(A0 + 8), 1, __ATOMIC_RELAXED);
}

CP(__Decref_facet_locale_std__UEAAPEAV_Facet_base_3_XZ) {
    uint32_t left = __atomic_sub_fetch((uint32_t *)PTR(A0 + 8), 1, __ATOMIC_ACQ_REL);
    RET(left ? 0 : A0);
}

static uint64_t dynamic_methods[3];
static pthread_once_t dynamic_once = PTHREAD_ONCE_INIT;

static void init_dynamic_methods(void) {
    dynamic_methods[0] = rt_host_fn(facet_destroy, "locale::facet destructor");
    dynamic_methods[1] = rt_host_fn(I_msvcp140_dll___Incref_facet_locale_std__UEAAXXZ, "locale::facet::_Incref");
    dynamic_methods[2] = rt_host_fn(I_msvcp140_dll___Decref_facet_locale_std__UEAAPEAV_Facet_base_3_XZ, "locale::facet::_Decref");
}

uint64_t sm_locale_facet_vtable(void) {
    pthread_once(&dynamic_once, init_dynamic_methods);
    return G(dynamic_methods);
}

CP(__0facet_locale_std__IEAA__K_Z) {
    wr64(A0, sm_locale_facet_vtable());
    wr32(A0 + 8, (uint32_t)A1);
    RET(A0);
}

CP(__1facet_locale_std__MEAA_XZ) {
    // As for the other framework facets, object storage belongs to the caller.
    RET(A0);
}
