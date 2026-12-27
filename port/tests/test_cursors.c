// Synthetic Windows cursor resources. The native window and Steam are not used.
#include <assert.h>
#include <unistd.h>
#include "sm_cursors.c"

enum { Bitmap = 42, Cursor = 43, Arrow = 44 };
static int allocated, released, fail_create, width, height, hx, hy;
static uint32_t last_error;
static uint8_t image[32 * 32 * 4];
static char path[] = "cursor-test-XXXXXX";

char *w16_to_utf8(const uint16_t *name) { return strdup("example.cur"); }
char *rt_host_path(const char *name) { return strdup(path); }
void set_last_error(uint32_t err) { last_error = err; }
void I_user32_dll_LoadCursorW(CPU *c) {
    assert(A0 == 0 && A1 == 32512);
    RET(Arrow);
}
void I_gdi32_dll_CreateBitmap(CPU *c) {
    assert(A0 && A0 <= 32 && A1 && A1 <= 32 && A2 == 1 && A3 == 32);
    width = (int)A0;
    height = (int)A1;
    memcpy(image, PTR(AN(4)), (size_t)width * height * 4);
    ++allocated;
    RET(Bitmap);
}
void I_user32_dll_CreateIconIndirect(CPU *c) {
    assert(rd32(A0) == 0 && rd64(A0 + 24) == Bitmap);
    hx = (int)rd32(A0 + 4);
    hy = (int)rd32(A0 + 8);
    RET(fail_create ? 0 : Cursor);
}
void I_gdi32_dll_DeleteObject(CPU *c) {
    assert(A0 == Bitmap);
    ++released;
    RET(1);
}

static size_t entry(uint8_t *bytes, int index, size_t offset, int side) {
    size_t size = 40 + (size_t)side * (4 * side + 4);
    uint64_t dir = G(bytes) + 6 + index * 16;
    wr8(dir, (uint8_t)side);
    wr8(dir + 1, (uint8_t)side);
    wr16(dir + 4, (uint16_t)(side - 1));
    wr16(dir + 6, 0);
    wr32(dir + 8, (uint32_t)size);
    wr32(dir + 12, (uint32_t)offset);
    uint64_t dib = G(bytes) + offset;
    wr32(dib, 40);
    wr32(dib + 4, (uint32_t)side);
    wr32(dib + 8, (uint32_t)(2 * side));
    wr16(dib + 12, 1);
    wr16(dib + 14, 32);
    return offset + size;
}

int main(void) {
    uint8_t bytes[5000] = {0, 0, 2, 0, 1, 0};
    size_t length = entry(bytes, 0, 38, 2);
    uint8_t *bits = bytes + 38 + 40;
    bits[0] = 55;      // lower left, blue
    bits[8 + 2] = 77;  // upper left, red
    bits[8 + 3] = 123;
    assert(sm_decode_cursor(bytes, length) == Cursor);
    assert(width == 2 && height == 2 && hx == 1 && hy == 0);
    assert(image[2] == 77 && image[3] == 123 && image[8] == 55 && image[11] == 0);
    bits[8 + 3] = 0;
    bits[16] = 0x80; // lower left transparent
    bits[20] = 0x40; // upper right transparent
    assert(sm_decode_cursor(bytes, length) == Cursor);
    assert(image[3] == 255 && image[7] == 0 && image[11] == 0 && image[15] == 255);
    for (size_t n = 0; n < length; ++n)
        assert(sm_decode_cursor(bytes, n) == 0);
    bytes[10] = 2;
    assert(sm_decode_cursor(bytes, length) == 0); // hotspot outside the resource
    bytes[10] = 1;
    wr32(G(bytes) + 18, UINT32_MAX);
    assert(sm_decode_cursor(bytes, length) == 0);
    wr32(G(bytes) + 18, 38);
    bytes[4] = 2;
    length = entry(bytes, 1, length, 32);
    assert(sm_decode_cursor(bytes, length) == Cursor);
    assert(width == 32 && height == 32 && hx == 31 && hy == 0);

    int fd = mkstemp(path);
    assert(fd >= 0 && write(fd, bytes, length) == (ssize_t)length);
    assert(close(fd) == 0);
    uint16_t name[] = { 'x', 0 };
    CPU guest = { .rcx = G(name), .rdx = 88 };
    I_user32_dll_LoadCursorFromFileW(&guest);
    assert(guest.rax == Cursor && guest.rcx == G(name) && guest.rdx == 88);
    fail_create = 1;
    I_user32_dll_LoadCursorFromFileW(&guest);
    assert(guest.rax == Arrow && allocated == released);
    assert(unlink(path) == 0);
    I_user32_dll_LoadCursorFromFileW(&guest);
    assert(guest.rax == 0 && last_error == 2);
    puts("PASS cursor size, hotspot, alpha, AND mask, bounds, fallback and bitmap cleanup");
    return 0;
}
