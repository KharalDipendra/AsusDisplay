// The profiles kept on this computer: saving, deleting, exporting and importing them. Applying one
// is in change.h.
#pragma once
#include "desk.h"

// False when the request is not about them.
bool profiles_request(Desk *d, const Request *r);
void profiles_publish(void);
