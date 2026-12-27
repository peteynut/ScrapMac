// Cocoa covers the display with a borderless window. DXMT's headless WSI
// cannot switch physical modes. Track the guest's fullscreen state on this
// particular swap chain so it is released with the chain, even across resizes.
int rt_window_client_size(uint64_t hwnd, int *width, int *height);
uint64_t rt_monitor_handle(int index);
int rt_monitor_rect(uint64_t monitor, int32_t rect[4]);
static const GUID sm_cover_key = {
    0x6e25d81c, 0xa83c, 0x4531, {0x96,0x63,0x01,0x09,0xa7,0x6a,0xc0,0xaf}
};

static int sm_covering(IDXGISwapChain *chain) {
    WINBOOL active = 0;
    UINT size = sizeof(active);
    return SUCCEEDED(IDXGISwapChain_GetPrivateData(chain, &sm_cover_key, &size, &active))
        && size == sizeof(active) && active;
}

static HRESULT sm_cover_set(IDXGISwapChain *chain, WINBOOL requested, HRESULT result) {
    if (requested && result == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) {
        DXGI_SWAP_CHAIN_DESC desc;
        // Only emulate the display mode when Cocoa is already covering the
        // primary display at the requested size. Never change the desktop.
        int w, h;
        int32_t rect[4];
        if (FAILED(IDXGISwapChain_GetDesc(chain, &desc))
            || !rt_window_client_size((uint64_t)(uintptr_t)desc.OutputWindow, &w, &h)
            || !rt_monitor_rect(rt_monitor_handle(0), rect)
            || w != rect[2] - rect[0] || h != rect[3] - rect[1]
            || w != (int)desc.BufferDesc.Width || h != (int)desc.BufferDesc.Height)
            return result;
        WINBOOL on = 1;
        if (SUCCEEDED(IDXGISwapChain_SetPrivateData(chain, &sm_cover_key, sizeof(on), &on))) {
            rt_log("[display] Using borderless fullscreen at %dx%d.\n", w, h);
            return S_OK;
        }
    } else if (result == S_OK && sm_covering(chain)) {
        WINBOOL off = 0;
        return IDXGISwapChain_SetPrivateData(chain, &sm_cover_key, sizeof(off), &off);
    }
    return result;
}

static HRESULT sm_cover_get(IDXGISwapChain *chain, WINBOOL *state, IDXGIOutput **output, HRESULT hr) {
    if (hr != S_OK || !sm_covering(chain))
        return hr;
    if (output && !*output) {
        hr = IDXGISwapChain_GetContainingOutput(chain, output);
        if (FAILED(hr))
            return hr;
    }
    if (state)
        *state = 1;
    return hr;
}
