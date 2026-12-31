// What comes from the internet, each on a thread of its own so that the monitors do not wait:
// firmware versions and files, factory colour reports, and new versions of this program.
#pragma once
#include "desk.h"

// False when the request is not about them.
bool downloads_request(Desk *d, const Request *r);
void downloads_check_update(bool by_hand);
