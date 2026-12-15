#include "text.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pages.h"

void bc_fmt(char* out, int cap, double v, int decimals, int known, int german) {
    if (!known || !isfinite(v)) {
        snprintf(out, cap, "\xE2\x80\x93");  // en dash
        return;
    }
    char raw[48];
    snprintf(raw, sizeof(raw), "%.*f", decimals, v);
    const char* dot = strchr(raw, '.');
    const int intLen = dot ? (int)(dot - raw) : (int)strlen(raw);
    const int negative = raw[0] == '-';
    const int digits = intLen - negative;
    int n = 0;
    for (int i = 0; i < intLen && n < cap - 4; ++i) {
        out[n++] = raw[i];
        const int left = intLen - i - 1;
        // Thousands gap only from five digits: 9999 stays compact, 48 213 reads better.
        if (digits >= 5 && i >= negative && left > 0 && left % 3 == 0) out[n++] = german ? '.' : ',';
    }
    if (dot && n < cap - 2) {
        out[n++] = german ? ',' : '.';
        for (const char* p = dot + 1; *p && n < cap - 1; ++p) out[n++] = *p;
    }
    out[n] = 0;
}

const char* bc_tr(const BcModel* m, const char* german, const char* english) {
    return m->german ? german : english;
}

const char* bc_consumption_unit(const BcModel* m, double now) {
    return bc_electric(m, now) ? "kWh/100 km" : "l/100 km";
}

void bc_list_text(const BcModel* m, int page, double now, char* out, int cap) {
    char v[32];
    const char* dot = " \xC2\xB7 ";  // middle dot
    switch (page) {
    case PAGE_OVERVIEW:
        bc_fmt(v, sizeof(v), m->v[V_SPEED].value, 0, bc_known(m, V_SPEED, now), m->german);
        snprintf(out, cap, "%s%s%s km/h", bc_tr(m, "\xC3\x9C" "bersicht", "Overview"), dot, v);
        break;
    case PAGE_ENERGY:
        if (bc_electric(m, now)) {
            bc_fmt(v, sizeof(v), m->v[V_SOC].value, 0, bc_known(m, V_SOC, now), m->german);
            snprintf(out, cap, "%s%s%s %%", bc_tr(m, "Energie & Laden", "Energy & charging"), dot, v);
        } else {
            bc_fmt(v, sizeof(v), m->v[V_FUEL_RANGE].value, 0, bc_known(m, V_FUEL_RANGE, now), m->german);
            snprintf(out, cap, "%s%s%s km", bc_tr(m, "Energie & Tank", "Energy & fuel"), dot, v);
        }
        break;
    case PAGE_TRIP: {
        const double km = bc_trip_km(m);
        bc_fmt(v, sizeof(v), km, 1, km >= 0, m->german);
        snprintf(out, cap, "%s%s%s km", bc_tr(m, "Fahrt", "Trip"), dot, v);
        break;
    }
    default:
        if (bc_electric(m, now)) {
            bc_fmt(v, sizeof(v), m->v[V_TORQUE].value, 0, bc_known(m, V_TORQUE, now), m->german);
            snprintf(out, cap, "%s%s%s Nm", bc_tr(m, "Antrieb & Umgebung", "Drive & surroundings"), dot, v);
        } else {
            bc_fmt(v, sizeof(v), m->v[V_ENGINE_TEMP].value, 0, bc_known(m, V_ENGINE_TEMP, now), m->german);
            snprintf(out, cap, "%s%s%s \xC2\xB0" "C", bc_tr(m, "Motor & Umgebung", "Engine & surroundings"), dot, v);
        }
        break;
    }
}
