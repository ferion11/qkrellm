/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pure helpers of the moon plugin: the phase from the date, its text, and the disc drawn
 * when the picture frames are missing. No I/O. */
#ifndef QKRELLM_MOON_CORE_H
#define QKRELLM_MOON_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): a C header */
enum {
    MOON_FRAMES = 32, /* pictures per cycle: 0 new, 8 first quarter, 16 full, 24 last */
};

typedef struct moon_phase
{
    double illuminated; /* lit fraction of the disc, 0..1 */
    int waxing;         /* 1 from new to full */
    int frame;          /* 0..MOON_FRAMES-1, northern view */
} moon_phase;

/* The phase at `unix_seconds` (UTC): Meeus, Astronomical Algorithms, ch. 47-48, low
 * precision (mean elongation, anomalies and the six largest terms of the phase angle;
 * the lit fraction is good to about 0.5 %). */
moon_phase moon_phase_at(double unix_seconds);

/* "New" (below 2 %), "Full" (above 98 %), else the lit part, "64%" (whether it waxes or
 * wanes shows in the picture; a longer text would not fit beside the label). */
void moon_text(moon_phase phase, char* out, size_t size);

/* The frame for the southern hemisphere view (mirrored): (MOON_FRAMES - frame) % FRAMES. */
int moon_southern_frame(int frame);

/* Draws the disc into `rgba` (size * size * 4 bytes, R G B A, straight alpha): lit part
 * pale with a darker limb, dark part dim, transparent outside, lit on the right while
 * waxing (northern view). tools/moon-frames.py uses the same shading. */
void moon_draw(moon_phase phase, int size, uint8_t* rgba);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* QKRELLM_MOON_CORE_H */
