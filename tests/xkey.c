/* xkey - type characters into a window via the X11 XTEST extension.
 *
 * VICE's monitor command "keybuf" only fills the KERNAL keyboard
 * buffer ($0277); programs that read the keyboard matrix directly
 * ($dc00/$dc01), like the cracktros and games, never see it.  This
 * tool fakes real key presses at the X server level, which reach the
 * focused window (x64sc) exactly like typing on the host keyboard and
 * therefore also reach the emulated C64 matrix.
 *
 * Usage:   xkey <chars>        e.g.  xkey s    xkey " "
 * Build:   gcc -O2 -o xkey xkey.c /usr/lib/x86_64-linux-gnu/libXtst.so.6 -lX11
 * (XTest.h is not needed: the one function is declared below.)
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* libXtst, declared locally because the development header is absent */
extern int XTestFakeKeyEvent(Display *dpy, unsigned int keycode,
                             int is_press, unsigned long delay);

static Window find_window(Display *dpy, Window win, const char *needle)
{
    char *title = NULL;
    Window root, parent, *children = NULL;
    unsigned n = 0, i;
    Window found = 0;

    if (XFetchName(dpy, win, &title) && title) {
        if (strcasestr(title, needle)) {
            XFree(title);
            return win;
        }
        XFree(title);
    }
    if (!XQueryTree(dpy, win, &root, &parent, &children, &n))
        return 0;
    for (i = 0; i < n && !found; i++)
        found = find_window(dpy, children[i], needle);
    if (children)
        XFree(children);
    return found;
}

int main(int argc, char **argv)
{
    Display *dpy;
    Window vice, focused;
    int revert;
    char *p;
    int have_ptr = 0, saved_x = 0, saved_y = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: xkey <chars> | xkey --raise\n");
        return 2;
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "xkey: cannot open display\n");
        return 1;
    }
    vice = find_window(dpy, DefaultRootWindow(dpy), "vice");
    if (!vice)
        vice = find_window(dpy, DefaultRootWindow(dpy), "x64sc");
    if (!vice) {
        fprintf(stderr, "xkey: VICE window not found\n");
        XCloseDisplay(dpy);
        return 1;
    }
    {
        char *t = NULL;
        if (XFetchName(dpy, vice, &t) && t) {
            fprintf(stderr, "xkey: window \"%s\"\n", t);
            XFree(t);
        }
    }
    /*
     * A fullscreen window (video player) keeps the VICE window below
     * it: the focus then does not stick and VICE's own screenshot
     * grabs the foreign pixels above it.  Raise VICE first - in both
     * modes - so it is the top window at its place.
     */
    XGetInputFocus(dpy, &focused, &revert);
    XRaiseWindow(dpy, vice);
    XSetInputFocus(dpy, vice, RevertToParent, CurrentTime);
    XFlush(dpy);
    usleep(80000);
    if (argc >= 2 && strcmp(argv[1], "--raise") == 0) {
        /* raise and focus only; leave it that way for a screenshot */
        XCloseDisplay(dpy);
        return 0;
    }
    /*
     * The window manager follows the pointer: with the pointer sitting
     * on another window it takes the focus straight back and the fake
     * keys are lost (the failure looks random, it only depends on
     * where the mouse last stood).  Park the pointer inside the VICE
     * window while typing and put it back afterwards.
     */
    {
        Window root = DefaultRootWindow(dpy);
        Window rtx, child, geom_ret;
        int rx, ry, wx, wy, gx, gy;
        unsigned int mask, gw, gh, bw, depth;

        if (XQueryPointer(dpy, root, &rtx, &child, &rx, &ry,
                          &wx, &wy, &mask)) {
            saved_x = rx;
            saved_y = ry;
            have_ptr = 1;
        }
        if (XGetGeometry(dpy, vice, &geom_ret, &gx, &gy,
                         &gw, &gh, &bw, &depth)) {
            XWarpPointer(dpy, None, vice, 0, 0, 0, 0,
                         (int)gw / 2, (int)gh / 2);
        }
        XFlush(dpy);
        usleep(60000);
    }

    /*
     * --keysym <name> [ms]: one named key (KP_0, ctrl_r), held for a
     * longer pulse - a joystick fire button must stay down across a
     * few matrix scans, a 100 ms character tap is often too short.
     */
    if (argc >= 3 && strcmp(argv[1], "--keysym") == 0) {
        KeySym ks = XStringToKeysym(argv[2]);
        KeyCode code;
        unsigned hold = (argc >= 4) ? (unsigned)atoi(argv[3]) : 300;
        if (ks == NoSymbol || !(code = XKeysymToKeycode(dpy, ks))) {
            fprintf(stderr, "xkey: no keysym/keycode for '%s'\n", argv[2]);
            XCloseDisplay(dpy);
            return 1;
        }
        XTestFakeKeyEvent(dpy, code, 1, 0);
        XFlush(dpy);
        usleep(hold * 1000);
        XTestFakeKeyEvent(dpy, code, 0, 0);
        XFlush(dpy);
        usleep(40000);
        if (have_ptr) {
            XWarpPointer(dpy, None, DefaultRootWindow(dpy), 0, 0, 0, 0,
                         saved_x, saved_y);
            XFlush(dpy);
        }
        XSetInputFocus(dpy, focused, RevertToParent, CurrentTime);
        XFlush(dpy);
        XCloseDisplay(dpy);
        return 0;
    }

    for (p = argv[1]; *p; p++) {
        char name[8];
        KeySym ks;
        KeyCode code;

        if (*p == ' ')
            strcpy(name, "space");
        else {
            name[0] = *p;
            name[1] = '\0';
        }
        ks = XStringToKeysym(name);
        if (ks == NoSymbol) {
            fprintf(stderr, "xkey: no keysym for '%s'\n", name);
            continue;
        }
        code = XKeysymToKeycode(dpy, ks);
        if (!code) {
            fprintf(stderr, "xkey: no keycode for '%s'\n", name);
            continue;
        }
        XTestFakeKeyEvent(dpy, code, 1, 0);
        XFlush(dpy);
        usleep(100000);         /* hold for ~5 matrix scans */
        XTestFakeKeyEvent(dpy, code, 0, 0);
        XFlush(dpy);
        usleep(40000);
    }

    usleep(40000);
    if (have_ptr) {
        XWarpPointer(dpy, None, DefaultRootWindow(dpy), 0, 0, 0, 0,
                     saved_x, saved_y);
        XFlush(dpy);
    }
    XSetInputFocus(dpy, focused, RevertToParent, CurrentTime);
    XFlush(dpy);
    XCloseDisplay(dpy);
    return 0;
}
