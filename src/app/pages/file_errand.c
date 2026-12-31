#include "file_errand.h"
#include "app/monitors_edit.h"
#include "base/text.h"
#include "desktop/file_dialog.h"

void pick_firmware_folder(FileErrand *errand, const char *url) {
    DialogOptions options = {DIALOG_OPEN_FOLDER, .title = "Folder for the firmware"};
    if (!dialog_open(&options)) return;
    errand->kind = FILE_FOR_FIRMWARE;
    copy_text(errand->firmware.url, sizeof errand->firmware.url, url);
}

void pick_file_to_export(FileErrand *errand, const char *profile, bool for_displaywidget) {
    Arena t = {0};
    DialogOptions options = {
        DIALOG_SAVE_FILE,
        .title = "Export profile",
        .name = str_fmt(&t, "%s.json", profile_file_name(&t, profile)),
        .filter = "json",
    };
    bool opened = dialog_open(&options);
    arena_release(&t);
    if (!opened) return;
    errand->kind = FILE_TO_EXPORT_PROFILE;
    errand->export_profile.for_displaywidget = for_displaywidget;
    copy_text(errand->export_profile.name, sizeof errand->export_profile.name, profile);
}

void pick_file_to_import(FileErrand *errand) {
    DialogOptions options = {DIALOG_OPEN_FILE, .title = "Import a profile", .filter = "json"};
    if (dialog_open(&options)) errand->kind = FILE_TO_IMPORT_PROFILE;
}

void pick_file_for_report(FileErrand *errand, const ColorReport *report) {
    Arena t = {0};
    DialogOptions options = {
        DIALOG_SAVE_FILE,
        .title = "Save the calibration report",
        .name = str_fmt(&t, "%s_%s_report.html", report->model, report->serial),
        .filter = "html",
    };
    bool opened = dialog_open(&options);
    arena_release(&t);
    if (!opened) return;
    errand->kind = FILE_FOR_COLOR_REPORT;
    copy_text(errand->color_report.serial, sizeof errand->color_report.serial, report->serial);
}

void pick_color_profile(FileErrand *errand) {
    DialogOptions options = {DIALOG_OPEN_FILE, .title = "Install a color profile"};
    if (dialog_open(&options)) errand->kind = FILE_WITH_COLOR_PROFILE;
}

void file_errand_finish(const FileErrand *errand, App *a) {
    const char *path = dialog_path();
    if (!path) return;
    switch (errand->kind) {
    case FILE_FOR_NOTHING: break;
    case FILE_FOR_FIRMWARE:
        monitors_download_firmware(&a->monitors, errand->firmware.url, path);
        break;
    case FILE_TO_EXPORT_PROFILE:
        profiles_export(errand->export_profile.name, path,
                        errand->export_profile.for_displaywidget);
        break;
    case FILE_TO_IMPORT_PROFILE: profiles_import(path); break;
    case FILE_FOR_COLOR_REPORT:
        app_say(a, monitors_save_color_report(&a->monitors, errand->color_report.serial, path));
        break;
    case FILE_WITH_COLOR_PROFILE: computer_install_color_profile(path); break;
    }
}
