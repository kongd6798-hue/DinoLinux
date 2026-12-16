/* dino-greeter - the DinoLinux graphical login.
 *
 * One X11 client, no toolkit: Cairo draws the screen and Pango draws the
 * text. The screen is made of the brand wallpaper, a frosted panel (the
 * wallpaper under the panel is blurred in software) and the palette colours.
 *
 * It also runs without X, to render one frame to a PNG:
 *
 *   dino-greeter --render login.png --theme dark --lang it_IT
 *
 * The greeter runs as root and reads /etc/shadow itself, like dino-sudo.
 * A correct password starts the session as the user; when the session
 * ends, the greeter kills X and exits, and s6 shows the login again.
 *
 * Assets used (all already in the repository):
 *   /usr/share/dino/wallpaper/{dark,light}.png
 *   /usr/share/dino/logo/dinolinux-logo*.png, .../dinolinux-mark-256.png
 *   /usr/share/pixmaps/dinolinux.png
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#include <glib-object.h>
#include <pango/pangocairo.h>
#include <X11/cursorfont.h>
#include <crypt.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <malloc.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PASSWD_FILE "/etc/passwd"
#define SHADOW_FILE "/etc/shadow"
#define CONFIG_FILE "/etc/dino/greeter.conf"
#define LOCALE_DIR "/usr/share/dino/locale"
#define ASSET_DIR "/usr/share/dino"
#define WALLPAPER_DARK "wallpaper/dark.png"
#define WALLPAPER_LIGHT "wallpaper/light.png"
#define LOGO_DARK "logo/dinolinux-logo-dark-1024.png"
#define LOGO_LIGHT "logo/dinolinux-logo-1024.png"
#define MARK "logo/png/dinolinux-mark-256.png"
#define AVATAR "../pixmaps/dinolinux.png"
#define XAUTH_FILE "/run/dino-greeter.xauth"
#define SESSION_CMD "/usr/bin/icewm-session"

#define ARRAY_LEN(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* --- palette (branding/palette/palette.json) ----------------------------- */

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

static struct rgba mix(struct rgba x, struct rgba y, double t)
{
    struct rgba c;

    c.r = x.r + (y.r - x.r) * t;
    c.g = x.g + (y.g - x.g) * t;
    c.b = x.b + (y.b - x.b) * t;
    c.a = x.a + (y.a - x.a) * t;
    return c;
}

static void set_color(cairo_t *cr, struct rgba c)
{
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
}

/* --- small helpers ------------------------------------------------------- */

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
    if (len == 0)
        return;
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
    if (size < 0) {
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

/* asset_path - /usr/share/dino/<rel>; DINO_ASSET_DIR is for the host render. */
static const char *asset_path(const char *rel)
{
    static char buf[512];
    const char *root = getenv("DINO_ASSET_DIR");

    if (!root || !*root)
        root = ASSET_DIR;
    snprintf(buf, sizeof buf, "%s/%s", root, rel);
    return buf;
}

static cairo_surface_t *load_png(const char *path)
{
    cairo_surface_t *s = cairo_image_surface_create_from_png(path);

    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        return NULL;
    }
    return s;
}

/* --- tiny JSON reader for the translation catalogue ---------------------- */

static void json_unescape(const char *src, char *dst, size_t len)
{
    size_t o = 0;

    for (const char *p = src; *p && o + 1 < len; p++) {
        if (*p != '\\') {
            dst[o++] = *p;
            continue;
        }
        p++;
        switch (*p) {
        case 'n':
            dst[o++] = '\n';
            break;
        case 't':
            dst[o++] = '\t';
            break;
        case 'r':
            break;
        case 'u':
            if (p[1] && p[2] && p[3] && p[4]) {
                char hex[5] = { p[1], p[2], p[3], p[4], 0 };
                long v = strtol(hex, NULL, 16);

                if (v > 0 && v < 0x80)
                    dst[o++] = (char)v;
                p += 4;
            }
            break;
        default:
            dst[o++] = *p;
            break;
        }
    }
    dst[o] = '\0';
}

/* json_string - value of the first "key": "..." found after `from`. */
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

/* group_block - the text inside the object of `group`. */
static const char *group_block(const char *json, const char *group)
{
    char pattern[96];
    const char *p;
    int depth = 0;
    const char *q;

    if (!json)
        return NULL;
    snprintf(pattern, sizeof pattern, "\"%s\"", group);
    p = strstr(json, pattern);
    if (!p)
        return NULL;
    p = strchr(p, '{');
    if (!p)
        return NULL;
    for (q = p; *q; q++) {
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

struct texts {
    char username[128], password[128], sign_in[128];
    char wrong_password[192], shut_down[128], reboot[128], suspend[128];
    char welcome[192], session[192];
    char session_pct[192];
    char time_fmt[32], date_fmt[32];
};

static void text_default(char *dst, size_t len, const char *fallback)
{
    if (!dst[0])
        copy_str(dst, len, fallback);
}

static void texts_load(struct texts *t, const char *lang)
{
    char path[256];
    char *json;
    const char *g;
    char buf[600];

    memset(t, 0, sizeof *t);
    copy_str(t->time_fmt, sizeof t->time_fmt, "h:mm AM/PM");
    copy_str(t->date_fmt, sizeof t->date_fmt, "MM/DD/YYYY");

    {
        const char *dir = getenv("DINO_LOCALE_DIR");

        if (!dir || !*dir)
            dir = LOCALE_DIR;
        snprintf(path, sizeof path, "%s/%s.json", dir, lang);
    }
    json = read_file(path);

    g = group_block(json, "login");
    if (json_string(g, "username", buf, sizeof buf))
        copy_str(t->username, sizeof t->username, buf);
    if (json_string(g, "welcome", buf, sizeof buf))
        copy_str(t->welcome, sizeof t->welcome, buf);
    if (json_string(g, "wrong_password", buf, sizeof buf))
        copy_str(t->wrong_password, sizeof t->wrong_password, buf);
    if (json_string(g, "reboot", buf, sizeof buf))
        copy_str(t->reboot, sizeof t->reboot, buf);
    if (json_string(g, "suspend", buf, sizeof buf))
        copy_str(t->suspend, sizeof t->suspend, buf);

    g = group_block(json, "session");
    if (json_string(g, "password", buf, sizeof buf))
        copy_str(t->password, sizeof t->password, buf);
    if (json_string(g, "sign_in", buf, sizeof buf))
        copy_str(t->sign_in, sizeof t->sign_in, buf);
    if (json_string(g, "shut_down", buf, sizeof buf))
        copy_str(t->shut_down, sizeof t->shut_down, buf);
    if (json_string(g, "session", buf, sizeof buf))
        copy_str(t->session_pct, sizeof t->session_pct, buf);

    if (json_string(json, "time", buf, sizeof buf))
        copy_str(t->time_fmt, sizeof t->time_fmt, buf);
    if (json_string(json, "date", buf, sizeof buf))
        copy_str(t->date_fmt, sizeof t->date_fmt, buf);

    free(json);

    text_default(t->username, sizeof t->username, "Username");
    text_default(t->password, sizeof t->password, "Password");
    text_default(t->sign_in, sizeof t->sign_in, "Sign in");
    text_default(t->wrong_password, sizeof t->wrong_password,
                 "Wrong password. Try again.");
    text_default(t->shut_down, sizeof t->shut_down, "Shut down");
    text_default(t->reboot, sizeof t->reboot, "Restart");
    text_default(t->suspend, sizeof t->suspend, "Suspend");
    text_default(t->welcome, sizeof t->welcome, "Welcome back");

    /* "Session: {name}": keep only the label part. */
    if (t->session_pct[0]) {
        char *brace = strstr(t->session_pct, " {name}");

        if (!brace)
            brace = strstr(t->session_pct, "{name}");
        if (brace)
            *brace = '\0';
    }
    text_default(t->session, sizeof t->session, "Session");
}

/* --- application state --------------------------------------------------- */

enum {
    HOT_NONE = 0,
    HOT_USER = 1,
    HOT_PASS = 2,
    HOT_BUTTON = 3,
    HOT_THEME = 4,
    HOT_POWER = 5,
    HOT_REBOOT = 6,
    HOT_SUSPEND = 7,
    HOT_MAX = 8
};

struct rect {
    double x, y, w, h;
};

struct app {
    Display *dpy;
    Window win;
    int screen;
    int W, H;
    Cursor blank, pointer;

    cairo_surface_t *bg;
    cairo_surface_t *logo;
    cairo_surface_t *mark;
    cairo_surface_t *avatar;

    /* Draw buffers: the frame is drawn off screen and copied in one go, so
     * a screen dump never catches half a panel. The background and the
     * frosted panel change only with the size and the theme, so they are
     * cached. */
    cairo_surface_t *frame;
    cairo_surface_t *bg_cache;
    cairo_surface_t *frost_cache;
    int cache_w, cache_h, cache_light;
    int frost_w, frost_h, frost_light;
    int dirty;

    int light;
    struct texts tx;

    char user[64];
    char pass[128];
    int field;
    char msg[256];
    int msg_error;
    double msg_until;
    double fail_until;
    int busy;

    int hot;
    double hover[HOT_MAX];
    double press;
    double focus_glow;
    double last_draw;
    double shake;
    double caret_phase;

    struct rect r_panel, r_user, r_pass, r_button, r_theme, r_power[3];
};

static void stop_x(void);

static double now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* --- text ---------------------------------------------------------------- */

static double text_width(cairo_t *cr, double size, int weight, double spacing,
                         const char *text);

static void draw_text(cairo_t *cr, double size, int weight, double spacing,
                      struct rgba color, double x, double y, double w, int align,
                      const char *text)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_new();
    PangoAttrList *attrs = pango_attr_list_new();

    pango_font_description_set_family(fd, "DejaVu Sans");
    pango_font_description_set_absolute_size(fd, size * PANGO_SCALE);
    pango_font_description_set_weight(fd, weight);
    pango_layout_set_font_description(layout, fd);
    pango_attr_list_insert(attrs,
                           pango_attr_letter_spacing_new((int)(spacing * PANGO_SCALE)));
    pango_layout_set_attributes(layout, attrs);
    pango_layout_set_width(layout, (int)(w * PANGO_SCALE));
    pango_layout_set_alignment(layout, align == 1   ? PANGO_ALIGN_CENTER
                                       : align == 2 ? PANGO_ALIGN_RIGHT
                                                    : PANGO_ALIGN_LEFT);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_text(layout, text, -1);

    set_color(cr, color);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);

    pango_font_description_free(fd);
    pango_attr_list_unref(attrs);
    g_object_unref(layout);
}

static double text_width(cairo_t *cr, double size, int weight, double spacing,
                         const char *text)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_new();
    PangoAttrList *attrs = pango_attr_list_new();
    PangoRectangle logical;
    double result;

    pango_font_description_set_family(fd, "DejaVu Sans");
    pango_font_description_set_absolute_size(fd, size * PANGO_SCALE);
    pango_font_description_set_weight(fd, weight);
    pango_layout_set_font_description(layout, fd);
    pango_attr_list_insert(attrs,
                           pango_attr_letter_spacing_new((int)(spacing * PANGO_SCALE)));
    pango_layout_set_attributes(layout, attrs);
    pango_layout_set_text(layout, text, -1);
    pango_layout_get_extents(layout, NULL, &logical);
    result = logical.width / (double)PANGO_SCALE;

    pango_font_description_free(fd);
    pango_attr_list_unref(attrs);
    g_object_unref(layout);
    return result;
}

/* --- picture ------------------------------------------------------------- */

/* build_bg_cache - the scaled wallpaper and the vignette, once per size and
 * theme. */
static void build_bg_cache(struct app *a)
{
    double W = a->W, H = a->H;
    cairo_pattern_t *g;
    cairo_t *cr;

    if (a->bg_cache)
        cairo_surface_destroy(a->bg_cache);
    a->bg_cache = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, a->W, a->H);
    cr = cairo_create(a->bg_cache);

    set_color(cr, a->light ? col("#EDE7DA", 1) : col("#0E1319", 1));
    cairo_paint(cr);

    if (a->bg) {
        int iw = cairo_image_surface_get_width(a->bg);
        int ih = cairo_image_surface_get_height(a->bg);
        double s = fmax(W / iw, H / ih);

        cairo_save(cr);
        cairo_translate(cr, (W - iw * s) / 2, (H - ih * s) / 2);
        cairo_scale(cr, s, s);
        cairo_set_source_surface(cr, a->bg, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_paint(cr);
        cairo_restore(cr);
    }

    g = cairo_pattern_create_radial(W / 2, H * 0.38, H * 0.18, W / 2, H * 0.42,
                                    H * 0.95);
    if (a->light) {
        cairo_pattern_add_color_stop_rgba(g, 0, 1, 1, 1, 0.02);
        cairo_pattern_add_color_stop_rgba(g, 1, 0.38, 0.36, 0.31, 0.30);
    } else {
        cairo_pattern_add_color_stop_rgba(g, 0, 0.055, 0.075, 0.098, 0.10);
        cairo_pattern_add_color_stop_rgba(g, 1, 0.03, 0.04, 0.05, 0.62);
    }
    cairo_set_source(cr, g);
    cairo_paint(cr);
    cairo_pattern_destroy(g);
    cairo_destroy(cr);
    a->cache_w = a->W;
    a->cache_h = a->H;
    a->cache_light = a->light;
    a->dirty = 1;
}

static void paint_background(struct app *a, cairo_t *cr)
{
    if (!a->bg_cache || a->cache_w != a->W || a->cache_h != a->H ||
        a->cache_light != a->light)
        build_bg_cache(a);
    cairo_set_source_surface(cr, a->bg_cache, 0, 0);
    cairo_paint(cr);
}

/* --- software blur ------------------------------------------------------- */

/* box_pass - separable box blur on int channels; needs the same size for in
 * and out. `tmp` holds w ints. */
static void box_blur_line(int *src, int *dst, int *tmp, int n, int radius)
{
    long sum = 0;
    int count = 2 * radius + 1;

    for (int i = -radius; i <= radius; i++) {
        int j = i < 0 ? 0 : (i >= n ? n - 1 : i);

        sum += src[j];
    }
    for (int i = 0; i < n; i++) {
        tmp[i] = (int)(sum / count);
        {
            int add = i + radius + 1;
            int del = i - radius;

            add = add >= n ? n - 1 : add;
            del = del < 0 ? 0 : del;
            sum += src[add] - src[del];
        }
    }
    memcpy(dst, tmp, sizeof(int) * (size_t)n);
}

/* blur_image - three box blur passes, horizontal and vertical. */
static void blur_image(int *ch, int w, int h, int radius)
{
    int *tmp = malloc(sizeof(int) * (size_t)(w > h ? w : h));
    int *line = malloc(sizeof(int) * (size_t)(w > h ? w : h));
    int *out = malloc(sizeof(int) * (size_t)w * (size_t)h);

    if (!tmp || !line || !out) {
        free(tmp);
        free(line);
        free(out);
        return;
    }
    if (radius < 1)
        radius = 1;

    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) {
            box_blur_line(ch + (size_t)y * w, out + (size_t)y * w, tmp, w,
                          radius);
        }
        memcpy(ch, out, sizeof(int) * (size_t)w * (size_t)h);

        for (int x = 0; x < w; x++) {
            for (int y = 0; y < h; y++)
                line[y] = ch[(size_t)y * w + x];
            box_blur_line(line, line, tmp, h, radius);
            for (int y = 0; y < h; y++)
                out[(size_t)y * w + x] = line[y];
        }
        memcpy(ch, out, sizeof(int) * (size_t)w * (size_t)h);
    }

    free(tmp);
    free(line);
    free(out);
}

/* frosted_panel - the wallpaper under the panel, blurred, clipped to a
 * rounded rectangle. The blurred crop is cached: it depends on the size and
 * on the theme only. */
static void build_frost(struct app *a)
{
    struct rect p = a->r_panel;
    int iw, ih, w = (int)p.w, h = (int)p.h;

    if (a->frost_cache) {
        cairo_surface_destroy(a->frost_cache);
        a->frost_cache = NULL;
    }
    double s, ox, oy;
    cairo_surface_t *scale, *crop;
    cairo_t *sc;
    unsigned char *data;
    int stride;
    int *r, *g, *b;
    int x, y;

    if (!a->bg || w < 4 || h < 4)
        return;
    iw = cairo_image_surface_get_width(a->bg);
    ih = cairo_image_surface_get_height(a->bg);
    s = fmax(a->W / (double)iw, a->H / (double)ih);
    ox = (a->W - iw * s) / 2;
    oy = (a->H - ih * s) / 2;

    scale = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, a->W, a->H);
    sc = cairo_create(scale);
    cairo_translate(sc, ox, oy);
    cairo_scale(sc, s, s);
    cairo_set_source_surface(sc, a->bg, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(sc), CAIRO_FILTER_BILINEAR);
    cairo_paint(sc);
    cairo_destroy(sc);

    crop = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    sc = cairo_create(crop);
    cairo_set_source_surface(sc, scale, -p.x, -p.y);
    cairo_paint(sc);
    cairo_destroy(sc);
    cairo_surface_destroy(scale);
    cairo_surface_flush(crop);

    data = cairo_image_surface_get_data(crop);
    stride = cairo_image_surface_get_stride(crop);
    r = malloc(sizeof(int) * (size_t)w * (size_t)h);
    g = malloc(sizeof(int) * (size_t)w * (size_t)h);
    b = malloc(sizeof(int) * (size_t)w * (size_t)h);
    if (!r || !g || !b) {
        free(r);
        free(g);
        free(b);
        cairo_surface_destroy(crop);
        return;
    }
    for (y = 0; y < h; y++) {
        unsigned char *row = data + (size_t)y * stride;

        for (x = 0; x < w; x++) {
            b[(size_t)y * w + x] = row[x * 4 + 0];
            g[(size_t)y * w + x] = row[x * 4 + 1];
            r[(size_t)y * w + x] = row[x * 4 + 2];
        }
    }
    blur_image(r, w, h, 14);
    blur_image(g, w, h, 14);
    blur_image(b, w, h, 14);
    for (y = 0; y < h; y++) {
        unsigned char *row = data + (size_t)y * stride;

        for (x = 0; x < w; x++) {
            row[x * 4 + 0] = (unsigned char)b[(size_t)y * w + x];
            row[x * 4 + 1] = (unsigned char)g[(size_t)y * w + x];
            row[x * 4 + 2] = (unsigned char)r[(size_t)y * w + x];
            row[x * 4 + 3] = 255;
        }
    }
    cairo_surface_mark_dirty(crop);
    free(r);
    free(g);
    free(b);

    a->frost_cache = crop;
    a->frost_w = (int)p.w;
    a->frost_h = (int)p.h;
    a->frost_light = a->light;
}

/* draw_frost - paint the cached blurred crop inside the rounded panel. */
static void draw_frost(cairo_t *cr, struct app *a)
{
    struct rect p = a->r_panel;

    if (!a->frost_cache)
        return;
    cairo_save(cr);
    rounded_rect(cr, p.x, p.y, p.w, p.h, 22);
    cairo_clip(cr);
    cairo_set_source_surface(cr, a->frost_cache, p.x, p.y);
    cairo_paint(cr);
    cairo_restore(cr);
}

/* --- layout -------------------------------------------------------------- */

static void compute_layout(struct app *a)
{
    double W = a->W, H = a->H;
    double pw = 392, ph = 452;
    double x, y;

    if (pw > W - 64)
        pw = W - 64;
    if (ph > H - 100)
        ph = H - 100;

    x = (W - pw) / 2;
    y = (H - ph) / 2 + 20;
    a->r_panel = (struct rect){ x, y, pw, ph };

    a->r_theme = (struct rect){ W - 62, 26, 36, 36 };

    a->r_user = (struct rect){ x + 30, y + 214, pw - 60, 44 };
    a->r_pass = (struct rect){ a->r_user.x, a->r_user.y + 78,
                               a->r_user.w, a->r_user.h };
    a->r_button = (struct rect){ a->r_user.x, a->r_pass.y + 78,
                                 a->r_user.w, 46 };

    for (int i = 0; i < 3; i++)
        a->r_power[i] = (struct rect){ W / 2 - 3 * 56 + 12 + i * 56, H - 76,
                                       40, 40 };
}

static void draw_shadow(cairo_t *cr, struct rect r, double radius, double a)
{
    for (int i = 12; i > 0; i--) {
        double spread = i * 1.6;

        set_color(cr, col("#000000", a * (1.0 - i / 13.0) * 0.5));
        rounded_rect(cr, r.x - spread, r.y + spread * 0.6, r.w + spread * 2,
                     r.h + spread * 1.2, radius + spread * 0.4);
        cairo_fill(cr);
    }
}

/* draw_fossil - the brand mark repeated as a faint fossil imprint. */
static void draw_fossil(cairo_t *cr, struct app *a, struct rect r, double alpha)
{
    double step = 88, scale;

    if (!a->mark)
        return;
    scale = 26.0 / cairo_image_surface_get_width(a->mark);

    cairo_save(cr);
    rounded_rect(cr, r.x, r.y, r.w, r.h, 22);
    cairo_clip(cr);
    set_color(cr, a->light ? col("#2F6E6E", alpha) : col("#F4F1EA", alpha));
    for (double my = r.y + 14; my < r.y + r.h; my += step) {
        for (double mx = r.x + 20; mx < r.x + r.w; mx += step) {
            cairo_save(cr);
            cairo_translate(cr, mx, my);
            cairo_scale(cr, scale, scale);
            cairo_mask_surface(cr, a->mark, 0, 0);
            cairo_restore(cr);
        }
    }
    cairo_restore(cr);
}

/* draw_glyph - unified line glyphs on a 20-unit grid: same weight, round
 * caps and corners everywhere (system buttons, theme, fields, session). */
enum {
    GLYPH_POWER = 0,
    GLYPH_RESTART,
    GLYPH_MOON,
    GLYPH_SUN,
    GLYPH_USER,
    GLYPH_LOCK,
    GLYPH_MONITOR,
    GLYPH_ARROW
};

static void draw_glyph(cairo_t *cr, int kind, double cx, double cy, double size,
                       struct rgba c)
{
    double k = size / 20.0;

    cairo_save(cr);
    cairo_new_path(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, k, k);
    set_color(cr, c);
    cairo_set_line_width(cr, 1.8);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

    switch (kind) {
    case GLYPH_POWER:
        cairo_arc(cr, 0, 0.8, 6.5, -M_PI / 2 + 0.62, M_PI * 1.5 - 0.62);
        cairo_stroke(cr);
        cairo_move_to(cr, 0, -8.6);
        cairo_line_to(cr, 0, -1.4);
        cairo_stroke(cr);
        break;
    case GLYPH_RESTART: {
        double a0 = M_PI * 0.30, a1 = M_PI * 1.80;
        double ex = 6.5 * cos(a1), ey = 6.5 * sin(a1);
        double tx = -sin(a1), ty = cos(a1);
        double nx = -ty, ny = tx;
        double hx = ex + tx * 1.3, hy = ey + ty * 1.3;
        double bx = hx - tx * 3.0, by = hy - ty * 3.0;

        cairo_arc(cr, 0, 0, 6.5, a0, a1);
        cairo_stroke(cr);
        cairo_move_to(cr, hx, hy);
        cairo_line_to(cr, bx + nx * 2.0, by + ny * 2.0);
        cairo_move_to(cr, hx, hy);
        cairo_line_to(cr, bx - nx * 2.0, by - ny * 2.0);
        cairo_stroke(cr);
        break;
    }
    case GLYPH_MOON:
        /* Closed crescent outline: outer arc plus the inner arc that
         * bulges left (the same side), joined at the tips. */
        cairo_arc(cr, 0, 0, 6.6, 0.611, 4.962);
        cairo_arc_negative(cr, 2.7, -1.0, 5.5, -1.766, -5.227);
        cairo_close_path(cr);
        cairo_stroke(cr);
        break;
    case GLYPH_SUN:
        cairo_arc(cr, 0, 0, 3.6, 0, 2 * M_PI);
        cairo_stroke(cr);
        for (int i = 0; i < 8; i++) {
            double ang = i * M_PI / 4;

            cairo_move_to(cr, cos(ang) * 6.2, sin(ang) * 6.2);
            cairo_line_to(cr, cos(ang) * 8.4, sin(ang) * 8.4);
        }
        cairo_stroke(cr);
        break;
    case GLYPH_USER:
        cairo_arc(cr, 0, -3.4, 3.3, 0, 2 * M_PI);
        cairo_stroke(cr);
        cairo_arc(cr, 0, 9.0, 7.0, M_PI * 1.18, M_PI * 1.82);
        cairo_stroke(cr);
        break;
    case GLYPH_LOCK:
        rounded_rect(cr, -6.2, -1.2, 12.4, 9.8, 2.4);
        cairo_stroke(cr);
        cairo_arc(cr, 0, -1.2, 4.0, M_PI, 2 * M_PI);
        cairo_stroke(cr);
        break;
    case GLYPH_MONITOR:
        rounded_rect(cr, -7.4, -6.4, 14.8, 10.4, 2.2);
        cairo_stroke(cr);
        cairo_move_to(cr, 0, 4.0);
        cairo_line_to(cr, 0, 7.6);
        cairo_move_to(cr, -4.0, 7.6);
        cairo_line_to(cr, 4.0, 7.6);
        cairo_stroke(cr);
        break;
    case GLYPH_ARROW:
        cairo_move_to(cr, -6.0, 0);
        cairo_line_to(cr, 6.0, 0);
        cairo_move_to(cr, 1.8, -4.0);
        cairo_line_to(cr, 6.0, 0);
        cairo_line_to(cr, 1.8, 4.0);
        cairo_stroke(cr);
        break;
    default:
        break;
    }
    cairo_restore(cr);
}

/* draw_plate - the round glass plate shared by every icon button. */
static void draw_plate(cairo_t *cr, struct app *a, struct rect r, double t)
{
    double cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    struct rgba edge = a->light ? col("#161B22", 0.16)
                                : col("#2A323D", 0.95);

    cairo_new_path(cr);
    set_color(cr, a->light ? col("#F4F1EA", 0.34 + 0.42 * t)
                           : col("#0B0F14", 0.30 + 0.26 * t));
    cairo_arc(cr, cx, cy, r.w / 2, 0, 2 * M_PI);
    cairo_fill_preserve(cr);
    set_color(cr, mix(edge, col("#E8A33D", 0.9), t));
    cairo_set_line_width(cr, 1.0 + 0.3 * t);
    cairo_stroke(cr);
}

static void draw_field(cairo_t *cr, struct app *a, struct rect r, int hot_key,
                       const char *label, const char *value, int secret,
                       double focus_in)
{
    double t = a->hover[hot_key];
    struct rgba bg, border, text;
    double radius = 11;

    bg = a->light ? col("#F4F1EA", 0.80) : col("#0B0F14", 0.40);
    border = a->light ? col("#161B22", 0.18) : col("#2A323D", 0.95);
    if (focus_in > 0.01)
        border = col("#E8A33D", 1);
    else if (t > 0.01)
        border = mix(border, col("#2F6E6E", 1), t * 0.9);

    if (focus_in > 0.01) {
        set_color(cr, col("#E8A33D", 0.20 * focus_in * a->focus_glow));
        rounded_rect(cr, r.x - 3, r.y - 3, r.w + 6, r.h + 6, radius + 3);
        cairo_fill(cr);
    }

    set_color(cr, bg);
    rounded_rect(cr, r.x, r.y, r.w, r.h, radius);
    cairo_fill_preserve(cr);
    set_color(cr, border);
    cairo_set_line_width(cr, focus_in > 0.01 ? 1.8 : 1.0);
    cairo_stroke(cr);

    draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.7,
              a->light ? col("#4A5058", 0.95) : col("#98A2B0", 0.95), r.x + 14,
              r.y - 16, r.w - 20, 0, label);

    /* Leading glyphs: one family with the system buttons. */
    draw_glyph(cr, secret ? GLYPH_LOCK : GLYPH_USER, r.x + 19,
               r.y + r.h / 2, 16,
               focus_in > 0.01 ? col("#E8A33D", 0.95)
                               : mix(a->light ? col("#4A5058", 0.8)
                                              : col("#98A2B0", 0.85),
                                     col("#2F6E6E", 1), t * 0.8));

    text = a->light ? col("#161B22", 1) : col("#F4F1EA", 0.97);
    if (value && value[0]) {
        char shown[256];
        size_t n = strlen(value), o = 0;

        if (secret) {
            for (size_t i = 0; i < n && o + 4 < sizeof shown; i++) {
                memcpy(shown + o, "\u2022", 3);
                o += 3;
            }
            shown[o] = '\0';
        } else {
            copy_str(shown, sizeof shown, value);
        }
        draw_text(cr, 13.5, PANGO_WEIGHT_NORMAL, 0.2, text, r.x + 38,
                  r.y + 12.5, r.w - 52, 0, shown);
    }

    /* Caret: a thin amber bar after the last character. */
    if (focus_in > 0.5 && a->focus_glow > 0.5) {
        char shown[256];
        double cx = r.x + 39;

        if (value && value[0]) {
            size_t n = strlen(value);

            if (secret) {
                size_t o = 0;

                for (size_t i = 0; i < n && o + 4 < sizeof shown; i++) {
                    memcpy(shown + o, "\u2022", 3);
                    o += 3;
                }
                shown[o] = '\0';
            } else {
                copy_str(shown, sizeof shown, value);
            }
            cx += text_width(cr, 13.5, PANGO_WEIGHT_NORMAL, 0.2, shown) + 2;
        }
        set_color(cr, col("#E8A33D", 0.9));
        cairo_set_line_width(cr, 1.6);
        cairo_move_to(cr, cx + 1, r.y + 13);
        cairo_line_to(cr, cx + 1, r.y + 31);
        cairo_stroke(cr);
    }
}

static void draw_avatar(cairo_t *cr, struct app *a, double cx, double cy,
                        double radius)
{
    cairo_save(cr);
    cairo_new_path(cr);
    set_color(cr, col("#161B22", 1));
    cairo_arc(cr, cx, cy, radius, 0, 2 * M_PI);
    cairo_fill(cr);

    /* The brand icon is the avatar: a dark medallion with the fossil mark. */
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, radius - 1.0, 0, 2 * M_PI);
    cairo_clip(cr);
    if (a->avatar) {
        int iw = cairo_image_surface_get_width(a->avatar);
        int ih = cairo_image_surface_get_height(a->avatar);
        double size = (radius - 1.0) * 2;
        double s = size / (double)(iw < ih ? iw : ih);

        cairo_translate(cr, cx - iw * s / 2, cy - ih * s / 2);
        cairo_scale(cr, s, s);
        cairo_set_source_surface(cr, a->avatar, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_paint(cr);
    }
    cairo_restore(cr);

    cairo_save(cr);
    cairo_new_path(cr);
    set_color(cr, col("#E8A33D", 0.92));
    cairo_arc(cr, cx, cy, radius + 1.0, 0, 2 * M_PI);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void draw_clock(cairo_t *cr, struct app *a)
{
    time_t t = time(NULL);
    struct tm tm;
    char time_buf[64], date_buf[64];
    int h24 = 1, dmy = 0, h;

    localtime_r(&t, &tm);
    if (strstr(a->tx.time_fmt, "AM") || strstr(a->tx.time_fmt, "PM") ||
        strchr(a->tx.time_fmt, 'h'))
        h24 = 0;
    if (a->tx.date_fmt[0] == 'D')
        dmy = 1;

    if (h24) {
        snprintf(time_buf, sizeof time_buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
    } else {
        h = tm.tm_hour % 12;
        if (h == 0)
            h = 12;
        snprintf(time_buf, sizeof time_buf, "%d:%02d %s", h, tm.tm_min,
                 tm.tm_hour < 12 ? "AM" : "PM");
    }
    if (dmy)
        snprintf(date_buf, sizeof date_buf, "%02d.%02d.%04d", tm.tm_mday,
                 tm.tm_mon + 1, tm.tm_year + 1900);
    else
        snprintf(date_buf, sizeof date_buf, "%02d/%02d/%04d", tm.tm_mon + 1,
                 tm.tm_mday, tm.tm_year + 1900);

    draw_text(cr, 54, PANGO_WEIGHT_LIGHT, 1.5,
              a->light ? col("#161B22", 0.92) : col("#F4F1EA", 0.97), 0, 56,
              a->W, 1, time_buf);
    draw_text(cr, 12.5, PANGO_WEIGHT_NORMAL, 2.6,
              a->light ? col("#4A5058", 0.9) : col("#98A2B0", 0.95), 0, 120,
              a->W, 1, date_buf);
}

static void draw_theme_toggle(cairo_t *cr, struct app *a)
{
    struct rect r = a->r_theme;
    double t = a->hover[HOT_THEME];
    struct rgba fg = a->light ? col("#161B22", 0.58 + 0.34 * t)
                              : col("#D7DCE4", 0.50 + 0.42 * t);

    draw_plate(cr, a, r, t);
    draw_glyph(cr, a->light ? GLYPH_MOON : GLYPH_SUN, r.x + r.w / 2,
               r.y + r.h / 2, 20, fg);
}

static void draw_power_buttons(cairo_t *cr, struct app *a)
{
    const char *labels[3] = { a->tx.shut_down, a->tx.reboot, a->tx.suspend };
    int keys[3] = { HOT_POWER, HOT_REBOOT, HOT_SUSPEND };
    int glyphs[3] = { GLYPH_POWER, GLYPH_RESTART, GLYPH_MOON };

    for (int i = 0; i < 3; i++) {
        struct rect r = a->r_power[i];
        double t = a->hover[keys[i]];
        struct rgba fg = a->light ? col("#161B22", 0.55 + 0.38 * t)
                                  : col("#D7DCE4", 0.48 + 0.45 * t);

        draw_plate(cr, a, r, t);
        draw_glyph(cr, glyphs[i], r.x + r.w / 2, r.y + r.h / 2, 20, fg);

        draw_text(cr, 9.5, PANGO_WEIGHT_NORMAL, 0.4,
                  a->light ? col("#161B22", 0.40 + 0.5 * t)
                           : col("#F4F1EA", 0.34 + 0.6 * t),
                  r.x - 24, r.y + r.h + 5, r.w + 48, 1, labels[i]);
    }
}

static void draw_brand(cairo_t *cr, struct app *a)
{
    if (a->logo) {
        int iw = cairo_image_surface_get_width(a->logo);
        int ih = cairo_image_surface_get_height(a->logo);
        double h = 24, w = iw * (h / ih);

        cairo_save(cr);
        cairo_translate(cr, 34, 36);
        cairo_scale(cr, w / iw, h / ih);
        cairo_set_source_surface(cr, a->logo, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_paint(cr);
        cairo_restore(cr);
    }
}

static void draw_panel(cairo_t *cr, struct app *a)
{
    struct rect p = a->r_panel;
    double radius = 22;

    draw_shadow(cr, p, radius, a->light ? 0.22 : 0.5);
    if (!a->frost_cache || a->frost_w != (int)p.w ||
        a->frost_h != (int)p.h || a->frost_light != a->light)
        build_frost(a);
    draw_frost(cr, a);

    set_color(cr, a->light ? col("#F4F1EA", 0.78) : col("#0B0F14", 0.56));
    rounded_rect(cr, p.x, p.y, p.w, p.h, radius);
    cairo_fill(cr);

    {
        cairo_pattern_t *g = cairo_pattern_create_linear(p.x, p.y, p.x + p.w,
                                                         p.y);

        cairo_pattern_add_color_stop_rgba(g, 0, 0.91, 0.64, 0.24, 0.0);
        cairo_pattern_add_color_stop_rgba(g, 0.5, 0.91, 0.64, 0.24, 0.9);
        cairo_pattern_add_color_stop_rgba(g, 1, 0.91, 0.64, 0.24, 0.0);
        cairo_set_source(cr, g);
        cairo_set_line_width(cr, 1.4);
        cairo_move_to(cr, p.x + 26, p.y + 0.8);
        cairo_line_to(cr, p.x + p.w - 26, p.y + 0.8);
        cairo_stroke(cr);
        cairo_pattern_destroy(g);
    }

    rounded_rect(cr, p.x, p.y, p.w, p.h, radius);
    set_color(cr, a->light ? col("#161B22", 0.14) : col("#2A323D", 0.95));
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    draw_fossil(cr, a, p, a->light ? 0.045 : 0.035);

    draw_text(cr, 10, PANGO_WEIGHT_BOLD, 2.4, col("#E8A33D", 0.95), p.x,
              p.y + 30, p.w, 1, "DINOLINUX");
    draw_text(cr, 12, PANGO_WEIGHT_NORMAL, 0.6,
              a->light ? col("#4A5058", 0.9) : col("#98A2B0", 0.95), p.x,
              p.y + 46, p.w, 1, a->tx.welcome);

    draw_avatar(cr, a, p.x + p.w / 2, p.y + 112, 32);

    draw_text(cr, 17, PANGO_WEIGHT_BOLD, 0.3,
              a->light ? col("#161B22", 1) : col("#F4F1EA", 1), p.x + 20,
              p.y + 152, p.w - 40, 1, a->user[0] ? a->user : "dino");

    {
        char line[256];
        double tw, cw;
        struct rect c;

        snprintf(line, sizeof line, "%s: %s", a->tx.session, "IceWM (X11)");
        tw = text_width(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.4, line);
        cw = tw + 46;
        c = (struct rect){ p.x + (p.w - cw) / 2, p.y + 174, cw, 22 };
        rounded_rect(cr, c.x, c.y, c.w, c.h, 11);
        set_color(cr, a->light ? col("#161B22", 0.06) : col("#F4F1EA", 0.06));
        cairo_fill_preserve(cr);
        set_color(cr, a->light ? col("#161B22", 0.16) : col("#2A323D", 0.95));
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);
        draw_glyph(cr, GLYPH_MONITOR, c.x + 15, c.y + c.h / 2, 13,
                   a->light ? col("#4A5058", 0.9) : col("#98A2B0", 0.95));
        draw_text(cr, 10.5, PANGO_WEIGHT_NORMAL, 0.4,
                  a->light ? col("#4A5058", 0.9) : col("#D7DCE4", 0.92),
                  c.x + 27, c.y + 4, c.w - 34, 0, line);
    }

    draw_field(cr, a, a->r_user, HOT_USER, a->tx.username, a->user, 0,
               a->field == 0 ? 1.0 : 0.0);
    draw_field(cr, a, a->r_pass, HOT_PASS, a->tx.password, a->pass, 1,
               a->field == 1 ? 1.0 : 0.0);

    {
        struct rect r = a->r_button;
        double t = a->hover[HOT_BUTTON];
        struct rgba fill = mix(col("#E8A33D", 1), col("#F0B45A", 1), t);
        double shrink = a->press * 2.0;

        if (a->busy)
            fill = col("#C97F22", 0.85);

        set_color(cr, col("#000000", 0.28 - a->press * 0.10));
        rounded_rect(cr, r.x + 2, r.y + 4 + shrink, r.w - 4, r.h, 12);
        cairo_fill(cr);

        set_color(cr, fill);
        rounded_rect(cr, r.x + shrink, r.y + shrink, r.w - shrink * 2,
                     r.h - shrink * 2, 12);
        cairo_fill(cr);

        draw_text(cr, 13.5, PANGO_WEIGHT_BOLD, 0.6, col("#161B22", 0.98), r.x,
                  r.y + 14, r.w, 1, a->tx.sign_in);
        draw_glyph(cr, GLYPH_ARROW, r.x + r.w - 24,
                   r.y + r.h / 2, 16, col("#161B22", 0.78));
    }

    if (a->msg[0]) {
        double alpha = 1.0;

        if (a->shake > 0)
            alpha = 0.62 + 0.38 * fabs(sin(a->shake * 9));
        draw_text(cr, 11.5, PANGO_WEIGHT_NORMAL, 0.3,
                  a->msg_error ? col("#C0553F", alpha)
                               : col("#4C9A6A", alpha),
                  p.x + 24, a->r_button.y + 54, p.w - 48, 1, a->msg);
    }
}

static void paint(struct app *a, cairo_t *cr)
{
    compute_layout(a);
    paint_background(a, cr);
    draw_brand(cr, a);
    draw_clock(cr, a);
    draw_theme_toggle(cr, a);
    draw_panel(cr, a);
    draw_power_buttons(cr, a);
}

static void animate(struct app *a)
{
    double now = now_ms();
    double dt = now - a->last_draw;

    a->last_draw = now;
    if (dt < 0)
        dt = 0;
    if (dt > 120)
        dt = 120;

    for (int i = 1; i < HOT_MAX; i++) {
        double target = (a->hot == i) ? 1.0 : 0.0;
        double step = dt / 140.0;
        double before = a->hover[i];

        if (a->hover[i] < target)
            a->hover[i] = fmin(target, a->hover[i] + step);
        else if (a->hover[i] > target)
            a->hover[i] = fmax(target, a->hover[i] - step);
        if (a->hover[i] != before)
            a->dirty = 1;
    }
    a->focus_glow = 0.65 + 0.35 * sin(now / 700.0);
    if (a->shake > 0) {
        a->shake = fmax(0, a->shake - dt / 300.0);
        a->dirty = 1;
    }
    if (a->msg[0] && now > a->msg_until && !a->msg_error) {
        a->msg[0] = '\0';
        a->dirty = 1;
    }
}

/* --- authentication ------------------------------------------------------ */

static int shadow_hash(const char *user, char *out, size_t len)
{
    FILE *f = fopen(SHADOW_FILE, "r");
    char line[1024];
    int found = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *colon = strchr(line, ':');
        char *next;

        if (!colon)
            continue;
        if ((size_t)(colon - line) != strlen(user) ||
            strncmp(line, user, (size_t)(colon - line)) != 0)
            continue;
        next = strchr(colon + 1, ':');
        if (!next)
            break;
        *next = '\0';
        copy_str(out, len, colon + 1);
        found = 1;
        break;
    }
    fclose(f);
    return found;
}

static int user_exists(const char *user)
{
    FILE *f = fopen(PASSWD_FILE, "r");
    char line[1024];
    int found = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, user, strlen(user)) == 0 &&
            line[strlen(user)] == ':') {
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}

static int user_info(const char *user, char *home, size_t home_len, char *shell,
                     size_t shell_len, uid_t *uid, gid_t *gid)
{
    FILE *f = fopen(PASSWD_FILE, "r");
    char line[1024];
    int found = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *field[7];
        int n = 0;
        char *start = line;

        line[strcspn(line, "\r\n")] = '\0';
        for (char *p = line;; p++) {
            if (*p == ':' || *p == '\0') {
                char saved = *p;

                *p = '\0';
                if (n < 7)
                    field[n++] = start;
                if (saved == '\0')
                    break;
                start = p + 1;
            }
        }
        if (n < 7 || strcmp(field[0], user) != 0)
            continue;
        copy_str(home, home_len, field[5]);
        copy_str(shell, shell_len, field[6]);
        *uid = (uid_t)strtoul(field[2], NULL, 10);
        *gid = (gid_t)strtoul(field[3], NULL, 10);
        found = 1;
        break;
    }
    fclose(f);
    return found;
}

static int password_ok(const char *user, const char *password)
{
    char hash[512];
    char *calc;

    if (!shadow_hash(user, hash, sizeof hash))
        return 0;
    if (!hash[0] || hash[0] == '!' || hash[0] == '*')
        return 0;
    calc = crypt(password, hash);
    return calc && strcmp(calc, hash) == 0;
}

static void set_msg(struct app *a, const char *text, int error)
{
    copy_str(a->msg, sizeof a->msg, text);
    a->msg_error = error;
    a->msg_until = now_ms() + (error ? 6000 : 2500);
    a->shake = error ? 1.0 : 0.0;
    a->dirty = 1;
}

/* start_session - run the session as `user`; returns when it ends. */
static int start_session(const char *user)
{
    char home[256] = "", shell[128] = "";
    uid_t uid = 0;
    gid_t gid = 0;
    pid_t pid;
    int status = 0;

    if (!user_info(user, home, sizeof home, shell, sizeof shell, &uid, &gid))
        return -1;

    pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        const char *display = getenv("DISPLAY");
        const char *xauth = getenv("XAUTHORITY");

        setsid();
        if (chdir(home[0] ? home : "/") != 0)
            (void)!chdir("/");
        setenv("HOME", home, 1);
        setenv("USER", user, 1);
        setenv("LOGNAME", user, 1);
        setenv("SHELL", shell[0] ? shell : "/bin/sh", 1);
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);
        setenv("DISPLAY", display ? display : ":0", 1);
        setenv("XAUTHORITY", xauth ? xauth : XAUTH_FILE, 1);
        setenv("LANG", "C.UTF-8", 1);
        setenv("XDG_SESSION_TYPE", "x11", 1);
        setenv("XDG_CURRENT_DESKTOP", "IceWM", 1);
        setgroups(0, NULL);
        if (setgid(gid) != 0 || setuid(uid) != 0)
            _exit(127);
        execl("/bin/sh", "sh", "-c", SESSION_CMD, (char *)NULL);
        _exit(127);
    }
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    return 0;
}

/* --- X side -------------------------------------------------------------- */

/* draw_x - draw one frame off screen, then copy it in one operation: no
 * tearing and no half-drawn panel in a screenshot. */
static void draw_x(struct app *a)
{
    cairo_surface_t *surface;
    cairo_t *cr;

    if (!a->frame || cairo_image_surface_get_width(a->frame) != a->W ||
        cairo_image_surface_get_height(a->frame) != a->H) {
        if (a->frame)
            cairo_surface_destroy(a->frame);
        a->frame = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, a->W, a->H);
    }
    cr = cairo_create(a->frame);
    paint(a, cr);
    cairo_destroy(cr);

    surface = cairo_xlib_surface_create(a->dpy, a->win,
                                        DefaultVisual(a->dpy, a->screen), a->W,
                                        a->H);
    cr = cairo_create(surface);
    cairo_set_source_surface(cr, a->frame, 0, 0);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);
    XFlush(a->dpy);
    a->dirty = 0;
}

static int hit(struct rect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void update_hot(struct app *a, int x, int y)
{
    int hot = HOT_NONE;

    if (hit(a->r_user, x, y))
        hot = HOT_USER;
    else if (hit(a->r_pass, x, y))
        hot = HOT_PASS;
    else if (hit(a->r_button, x, y))
        hot = HOT_BUTTON;
    else if (hit(a->r_theme, x, y))
        hot = HOT_THEME;
    else
        for (int i = 0; i < 3; i++)
            if (hit(a->r_power[i], x, y))
                hot = HOT_POWER + i;

    a->hot = hot;
    if (a->dpy)
        XDefineCursor(a->dpy, a->win,
                      hot != HOT_NONE ? a->pointer : a->blank);
}

static void submit(struct app *a)
{
    if (a->busy || now_ms() < a->fail_until)
        return;

    a->msg[0] = '\0';
    if (!a->user[0] || !user_exists(a->user) || !a->pass[0]) {
        set_msg(a, a->tx.wrong_password, 1);
        a->fail_until = now_ms() + 700;
        return;
    }
    if (!password_ok(a->user, a->pass)) {
        set_msg(a, a->tx.wrong_password, 1);
        a->fail_until = now_ms() + 800;
        memset(a->pass, 0, sizeof a->pass);
        a->field = 1;
        return;
    }

    a->busy = 1;
    memset(a->pass, 0, sizeof a->pass);
    a->msg[0] = '\0';
    /* The window must not stay above the session: IceWM would decorate it
     * and the desktop would be covered. */
    XUnmapWindow(a->dpy, a->win);
    XSync(a->dpy, False);

    /* The login is not drawn again in this process. Free the pictures, the
     * buffers and the X connection so the session keeps that memory. */
    if (a->frame)
        cairo_surface_destroy(a->frame);
    if (a->bg)
        cairo_surface_destroy(a->bg);
    if (a->logo)
        cairo_surface_destroy(a->logo);
    if (a->mark)
        cairo_surface_destroy(a->mark);
    if (a->avatar)
        cairo_surface_destroy(a->avatar);
    if (a->bg_cache)
        cairo_surface_destroy(a->bg_cache);
    if (a->frost_cache)
        cairo_surface_destroy(a->frost_cache);
    a->frame = a->bg = a->logo = a->mark = a->avatar = NULL;
    a->bg_cache = a->frost_cache = NULL;
    if (a->dpy) {
        XCloseDisplay(a->dpy);
        a->dpy = NULL;
    }
    malloc_trim(0);

    start_session(a->user);
    a->busy = 0;
    /* The session is over: stop X and let s6 start the login again. */
    stop_x();
    exit(0);
}

static void power_action(int which)
{
    pid_t pid = fork();

    if (pid != 0)
        return;
    if (which == 0) {
        execl("/sbin/poweroff", "poweroff", "-f", (char *)NULL);
    } else if (which == 1) {
        execl("/sbin/reboot", "reboot", "-f", (char *)NULL);
    } else {
        int fd = open("/sys/power/state", O_WRONLY);

        if (fd >= 0) {
            if (write(fd, "mem", 3) < 0)
                perror("dino-greeter: suspend");
            close(fd);
        }
    }
    _exit(0);
}

static void key_input(struct app *a, XKeyEvent *ev)
{
    char buf[32];
    KeySym sym = NoSymbol;
    int n = XLookupString(ev, buf, sizeof buf, &sym, NULL);
    char *target = (a->field == 0) ? a->user : a->pass;
    size_t max = (a->field == 0) ? sizeof a->user : sizeof a->pass;

    if (sym == XK_Return || sym == XK_KP_Enter) {
        submit(a);
        return;
    }
    if (sym == XK_Tab) {
        a->field = a->field ? 0 : 1;
        return;
    }
    if (sym == XK_Escape) {
        a->msg[0] = '\0';
        return;
    }
    if (sym == XK_BackSpace) {
        size_t l = strlen(target);

        if (l)
            target[l - 1] = '\0';
        return;
    }
    if (n <= 0)
        return;
    for (int i = 0; i < n; i++) {
        size_t l = strlen(target);

        if ((unsigned char)buf[i] < 32 || l + 1 >= max)
            break;
        target[l] = buf[i];
        target[l + 1] = '\0';
    }
}

static void load_assets(struct app *a)
{
    if (a->bg)
        cairo_surface_destroy(a->bg);
    if (a->logo)
        cairo_surface_destroy(a->logo);
    a->bg = load_png(asset_path(a->light ? WALLPAPER_LIGHT : WALLPAPER_DARK));
    a->logo = load_png(asset_path(a->light ? LOGO_LIGHT : LOGO_DARK));
}

/* --- config --------------------------------------------------------------- */

static void read_config(struct app *a, char *lang, size_t lang_len,
                        char *user, size_t user_len)
{
    char *cfg = read_file(CONFIG_FILE);

    if (!cfg)
        return;
    for (char *line = cfg; line && *line;) {
        char *end = strchr(line, '\n');
        char *eq;
        char buf[256];

        if (end)
            *end = '\0';
        if (*line != '#') {
            eq = strchr(line, '=');
            if (eq) {
                *eq = '\0';
                copy_str(buf, sizeof buf, eq + 1);
                if (!strcmp(line, "lang"))
                    copy_str(lang, lang_len, buf);
                else if (!strcmp(line, "theme"))
                    a->light = !strcmp(buf, "light");
                else if (!strcmp(line, "user"))
                    copy_str(user, user_len, buf);
            }
        }
        line = end ? end + 1 : NULL;
    }
    free(cfg);
}

static void detect_lang(char *out, size_t len)
{
    const char *env = getenv("DINO_LANG");
    char *file;
    char *dot;

    out[0] = '\0';
    if (env && *env)
        copy_str(out, len, env);
    if (!out[0]) {
        file = read_file("/etc/dino/locale");
        if (file) {
            char buf[128];

            copy_str(buf, sizeof buf, file);
            buf[strcspn(buf, "\r\n")] = '\0';
            if (buf[0])
                copy_str(out, len, buf);
            free(file);
        }
    }
    if (!out[0]) {
        env = getenv("LC_ALL");
        if (!env || !*env)
            env = getenv("LANG");
        copy_str(out, len, (env && *env) ? env : "en_US");
    }
    dot = strchr(out, '.');
    if (dot)
        *dot = '\0';
}

static void make_cookie(char *out, size_t len)
{
    unsigned char raw[16];
    int fd = open("/dev/urandom", O_RDONLY);
    size_t i;

    if (fd < 0 || read(fd, raw, sizeof raw) != (ssize_t)sizeof raw) {
        for (i = 0; i < sizeof raw; i++)
            raw[i] = (unsigned char)(rand() & 0xff);
    }
    if (fd >= 0)
        close(fd);
    out[0] = '\0';
    for (i = 0; i < sizeof raw && i * 2 + 2 < len; i++)
        snprintf(out + i * 2, 3, "%02x", raw[i]);
}

static void make_xauth(const char *cookie)
{
    char cmd[300];

    unlink(XAUTH_FILE);
    snprintf(cmd, sizeof cmd, "xauth -q -f %s add :0 MIT-MAGIC-COOKIE-1 %s",
             XAUTH_FILE, cookie);
    if (system(cmd) != 0) {
        fprintf(stderr, "dino-greeter: xauth failed\n");
        return;
    }
    chmod(XAUTH_FILE, 0644);
}

static pid_t g_xpid = -1;

static void stop_x(void)
{
    if (g_xpid <= 0)
        return;
    kill(g_xpid, SIGTERM);
    for (int i = 0; i < 50; i++) {
        int st;

        if (waitpid(g_xpid, &st, WNOHANG) == g_xpid)
            break;
        usleep(100000);
    }
    kill(g_xpid, SIGKILL);
    g_xpid = -1;
    unlink("/tmp/.X11-unix/X0");
    unlink("/tmp/.X0-lock");
}

static pid_t start_x(void)
{
    pid_t pid = fork();

    if (pid != 0)
        return pid;
    execl("/usr/bin/Xorg", "Xorg", ":0", "-auth", XAUTH_FILE, "-nolisten",
          "tcp", "-noreset", "vt1", (char *)NULL);
    execl("/usr/lib/xorg/Xorg", "Xorg", ":0", "-auth", XAUTH_FILE, "-nolisten",
          "tcp", "-noreset", "vt1", (char *)NULL);
    _exit(127);
}

/* --- main ---------------------------------------------------------------- */

static int render_png(struct app *a, const char *path)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, a->W,
                                                    a->H);
    cairo_t *cr = cairo_create(s);

    paint(a, cr);
    cairo_destroy(cr);
    cairo_surface_write_to_png(s, path);
    cairo_surface_destroy(s);
    return 0;
}

int main(int argc, char **argv)
{
    struct app a;
    char lang[64] = "en_US";
    char user[64] = "dino";
    const char *render = NULL;
    const char *force_lang = NULL;
    const char *force_theme = NULL;
    int force_error = 0;
    int force_focus = -1;

    memset(&a, 0, sizeof a);
    a.W = 1024;
    a.H = 768;
    a.field = 1;
    a.last_draw = now_ms();

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--render") && i + 1 < argc)
            render = argv[++i];
        else if (!strcmp(argv[i], "--lang") && i + 1 < argc)
            force_lang = argv[++i];
        else if (!strcmp(argv[i], "--theme") && i + 1 < argc)
            force_theme = argv[++i];
        else if (!strcmp(argv[i], "--user") && i + 1 < argc)
            copy_str(user, sizeof user, argv[++i]);
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) {
            int w = 0, h = 0;

            if (sscanf(argv[i + 1], "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
                a.W = w;
                a.H = h;
            }
            i++;
        } else if (!strcmp(argv[i], "--error")) {
            force_error = 1;
        } else if (!strcmp(argv[i], "--focus") && i + 1 < argc) {
            force_focus = strcmp(argv[i + 1], "password") == 0 ? 1 : 0;
            i++;
        } else if (!strcmp(argv[i], "--help")) {
            printf("usage: dino-greeter [--render FILE] [--theme dark|light]\n"
                   "                    [--lang xx_YY] [--size 1024x768]\n"
                   "                    [--user NAME] [--focus user|password]\n"
                   "                    [--error]\n");
            return 0;
        }
    }

    signal(SIGCHLD, SIG_DFL);
    read_config(&a, lang, sizeof lang, user, sizeof user);
    detect_lang(lang, sizeof lang);
    if (force_lang)
        copy_str(lang, sizeof lang, force_lang);
    if (force_theme)
        a.light = !strcmp(force_theme, "light");

    texts_load(&a.tx, lang);
    copy_str(a.user, sizeof a.user, user);
    load_assets(&a);
    a.mark = load_png(asset_path(MARK));
    a.avatar = load_png(asset_path(AVATAR));

    if (force_focus >= 0) {
        a.field = force_focus;
        if (force_focus == 1)
            copy_str(a.pass, sizeof a.pass, "Dinol1nux2026");
    }
    if (force_error)
        set_msg(&a, a.tx.wrong_password, 1);
    a.hot = (a.field == 1) ? HOT_PASS : HOT_USER;
    a.focus_glow = 1.0;

    if (render)
        return render_png(&a, render);

    /* Live greeter: start X, then show the login. */
    {
        char cookie[64];
        pid_t xpid;

        make_cookie(cookie, sizeof cookie);
        make_xauth(cookie);
        setenv("XAUTHORITY", XAUTH_FILE, 1);
        /* A previous run that was killed can leave a stale lock. */
        if (system("pgrep -x Xorg >/dev/null 2>&1") != 0) {
            unlink("/tmp/.X11-unix/X0");
            unlink("/tmp/.X0-lock");
        }
        xpid = start_x();
        g_xpid = xpid;
        if (xpid < 0) {
            fprintf(stderr, "dino-greeter: cannot start X\n");
            return 1;
        }
        for (int i = 0; i < 100; i++) {
            if (access("/tmp/.X11-unix/X0", F_OK) == 0)
                break;
            usleep(100000);
        }
        a.dpy = XOpenDisplay(":0");
        if (!a.dpy) {
            fprintf(stderr, "dino-greeter: cannot open the display\n");
            stop_x();
            return 1;
        }
        setenv("DISPLAY", ":0", 1);
        a.screen = DefaultScreen(a.dpy);
        a.W = DisplayWidth(a.dpy, a.screen);
        a.H = DisplayHeight(a.dpy, a.screen);

        a.win = XCreateSimpleWindow(a.dpy, RootWindow(a.dpy, a.screen), 0, 0,
                                    (unsigned int)a.W, (unsigned int)a.H, 0,
                                    0, 0);
        XStoreName(a.dpy, a.win, "DinoLinux login");
        XSelectInput(a.dpy, a.win,
                     ExposureMask | KeyPressMask | ButtonPressMask |
                         ButtonReleaseMask | PointerMotionMask |
                         StructureNotifyMask);
        {
            XClassHint hint = { (char *)"dino-greeter", (char *)"DinoGreeter" };

            XSetClassHint(a.dpy, a.win, &hint);
        }
        XMapRaised(a.dpy, a.win);
        XSetInputFocus(a.dpy, a.win, RevertToPointerRoot, CurrentTime);
        a.blank = XCreateFontCursor(a.dpy, XC_left_ptr);
        a.pointer = XCreateFontCursor(a.dpy, XC_hand2);
        XDefineCursor(a.dpy, a.win, a.blank);
        a.caret_phase = now_ms() / 530.0;
        a.dirty = 1;
        XFlush(a.dpy);

        compute_layout(&a);
        for (;;) {
            fd_set fds;
            struct timeval tv;
            int xfd = ConnectionNumber(a.dpy);

            while (XPending(a.dpy)) {
                XEvent ev;

                XNextEvent(a.dpy, &ev);
                a.dirty = 1;
                switch (ev.type) {
                case Expose:
                    draw_x(&a);
                    break;
                case ConfigureNotify:
                    a.W = ev.xconfigure.width;
                    a.H = ev.xconfigure.height;
                    compute_layout(&a);
                    break;
                case MotionNotify:
                    update_hot(&a, ev.xmotion.x, ev.xmotion.y);
                    break;
                case ButtonPress:
                    if (ev.xbutton.button != 1)
                        break;
                    update_hot(&a, ev.xbutton.x, ev.xbutton.y);
                    if (a.hot == HOT_BUTTON)
                        a.press = 1.0;
                    else if (a.hot == HOT_USER || a.hot == HOT_PASS)
                        a.field = (a.hot == HOT_PASS);
                    else if (a.hot == HOT_THEME) {
                        a.light = !a.light;
                        load_assets(&a);
                    }
                    break;
                case ButtonRelease:
                    if (ev.xbutton.button != 1)
                        break;
                    if (a.press > 0) {
                        a.press = 0;
                        if (a.hot == HOT_BUTTON)
                            submit(&a);
                    } else if (a.hot == HOT_POWER) {
                        power_action(0);
                    } else if (a.hot == HOT_REBOOT) {
                        power_action(1);
                    } else if (a.hot == HOT_SUSPEND) {
                        power_action(2);
                    }
                    break;
                case KeyPress:
                    key_input(&a, &ev.xkey);
                    break;
                default:
                    break;
                }
            }
            {
                /* Too many redraws waste CPU; blink the caret only. */
                double blink = now_ms() / 530.0;

                if ((int)blink != (int)a.caret_phase) {
                    a.caret_phase = blink;
                    if (a.field == 1)
                        a.dirty = 1;
                }
            }
            animate(&a);
            if (a.dirty)
                draw_x(&a);

            FD_ZERO(&fds);
            FD_SET(xfd, &fds);
            tv.tv_sec = 0;
            tv.tv_usec = 40000;
            select(xfd + 1, &fds, NULL, NULL, &tv);
        }
    }
}
