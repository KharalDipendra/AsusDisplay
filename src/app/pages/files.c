// File dialogs that the pages open.
#include "pages.h"
#include "base/text.h"

static struct {
    FileTask task;
    char subject[1024];
} asked; // what the open dialog is for

void files_ask(FileTask task, const char *subject, const char *name) {
    static const DialogOptions dialogs[] = {
        [FILES_FIRMWARE_FOLDER] = {DIALOG_OPEN_FOLDER, .title = "Folder for the firmware"},
        [FILES_EXPORT_PROFILE] = {DIALOG_SAVE_FILE, .title = "Export profile", .filter = "json"},
        [FILES_EXPORT_DISPLAYWIDGET] = {DIALOG_SAVE_FILE, .title = "Export profile",
                                        .filter = "json"},
        [FILES_IMPORT_PROFILE] = {DIALOG_OPEN_FILE, .title = "Import a profile", .filter = "json"},
        [FILES_SAVE_REPORT] = {DIALOG_SAVE_FILE, .title = "Save the calibration report",
                               .filter = "html"},
        [FILES_INSTALL_ICC] = {DIALOG_OPEN_FILE, .title = "Install a color profile"},
    };
    DialogOptions o = dialogs[task];
    o.name = name;
    if (!dialog_open(&o)) return;
    asked.task = task;
    copy_text(asked.subject, sizeof asked.subject, subject ? subject : "");
}

void files_chosen(App *a) {
    const char *path = dialog_path();
    if (!path) return;
    switch (asked.task) {
    case FILES_FIRMWARE_FOLDER: app_download_firmware(asked.subject, path); break;
    case FILES_EXPORT_PROFILE: app_export_profile(a, asked.subject, path, false); break;
    case FILES_EXPORT_DISPLAYWIDGET: app_export_profile(a, asked.subject, path, true); break;
    case FILES_IMPORT_PROFILE: app_import_profile(a, path); break;
    case FILES_SAVE_REPORT: app_save_color_report(a, asked.subject, path); break;
    case FILES_INSTALL_ICC: app_install_icc(a, path); break;
    }
}
