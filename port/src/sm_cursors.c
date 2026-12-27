// Windows .cur files carry their own hotspot. A menu cursor must have a
// nonzero handle so SetCursor(NULL) can independently hide it during play.
#include "rt.h"

void I_gdi32_dll_CreateBitmap(CPU *);
void I_gdi32_dll_DeleteObject(CPU *);
void I_user32_dll_CreateIconIndirect(CPU *);
void I_user32_dll_LoadCursorW(CPU *);

static uint64_t sm_make_cursor(uint8_t *pixels, int width, int height, int x, int y) {
    // CreateBitmap copies top-down BGRA. CreateIconIndirect retains its own
    // native image, so the temporary GDI bitmap can be released immediately.
    uint64_t stack[6] = { [5] = G(pixels) };
    CPU args = { .rcx = (uint64_t)width, .rdx = (uint64_t)height, .r8 = 1, .r9 = 32, .rsp = G(stack) };
    I_gdi32_dll_CreateBitmap(&args);
    uint64_t bitmap = args.rax;
    if (!bitmap)
        return 0;
    uint8_t info[32] = {0}; // Win64 ICONINFO, fIcon == FALSE
    wr32(G(info) + 4, (uint32_t)x);
    wr32(G(info) + 8, (uint32_t)y);
    wr64(G(info) + 24, bitmap);
    args.rcx = G(info);
    I_user32_dll_CreateIconIndirect(&args);
    uint64_t result = args.rax;
    args.rcx = bitmap;
    I_gdi32_dll_DeleteObject(&args);
    return result;
}

// The game ships 32-bit uncompressed DIBs. Prefer the standard 32-pixel
// resource, skipping unsupported entries in multi-size cursor files.
static uint64_t sm_decode_cursor(const uint8_t *bytes, size_t length) {
    if (length < 6 || rd16(G(bytes)) != 0 || rd16(G(bytes) + 2) != 2)
        return 0;
    size_t count = rd16(G(bytes) + 4);
    size_t directory = 6 + 16 * count;
    if (directory > length)
        return 0;
    const uint8_t *best = NULL;
    int width = 0, height = 0, x = 0, y = 0, distance = INT32_MAX;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *item = bytes + 6 + 16 * i;
        int w = item[0] ? item[0] : 256;
        int h = item[1] ? item[1] : 256;
        int hx = rd16(G(item) + 4), hy = rd16(G(item) + 6);
        size_t size = rd32(G(item) + 8), offset = rd32(G(item) + 12);
        size_t stride = ((size_t)w + 31) / 32 * 4;
        if (hx >= w || hy >= h || offset < directory || offset > length || size > length - offset ||
            size < 40 + (4 * w + stride) * h)
            continue;
        const uint8_t *dib = bytes + offset;
        if (rd32(G(dib)) != 40 || rd32(G(dib) + 4) != (uint32_t)w ||
            rd32(G(dib) + 8) != (uint32_t)(2 * h) || rd16(G(dib) + 12) != 1 ||
            rd16(G(dib) + 14) != 32 || rd32(G(dib) + 16) != 0 || rd32(G(dib) + 32) != 0)
            continue;
        int score = abs(w - 32) + abs(h - 32);
        if (score < distance) {
            best = dib + 40;
            width = w;
            height = h;
            x = hx;
            y = hy;
            distance = score;
        }
    }
    if (!best)
        return 0;
    size_t row = (size_t)width * 4;
    uint8_t *pixels = malloc(row * height);
    if (!pixels)
        return 0;
    int has_alpha = 0;
    for (int r = 0; r < height; ++r) {
        uint8_t *out = pixels + r * row;
        memcpy(out, best + (height - r - 1) * row, row);
        for (int col = 0; col < width; ++col)
            has_alpha |= out[4 * col + 3];
    }
    // Older 32-bit resources leave alpha at zero and use a DWORD-aligned
    // monochrome AND mask. A set bit means transparent.
    if (!has_alpha) {
        size_t stride = ((size_t)width + 31) / 32 * 4;
        const uint8_t *mask = best + row * height;
        for (int r = 0; r < height; ++r) {
            const uint8_t *line = mask + (height - r - 1) * stride;
            for (int col = 0; col < width; ++col)
                pixels[r * row + 4 * col + 3] = line[col / 8] & (0x80 >> (col % 8)) ? 0 : 255;
        }
    }
    uint64_t result = sm_make_cursor(pixels, width, height, x, y);
    free(pixels);
    return result;
}

void I_user32_dll_LoadCursorFromFileW(CPU *c) {
    char *win = A0 ? w16_to_utf8(PTR(A0)) : NULL;
    char *path = win ? rt_host_path(win) : NULL;
    free(win);
    FILE *file = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!file) {
        set_last_error(2); // ERROR_FILE_NOT_FOUND
        RET(0);
        return;
    }
    uint64_t handle = 0;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (size > 0 && size <= 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0) {
        uint8_t *bytes = malloc((size_t)size);
        if (bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size)
            handle = sm_decode_cursor(bytes, (size_t)size);
        free(bytes);
    }
    fclose(file);
    if (!handle) {
        // Unsupported image layouts still need a visible pointer in menus.
        CPU arrow = { .rdx = 32512 }; // IDC_ARROW
        I_user32_dll_LoadCursorW(&arrow);
        handle = arrow.rax;
    }
    RET(handle);
}
