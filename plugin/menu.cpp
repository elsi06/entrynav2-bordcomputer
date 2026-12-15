// Bordcomputer: the iDrive side. A list of pages (each line with the value it leads with), a full-screen live view,
// and the car's values from the Car Data Service (CDS), all passed on to the panel program that draws them.
//
// Everything here runs on the HMI's own thread: nothing may block. The panel gets its commands through a socket
// written with MSG_DONTWAIT | MSG_NOSIGNAL, so a slow or dead panel never stops iDrive and never raises SIGPIPE in
// the HMI. A panel that died is started again at the next page shown, at most every five seconds.
#include "bmw_framework.hpp"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "model.h"
#include "pages.h"
#include "text.h"

extern char** environ;

namespace {
using namespace evo::app;

const char kPanel[] = "/opt/entry-store-apps/bordcomputer/active/bin/bordcomputer-panel";
const char kData[] = "/var/local/data/entry-store-apps/bordcomputer";
const char kDemoFile[] = "/var/local/data/entry-store-apps/bordcomputer/demo";
const char kWorldFile[] = "/var/local/data/entry-store-apps/bordcomputer/world";

// RHMI ids (Bordcomputer.xml, written by build.py).
const unsigned kListState = 10, kLiveState = 11;
const unsigned kFocusList = 51;
const unsigned kPageModels[PAGE_COUNT] = {31, 32, 33, 34};
const unsigned kDemoModel = 36, kWorldModel = 38;
const unsigned kHandlerFocus = 1, kHandlerVisible = 11;

// The CDS properties the panel reads (panel/model.c), and the language.
const char* const kProperties[] = {
    "driving.speedActual", "engine.RPMSpeed", "driving.odometer", "driving.averageConsumption",
    "driving.averageSpeed", "sensors.fuel", "sensors.SOCBatteryHybrid", "driving.displayRangeElectricVehicle",
    "sensors.battery", "sensors.batteryTemp", "engine.temperature", "sensors.temperatureExterior",
    "sensors.temperatureInterior", "engine.torque", "driving.acceleratorPedal", "driving.acceleration",
    "navigation.GPSExtendedInfo", "navigation.GPSPosition", "driving.gear", "vehicle.fastCharging",
    "engine.consumption", "vehicle.language", "driving.mode", "driving.mode35up"};
const int kPropertyCount = sizeof(kProperties) / sizeof(kProperties[0]);

bmw::PluginApp* instance;
BcModel model;  // the plugin's own copy, for the list lines
int page = PAGE_OVERVIEW, demo;
// What iDrive shows of our two states: visible (handler 11) and focused (handler 1). Some HMI builds never report
// visibility; then focus alone decides.
struct StateView {
    bool visible, focused, visibleReported;
    bool shown() const { return focused && (visible || !visibleReported); }
};
StateView list, live;
int panelSocket = -1;
pid_t panelPid;
double nextStart;
AppRunnable refresh, subscribe;
bool refreshPending;

double monotonic() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

void log(const char* text) {
    fprintf(stderr, "Bordcomputer: %s\n", text);
}

// ---- the panel program ----------------------------------------------------------------------------------------------
void reap() {
    int status;
    if (panelPid > 0 && waitpid(panelPid, &status, WNOHANG) == panelPid) {
        panelPid = 0;
        char line[64];
        if (WIFEXITED(status)) snprintf(line, sizeof(line), "panel exited with %d", WEXITSTATUS(status));
        else snprintf(line, sizeof(line), "panel ended by signal %d", WTERMSIG(status));
        log(line);
    }
}

void stopPanel() {
    if (panelSocket >= 0) close(panelSocket);  // end of input: the panel takes its surface away and exits
    panelSocket = -1;
}

bool startPanel() {
    reap();
    if (panelSocket >= 0) return true;
    const double now = monotonic();
    if (now < nextStart || access(kPanel, X_OK) != 0) return false;
    nextStart = now + 5;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) return false;
    mkdir(kData, 0700);
    char logPath[128];
    snprintf(logPath, sizeof(logPath), "%s/panel.log", kData);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pair[1], 0);
    posix_spawn_file_actions_addopen(&fa, 1, logPath, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    // The environment of the HMI (its Wayland socket among it) and where the panel keeps its files.
    static char dataVar[160];
    snprintf(dataVar, sizeof(dataVar), "BORDCOMPUTER_DATA=%s", kData);
    char* env[256];
    int n = 0;
    for (char** e = environ; *e && n < 254; ++e)
        if (strncmp(*e, "BORDCOMPUTER_DATA=", 18) && strncmp(*e, "LD_PRELOAD=", 11)) env[n++] = *e;
    env[n++] = dataVar;
    env[n] = nullptr;
    // A default signal disposition and mask for the child, whatever the HMI set for itself.
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    // Only signals a program may catch or ignore: glibc 2.15 resets every signal in the set with sigaction() and
    // fails the child (exit 127) at SIGKILL or SIGSTOP, so a full set would never start the panel.
    sigset_t none, reset;
    sigemptyset(&none);
    sigemptyset(&reset);
    const int signals[] = {SIGHUP, SIGINT, SIGQUIT, SIGPIPE, SIGALRM, SIGTERM, SIGCHLD, SIGUSR1, SIGUSR2, SIGTTIN, SIGTTOU};
    for (int sig : signals) sigaddset(&reset, sig);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &reset);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char* argv[] = {const_cast<char*>(kPanel), nullptr};
    pid_t pid;
    const int err = posix_spawn(&pid, kPanel, &fa, &attr, argv, env);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&fa);
    close(pair[1]);
    if (err) {
        close(pair[0]);
        log("panel could not start");
        return false;
    }
    panelPid = pid;
    panelSocket = pair[0];
    fcntl(panelSocket, F_SETFL, fcntl(panelSocket, F_GETFL) | O_NONBLOCK);
    log("panel started");
    return true;
}

// One line to the panel. A full socket drops the line (the next value replaces it); a broken one ends the panel.
void send(const char* line) {
    if (panelSocket < 0) return;
    const size_t len = strlen(line);
    const ssize_t n = ::send(panelSocket, line, len, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        log("panel gone");
        stopPanel();
    }
}

// ---- brand ----------------------------------------------------------------------------------------------------------
// The design the HMI runs, from the files of /opt/hmi/data/ro/<brand>/ it has mapped or open: this plugin lives in the
// HMI's own process. Nothing on the car names the brand more directly to a plugin.
int countBrands(const char* text, int counts[5]) {
    int any = 0;
    for (const char* p = text; (p = strstr(p, "/opt/hmi/data/ro/")); ) {
        p += 17;
        const char* slash = strchr(p, '/');
        if (!slash || slash - p > 5) continue;
        char name[8];
        memcpy(name, p, slash - p);
        name[slash - p] = 0;
        const int b = bc_brand_from_name(name);
        if (b != BC_BRAND_UNKNOWN) counts[b]++, any = 1;
    }
    return any;
}

int detectBrand() {
    int counts[5] = {};
    FILE* f = fopen("/proc/self/maps", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof(line), f)) countBrands(line, counts);
        fclose(f);
    }
    // Open files too: assets the HMI reads rather than maps.
    char path[64], target[256];
    for (int fd = 0; fd < 1024; ++fd) {
        snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
        const ssize_t n = readlink(path, target, sizeof(target) - 1);
        if (n <= 0) continue;
        target[n] = 0;
        countBrands(target, counts);
    }
    int best = BC_BRAND_UNKNOWN;
    for (int b = BC_BRAND_MINI; b <= BC_BRAND_BMWM; ++b)
        if (counts[b] > counts[best]) best = b;
    char note[96];
    snprintf(note, sizeof(note), "brand %d (mini %d bmw %d bmwi %d bmwm %d)", best, counts[BC_BRAND_MINI],
             counts[BC_BRAND_BMW], counts[BC_BRAND_BMWI], counts[BC_BRAND_BMWM]);
    log(note);
    return best;
}

const char* brandName(int brand) {
    static const char* const names[] = {"unknown", "mini", "bmw", "bmwi", "bmwm"};
    return names[brand >= 0 && brand <= BC_BRAND_BMWM ? brand : 0];
}

void sendLook() {
    char line[48];
    snprintf(line, sizeof(line), "brand %s\nworld %s\n", brandName(model.brand), bc_world_name(model.world));
    send(line);
}

// The trip as the plugin counts it, from the HMI's start: the panel starts later and would count less.
void sendTrip() {
    if (demo || model.startOdo < 0 || model.started == 0) return;
    char line[64];
    snprintf(line, sizeof(line), "trip %.3f %.0f\n", model.startOdo, monotonic() - model.started);
    send(line);
}

// What the panel should show now, from the states iDrive reports.
void present() {
    char line[48];
    if (live.shown()) {
        snprintf(line, sizeof(line), "show full\n");
    } else if (list.shown()) {
        snprintf(line, sizeof(line), "show panel %d\n", page);
    } else {
        send("hide\n");
        return;
    }
    if (startPanel()) {
        // A new panel learns the demo choice first; it hears every value from the next change on.
        static int told = -1;
        if (told != panelPid) {
            char d[16];
            snprintf(d, sizeof(d), "demo %d\n", demo);
            send(d);
            send(model.german ? "lang de\n" : "lang en\n");
            sendLook();
            sendTrip();
            told = panelPid;
        }
        send(line);
    }
}

// ---- iDrive list ----------------------------------------------------------------------------------------------------
void text(unsigned id, const char* utf8) {
    unsigned short wide[160] = {};
    size_t n = 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
    while (*p && n + 1 < sizeof(wide) / sizeof(wide[0])) {
        unsigned c = *p++;
        if (c >= 0xC0) {
            const unsigned extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= extra == 1 ? 0x1F : extra == 2 ? 0x0F : 0x07;
            for (unsigned i = 0; i < extra && (*p & 0xC0) == 0x80; ++i) c = (c << 6) | (*p++ & 0x3F);
        }
        wide[n++] = c < 0x10000 ? static_cast<unsigned short>(c) : 0xFFFD;
    }
    instance->updateModel(id, bmw::BasicString<unsigned short>(wide));
}

void updateList() {
    const double now = monotonic();
    char line[96];
    for (int i = 0; i < PAGE_COUNT; ++i) {
        bc_list_text(&model, i, now, line, sizeof(line));
        text(kPageModels[i], line);
    }
    const char* states[3][2] = {{"Demo-Modus: aus", "Demo mode: off"},
                                {"Demo-Modus: Elektro", "Demo mode: electric"},
                                {"Demo-Modus: Verbrenner", "Demo mode: combustion"}};
    text(kDemoModel, states[demo][model.german ? 0 : 1]);
    const char* worlds[BC_WORLD_COUNT][2] = {{"Farbwelt: wie Fahrmodus", "Colour world: follow driving mode"},
                                             {"Farbwelt: Lounge", "Colour world: Lounge"},
                                             {"Farbwelt: Go-Kart", "Colour world: Go-Kart"}};
    text(kWorldModel, worlds[model.world][model.german ? 0 : 1]);
}

// Once a second while the list shows: its values, and a panel that died.
void kick();
void refreshRun(void*) {
    refreshPending = false;
    reap();
    if (panelSocket >= 0 && panelPid == 0) stopPanel();
    if (list.shown() || live.shown()) {
        if (demo) bc_model_demo(&model, monotonic(), demo == 1);
        bc_model_tick(&model, monotonic(), 1);
        if (list.shown()) updateList();
        sendTrip();
        if (panelSocket < 0) present();
        kick();
    }
}

void kick() {
    if (refreshPending) return;
    refreshPending = true;
    postRunnable(instance, refresh, 1000);
}

// ---- CDS ------------------------------------------------------------------------------------------------------------
void forward(int index, const bmw::BasicString<unsigned short>& value) {
    char json[1024];
    narrow(value, json, sizeof(json));
    for (char* p = json; *p; ++p)
        if (*p == '\n' || *p == '\r') *p = ' ';
    const char* property = kProperties[index];
    if (!strcmp(property, "vehicle.language")) bc_model_language(&model, json);
    else if (!demo) bc_model_cds(&model, property, json, monotonic());
    char line[1100];
    snprintf(line, sizeof(line), "cds %s %s\n", property, json);
    send(line);
}

template <int I>
bool onCds(void*, const bmw::BasicString<unsigned short>& value) {
    forward(I, value);
    return true;
}

template <int I>
struct Subscribe {
    static void run(bmw::PluginApp* app) {
        Subscribe<I - 1>::run(app);
        addCdsHandler(app, kProperties[I - 1], &onCds<I - 1>);
    }
};
template <>
struct Subscribe<0> {
    static void run(bmw::PluginApp*) {}
};

void subscribeRun(void*) {
    Subscribe<sizeof(kProperties) / sizeof(kProperties[0])>::run(instance);
    log("CDS handlers registered");
    model.brand = detectBrand();
    sendLook();
}

// ---- actions and states ---------------------------------------------------------------------------------------------
bool entry(void* owner, const bmw::Parcel&) {
    static_cast<bmw::PluginApp*>(owner)->triggerEvent(kFocusList);
    return true;
}

template <int P>
bool choosePage(void*, const bmw::Parcel&) {
    page = P;
    present();
    return true;
}

bool toggleDemo(void*, const bmw::Parcel&) {
    demo = (demo + 1) % 3;
    if (demo) {
        FILE* f = fopen(kDemoFile, "w");
        if (f) fprintf(f, "%d\n", demo), fclose(f);
    } else {
        unlink(kDemoFile);
    }
    bc_model_reset(&model);
    char d[16];
    snprintf(d, sizeof(d), "demo %d\n", demo);
    send(d);
    updateList();
    return true;
}

bool toggleWorld(void*, const bmw::Parcel&) {
    model.world = (model.world + 1) % BC_WORLD_COUNT;
    FILE* f = fopen(kWorldFile, "w");
    if (f) fprintf(f, "%s\n", bc_world_name(model.world)), fclose(f);
    log(model.world == BC_WORLD_GOKART ? "world gokart" : model.world == BC_WORLD_LOUNGE ? "world lounge" : "world auto");
    sendLook();
    updateList();
    return true;
}

template <bool Live, bool Visible>
bool stateChanged(void*, const bmw::Parcel& value) {
    StateView& s = Live ? live : list;
    const bool on = parcelBool(value);
    char note[64];
    snprintf(note, sizeof(note), "state %u %s %d", Live ? kLiveState : kListState, Visible ? "visible" : "focus", on);
    log(note);
    if (Visible) {
        s.visible = on;
        s.visibleReported = true;
    } else {
        s.focused = on;
    }
    if (on && list.shown()) {
        if (demo) bc_model_demo(&model, monotonic(), demo == 1);  // the list opens with values, not dashes
        updateList();
    }
    present();
    if (on) kick();
    return true;
}

bool init(bmw::PluginApp* app) {
    bc_model_init(&model);
    FILE* f = fopen(kDemoFile, "r");
    if (f) {
        if (fscanf(f, "%d", &demo) != 1 || demo < 0 || demo > 2) demo = 0;
        fclose(f);
    }
    f = fopen(kWorldFile, "r");
    if (f) {
        char name[16] = "";
        if (fscanf(f, "%15s", name) == 1) model.world = bc_world_from_name(name);
        fclose(f);
    }
    addAction(app, 2, entry);
    addAction(app, 21, choosePage<PAGE_OVERVIEW>);
    addAction(app, 22, choosePage<PAGE_ENERGY>);
    addAction(app, 23, choosePage<PAGE_TRIP>);
    addAction(app, 24, choosePage<PAGE_DRIVE>);
    addAction(app, 26, toggleDemo);
    addAction(app, 27, toggleWorld);
    addStateHandler(app, kListState, kHandlerFocus, stateChanged<false, false>);
    addStateHandler(app, kListState, kHandlerVisible, stateChanged<false, true>);
    addStateHandler(app, kLiveState, kHandlerFocus, stateChanged<true, false>);
    addStateHandler(app, kLiveState, kHandlerVisible, stateChanged<true, true>);
    if (!app->onInit()) return false;
    instance = app;
    makeRunnable(refresh, refreshRun);
    makeRunnable(subscribe, subscribeRun);
    postRunnable(app, subscribe, 1500);  // as the Android Auto app does: CDS once the app is up
    return true;
}

void finalize(bmw::PluginApp* app) {
    stopPanel();
    reap();
    app->onFinalize();
}

void report(bmw::PluginApp*, unsigned code, const bmw::BasicString<char>&) {
    fprintf(stderr, "Bordcomputer: menu error %u\n", code);
}

bmw::PluginApp* create(bmw::IDispatcher& dispatcher, const char* name, const bmw::Bundle& params,
                       const bmw::Bundle& config) {
    if (instance) return nullptr;
    const PluginAppHooks hooks = {init, report, finalize};
    void* base = nullptr;
    return newPluginApp(dispatcher, name, params, config, hooks, &base);
}

void destroy(void* app) {
    if (app && app == instance) {
        deletePluginApp(instance);
        instance = nullptr;
    }
}
}  // namespace

extern "C" {
struct PluginDescriptor {
    unsigned short major, minor;
    const char* name;
    const char* vendor;
    unsigned interfaceVersion;
    decltype(&create) createApp;
    decltype(&destroy) destroyApp;
};
__attribute__((visibility("default"))) PluginDescriptor pluginAppInfo = {1, 0, "Bordcomputer", "EntryNav2 Store", 1,
                                                                          create, destroy};
}
