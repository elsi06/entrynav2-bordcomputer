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
} BcModel;

void bc_model_init(BcModel* m);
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
