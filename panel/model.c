#include "model.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- JSON numbers ---------------------------------------------------------------------------------------------------
typedef struct {
    const char* p;
    BcNumber* out;
    int cap, count, depth;
} Parser;

static void skip(Parser* ps) {
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r') ps->p++;
}

// A string; its text goes to buf (cut to cap - 1) when buf is given.
static int string(Parser* ps, char* buf, size_t cap) {
    if (*ps->p != '"') return 0;
    ps->p++;
    size_t n = 0;
    while (*ps->p && *ps->p != '"') {
        char c = *ps->p++;
        if (c == '\\') {
            if (!*ps->p) return 0;
            c = *ps->p++;
            if (c == 'u') {  // only ASCII keys matter: anything else becomes '?'
                for (int i = 0; i < 4; ++i)
                    if (!*ps->p++) return 0;
                c = '?';
            }
        }
        if (buf && n + 1 < cap) buf[n++] = c;
    }
    if (*ps->p != '"') return 0;
    ps->p++;
    if (buf) buf[n] = 0;
    return 1;
}

static int value(Parser* ps, char* path, size_t len);

static void add(Parser* ps, const char* path, double v) {
    if (ps->count < ps->cap) {
        BcNumber* n = &ps->out[ps->count];
        strncpy(n->path, path, sizeof(n->path) - 1);
        n->path[sizeof(n->path) - 1] = 0;
        n->value = v;
    }
    ps->count++;
}

static int member(Parser* ps, char* path, size_t len, const char* name) {
    size_t at = strlen(path);
    if (at && at + 1 < len) path[at] = '.', path[at + 1] = 0;
    strncat(path, name, len - strlen(path) - 1);
    int ok = value(ps, path, len);
    path[at] = 0;
    return ok;
}

static int value(Parser* ps, char* path, size_t len) {
    if (++ps->depth > 16) return 0;
    skip(ps);
    int ok = 1;
    if (*ps->p == '{' || *ps->p == '[') {
        const char close = *ps->p == '{' ? '}' : ']';
        const int object = close == '}';
        ps->p++;
        skip(ps);
        for (int index = 0; ok && *ps->p != close; ++index) {
            char name[48];
            if (object) {
                ok = string(ps, name, sizeof(name));
                skip(ps);
                if (!ok || *ps->p++ != ':') return 0;
            } else {
                name[0] = '0' + index % 10, name[1] = 0;
            }
            ok = member(ps, path, len, name);
            skip(ps);
            if (*ps->p == ',') {
                ps->p++;
                skip(ps);
            } else if (*ps->p != close) {
                return 0;
            }
        }
        if (*ps->p != close) return 0;
        ps->p++;
    } else if (*ps->p == '"') {
        ok = string(ps, NULL, 0);
    } else if (!strncmp(ps->p, "true", 4)) {
        add(ps, path, 1), ps->p += 4;
    } else if (!strncmp(ps->p, "false", 5)) {
        add(ps, path, 0), ps->p += 5;
    } else if (!strncmp(ps->p, "null", 4)) {
        ps->p += 4;
    } else {
        char* end;
        const double v = strtod(ps->p, &end);
        if (end == ps->p) return 0;
        ps->p = end;
        add(ps, path, v);
    }
    ps->depth--;
    return ok;
}

int bc_json_numbers(const char* json, BcNumber* out, int cap) {
    Parser ps = {json, out, cap, 0, 0};
    char path[64] = "";
    if (!value(&ps, path, sizeof(path))) return -1;
    skip(&ps);
    if (*ps.p) return -1;
    return ps.count < cap ? ps.count : cap;
}

// ---- CDS properties -------------------------------------------------------------------------------------------------
// Where each value sits in its property's text. A key names a path ("fuel.range"); one starting with '*' matches the
// end of any path ("*.range"). The last resort of a property flagged single is its only number.
typedef struct {
    const char* property;
    int id;
    const char* keys[4];
    int single;
} Mapping;

static const Mapping kMappings[] = {
    {"driving.speedActual", V_SPEED, {"speedActual", "*.speedActual"}, 1},
    {"engine.RPMSpeed", V_RPM, {"RPMSpeed", "*.RPMSpeed"}, 1},
    {"driving.odometer", V_ODO, {"odometer", "*.odometer"}, 1},
    {"driving.averageConsumption", V_AVG_CONS,
     {"averageConsumption.averageConsumption1", "*.averageConsumption1", "averageConsumption", "*.liquid1"}, 1},
    {"driving.averageSpeed", V_AVG_SPEED, {"averageSpeed.averageSpeed1", "*.averageSpeed1", "averageSpeed"}, 1},
    {"sensors.fuel", V_TANK, {"fuel.tanklevel", "*.tanklevel", "*.tankLevel"}, 0},
    {"sensors.fuel", V_FUEL_RANGE, {"fuel.range", "*.range"}, 0},
    {"sensors.SOCBatteryHybrid", V_SOC, {"SOCBatteryHybrid", "*.SOCBatteryHybrid", "*.SOC"}, 1},
    {"driving.displayRangeElectricVehicle", V_EV_RANGE, {"displayRangeElectricVehicle", "*.range"}, 1},
    {"sensors.battery", V_BATTERY, {"battery", "*.battery", "*.voltage"}, 1},
    {"sensors.batteryTemp", V_BATTERY_TEMP, {"batteryTemp", "*.batteryTemp", "*.temperature"}, 1},
    {"engine.temperature", V_ENGINE_TEMP, {"temperature.engine", "*.engine", "*.coolant"}, 0},
    {"engine.temperature", V_OIL_TEMP, {"temperature.oil", "*.oil"}, 0},
    {"sensors.temperatureExterior", V_EXT_TEMP, {"temperatureExterior", "*.temperatureExterior"}, 1},
    {"sensors.temperatureInterior", V_INT_TEMP, {"temperatureInterior", "*.temperatureInterior"}, 1},
    {"engine.torque", V_TORQUE, {"torque", "*.torque"}, 1},
    {"driving.acceleratorPedal", V_PEDAL, {"acceleratorPedal.position", "*.position", "acceleratorPedal"}, 1},
    {"driving.acceleration", V_ACC_LAT, {"acceleration.lateral", "*.lateral"}, 0},
    {"driving.acceleration", V_ACC_LONG, {"acceleration.longitudinal", "*.longitudinal"}, 0},
    {"navigation.GPSExtendedInfo", V_ALTITUDE, {"GPSExtendedInfo.altitude", "*.altitude"}, 0},
    {"navigation.GPSExtendedInfo", V_HEADING, {"GPSExtendedInfo.heading", "*.heading"}, 0},
    {"navigation.GPSPosition", V_LATITUDE, {"GPSPosition.latitude", "*.latitude"}, 0},
    {"navigation.GPSPosition", V_LONGITUDE, {"GPSPosition.longitude", "*.longitude"}, 0},
    {"driving.gear", V_GEAR, {"gear", "*.gear"}, 1},
    {"vehicle.fastCharging", V_FAST_CHARGING, {"fastCharging", "*.fastCharging", "*.status"}, 1},
    {"engine.consumption", V_CONSUMPTION, {"consumption", "*.consumption"}, 1},
};

static int find(const BcNumber* n, int count, const char* key, double* out) {
    for (int i = 0; i < count; ++i) {
        if (key[0] == '*') {
            const size_t kl = strlen(key + 1), pl = strlen(n[i].path);
            if (pl >= kl && !strcmp(n[i].path + pl - kl, key + 1)) return *out = n[i].value, 1;
        } else if (!strcmp(n[i].path, key)) {
            return *out = n[i].value, 1;
        }
    }
    return 0;
}

static void set(BcModel* m, int id, double v, double now) {
    if (!isfinite(v)) return;
    BcValue* val = &m->v[id];
    if (!val->known) m->shown[id] = v;
    val->value = v, val->at = now, val->known = 1;
    if (m->started == 0) m->started = now;
    if (id == V_ODO && m->startOdo < 0) m->startOdo = v;
}

// ---- driving mode ---------------------------------------------------------------------------------------------------
// The HMI's tables (HmiMain3D of 002.176.001): driving.mode35up 1..10 (CDevCarFES35) and driving.mode 1..8
// (CDevCarFESRueko) to EFESMode. Other values, among them the "not valid" 63 and 15, mean no mode.
int bc_fes_from_bus(int mode35up, int raw) {
    static const unsigned char k35up[10] = {1, 2, 3, 4, 5, 12, 6, 7, 8, 9};
    static const unsigned char kOld[8] = {10, 5, 4, 1, 2, 11, 6, 7};
    if (mode35up) return raw >= 1 && raw <= 10 ? k35up[raw - 1] : 0;
    return raw >= 1 && raw <= 8 ? kOld[raw - 1] : 0;
}

// CCarFesModeService::onFESModeChanged: bit masks 0xe Sport, 0x230 Comfort, 0x1c0 EcoPro.
int bc_fes_group(int fesMode) {
    if (fesMode < 0 || fesMode > 9) return BC_GROUP_NONE;
    const unsigned bit = 1u << fesMode;
    if (bit & 0xeu) return BC_GROUP_SPORT;
    if (bit & 0x230u) return BC_GROUP_COMFORT;
    if (bit & 0x1c0u) return BC_GROUP_ECOPRO;
    return BC_GROUP_NONE;
}

int bc_gokart(const BcModel* m) {
    if (m->world == BC_WORLD_GOKART) return 1;
    if (m->world == BC_WORLD_LOUNGE || m->brand != BC_BRAND_MINI) return 0;
    // CCarDisplaysFarbweltActivity::onFESModeChanged: bit mask 0x806, modes 1, 2 and 11.
    return m->fesMode >= 0 && m->fesMode <= 11 && ((1u << m->fesMode) & 0x806u) != 0;
}

int bc_brand_from_name(const char* name) {
    if (!strcmp(name, "mini")) return BC_BRAND_MINI;
    if (!strcmp(name, "bmw")) return BC_BRAND_BMW;
    if (!strcmp(name, "bmwi")) return BC_BRAND_BMWI;
    if (!strcmp(name, "bmwm")) return BC_BRAND_BMWM;
    return BC_BRAND_UNKNOWN;
}

static const char* const kWorlds[BC_WORLD_COUNT] = {"auto", "lounge", "gokart"};

int bc_world_from_name(const char* name) {
    for (int i = 0; i < BC_WORLD_COUNT; ++i)
        if (!strcmp(name, kWorlds[i])) return i;
    return BC_WORLD_AUTO;
}

const char* bc_world_name(int world) {
    return world >= 0 && world < BC_WORLD_COUNT ? kWorlds[world] : kWorlds[0];
}

const char* bc_fes_name(const BcModel* m) {
    const int group = bc_fes_group(m->fesMode);
    if (m->brand == BC_BRAND_MINI) {
        static const char* const mini[] = {NULL, "SPORT", "MID", "GREEN"};
        return mini[group];
    }
    static const char* const bmw[] = {NULL, "SPORT", "COMFORT", "ECO PRO"};
    return bmw[group];
}

static void drive_mode(BcModel* m, const char* property, const char* json) {
    BcNumber numbers[8];
    const int count = bc_json_numbers(json, numbers, 8);
    double v;
    if (count <= 0) return;
    if (!find(numbers, count, "mode", &v) && !find(numbers, count, "*.mode", &v) &&
        !find(numbers, count, "*mode35up", &v)) {
        if (count != 1) return;
        v = numbers[0].value;
    }
    if (!strcmp(property, "driving.mode35up")) m->mode35upRaw = (int)v;
    else m->modeRaw = (int)v;
    // A car sends one of the two; the other stays at its "not valid" value.
    const int newer = bc_fes_from_bus(1, m->mode35upRaw);
    m->fesMode = newer ? newer : bc_fes_from_bus(0, m->modeRaw);
}

void bc_model_cds(BcModel* m, const char* property, const char* json, double now) {
    if (!strcmp(property, "driving.mode") || !strcmp(property, "driving.mode35up")) {
        drive_mode(m, property, json);
        return;
    }
    BcNumber numbers[48];
    int count = -2;
    for (size_t i = 0; i < sizeof(kMappings) / sizeof(kMappings[0]); ++i) {
        const Mapping* map = &kMappings[i];
        if (strcmp(map->property, property)) continue;
        if (count == -2) count = bc_json_numbers(json, numbers, 48);
        if (count <= 0) return;
        double v;
        int found = 0;
        for (int k = 0; k < 4 && map->keys[k] && !found; ++k) found = find(numbers, count, map->keys[k], &v);
        if (!found && map->single && count == 1) v = numbers[0].value, found = 1;
        if (found) set(m, map->id, v, now);
    }
}

void bc_model_language(BcModel* m, const char* text) {
    // The CDS gives the HMI language as text or as a code: German when the text says so.
    m->german = strstr(text, "de") != NULL || strstr(text, "DE") != NULL || strstr(text, "German") != NULL;
}

void bc_model_init(BcModel* m) {
    memset(m, 0, sizeof(*m));
    m->startOdo = -1;
    m->german = 1;
    m->modeRaw = m->mode35upRaw = -1;
}

void bc_model_reset(BcModel* m) {
    const int german = m->german, brand = m->brand, world = m->world;
    const double sport = m->sport;
    bc_model_init(m);
    m->german = german, m->brand = brand, m->world = world, m->sport = sport;
}

int bc_known(const BcModel* m, int id, double now) {
    return m->v[id].known && (m->demo || now - m->v[id].at < 30);
}

int bc_electric(const BcModel* m, double now) {
    return bc_known(m, V_SOC, now) || bc_known(m, V_EV_RANGE, now) || bc_known(m, V_BATTERY_TEMP, now);
}

double bc_trip_seconds(const BcModel* m, double now) {
    return m->started != 0 ? now - m->started : 0;
}

double bc_trip_km(const BcModel* m) {
    return m->startOdo >= 0 && m->v[V_ODO].known ? m->v[V_ODO].value - m->startOdo : -1;
}

static void push(BcHistory* h, float v) {
    h->sample[h->head] = v;
    h->head = (h->head + 1) % BC_HISTORY;
    if (h->count < BC_HISTORY) h->count++;
}

void bc_model_tick(BcModel* m, double now, double dt) {
    // Critically damped easing: a needle reaches 95 % of a step in about 0.6 s whatever the frame rate.
    const double k = 1 - exp(-dt * 5);
    for (int i = 0; i < V_COUNT; ++i)
        if (m->v[i].known) m->shown[i] += (m->v[i].value - m->shown[i]) * k;
    // The colour world fades over about a second, as the iDrive's own does.
    m->sport += (bc_gokart(m) - m->sport) * (1 - exp(-dt * 3));
    if (fabs(bc_gokart(m) - m->sport) < 0.002) m->sport = bc_gokart(m);
    if (bc_known(m, V_ACC_LAT, now) || bc_known(m, V_ACC_LONG, now)) {
        const float x = (float)m->shown[V_ACC_LAT], y = (float)m->shown[V_ACC_LONG];
        if (!m->trailCount || fabsf(x - m->trailX[0]) + fabsf(y - m->trailY[0]) > 0.05f) {
            memmove(m->trailX + 1, m->trailX, sizeof(m->trailX) - sizeof(float));
            memmove(m->trailY + 1, m->trailY, sizeof(m->trailY) - sizeof(float));
            m->trailX[0] = x, m->trailY[0] = y;
            if (m->trailCount < 24) m->trailCount++;
        }
    }
    if (now - m->lastSample < 1) return;
    m->lastSample = now;
    if (bc_known(m, V_SPEED, now)) push(&m->speed, (float)m->v[V_SPEED].value);
    if (bc_known(m, V_CONSUMPTION, now)) push(&m->consumption, (float)m->v[V_CONSUMPTION].value);
    if (bc_known(m, V_SOC, now)) push(&m->soc, (float)m->v[V_SOC].value);
}

void bc_model_demo(BcModel* m, double now, int electric) {
    m->demo = 1;
    const double t = now;
    const double speed = 62 + 38 * sin(t * 0.11) + 9 * sin(t * 0.53);
    set(m, V_SPEED, speed < 0 ? 0 : speed, now);
    set(m, V_ODO, 48213.4 + t * 0.018, now);
    set(m, V_AVG_SPEED, 47.8, now);
    set(m, V_EXT_TEMP, 11.5, now);
    set(m, V_INT_TEMP, 21.0, now);
    set(m, V_ACC_LAT, 2.6 * sin(t * 0.7), now);
    set(m, V_ACC_LONG, 1.8 * sin(t * 0.37 + 1), now);
    set(m, V_PEDAL, 35 + 30 * sin(t * 0.3), now);
    set(m, V_ALTITUDE, 512 + 20 * sin(t * 0.02), now);
    set(m, V_HEADING, fmod(40 + t * 3, 360), now);
    set(m, V_LATITUDE, 48.1374, now);
    set(m, V_LONGITUDE, 11.5755, now);
    set(m, V_BATTERY, 12.6, now);
    if (electric) {
        set(m, V_SOC, 78 - fmod(t * 0.01, 10), now);
        set(m, V_EV_RANGE, 186, now);
        set(m, V_BATTERY_TEMP, 24, now);
        set(m, V_AVG_CONS, 15.8, now);
        set(m, V_CONSUMPTION, 14 + 12 * sin(t * 0.21) + 6 * sin(t * 0.9), now);
        set(m, V_TORQUE, 120 + 90 * sin(t * 0.3), now);
        set(m, V_RPM, speed * 95, now);
        set(m, V_FAST_CHARGING, 0, now);
    } else {
        set(m, V_RPM, 1800 + 900 * sin(t * 0.4), now);
        set(m, V_TANK, 31, now);
        set(m, V_FUEL_RANGE, 412, now);
        set(m, V_AVG_CONS, 6.4, now);
        set(m, V_CONSUMPTION, 6 + 4 * sin(t * 0.21), now);
        set(m, V_ENGINE_TEMP, 91, now);
        set(m, V_OIL_TEMP, 103, now);
        set(m, V_TORQUE, 140 + 80 * sin(t * 0.3), now);
        set(m, V_GEAR, 4, now);
    }
    // The modes go round every 20 s: Comfort (MINI: Mid), Sport, EcoPro (MINI: Green); 35up bus values 4, 1, 7.
    static const int kDemoModes[3] = {4, 1, 7};
    m->mode35upRaw = kDemoModes[(int)fmod(t / 20, 3)];
    m->fesMode = bc_fes_from_bus(1, m->mode35upRaw);
    // The demo trip depends on the clock alone, so the plugin's list and the panel show the same.
    m->startOdo = m->v[V_ODO].value - (23.6 + fmod(t * 0.018, 40));
    m->started = now - (1710 + fmod(t, 2200));
}
