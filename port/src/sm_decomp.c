#include "rt.h"
extern void SM_Decompress(CPU *);
void I_d3dcompiler_47_dll_D3DDecompressShaders(CPU *c) {
    uint32_t n=A2;
    uint64_t *out=PTR(AN(6));
    uint32_t *total=PTR(AN(7));
    rt_log("[shader] request %u shaders from %u offset %u\n",n,(unsigned)A1,(unsigned)A3);
    SM_Decompress(c);
    uint32_t nonnull=0;
    if(out && n<100000) for(unsigned i=0;i<n;i++) if(out[i]) nonnull++;
    rt_log("[shader] decompression hr=%x results=%u of %u total=%u\n",(unsigned)c->rax,nonnull,n,total? *total:0);
}
