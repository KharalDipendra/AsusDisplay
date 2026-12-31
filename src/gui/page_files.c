// File dialogs that the pages ask for.
#include "pages.h"

static struct { FileTask task; char subject[256]; } asked;

void files_ask(FileTask task, const char *subject) {
    asked.task = task;
    copy_text(asked.subject, sizeof asked.subject, subject ? subject : "");
}
bool files_asked(void) { return asked.task != FILES_NONE; }

static char *profile_target(Arena *t, Window *w) {
    return dialog_save_file(t, w, "Export profile", str_fmt(t, "%s.json", profile_file_name(t, asked.subject)), "json");
}

void files_run(App *a, Window *w) {
    Arena t = {0};
    FileTask task = asked.task;
    asked.task = FILES_NONE;
    char *path = NULL;
    switch (task) {
    case FILES_NONE: break;
    case FILES_FIRMWARE_FOLDER:
        if ((path = dialog_open_folder(&t, w, "Folder for the firmware"))) app_download_firmware(a, path);
        break;
    case FILES_EXPORT_PROFILE:
    case FILES_EXPORT_DISPLAYWIDGET:
        if ((path = profile_target(&t, w))) app_export_profile(a, asked.subject, path, task == FILES_EXPORT_DISPLAYWIDGET);
        break;
    case FILES_IMPORT_PROFILE:
        if ((path = dialog_open_file(&t, w, "Import a profile", "json"))) app_import_profile(a, path);
        break;
    case FILES_SAVE_REPORT:
        if ((path = dialog_save_file(&t, w, "Save the calibration report", asked.subject, "html"))) app_save_color_report(a, path);
        break;
    case FILES_INSTALL_ICC:
        if ((path = dialog_open_file(&t, w, "Install a color profile", NULL))) app_install_icc(a, path);
        break;
    }
    arena_release(&t);
}
