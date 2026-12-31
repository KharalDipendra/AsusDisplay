// File dialogs and links.
#define COBJMACROS
#define INITGUID
#include "windows_desktop.h"
#include "base/text.h"
#include "base/thread.h"
#include "base/utf16.h"
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

// ---- file dialogs

// The dialog has a thread of its own, so the window's goes on. The system still treats our window
// as its owner: keeps the dialog above it and gives it no input until the dialog is closed.
static struct {
    bool open;   // until EV_DIALOG has been handed out
    Arena arena; // the thread's while the dialog is open
    DialogOptions wanted;
    HWND owner;
    DWORD thread;
    const char *path;
} dialog;

// "JSON (*.json)" and "*.*".
static void offer_types(IFileDialog *d, Arena *a, const char *filter) {
    char *upper = str_dup(a, filter);
    for (char *c = upper; *c; c++)
        *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    COMDLG_FILTERSPEC types[] = {
        {utf16(a, str_fmt(a, "%s (*.%s)", upper, filter)), utf16(a, str_fmt(a, "*.%s", filter))},
        {L"*.*", L"*.*"}};
    IFileDialog_SetFileTypes(d, COUNT(types), types);
    IFileDialog_SetDefaultExtension(d, utf16(a, filter));
}

static char *chosen_path(IFileDialog *d, Arena *a) {
    IShellItem *item = NULL;
    wchar_t *path = NULL;
    char *text = NULL;
    if (SUCCEEDED(IFileDialog_GetResult(d, &item))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path)))
            text = utf8_from16(a, path);
        CoTaskMemFree(path);
        IShellItem_Release(item);
    }
    return text;
}

static void start_in_home(IFileDialog *d) {
    IShellItem *home = NULL;
    if (FAILED(SHGetKnownFolderItem(&FOLDERID_Profile, KF_FLAG_DEFAULT, NULL, &IID_IShellItem,
                                    (void **)&home)))
        return;
    IFileDialog_SetFolder(d, home);
    IShellItem_Release(home);
}

static const char *ask_person(void) {
    const DialogOptions *o = &dialog.wanted;
    Arena *a = &dialog.arena;
    IFileDialog *d = NULL;
    const CLSID *kind = o->kind == DIALOG_SAVE_FILE ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog;
    if (FAILED(CoCreateInstance(kind, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d)))
        return NULL;
    DWORD options = 0;
    IFileDialog_GetOptions(d, &options);
    IFileDialog_SetOptions(d, options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR
                                  | (o->kind == DIALOG_OPEN_FOLDER ? FOS_PICKFOLDERS : 0));
    if (o->title) IFileDialog_SetTitle(d, utf16(a, o->title));
    if (o->name) IFileDialog_SetFileName(d, utf16(a, o->name));
    if (o->filter) offer_types(d, a, o->filter);
    if (o->kind == DIALOG_SAVE_FILE) start_in_home(d);
    const char *path = SUCCEEDED(IFileDialog_Show(d, dialog.owner))
                           ? chosen_path(d, a)
                           : NULL; // fails when it was cancelled
    IFileDialog_Release(d);
    return path;
}

static void dialog_thread(void *unused) {
    (void)unused;
    bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    dialog.path = ask_person();
    if (com) CoUninitialize();
    push_event((Event){.kind = EV_DIALOG});
}

static char *copy_or_null(Arena *a, const char *text) {
    return text ? str_dup(a, text) : NULL;
}

bool dialog_open(const DialogOptions *o) {
    if (dialog.open) return false;
    Thread thread;
    Arena *a = &dialog.arena;
    arena_reset(a);
    dialog.path = NULL;
    dialog.owner = the_window.hwnd;
    dialog.wanted = (DialogOptions){o->kind, copy_or_null(a, o->title), copy_or_null(a, o->name),
                                    copy_or_null(a, o->filter)};
    dialog.open = thread_start(&thread, dialog_thread, NULL);
    if (!dialog.open) return false;
    dialog.thread = GetThreadId(thread);
    thread_detach(thread);
    return true;
}
void dialog_closed(void) {
    dialog.open = false;
}

static BOOL CALLBACK close_window(HWND hwnd, LPARAM unused) {
    (void)unused;
    if (IsWindowVisible(hwnd)) PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}
void dialog_cancel(void) {
    if (dialog.open)
        EnumThreadWindows(dialog.thread, close_window,
                          0); // also the question whether to replace a file
}
const char *dialog_path(void) {
    return dialog.path;
}

// ---- links

static bool com_started; // for the window thread
void links_stop(void) {
    if (com_started) CoUninitialize();
    com_started = false;
}

typedef struct {
    const wchar_t *url;
    bool opened;
} LinkJob;
static void link_job(void *arg) {
    LinkJob *j = arg;
    if (!com_started)
        com_started = SUCCEEDED(
            CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    SHELLEXECUTEINFOW info = {.cbSize = sizeof info,
                              .fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC,
                              .hwnd = the_window.hwnd,
                              .lpVerb = L"open",
                              .lpFile = j->url,
                              .nShow = SW_SHOWNORMAL};
    j->opened = ShellExecuteExW(&info);
}

bool open_url(const char *url) {
    if (!str_starts(url, "https://") && !str_starts(url, "http://"))
        return false; // ShellExecute also starts programs
    Arena a = {0};
    LinkJob j = {.url = utf16(&a, url)};
    run_with_com(link_job, &j);
    arena_release(&a);
    return j.opened;
}
