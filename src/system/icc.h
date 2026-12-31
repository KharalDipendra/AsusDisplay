// ICC colour profiles, and starting ASUS ProArt Calibration.
#pragma once
#include "base/error.h"
#include "base/str_list.h"

StrList icc_directories(Arena *a);
StrList icc_list(Arena *a);
char *icc_install(Arena *a, const char *source, Err *err); // where it was put
char *proart_calibration_launch(Arena *a, const char *model, const char *serial, const char *preset,
                                Err *err); // serial, preset may be NULL
