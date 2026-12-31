#include "dial_owner.h"
#include "base/clock.h"

// The low byte of the current value is 1 once the computer has the dial. A monitor that lets us
// change it reports COMPUTER as the maximum.
enum { VCP_DIAL_OWNER = 0x0F, COMPUTER = 0x0101 };
// The monitor needs a moment to pass the dial on before the next message.
enum { HANDOVER_MS = 100 };

bool monitor_claim_dial(Monitor *m) {
    Vcp owner;
    if (!monitor_get(m, VCP_DIAL_OWNER, &owner, NULL)) return false;
    bool can_change = owner.max == COMPUTER, is_ours = (owner.current & 0xFF) == 1;
    if (!can_change || is_ours) return true;
    if (!monitor_set(m, VCP_DIAL_OWNER, COMPUTER, NULL)) return false;
    sleep_ms(HANDOVER_MS);
    return true;
}
