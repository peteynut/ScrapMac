#include <assert.h>
#include <string.h>
#include "sm_rtti.c"

typedef struct { uint64_t vtable, cache; char name[40]; } Type;

int main(void) {
    // These names look identical if the runtime skips an extra pointer.
    Type a = {1, 0, ".?AVBlueBox@Demo@@"}, b = {2, 0, ".?AVGreyBox@Demo@@"};
    Type copy = a;
    copy.cache = 42;
    CPU cpu = {.rcx = G(&a.cache), .rdx = G(&b.cache)};
    I_vcruntime140_dll___std_type_info_compare(&cpu);
    assert((int32_t)cpu.rax < 0);
    assert(cpu.rcx == G(&a.cache) && cpu.rdx == G(&b.cache));
    cpu.rdx = G(&copy.cache);
    I_vcruntime140_dll___std_type_info_compare(&cpu);
    assert(cpu.rax == 0);
    I_vcruntime140_dll___std_type_info_name(&cpu);
    assert(!strcmp(PTR(cpu.rax), a.name));
    I_vcruntime140_dll___std_type_info_hash(&cpu);
    uint64_t hash = cpu.rax;
    cpu.rcx = G(&b.cache);
    I_vcruntime140_dll___std_type_info_hash(&cpu);
    assert(cpu.rax != hash);
    return 0;
}
