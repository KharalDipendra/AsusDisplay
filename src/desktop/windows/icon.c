// Icons made from the app's picture, in the sizes that the taskbar, the title bar and the tray use
// on this monitor.
#include "windows_desktop.h"
#include "base/arena.h"
#include <string.h>

// ---- from a picture to an icon

// The average of the pixels in `from`. Colours count by their alpha, so that see-through pixels
// don't tint the edge.
static u32 average(const u32 *argb, int width, RECT from) {
    u32 alpha = 0, red = 0, green = 0, blue = 0, count = 0;
    for (int y = from.top; y < from.bottom; y++)
        for (int x = from.left; x < from.right; x++, count++) {
            u32 pixel = argb[y * width + x], a = pixel >> 24;
            alpha += a;
            red += (pixel >> 16 & 0xFF) * a;
            green += (pixel >> 8 & 0xFF) * a;
            blue += (pixel & 0xFF) * a;
        }
    if (!alpha) return 0;
    return alpha / count << 24 | red / alpha << 16 | green / alpha << 8 | blue / alpha;
}

// Each new pixel is the average of all it covers, so that a small icon made from a large picture
// stays smooth.
static void resample(const u32 *argb, int width, int height, u32 *out, int size) {
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            RECT from = {x * width / size, y * height / size, (x + 1) * width / size,
                         (y + 1) * height / size};
            from.right = MAX(from.right, from.left + 1);
            from.bottom = MAX(from.bottom, from.top + 1);
            out[y * size + x] = average(argb, width, from);
        }
}

// Icons need a mask as well. All black: the colours' alpha says what is see-through.
static HBITMAP black_mask(int size) {
    HBITMAP mask = CreateBitmap(size, size, 1, 1, NULL);
    HDC dc = CreateCompatibleDC(NULL);
    if (dc && mask) {
        HGDIOBJ old = SelectObject(dc, mask);
        PatBlt(dc, 0, 0, size, size, BLACKNESS);
        SelectObject(dc, old);
    }
    if (dc) DeleteDC(dc);
    return mask;
}

HICON icon_from_picture(const u32 *argb, int width, int height, int size) {
    if (size <= 0 || width <= 0 || height <= 0) return NULL;
    u32 *pixels;
    HBITMAP color = bitmap_of_pixels(NULL, size, size, &pixels), mask = black_mask(size);
    HICON icon = NULL;
    if (color && mask) {
        resample(argb, width, height, pixels, size);
        icon = CreateIconIndirect(&(ICONINFO){.fIcon = TRUE, .hbmMask = mask, .hbmColor = color});
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

// ---- the window's

static void destroy(HICON icon) {
    if (icon) DestroyIcon(icon);
}

void window_icon_make(Window *w, UINT dpi) {
    WindowIcon *i = &w->icon, old = *i;
    if (!i->argb) return;
    i->taskbar = icon_from_picture(i->argb, i->width, i->height,
                                   GetSystemMetricsForDpi(SM_CXICON, dpi));
    i->title_bar = icon_from_picture(i->argb, i->width, i->height,
                                     GetSystemMetricsForDpi(SM_CXSMICON, dpi));
    SendMessageW(w->hwnd, WM_SETICON, ICON_BIG, (LPARAM)i->taskbar);
    SendMessageW(w->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)i->title_bar);
    destroy(old.taskbar);
    destroy(old.title_bar);
}

void window_icon_free(WindowIcon *icon) {
    destroy(icon->taskbar);
    destroy(icon->title_bar);
    arena_release(&icon->arena);
    *icon = (WindowIcon){0};
}

typedef struct {
    Window *window;
    const u32 *argb;
    int width, height;
} IconJob;

static void icon_job(void *job) {
    const IconJob *j = job;
    WindowIcon *i = &j->window->icon;
    size_t pixels = (size_t)j->width * (size_t)j->height;
    arena_reset(&i->arena);
    i->argb = memcpy(NEW_ARRAY(&i->arena, u32, pixels), j->argb, pixels * sizeof *j->argb);
    i->width = j->width;
    i->height = j->height;
    window_icon_make(j->window, (UINT)j->window->dpi);
}

void window_set_icon(Window *w, const u32 *argb, int width, int height) {
    run_on_window_thread(icon_job, &(IconJob){w, argb, width, height});
}
