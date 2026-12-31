#include "dial_owner.h"
#include "codes.h"

bool monitor_claim_dial(Monitor *m) {
    // The low byte is 1 once the computer has the dial. A monitor that lets us change it gives
    // COMPUTER as the maximum.
    enum { COMPUTER = 0x0101 };
    // It needs a moment to pass the dial on before the next message.
    enum { HANDOVER_MS = 100 };
    Vcp owner;
    if (!monitor_read_code(m, VCP_DIAL_OWNER, &owner, NULL)) return false;
    bool can_change = owner.max == COMPUTER, is_ours = (owner.current & 0xFF) == 1;
    if (!can_change || is_ours) return true;
    if (!monitor_write_code(m, VCP_DIAL_OWNER, COMPUTER, NULL, NULL)) return false;
    monitor_pause(m, HANDOVER_MS);
    return true;
}
