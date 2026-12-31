#include "firmware_version.h"
#include <stdio.h>

bool monitor_firmware_versions(Monitor *m, u16 *version, u16 *mcu, Err *err) {
    *mcu = 0;
    if (!monitor_firmware(m, version))
        return fail(err, "couldn't read firmware version from %s", m->model);
    if (m->is_self_calibrating && !monitor_mcu_firmware(m, mcu)) *mcu = 0;
    return true;
}

void firmware_label(u16 version, char out[12]) {
    const char *prefix = version <= 100 ? "MCE" : "MCM";
    snprintf(out, 12, "%s%03u", prefix, version);
}
