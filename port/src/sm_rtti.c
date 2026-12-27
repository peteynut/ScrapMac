// Win64 type_info methods pass &type->_Data to the runtime. The framework
// helpers expect a pointer to the enclosing type (including its vtable).
// Convert at this boundary only. The other RTTI paths use full descriptors.
#include "rt.h"

void sm_descriptor_compare(CPU *);
void sm_descriptor_name(CPU *);
void sm_descriptor_hash(CPU *);

void I_vcruntime140_dll___std_type_info_compare(CPU *c) {
    uint64_t a = c->rcx, b = c->rdx;
    c->rcx = a - 8;
    c->rdx = b - 8;
    sm_descriptor_compare(c);
    c->rcx = a;
    c->rdx = b;
}

void I_vcruntime140_dll___std_type_info_name(CPU *c) {
    uint64_t a = c->rcx;
    c->rcx = a - 8;
    sm_descriptor_name(c);
    c->rcx = a;
}

void I_vcruntime140_dll___std_type_info_hash(CPU *c) {
    uint64_t a = c->rcx;
    c->rcx = a - 8;
    sm_descriptor_hash(c);
    c->rcx = a;
}
