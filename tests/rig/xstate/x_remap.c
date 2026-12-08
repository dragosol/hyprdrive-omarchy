// x_remap: ONE X11 window, unmapped (withdrawn) and mapped again on command --
// what Wine does to a game's window. Lines on the FIFO argv[1]:
//   hints W H | nohints | map | unmap | max | fs | quit
// hints: WM_NORMAL_HINTS min = max = WxH (a fixed size); nohints: none.
// max / fs: _NET_WM_STATE ADD MAXIMIZED_VERT+HORZ / FULLSCREEN to the root.
// Prints its XID first, then "ok <line>" per command. Gate: tests/gates/x11_remap.sh.
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

static Display* d; static Window w;
static void state(long action, const char* a1, const char* a2) {
    XEvent e = {0};
    e.xclient.type = ClientMessage; e.xclient.window = w;
    e.xclient.message_type = XInternAtom(d, "_NET_WM_STATE", False);
    e.xclient.format = 32;
    e.xclient.data.l[0] = action;
    e.xclient.data.l[1] = XInternAtom(d, a1, False);
    e.xclient.data.l[2] = a2 ? XInternAtom(d, a2, False) : 0;
    e.xclient.data.l[3] = 1;
    XSendEvent(d, DefaultRootWindow(d), False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    d = XOpenDisplay(NULL); if (!d) { fprintf(stderr, "no display\n"); return 1; }
    w = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 600, 400, 0, 0, 0x336699);
    XClassHint ch = {"x_remap", "x_remap"}; XSetClassHint(d, w, &ch);
    XStoreName(d, w, "x_remap");
    XSelectInput(d, w, StructureNotifyMask);
    printf("0x%lx\n", w); fflush(stdout);
    int fd = open(argv[1], O_RDWR); if (fd < 0) { perror("fifo"); return 1; }
    FILE* in = fdopen(fd, "r");
    char line[128];
    for (;;) {
        XFlush(d);
        while (XPending(d)) { XEvent ev; XNextEvent(d, &ev); }
        fd_set s; FD_ZERO(&s); FD_SET(fd, &s); FD_SET(ConnectionNumber(d), &s);
        int m = fd > ConnectionNumber(d) ? fd : ConnectionNumber(d);
        struct timeval tv = {0, 50000};
        if (select(m + 1, &s, NULL, NULL, &tv) <= 0 || !FD_ISSET(fd, &s)) continue;
        if (!fgets(line, sizeof line, in)) continue;
        int W, H;
        if (sscanf(line, "hints %d %d", &W, &H) == 2) {
            XSizeHints h = {0}; h.flags = PMinSize | PMaxSize | PSize;
            h.min_width = h.max_width = h.width = W; h.min_height = h.max_height = h.height = H;
            XSetWMNormalHints(d, w, &h); XResizeWindow(d, w, W, H);
        } else if (!strncmp(line, "nohints", 7)) {
            XSizeHints h = {0}; h.flags = 0; XSetWMNormalHints(d, w, &h);
        } else if (!strncmp(line, "map", 3)) XMapWindow(d, w);
        else if (!strncmp(line, "unmap", 5)) XWithdrawWindow(d, w, DefaultScreen(d));
        else if (!strncmp(line, "max", 3)) state(1, "_NET_WM_STATE_MAXIMIZED_VERT", "_NET_WM_STATE_MAXIMIZED_HORZ");
        else if (!strncmp(line, "fs", 2)) state(1, "_NET_WM_STATE_FULLSCREEN", NULL);
        else if (!strncmp(line, "quit", 4)) break;
        printf("ok %s", line); fflush(stdout);
    }
    XCloseDisplay(d); return 0;
}
