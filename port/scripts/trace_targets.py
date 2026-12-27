#!/usr/bin/env python3
"""Instrument only our local generated D3D11 bindings. Never read texture pixels."""
from pathlib import Path
import sys

src = Path(sys.argv[1])
text = src.read_text()
marker = "// Scrap Mechanic texture diagnostics"
if marker in text:
    text = text.split("// end target diagnostics\n", 1)[1]
    text = "\n".join(line for line in text.split("\n") if "// sm-telemetry" not in line)
prefix = r"""// Scrap Mechanic texture diagnostics
// The host cap runs on the game thread, outside DXMT's device lock.
int sm_pacing_before_present(void *swapchain, unsigned flags);
void sm_pacing_submitted(int success);
static void sm_target_event(const D3D11_TEXTURE2D_DESC *desc) {
    if (!desc || !(desc->BindFlags & (D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_RENDER_TARGET))) return;
    static _Atomic unsigned seen;
    if (atomic_fetch_add(&seen, 1) >= 256) return;
    const char *kind = (desc->BindFlags & D3D11_BIND_DEPTH_STENCIL) ? "depth" : "color";
    rt_log("[resources] %s %ux%u DXGI=%u samples=%u readable=%d\n",
           kind, (unsigned)desc->Width, (unsigned)desc->Height,
           (unsigned)desc->Format, (unsigned)desc->SampleDesc.Count,
           !!(desc->BindFlags & D3D11_BIND_SHADER_RESOURCE));
}
static void sm_present_event(HRESULT status) {
    sm_pacing_submitted(status == S_OK);
    static _Atomic unsigned count;
    unsigned frame = atomic_fetch_add(&count, 1) + 1;
    if (frame <= 3 || !(frame % 300) || FAILED(status))
        rt_log("[resources] presentation %u HRESULT=%08x\n", frame, (unsigned)status);
}
// end target diagnostics
"""
def insert_before(function, anchor, statement):
    global text
    start = text.index('static void T_' + function + '(')
    stop = text.index('\n}', start)
    at = text.index('    ' + anchor, start, stop)
    text = text[:at] + '    ' + statement + ' // sm-telemetry\n' + text[at:]
prefix = prefix.replace('// end target diagnostics', Path(__file__).with_name('fullscreen.inc').read_text() + '// end target diagnostics')
insert_before('IDXGISwapChain_SetFullscreenState', 'RETURN(result);',
              'result = sm_cover_set(ARGUMENT(IDXGISwapChain *, 0), ARGUMENT(WINBOOL, 1), result);')
insert_before('IDXGISwapChain_GetFullscreenState', 'if (SUCCEEDED(result))',
              'result = sm_cover_get(ARGUMENT(IDXGISwapChain *, 0), ARGUMENT(WINBOOL *, 1), ARGUMENT(IDXGIOutput **, 2), result);')
for function, typ in [('IDXGISwapChain_GetDesc', 'DXGI_SWAP_CHAIN_DESC'),
                      ('IDXGISwapChain1_GetFullscreenDesc', 'DXGI_SWAP_CHAIN_FULLSCREEN_DESC')]:
    insert_before(function, 'RETURN(result);',
                  f'if (result == S_OK && ARGUMENT({typ} *, 1) && sm_covering(ARGUMENT(IDXGISwapChain *, 0))) ARGUMENT({typ} *, 1)->Windowed = 0;')
insert_before('ID3D11Device_CreateTexture2D', 'RETURN(result);',
              'if (SUCCEEDED(result)) sm_target_event(ARGUMENT(const D3D11_TEXTURE2D_DESC *, 1));')
insert_before('IDXGISwapChain_Present', 'HRESULT result =',
              'int sm_presenting = sm_pacing_before_present(ARGUMENT(void *, 0), ARGUMENT(UINT, 2));')
insert_before('IDXGISwapChain_Present', 'RETURN(result);', 'if (sm_presenting) sm_present_event(result);')
src.write_text(prefix + text)
