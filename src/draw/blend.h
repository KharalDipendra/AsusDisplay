// Laying a colour over a pixel of the picture. All of it is rounded the same way, with whole
// numbers, and in the header because it runs for every pixel.
#pragma once
#include "pixels.h"
#include "base/types.h"

#define OPAQUE 0xff000000u

// a * b / 255, rounded.
static inline u32 scale255(u32 a, u32 b) {
    u32 product = a * b + 128;
    return (product + (product >> 8)) >> 8;
}

// Two 8-bit channels in one word, 16 bits apart: (over * alpha + under * (255 - alpha)) / 255.
static inline u32 mix_pair(u32 over, u32 under, u32 alpha) {
    u32 sum = over * alpha + under * (255 - alpha) + 0x00800080;
    return (sum + (sum >> 8 & 0x00ff00ff)) >> 8 & 0x00ff00ff;
}

// `solid` has to be opaque; `alpha` says how much of it to show.
static inline u32 mix(u32 solid, u32 under, u32 alpha) {
    u32 even = mix_pair(solid & 0x00ff00ff, under & 0x00ff00ff, alpha);
    u32 odd = mix_pair(solid >> 8 & 0x00ff00ff, under >> 8 & 0x00ff00ff, alpha);
    return even | odd << 8;
}
