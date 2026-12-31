// The settings of the operating system that the app shows, and its colour profiles.
#pragma once
#include "desk.h"

// False when the request is not about them.
bool computer_request(Desk *d, const Request *r);
void computer_publish(void);
void computer_publish_color_profiles(void);
