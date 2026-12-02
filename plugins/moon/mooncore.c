/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mooncore.h"

#include <math.h>
#include <stdio.h>

/* C naming by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

static const double kPi = 3.14159265358979323846;

static double radians(double degrees)
{
    return degrees * kPi / 180.0;
}

static double normalized(double degrees)
{
    const double d = fmod(degrees, 360.0);
    return d < 0.0 ? d + 360.0 : d;
}

moon_phase moon_phase_at(double unix_seconds)
{
    const double jd = (unix_seconds / 86400.0) + 2440587.5;
    const double t = (jd - 2451545.0) / 36525.0;
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double t4 = t3 * t;
    /* Mean elongation of the moon, mean anomalies of the sun and the moon (degrees). */
    const double d = normalized(297.8501921 + (445267.1114034 * t) - (0.0018819 * t2) +
                                (t3 / 545868.0) - (t4 / 113065000.0));
    const double m =
        normalized(357.5291092 + (35999.0502909 * t) - (0.0001536 * t2) + (t3 / 24490000.0));
    const double mp = normalized(134.9633964 + (477198.8675055 * t) + (0.0087414 * t2) +
                                 (t3 / 69699.0) - (t4 / 14712000.0));
    /* Phase angle (Meeus 48.4). */
    double i = 180.0 - d - (6.289 * sin(radians(mp))) + (2.100 * sin(radians(m))) -
               (1.274 * sin(radians((2.0 * d) - mp))) - (0.658 * sin(radians(2.0 * d))) -
               (0.214 * sin(radians(2.0 * mp))) - (0.110 * sin(radians(d)));
    i = normalized(i);
    if (i > 180.0) {
        i = 360.0 - i;
    }
    moon_phase phase;
    phase.illuminated = (1.0 + cos(radians(i))) / 2.0;
    phase.waxing = d < 180.0;
    const double elongation = 180.0 - i; /* 0 new .. 180 full */
    const double cycle = phase.waxing ? elongation / 360.0 : 1.0 - (elongation / 360.0);
    phase.frame = (int)lround(cycle * MOON_FRAMES) % MOON_FRAMES;
    return phase;
}

void moon_text(moon_phase phase, char* out, size_t size)
{
    if (phase.illuminated < 0.02) {
        snprintf(out, size, "New");
    } else if (phase.illuminated > 0.98) {
        snprintf(out, size, "Full");
    } else {
        snprintf(out, size, "%s %d%%", phase.waxing ? "Wax" : "Wane",
                 (int)lround(phase.illuminated * 100.0));
    }
}

int moon_southern_frame(int frame)
{
    return (MOON_FRAMES - frame) % MOON_FRAMES;
}

static double clamp01(double v)
{
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

void moon_draw(moon_phase phase, int size, uint8_t* rgba)
{
    /* The sun's direction seen from the moon, in view space (x right, y down, z toward the
     * viewer): behind the moon at new, in front at full, to the right while waxing. */
    const double elongation = acos(1.0 - (2.0 * clamp01(phase.illuminated)));
    const double sx = (phase.waxing ? 1.0 : -1.0) * sin(elongation);
    const double sz = -cos(elongation);
    const double radius = ((double)size / 2.0) - 1.0;
    const double centre = (double)size / 2.0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            uint8_t* px = rgba + ((((size_t)y * (size_t)size) + (size_t)x) * 4U);
            const double nx = ((x + 0.5) - centre) / radius;
            const double ny = ((y + 0.5) - centre) / radius;
            const double r2 = (nx * nx) + (ny * ny);
            const double edge = clamp01(((1.0 - sqrt(r2)) * radius) + 0.5); /* antialiased */
            if (edge <= 0.0) {
                px[0] = px[1] = px[2] = px[3] = 0;
                continue;
            }
            const double nz = sqrt(r2 < 1.0 ? 1.0 - r2 : 0.0);
            const double light = clamp01(((nx * sx) + (nz * sz)) * 4.0); /* soft terminator */
            const double limb = 0.75 + (0.25 * nz);
            const double lit[3] = {232.0 * limb, 228.0 * limb, 216.0 * limb};
            const double dark[3] = {52.0, 54.0, 62.0};
            for (int c = 0; c < 3; ++c) {
                px[c] = (uint8_t)lround(dark[c] + ((lit[c] - dark[c]) * light));
            }
            px[3] = (uint8_t)lround(edge * 255.0);
        }
    }
}

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
