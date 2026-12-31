// The files and folders that a person picks. The system's dialog stays open while the app goes on,
// so what the file is for has to be remembered until the person has chosen, wherever the app is by
// then.
#pragma once
#include "app/app.h"

typedef enum {
    FILE_FOR_NOTHING,
    FILE_FOR_FIRMWARE,
    FILE_TO_EXPORT_PROFILE,
    FILE_TO_IMPORT_PROFILE,
    FILE_FOR_COLOR_REPORT,
    FILE_WITH_COLOR_PROFILE,
} FileErrandKind;
typedef struct {
    FileErrandKind kind;
    union {
        struct {
            char url[1024];
        } firmware;
        struct {
            char name[1024];
            bool for_displaywidget;
        } export_profile;
        struct {
            char serial[128];
        } color_report;
    };
} FileErrand;

// Each opens a dialog. Nothing happens while another one is open.
void pick_firmware_folder(FileErrand *errand, const char *url);
void pick_file_to_export(FileErrand *errand, const char *profile, bool for_displaywidget);
void pick_file_to_import(FileErrand *errand);
void pick_file_for_report(FileErrand *errand, const ColorReport *report);
void pick_color_profile(FileErrand *errand);

// At EV_DIALOG: does what the dialog was opened for, unless the person cancelled it.
void file_errand_finish(const FileErrand *errand, App *a);
