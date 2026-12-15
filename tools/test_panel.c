// Host tests of the panel's pure parts: JSON numbers, CDS mapping, number format, layer manager output.
//   cc -std=gnu11 -I../panel tools/test_panel.c panel/model.c panel/text.c panel/ilm.c -lm && ./a.out
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../panel/ilm.h"
#include "../panel/model.h"
#include "../panel/text.h"

static int failures;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            fprintf(stderr, "%s:%d: FAILED %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                 \
        }                                                               \
    } while (0)

static int near(double a, double b) {
    return fabs(a - b) < 1e-9;
}

static void json(void) {
    BcNumber n[16];
    CHECK(bc_json_numbers("{\"speedActual\":87}", n, 16) == 1);
    CHECK(!strcmp(n[0].path, "speedActual") && near(n[0].value, 87));
    CHECK(bc_json_numbers("{\"fuel\":{\"tanklevel\":31,\"range\":412.5,\"reserve\":false}}", n, 16) == 3);
    CHECK(!strcmp(n[1].path, "fuel.range") && near(n[1].value, 412.5));
    CHECK(!strcmp(n[2].path, "fuel.reserve") && near(n[2].value, 0));
    CHECK(bc_json_numbers("{\"a\":\"text \\\" with quote\",\"b\":[1,-2.5e1]}", n, 16) == 2);
    CHECK(!strcmp(n[1].path, "b.1") && near(n[1].value, -25));
    CHECK(bc_json_numbers("{\"a\":1", n, 16) == -1);
    CHECK(bc_json_numbers("12", n, 16) == 1 && near(n[0].value, 12));
    CHECK(bc_json_numbers("not json", n, 16) == -1);
    CHECK(bc_json_numbers("{\"x\":null}", n, 16) == 0);
}

static void mapping(void) {
    BcModel m;
    bc_model_init(&m);
    bc_model_cds(&m, "driving.speedActual", "{\"speedActual\":87}", 100);
    CHECK(m.v[V_SPEED].known && near(m.v[V_SPEED].value, 87));
    bc_model_cds(&m, "engine.temperature", "{\"temperature\":{\"engine\":91,\"oil\":103}}", 100);
    CHECK(near(m.v[V_ENGINE_TEMP].value, 91) && near(m.v[V_OIL_TEMP].value, 103));
    bc_model_cds(&m, "sensors.fuel", "{\"fuel\":{\"tanklevel\":31,\"range\":412}}", 100);
    CHECK(near(m.v[V_TANK].value, 31) && near(m.v[V_FUEL_RANGE].value, 412));
    // an unknown layout with a single number still gives the value of a single-valued property
    bc_model_cds(&m, "sensors.SOCBatteryHybrid", "{\"other\":{\"name\":77}}", 100);
    CHECK(near(m.v[V_SOC].value, 77));
    CHECK(bc_electric(&m, 100));
    CHECK(!bc_known(&m, V_SOC, 200));  // older than 30 s
    bc_model_cds(&m, "unknown.property", "{\"x\":1}", 100);
    bc_model_cds(&m, "driving.odometer", "{\"odometer\":48213}", 100);
    bc_model_cds(&m, "driving.odometer", "{\"odometer\":48236.6}", 200);
    CHECK(near(bc_trip_km(&m), 23.6) || fabs(bc_trip_km(&m) - 23.6) < 1e-6);
    bc_model_language(&m, "{\"language\":\"en_US\"}");
    CHECK(!m.german);
    bc_model_language(&m, "de_DE");
    CHECK(m.german);
}

static void demo_trip(void) {
    // the plugin and the panel start their demo at different times and must still show the same trip
    BcModel a, b;
    bc_model_init(&a);
    bc_model_init(&b);
    bc_model_demo(&a, 1000, 1);
    bc_model_demo(&a, 1500, 1);
    bc_model_demo(&b, 1500, 1);
    CHECK(fabs(bc_trip_km(&a) - bc_trip_km(&b)) < 1e-9);
    CHECK(fabs(bc_trip_seconds(&a, 1500) - bc_trip_seconds(&b, 1500)) < 1e-9);
    CHECK(bc_trip_km(&a) >= 23.6 && bc_trip_seconds(&a, 1500) >= 1710);
}

static void format(void) {
    char s[32];
    bc_fmt(s, sizeof(s), 48213.4, 0, 1, 1);
    CHECK(!strcmp(s, "48.213"));
    bc_fmt(s, sizeof(s), 48213.4, 0, 1, 0);
    CHECK(!strcmp(s, "48,213"));
    bc_fmt(s, sizeof(s), 9999, 0, 1, 1);
    CHECK(!strcmp(s, "9999"));
    bc_fmt(s, sizeof(s), 15.84, 1, 1, 1);
    CHECK(!strcmp(s, "15,8"));
    bc_fmt(s, sizeof(s), -2.5, 1, 1, 0);
    CHECK(!strcmp(s, "-2.5"));
    bc_fmt(s, sizeof(s), -123456, 0, 1, 1);
    CHECK(!strcmp(s, "-123.456"));
    bc_fmt(s, sizeof(s), 1, 0, 0, 1);
    CHECK(!strcmp(s, "\xE2\x80\x93"));
    BcModel m;
    bc_model_init(&m);
    char line[96];
    bc_list_text(&m, 0, 0, line, sizeof(line));
    CHECK(!strcmp(line, "\xC3\x9C" "bersicht \xC2\xB7 \xE2\x80\x93 km/h"));
}

static void layers(void) {
    uint32_t ids[8];
    CHECK(bc_ilm_parse_order("layer 2147483648 (0x80000000)\n  render order: 0(0x0), 2125070337(0x7eaa0001), \n", ids,
                             8) == 2);
    CHECK(ids[0] == 0 && ids[1] == 0x7eaa0001);
    CHECK(bc_ilm_parse_order("render order: [0x5, 0x7]\n", ids, 8) == 2 && ids[1] == 7);
    CHECK(bc_ilm_parse_order("render order: \n", ids, 8) == 0);
    CHECK(bc_ilm_parse_order("no order", ids, 8) == -1);
    CHECK(bc_ilm_parse_flip("# x\ngenivi-flip-renderorder = 1\n") == 1);
    CHECK(bc_ilm_parse_flip("drm-device = /dev/dri/card0\n") == 0);
    CHECK(bc_ilm_parse_flip("genivi-flip-renderorder=1\ngenivi-flip-renderorder=0\n") == -1);
    CHECK(bc_ilm_parse_flip("genivi-flip-renderorder=maybe\n") == -1);
}

static void drive_modes(void) {
    // The HMI's tables (docs/drive-mode-colors.md).
    const int new35[] = {0, 1, 2, 3, 4, 5, 12, 6, 7, 8, 9, 0};
    for (int raw = 0; raw <= 11; ++raw) CHECK(bc_fes_from_bus(1, raw) == new35[raw]);
    CHECK(bc_fes_from_bus(1, 63) == 0);
    const int old[] = {0, 10, 5, 4, 1, 2, 11, 6, 7, 0};
    for (int raw = 0; raw <= 9; ++raw) CHECK(bc_fes_from_bus(0, raw) == old[raw]);
    CHECK(bc_fes_from_bus(0, 15) == 0);
    CHECK(bc_fes_group(1) == BC_GROUP_SPORT && bc_fes_group(3) == BC_GROUP_SPORT);
    CHECK(bc_fes_group(4) == BC_GROUP_COMFORT && bc_fes_group(9) == BC_GROUP_COMFORT);
    CHECK(bc_fes_group(6) == BC_GROUP_ECOPRO && bc_fes_group(8) == BC_GROUP_ECOPRO);
    CHECK(bc_fes_group(0) == BC_GROUP_NONE && bc_fes_group(11) == BC_GROUP_NONE && bc_fes_group(12) == BC_GROUP_NONE);

    BcModel m;
    bc_model_init(&m);
    m.brand = BC_BRAND_MINI;
    // A MINI in Sport, 35up: the iDrive turns red, the chip says SPORT.
    bc_model_cds(&m, "driving.mode35up", "{\"mode\":1}", 1);
    bc_model_cds(&m, "driving.mode", "{\"mode\":15}", 1);
    CHECK(m.fesMode == 1 && bc_gokart(&m) && !strcmp(bc_fes_name(&m), "SPORT"));
    bc_model_cds(&m, "driving.mode35up", "{\"mode\":4}", 2);  // Mid
    CHECK(m.fesMode == 4 && !bc_gokart(&m) && !strcmp(bc_fes_name(&m), "MID"));
    bc_model_cds(&m, "driving.mode35up", "{\"mode\":3}", 2);  // in the Sport group, but not red
    CHECK(!bc_gokart(&m));
    // The older signal when 35up is not valid: bus 4 is Sport, 7 EcoPro (Green).
    bc_model_cds(&m, "driving.mode35up", "{\"mode\":63}", 3);
    bc_model_cds(&m, "driving.mode", "{\"driving\":{\"mode\":4}}", 3);
    CHECK(m.fesMode == 1 && bc_gokart(&m));
    bc_model_cds(&m, "driving.mode", "7", 3);
    CHECK(m.fesMode == 6 && !strcmp(bc_fes_name(&m), "GREEN"));
    // The user's choice wins; a BMW never turns red by itself.
    m.world = BC_WORLD_GOKART;
    CHECK(bc_gokart(&m));
    m.world = BC_WORLD_LOUNGE;
    bc_model_cds(&m, "driving.mode", "4", 4);
    CHECK(!bc_gokart(&m));
    m.world = BC_WORLD_AUTO;
    m.brand = BC_BRAND_BMW;
    CHECK(!bc_gokart(&m) && !strcmp(bc_fes_name(&m), "SPORT"));
    // The colours fade, and a reset keeps the settings.
    m.brand = BC_BRAND_MINI;
    bc_model_tick(&m, 5, 0.1);
    CHECK(m.sport > 0 && m.sport < 1);
    for (int i = 0; i < 60; ++i) bc_model_tick(&m, 5 + i * 0.1, 0.1);
    CHECK(m.sport == 1);
    m.world = BC_WORLD_GOKART;
    bc_model_reset(&m);
    CHECK(m.brand == BC_BRAND_MINI && m.world == BC_WORLD_GOKART && m.fesMode == 0 && m.modeRaw == -1);
    CHECK(bc_world_from_name("lounge") == BC_WORLD_LOUNGE && bc_world_from_name("x") == BC_WORLD_AUTO);
    CHECK(!strcmp(bc_world_name(BC_WORLD_GOKART), "gokart") && bc_brand_from_name("bmwm") == BC_BRAND_BMWM);
}

int main(void) {
    json();
    drive_modes();
    mapping();
    demo_trip();
    format();
    layers();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("all panel tests passed");
    return 0;
}
