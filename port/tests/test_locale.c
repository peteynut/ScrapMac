// Run all runtime checks with python3 tests/run.py from the port directory.
#include <assert.h>
#include <string.h>
#include "sm_locale.c"
#include "sm_data.c"

static gfn dispatch[14];
static unsigned count;
uint64_t rt_data_import(const char *name) {
    return !strcmp(name, "msvcp140.dll!?id@?$ctype@D@std@@2V0locale@2@A") ? 77 : 0;
}
static uint64_t host_locimp[12];
static unsigned created;
void I_msvcp140_dll___Getgloballocale_locale_std__CAPEAV_Locimp_12_XZ(CPU *c) {
    created++;
    RET(G(host_locimp));
}
uint64_t rt_host_fn(gfn f, const char *name) {
    assert(name && *name);
    assert(count < 14);
    dispatch[count++] = f;
    return count;
}
static void invoke(CPU *c, uint64_t facet, int slot) {
    c->rcx = facet;
    uint64_t number = rd64(rd64(facet) + 8 * slot);
    assert(number >= 1 && number <= count);
    dispatch[number-1](c);
}
int main(void) {
    CPU cpu = {0};
    I_msvcp140_dll___Init_locale_std__CAPEAV_Locimp_12__N_Z(&cpu);
    assert(cpu.rax == G(host_locimp));
    I_msvcp140_dll__classic_locale_std__SAAEBV12_XZ(&cpu);
    uint64_t locale = cpu.rax;
    assert(locale && rd64(locale + 8) == G(host_locimp));
    I_msvcp140_dll__classic_locale_std__SAAEBV12_XZ(&cpu);
    assert(cpu.rax == locale && created == 1);
    uint64_t save = 0;
    uint64_t stack[6] = {0};
    cpu.rsp = G(stack);
    gfn getcat = I_msvcp140_dll___Getcat___ctype_D_std__SA_KPEAPEBVfacet_locale_2_PEBV42__Z;
    getcat(&cpu);
    assert(cpu.rax == 2 && count == 0);
    cpu.rcx = G(&save);
    getcat(&cpu);
    assert(save && cpu.rax == 2 && count == 11);
    uint64_t facet = save;
    save = 0x12345678;
    getcat(&cpu);
    assert(save == 0x12345678);
    save = 0;
    getcat(&cpu);
    assert(save == facet && count == 11);
    uint16_t *mask = PTR(rd64(save + 0x18));
    assert((mask['A'] & 0x181) == 0x181);
    assert((mask['g'] & 0x182) == 0x102);
    assert(mask['\n'] == 0x28 && mask[' '] == 0x48 && mask[255] == 0);
    invoke(&cpu,facet,0);
    assert(cpu.rax == facet);
    invoke(&cpu,facet,1);
    invoke(&cpu,facet,2);
    assert(cpu.rax == 0);

    unsigned char values[256], out[256] = {0};
    for (unsigned ch = 0; ch < 256; ch++) {
        values[ch] = ch;
        cpu.rdx = ch;
        invoke(&cpu,facet,4);
        assert(cpu.rax == (ch >= 65 && ch <= 90 ? ch + 32 : ch));
        invoke(&cpu,facet,6);
        assert(cpu.rax == (ch >= 97 && ch <= 122 ? ch - 32 : ch));
        invoke(&cpu,facet,8);
        assert(cpu.rax == ch);
        invoke(&cpu,facet,10);
        assert(cpu.rax == ch);
    }
    cpu.rdx = G(values);
    cpu.r8 = G(values + sizeof(values));
    invoke(&cpu,facet,3);
    assert(cpu.rax == cpu.r8 && values['A'] == 'a' && values['Z'] == 'z');
    invoke(&cpu,facet,5);
    assert(cpu.rax == cpu.r8 && values['a'] == 'A' && values['z'] == 'Z');
    cpu.r9 = G(out);
    invoke(&cpu,facet,7);
    assert(cpu.rax == cpu.r8 && !memcmp(out,values,256));
    memset(out,0,256);
    cpu.r9 = '?';
    stack[5] = G(out);
    invoke(&cpu,facet,9);
    assert(cpu.rax == cpu.r8 && !memcmp(out,values,256));
    uint32_t ios[18] = {0};
    ios[4] = 2;
    ios[6] = 0x201;
    cpu.rcx = G(ios);
    cpu.rdx = UINT32_MAX;
    I_msvcp140_dll__exceptions_ios_base_std__QEAAXH_Z(&cpu);
    assert(ios[4] == 2 && ios[5] == 0x17 && ios[6] == 0x201);
    uint64_t chars = sm_data_import("msvcp140.dll!?id@?$ctype@D@std@@2V0locale@2@A");
    uint64_t nums = sm_data_import("msvcp140.dll!?id@?$numpunct@D@std@@2V0locale@2@A");
    uint64_t wide = sm_data_import("msvcp140.dll!?id@?$ctype@_W@std@@2V0locale@2@A");
    uint64_t coll = sm_data_import("msvcp140.dll!?id@?$collate@D@std@@2V0locale@2@A");
    assert(chars == 77 && wide && nums && coll && wide != nums && nums != coll && coll != wide);
    assert(!sm_data_import("other.dll!?id@?$ctype@_W@std@@2V0locale@2@A"));
    assert(!sm_data_import("msvcp140.dll!unhandled"));
    uint64_t base = sm_data_import("msvcp140.dll!??_7_Facet_base@std@@6B@");
    uint64_t table = sm_data_import("msvcp140.dll!??_7facet@locale@std@@6B@");
    assert(base != table && table && base);
    assert(!memcmp(PTR(base),PTR(table),24));
    uint64_t owned[2] = {0};
    cpu.rcx = G(owned);
    cpu.rdx = 1;
    I_msvcp140_dll___0facet_locale_std__IEAA__K_Z(&cpu);
    assert(cpu.rax == G(owned) && owned[0] == table && owned[1] == 1);
    invoke(&cpu,G(owned),1);
    assert(owned[1] == 2);
    invoke(&cpu,G(owned),2);
    assert(!cpu.rax && owned[1] == 1);
    invoke(&cpu,G(owned),2);
    assert(cpu.rax == G(owned) && !owned[1]);
    uint64_t descriptor[3] = {1, 1, 1};
    cpu.rdx = G(descriptor);
    I_msvcp140_dll___Getcoll__Locinfo_std__QEBA_AU_Collvec__XZ(&cpu);
    assert(cpu.rax == G(descriptor) && !descriptor[0] && !descriptor[1] && descriptor[2] == 1);
    I_msvcp140_dll___Gettrue__Locinfo_std__QEBAPEBDXZ(&cpu);
    assert(!strcmp(PTR(cpu.rax), "true"));
    I_msvcp140_dll___Getfalse__Locinfo_std__QEBAPEBDXZ(&cpu);
    assert(!strcmp(PTR(cpu.rax), "false"));
    I_msvcp140_dll___Getlconv__Locinfo_std__QEBAPEBUlconv__XZ(&cpu);
    assert(!strcmp(PTR(rd64(cpu.rax)), "."));
    assert(!strcmp(PTR(rd64(cpu.rax+8)), ""));
    assert(rd8(cpu.rax+80) == 127 && rd16(rd64(cpu.rax+88)) == '.');
    puts("PASS ctype<char> 11 slots, 256 byte values, locale singleton, imports, refcounts, collation, lconv, ios_base mask");
}
