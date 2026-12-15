#define _GNU_SOURCE
#include "ilm.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

static const char kTool[] = "/usr/bin/LayerManagerControl";
static const char kConf[] = "/etc/wayland/compositor.conf";

// Runs the tool with args (no shell), output (stdout and stderr) to out. At most 3 s. Returns 1 on exit status 0.
static int run(const char* const* args, char* out, size_t cap) {
    char own[512];
    if (!out) out = own, cap = sizeof(own);  // always read the output: errors are only printed
    int pipefd[2];
    if (pipe(pipefd) != 0) return 0;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pipefd[1], 1);
    posix_spawn_file_actions_adddup2(&fa, pipefd[1], 2);
    posix_spawn_file_actions_addclose(&fa, pipefd[0]);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", 0, 0);
    pid_t pid;
    const int err = posix_spawn(&pid, kTool, &fa, NULL, (char* const*)args, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(pipefd[1]);
    if (err) {
        close(pipefd[0]);
        return 0;
    }
    size_t n = 0;
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const long left = 3000 - ((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
        if (left <= 0) {
            kill(pid, SIGKILL);
            break;
        }
        struct pollfd p = {pipefd[0], POLLIN, 0};
        if (poll(&p, 1, (int)left) <= 0) continue;
        char buf[512];
        const ssize_t r = read(pipefd[0], buf, sizeof(buf));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (n + 1 < cap) {
            const size_t take = (size_t)r < cap - 1 - n ? (size_t)r : cap - 1 - n;
            memcpy(out + n, buf, take);
            n += take;
        }
    }
    out[n] = 0;
    close(pipefd[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    // The tool reports parser errors with exit status 0: a "set" that printed an error failed.
    if (strstr(out, "rror")) fprintf(stderr, "bordcomputer: %s %s %s: %s", args[1], args[2], args[3], out);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 && !strstr(out, "rror");
}

static void hex(char* buf, uint32_t v) {
    snprintf(buf, 16, "0x%x", v);
}

int bc_ilm_parse_order(const char* text, uint32_t* out, int cap) {
    const char* p = strstr(text, "render order:");
    if (!p) return -1;
    p += 13;
    int n = 0;
    while (*p && *p != '\n') {
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == '[' || *p == ']') ++p;
        if (!*p || *p == '\n') break;
        char* end;
        unsigned long v = strtoul(p, &end, 0);
        if (end == p) return -1;
        p = end;
        if (*p == '(') {  // "<decimal>(0x<hex>)": the hexadecimal form is the same id
            const char* close = strchr(p, ')');
            if (!close) return -1;
            p = close + 1;
        }
        if (n < cap) out[n] = (uint32_t)v;
        ++n;
    }
    return n < cap ? n : cap;
}

int bc_ilm_parse_flip(const char* conf) {
    int found = 0, value = 0;
    const char* line = conf;
    while (line && *line) {
        const char* eol = strchr(line, '\n');
        const size_t len = eol ? (size_t)(eol - line) : strlen(line);
        char buf[256];
        const size_t take = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
        memcpy(buf, line, take);
        buf[take] = 0;
        char* hash = strchr(buf, '#');
        if (hash) *hash = 0;
        char* eq = strchr(buf, '=');
        if (eq) {
            *eq = 0;
            char* key = buf;
            while (isspace((unsigned char)*key)) ++key;
            char* k = key + strlen(key);
            while (k > key && isspace((unsigned char)k[-1])) *--k = 0;
            if (!strcmp(key, "genivi-flip-renderorder")) {
                char* v = eq + 1;
                while (isspace((unsigned char)*v)) ++v;
                char* e = v + strlen(v);
                while (e > v && isspace((unsigned char)e[-1])) *--e = 0;
                if (!strcmp(v, "1") || !strcmp(v, "true") || !strcmp(v, "yes") || !strcmp(v, "on")) value = 1;
                else if (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "no") || !strcmp(v, "off")) value = 0;
                else return -1;
                ++found;
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    return found > 1 ? -1 : value;
}

static int topFirst(void) {
    FILE* f = fopen(kConf, "r");
    if (!f) return 0;  // no file: the compositor's default, last on top
    static char conf[16384];
    const size_t n = fread(conf, 1, sizeof(conf) - 1, f);
    fclose(f);
    conf[n] = 0;
    return bc_ilm_parse_flip(conf);
}

static int order(uint32_t layer, uint32_t* ids, int cap) {
    char id[16], out[2048];
    hex(id, layer);
    const char* args[] = {kTool, "get", "layer", id, NULL};
    if (!run(args, out, sizeof(out))) return -1;
    return bc_ilm_parse_order(out, ids, cap);
}

static int setOrder(uint32_t layer, const uint32_t* ids, int n) {
    char id[16], list[1024] = "";
    hex(id, layer);
    for (int i = 0; i < n; ++i) {
        char one[16];
        hex(one, ids[i]);
        if (i) strncat(list, ",", sizeof(list) - strlen(list) - 1);
        strncat(list, one, sizeof(list) - strlen(list) - 1);
    }
    // The tool expects one comma-separated token; an empty list is no token.
    const char* args[] = {kTool, "set", "layer", id, "render", "order", n ? list : NULL, NULL};
    return run(args, NULL, 0);
}

static int region(uint32_t surface, const char* which, int x, int y, int w, int h) {
    char id[16], xs[12], ys[12], ws[12], hs[12];
    hex(id, surface);
    snprintf(xs, sizeof(xs), "%d", x), snprintf(ys, sizeof(ys), "%d", y);
    snprintf(ws, sizeof(ws), "%d", w), snprintf(hs, sizeof(hs), "%d", h);
    const char* args[] = {kTool, "set", "surface", id, which, "region", xs, ys, ws, hs, NULL};
    return run(args, NULL, 0);
}

int bc_ilm_visible(uint32_t surface, int visible) {
    char id[16];
    hex(id, surface);
    const char* args[] = {kTool, "set", "surface", id, "visibility", visible ? "1" : "0", NULL};
    return run(args, NULL, 0);
}

int bc_ilm_place(uint32_t surface, uint32_t layer, int x, int y, int w, int h) {
    const int flip = topFirst();
    if (flip < 0) {
        fprintf(stderr, "bordcomputer: genivi-flip-renderorder unreadable: the panel stays hidden\n");
        return 0;  // a panel hidden behind iDrive is worse than none
    }
    if (!region(surface, "source", 0, 0, w, h) || !region(surface, "destination", x, y, w, h)) return 0;
    uint32_t ids[64];
    int n = order(layer, ids, 63);
    if (n < 0) return 0;  // never replace an unreadable order with ours alone
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (ids[i] == surface) at = i;
    const int top = flip ? 0 : n - 1;
    if (at == top && n > 0) return 1;
    if (at >= 0) memmove(ids + at, ids + at + 1, sizeof(uint32_t) * (size_t)(--n - at));
    if (flip) {
        memmove(ids + 1, ids, sizeof(uint32_t) * (size_t)n);
        ids[0] = surface;
    } else {
        ids[n] = surface;
    }
    return setOrder(layer, ids, n + 1);
}

int bc_ilm_remove(uint32_t surface, uint32_t layer) {
    uint32_t ids[64];
    int n = order(layer, ids, 64);
    if (n < 0) return 0;
    int kept = 0;
    for (int i = 0; i < n; ++i)
        if (ids[i] != surface) ids[kept++] = ids[i];
    return kept == n || setOrder(layer, ids, kept);
}
