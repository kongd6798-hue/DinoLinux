/* dino-shell - the DinoLinux Lite desktop shell.
 *
 * One X11 client, no toolkit: Cairo draws, Pango writes, the X server
 * reports the windows. It paints:
 *
 *   - the dock on the left: menu, files, browser, terminal, settings,
 *     the running applications and the power button;
 *   - the panel at the bottom: windows, updates, network, audio, battery
 *     and the clock;
 *   - the menu: search, applications, recent files, settings, updates
 *     and power.
 *
 * It also draws the desktop: the wallpaper, the icons, the drag and drop
 * and the right-click menu on the background. IceWM keeps the window
 * management only.
 *
 * Palette: branding/palette/palette.json. Icons: PNG copies made by
 * build/lite.sh from branding/icons/Dino.
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/cursorfont.h>
#include <X11/extensions/shape.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#include <glib-object.h>
#include <pango/pangocairo.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CONFIG_FILE "/etc/dino/shell.conf"
#define LOCALE_DIR "/usr/share/dino/locale"
#define ICON_DIR "/usr/share/dino/icons/png"
#define APPS_DIR "/usr/share/applications"

#define DOCK_W 58
#define PANEL_H 34
#define ITEM 44
#define ITEM_GAP 6
#define MAX_HITS 192

/* Dirty bits: a change repaints only the window that shows it. */
#define DIRTY_DOCK 1
#define DIRTY_PANEL 2
#define DIRTY_MENU 4
#define DIRTY_CTX 8
#define DIRTY_TOAST 16
#define DIRTY_SETTINGS 32
#define DIRTY_ALL 63

/* --- palette -------------------------------------------------------------- */

struct rgba {
    double r, g, b, a;
};

static struct rgba col(const char *hex, double a)
{
    unsigned int v = (unsigned int)strtoul(hex + 1, NULL, 16);
    struct rgba c;

    c.r = ((v >> 16) & 0xff) / 255.0;
    c.g = ((v >> 8) & 0xff) / 255.0;
    c.b = (v & 0xff) / 255.0;
    c.a = a;
    return c;
}

static void set_color(cairo_t *cr, struct rgba c)
{
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
}

static void rounded_rect(cairo_t *cr, double x, double y, double w, double h,
                         double r)
{
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

static void copy_str(char *dst, size_t len, const char *src)
{
    if (len)
        snprintf(dst, len, "%s", src ? src : "");
}

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *buf;
    long size;

    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || size > 4 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    buf = calloc(1, (size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    return buf;
}

/* --- translation ---------------------------------------------------------- */

static char lang[32] = "en_US";
static char text_applications[96] = "Applications";
static char text_recent[96] = "Recent files";
static char text_no_results[96] = "No results";
static char text_power[64] = "Power";
static char text_not_available[128] = "Not available in this build.";
static char text_settings[64] = "Settings";
static char text_updates[128] = "Updates";
static char text_shutdown[64] = "Shut down";
static char text_restart[64] = "Restart";
static char text_search[64] = "Search";
static char text_new_window[64] = "New window";
static char text_close_all[64] = "Close all";
static char text_open_home[64] = "Open home";
static char text_open_desktop[64] = "Open the desktop";
static char text_close_window[64] = "Close window";
static char text_connected[64] = "Connected";
static char text_no_network[64] = "No network";
static char text_volume[64] = "Volume";
static char text_menu[32] = "Menu";
static char text_appearance[64] = "Appearance";
static char text_dark[32] = "Dark";
static char text_light[32] = "Light";
static char text_system_info[64] = "System";
static char text_new_folder[64] = "New folder";
static char text_trash[64] = "Move to trash";
static char text_open[64] = "Open";

static void json_unescape(const char *src, char *dst, size_t len)
{
    size_t o = 0;

    for (const char *p = src; *p && o + 1 < len; p++) {
        if (*p != '\\') {
            dst[o++] = *p;
            continue;
        }
        p++;
        if (*p == 'n')
            dst[o++] = '\n';
        else if (*p == 't')
            dst[o++] = '\t';
        else if (*p == 'u') {
            if (p[1] && p[2] && p[3] && p[4]) {
                char hex[5] = { p[1], p[2], p[3], p[4], 0 };
                long v = strtol(hex, NULL, 16);

                if (v > 0 && v < 0x80)
                    dst[o++] = (char)v;
                p += 4;
            }
        } else if (*p != 'r')
            dst[o++] = *p;
    }
    dst[o] = '\0';
}

static int json_string(const char *from, const char *key, char *out, size_t len)
{
    char pattern[96];
    const char *p;

    if (!from)
        return 0;
    snprintf(pattern, sizeof pattern, "\"%s\"", key);
    p = strstr(from, pattern);
    if (!p)
        return 0;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != ':')
        return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != '"')
        return 0;
    p++;
    {
        const char *end = p;
        char raw[600];
        size_t n;

        while (*end && *end != '"') {
            if (*end == '\\' && end[1])
                end++;
            end++;
        }
        n = (size_t)(end - p);
        if (n >= sizeof raw)
            n = sizeof raw - 1;
        memcpy(raw, p, n);
        raw[n] = '\0';
        json_unescape(raw, out, len);
    }
    return 1;
}

static const char *group_block(const char *json, const char *group)
{
    char pattern[96];
    const char *p;
    int depth = 0;

    if (!json)
        return NULL;
    snprintf(pattern, sizeof pattern, "\"%s\"", group);
    p = strstr(json, pattern);
    if (!p)
        return NULL;
    p = strchr(p, '{');
    if (!p)
        return NULL;
    for (const char *q = p; *q; q++) {
        if (*q == '"') {
            q++;
            while (*q && *q != '"') {
                if (*q == '\\' && q[1])
                    q++;
                q++;
            }
            if (!*q)
                break;
            continue;
        }
        if (*q == '{')
            depth++;
        else if (*q == '}') {
            depth--;
            if (depth == 0)
                return p;
        }
    }
    return NULL;
}

static void texts_load(void)
{
    char path[256], buf[600];
    char *json;
    const char *g;

    snprintf(path, sizeof path, "%s/%s.json", LOCALE_DIR, lang);
    json = read_file(path);
    g = group_block(json, "menu");
    if (json_string(g, "applications", buf, sizeof buf))
        copy_str(text_applications, sizeof text_applications, buf);
    if (json_string(g, "recent", buf, sizeof buf))
        copy_str(text_recent, sizeof text_recent, buf);
    if (json_string(g, "no_results", buf, sizeof buf))
        copy_str(text_no_results, sizeof text_no_results, buf);
    if (json_string(g, "power", buf, sizeof buf))
        copy_str(text_power, sizeof text_power, buf);
    if (json_string(g, "not_available", buf, sizeof buf))
        copy_str(text_not_available, sizeof text_not_available, buf);
    if (json_string(g, "menu", buf, sizeof buf))
        copy_str(text_menu, sizeof text_menu, buf);
    if (json_string(g, "appearance", buf, sizeof buf))
        copy_str(text_appearance, sizeof text_appearance, buf);
    if (json_string(g, "dark", buf, sizeof buf))
        copy_str(text_dark, sizeof text_dark, buf);
    if (json_string(g, "light", buf, sizeof buf))
        copy_str(text_light, sizeof text_light, buf);
    if (json_string(g, "system_info", buf, sizeof buf))
        copy_str(text_system_info, sizeof text_system_info, buf);
    if (json_string(g, "new_folder", buf, sizeof buf))
        copy_str(text_new_folder, sizeof text_new_folder, buf);
    if (json_string(g, "trash", buf, sizeof buf))
        copy_str(text_trash, sizeof text_trash, buf);
    if (json_string(g, "open", buf, sizeof buf))
        copy_str(text_open, sizeof text_open, buf);
    if (json_string(g, "new_window", buf, sizeof buf))
        copy_str(text_new_window, sizeof text_new_window, buf);
    if (json_string(g, "close_all", buf, sizeof buf))
        copy_str(text_close_all, sizeof text_close_all, buf);
    if (json_string(g, "open_home", buf, sizeof buf))
        copy_str(text_open_home, sizeof text_open_home, buf);
    if (json_string(g, "open_desktop", buf, sizeof buf))
        copy_str(text_open_desktop, sizeof text_open_desktop, buf);
    if (json_string(g, "close_window", buf, sizeof buf))
        copy_str(text_close_window, sizeof text_close_window, buf);
    if (json_string(g, "connected", buf, sizeof buf))
        copy_str(text_connected, sizeof text_connected, buf);
    if (json_string(g, "no_network", buf, sizeof buf))
        copy_str(text_no_network, sizeof text_no_network, buf);
    if (json_string(g, "volume", buf, sizeof buf))
        copy_str(text_volume, sizeof text_volume, buf);
    g = group_block(json, "session");
    if (json_string(g, "shut_down", buf, sizeof buf))
        copy_str(text_shutdown, sizeof text_shutdown, buf);
    g = group_block(json, "common");
    if (json_string(g, "search", buf, sizeof buf))
        copy_str(text_search, sizeof text_search, buf);
    if (json_string(g, "restart", buf, sizeof buf))
        copy_str(text_restart, sizeof text_restart, buf);
    g = group_block(json, "system");
    if (json_string(g, "settings_title", buf, sizeof buf))
        copy_str(text_settings, sizeof text_settings, buf);
    if (json_string(g, "updates_title", buf, sizeof buf))
        copy_str(text_updates, sizeof text_updates, buf);
    free(json);
}

/* --- data ----------------------------------------------------------------- */

enum {
    ID_NONE = 0,
    ID_MENU, ID_FILES, ID_BROWSER, ID_TERMINAL, ID_SETTINGS, ID_POWER,
    ID_RUNNING,
    ID_DESK = 20,
    ID_TASK,
    ID_UPDATES, ID_NETWORK, ID_AUDIO, ID_BATTERY, ID_CLOCK,
    ID_APP = 40,
    ID_RECENT,
    ID_SETTINGS_F,
    ID_UPDATES_F,
    ID_POWER_F,
    ID_SET_CLOSE = 50,
    ID_SET_DARK,
    ID_SET_LIGHT,
    ID_DESK_ICON = 70,
    ID_CTX = 60
};

#define DESK_MAX 64
#define DESK_CELL_W 96
#define DESK_CELL_H 88

struct desk_item {
    char name[192];
    int is_dir;
    double x, y;
};

struct rect {
    double x, y, w, h;
};

struct hit {
    struct rect r;
    int id;
    char arg[512];
};

struct win {
    Window win;
    int w, h;
    int mapped;
    struct hit hits[MAX_HITS];
    int nhits;
};

struct icon {
    char name[96];
    cairo_surface_t *surface;
    struct icon *next;
};

struct app_entry {
    char name[128];
    char exec[256];
    char icon[96];
    int terminal;
    char id[96];
    struct app_entry *next;
};

struct recent {
    char name[128];
    char uri[512];
    struct recent *next;
};

struct client_info {
    Window win;
    char title[192];
    char cls[128];
    int desktop;
};

struct shell {
    Display *dpy;
    Window root;
    int screen;
    int W, H;
    Cursor cursor, hand;

    struct win dock, panel, menu, ctx, toast, settings, desk;
    int menu_open, ctx_open, settings_open;

    struct desk_item desk_items[DESK_MAX];
    int desk_n, desk_sel, desk_drag, desk_dirty;
    int desk_dmg_x, desk_dmg_y, desk_dmg_w, desk_dmg_h;
    double desk_last_click;
    char desk_click_name[192];
    int desk_drag_dx, desk_drag_dy;
    char ctx_name[192];
    cairo_surface_t *wall_scaled;
    char wall_choice[16];
    struct timespec wall_mtime;
    int wall_cfg_valid;
    char query[96];
    int sel;

    char ctx_items[6][96];
    int ctx_actions[6];
    int ctx_n;
    int ctx_sel;
    Window ctx_target;

    char toast_text[256];
    double toast_until;

    int hot;
    int wheel;

    int n_clients;
    Window clients[64];
    struct client_info cinfo[64];
    Window active;
    int ndesks, cdesk;
    int net_up;
    int battery;
    int audio;
    int updates;

    struct icon *icons;
    struct app_entry *apps;
    struct recent *recents;

    double last_tick;
    double status_tick;
    unsigned dirty;
    int running_since;
};

static struct shell sh;

/* --- X errors and child processes ---------------------------------------- */

/* A client window can disappear between the _NET_CLIENT_LIST update and the
 * property query. Xlib exits on BadWindow by default: ignore transient errors
 * so a closing application cannot terminate the desktop shell. */
static int x_error_handler(Display *dpy, XErrorEvent *ev)
{
    (void)dpy;
    if (ev->error_code != BadWindow && ev->error_code != BadDrawable &&
        ev->error_code != BadMatch && ev->error_code != BadPixmap)
        fprintf(stderr, "dino-shell: X error %d, request %d, resource 0x%lx\n",
                ev->error_code, ev->request_code, ev->resourceid);
    return 0;
}

static void reap_children(int sig)
{
    (void)sig;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

static double now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* --- text ----------------------------------------------------------------- */

/* Font descriptions are reused: painting no longer allocates a new one for
 * every label of every repaint. */
struct font_cache {
    double size;
    int weight;
    PangoFontDescription *fd;
};

static struct font_cache fonts[64];
static int n_fonts;

static PangoFontDescription *font_desc(double size, int weight)
{
    for (int i = 0; i < n_fonts; i++)
        if (fonts[i].size == size && fonts[i].weight == weight)
            return fonts[i].fd;
    if (n_fonts < (int)(sizeof fonts / sizeof fonts[0])) {
        PangoFontDescription *fd = pango_font_description_new();

        pango_font_description_set_family(fd, "DejaVu Sans");
        pango_font_description_set_absolute_size(fd, size * PANGO_SCALE);
        pango_font_description_set_weight(fd, weight);
        fonts[n_fonts].size = size;
        fonts[n_fonts].weight = weight;
        fonts[n_fonts].fd = fd;
        n_fonts++;
        return fd;
    }
    return fonts[0].fd;
}

static void draw_text(cairo_t *cr, double size, int weight, double spacing,
                      struct rgba color, double x, double y, double w, int align,
                      const char *text)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = font_desc(size, weight);
    PangoAttrList *attrs = NULL;

    pango_layout_set_font_description(layout, fd);
    if (spacing != 0) {
        attrs = pango_attr_list_new();
        pango_attr_list_insert(
            attrs,
            pango_attr_letter_spacing_new((int)(spacing * PANGO_SCALE)));
        pango_layout_set_attributes(layout, attrs);
    }
    pango_layout_set_width(layout, (int)(w * PANGO_SCALE));
    pango_layout_set_alignment(layout, align == 1   ? PANGO_ALIGN_CENTER
                                       : align == 2 ? PANGO_ALIGN_RIGHT
                                                    : PANGO_ALIGN_LEFT);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_text(layout, text, -1);
    set_color(cr, color);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);

    if (attrs)
        pango_attr_list_unref(attrs);
    g_object_unref(layout);
}

/* --- icons ---------------------------------------------------------------- */

static cairo_surface_t *load_png(const char *path)
{
    cairo_surface_t *s = cairo_image_surface_create_from_png(path);

    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        return NULL;
    }
    return s;
}

static cairo_surface_t *icon_get(const char *name)
{
    struct icon *i;
    char path[512];
    const char *dirs[] = { ICON_DIR, "/usr/share/pixmaps",
                           "/usr/share/icons/hicolor/48x48/apps",
                           "/usr/share/icons/Dino/scalable/apps" };

    if (!name || !name[0])
        return NULL;
    for (i = sh.icons; i; i = i->next)
        if (!strcmp(i->name, name))
            return i->surface;

    i = calloc(1, sizeof *i);
    copy_str(i->name, sizeof i->name, name);
    for (int d = 0; d < 4 && !i->surface; d++) {
        snprintf(path, sizeof path, "%s/%s.png", dirs[d], name);
        i->surface = load_png(path);
    }
    i->next = sh.icons;
    sh.icons = i;
    return i->surface;
}

static void draw_icon(cairo_t *cr, const char *name, double x, double y,
                      double size, struct rgba tint)
{
    cairo_surface_t *s = icon_get(name);

    if (s) {
        int iw = cairo_image_surface_get_width(s);
        int ih = cairo_image_surface_get_height(s);
        double sc = size / (double)(iw > ih ? iw : ih);

        cairo_save(cr);
        cairo_translate(cr, x + (size - iw * sc) / 2, y + (size - ih * sc) / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, s, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_paint(cr);
        cairo_restore(cr);
        return;
    }

    rounded_rect(cr, x + 1, y + 1, size - 2, size - 2, size * 0.24);
    set_color(cr, tint);
    cairo_fill(cr);
    if (name && name[0]) {
        char letter[2] = { (char)toupper((unsigned char)name[0]), 0 };

        draw_text(cr, size * 0.45, PANGO_WEIGHT_BOLD, 0, col("#F4F1EA", 0.95), x,
                  y + size * 0.22, size, 1, letter);
    }
}

/* --- EWMH ----------------------------------------------------------------- */

/* Atoms are interned once: the old code asked the X server on every draw. */
static Atom atom_client_list, atom_active_window, atom_current_desktop;
static Atom atom_num_desktops, atom_type, atom_type_desktop, atom_type_dock;
static Atom atom_cm_close, atom_strut;

static void atoms_init(void)
{
    atom_client_list = XInternAtom(sh.dpy, "_NET_CLIENT_LIST", False);
    atom_active_window = XInternAtom(sh.dpy, "_NET_ACTIVE_WINDOW", False);
    atom_current_desktop = XInternAtom(sh.dpy, "_NET_CURRENT_DESKTOP", False);
    atom_num_desktops = XInternAtom(sh.dpy, "_NET_NUMBER_OF_DESKTOPS", False);
    atom_type = XInternAtom(sh.dpy, "_NET_WM_WINDOW_TYPE", False);
    atom_type_desktop = XInternAtom(sh.dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    atom_type_dock = XInternAtom(sh.dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    atom_cm_close = XInternAtom(sh.dpy, "_NET_CLOSE_WINDOW", False);
    atom_strut = XInternAtom(sh.dpy, "_NET_WM_STRUT_PARTIAL", False);
}

static void window_name(Window w, char *out, size_t len);
static int is_desktop_window(Window w);
static void window_class(Window w, char *out, size_t len);

/* refresh_clients - read the client list and cache name, class and type once.
 * Drawing never talks to the X server for another client again.
 * Returns 1 when something the shell shows has changed. */
static int refresh_clients(void)
{
    struct client_info old[64];
    int old_n = sh.n_clients, old_cdesk = sh.cdesk, old_ndesks = sh.ndesks;
    Window old_active = sh.active;
    Atom type;
    int format;
    unsigned long n = 0, after = 0;
    unsigned char *data = NULL;

    memcpy(old, sh.cinfo, sizeof old);

    sh.n_clients = 0;
    if (XGetWindowProperty(sh.dpy, sh.root, atom_client_list, 0, 64, False,
                           XA_WINDOW, &type, &format, &n, &after,
                           &data) == Success &&
        data) {
        sh.n_clients = (int)n;
        if (sh.n_clients > 64)
            sh.n_clients = 64;
        memcpy(sh.clients, data, sizeof(Window) * (size_t)sh.n_clients);
        XFree(data);
    }

    sh.active = 0;
    data = NULL;
    if (XGetWindowProperty(sh.dpy, sh.root, atom_active_window, 0, 1, False,
                           XA_WINDOW, &type, &format, &n, &after,
                           &data) == Success &&
        data) {
        if (n >= 1)
            memcpy(&sh.active, data, sizeof(Window));
        XFree(data);
    }

    sh.cdesk = 0;
    data = NULL;
    if (XGetWindowProperty(sh.dpy, sh.root, atom_current_desktop, 0, 1, False,
                           XA_CARDINAL, &type, &format, &n, &after,
                           &data) == Success &&
        data) {
        if (n >= 1)
            sh.cdesk = (int)*(unsigned long *)data;
        XFree(data);
    }

    sh.ndesks = 1;
    data = NULL;
    if (XGetWindowProperty(sh.dpy, sh.root, atom_num_desktops, 0, 1, False,
                           XA_CARDINAL, &type, &format, &n, &after,
                           &data) == Success &&
        data) {
        if (n >= 1)
            sh.ndesks = (int)*(unsigned long *)data;
        XFree(data);
    }
    if (sh.ndesks <= 0)
        sh.ndesks = 1;

    /* Reuse the cached title, class and type for windows already known. Only
     * a new window needs synchronous X queries. A closing window can vanish
     * during the query; the X error handler ignores that BadWindow. */
    for (int i = 0; i < sh.n_clients; i++) {
        Window w = sh.clients[i];
        struct client_info *ci = &sh.cinfo[i];
        int cached = -1;

        for (int j = 0; j < old_n; j++) {
            if (old[j].win == w) {
                cached = j;
                break;
            }
        }
        if (cached >= 0) {
            *ci = old[cached];
            ci->win = w;
            continue;
        }
        memset(ci, 0, sizeof *ci);
        ci->win = w;
        ci->desktop = is_desktop_window(w);
        window_name(w, ci->title, sizeof ci->title);
        if (!ci->desktop && strcmp(ci->title, "Desktop") != 0)
            window_class(w, ci->cls, sizeof ci->cls);
    }

    /* Keep the title of the active window current (tabs, editors). */
    if (sh.active) {
        for (int i = 0; i < sh.n_clients; i++) {
            if (sh.clients[i] == sh.active) {
                window_name(sh.active, sh.cinfo[i].title,
                            sizeof sh.cinfo[i].title);
                break;
            }
        }
    }

    if (sh.n_clients != old_n || sh.active != old_active ||
        sh.cdesk != old_cdesk || sh.ndesks != old_ndesks)
        return 1;
    for (int i = 0; i < sh.n_clients; i++) {
        if (sh.cinfo[i].win != old[i].win ||
            sh.cinfo[i].desktop != old[i].desktop ||
            strcmp(sh.cinfo[i].title, old[i].title) != 0 ||
            strcmp(sh.cinfo[i].cls, old[i].cls) != 0)
            return 1;
    }
    return 0;
}

static void window_name(Window w, char *out, size_t len)
{
    char *name = NULL;

    out[0] = '\0';
    if (XFetchName(sh.dpy, w, &name) && name) {
        copy_str(out, len, name);
        XFree(name);
        return;
    }
    {
        XTextProperty tp;

        if (XGetWMName(sh.dpy, w, &tp) && tp.value) {
            copy_str(out, len, (char *)tp.value);
            XFree(tp.value);
        }
    }
}

/* is_desktop_window - the pcmanfm background or a dock: not an app. */
static int is_desktop_window(Window w)
{
    Atom type;
    int format, found = 0;
    unsigned long n = 0, after = 0;
    unsigned char *data = NULL;

    if (XGetWindowProperty(sh.dpy, w, atom_type, 0, 8, False, XA_ATOM, &type,
                           &format, &n, &after, &data) != Success || !data)
        return 0;
    {
        Atom *atoms = (Atom *)data;

        for (unsigned long i = 0; i < n; i++)
            if (atoms[i] == atom_type_desktop || atoms[i] == atom_type_dock)
                found = 1;
    }
    XFree(data);
    return found;
}

static void window_class(Window w, char *out, size_t len)
{
    XClassHint hint;

    out[0] = '\0';
    if (XGetClassHint(sh.dpy, w, &hint)) {
        copy_str(out, len, hint.res_class ? hint.res_class : "");
        if (hint.res_name)
            XFree(hint.res_name);
        if (hint.res_class)
            XFree(hint.res_class);
    }
}

static void activate_window(Window w)
{
    XEvent ev;

    memset(&ev, 0, sizeof ev);
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = atom_active_window;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2;
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(sh.dpy, sh.root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XRaiseWindow(sh.dpy, w);
    XFlush(sh.dpy);
}

static void close_window(Window w)
{
    XEvent ev;

    memset(&ev, 0, sizeof ev);
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = atom_cm_close;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = CurrentTime;
    ev.xclient.data.l[1] = 2;
    XSendEvent(sh.dpy, sh.root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(sh.dpy);
}

static void switch_desktop(int n)
{
    XEvent ev;

    if (n < 0 || n >= sh.ndesks)
        return;
    memset(&ev, 0, sizeof ev);
    ev.xclient.type = ClientMessage;
    ev.xclient.window = sh.root;
    ev.xclient.message_type = atom_current_desktop;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = (long)n;
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(sh.dpy, sh.root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(sh.dpy);
}

/* --- status --------------------------------------------------------------- */

static void refresh_status(void)
{
    char *buf;
    struct stat st;

    sh.net_up = 0;
    buf = read_file("/proc/net/route");
    if (buf) {
        char *p = buf;

        while (*p) {
            char *end = strchr(p, '\n');
            char iface[32] = "";
            unsigned long dest = 1, gateway = 0;

            if (end)
                *end = '\0';
            if (sscanf(p, "%31s %lx %lx", iface, &dest, &gateway) == 3 &&
                dest == 0 && gateway != 0 && strcmp(iface, "lo") != 0)
                sh.net_up = 1;
            p = end ? end + 1 : p + strlen(p);
        }
        free(buf);
    }

    sh.battery = -1;
    {
        DIR *d = opendir("/sys/class/power_supply");

        if (d) {
            struct dirent *e;

            while ((e = readdir(d))) {
                char path[256];
                char *cap;

                if (strncmp(e->d_name, "BAT", 3) != 0)
                    continue;
                snprintf(path, sizeof path, "/sys/class/power_supply/%s/capacity",
                         e->d_name);
                cap = read_file(path);
                if (cap) {
                    sh.battery = atoi(cap);
                    free(cap);
                    break;
                }
            }
            closedir(d);
        }
    }

    sh.audio = -1;
    if (access("/proc/asound/cards", F_OK) == 0) {
        FILE *p = popen("amixer get Master 2>/dev/null", "r");

        if (p) {
            char line[256];
            int vol = -1, muted = 0;

            while (fgets(line, sizeof line, p)) {
                char *br = strstr(line, "[");

                if (br && strstr(br, "%]") && vol < 0)
                    vol = atoi(br + 1);
                if (strstr(line, "[off]"))
                    muted = 1;
            }
            pclose(p);
            if (vol >= 0)
                sh.audio = muted ? 0 : vol;
        }
    }

    sh.updates = stat("/run/dino-updates", &st) == 0 ? 1 : 0;
}

/* --- apps and recent files ------------------------------------------------ */

static void apps_add(const char *path)
{
    char *data = read_file(path);
    char name[128] = "", exec[256] = "", icon[96] = "", nodisplay[16] = "";
    char terminal[16] = "";
    struct app_entry *e;

    if (!data)
        return;
    for (char *line = strtok(data, "\n"); line; line = strtok(NULL, "\n")) {
        if (!strncmp(line, "Name=", 5) && !name[0])
            copy_str(name, sizeof name, line + 5);
        else if (!strncmp(line, "Exec=", 5) && !exec[0])
            copy_str(exec, sizeof exec, line + 5);
        else if (!strncmp(line, "Icon=", 5) && !icon[0])
            copy_str(icon, sizeof icon, line + 5);
        else if (!strncmp(line, "NoDisplay=", 10))
            copy_str(nodisplay, sizeof nodisplay, line + 10);
        else if (!strncmp(line, "Terminal=", 9))
            copy_str(terminal, sizeof terminal, line + 9);
    }
    free(data);

    if (!name[0] || !exec[0] || !strcmp(nodisplay, "true"))
        return;

    e = calloc(1, sizeof *e);
    copy_str(e->name, sizeof e->name, name);
    copy_str(e->exec, sizeof e->exec, exec);
    copy_str(e->icon, sizeof e->icon, icon);
    e->terminal = !strcmp(terminal, "true");
    {
        const char *base = strrchr(path, '/');

        copy_str(e->id, sizeof e->id, base ? base + 1 : path);
    }
    e->next = sh.apps;
    sh.apps = e;
}

static int app_cmp(const void *a, const void *b)
{
    const struct app_entry *x = *(const struct app_entry *const *)a;
    const struct app_entry *y = *(const struct app_entry *const *)b;

    return strcasecmp(x->name, y->name);
}

static void apps_load(void)
{
    DIR *d = opendir(APPS_DIR);
    struct dirent *e;
    struct app_entry *list[256];
    int n = 0;

    if (!d)
        return;
    while ((e = readdir(d)) && n < 256) {
        char path[512];
        size_t l = strlen(e->d_name);

        if (l < 9 || strcmp(e->d_name + l - 8, ".desktop") != 0)
            continue;
        snprintf(path, sizeof path, "%s/%s", APPS_DIR, e->d_name);
        apps_add(path);
    }
    closedir(d);

    for (struct app_entry *a = sh.apps; a && n < 256; a = a->next)
        list[n++] = a;
    qsort(list, (size_t)n, sizeof list[0], app_cmp);

    sh.apps = NULL;
    for (int i = n - 1; i >= 0; i--) {
        list[i]->next = sh.apps;
        sh.apps = list[i];
    }
}

static int recent_count(void)
{
    int n = 0;

    for (struct recent *r = sh.recents; r; r = r->next)
        n++;
    return n;
}

static void recents_load(void)
{
    const char *home = getenv("HOME");
    char path[512], *data;

    if (!home)
        return;
    snprintf(path, sizeof path, "%s/.local/share/recently-used.xbel", home);
    data = read_file(path);
    if (!data)
        return;

    for (char *p = strstr(data, "<bookmark"); p && recent_count() < 6;
         p = strstr(p + 1, "<bookmark")) {
        char *href = strstr(p, "href=\"");
        char *end, *decoded;
        const char *base;
        struct recent *r;

        if (!href)
            break;
        href += 6;
        end = strchr(href, '"');
        if (!end)
            continue;
        if (strncmp(href, "file://", 7) != 0)
            continue;
        r = calloc(1, sizeof *r);
        copy_str(r->uri, sizeof r->uri, href);
        decoded = r->uri + 7;
        base = strrchr(decoded, '/');
        copy_str(r->name, sizeof r->name, base ? base + 1 : decoded);
        r->next = sh.recents;
        sh.recents = r;
    }
    free(data);
}

/* --- launching ------------------------------------------------------------ */

static void launch(const char *command)
{
    pid_t pid;

    if (!command || !command[0])
        return;
    pid = fork();
    if (pid == 0) {
        setsid();
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
}

static void strip_placeholders(char *s)
{
    char out[512];
    size_t o = 0;

    for (const char *p = s; *p && o + 1 < sizeof out; p++) {
        if (*p == '%' && p[1]) {
            char c = p[1];

            if (strchr("fFuUdDnNickvm", c)) {
                p++;
                while (*p == ' ')
                    p++;
                continue;
            }
        }
        out[o++] = *p;
    }
    out[o] = '\0';
    copy_str(s, 512, out);
}

static void launch_app(const char *name)
{
    for (struct app_entry *a = sh.apps; a; a = a->next) {
        if (!strcmp(a->name, name) || !strcmp(a->id, name)) {
            char cmd[512];

            copy_str(cmd, sizeof cmd, a->exec);
            strip_placeholders(cmd);
            launch(cmd);
            return;
        }
    }
}

static void show_settings(void);
static void hide_settings(void);
static void show_toast(void);

static void toast(const char *text)
{
    copy_str(sh.toast_text, sizeof sh.toast_text, text);
    sh.toast_until = now_ms() + 3800;
    show_toast();
}

static void power_action(int which)
{
    pid_t pid = fork();

    if (pid != 0) {
        sh.menu_open = 0;
        sh.ctx_open = 0;
        return;
    }
    if (which == 0)
        execl("/sbin/poweroff", "poweroff", "-f", (char *)NULL);
    else if (which == 1)
        execl("/sbin/reboot", "reboot", "-f", (char *)NULL);
    _exit(0);
}

/* --- dock ----------------------------------------------------------------- */

struct dock_item {
    int id;
    const char *icon;
    const char *name;
};

static const struct dock_item dock_items[] = {
    { ID_MENU, "dinolinux", "Menu" },
    { ID_FILES, "folder", "Files" },
    { ID_BROWSER, "web-browser", "Browser" },
    { ID_TERMINAL, "utilities-terminal", "Terminal" },
    { ID_SETTINGS, "preferences-system", "Settings" },
    { ID_POWER, "system-shutdown", "Power" }
};

static void hit_add(struct win *w, struct rect r, int id, const char *arg)
{
    if (w->nhits >= MAX_HITS)
        return;
    w->hits[w->nhits].r = r;
    w->hits[w->nhits].id = id;
    copy_str(w->hits[w->nhits].arg, sizeof w->hits[w->nhits].arg, arg);
    w->nhits++;
}

static int hit_find(struct win *w, int x, int y)
{
    for (int i = w->nhits - 1; i >= 0; i--)
        if (x >= w->hits[i].r.x && x < w->hits[i].r.x + w->hits[i].r.w &&
            y >= w->hits[i].r.y && y < w->hits[i].r.y + w->hits[i].r.h)
            return i;
    return -1;
}

/* running_client - a client window with that class, or 0. */
static Window running_client(const char *cls)
{
    for (int i = 0; i < sh.n_clients; i++) {
        if (sh.cinfo[i].desktop || !sh.cinfo[i].cls[0])
            continue;
        if (!strcasecmp(sh.cinfo[i].cls, cls))
            return sh.clients[i];
    }
    return 0;
}

static void draw_dock(cairo_t *cr)
{
    int pinned = (int)(sizeof dock_items / sizeof dock_items[0]);
    Window running_win[8];
    int running_idx[8];
    int nr = 0;
    double h, y;
    struct rect r;

    /* Running applications: not the pinned ones. */
    for (int i = 0; i < sh.n_clients && nr < 4; i++) {
        const char *wc = sh.cinfo[i].cls;

        if (!wc[0] || sh.cinfo[i].desktop)
            continue;
        if (running_client(wc) != sh.clients[i])
            continue;
        if (!strcasecmp(wc, "pcmanfm") || !strcasecmp(wc, "XTerm") ||
            !strcasecmp(wc, "Mousepad") || !strcasecmp(wc, "Gpicview") ||
            !strcasecmp(wc, "dino-browser"))
            continue; /* already in the dock or not an application */
        running_win[nr] = sh.clients[i];
        running_idx[nr] = i;
        nr++;
    }

    h = 12 + pinned * (ITEM + ITEM_GAP) + (nr ? 10 + nr * (ITEM + ITEM_GAP) : 0) + 14;
    y = (sh.H - PANEL_H - h) / 2;
    if (y < 8)
        y = 8;

    /* The dock window is opaque: paint the whole column like the panel, so
     * no black area shows around the icons. */
    set_color(cr, col("#0E1319", 0.95));
    cairo_rectangle(cr, 0, 0, sh.dock.w, sh.dock.h);
    cairo_fill(cr);
    set_color(cr, col("#2A323D", 0.9));
    cairo_rectangle(cr, sh.dock.w - 1, 0, 1, sh.dock.h);
    cairo_fill(cr);

    rounded_rect(cr, 0, y, DOCK_W - 6, h, 16);
    set_color(cr, col("#0B0F14", 0.88));
    cairo_fill_preserve(cr);
    set_color(cr, col("#2A323D", 0.95));
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    set_color(cr, col("#E8A33D", 0.10));
    rounded_rect(cr, 6, y + 12, 2, h - 24, 1);
    cairo_fill(cr);

    for (int i = 0; i < pinned; i++) {
        Window w = 0;
        int active = 0;

        if (dock_items[i].id == ID_FILES)
            w = running_client("pcmanfm");
        else if (dock_items[i].id == ID_BROWSER)
            w = running_client("dino-browser");
        else if (dock_items[i].id == ID_TERMINAL)
            w = running_client("XTerm");
        if (w && w == sh.active)
            active = 1;

        r = (struct rect){ 7, y + 6 + i * (ITEM + ITEM_GAP), ITEM, ITEM };
        if (sh.hot == dock_items[i].id) {
            rounded_rect(cr, r.x - 2, r.y - 2, r.w + 4, r.h + 4, 13);
            set_color(cr, col("#F4F1EA", 0.10));
            cairo_fill(cr);
        }
        if (active) {
            set_color(cr, col("#E8A33D", 0.95));
            rounded_rect(cr, 1, r.y + 10, 3, r.h - 20, 1.5);
            cairo_fill(cr);
        } else if (w) {
            set_color(cr, col("#2F6E6E", 0.95));
            cairo_arc(cr, 4, r.y + r.h / 2, 2, 0, 2 * M_PI);
            cairo_fill(cr);
        }
        draw_icon(cr, dock_items[i].icon, r.x + 5, r.y + 5, r.w - 10,
                  col("#1B222C", 1));
        hit_add(&sh.dock, r, dock_items[i].id, dock_items[i].name);
    }

    if (nr) {
        y += pinned * (ITEM + ITEM_GAP) + 8;
        set_color(cr, col("#2A323D", 0.9));
        rounded_rect(cr, 14, y, DOCK_W - 34, 1, 0.5);
        cairo_fill(cr);
        y += 8;

        for (int i = 0; i < nr; i++) {
            char title[128], cls[128];

            copy_str(title, sizeof title, sh.cinfo[running_idx[i]].title);
            copy_str(cls, sizeof cls, sh.cinfo[running_idx[i]].cls);
            r = (struct rect){ 7, y + i * (ITEM + ITEM_GAP), ITEM, ITEM };
            if (sh.hot == ID_RUNNING + i) {
                rounded_rect(cr, r.x - 2, r.y - 2, r.w + 4, r.h + 4, 13);
                set_color(cr, col("#F4F1EA", 0.10));
                cairo_fill(cr);
            }
            if (running_win[i] == sh.active) {
                set_color(cr, col("#E8A33D", 0.95));
                rounded_rect(cr, 1, r.y + 10, 3, r.h - 20, 1.5);
                cairo_fill(cr);
            }
            draw_icon(cr, cls, r.x + 5, r.y + 5, r.w - 10, col("#1B222C", 1));
            hit_add(&sh.dock, r, ID_RUNNING + i, title);
            sh.dock.hits[sh.dock.nhits - 1].arg[0] = '\0';
            snprintf(sh.dock.hits[sh.dock.nhits - 1].arg,
                     sizeof sh.dock.hits[0].arg, "%lu",
                     (unsigned long)running_win[i]);
        }
    }
}

/* --- panel ---------------------------------------------------------------- */

/* Small status glyphs, drawn here: the Dino icon set has no status
 * symbols, and the shell must not depend on the host pixmaps. */
static void glyph_network(cairo_t *cr, double x, double y, struct rgba c)
{
    set_color(cr, c);
    cairo_set_line_width(cr, 1.6);
    for (int i = 0; i < 3; i++) {
        double h = 4 + i * 4;

        rounded_rect(cr, x + 1 + i * 5.5, y + 14 - h, 3.4, h, 1.4);
        cairo_fill(cr);
    }
    cairo_arc(cr, x + 9.5, y + 15.5, 1.6, 0, 2 * M_PI);
    cairo_fill(cr);
}

static void glyph_audio(cairo_t *cr, double x, double y, struct rgba c)
{
    set_color(cr, c);
    cairo_move_to(cr, x + 2, y + 7);
    cairo_line_to(cr, x + 5.5, y + 7);
    cairo_line_to(cr, x + 9.5, y + 3.5);
    cairo_line_to(cr, x + 9.5, y + 15.5);
    cairo_line_to(cr, x + 5.5, y + 12);
    cairo_line_to(cr, x + 2, y + 12);
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_set_line_width(cr, 1.4);
    cairo_arc(cr, x + 10, y + 9.5, 3.2, -0.9, 0.9);
    cairo_stroke(cr);
    cairo_arc(cr, x + 10, y + 9.5, 5.4, -0.9, 0.9);
    cairo_stroke(cr);
}

static void glyph_battery(cairo_t *cr, double x, double y, int level,
                          struct rgba c)
{
    double fill = (18.0 * (level < 0 ? 0 : level)) / 100.0;

    set_color(cr, c);
    cairo_set_line_width(cr, 1.3);
    rounded_rect(cr, x + 1, y + 4, 16, 11, 2.5);
    cairo_stroke(cr);
    rounded_rect(cr, x + 17.5, y + 7.5, 2.2, 4, 1);
    cairo_fill(cr);
    if (fill > 0.6) {
        rounded_rect(cr, x + 3, y + 6, fill, 7, 1.4);
        cairo_fill(cr);
    }
}

static void draw_panel(cairo_t *cr)
{
    double y = 0;
    double x = 8;
    double pw = sh.W - DOCK_W;
    char clock[16], date[16];
    time_t t = time(NULL);
    struct tm tm;

    set_color(cr, col("#0E1319", 0.95));
    cairo_rectangle(cr, 0, 0, pw, PANEL_H);
    cairo_fill(cr);
    {
        cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, pw, 0);

        cairo_pattern_add_color_stop_rgba(g, 0, 0.91, 0.64, 0.24, 0.0);
        cairo_pattern_add_color_stop_rgba(g, 0.5, 0.91, 0.64, 0.24, 0.5);
        cairo_pattern_add_color_stop_rgba(g, 1, 0.91, 0.64, 0.24, 0.0);
        cairo_set_source(cr, g);
        cairo_rectangle(cr, 0, 0, pw, 1);
        cairo_fill(cr);
        cairo_pattern_destroy(g);
    }

    for (int i = 0; i < sh.ndesks && i < 8 && sh.ndesks > 1; i++) {
        rounded_rect(cr, x, y + 8, 26, 18, 9);
        set_color(cr, i == sh.cdesk ? col("#E8A33D", 0.95)
                                    : col("#F4F1EA", 0.07));
        cairo_fill(cr);
        {
            char s[8];

            snprintf(s, sizeof s, "%d", i + 1);
            draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 0.2,
                      i == sh.cdesk ? col("#161B22", 1)
                                    : col("#D7DCE4", 0.75),
                      x, y + 4, 26, 1, s);
        }
        hit_add(&sh.panel, (struct rect){ x, y + 8, 26, 18 }, ID_DESK, "");
        snprintf(sh.panel.hits[sh.panel.nhits - 1].arg,
                 sizeof sh.panel.hits[0].arg, "%d", i);
        x += 30;
    }
    if (sh.ndesks > 1)
        x += 10;

    for (int i = 0; i < sh.n_clients && x + 152 < pw - 300; i++) {
        char title[192], cls[128];
        struct rect r = { x, y + 5, 148, 24 };
        int active = sh.clients[i] == sh.active;

        if (sh.cinfo[i].desktop)
            continue;
        copy_str(title, sizeof title, sh.cinfo[i].title);
        copy_str(cls, sizeof cls, sh.cinfo[i].cls);
        if (!title[0])
            copy_str(title, sizeof title, cls[0] ? cls : "Window");
        rounded_rect(cr, r.x, r.y, r.w, r.h, 8);
        set_color(cr, active ? col("#F4F1EA", 0.14) : col("#F4F1EA", 0.05));
        cairo_fill(cr);
        draw_icon(cr, cls[0] ? cls : "package-x-generic", r.x + 5, r.y + 4, 16,
                  col("#1B222C", 1));
        draw_text(cr, 10, active ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL, 0.2,
                  active ? col("#F4F1EA", 1) : col("#D7DCE4", 0.86), r.x + 26,
                  r.y + 4, r.w - 32, 0, title);
        hit_add(&sh.panel, r, ID_TASK, "");
        snprintf(sh.panel.hits[sh.panel.nhits - 1].arg,
                 sizeof sh.panel.hits[0].arg, "%lu",
                 (unsigned long)sh.clients[i]);
        x += 152;
    }

    /* Clock at the right. */
    localtime_r(&t, &tm);
    snprintf(clock, sizeof clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
    snprintf(date, sizeof date, "%02d.%02d", tm.tm_mday, tm.tm_mon + 1);
    draw_text(cr, 13, PANGO_WEIGHT_NORMAL, 0.4, col("#F4F1EA", 0.96),
              pw - 70, y + 6, 58, 2, clock);
    draw_text(cr, 9, PANGO_WEIGHT_NORMAL, 0.3, col("#98A2B0", 0.9), pw - 70,
              y + 21, 58, 2, date);
    hit_add(&sh.panel, (struct rect){ pw - 76, y + 4, 68, 26 }, ID_CLOCK, "");

    {
        double sx = pw - 106;

        if (sh.battery >= 0) {
            char s[8];

            glyph_battery(cr, sx, y + 5, sh.battery, col("#D7DCE4", 0.9));
            snprintf(s, sizeof s, "%d%%", sh.battery);
            draw_text(cr, 8.5, PANGO_WEIGHT_NORMAL, 0.2, col("#D7DCE4", 0.9),
                      sx - 26, y + 12, 24, 2, s);
            hit_add(&sh.panel, (struct rect){ sx, y + 6, 20, 22 }, ID_BATTERY,
                    s);
            sx -= 54;
        }
        glyph_audio(cr, sx, y + 8, col("#D7DCE4", sh.audio == 0 ? 0.35 : 0.85));
        hit_add(&sh.panel, (struct rect){ sx, y + 6, 20, 22 }, ID_AUDIO, "");
        sx -= 34;
        glyph_network(cr, sx, y + 5,
                      col("#2F6E6E", sh.net_up ? 1 : 0.35));
        hit_add(&sh.panel, (struct rect){ sx, y + 6, 20, 22 }, ID_NETWORK, "");
        sx -= 34;
        draw_icon(cr, "system-software-update", sx, y + 8, 18,
                  sh.updates ? col("#E8A33D", 1) : col("#D7DCE4", 0.55));
        hit_add(&sh.panel, (struct rect){ sx, y + 6, 20, 22 }, ID_UPDATES, "");
    }
}

/* --- menu ----------------------------------------------------------------- */

static int menu_empty(void);

static int is_match(const char *name, const char *q)
{
    char a[128], b[96];

    copy_str(a, sizeof a, name);
    copy_str(b, sizeof b, q);
    for (char *p = a; *p; p++)
        *p = (char)tolower((unsigned char)*p);
    for (char *p = b; *p; p++)
        *p = (char)tolower((unsigned char)*p);
    return strstr(a, b) != NULL;
}

static void draw_menu(cairo_t *cr)
{
    double w = sh.menu.w, h = sh.menu.h;
    double y = 104, row = 30;
    int shown = 0, idx = 0;
    int max_rows = (int)((h - 214) / row);

    rounded_rect(cr, 10, 10, w - 20, h - 20, 14);
    set_color(cr, col("#0B0F14", 0.97));
    cairo_fill_preserve(cr);
    set_color(cr, col("#2A323D", 1));
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 2.2, col("#E8A33D", 0.95), 24, 22,
              w - 48, 0, "DINOLINUX");

    rounded_rect(cr, 22, 38, w - 44, 34, 10);
    set_color(cr, col("#161B22", 0.95));
    cairo_fill_preserve(cr);
    set_color(cr, col("#E8A33D", 0.85));
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);
    draw_text(cr, 12, PANGO_WEIGHT_NORMAL, 0.2,
              sh.query[0] ? col("#F4F1EA", 0.95) : col("#98A2B0", 0.8), 34, 47,
              w - 70, 0, sh.query[0] ? sh.query : text_search);

    draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 1.6, col("#98A2B0", 0.9), 24, y - 20,
              w - 48, 0, text_applications);

    for (struct app_entry *a = sh.apps; a && shown < max_rows; a = a->next) {
        if (sh.query[0] && !is_match(a->name, sh.query))
            continue;
        if (!sh.query[0] && shown > max_rows - 4)
            break;
        if (idx == sh.sel) {
            rounded_rect(cr, 18, y - 4, w - 36, row - 2, 7);
            set_color(cr, col("#F4F1EA", 0.10));
            cairo_fill(cr);
        }
        draw_icon(cr, a->icon[0] ? a->icon : "package-x-generic", 26, y, 20,
                  col("#1B222C", 1));
        draw_text(cr, 11.5, PANGO_WEIGHT_NORMAL, 0.2, col("#F4F1EA", 0.96), 54,
                  y + 3, w - 110, 0, a->name);
        hit_add(&sh.menu, (struct rect){ 18, y - 4, w - 36, row - 2 }, ID_APP,
                a->name);
        y += row;
        shown++;
        idx++;
    }

    if (!sh.query[0] && sh.recents) {
        y += 8;
        draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 1.6, col("#98A2B0", 0.9), 24,
                  y - 10, w - 48, 0, text_recent);
        y += 8;
        for (struct recent *r = sh.recents; r && y < h - 110; r = r->next) {
            draw_text(cr, 11, PANGO_WEIGHT_NORMAL, 0.2, col("#D7DCE4", 0.9), 26,
                      y, w - 52, 0, r->name);
            hit_add(&sh.menu, (struct rect){ 18, y - 4, w - 36, 24 }, ID_RECENT,
                    r->uri);
            y += 24;
        }
    } else if (menu_empty()) {
        draw_text(cr, 11.5, PANGO_WEIGHT_NORMAL, 0.2, col("#98A2B0", 0.9), 26,
                  y + 4, w - 52, 0, text_no_results);
    }

    {
        double fy = h - 52;

        set_color(cr, col("#2A323D", 0.9));
        cairo_rectangle(cr, 20, fy - 10, w - 40, 1);
        cairo_fill(cr);
        draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.2, col("#D7DCE4", 0.92), 24,
                  fy, 120, 0, text_settings);
        hit_add(&sh.menu, (struct rect){ 18, fy - 8, 120, 30 }, ID_SETTINGS_F,
                "");
        draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.2, col("#D7DCE4", 0.92), 150,
                  fy, 100, 0, text_updates);
        hit_add(&sh.menu, (struct rect){ 144, fy - 8, 100, 30 }, ID_UPDATES_F,
                "");
        draw_text(cr, 10.5, PANGO_WEIGHT_BOLD, 0.2, col("#E8A33D", 1),
                  w - 120, fy, 108, 2, text_power);
        hit_add(&sh.menu, (struct rect){ w - 126, fy - 8, 112, 30 }, ID_POWER_F,
                "");
    }
}

/* menu_empty - true when nothing matches the query. */
static int menu_empty(void)
{
    if (!sh.query[0])
        return 0;
    for (struct app_entry *a = sh.apps; a; a = a->next)
        if (is_match(a->name, sh.query))
            return 0;
    return 1;
}

/* --- context menu and toast ----------------------------------------------- */

static void draw_ctx(cairo_t *cr)
{
    double w = sh.ctx.w, h = 8 + sh.ctx_n * 36 + 8;

    rounded_rect(cr, 0, 0, w, h, 16);
    set_color(cr, col("#0B0F14", 0.97));
    cairo_fill_preserve(cr);
    set_color(cr, col("#2A323D", 1));
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    for (int i = 0; i < sh.ctx_n; i++) {
        double y = 8 + i * 36;
        int sel = i == sh.ctx_sel;

        if (sel) {
            /* Same look as the dock: glass pill and amber active bar. */
            rounded_rect(cr, 8, y, w - 16, 32, 10);
            set_color(cr, col("#F4F1EA", 0.10));
            cairo_fill(cr);
            rounded_rect(cr, 14, y + 8, 3, 16, 1.5);
            set_color(cr, col("#E8A33D", 0.95));
            cairo_fill(cr);
        }
        draw_text(cr, 11.5, sel ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL, 0.2,
                  sel ? col("#F4F1EA", 1) : col("#D7DCE4", 0.92), 26, y + 8,
                  w - 44, 0, sh.ctx_items[i]);
        hit_add(&sh.ctx, (struct rect){ 8, y, w - 16, 32 }, ID_CTX, "");
        sh.ctx.hits[sh.ctx.nhits - 1].arg[0] = (char)('0' + i);
        sh.ctx.hits[sh.ctx.nhits - 1].arg[1] = '\0';
    }
}

static void draw_toast(cairo_t *cr)
{
    double w = sh.toast.w, h = sh.toast.h;

    rounded_rect(cr, 0, 0, w, h, 10);
    set_color(cr, col("#161B22", 0.97));
    cairo_fill_preserve(cr);
    set_color(cr, col("#E8A33D", 0.8));
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);
    draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.2, col("#F4F1EA", 0.95), 12, 12,
              w - 24, 0, sh.toast_text);
}

/* --- desktop --------------------------------------------------------------- */

static const char *desk_dir(void)
{
    static char dir[512];
    const char *home = getenv("HOME");

    snprintf(dir, sizeof dir, "%s/Desktop", home ? home : ".");
    return dir;
}

static void desk_path(const char *name, char *out, size_t len)
{
    snprintf(out, len, "%s/%s", desk_dir(), name);
}

/* Track the damaged rectangle of the desktop. A window that closes or moves
 * exposes only a region, and an icon drag touches two cells: repainting just
 * that area avoids a full 1280x800 wallpaper paint on every event. */
static void desk_damage(int x, int y, int w, int h)
{
    int x1, y1, x2, y2;

    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > sh.W)
        w = sh.W - x;
    if (y + h > sh.H)
        h = sh.H - y;
    if (w <= 0 || h <= 0)
        return;
    if (sh.desk_dmg_w <= 0 || sh.desk_dmg_h <= 0) {
        sh.desk_dmg_x = x;
        sh.desk_dmg_y = y;
        sh.desk_dmg_w = w;
        sh.desk_dmg_h = h;
        return;
    }
    x1 = sh.desk_dmg_x < x ? sh.desk_dmg_x : x;
    y1 = sh.desk_dmg_y < y ? sh.desk_dmg_y : y;
    x2 = sh.desk_dmg_x + sh.desk_dmg_w > x + w
             ? sh.desk_dmg_x + sh.desk_dmg_w
             : x + w;
    y2 = sh.desk_dmg_y + sh.desk_dmg_h > y + h
             ? sh.desk_dmg_y + sh.desk_dmg_h
             : y + h;
    sh.desk_dmg_x = x1;
    sh.desk_dmg_y = y1;
    sh.desk_dmg_w = x2 - x1;
    sh.desk_dmg_h = y2 - y1;
}

static void desk_damage_all(void)
{
    sh.desk_dmg_x = 0;
    sh.desk_dmg_y = 0;
    sh.desk_dmg_w = sh.W;
    sh.desk_dmg_h = sh.H;
    sh.desk_dirty = 1;
}

static int item_cmp(const void *a, const void *b)
{
    const struct desk_item *x = a, *y = b;

    if (x->is_dir != y->is_dir)
        return y->is_dir - x->is_dir;
    return strcasecmp(x->name, y->name);
}

static void desk_load(void)
{
    struct desk_item old[DESK_MAX];
    int oldn = sh.desk_n;
    DIR *d;
    struct dirent *e;
    int slot;

    memcpy(old, sh.desk_items, sizeof old);
    sh.desk_n = 0;
    d = opendir(desk_dir());
    if (d) {
        while ((e = readdir(d)) && sh.desk_n < DESK_MAX) {
            char path[600];
            struct stat st;
            struct desk_item *it;

            if (e->d_name[0] == '.')
                continue;
            snprintf(path, sizeof path, "%s/%s", desk_dir(), e->d_name);
            if (stat(path, &st) != 0)
                continue;
            it = &sh.desk_items[sh.desk_n];
            memset(it, 0, sizeof *it);
            copy_str(it->name, sizeof it->name, e->d_name);
            it->is_dir = S_ISDIR(st.st_mode);
            sh.desk_n++;
        }
        closedir(d);
    }
    qsort(sh.desk_items, (size_t)sh.desk_n, sizeof sh.desk_items[0], item_cmp);

    slot = 0;
    for (int i = 0; i < sh.desk_n; i++) {
        int kept = 0;
        int rows = (sh.H - PANEL_H - 80) / DESK_CELL_H;

        if (rows < 1)
            rows = 1;
        for (int j = 0; j < oldn; j++) {
            if (!strcmp(old[j].name, sh.desk_items[i].name)) {
                sh.desk_items[i].x = old[j].x;
                sh.desk_items[i].y = old[j].y;
                kept = 1;
                break;
            }
        }
        if (!kept) {
            sh.desk_items[i].x = 68 + (slot / rows) * DESK_CELL_W;
            sh.desk_items[i].y = 24 + (slot % rows) * DESK_CELL_H;
        }
        slot++;
    }
    desk_damage_all();
}

static void desk_save(void)
{
    const char *home = getenv("HOME");
    char dir[512], cfg[600];
    FILE *f;

    if (!home)
        return;
    snprintf(dir, sizeof dir, "%s/.config/dino", home);
    mkdir(dir, 0755);
    snprintf(cfg, sizeof cfg, "%s/desktop.conf", dir);
    f = fopen(cfg, "w");
    if (!f)
        return;
    for (int i = 0; i < sh.desk_n; i++)
        fprintf(f, "%d %d %s\n", (int)sh.desk_items[i].x,
                (int)sh.desk_items[i].y, sh.desk_items[i].name);
    fclose(f);
}

static void desk_positions_load(void)
{
    const char *home = getenv("HOME");
    char cfg[600], *data;
    FILE *f;

    if (!home)
        return;
    snprintf(cfg, sizeof cfg, "%s/.config/dino/desktop.conf", home);
    f = fopen(cfg, "r");
    if (!f)
        return;
    data = calloc(1, 16384);
    if (!data) {
        fclose(f);
        return;
    }
    size_t got = fread(data, 1, 16383, f);
    data[got] = '\0';
    fclose(f);
    for (char *line = strtok(data, "\n"); line; line = strtok(NULL, "\n")) {
        double x, y;
        char name[192];

        if (sscanf(line, "%lf %lf %191[^\n]", &x, &y, name) != 3)
            continue;
        for (int i = 0; i < sh.desk_n; i++) {
            if (!strcmp(sh.desk_items[i].name, name)) {
                sh.desk_items[i].x = x;
                sh.desk_items[i].y = y;
                break;
            }
        }
    }
    free(data);
}

static void wall_reload(void)
{
    const char *home = getenv("HOME");
    char choice[16] = "dark", path[256];

    sh.wall_cfg_valid = 0;
    sh.wall_mtime.tv_sec = 0;
    sh.wall_mtime.tv_nsec = 0;
    if (home) {
        char cfg[600];
        struct stat st;
        FILE *f;

        snprintf(cfg, sizeof cfg, "%s/.config/dino/wallpaper", home);
        if (stat(cfg, &st) == 0) {
            sh.wall_cfg_valid = 1;
            sh.wall_mtime = st.st_mtim;
        }
        f = fopen(cfg, "r");
        if (f) {
            if (fgets(choice, sizeof choice, f))
                choice[strcspn(choice, "\r\n")] = '\0';
            fclose(f);
        }
    }
    if (strcmp(choice, "light") != 0)
        copy_str(choice, sizeof choice, "dark");
    copy_str(sh.wall_choice, sizeof sh.wall_choice, choice);
    snprintf(path, sizeof path, "/usr/share/dino/wallpaper/%s.png", choice);
    {
        cairo_surface_t *png = load_png(path);

        /* Scale once: a full-screen repaint must not resample the PNG. The
         * source is dropped at once; the scaled copy is all that is kept. */
        if (sh.wall_scaled)
            cairo_surface_destroy(sh.wall_scaled);
        sh.wall_scaled =
            cairo_image_surface_create(CAIRO_FORMAT_RGB24, sh.W, sh.H);
        {
            cairo_t *wc = cairo_create(sh.wall_scaled);

            if (png) {
                int iw = cairo_image_surface_get_width(png);
                int ih = cairo_image_surface_get_height(png);
                double sc = fmax(sh.W / (double)iw, sh.H / (double)ih);

                cairo_scale(wc, sc, sc);
                cairo_set_source_surface(wc, png, (sh.W - iw * sc) / 2 / sc,
                                         (sh.H - ih * sc) / 2 / sc);
                cairo_pattern_set_filter(cairo_get_source(wc),
                                         CAIRO_FILTER_BILINEAR);
                cairo_paint(wc);
            } else {
                set_color(wc, col("#0E1319", 1));
                cairo_paint(wc);
            }
            cairo_destroy(wc);
            cairo_surface_flush(sh.wall_scaled);
        }
        if (png)
            cairo_surface_destroy(png);
    }
    desk_damage_all();
}

/* wall_check - dino-wallpaper changes ~/.config/dino/wallpaper; the shell
 * must follow it without a restart. */
static void wall_check(void)
{
    const char *home = getenv("HOME");
    struct timespec mt = { 0, 0 };
    int valid = 0;

    if (home) {
        char cfg[600];
        struct stat st;

        snprintf(cfg, sizeof cfg, "%s/.config/dino/wallpaper", home);
        if (stat(cfg, &st) == 0) {
            valid = 1;
            mt = st.st_mtim;
        }
    }
    if (valid == sh.wall_cfg_valid &&
        (!valid || (mt.tv_sec == sh.wall_mtime.tv_sec &&
                    mt.tv_nsec == sh.wall_mtime.tv_nsec)))
        return;
    wall_reload();
}

static void wall_set(const char *choice)
{
    const char *home = getenv("HOME");

    if (home) {
        char dir[512], cfg[600];
        FILE *f;

        snprintf(dir, sizeof dir, "%s/.config/dino", home);
        mkdir(dir, 0755);
        snprintf(cfg, sizeof cfg, "%s/wallpaper", dir);
        f = fopen(cfg, "w");
        if (f) {
            fprintf(f, "%s\n", choice);
            fclose(f);
        }
    }
    wall_reload();
}

static void desk_open_item(const char *name)
{
    char path[600], cmd[1400];
    const char *ext;

    desk_path(name, path, sizeof path);
    ext = strrchr(name, '.');
    if (ext) {
        if (!strcasecmp(ext, ".png") || !strcasecmp(ext, ".jpg") ||
            !strcasecmp(ext, ".jpeg") || !strcasecmp(ext, ".gif") ||
            !strcasecmp(ext, ".bmp")) {
            snprintf(cmd, sizeof cmd, "gpicview '%s'", path);
            launch(cmd);
            return;
        }
        if (!strcasecmp(ext, ".txt") || !strcasecmp(ext, ".md") ||
            !strcasecmp(ext, ".conf") || !strcasecmp(ext, ".sh") ||
            !strcasecmp(ext, ".log")) {
            snprintf(cmd, sizeof cmd, "mousepad '%s'", path);
            launch(cmd);
            return;
        }
    }
    snprintf(cmd, sizeof cmd, "pcmanfm '%s'", path);
    launch(cmd);
}

static void desk_new_folder(void)
{
    char path[700];

    for (int n = 0; n < 100; n++) {
        if (n == 0)
            snprintf(path, sizeof path, "%s/%s", desk_dir(), text_new_folder);
        else
            snprintf(path, sizeof path, "%s/%s %d", desk_dir(), text_new_folder,
                     n + 1);
        if (mkdir(path, 0755) == 0 || errno != EEXIST)
            break;
    }
    desk_load();
}

static void desk_trash(const char *name)
{
    const char *home = getenv("HOME");
    char src[700], dst[900], dir[600];

    if (!home || !name[0])
        return;
    snprintf(dir, sizeof dir, "%s/.local/share/Trash/files", home);
    mkdir(dir, 0755);
    desk_path(name, src, sizeof src);
    snprintf(dst, sizeof dst, "%s/%s", dir, name);
    if (rename(src, dst) != 0) {
        char cmd[1600];

        snprintf(cmd, sizeof cmd, "mv '%s' '%s'", src, dst);
        launch(cmd);
    }
    desk_load();
}

static void desk_move_into(const char *name, const char *target)
{
    char src[700], dir[700], dst[900];

    desk_path(name, src, sizeof src);
    desk_path(target, dir, sizeof dir);
    snprintf(dst, sizeof dst, "%s/%s", dir, name);
    if (rename(src, dst) != 0) {
        char cmd[1700];

        snprintf(cmd, sizeof cmd, "mv '%s' '%s'", src, dst);
        launch(cmd);
    }
    desk_load();
}

static int desk_item_at(double x, double y, int skip)
{
    for (int i = 0; i < sh.desk_n; i++) {
        if (i == skip)
            continue;
        if (x >= sh.desk_items[i].x &&
            x < sh.desk_items[i].x + DESK_CELL_W &&
            y >= sh.desk_items[i].y &&
            y < sh.desk_items[i].y + DESK_CELL_H)
            return i;
    }
    return -1;
}

static void draw_desk(cairo_t *cr)
{
    if (sh.wall_scaled) {
        cairo_set_source_surface(cr, sh.wall_scaled, 0, 0);
        cairo_paint(cr);
    } else {
        set_color(cr, col("#0E1319", 1));
        cairo_paint(cr);
    }

    for (int i = 0; i < sh.desk_n; i++) {
        struct desk_item *it = &sh.desk_items[i];
        struct rect r = { it->x, it->y, DESK_CELL_W, DESK_CELL_H };
        double ix = it->x + (DESK_CELL_W - 44) / 2;

        if (i == sh.desk_sel) {
            rounded_rect(cr, r.x + 4, r.y + 2, r.w - 8, 74, 10);
            set_color(cr, col("#E8A33D", 0.16));
            cairo_fill_preserve(cr);
            set_color(cr, col("#E8A33D", 0.75));
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
        }
        if (it->is_dir) {
            draw_icon(cr, "folder", ix, it->y + 8, 44, col("#1B222C", 1));
        } else {
            rounded_rect(cr, ix + 4, it->y + 8, 34, 42, 4);
            set_color(cr, col("#F4F1EA", 0.92));
            cairo_fill(cr);
            set_color(cr, col("#161B22", 0.18));
            cairo_move_to(cr, ix + 25, it->y + 8);
            cairo_line_to(cr, ix + 38, it->y + 21);
            cairo_line_to(cr, ix + 25, it->y + 21);
            cairo_close_path(cr);
            cairo_fill(cr);
        }
        draw_text(cr, 9.5, PANGO_WEIGHT_NORMAL, 0.2, col("#F4F1EA", 0.94),
                  it->x + 4, it->y + 56, DESK_CELL_W - 8, 1, it->name);
        hit_add(&sh.desk, r, ID_DESK_ICON, it->name);
    }
}

/* --- settings ------------------------------------------------------------- */

/* The live image has no settings application: the shell shows the few
 * choices it can apply itself (wallpaper) and the identity of the system. */
static void draw_settings(cairo_t *cr)
{
    double w = sh.settings.w, h = sh.settings.h;
    double y = 92;
    char line[192], version[96] = "2026.12";
    struct utsname un;
    char *osr;

    rounded_rect(cr, 10, 10, w - 20, h - 20, 14);
    set_color(cr, col("#0B0F14", 0.98));
    cairo_fill_preserve(cr);
    set_color(cr, col("#2A323D", 1));
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 2.2, col("#E8A33D", 0.95), 26, 24,
              w - 80, 0, "DINOLINUX");
    draw_text(cr, 17, PANGO_WEIGHT_BOLD, 0.2, col("#F4F1EA", 0.98), 26, 38,
              w - 80, 0, text_settings);

    /* Close. */
    {
        struct rect r = { w - 44, 22, 26, 26 };

        set_color(cr, col("#D7DCE4", 0.7));
        cairo_set_line_width(cr, 1.6);
        cairo_move_to(cr, r.x + 7, r.y + 7);
        cairo_line_to(cr, r.x + r.w - 7, r.y + r.h - 7);
        cairo_move_to(cr, r.x + r.w - 7, r.y + 7);
        cairo_line_to(cr, r.x + 7, r.y + r.h - 7);
        cairo_stroke(cr);
        hit_add(&sh.settings, r, ID_SET_CLOSE, "");
    }

    set_color(cr, col("#2A323D", 0.9));
    cairo_rectangle(cr, 24, 74, w - 48, 1);
    cairo_fill(cr);

    draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 1.6, col("#98A2B0", 0.9), 26, y,
              w - 52, 0, text_system_info);
    y += 22;

    osr = read_file("/etc/os-release");
    if (osr) {
        char *p = strstr(osr, "VERSION_ID=");

        if (p) {
            p += 11;
            if (*p == '"')
                p++;
            copy_str(version, sizeof version, p);
            version[strcspn(version, "\r\n\"")] = '\0';
        }
        free(osr);
    }
    snprintf(line, sizeof line, "DinoLinux %s", version);
    draw_text(cr, 11.5, PANGO_WEIGHT_NORMAL, 0.2, col("#F4F1EA", 0.96), 26, y,
              w - 52, 0, line);
    y += 20;

    if (uname(&un) == 0) {
        snprintf(line, sizeof line, "Linux %s", un.release);
        draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.2, col("#D7DCE4", 0.9), 26,
                  y, w - 52, 0, line);
        y += 19;
    }
    draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.2, col("#D7DCE4", 0.9), 26, y,
              w - 52, 0, "DinoShell 0.1 / IceWM");
    y += 30;

    set_color(cr, col("#2A323D", 0.9));
    cairo_rectangle(cr, 24, y - 12, w - 48, 1);
    cairo_fill(cr);

    draw_text(cr, 9.5, PANGO_WEIGHT_BOLD, 1.6, col("#98A2B0", 0.9), 26, y + 4,
              w - 52, 0, text_appearance);
    y += 26;

    for (int i = 0; i < 2; i++) {
        double x = 26 + i * 132;
        struct rect r = { x, y, 120, 62 };

        rounded_rect(cr, r.x, r.y, r.w, r.h, 10);
        set_color(cr, col(i == 0 ? "#161B22" : "#F4F1EA", 1));
        cairo_fill_preserve(cr);
        set_color(cr, i == 0 ? col("#E8A33D", 0.9) : col("#2F6E6E", 0.9));
        cairo_set_line_width(cr, 1.4);
        cairo_stroke(cr);
        /* A small wall: sky line and ground. */
        set_color(cr, i == 0 ? col("#E8A33D", 0.8) : col("#C97F22", 0.9));
        cairo_rectangle(cr, r.x + 12, r.y + 12, r.w - 24, 2);
        cairo_fill(cr);
        set_color(cr, i == 0 ? col("#2F6E6E", 0.9) : col("#2F6E6E", 0.55));
        cairo_rectangle(cr, r.x + 12, r.y + r.h - 22, r.w - 24, 10);
        cairo_fill(cr);
        draw_text(cr, 10, PANGO_WEIGHT_NORMAL, 0.2,
                  i == 0 ? col("#F4F1EA", 0.9) : col("#161B22", 0.9), r.x + 12,
                  r.y + r.h - 14, r.w - 24, 0,
                  i == 0 ? text_dark : text_light);
        hit_add(&sh.settings, r, i == 0 ? ID_SET_DARK : ID_SET_LIGHT, "");
    }
}

/* --- windows -------------------------------------------------------------- */

static Window make_window(int x, int y, int w, int h, int override)
{
    XSetWindowAttributes at;

    memset(&at, 0, sizeof at);
    at.override_redirect = override ? True : False;
    at.background_pixel = 0;
    at.border_pixel = 0;
    return XCreateWindow(sh.dpy, sh.root, x, y, (unsigned)w, (unsigned)h, 0,
                         CopyFromParent, InputOutput, CopyFromParent,
                         CWOverrideRedirect | CWBackPixel | CWBorderPixel, &at);
}

static void set_type(Window w, const char *type)
{
    Atom t = XInternAtom(sh.dpy, type, False);

    XChangeProperty(sh.dpy, w, atom_type, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&t, 1);
}

static void set_strut(Window w, long left, long right, long top, long bottom,
                      long y1, long y2)
{
    long data[12];

    data[0] = left;
    data[1] = right;
    data[2] = top;
    data[3] = bottom;
    data[4] = 0;
    data[5] = 0;
    data[6] = 0;
    data[7] = 0;
    data[8] = left || right ? y1 : 0;
    data[9] = left || right ? y2 : 0;
    data[10] = left || right ? 0 : y1;
    data[11] = left || right ? 0 : y2;
    XChangeProperty(sh.dpy, w, atom_strut, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)data, 12);
}

static void create_windows(void)
{
    XClassHint hint = { (char *)"dino-shell", (char *)"DinoShell" };

    sh.dock.win = make_window(0, 0, DOCK_W, sh.H - PANEL_H, 1);
    sh.dock.w = DOCK_W;
    sh.dock.h = sh.H - PANEL_H;
    set_type(sh.dock.win, "_NET_WM_WINDOW_TYPE_DOCK");
    XSetClassHint(sh.dpy, sh.dock.win, &hint);
    XStoreName(sh.dpy, sh.dock.win, "DinoLinux dock");
    set_strut(sh.dock.win, DOCK_W, 0, 0, 0, 0, sh.H - PANEL_H);
    XSelectInput(sh.dpy, sh.dock.win, ExposureMask | ButtonPressMask |
                                           PointerMotionMask |
                                           LeaveWindowMask);
    XMapRaised(sh.dpy, sh.dock.win);
    sh.dock.mapped = 1;

    sh.panel.win = make_window(DOCK_W, sh.H - PANEL_H, sh.W - DOCK_W, PANEL_H, 1);
    sh.panel.w = sh.W - DOCK_W;
    sh.panel.h = PANEL_H;
    set_type(sh.panel.win, "_NET_WM_WINDOW_TYPE_DOCK");
    XSetClassHint(sh.dpy, sh.panel.win, &hint);
    XStoreName(sh.dpy, sh.panel.win, "DinoLinux panel");
    set_strut(sh.panel.win, 0, 0, 0, PANEL_H, 0, 0);
    XSelectInput(sh.dpy, sh.panel.win, ExposureMask | ButtonPressMask |
                                            PointerMotionMask |
                                            LeaveWindowMask);
    XMapRaised(sh.dpy, sh.panel.win);
    sh.panel.mapped = 1;

    /* The desktop: wallpaper and icons, drawn by the shell itself. */
    sh.desk.win = make_window(0, 0, sh.W, sh.H, 1);
    sh.desk.w = sh.W;
    sh.desk.h = sh.H;
    set_type(sh.desk.win, "_NET_WM_WINDOW_TYPE_DESKTOP");
    XStoreName(sh.dpy, sh.desk.win, "DinoLinux desktop");
    XSelectInput(sh.dpy, sh.desk.win,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | Button1MotionMask);
    XMapRaised(sh.dpy, sh.desk.win);
    sh.desk.mapped = 1;
    XLowerWindow(sh.dpy, sh.desk.win);
}

static void show_menu(void)
{
    int w = 420, h = 540;

    if (sh.menu_open)
        return;
    sh.menu.win = make_window(62, sh.H - PANEL_H - h - 8, w, h, 1);
    sh.menu.w = w;
    sh.menu.h = h;
    set_type(sh.menu.win, "_NET_WM_WINDOW_TYPE_POPUP_MENU");
    XStoreName(sh.dpy, sh.menu.win, "DinoLinux menu");
    XSelectInput(sh.dpy, sh.menu.win,
                 ExposureMask | ButtonPressMask | PointerMotionMask |
                     KeyPressMask | LeaveWindowMask);
    XMapRaised(sh.dpy, sh.menu.win);
    XSetInputFocus(sh.dpy, sh.menu.win, RevertToParent, CurrentTime);
    XGrabKeyboard(sh.dpy, sh.menu.win, False, GrabModeAsync, GrabModeAsync,
                  CurrentTime);
    sh.menu_open = 1;
    sh.query[0] = '\0';
    sh.sel = 0;
    sh.dirty |= DIRTY_MENU;
}

static void hide_menu(void)
{
    if (!sh.menu_open)
        return;
    XUngrabKeyboard(sh.dpy, CurrentTime);
    XDestroyWindow(sh.dpy, sh.menu.win);
    sh.menu_open = 0;
    sh.menu.mapped = 0;
    sh.dirty &= ~DIRTY_MENU;
}

/* set_round_shape - clip a window to a rounded rectangle with XShape, so
 * the corners of the popup menus are really round on a plain X server. */
static void set_round_shape(Window w, int width, int height, int r)
{
    static int ready = -1;
    static int ev_base, err_base;
    XRectangle rects[65];
    int n = 0;

    if (ready < 0)
        ready = XShapeQueryExtension(sh.dpy, &ev_base, &err_base);
    if (!ready)
        return;
    if (r * 2 > width)
        r = width / 2;
    if (r * 2 > height)
        r = height / 2;
    if (r < 1 || r > 30)
        return;
    for (int y = 0; y < r; y++) {
        double dy = r - (y + 0.5);
        int in = (int)(r - sqrt(r * r - dy * dy) + 0.5);

        if (in < 0)
            in = 0;
        rects[n++] = (XRectangle){ (short)in, (short)y,
                                   (unsigned short)(width - 2 * in), 1 };
        rects[n++] = (XRectangle){ (short)in, (short)(height - 1 - y),
                                   (unsigned short)(width - 2 * in), 1 };
    }
    rects[n++] = (XRectangle){ 0, (short)r, (unsigned short)width,
                               (unsigned short)(height - 2 * r) };
    XShapeCombineRectangles(sh.dpy, w, ShapeBounding, 0, 0, rects, n,
                            ShapeSet, Unsorted);
}

static void show_ctx(int x, int y, const char *const *items, int n)
{
    double h;

    if (sh.ctx_open) {
        XDestroyWindow(sh.dpy, sh.ctx.win);
        sh.ctx_open = 0;
    }
    sh.ctx_n = n > 6 ? 6 : n;
    sh.ctx_sel = -1;
    sh.ctx.w = 236;
    for (int i = 0; i < sh.ctx_n; i++)
        copy_str(sh.ctx_items[i], sizeof sh.ctx_items[i], items[i]);
    h = 8 + sh.ctx_n * 36 + 8;
    sh.ctx.h = (int)h;
    if (x + sh.ctx.w + 4 > sh.W)
        x = sh.W - sh.ctx.w - 4;
    if (y + h + 4 > sh.H)
        y = (int)(sh.H - h - 4);
    if (x < 4)
        x = 4;
    if (y < 4)
        y = 4;
    sh.ctx.win = make_window(x, y, sh.ctx.w, (int)h, 1);
    set_round_shape(sh.ctx.win, sh.ctx.w, sh.ctx.h, 16);
    set_type(sh.ctx.win, "_NET_WM_WINDOW_TYPE_POPUP_MENU");
    XStoreName(sh.dpy, sh.ctx.win, "DinoLinux context menu");
    XSelectInput(sh.dpy, sh.ctx.win, ExposureMask | ButtonPressMask |
                                        PointerMotionMask | LeaveWindowMask);
    XMapRaised(sh.dpy, sh.ctx.win);
    XGrabPointer(sh.dpy, sh.ctx.win, False,
                 ButtonPressMask | PointerMotionMask, GrabModeAsync,
                 GrabModeAsync, None, None, CurrentTime);
    sh.ctx_open = 1;
    sh.dirty |= DIRTY_CTX;
}

static void hide_ctx(void)
{
    if (!sh.ctx_open)
        return;
    XUngrabPointer(sh.dpy, CurrentTime);
    XDestroyWindow(sh.dpy, sh.ctx.win);
    sh.ctx_open = 0;
    sh.dirty &= ~DIRTY_CTX;
}

static void show_settings(void)
{
    int w = 440, h = 340;

    if (sh.settings_open) {
        hide_settings();
        return;
    }
    sh.settings.win = make_window((sh.W - w) / 2, (sh.H - h) / 2, w, h, 1);
    sh.settings.w = w;
    sh.settings.h = h;
    set_type(sh.settings.win, "_NET_WM_WINDOW_TYPE_DIALOG");
    XStoreName(sh.dpy, sh.settings.win, "DinoLinux settings");
    XSelectInput(sh.dpy, sh.settings.win,
                 ExposureMask | ButtonPressMask | PointerMotionMask);
    XMapRaised(sh.dpy, sh.settings.win);
    sh.settings_open = 1;
    sh.dirty |= DIRTY_SETTINGS;
}

static void hide_settings(void)
{
    if (!sh.settings_open)
        return;
    XDestroyWindow(sh.dpy, sh.settings.win);
    sh.settings_open = 0;
    sh.dirty &= ~DIRTY_SETTINGS;
}

static void show_toast(void)
{
    int w = 300, h = 40;

    if (!sh.toast.win) {
        sh.toast.win = make_window(0, 0, w, h, 1);
        sh.toast.w = w;
        sh.toast.h = h;
        set_type(sh.toast.win, "_NET_WM_WINDOW_TYPE_NOTIFICATION");
        XStoreName(sh.dpy, sh.toast.win, "DinoLinux notice");
        XSelectInput(sh.dpy, sh.toast.win, ExposureMask);
        XMoveWindow(sh.dpy, sh.toast.win, DOCK_W + 8, sh.H - PANEL_H - 52);
        XMapRaised(sh.dpy, sh.toast.win);
    }
    sh.toast.mapped = 1;
    XMoveWindow(sh.dpy, sh.toast.win, DOCK_W + 8, sh.H - PANEL_H - 52);
    XMapRaised(sh.dpy, sh.toast.win);
    sh.dirty |= DIRTY_TOAST;
}

static void hide_toast(void)
{
    if (sh.toast.win) {
        XDestroyWindow(sh.dpy, sh.toast.win);
        sh.toast.win = 0;
        sh.toast.mapped = 0;
        sh.dirty &= ~DIRTY_TOAST;
    }
}

/* --- rendering ------------------------------------------------------------ */

static void render_to(cairo_t *cr, int what)
{
    switch (what) {
    case 0:
        set_color(cr, col("#000000", 0));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_dock(cr);
        break;
    case 1:
        set_color(cr, col("#000000", 0));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_panel(cr);
        break;
    case 2:
        set_color(cr, col("#000000", 0));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_menu(cr);
        break;
    case 3:
        set_color(cr, col("#000000", 0));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_ctx(cr);
        break;
    case 4:
        set_color(cr, col("#000000", 0));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_toast(cr);
        break;
    case 6:
        set_color(cr, col("#0E1319", 1));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_desk(cr);
        break;
    default:
        set_color(cr, col("#000000", 0));
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        draw_settings(cr);
        break;
    }
}

static void paint_window_rect(struct win *w, int what, int x, int y, int cw,
                              int ch)
{
    cairo_surface_t *xs = cairo_xlib_surface_create(
        sh.dpy, w->win, DefaultVisual(sh.dpy, sh.screen), w->w, w->h);
    cairo_t *cr = cairo_create(xs);

    if (cw > 0 && ch > 0) {
        cairo_rectangle(cr, x, y, cw, ch);
        cairo_clip(cr);
    }
    w->nhits = 0;
    render_to(cr, what);
    cairo_destroy(cr);
    cairo_surface_flush(xs);
    cairo_surface_destroy(xs);
    XFlush(sh.dpy);
}

static void paint_window(struct win *w, int what)
{
    paint_window_rect(w, what, 0, 0, 0, 0);
}

static void redraw(void)
{
    unsigned dirty;

    if (sh.toast.mapped && now_ms() >= sh.toast_until)
        hide_toast();
    dirty = sh.dirty;
    sh.dirty = 0;

    if (sh.desk.mapped && sh.desk_dirty) {
        int x = sh.desk_dmg_x, y = sh.desk_dmg_y;
        int w = sh.desk_dmg_w, h = sh.desk_dmg_h;

        if (w <= 0 || h <= 0) {
            x = 0;
            y = 0;
            w = sh.desk.w;
            h = sh.desk.h;
        }
        paint_window_rect(&sh.desk, 6, x, y, w, h);
        sh.desk_dmg_w = 0;
        sh.desk_dmg_h = 0;
        sh.desk_dirty = 0;
    }
    if (sh.dock.mapped && (dirty & DIRTY_DOCK))
        paint_window(&sh.dock, 0);
    if (sh.panel.mapped && (dirty & DIRTY_PANEL))
        paint_window(&sh.panel, 1);
    if (sh.menu_open && (dirty & DIRTY_MENU))
        paint_window(&sh.menu, 2);
    if (sh.ctx_open && (dirty & DIRTY_CTX))
        paint_window(&sh.ctx, 3);
    if (sh.toast.mapped && (dirty & DIRTY_TOAST))
        paint_window(&sh.toast, 4);
    if (sh.settings_open && (dirty & DIRTY_SETTINGS))
        paint_window(&sh.settings, 5);
}

/* --- actions -------------------------------------------------------------- */

static void do_power_menu(int x, int y)
{
    const char *items[2];

    items[0] = text_shutdown;
    items[1] = text_restart;
    sh.ctx_actions[0] = 10;
    sh.ctx_actions[1] = 11;
    show_ctx(x, y, items, 2);
}

static void dock_action(int id, const char *arg)
{
    switch (id) {
    case ID_MENU:
        show_menu();
        break;
    case ID_FILES:
        launch("pcmanfm");
        break;
    case ID_BROWSER:
        launch("dino-browser");
        break;
    case ID_TERMINAL:
        launch("dino-terminal");
        break;
    case ID_SETTINGS:
        show_settings();
        break;
    case ID_POWER:
        do_power_menu(DOCK_W + 4, sh.H - PANEL_H - 96);
        break;
    case ID_RUNNING:
        if (arg && arg[0]) {
            Window w = (Window)strtoul(arg, NULL, 10);

            if (w)
                activate_window(w);
        }
        break;
    default:
        if (id > ID_RUNNING && id < ID_RUNNING + 8 && arg && arg[0]) {
            Window w = (Window)strtoul(arg, NULL, 10);

            if (w)
                activate_window(w);
        }
        break;
    }
}

static void panel_action(int id, const char *arg)
{
    if (id == ID_DESK) {
        if (arg)
            switch_desktop(atoi(arg));
    } else if (id == ID_TASK) {
        Window w = arg ? (Window)strtoul(arg, NULL, 10) : 0;

        if (w)
            activate_window(w);
    } else if (id == ID_NETWORK) {
        toast(sh.net_up ? text_connected : text_no_network);
    } else if (id == ID_AUDIO) {
        if (sh.audio < 0)
            toast(text_not_available);
        else
            toast(text_volume);
    } else if (id == ID_UPDATES) {
        toast(text_not_available);
    }
}

static void menu_action(int id, const char *arg)
{
    if (id == ID_APP) {
        launch_app(arg);
        hide_menu();
    } else if (id == ID_RECENT) {
        char cmd[600];

        snprintf(cmd, sizeof cmd, "pcmanfm '%s' 2>/dev/null",
                 arg + (strncmp(arg, "file://", 7) == 0 ? 7 : 0));
        launch(cmd);
        hide_menu();
    } else if (id == ID_SETTINGS_F) {
        hide_menu();
        show_settings();
    } else if (id == ID_UPDATES_F) {
        toast(text_not_available);
        hide_menu();
    } else if (id == ID_POWER_F) {
        hide_menu();
        do_power_menu(DOCK_W + 4, sh.H - PANEL_H - 380);
    }
}

/* --- desktop events -------------------------------------------------------- */

static void desk_click(XButtonEvent *ev)
{
    int i = hit_find(&sh.desk, ev->x, ev->y);

    if (ev->button == 3) {
        if (i >= 0) {
            const char *items[2];

            copy_str(sh.ctx_name, sizeof sh.ctx_name, sh.desk.hits[i].arg);
            sh.desk_sel = i;
            items[0] = text_open;
            items[1] = text_trash;
            sh.ctx_actions[0] = 44;
            sh.ctx_actions[1] = 45;
            show_ctx(ev->x, ev->y, items, 2);
        } else {
            const char *items[4];

            sh.desk_sel = -1;
            sh.ctx_name[0] = '\0';
            items[0] = text_new_folder;
            items[1] = text_open_home;
            items[2] = text_dark;
            items[3] = text_light;
            sh.ctx_actions[0] = 40;
            sh.ctx_actions[1] = 41;
            sh.ctx_actions[2] = 42;
            sh.ctx_actions[3] = 43;
            show_ctx(ev->x, ev->y, items, 4);
        }
        desk_damage_all();
        return;
    }
    if (i < 0) {
        sh.desk_sel = -1;
        sh.desk_click_name[0] = '\0';
        desk_damage_all();
        return;
    }
    if (!strcmp(sh.desk_click_name, sh.desk.hits[i].arg) &&
        now_ms() - sh.desk_last_click < 500) {
        desk_open_item(sh.desk.hits[i].arg);
        sh.desk_click_name[0] = '\0';
        sh.desk_last_click = 0;
        sh.desk_sel = -1;
        desk_damage_all();
        return;
    }
    copy_str(sh.desk_click_name, sizeof sh.desk_click_name,
             sh.desk.hits[i].arg);
    sh.desk_last_click = now_ms();
    sh.desk_sel = i;
    sh.desk_drag = i;
    sh.desk_drag_dx = (int)(ev->x - sh.desk_items[i].x);
    sh.desk_drag_dy = (int)(ev->y - sh.desk_items[i].y);
    desk_damage_all();
}

static void desk_release(XButtonEvent *ev)
{
    if (sh.desk_drag < 0)
        return;
    {
        int target = desk_item_at(ev->x, ev->y, sh.desk_drag);

        if (target >= 0 && sh.desk_items[target].is_dir)
            desk_move_into(sh.desk_items[sh.desk_drag].name,
                           sh.desk_items[target].name);
        else
            desk_save();
    }
    sh.desk_drag = -1;
    sh.desk_dirty = 1;
}

static void ctx_action(int id, const char *arg)
{
    int idx = arg && arg[0] ? arg[0] - '0' : -1;

    if (id != ID_CTX || idx < 0 || idx >= sh.ctx_n)
        return;
    switch (sh.ctx_actions[idx]) {
    case 10:
        power_action(0);
        break;
    case 11:
        power_action(1);
        break;
    case 20:
        launch("dino-terminal");
        break;
    case 21:
        launch("pkill -x xterm");
        break;
    case 22:
        launch("pcmanfm \"$HOME\"");
        break;
    case 23:
        launch("pcmanfm \"$HOME/Desktop\"");
        break;
    case 30:
        if (sh.ctx_target)
            close_window(sh.ctx_target);
        break;
    case 40:
        desk_new_folder();
        break;
    case 41:
        launch("pcmanfm \"$HOME\"");
        break;
    case 42:
        wall_set("dark");
        break;
    case 43:
        wall_set("light");
        break;
    case 44:
        desk_open_item(sh.ctx_name);
        break;
    case 45:
        desk_trash(sh.ctx_name);
        break;
    default:
        break;
    }
}

/* --- events --------------------------------------------------------------- */

static void menu_key(XKeyEvent *ev)
{
    char buf[16];
    KeySym sym = NoSymbol;
    int n = XLookupString(ev, buf, sizeof buf, &sym, NULL);

    if (sym == XK_Escape) {
        hide_menu();
        return;
    }
    if (sym == XK_Return) {
        int idx = 0;

        for (struct app_entry *a = sh.apps; a; a = a->next) {
            if (sh.query[0] && !is_match(a->name, sh.query))
                continue;
            if (idx == sh.sel) {
                launch_app(a->name);
                hide_menu();
                return;
            }
            idx++;
        }
        return;
    }
    if (sym == XK_BackSpace) {
        size_t l = strlen(sh.query);

        if (l)
            sh.query[l - 1] = '\0';
        sh.sel = 0;
        sh.dirty |= DIRTY_MENU;
    } else if (sym == XK_Up) {
        if (sh.sel > 0)
            sh.sel--;
        sh.dirty |= DIRTY_MENU;
    } else if (sym == XK_Down) {
        sh.sel++;
        sh.dirty |= DIRTY_MENU;
    } else if (n > 0) {
        size_t l = strlen(sh.query);

        if (isprint((unsigned char)buf[0]) && l + 1 < sizeof sh.query) {
            sh.query[l] = buf[0];
            sh.query[l + 1] = '\0';
            sh.sel = 0;
            sh.dirty |= DIRTY_MENU;
        }
    }
}

static void handle_event(XEvent *ev)
{
    switch (ev->type) {
    case Expose:
        if (ev->xexpose.window == sh.desk.win) {
            desk_damage(ev->xexpose.x, ev->xexpose.y, ev->xexpose.width,
                        ev->xexpose.height);
            sh.desk_dirty = 1;
        }
        else if (ev->xexpose.window == sh.dock.win)
            sh.dirty |= DIRTY_DOCK;
        else if (ev->xexpose.window == sh.panel.win)
            sh.dirty |= DIRTY_PANEL;
        else if (ev->xexpose.window == sh.menu.win)
            sh.dirty |= DIRTY_MENU;
        else if (ev->xexpose.window == sh.ctx.win)
            sh.dirty |= DIRTY_CTX;
        else if (ev->xexpose.window == sh.toast.win)
            sh.dirty |= DIRTY_TOAST;
        else if (ev->xexpose.window == sh.settings.win)
            sh.dirty |= DIRTY_SETTINGS;
        break;
    case ButtonRelease:
        if (ev->xbutton.window == sh.desk.win)
            desk_release(&ev->xbutton);
        break;
    case MotionNotify:
        if (ev->xmotion.window == sh.desk.win && sh.desk_drag >= 0 &&
            (ev->xmotion.state & Button1Mask)) {
            struct desk_item *it = &sh.desk_items[sh.desk_drag];
            int oldx = (int)it->x, oldy = (int)it->y;

            it->x = ev->xmotion.x - sh.desk_drag_dx;
            it->y = ev->xmotion.y - sh.desk_drag_dy;
            if (it->x < 4)
                it->x = 4;
            if (it->y < 4)
                it->y = 4;
            if (it->x > sh.W - DESK_CELL_W)
                it->x = sh.W - DESK_CELL_W;
            if (it->y > sh.H - PANEL_H - DESK_CELL_H)
                it->y = sh.H - PANEL_H - DESK_CELL_H;
            desk_damage(oldx, oldy, DESK_CELL_W, DESK_CELL_H);
            desk_damage((int)it->x, (int)it->y, DESK_CELL_W, DESK_CELL_H);
            sh.desk_dirty = 1;
        } else if (ev->xmotion.window == sh.dock.win) {
            int i = hit_find(&sh.dock, ev->xmotion.x, ev->xmotion.y);
            int hot = i >= 0 ? sh.dock.hits[i].id : 0;

            if (hot != sh.hot) {
                sh.hot = hot;
                sh.dirty |= DIRTY_DOCK;
            }
        } else if (ev->xmotion.window == sh.ctx.win) {
            int i = hit_find(&sh.ctx, ev->xmotion.x, ev->xmotion.y);

            if (i >= 0 && sh.ctx_sel != sh.ctx.hits[i].arg[0] - '0') {
                sh.ctx_sel = sh.ctx.hits[i].arg[0] - '0';
                sh.dirty |= DIRTY_CTX;
            }
        }
        break;
    case LeaveNotify:
        if (ev->xcrossing.window == sh.dock.win && sh.hot) {
            sh.hot = 0;
            sh.dirty |= DIRTY_DOCK;
        }
        break;
    case ButtonPress:
        if (ev->xbutton.window == sh.desk.win) {
            desk_click(&ev->xbutton);
        } else if (ev->xbutton.window == sh.dock.win) {
            int i = hit_find(&sh.dock, ev->xbutton.x, ev->xbutton.y);

            if (i >= 0 && ev->xbutton.button == 3) {
                int id = sh.dock.hits[i].id;

                if (id == ID_TERMINAL) {
                    const char *items[2] = { text_new_window, text_close_all };

                    sh.ctx_actions[0] = 20;
                    sh.ctx_actions[1] = 21;
                    show_ctx(ev->xbutton.x + DOCK_W, ev->xbutton.y, items, 2);
                } else if (id == ID_FILES) {
                    const char *items[2] = { text_open_home, text_open_desktop };

                    sh.ctx_actions[0] = 22;
                    sh.ctx_actions[1] = 23;
                    show_ctx(ev->xbutton.x + DOCK_W, ev->xbutton.y, items, 2);
                }
            } else if (i >= 0) {
                dock_action(sh.dock.hits[i].id, sh.dock.hits[i].arg);
            }
        } else if (ev->xbutton.window == sh.panel.win) {
            int i = hit_find(&sh.panel, ev->xbutton.x, ev->xbutton.y);

            if (i >= 0) {
                if (ev->xbutton.button == 3 &&
                    sh.panel.hits[i].id == ID_TASK) {
                    const char *items[1] = { text_close_window };

                    sh.ctx_target = (Window)strtoul(sh.panel.hits[i].arg, NULL,
                                                    10);
                    sh.ctx_actions[0] = 30;
                    show_ctx(ev->xbutton.x + DOCK_W, ev->xbutton.y, items, 1);
                } else if (ev->xbutton.button == 1) {
                    panel_action(sh.panel.hits[i].id, sh.panel.hits[i].arg);
                }
            }
        } else if (ev->xbutton.window == sh.menu.win) {
            int i = hit_find(&sh.menu, ev->xbutton.x, ev->xbutton.y);

            if (i >= 0)
                menu_action(sh.menu.hits[i].id, sh.menu.hits[i].arg);
            else
                hide_menu();
        } else if (sh.settings_open && ev->xbutton.window == sh.settings.win) {
            int i = hit_find(&sh.settings, ev->xbutton.x, ev->xbutton.y);

            if (i >= 0) {
                int id = sh.settings.hits[i].id;

                if (id == ID_SET_CLOSE)
                    hide_settings();
                else if (id == ID_SET_DARK) {
                    wall_set("dark");
                    hide_settings();
                } else if (id == ID_SET_LIGHT) {
                    wall_set("light");
                    hide_settings();
                }
            } else {
                hide_settings();
            }
        } else if (ev->xbutton.window == sh.ctx.win) {
            int i = hit_find(&sh.ctx, ev->xbutton.x, ev->xbutton.y);

            if (i >= 0) {
                ctx_action(sh.ctx.hits[i].id, sh.ctx.hits[i].arg);
                hide_ctx();
            } else {
                hide_ctx();
            }
        }
        break;
    case KeyPress:
        if (ev->xkey.window == sh.menu.win)
            menu_key(&ev->xkey);
        break;
    case PropertyNotify:
        if (ev->xproperty.window == sh.root &&
            (ev->xproperty.atom == atom_client_list ||
             ev->xproperty.atom == atom_active_window ||
             ev->xproperty.atom == atom_current_desktop ||
             ev->xproperty.atom == atom_num_desktops)) {
            if (refresh_clients())
                sh.dirty |= DIRTY_DOCK | DIRTY_PANEL;
        }
        break;
    default:
        break;
    }
}

/* --- main ----------------------------------------------------------------- */

static void read_lang(void)
{
    char *cfg = read_file(CONFIG_FILE);
    char *f;

    if (cfg) {
        char *p = strstr(cfg, "lang=");

        if (p) {
            char buf[32];

            copy_str(buf, sizeof buf, p + 5);
            buf[strcspn(buf, "\r\n")] = '\0';
            if (buf[0])
                copy_str(lang, sizeof lang, buf);
        }
        free(cfg);
    }
    f = read_file("/etc/dino/locale");
    if (f) {
        char buf[64];

        copy_str(buf, sizeof buf, f);
        buf[strcspn(buf, "\r\n")] = '\0';
        if (buf[0])
            copy_str(lang, sizeof lang, buf);
        free(f);
    }
    if (getenv("DINO_LANG"))
        copy_str(lang, sizeof lang, getenv("DINO_LANG"));
    {
        char *dot = strchr(lang, '.');

        if (dot)
            *dot = '\0';
    }
}

int main(int argc, char **argv)
{
    XEvent ev;
    int first = 1;

    (void)argc;
    (void)argv;
    memset(&sh, 0, sizeof sh);
    sh.dpy = XOpenDisplay(NULL);
    if (!sh.dpy) {
        fprintf(stderr, "dino-shell: no display\n");
        return 1;
    }
    XSetErrorHandler(x_error_handler);
    {
        struct sigaction sa;

        memset(&sa, 0, sizeof sa);
        sa.sa_handler = reap_children;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_NOCLDSTOP;
        sigaction(SIGCHLD, &sa, NULL);
    }
    sh.screen = DefaultScreen(sh.dpy);
    sh.root = RootWindow(sh.dpy, sh.screen);
    sh.W = DisplayWidth(sh.dpy, sh.screen);
    sh.H = DisplayHeight(sh.dpy, sh.screen);
    sh.cursor = XCreateFontCursor(sh.dpy, XC_left_ptr);
    sh.hand = XCreateFontCursor(sh.dpy, XC_hand2);

    atoms_init();
    read_lang();
    texts_load();
    apps_load();
    recents_load();
    desk_load();
    wall_reload();
    desk_positions_load();
    sh.desk_drag = -1;
    sh.desk_sel = -1;
    refresh_status();
    refresh_clients();

    XSelectInput(sh.dpy, sh.root, PropertyChangeMask);
    create_windows();
    sh.dirty = DIRTY_ALL;
    sh.status_tick = now_ms();
    sh.last_tick = now_ms();

    for (;;) {
        fd_set fds;
        struct timeval tv;
        int xfd = ConnectionNumber(sh.dpy);
        double now, timeout;
        static int last_min = -1;

        while (XPending(sh.dpy)) {
            XNextEvent(sh.dpy, &ev);
            handle_event(&ev);
        }

        if (first) {
            first = 0;
            sh.dirty |= DIRTY_ALL;
            sh.desk_dirty = 1;
        }
        if (sh.dirty || sh.desk_dirty ||
            (sh.toast.mapped && now_ms() >= sh.toast_until))
            redraw();

        now = now_ms();
        if (now - sh.last_tick >= 1000.0) {
            sh.last_tick += 1000.0;
            if (now - sh.last_tick > 1000.0)
                sh.last_tick = now;
            wall_check();
            /* Status changes slowly: read it every 5 s. The client list and
             * the active window arrive as root PropertyNotify events, so the
             * shell does not poll the X server on every tick. */
            if (now - sh.status_tick >= 5000.0) {
                int on = sh.net_up, ob = sh.battery, oau = sh.audio;
                int ou = sh.updates;
                time_t t = time(NULL);
                struct tm tm;

                sh.status_tick = now;
                refresh_status();
                localtime_r(&t, &tm);
                if (on != sh.net_up || ob != sh.battery ||
                    oau != sh.audio || ou != sh.updates)
                    sh.dirty |= DIRTY_PANEL;
                if (last_min != tm.tm_min) {
                    last_min = tm.tm_min;
                    sh.dirty |= DIRTY_PANEL;
                }
            } else {
                time_t t = time(NULL);
                struct tm tm;

                localtime_r(&t, &tm);
                if (last_min != tm.tm_min) {
                    last_min = tm.tm_min;
                    sh.dirty |= DIRTY_PANEL;
                }
            }
        }

        /* Wake once a second for the clock and the wallpaper check, or
         * earlier for a toast that must disappear. X events wake at once. */
        now = now_ms();
        timeout = sh.last_tick + 1000.0 - now;
        if (timeout < 20.0)
            timeout = 20.0;
        if (timeout > 1000.0)
            timeout = 1000.0;
        if (sh.toast.mapped) {
            double tt = sh.toast_until - now;

            if (tt < 0)
                tt = 0;
            if (tt < timeout)
                timeout = tt;
        }
        FD_ZERO(&fds);
        FD_SET(xfd, &fds);
        tv.tv_sec = (long)(timeout / 1000.0);
        tv.tv_usec = (long)((timeout - tv.tv_sec * 1000.0) * 1000.0);
        select(xfd + 1, &fds, NULL, NULL, &tv);
    }
}
