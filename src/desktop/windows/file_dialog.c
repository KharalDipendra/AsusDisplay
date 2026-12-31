// The system's file dialog. It runs on a thread of its own, so the window's goes on. The system
// still treats our window as its owner: keeps the dialog above it and gives it no input until the
// dialog is closed.
#define COBJMACROS
#define INITGUID
#include "windows_desktop.h"
#include "base/text.h"
#include "base/thread.h"
#include "base/utf16.h"
#include <knownfolders.h>
#include <shlobj.h>

// ---- on the dialog's thread

// "JSON (*.json)" and "*.*".
static void offer_types(IFileDialog *d, Arena *a, const char *extension) {
    char *upper = str_dup(a, extension);
    for (char *c = upper; *c; c++)
        *c = (char)to_upper(*c);
    COMDLG_FILTERSPEC types[] = {{utf16(a, str_fmt(a, "%s (*.%s)", upper, extension)),
                                  utf16(a, str_fmt(a, "*.%s", extension))},
                                 {L"*.*", L"*.*"}};
    IFileDialog_SetFileTypes(d, COUNT(types), types);
    IFileDialog_SetDefaultExtension(d, utf16(a, extension));
}

static void start_in_home(IFileDialog *d) {
    IShellItem *home = NULL;
    if (FAILED(SHGetKnownFolderItem(&FOLDERID_Profile, KF_FLAG_DEFAULT, NULL, &IID_IShellItem,
                                    (void **)&home)))
        return;
    IFileDialog_SetFolder(d, home);
    IShellItem_Release(home);
}

static void set_up(IFileDialog *d, const DialogOptions *o, Arena *a) {
    DWORD options = 0;
    IFileDialog_GetOptions(d, &options);
    options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
    if (o->kind == DIALOG_OPEN_FOLDER) options |= FOS_PICKFOLDERS;
    IFileDialog_SetOptions(d, options);
    if (o->title) IFileDialog_SetTitle(d, utf16(a, o->title));
    if (o->name) IFileDialog_SetFileName(d, utf16(a, o->name));
    if (o->filter) offer_types(d, a, o->filter);
    if (o->kind == DIALOG_SAVE_FILE) start_in_home(d);
}

static const char *chosen_path(IFileDialog *d, Arena *a) {
    IShellItem *item = NULL;
    if (FAILED(IFileDialog_GetResult(d, &item))) return NULL;
    wchar_t *path = NULL;
    const char *text = NULL;
    if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path)))
        text = utf8_from16(a, path);
    CoTaskMemFree(path);
    IShellItem_Release(item);
    return text;
}

// NULL when the person cancels.
static const char *ask_person(FileDialog *dialog) {
    bool saves = dialog->options.kind == DIALOG_SAVE_FILE;
    IFileDialog *d = NULL;
    if (FAILED(CoCreateInstance(saves ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL,
                                CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d)))
        return NULL;
    set_up(d, &dialog->options, &dialog->arena);
    const char *path = NULL;
    if (SUCCEEDED(IFileDialog_Show(d, dialog->owner))) path = chosen_path(d, &dialog->arena);
    IFileDialog_Release(d);
    return path;
}

static void dialog_thread(void *unused) {
    (void)unused;
    bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    desktop.dialog.path = ask_person(&desktop.dialog);
    if (com) CoUninitialize();
    push_event((DesktopEvent){.kind = EV_DIALOG});
}

// ---- on the main thread

static char *copy_or_null(Arena *a, const char *text) {
    return text ? str_dup(a, text) : NULL;
}

bool dialog_open(const DialogOptions *o) {
    FileDialog *dialog = &desktop.dialog;
    if (dialog->open) return false;
    Arena *a = &dialog->arena;
    arena_reset(a);
    dialog->path = NULL;
    dialog->owner = desktop.window.hwnd;
    dialog->options = (DialogOptions){.kind = o->kind,
                                      .title = copy_or_null(a, o->title),
                                      .name = copy_or_null(a, o->name),
                                      .filter = copy_or_null(a, o->filter)};
    Thread thread;
    dialog->open = thread_start(&thread, dialog_thread, NULL);
    if (!dialog->open) return false;
    dialog->thread = GetThreadId(thread);
    thread_detach(thread);
    return true;
}

void dialog_handed_out(void) {
    desktop.dialog.open = false;
}

const char *dialog_path(void) {
    return desktop.dialog.path;
}

static BOOL CALLBACK close_window(HWND hwnd, LPARAM unused) {
    (void)unused;
    if (IsWindowVisible(hwnd)) PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}

// Also closes the question whether to replace a file.
void dialog_cancel(void) {
    if (desktop.dialog.open) EnumThreadWindows(desktop.dialog.thread, close_window, 0);
}
