// hyprdrive-ime -- the input-method side of Hyprdrive's own text fields
// (src/core/Ime.hpp has the whole design).
//
// The overview's search, the dock's filter and Rename fields and the stack
// pane are drawn by the plugin; nothing in them is a Wayland client, so an
// input method (fcitx5, ibus) has nothing to talk to. This is that client: an
// invisible 1x1 overlay layer surface, keyboard-interactive, placed at the
// field's caret, keyboard-interactive on demand, with the standard
// text-input-v3 enabled on it. Hyprland then
// routes the keys through whatever input method is running, places and draws
// the candidate popup itself, and this reports back what was composed.
//
// It is started by the plugin with fd 0 one end of a socketpair, and lives as
// long as that socket does (EOF = the plugin unloaded or the compositor went
// away) or the Wayland connection does. Lines, both ways, '\n'-terminated.
//
// plugin -> helper
//   open <serial> <output|-> <x> <y> <h>   map the surface on that output (its
//                                           name, - = the compositor's pick), its
//                                           top-left at x,y (logical, output-local),
//                                           the caret h tall
//   move <serial> <x> <y> <h>              the caret moved
//   reset <serial>                         another field: drop the preedit (the
//                                           text input is disabled and enabled)
//   close <serial>                         unmap
//   ping <n>                               -> pong <n>
// helper -> plugin (every event carries the serial of the open it belongs to)
//   ready                                  connected; every global it needs is there
//   mapped <serial> / closed <serial>      the surface is up / gone
//   focus <serial> 1|0                     the text input entered / left it
//   preedit <serial> <begin> <end> <text>  the composition (empty text: none);
//                                           begin/end: the cursor in it, bytes, -1 hidden
//   commit <serial> <text>                 text to insert at the caret
//   delete <serial> <before> <after>       bytes to delete around the caret
//   key <serial> <evdev code> <1|0>        a key the input method did not take
//   pong <n>
// Text is escaped: \\ for a backslash, \n for a newline, \r for a return.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "text-input-unstable-v3-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#define MAX_OUTPUTS 16

struct output {
    struct wl_output* wl;
    uint32_t          name;
    char              id[64];
};

static struct wl_display*                display;
static struct wl_compositor*             compositor;
static struct wl_shm*                    shm;
static struct wl_seat*                   seat;
static struct wl_keyboard*               keyboard;
static struct zwlr_layer_shell_v1*       layerShell;
static struct zwp_text_input_manager_v3* tiManager;
static struct zwp_text_input_v3*         textInput;
static struct output                     outputs[MAX_OUTPUTS];
static int                               nOutputs;

// The one surface, while a field is open.
static struct wl_surface*            surface;
static struct zwlr_layer_surface_v1* layer;
static struct wl_buffer*             buffer;
static unsigned long                 serial;      // of the open the surface belongs to
static int                           caretH = 20; // logical px
static int                           entered;     // the text input is on the surface
static int                           kbFocus;     // the keyboard is on the surface
static int                           mapped;

// text-input-v3 double-buffers its events up to `done`.
static char*    pendPreedit;
static int32_t  pendBegin = -1, pendEnd = -1;
static char*    pendCommit;
static uint32_t pendBefore, pendAfter;
static int      hasPreedit, hasCommit, hasDelete;

static void say(const char* fmt, ...) {
    char    buf[16384];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n >= sizeof buf)
        n = sizeof buf - 1;
    const char* p = buf;
    while (n > 0) {
        const ssize_t W = write(STDOUT_FILENO, p, (size_t)n);
        if (W < 0) {
            if (errno == EINTR)
                continue;
            exit(0); // the plugin is gone
        }
        p += W;
        n -= (int)W;
    }
}

// One escaped copy of `s` (caller frees).
static char* escape(const char* s) {
    const size_t L   = s ? strlen(s) : 0;
    char*        out = malloc(2 * L + 1);
    char*        o   = out;
    if (!out)
        return NULL;
    for (size_t i = 0; i < L; ++i) {
        const char C = s[i];
        if (C == '\\') {
            *o++ = '\\';
            *o++ = '\\';
        } else if (C == '\n') {
            *o++ = '\\';
            *o++ = 'n';
        } else if (C == '\r') {
            *o++ = '\\';
            *o++ = 'r';
        } else
            *o++ = C;
    }
    *o = 0;
    return out;
}

static void sayText(const char* what, const char* text) {
    char* e = escape(text);
    say("%s %lu %s\n", what, serial, e ? e : "");
    free(e);
}

// ---------------------------------------------------------------- text input
static void tiCommitState(void) {
    zwp_text_input_v3_set_content_type(textInput, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
    zwp_text_input_v3_set_cursor_rectangle(textInput, 0, 0, 1, caretH);
    zwp_text_input_v3_commit(textInput);
}

static void tiEnter(void* d, struct zwp_text_input_v3* t, struct wl_surface* s) {
    (void)d;
    (void)t;
    if (s != surface || !surface)
        return;
    entered = 1;
    zwp_text_input_v3_enable(textInput);
    tiCommitState();
    say("focus %lu 1\n", serial);
}

static void tiLeave(void* d, struct zwp_text_input_v3* t, struct wl_surface* s) {
    (void)d;
    (void)t;
    (void)s;
    if (!entered)
        return;
    entered = 0;
    zwp_text_input_v3_disable(textInput);
    zwp_text_input_v3_commit(textInput);
    say("focus %lu 0\n", serial);
}

static void tiPreedit(void* d, struct zwp_text_input_v3* t, const char* text, int32_t begin, int32_t end) {
    (void)d;
    (void)t;
    free(pendPreedit);
    pendPreedit = text ? strdup(text) : NULL;
    pendBegin   = begin;
    pendEnd     = end;
    hasPreedit  = 1;
}

static void tiCommit(void* d, struct zwp_text_input_v3* t, const char* text) {
    (void)d;
    (void)t;
    free(pendCommit);
    pendCommit = text ? strdup(text) : NULL;
    hasCommit  = 1;
}

static void tiDelete(void* d, struct zwp_text_input_v3* t, uint32_t before, uint32_t after) {
    (void)d;
    (void)t;
    pendBefore = before;
    pendAfter  = after;
    hasDelete  = 1;
}

// The protocol's order: delete, then commit, then the new preedit -- and a
// preedit not sent in this round is no preedit at all.
static void tiDone(void* d, struct zwp_text_input_v3* t, uint32_t s) {
    (void)d;
    (void)t;
    (void)s;
    if (hasDelete)
        say("delete %lu %u %u\n", serial, pendBefore, pendAfter);
    if (hasCommit && pendCommit && *pendCommit)
        sayText("commit", pendCommit);
    char* e = escape(hasPreedit && pendPreedit ? pendPreedit : "");
    say("preedit %lu %d %d %s\n", serial, hasPreedit ? pendBegin : -1, hasPreedit ? pendEnd : -1, e ? e : "");
    free(e);
    free(pendPreedit);
    free(pendCommit);
    pendPreedit = pendCommit = NULL;
    hasPreedit = hasCommit = hasDelete = 0;
    pendBegin = pendEnd = -1;
}

// Bound at version 1: the version-2 events (action, language, preedit_hint) never come.
static const struct zwp_text_input_v3_listener tiListener = {
    .enter = tiEnter, .leave = tiLeave, .preedit_string = tiPreedit, .commit_string = tiCommit, .delete_surrounding_text = tiDelete, .done = tiDone};

// ---------------------------------------------------------------- keyboard
// What reaches the surface itself is what the input method passed on (or
// every key, with an input method that takes none): the plugin runs it
// through the field's own keys.
static void kbKeymap(void* d, struct wl_keyboard* k, uint32_t f, int32_t fd, uint32_t sz) {
    (void)d;
    (void)k;
    (void)f;
    (void)sz;
    close(fd);
}
static void kbEnter(void* d, struct wl_keyboard* k, uint32_t s, struct wl_surface* sf, struct wl_array* keys) {
    (void)d;
    (void)k;
    (void)s;
    (void)keys;
    kbFocus = sf && sf == surface;
}
static void kbLeave(void* d, struct wl_keyboard* k, uint32_t s, struct wl_surface* sf) {
    (void)d;
    (void)k;
    (void)s;
    (void)sf;
    kbFocus = 0;
}
static void kbKey(void* d, struct wl_keyboard* k, uint32_t s, uint32_t t, uint32_t key, uint32_t st) {
    (void)d;
    (void)k;
    (void)s;
    (void)t;
    if (kbFocus && surface)
        say("key %lu %u %u\n", serial, key, st == WL_KEYBOARD_KEY_STATE_PRESSED ? 1u : 0u);
}
static void kbMods(void* d, struct wl_keyboard* k, uint32_t s, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    (void)d;
    (void)k;
    (void)s;
    (void)dep;
    (void)lat;
    (void)lock;
    (void)grp;
}
static void kbRepeat(void* d, struct wl_keyboard* k, int32_t r, int32_t dl) {
    (void)d;
    (void)k;
    (void)r;
    (void)dl;
}
static const struct wl_keyboard_listener kbListener = {kbKeymap, kbEnter, kbLeave, kbKey, kbMods, kbRepeat};

static void seatCaps(void* d, struct wl_seat* s, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard) {
        keyboard = wl_seat_get_keyboard(s);
        wl_keyboard_add_listener(keyboard, &kbListener, NULL);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && keyboard) {
        wl_keyboard_release(keyboard);
        keyboard = NULL;
        kbFocus  = 0;
    }
}
static void seatName(void* d, struct wl_seat* s, const char* n) {
    (void)d;
    (void)s;
    (void)n;
}
static const struct wl_seat_listener seatListener = {seatCaps, seatName};

// ---------------------------------------------------------------- outputs
static void outGeometry(void* d, struct wl_output* o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sp, const char* mk, const char* md, int32_t tr) {
    (void)d, (void)o, (void)x, (void)y, (void)pw, (void)ph, (void)sp, (void)mk, (void)md, (void)tr;
}
static void outMode(void* d, struct wl_output* o, uint32_t f, int32_t w, int32_t h, int32_t r) {
    (void)d, (void)o, (void)f, (void)w, (void)h, (void)r;
}
static void outDone(void* d, struct wl_output* o) {
    (void)d, (void)o;
}
static void outScale(void* d, struct wl_output* o, int32_t f) {
    (void)d, (void)o, (void)f;
}
static void outName(void* d, struct wl_output* o, const char* name) {
    (void)o;
    struct output* out = d;
    snprintf(out->id, sizeof out->id, "%s", name ? name : "");
}
static void outDescription(void* d, struct wl_output* o, const char* desc) {
    (void)d, (void)o, (void)desc;
}
static const struct wl_output_listener outListener = {outGeometry, outMode, outDone, outScale, outName, outDescription};

// ---------------------------------------------------------------- globals
static void regGlobal(void* d, struct wl_registry* r, uint32_t name, const char* iface, uint32_t version) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, version < 4 ? version : 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name) && !seat) {
        seat = wl_registry_bind(r, name, &wl_seat_interface, version < 5 ? version : 5);
        wl_seat_add_listener(seat, &seatListener, NULL);
    } else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
        layerShell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 1);
    else if (!strcmp(iface, zwp_text_input_manager_v3_interface.name))
        tiManager = wl_registry_bind(r, name, &zwp_text_input_manager_v3_interface, 1);
    else if (!strcmp(iface, wl_output_interface.name) && nOutputs < MAX_OUTPUTS && version >= 4) {
        struct output* o = &outputs[nOutputs++];
        o->name          = name;
        o->id[0]         = 0;
        o->wl            = wl_registry_bind(r, name, &wl_output_interface, 4);
        wl_output_add_listener(o->wl, &outListener, o);
    }
}
static void regRemove(void* d, struct wl_registry* r, uint32_t name) {
    (void)d;
    (void)r;
    for (int i = 0; i < nOutputs; ++i) {
        if (outputs[i].name != name)
            continue;
        wl_output_destroy(outputs[i].wl);
        outputs[i] = outputs[--nOutputs];
        return;
    }
}
static const struct wl_registry_listener regListener = {regGlobal, regRemove};

// ---------------------------------------------------------------- the surface
static void closeSurface(void);

static void lsConfigure(void* d, struct zwlr_layer_surface_v1* ls, uint32_t s, uint32_t w, uint32_t h) {
    (void)d;
    (void)w;
    (void)h;
    zwlr_layer_surface_v1_ack_configure(ls, s);
    if (!buffer) {
        const int FD = memfd_create("hyprdrive-ime", MFD_CLOEXEC);
        if (FD < 0 || ftruncate(FD, 4) != 0) {
            if (FD >= 0)
                close(FD);
            return;
        }
        struct wl_shm_pool* pool = wl_shm_create_pool(shm, FD, 4);
        buffer                   = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888); // zero: transparent
        wl_shm_pool_destroy(pool);
        close(FD);
    }
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage(surface, 0, 0, 1, 1);
    wl_surface_commit(surface);
    if (!mapped) {
        mapped = 1;
        say("mapped %lu\n", serial);
    }
}
static void lsClosed(void* d, struct zwlr_layer_surface_v1* ls) {
    (void)d;
    (void)ls;
    // The compositor took it away (its output went): the plugin opens it again
    // if the field is still up.
    closeSurface();
}
static const struct zwlr_layer_surface_v1_listener lsListener = {lsConfigure, lsClosed};

static void closeSurface(void) {
    if (!surface)
        return;
    if (entered) {
        entered = 0;
        zwp_text_input_v3_disable(textInput);
        zwp_text_input_v3_commit(textInput);
        say("focus %lu 0\n", serial);
    }
    zwlr_layer_surface_v1_destroy(layer);
    wl_surface_destroy(surface);
    layer   = NULL;
    surface = NULL;
    kbFocus = 0;
    mapped  = 0;
    say("closed %lu\n", serial);
}

static void openSurface(const char* outName, int x, int y, int h) {
    closeSurface();
    caretH                  = h > 0 ? h : 20;
    struct wl_output* where = NULL;
    for (int i = 0; i < nOutputs; ++i)
        if (strcmp(outName, "-") && !strcmp(outputs[i].id, outName))
            where = outputs[i].wl;
    surface = wl_compositor_create_surface(compositor);
    // No input region: the pointer passes straight through it.
    struct wl_region* none = wl_compositor_create_region(compositor);
    wl_surface_set_input_region(surface, none);
    wl_region_destroy(none);
    layer = zwlr_layer_shell_v1_get_layer_surface(layerShell, surface, where, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "hyprdrive-ime");
    zwlr_layer_surface_v1_add_listener(layer, &lsListener, NULL);
    zwlr_layer_surface_v1_set_size(layer, 1, 1);
    zwlr_layer_surface_v1_set_anchor(layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_margin(layer, y, 0, 0, x);
    zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
    // On demand, not exclusive: an exclusive layer makes Hyprland refuse every
    // window focus while it is up (the overview's own picks among them).
    // Mapping it still gives it the keyboard.
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    wl_surface_commit(surface);
}

static void moveSurface(int x, int y, int h) {
    if (!surface)
        return;
    const int NEWH = h > 0 ? h : caretH;
    zwlr_layer_surface_v1_set_margin(layer, y, 0, 0, x);
    wl_surface_commit(surface);
    if (NEWH != caretH) {
        caretH = NEWH;
        if (entered) {
            zwp_text_input_v3_set_cursor_rectangle(textInput, 0, 0, 1, caretH);
            zwp_text_input_v3_commit(textInput);
        }
    } else if (entered) {
        // The surface moved under an unchanged rectangle: the compositor
        // places the popup from the surface, but say it again so it looks.
        zwp_text_input_v3_set_cursor_rectangle(textInput, 0, 0, 1, caretH);
        zwp_text_input_v3_commit(textInput);
    }
}

static void resetInput(void) {
    if (!entered)
        return;
    zwp_text_input_v3_disable(textInput);
    zwp_text_input_v3_commit(textInput);
    zwp_text_input_v3_enable(textInput);
    tiCommitState();
}

// ---------------------------------------------------------------- commands
static void command(char* line) {
    char          what[16] = {0}, out[64] = {0};
    unsigned long s        = 0;
    int           x = 0, y = 0, h = 0;
    if (sscanf(line, "%15s", what) != 1)
        return;
    if (!strcmp(what, "open") && sscanf(line, "open %lu %63s %d %d %d", &s, out, &x, &y, &h) == 5) {
        serial = s;
        openSurface(out, x, y, h);
    } else if (!strcmp(what, "move") && sscanf(line, "move %lu %d %d %d", &s, &x, &y, &h) == 4) {
        if (s == serial)
            moveSurface(x, y, h);
    } else if (!strcmp(what, "reset") && sscanf(line, "reset %lu", &s) == 1) {
        if (s == serial)
            resetInput();
    } else if (!strcmp(what, "close") && sscanf(line, "close %lu", &s) == 1) {
        if (s == serial)
            closeSurface();
    } else if (!strcmp(what, "ping") && sscanf(line, "ping %lu", &s) == 1)
        say("pong %lu\n", s);
}

static char   inBuf[8192];
static size_t inLen;

// 0: the plugin hung up.
static int readCommands(void) {
    const ssize_t N = read(STDIN_FILENO, inBuf + inLen, sizeof inBuf - 1 - inLen);
    if (N == 0)
        return 0;
    if (N < 0)
        return errno == EINTR || errno == EAGAIN;
    inLen += (size_t)N;
    inBuf[inLen] = 0;
    char* start  = inBuf;
    char* nl;
    while ((nl = memchr(start, '\n', inLen - (size_t)(start - inBuf)))) {
        *nl = 0;
        command(start);
        start = nl + 1;
    }
    inLen -= (size_t)(start - inBuf);
    memmove(inBuf, start, inLen);
    if (inLen >= sizeof inBuf - 1)
        inLen = 0; // a line that long is nothing of ours
    return 1;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    display = wl_display_connect(NULL);
    if (!display) {
        fprintf(stderr, "hyprdrive-ime: no Wayland display\n");
        return 2;
    }
    struct wl_registry* reg = wl_display_get_registry(display);
    wl_registry_add_listener(reg, &regListener, NULL);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display); // the seat's capabilities and the outputs' names
    if (!compositor || !shm || !seat || !layerShell || !tiManager) {
        fprintf(stderr, "hyprdrive-ime: missing compositor=%d shm=%d seat=%d layer-shell=%d text-input-v3=%d\n", !!compositor, !!shm, !!seat, !!layerShell, !!tiManager);
        return 3;
    }
    textInput = zwp_text_input_manager_v3_get_text_input(tiManager, seat);
    zwp_text_input_v3_add_listener(textInput, &tiListener, NULL);
    wl_display_flush(display);
    say("ready\n");

    struct pollfd fds[2] = {{.fd = wl_display_get_fd(display), .events = POLLIN}, {.fd = STDIN_FILENO, .events = POLLIN}};
    for (;;) {
        while (wl_display_prepare_read(display) != 0)
            if (wl_display_dispatch_pending(display) < 0)
                return 1;
        if (wl_display_flush(display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(display);
            return 1;
        }
        if (poll(fds, 2, -1) < 0) {
            wl_display_cancel_read(display);
            if (errno == EINTR)
                continue;
            return 1;
        }
        if (fds[0].revents & (POLLIN | POLLERR | POLLHUP)) {
            if (wl_display_read_events(display) < 0)
                return 1;
        } else
            wl_display_cancel_read(display);
        if (wl_display_dispatch_pending(display) < 0)
            return 1;
        if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            if (!readCommands())
                return 0;
        }
        if (wl_display_flush(display) < 0 && errno != EAGAIN)
            return 1;
    }
}
