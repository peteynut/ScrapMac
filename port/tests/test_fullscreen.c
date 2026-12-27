// Exercise the DXGI fallback without a GPU or display change.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
typedef int32_t HRESULT, WINBOOL;
typedef uint32_t UINT;
typedef struct { uint32_t a; uint16_t b,c; uint8_t d[8]; } GUID;
typedef struct { void *OutputWindow; struct { UINT Width, Height; } BufferDesc; } DXGI_SWAP_CHAIN_DESC;
typedef struct { WINBOOL cover; } IDXGISwapChain;
typedef struct { int id; } IDXGIOutput;
#define DXGI_ERROR_NOT_CURRENTLY_AVAILABLE ((HRESULT)0x887a0022)
#define S_OK 0
#define SUCCEEDED(s) ((s)>=0)
#define FAILED(s) ((s)<0)
static int width=3440, height=1440;
static IDXGIOutput primary = {1};
static void rt_log(const char *fmt, ...) {}
static HRESULT IDXGISwapChain_SetPrivateData(IDXGISwapChain *sc, const GUID *g, UINT size, WINBOOL *v) {
    assert(g && size==sizeof(*v));
    sc->cover=*v;
    return S_OK;
}
static HRESULT IDXGISwapChain_GetPrivateData(IDXGISwapChain *sc, const GUID *g, UINT *size, WINBOOL *v) {
    assert(g && *size==sizeof(*v));
    *v=sc->cover;
    return S_OK;
}
static HRESULT IDXGISwapChain_GetDesc(IDXGISwapChain *sc, DXGI_SWAP_CHAIN_DESC *desc) {
    *desc=(DXGI_SWAP_CHAIN_DESC){sc, {width,height}};
    return S_OK;
}
static HRESULT IDXGISwapChain_GetContainingOutput(IDXGISwapChain *sc, IDXGIOutput **output) {
    *output=&primary;
    return S_OK;
}
int rt_window_client_size(uint64_t id, int *w, int *h) {
    *w=width; *h=height;
    return id!=0;
}
uint64_t rt_monitor_handle(int i) { return (uint64_t)i+1; }
int rt_monitor_rect(uint64_t id, int32_t rect[4]) {
    rect[0]=rect[1]=0; rect[2]=3440; rect[3]=1440;
    return id==1;
}
#include "../scripts/fullscreen.inc"
int main(void) {
    IDXGISwapChain sc={0}, other={0};
    IDXGIOutput *output=NULL;
    WINBOOL state=0;
    assert(sm_cover_set(&sc,1,-1)==-1);
    assert(!sm_covering(&sc));
    width=1920;
    assert(sm_cover_set(&sc,1,DXGI_ERROR_NOT_CURRENTLY_AVAILABLE)==DXGI_ERROR_NOT_CURRENTLY_AVAILABLE);
    width=3440;
    assert(sm_cover_set(&sc,1,DXGI_ERROR_NOT_CURRENTLY_AVAILABLE)==S_OK);
    assert(!sm_covering(&other));
    assert(sm_cover_get(&sc,&state,&output,S_OK)==S_OK && output==&primary && state==1);
    assert(sm_cover_get(&sc,NULL,NULL,S_OK)==S_OK);
    assert(sm_cover_set(&sc,0,0)==S_OK && !sm_covering(&sc));
    puts("Borderless fallback, state, target, isolation and error propagation passed");
}
