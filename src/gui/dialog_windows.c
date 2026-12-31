// File dialogs and links.
#define COBJMACROS
#define INITGUID
#include "desktop_windows.h"
#include <shellapi.h>
#include <shobjidl.h>

static bool com_started;                                              // for the window thread, where the shell's objects live
static void start_com(void) {
    if (!com_started) com_started = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
}
void dialog_stop(void) {
    if (com_started) CoUninitialize();
    com_started = false;
}

// ---------------------------------------------------------------- file dialogs

typedef struct { Arena *arena; HWND owner; bool save, folder; const char *title, *name, *filter; char *path; } DialogJob;

// "JSON (*.json)" and "*.*".
static void offer_types(IFileDialog *d, Arena *a, const char *filter) {
    char *upper = str_dup(a, filter);
    for (char *c = upper; *c; c++) *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    COMDLG_FILTERSPEC types[] = {{utf16(a, str_fmt(a, "%s (*.%s)", upper, filter)), utf16(a, str_fmt(a, "*.%s", filter))}, {L"*.*", L"*.*"}};
    IFileDialog_SetFileTypes(d, COUNT(types), types);
    IFileDialog_SetDefaultExtension(d, utf16(a, filter));
}

static char *chosen_path(IFileDialog *d, Arena *a) {
    IShellItem *item = NULL;
    wchar_t *path = NULL;
    char *text = NULL;
    if (SUCCEEDED(IFileDialog_GetResult(d, &item))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) text = utf8_from16(a, path);
        CoTaskMemFree(path);
        IShellItem_Release(item);
    }
    return text;
}

static void dialog_job(void *arg) {
    DialogJob *j = arg;
    IFileDialog *d = NULL;
    start_com();
    if (FAILED(CoCreateInstance(j->save ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d))) return;
    DWORD options = 0;
    IFileDialog_GetOptions(d, &options);
    IFileDialog_SetOptions(d, options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (j->folder ? FOS_PICKFOLDERS : 0));
    if (j->title) IFileDialog_SetTitle(d, utf16(j->arena, j->title));
    if (j->name) IFileDialog_SetFileName(d, utf16(j->arena, j->name));
    if (j->filter) offer_types(d, j->arena, j->filter);
    if (SUCCEEDED(IFileDialog_Show(d, j->owner))) j->path = chosen_path(d, j->arena);  // fails when it was cancelled
    IFileDialog_Release(d);
}

char *dialog_open_folder(Arena *a, Window *w, const char *title) {
    DialogJob j = {.arena = a, .owner = w ? w->hwnd : NULL, .folder = true, .title = title};
    run_on_window_thread(dialog_job, &j);
    return j.path;
}

char *dialog_open_file(Arena *a, Window *w, const char *title, const char *filter) {
    DialogJob j = {.arena = a, .owner = w ? w->hwnd : NULL, .title = title, .filter = filter};
    run_on_window_thread(dialog_job, &j);
    return j.path;
}
char *dialog_save_file(Arena *a, Window *w, const char *title, const char *name, const char *filter) {
    DialogJob j = {.arena = a, .owner = w ? w->hwnd : NULL, .save = true, .title = title, .name = name, .filter = filter};
    run_on_window_thread(dialog_job, &j);
    return j.path;
}

// ---------------------------------------------------------------- links

typedef struct { const wchar_t *url; bool opened; } LinkJob;
static void link_job(void *arg) {
    LinkJob *j = arg;
    start_com();
    SHELLEXECUTEINFOW info = {.cbSize = sizeof info, .fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC, .hwnd = the_window.hwnd, .lpVerb = L"open",
                              .lpFile = j->url, .nShow = SW_SHOWNORMAL};
    j->opened = ShellExecuteExW(&info);
}

bool open_url(const char *url) {
    if (!str_starts(url, "https://") && !str_starts(url, "http://")) return false;  // ShellExecute also starts programs
    Arena a = {0};
    LinkJob j = {.url = utf16(&a, url)};
    run_on_window_thread(link_job, &j);
    arena_release(&a);
    return j.opened;
}
