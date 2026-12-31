#include "calibration.h"

char *proart_calibration_launch(UNUSED Arena *a, UNUSED const char *model,
                                UNUSED const char *serial, UNUSED const char *preset, Err *err) {
    fail(
        err,
        "ASUS ProArt Calibration external binary is Windows-only; use DisplayCAL / ArgyllCMS on Linux");
    return NULL;
}
