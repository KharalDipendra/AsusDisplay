// The picture that the app draws, and copying it to the screen. The main thread does that after
// each frame, the window thread when Windows has lost a part of the window.
#include "windows_desktop.h"
#include "base/thread.h"

// ---- the bitmap

// The first pixel is at the top left.
HBITMAP bitmap_of_pixels(HDC dc, int width, int height, u32 **pixels) {
    enum { TOP_DOWN = -1 };
    const BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader,
                                           .biWidth = width,
                                           .biHeight = TOP_DOWN * height,
                                           .biPlanes = 1,
                                           .biBitCount = 32}};
    void *memory = NULL;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &memory, NULL, 0);
    *pixels = memory;
    return bitmap;
}

// Changing the bitmap needs the lock.
static void let_go(Picture *p) {
    if (p->dc) {
        SelectObject(p->dc, p->old_bitmap);
        DeleteObject(p->bitmap);
        DeleteDC(p->dc);
    }
    p->dc = NULL;
    p->pixels = NULL;
    p->drawn = false;
}

static void out_of_memory(void) {
    MessageBoxW(NULL, L"Out of memory for the window's picture.", desktop.name, MB_ICONERROR);
    ExitProcess(1);
}

static void make(Picture *p, int width, int height) {
    p->dc = CreateCompatibleDC(NULL);
    p->bitmap = p->dc ? bitmap_of_pixels(p->dc, width, height, &p->pixels) : NULL;
    if (!p->bitmap) out_of_memory();
    p->old_bitmap = SelectObject(p->dc, p->bitmap);
    p->width = width;
    p->height = height;
}

// Has room for more than asked, so that a window that is being resized does not need new memory for
// every step.
void picture_fit(Picture *p, int width, int height) {
    enum { STEP = 256 };
    width = (width + STEP - 1) / STEP * STEP;
    height = (height + STEP - 1) / STEP * STEP;
    mutex_lock(&p->lock);
    if (!p->dc || p->width != width || p->height != height) {
        let_go(p);
        make(p, width, height);
    }
    mutex_unlock(&p->lock);
}

void picture_free(Picture *p) {
    mutex_lock(&p->lock);
    let_go(p);
    mutex_unlock(&p->lock);
}

u32 *window_pixels(int *stride) {
    // The last frame's copying must be done.
    GdiFlush();
    *stride = desktop.window.picture.width;
    return desktop.window.picture.pixels;
}

// ---- to the screen

static void copy_to(HDC screen, const Picture *p, RECT r) {
    if (p->drawn)
        BitBlt(screen, r.left, r.top, r.right - r.left, r.bottom - r.top, p->dc, r.left, r.top,
               SRCCOPY);
}

static void copy_changes(Window *w, const Rect *changed, size_t count) {
    Picture *p = &w->picture;
    HDC screen = GetDC(w->hwnd);
    mutex_lock(&p->lock);
    p->drawn = true;
    for (size_t i = 0; screen && i < count; i++) {
        Rect r = changed[i];
        copy_to(
            screen, p,
            (RECT){MAX(r.x, 0), MAX(r.y, 0), MIN(r.x + r.w, w->width), MIN(r.y + r.h, w->height)});
    }
    GdiFlush();
    mutex_unlock(&p->lock);
    if (screen) ReleaseDC(w->hwnd, screen);
}

static bool has_newest_size(Window *w) {
    mutex_lock(&w->lock);
    bool newest = w->width == w->client_width && w->height == w->client_height;
    mutex_unlock(&w->lock);
    return newest;
}

void window_present(const Rect *changed, size_t count) {
    Window *w = &desktop.window;
    copy_changes(w, changed, count);
    if (has_newest_size(w)) SetEvent(desktop.window_thread.size_drawn);
    if (w->show_when_drawn) window_show();
}

void window_present_all(void) {
    window_present(&(Rect){0, 0, desktop.window.width, desktop.window.height}, 1);
}

void picture_paint(Window *w) {
    PAINTSTRUCT paint;
    HDC screen = BeginPaint(w->hwnd, &paint);
    mutex_lock(&w->picture.lock);
    if (screen) copy_to(screen, &w->picture, paint.rcPaint);
    GdiFlush();
    mutex_unlock(&w->picture.lock);
    EndPaint(w->hwnd, &paint);
}
