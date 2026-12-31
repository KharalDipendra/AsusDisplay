// Opening a link in the browser. The shell needs COM for that, which is started on the window
// thread with the first link.
#include "windows_desktop.h"
#include "base/text.h"
#include "base/utf16.h"
#include "desktop/links.h"
#include <objbase.h>
#include <shellapi.h>

typedef struct {
    const wchar_t *url;
    bool opened;
} LinkJob;

static void link_job(void *job) {
    LinkJob *j = job;
    if (!desktop.com_started) {
        HRESULT started = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        desktop.com_started = SUCCEEDED(started);
    }
    SHELLEXECUTEINFOW info = {.cbSize = sizeof info,
                              .fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC,
                              .hwnd = desktop.window.hwnd,
                              .lpVerb = L"open",
                              .lpFile = j->url,
                              .nShow = SW_SHOWNORMAL};
    j->opened = ShellExecuteExW(&info);
}

void links_stop(void) {
    if (desktop.com_started) CoUninitialize();
    desktop.com_started = false;
}

bool open_url(const char *url) {
    // The shell starts programs as well.
    if (!str_starts(url, "https://") && !str_starts(url, "http://")) return false;
    Arena a = {0};
    LinkJob j = {.url = utf16(&a, url)};
    run_posted_on_window_thread(link_job, &j);
    arena_release(&a);
    return j.opened;
}
