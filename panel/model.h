// The car's values as the panel knows them: read from the Car Data Service (CDS) texts the plugin forwards, kept
// with their age, eased for display and sampled into short histories for the graphs. Pure: no I/O.
#ifndef BC_MODEL_H
#define BC_MODEL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    V_SPEED,        // km/h
    V_RPM,          // 1/min
    V_ODO,          // km
    V_AVG_CONS,     // the on-board computer's average, in the car's consumption unit
    V_AVG_SPEED,    // km/h
    V_TANK,         // fuel level, % or litres as the car sends it
    V_FUEL_RANGE,   // km
    V_SOC,          // high-voltage battery, %
    V_EV_RANGE,     // km
    V_BATTERY,      // 12 V battery as the car sends it (voltage or %)
    V_BATTERY_TEMP, // high-voltage battery, °C
    V_ENGINE_TEMP,  // coolant, °C
    V_OIL_TEMP,     // °C
    V_EXT_TEMP,     // °C
    V_INT_TEMP,     // °C
    V_TORQUE,       // Nm
    V_PEDAL,        // accelerator pedal, %
    V_ACC_LAT,      // m/s²
    V_ACC_LONG,     // m/s²
    V_ALTITUDE,     // m
    V_HEADING,      // degrees, 0 north
    V_LATITUDE,
    V_LONGITUDE,
    V_GEAR,
    V_FAST_CHARGING,  // nonzero while DC charging
    V_CONSUMPTION,    // instantaneous, the car's unit
    V_COUNT
};

#define BC_HISTORY 300  // one sample a second: five minutes

// The brand whose iDrive design the HMI runs, and the colour world the user chose in the app.
enum { BC_BRAND_UNKNOWN, BC_BRAND_MINI, BC_BRAND_BMW, BC_BRAND_BMWI, BC_BRAND_BMWM };
enum { BC_WORLD_AUTO, BC_WORLD_LOUNGE, BC_WORLD_GOKART, BC_WORLD_COUNT };
// The HMI's groups of driving modes (CCarFesModeService), for the mode chip.
enum { BC_GROUP_NONE, BC_GROUP_SPORT, BC_GROUP_COMFORT, BC_GROUP_ECOPRO };

typedef struct {
    double value;
    double at;   // monotonic seconds of the last update, 0 = never
    int known;
} BcValue;

typedef struct {
    float sample[BC_HISTORY];
    int count, head;
} BcHistory;

typedef struct {
    BcValue v[V_COUNT];
    double shown[V_COUNT];  // eased towards v[].value for the needles and rings
    BcHistory speed, consumption, soc;
    float trailX[24], trailY[24];  // the G-meter's last positions, newest first
    int trailCount;
    double started;     // monotonic seconds of the first value
    double startOdo;    // odometer at that time, -1 until known
    double lastSample;  // monotonic seconds of the last history sample
    int german;         // 1: German texts and number format
    int demo;
    // Driving mode: the raw bus values of driving.mode and driving.mode35up (-1 never sent) and the HMI's own mode
    // (EFESMode, 0 none) they map to. See docs/drive-mode-colors.md.
    int modeRaw, mode35upRaw, fesMode;
    int brand, world;   // BC_BRAND_*, BC_WORLD_*: settings, kept by bc_model_reset
    double sport;       // 0 lounge .. 1 Go-Kart, eased towards bc_gokart()
} BcModel;

void bc_model_init(BcModel* m);
// Forgets every value but keeps the settings: language, brand and colour world.
void bc_model_reset(BcModel* m);
// One CDS change: its property name and its JSON text. Unknown properties are ignored.
void bc_model_cds(BcModel* m, const char* property, const char* json, double now);
// Language from the CDS vehicle.language text or a plain tag ("de", "en").
void bc_model_language(BcModel* m, const char* text);
// Eases the shown values and samples the histories. dt: seconds since the last call.
void bc_model_tick(BcModel* m, double now, double dt);
// Invented but plausible values, for the preview and the demo mode.
void bc_model_demo(BcModel* m, double now, int electric);

int bc_known(const BcModel* m, int id, double now);  // known and not older than 30 s
// The vehicle the values describe: 1 electric, 0 combustion.
int bc_electric(const BcModel* m, double now);
// Seconds since the first value; kilometres since then (-1 without an odometer).
double bc_trip_seconds(const BcModel* m, double now);
double bc_trip_km(const BcModel* m);

// ---- driving mode and colour world ----------------------------------------------------------------------------------
// A raw bus value to the HMI's EFESMode, as CDevCarFES35 (mode35up) and CDevCarFESRueko (mode) map it; 0 for none.
int bc_fes_from_bus(int mode35up, int raw);
int bc_fes_group(int fesMode);  // BC_GROUP_*
// 1 when the panel should wear the Go-Kart colours now: the user's choice, or on a MINI the mode the HMI turns red.
int bc_gokart(const BcModel* m);
int bc_brand_from_name(const char* name);  // "mini", "bmw", "bmwi", "bmwm"
int bc_world_from_name(const char* name);  // "auto", "lounge", "gokart"; BC_WORLD_AUTO otherwise
const char* bc_world_name(int world);
// The mode's name for the chip ("SPORT", "ECO PRO" ...), NULL when the mode is unknown.
const char* bc_fes_name(const BcModel* m);

// ---- JSON (exposed for the tests) ----------------------------------------------------------------------------------
typedef struct {
    char path[64];
    double value;
} BcNumber;
// Every number (true/false as 1/0) in a JSON text with its dotted path, at most cap. Returns the count, -1 if the
// text is not JSON.
int bc_json_numbers(const char* json, BcNumber* out, int cap);

#ifdef __cplusplus
}
#endif

#endif
