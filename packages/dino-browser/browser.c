/* dino-browser - the DinoLinux web browser.
 *
 * A small GTK3 client around WebKitGTK 4.1: WebKit does the web engine,
 * this program only adds the DinoLinux interface and the browser basics
 * (tabs, history, bookmarks, downloads, zoom, find in page).
 *
 * No web engine, HTML parser or renderer lives here.
 * Palette: branding/palette/palette.json.
 */
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define HOME_PAGE "file:///usr/share/dino/browser/home.html"
#define SEARCH_URL "https://duckduckgo.com/?q="
#define APP_NAME "Dino Browser"
#define MAX_HISTORY 500

typedef struct {
    char *url;
    char *title;
    gint64 when;
} Item;

typedef struct {
    GtkWidget *window;
    GtkWidget *notebook;
    GtkWidget *entry;
    GtkWidget *back_btn;
    GtkWidget *fwd_btn;
    GtkWidget *reload_btn;
    GtkWidget *star_btn;
    GtkWidget *find_bar;
    GtkWidget *find_entry;
    GtkWidget *find_status;
    GtkWidget *downloads_window;
    GtkWidget *history_window;
    GtkWidget *bookmarks_window;
    GtkListStore *downloads_store;
    WebKitWebContext *context;
    WebKitSettings *settings;
    GPtrArray *bookmarks;
    GPtrArray *history;
    char *bookmarks_file;
    char *history_file;
    double zoom;
    gboolean updating;
} Browser;

typedef struct {
    Browser *b;
    GtkTreeIter iter;
} DownloadCtx;

typedef struct {
    Browser *b;
    gboolean bookmarks;
} ListCtx;

/* --- storage -------------------------------------------------------------- */

static char *item_clean(const char *s)
{
    char *out = g_strdup(s ? s : "");
    for (char *p = out; *p; p++)
        if (*p == '\t' || *p == '\n' || *p == '\r')
            *p = ' ';
    return out;
}

static Item *item_new(const char *url, const char *title, gint64 when)
{
    Item *it = g_new0(Item, 1);
    it->url = g_strdup(url ? url : "");
    it->title = item_clean(title && title[0] ? title : url);
    it->when = when;
    return it;
}

static void item_free(gpointer p)
{
    Item *it = p;
    if (!it)
        return;
    g_free(it->url);
    g_free(it->title);
    g_free(it);
}

static GPtrArray *items_load(const char *path, gboolean history)
{
    GPtrArray *a = g_ptr_array_new_with_free_func(item_free);
    char *data = NULL;
    if (!g_file_get_contents(path, &data, NULL, NULL))
        return a;
    char **lines = g_strsplit(data, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        if (!lines[i][0])
            continue;
        char **f = g_strsplit(lines[i], "\t", 3);
        if (history && f[0] && f[1] && f[2])
            g_ptr_array_add(a, item_new(f[1], f[2], g_ascii_strtoll(f[0], NULL, 10)));
        else if (!history && f[0] && f[1])
            g_ptr_array_add(a, item_new(f[0], f[1], 0));
        g_strfreev(f);
    }
    g_strfreev(lines);
    g_free(data);
    return a;
}

static void items_save(GPtrArray *a, const char *path, gboolean history)
{
    GString *s = g_string_new(NULL);
    for (guint i = 0; i < a->len; i++) {
        Item *it = g_ptr_array_index(a, i);
        if (history)
            g_string_append_printf(s, "%" G_GINT64_FORMAT "\t%s\t%s\n",
                                   it->when, it->url, it->title);
        else
            g_string_append_printf(s, "%s\t%s\n", it->url, it->title);
    }
    g_file_set_contents(path, s->str, (gssize)s->len, NULL);
    g_string_free(s, TRUE);
}

static int find_item(GPtrArray *a, const char *url)
{
    if (!url)
        return -1;
    for (guint i = 0; i < a->len; i++) {
        Item *it = g_ptr_array_index(a, i);
        if (!strcmp(it->url, url))
            return (int)i;
    }
    return -1;
}

static void history_add(Browser *b, const char *url, const char *title)
{
    if (!url || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)))
        return;
    int old = find_item(b->history, url);
    if (old >= 0)
        g_ptr_array_remove_index(b->history, (guint)old);
    g_ptr_array_insert(b->history, 0, item_new(url, title ? title : url, g_get_real_time()));
    while (b->history->len > MAX_HISTORY)
        g_ptr_array_remove_index(b->history, b->history->len - 1);
    items_save(b->history, b->history_file, TRUE);
}

static gboolean is_bookmarked(Browser *b, const char *url)
{
    return find_item(b->bookmarks, url) >= 0;
}

/* --- tabs and navigation -------------------------------------------------- */

static WebKitWebView *current_view(Browser *b)
{
    int idx = gtk_notebook_get_current_page(GTK_NOTEBOOK(b->notebook));
    if (idx < 0)
        return NULL;
    return WEBKIT_WEB_VIEW(gtk_notebook_get_nth_page(GTK_NOTEBOOK(b->notebook), idx));
}

static void update_toolbar(Browser *b);

static void find_run(Browser *b);

static void close_tab(Browser *b, WebKitWebView *view)
{
    int idx = gtk_notebook_page_num(GTK_NOTEBOOK(b->notebook), GTK_WIDGET(view));
    if (idx < 0)
        return;
    if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(b->notebook)) == 1) {
        gtk_widget_destroy(b->window);
        return;
    }
    gtk_notebook_remove_page(GTK_NOTEBOOK(b->notebook), idx);
    update_toolbar(b);
}

static void tab_close_clicked(GtkButton *btn, gpointer data)
{
    (void)btn;
    Browser *b = g_object_get_data(G_OBJECT(data), "browser");
    close_tab(b, WEBKIT_WEB_VIEW(data));
}

static gboolean find_visible(Browser *b)
{
    return gtk_widget_get_visible(b->find_bar);
}

static void find_close(Browser *b)
{
    WebKitWebView *v = current_view(b);
    if (v) {
        WebKitFindController *fc = webkit_web_view_get_find_controller(v);
        webkit_find_controller_search_finish(fc);
    }
    gtk_widget_hide(b->find_bar);
    gtk_label_set_text(GTK_LABEL(b->find_status), "");
    if (v)
        gtk_widget_grab_focus(GTK_WIDGET(v));
}

static void on_found_text(WebKitFindController *fc, guint count, gpointer data)
{
    (void)fc;
    Browser *b = data;
    char buf[64];
    snprintf(buf, sizeof buf, "%u match%s", count, count == 1 ? "" : "es");
    gtk_label_set_text(GTK_LABEL(b->find_status), buf);
}

static void on_failed_text(WebKitFindController *fc, gpointer data)
{
    (void)fc;
    Browser *b = data;
    gtk_label_set_text(GTK_LABEL(b->find_status), "No matches");
}

static void find_run(Browser *b)
{
    WebKitWebView *v = current_view(b);
    if (!v)
        return;
    const char *q = gtk_entry_get_text(GTK_ENTRY(b->find_entry));
    WebKitFindController *fc = webkit_web_view_get_find_controller(v);
    if (!q || !q[0]) {
        webkit_find_controller_search_finish(fc);
        gtk_label_set_text(GTK_LABEL(b->find_status), "");
        return;
    }
    webkit_find_controller_search(fc, q,
        WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND,
        G_MAXUINT);
}

static void find_show(Browser *b)
{
    gtk_widget_show_all(b->find_bar);
    gtk_widget_grab_focus(b->find_entry);
    gtk_editable_select_region(GTK_EDITABLE(b->find_entry), 0, -1);
    const char *q = gtk_entry_get_text(GTK_ENTRY(b->find_entry));
    if (q && q[0])
        find_run(b);
}

static void on_find_changed(GtkEditable *ed, gpointer data)
{
    (void)ed;
    find_run(data);
}

static void on_find_next(GtkButton *btn, gpointer data)
{
    (void)btn;
    Browser *b = data;
    WebKitWebView *v = current_view(b);
    if (v) {
        WebKitFindController *fc = webkit_web_view_get_find_controller(v);
        webkit_find_controller_search_next(fc);
    }
}

static void on_find_prev(GtkButton *btn, gpointer data)
{
    (void)btn;
    Browser *b = data;
    WebKitWebView *v = current_view(b);
    if (v) {
        WebKitFindController *fc = webkit_web_view_get_find_controller(v);
        webkit_find_controller_search_previous(fc);
    }
}

static void on_find_close(GtkButton *btn, gpointer data)
{
    (void)btn;
    find_close(data);
}

static gboolean on_find_key(GtkWidget *w, GdkEventKey *ev, gpointer data)
{
    (void)w;
    Browser *b = data;
    if (ev->keyval == GDK_KEY_Escape) {
        find_close(b);
        return TRUE;
    }
    if (ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter) {
        WebKitWebView *v = current_view(b);
        if (v) {
            WebKitFindController *fc = webkit_web_view_get_find_controller(v);
            if (ev->state & GDK_SHIFT_MASK)
                webkit_find_controller_search_previous(fc);
            else
                webkit_find_controller_search_next(fc);
        }
        return TRUE;
    }
    return FALSE;
}

static void on_load_changed(WebKitWebView *view, WebKitLoadEvent ev, gpointer data)
{
    (void)view;
    Browser *b = data;
    update_toolbar(b);
    if (ev == WEBKIT_LOAD_FINISHED)
        history_add(b, webkit_web_view_get_uri(view), webkit_web_view_get_title(view));
}

static void on_title_changed(GObject *obj, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    Browser *b = data;
    WebKitWebView *view = WEBKIT_WEB_VIEW(obj);
    const char *title = webkit_web_view_get_title(view);
    GtkWidget *label = g_object_get_data(G_OBJECT(view), "tab-label");
    if (label)
        gtk_label_set_text(GTK_LABEL(label), title && title[0] ? title : "New Tab");
    if (view == current_view(b))
        update_toolbar(b);
}

static void on_uri_changed(GObject *obj, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    Browser *b = data;
    WebKitWebView *view = WEBKIT_WEB_VIEW(obj);
    if (view == current_view(b) && !b->updating) {
        const char *uri = webkit_web_view_get_uri(view);
        gtk_entry_set_text(GTK_ENTRY(b->entry), uri ? uri : "");
        update_toolbar(b);
    }
}

static WebKitWebView *add_tab(Browser *b, const char *uri, gboolean select);

static WebKitWebView *on_create(WebKitWebView *web, WebKitNavigationAction *act,
                                gpointer data)
{
    (void)web;
    Browser *b = data;
    WebKitURIRequest *req = webkit_navigation_action_get_request(act);
    const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;
    return add_tab(b, uri && uri[0] ? uri : HOME_PAGE, TRUE);
}

static WebKitWebView *add_tab(Browser *b, const char *uri, gboolean select)
{
    WebKitWebView *view = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW,
        "web-context", b->context, "settings", b->settings, NULL));
    GdkRGBA bg = { 0.086, 0.106, 0.133, 1.0 };
    webkit_web_view_set_background_color(view, &bg);
    webkit_web_view_set_zoom_level(view, b->zoom);

    GtkWidget *tabbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *label = gtk_label_new("New Tab");
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_width_chars(GTK_LABEL(label), 14);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 18);
    GtkWidget *close = gtk_button_new_with_label("×");
    gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
    gtk_widget_set_focus_on_click(close, FALSE);
    gtk_widget_set_tooltip_text(close, "Close tab");
    gtk_box_pack_start(GTK_BOX(tabbox), label, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(tabbox), close, FALSE, FALSE, 0);
    gtk_widget_show_all(tabbox);

    g_object_set_data(G_OBJECT(view), "browser", b);
    g_object_set_data(G_OBJECT(view), "tab-label", label);
    g_object_set_data(G_OBJECT(close), "browser", b);
    g_signal_connect(close, "clicked", G_CALLBACK(tab_close_clicked), view);

    g_signal_connect(view, "notify::title", G_CALLBACK(on_title_changed), b);
    g_signal_connect(view, "notify::uri", G_CALLBACK(on_uri_changed), b);
    g_signal_connect(view, "load-changed", G_CALLBACK(on_load_changed), b);
    g_signal_connect(view, "create", G_CALLBACK(on_create), b);

    WebKitFindController *fc = webkit_web_view_get_find_controller(view);
    g_signal_connect(fc, "found-text", G_CALLBACK(on_found_text), b);
    g_signal_connect(fc, "failed-to-find-text", G_CALLBACK(on_failed_text), b);

    int page = gtk_notebook_append_page(GTK_NOTEBOOK(b->notebook),
                                        GTK_WIDGET(view), tabbox);
    gtk_widget_show(GTK_WIDGET(view));
    gtk_widget_show_all(tabbox);
    if (select)
        gtk_notebook_set_current_page(GTK_NOTEBOOK(b->notebook), page);
    webkit_web_view_load_uri(view, uri && uri[0] ? uri : HOME_PAGE);
    update_toolbar(b);
    return view;
}

static void normalize_url(const char *in, char *out, size_t n)
{
    char *s = g_strstrip(g_strdup(in ? in : ""));
    if (!s[0]) {
        g_strlcpy(out, HOME_PAGE, n);
        g_free(s);
        return;
    }
    if (!strncmp(s, "http://", 7) || !strncmp(s, "https://", 8) ||
        !strncmp(s, "file://", 7) || !strncmp(s, "about:", 6) ||
        !strncmp(s, "data:", 5) || !strncmp(s, "webkit-pdfjs-viewer:", 21)) {
        g_strlcpy(out, s, n);
    } else if (s[0] == '/') {
        char *u = g_filename_to_uri(s, NULL, NULL);
        g_strlcpy(out, u ? u : HOME_PAGE, n);
        g_free(u);
    } else if (strchr(s, ' ') || !strchr(s, '.')) {
        char *q = g_uri_escape_string(s, NULL, TRUE);
        g_snprintf(out, n, "%s%s", SEARCH_URL, q ? q : "");
        g_free(q);
    } else {
        g_snprintf(out, n, "https://%s", s);
    }
    g_free(s);
}

static void navigate(Browser *b, const char *input)
{
    WebKitWebView *v = current_view(b);
    if (!v) {
        add_tab(b, input, TRUE);
        return;
    }
    char url[4096];
    normalize_url(input, url, sizeof url);
    webkit_web_view_load_uri(v, url);
    gtk_widget_grab_focus(GTK_WIDGET(v));
}

static void on_entry_activate(GtkEntry *entry, gpointer data)
{
    Browser *b = data;
    if (b->updating)
        return;
    navigate(b, gtk_entry_get_text(entry));
}

static void on_back(GtkButton *btn, gpointer data)
{
    (void)btn;
    WebKitWebView *v = current_view(data);
    if (v && webkit_web_view_can_go_back(v))
        webkit_web_view_go_back(v);
}

static void on_forward(GtkButton *btn, gpointer data)
{
    (void)btn;
    WebKitWebView *v = current_view(data);
    if (v && webkit_web_view_can_go_forward(v))
        webkit_web_view_go_forward(v);
}

static void on_reload(GtkButton *btn, gpointer data)
{
    (void)btn;
    WebKitWebView *v = current_view(data);
    if (!v)
        return;
    if (webkit_web_view_is_loading(v))
        webkit_web_view_stop_loading(v);
    else
        webkit_web_view_reload(v);
}

static void on_home(GtkButton *btn, gpointer data)
{
    (void)btn;
    navigate(data, HOME_PAGE);
}

static void save_bookmarks(Browser *b)
{
    items_save(b->bookmarks, b->bookmarks_file, FALSE);
}

static void toggle_bookmark(Browser *b)
{
    WebKitWebView *v = current_view(b);
    if (!v)
        return;
    const char *uri = webkit_web_view_get_uri(v);
    if (!uri) {
        const char *text = gtk_entry_get_text(GTK_ENTRY(b->entry));
        if (text && text[0])
            uri = text;
    }
    if (!uri || !uri[0])
        return;
    int idx = find_item(b->bookmarks, uri);
    if (idx >= 0) {
        g_ptr_array_remove_index(b->bookmarks, (guint)idx);
    } else {
        const char *title = webkit_web_view_get_title(v);
        g_ptr_array_insert(b->bookmarks, 0, item_new(uri, title ? title : uri, 0));
    }
    save_bookmarks(b);
    update_toolbar(b);
}

static void on_star(GtkButton *btn, gpointer data)
{
    (void)btn;
    toggle_bookmark(data);
}

static void set_zoom(Browser *b, double z)
{
    if (z < 0.5)
        z = 0.5;
    if (z > 3.0)
        z = 3.0;
    b->zoom = z;
    WebKitWebView *v = current_view(b);
    if (v)
        webkit_web_view_set_zoom_level(v, z);
}

static void zoom_in(Browser *b)
{
    WebKitWebView *v = current_view(b);
    double z = v ? webkit_web_view_get_zoom_level(v) : b->zoom;
    set_zoom(b, z + 0.1);
}

static void zoom_out(Browser *b)
{
    WebKitWebView *v = current_view(b);
    double z = v ? webkit_web_view_get_zoom_level(v) : b->zoom;
    set_zoom(b, z - 0.1);
}

static void zoom_reset(Browser *b)
{
    set_zoom(b, 1.0);
}

static void update_toolbar(Browser *b)
{
    WebKitWebView *v = current_view(b);
    if (!v || !b->entry)
        return;
    const char *uri = webkit_web_view_get_uri(v);
    const char *title = webkit_web_view_get_title(v);
    b->updating = TRUE;
    if (gtk_entry_get_text(GTK_ENTRY(b->entry)) &&
        g_strcmp0(gtk_entry_get_text(GTK_ENTRY(b->entry)), uri ? uri : "") != 0)
        gtk_entry_set_text(GTK_ENTRY(b->entry), uri ? uri : "");
    b->updating = FALSE;
    gtk_widget_set_sensitive(b->back_btn, webkit_web_view_can_go_back(v));
    gtk_widget_set_sensitive(b->fwd_btn, webkit_web_view_can_go_forward(v));
    gtk_button_set_label(GTK_BUTTON(b->reload_btn),
                         webkit_web_view_is_loading(v) ? "✕" : "↻");
    GtkStyleContext *sc = gtk_widget_get_style_context(b->star_btn);
    if (uri && is_bookmarked(b, uri)) {
        gtk_button_set_label(GTK_BUTTON(b->star_btn), "★");
        gtk_style_context_add_class(sc, "star-on");
    } else {
        gtk_button_set_label(GTK_BUTTON(b->star_btn), "☆");
        gtk_style_context_remove_class(sc, "star-on");
    }
    char win_title[512];
    if (title && title[0] && strcmp(title, APP_NAME) != 0)
        g_snprintf(win_title, sizeof win_title, "%s — %s", title, APP_NAME);
    else
        g_snprintf(win_title, sizeof win_title, "%s", APP_NAME);
    gtk_window_set_title(GTK_WINDOW(b->window), win_title);
}

static void on_switch_page(GtkNotebook *nb, GtkWidget *page, guint num, gpointer data)
{
    (void)nb; (void)page; (void)num;
    Browser *b = data;
    update_toolbar(b);
    if (find_visible(b))
        find_run(b);
}

/* --- downloads ------------------------------------------------------------ */

static char *unique_path(const char *dir, const char *name)
{
    char *path = g_build_filename(dir, name, NULL);
    if (!g_file_test(path, G_FILE_TEST_EXISTS))
        return path;
    g_free(path);
    const char *dot = strrchr(name, '.');
    char *base = dot ? g_strndup(name, (gsize)(dot - name)) : g_strdup(name);
    const char *ext = dot ? dot : "";
    for (int i = 1; i < 1000; i++) {
        char *cand = g_strdup_printf("%s (%d)%s", base, i, ext);
        path = g_build_filename(dir, cand, NULL);
        g_free(cand);
        if (!g_file_test(path, G_FILE_TEST_EXISTS))
            break;
        g_free(path);
        path = NULL;
    }
    g_free(base);
    if (!path)
        path = g_build_filename(dir, name, NULL);
    return path;
}

static void on_download_progress(GObject *obj, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    DownloadCtx *ctx = data;
    if (!ctx->b->downloads_store)
        return;
    double p = webkit_download_get_estimated_progress(WEBKIT_DOWNLOAD(obj));
    if (p < 0)
        p = 0;
    char buf[64];
    g_snprintf(buf, sizeof buf, "Downloading %d%%", (int)(p * 100.0));
    gtk_list_store_set(ctx->b->downloads_store, &ctx->iter, 1, buf, -1);
}

static void on_download_finished(GObject *obj, gpointer data)
{
    (void)obj;
    DownloadCtx *ctx = data;
    if (ctx->b->downloads_store)
        gtk_list_store_set(ctx->b->downloads_store, &ctx->iter,
                           1, "Done", -1);
}

static void on_download_failed(GObject *obj, GError *err, gpointer data)
{
    (void)obj; (void)err;
    DownloadCtx *ctx = data;
    if (ctx->b->downloads_store)
        gtk_list_store_set(ctx->b->downloads_store, &ctx->iter,
                           1, "Failed", -1);
}

static char *download_name(WebKitDownload *dl)
{
    WebKitURIResponse *resp = webkit_download_get_response(dl);
    const char *suggested = resp ? webkit_uri_response_get_suggested_filename(resp) : NULL;
    if (suggested && suggested[0]) {
        char *base = g_path_get_basename(suggested);
        if (base[0] && strcmp(base, "/") && strcmp(base, ".") && strcmp(base, ".."))
            return base;
        g_free(base);
    }
    WebKitURIRequest *req = webkit_download_get_request(dl);
    const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;
    if (uri && uri[0]) {
        const char *q = strchr(uri, '?');
        char *clean = q ? g_strndup(uri, (gsize)(q - uri)) : g_strdup(uri);
        char *base = g_path_get_basename(clean);
        g_free(clean);
        if (base[0] && strcmp(base, "/") && strcmp(base, ".") && strcmp(base, ".."))
            return base;
        g_free(base);
    }
    return g_strdup("download");
}

static void on_download_started(WebKitWebContext *ctx_web, WebKitDownload *dl,
                                gpointer data)
{
    (void)ctx_web;
    Browser *b = data;
    char *suggested = download_name(dl);
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    char *fallback = NULL;
    if (!dir || !dir[0]) {
        fallback = g_build_filename(g_get_home_dir(), "Downloads", NULL);
        dir = fallback;
    }
    g_mkdir_with_parents(dir, 0755);
    char *path = unique_path(dir, suggested);
    char *dest = g_filename_to_uri(path, NULL, NULL);
    if (dest)
        webkit_download_set_destination(dl, dest);
    GtkTreeIter iter;
    gtk_list_store_append(b->downloads_store, &iter);
    gtk_list_store_set(b->downloads_store, &iter,
                       0, suggested, 1, "Downloading...", 2, path, -1);
    g_free(suggested);
    DownloadCtx *dctx = g_new0(DownloadCtx, 1);
    dctx->b = b;
    dctx->iter = iter;
    g_object_set_data_full(G_OBJECT(dl), "dino-download-ctx", dctx, g_free);
    g_signal_connect(dl, "notify::estimated-progress",
                     G_CALLBACK(on_download_progress), dctx);
    g_signal_connect(dl, "finished", G_CALLBACK(on_download_finished), dctx);
    g_signal_connect(dl, "failed", G_CALLBACK(on_download_failed), dctx);
    g_free(fallback);
    g_free(path);
    g_free(dest);
}

static void downloads_open_dir(GtkButton *btn, gpointer data)
{
    (void)btn;
    (void)data;
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    char *fallback = NULL;
    if (!dir || !dir[0]) {
        fallback = g_build_filename(g_get_home_dir(), "Downloads", NULL);
        dir = fallback;
    }
    g_mkdir_with_parents(dir, 0755);
    char *cmd = g_strdup_printf("pcmanfm '%s'", dir);
    if (g_spawn_command_line_async(cmd, NULL) == FALSE) {
        /* ignore: no file manager available */
    }
    g_free(cmd);
    g_free(fallback);
}

static void show_downloads(Browser *b)
{
    if (b->downloads_window) {
        gtk_window_present(GTK_WINDOW(b->downloads_window));
        return;
    }
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Downloads — Dino Browser");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(b->window));
    gtk_window_set_default_size(GTK_WINDOW(win), 640, 360);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);

    GtkListStore *store = g_object_ref(b->downloads_store);
    GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    const char *titles[3] = { "File", "Status", "Saved to" };
    for (int i = 0; i < 3; i++) {
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(
            titles[i], r, "text", i, NULL);
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(tree), c);
    }
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), tree);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *open = gtk_button_new_with_label("Open Downloads folder");
    GtkWidget *close = gtk_button_new_with_label("Close");
    g_signal_connect(open, "clicked", G_CALLBACK(downloads_open_dir), b);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_widget_destroy), win);
    gtk_box_pack_start(GTK_BOX(row), open, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(row), close, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), box);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_widget_destroyed),
                     &b->downloads_window);
    b->downloads_window = win;
    g_object_unref(store);
    gtk_widget_show_all(box);
    gtk_widget_show(win);
    gtk_window_present(GTK_WINDOW(win));
}

/* --- history and bookmarks windows ---------------------------------------- */

static void list_open_selected(GtkWidget *tree)
{
    Browser *b = g_object_get_data(G_OBJECT(tree), "browser");
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(tree));
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(sel, &model, &iter))
        return;
    char *url = NULL;
    gtk_tree_model_get(model, &iter, 1, &url, -1);
    if (url && url[0]) {
        navigate(b, url);
        gtk_window_present(GTK_WINDOW(b->window));
    }
    g_free(url);
}

static void on_list_open(GtkButton *btn, gpointer data)
{
    (void)btn;
    list_open_selected(GTK_WIDGET(data));
}

static void on_list_row_activated(GtkTreeView *tree, GtkTreePath *path,
                                  GtkTreeViewColumn *col, gpointer data)
{
    (void)path; (void)col; (void)data;
    list_open_selected(GTK_WIDGET(tree));
}

static void on_list_delete(GtkButton *btn, gpointer data)
{
    (void)btn;
    GtkWidget *tree = GTK_WIDGET(data);
    Browser *b = g_object_get_data(G_OBJECT(tree), "browser");
    gboolean bookmarks = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(tree), "is-bookmarks"));
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(tree));
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(sel, &model, &iter))
        return;
    char *url = NULL;
    gtk_tree_model_get(model, &iter, 1, &url, -1);
    GPtrArray *arr = bookmarks ? b->bookmarks : b->history;
    int idx = find_item(arr, url);
    if (idx >= 0)
        g_ptr_array_remove_index(arr, (guint)idx);
    if (bookmarks)
        items_save(arr, b->bookmarks_file, FALSE);
    else
        items_save(arr, b->history_file, TRUE);
    gtk_list_store_remove(GTK_LIST_STORE(model), &iter);
    g_free(url);
    if (bookmarks)
        update_toolbar(b);
}

static void on_list_clear(GtkButton *btn, gpointer data)
{
    (void)btn;
    GtkWidget *tree = GTK_WIDGET(data);
    Browser *b = g_object_get_data(G_OBJECT(tree), "browser");
    gboolean bookmarks = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(tree), "is-bookmarks"));
    GPtrArray *arr = bookmarks ? b->bookmarks : b->history;
    g_ptr_array_set_size(arr, 0);
    if (bookmarks)
        items_save(arr, b->bookmarks_file, FALSE);
    else
        items_save(arr, b->history_file, TRUE);
    gtk_list_store_clear(GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(tree))));
    if (bookmarks)
        update_toolbar(b);
}

static void show_list_window(Browser *b, gboolean bookmarks)
{
    GtkWidget **winp = bookmarks ? &b->bookmarks_window : &b->history_window;
    if (*winp) {
        gtk_window_present(GTK_WINDOW(*winp));
        return;
    }
    GPtrArray *arr = bookmarks ? b->bookmarks : b->history;
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), bookmarks ? "Bookmarks — Dino Browser"
                                                   : "History — Dino Browser");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(b->window));
    gtk_window_set_default_size(GTK_WINDOW(win), 720, 480);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);

    GtkListStore *store = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING);
    for (guint i = 0; i < arr->len; i++) {
        Item *it = g_ptr_array_index(arr, i);
        gtk_list_store_insert_with_values(store, NULL, -1,
            0, it->title, 1, it->url, -1);
    }
    GtkWidget *tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    g_object_unref(store);
    GtkCellRenderer *r1 = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *c1 = gtk_tree_view_column_new_with_attributes(
        "Title", r1, "text", 0, NULL);
    gtk_tree_view_column_set_expand(c1, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tree), c1);
    GtkCellRenderer *r2 = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *c2 = gtk_tree_view_column_new_with_attributes(
        "Address", r2, "text", 1, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tree), c2);

    g_object_set_data(G_OBJECT(tree), "browser", b);
    g_object_set_data(G_OBJECT(tree), "is-bookmarks", GINT_TO_POINTER(bookmarks));
    g_signal_connect(tree, "row-activated", G_CALLBACK(on_list_row_activated), b);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), tree);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *open = gtk_button_new_with_label("Open");
    GtkWidget *del = gtk_button_new_with_label("Delete");
    GtkWidget *clear = gtk_button_new_with_label(bookmarks ? "Clear all" : "Clear history");
    GtkWidget *close = gtk_button_new_with_label("Close");
    g_signal_connect(open, "clicked", G_CALLBACK(on_list_open), tree);
    g_signal_connect(del, "clicked", G_CALLBACK(on_list_delete), tree);
    g_signal_connect(clear, "clicked", G_CALLBACK(on_list_clear), tree);
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_widget_destroy), win);
    gtk_box_pack_start(GTK_BOX(row), open, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), del, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), clear, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(row), close, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), box);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_widget_destroyed), winp);
    *winp = win;
    gtk_widget_show_all(box);
    gtk_widget_show(win);
    gtk_window_present(GTK_WINDOW(win));
}

/* --- editing and menu ----------------------------------------------------- */

static void on_copy(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    WebKitWebView *v = current_view(data);
    if (v)
        webkit_web_view_execute_editing_command(v, WEBKIT_EDITING_COMMAND_COPY);
}

static void on_paste(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    WebKitWebView *v = current_view(data);
    if (v)
        webkit_web_view_execute_editing_command(v, WEBKIT_EDITING_COMMAND_PASTE);
}

static void on_cut(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    WebKitWebView *v = current_view(data);
    if (v)
        webkit_web_view_execute_editing_command(v, WEBKIT_EDITING_COMMAND_CUT);
}

static void on_select_all(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    WebKitWebView *v = current_view(data);
    if (v)
        webkit_web_view_execute_editing_command(v, WEBKIT_EDITING_COMMAND_SELECT_ALL);
}

static void on_new_tab(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    Browser *b = data;
    add_tab(b, HOME_PAGE, TRUE);
    gtk_widget_grab_focus(b->entry);
    gtk_editable_select_region(GTK_EDITABLE(b->entry), 0, -1);
}

static void on_close_tab(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    Browser *b = data;
    WebKitWebView *v = current_view(b);
    if (v)
        close_tab(b, v);
}

static void on_find_menu(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    find_show(data);
}

static void on_zoom_in(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    zoom_in(data);
}

static void on_zoom_out(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    zoom_out(data);
}

static void on_zoom_reset(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    zoom_reset(data);
}

static void on_history(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    show_list_window(data, FALSE);
}

static void on_bookmarks(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    show_list_window(data, TRUE);
}

static void on_downloads(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    show_downloads(data);
}

static void on_home_menu(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    navigate(data, HOME_PAGE);
}

static void on_quit(GtkMenuItem *mi, gpointer data)
{
    (void)mi;
    Browser *b = data;
    gtk_widget_destroy(b->window);
}

static GtkWidget *add_menu_item(GtkWidget *menu, const char *label, GCallback cb,
                                Browser *b)
{
    GtkWidget *item = gtk_menu_item_new_with_label(label);
    g_signal_connect(item, "activate", cb, b);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    return item;
}

static void on_menu_button(GtkButton *btn, gpointer data)
{
    Browser *b = data;
    GtkWidget *menu = gtk_menu_new();
    add_menu_item(menu, "New Tab          Ctrl+T", G_CALLBACK(on_new_tab), b);
    add_menu_item(menu, "Close Tab        Ctrl+W", G_CALLBACK(on_close_tab), b);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    add_menu_item(menu, "Bookmarks        Ctrl+B", G_CALLBACK(on_bookmarks), b);
    add_menu_item(menu, "History          Ctrl+H", G_CALLBACK(on_history), b);
    add_menu_item(menu, "Downloads        Ctrl+J", G_CALLBACK(on_downloads), b);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    add_menu_item(menu, "Find in Page     Ctrl+F", G_CALLBACK(on_find_menu), b);
    add_menu_item(menu, "Zoom In          Ctrl++", G_CALLBACK(on_zoom_in), b);
    add_menu_item(menu, "Zoom Out         Ctrl+-", G_CALLBACK(on_zoom_out), b);
    add_menu_item(menu, "Reset Zoom       Ctrl+0", G_CALLBACK(on_zoom_reset), b);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    add_menu_item(menu, "Cut", G_CALLBACK(on_cut), b);
    add_menu_item(menu, "Copy", G_CALLBACK(on_copy), b);
    add_menu_item(menu, "Paste", G_CALLBACK(on_paste), b);
    add_menu_item(menu, "Select All", G_CALLBACK(on_select_all), b);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    add_menu_item(menu, "Home Page", G_CALLBACK(on_home_menu), b);
    add_menu_item(menu, "Quit", G_CALLBACK(on_quit), b);
    gtk_widget_show_all(menu);
    gtk_menu_attach_to_widget(GTK_MENU(menu), GTK_WIDGET(btn), NULL);
    gtk_menu_popup_at_widget(GTK_MENU(menu), GTK_WIDGET(btn),
                             GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, NULL);
}

static gboolean on_key_press(GtkWidget *w, GdkEventKey *ev, gpointer data)
{
    (void)w;
    Browser *b = data;
    guint mods = ev->state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK);
    if (find_visible(b) && ev->keyval == GDK_KEY_Escape) {
        find_close(b);
        return TRUE;
    }
    if ((mods & GDK_MOD1_MASK) && !(mods & GDK_CONTROL_MASK)) {
        if (ev->keyval == GDK_KEY_Left) {
            WebKitWebView *v = current_view(b);
            if (v && webkit_web_view_can_go_back(v))
                webkit_web_view_go_back(v);
            return TRUE;
        }
        if (ev->keyval == GDK_KEY_Right) {
            WebKitWebView *v = current_view(b);
            if (v && webkit_web_view_can_go_forward(v))
                webkit_web_view_go_forward(v);
            return TRUE;
        }
    }
    if ((mods & GDK_CONTROL_MASK) && !(mods & GDK_MOD1_MASK)) {
        switch (ev->keyval) {
        case GDK_KEY_t: case GDK_KEY_T:
            add_tab(b, HOME_PAGE, TRUE);
            gtk_widget_grab_focus(b->entry);
            gtk_editable_select_region(GTK_EDITABLE(b->entry), 0, -1);
            return TRUE;
        case GDK_KEY_w: case GDK_KEY_W: {
            WebKitWebView *v = current_view(b);
            if (v)
                close_tab(b, v);
            return TRUE;
        }
        case GDK_KEY_l: case GDK_KEY_L:
            gtk_widget_grab_focus(b->entry);
            gtk_editable_select_region(GTK_EDITABLE(b->entry), 0, -1);
            return TRUE;
        case GDK_KEY_r: case GDK_KEY_R:
            on_reload(NULL, b);
            return TRUE;
        case GDK_KEY_f: case GDK_KEY_F:
            find_show(b);
            return TRUE;
        case GDK_KEY_d: case GDK_KEY_D:
            toggle_bookmark(b);
            return TRUE;
        case GDK_KEY_h: case GDK_KEY_H:
            show_list_window(b, FALSE);
            return TRUE;
        case GDK_KEY_b: case GDK_KEY_B:
            show_list_window(b, TRUE);
            return TRUE;
        case GDK_KEY_j: case GDK_KEY_J:
            show_downloads(b);
            return TRUE;
        case GDK_KEY_q: case GDK_KEY_Q:
            gtk_widget_destroy(b->window);
            return TRUE;
        case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add:
            zoom_in(b);
            return TRUE;
        case GDK_KEY_minus: case GDK_KEY_underscore: case GDK_KEY_KP_Subtract:
            zoom_out(b);
            return TRUE;
        case GDK_KEY_0: case GDK_KEY_KP_0: case GDK_KEY_parenright:
            zoom_reset(b);
            return TRUE;
        default:
            break;
        }
    }
    if (ev->keyval == GDK_KEY_F5) {
        on_reload(NULL, b);
        return TRUE;
    }
    return FALSE;
}

/* --- build the window ----------------------------------------------------- */

static const char *dino_css =
    "* { font-family: 'DejaVu Sans'; }\n"
    "window { background-color: #161B22; color: #D7DCE4; }\n"
    ".toolbar { background-color: #1B222C; border-bottom: 1px solid #2A323D; padding: 6px; }\n"
    "button { background-image: none; background-color: #232B36; "
    " border: 1px solid #2A323D; border-radius: 8px; color: #D7DCE4; "
    " box-shadow: none; text-shadow: none; padding: 4px 8px; "
    " min-height: 28px; min-width: 28px; }\n"
    "button:hover { background-color: #2C3641; border-color: #3A4552; color: #F4F1EA; }\n"
    "button:active, button:checked { background-color: #343F4C; "
    " border-color: #C97F22; color: #F4F1EA; }\n"
    "button:disabled { color: #6E7885; }\n"
    "button.star-on { color: #E8A33D; border-color: #E8A33D; }\n"
    "entry { background-color: #0E1319; color: #F4F1EA; "
    " border: 1px solid #2A323D; border-radius: 10px; padding: 5px 10px; "
    " box-shadow: none; min-height: 28px; }\n"
    "entry:focus { border-color: #E8A33D; box-shadow: 0 0 0 1px #E8A33D; }\n"
    "notebook, notebook header { background-color: #1B222C; "
    " border-bottom: 1px solid #2A323D; }\n"
    "notebook stack { background-color: #161B22; }\n"
    "notebook tab { background-color: #161B22; border: 1px solid #232B36; "
    " border-radius: 8px 8px 0 0; padding: 3px 7px; margin: 3px 2px 0 0; "
    " color: #98A2B0; min-height: 24px; }\n"
    "notebook tab:checked { background-color: #232B36; color: #F4F1EA; "
    " border-color: #2A323D; box-shadow: inset 0 2px 0 #E8A33D; }\n"
    "notebook tab button { background-color: transparent; border: none; "
    " box-shadow: none; padding: 0; min-height: 16px; min-width: 16px; "
    " color: #98A2B0; }\n"
    "notebook tab button:hover { color: #E8A33D; }\n"
    ".findbar { background-color: #1B222C; border-top: 1px solid #2A323D; padding: 5px 6px; }\n"
    "treeview { background-color: #0E1319; color: #D7DCE4; }\n"
    "treeview:selected { background-color: #2F6E6E; color: #F4F1EA; }\n"
    "menu, menuitem { background-color: #161B22; color: #D7DCE4; }\n"
    "menuitem:hover { background-color: #2F6E6E; color: #F4F1EA; }\n"
    "label { color: #D7DCE4; }\n"
    "separator { background-color: #2A323D; min-height: 1px; }\n";

static GtkWidget *tool_button(const char *label, const char *tip, GCallback cb,
                              Browser *b)
{
    GtkWidget *btn = gtk_button_new_with_label(label);
    gtk_button_set_relief(GTK_BUTTON(btn), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(btn, tip);
    gtk_widget_set_focus_on_click(btn, FALSE);
    g_signal_connect(btn, "clicked", cb, b);
    return btn;
}

static GtkWidget *build_find_bar(Browser *b)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_style_context_add_class(gtk_widget_get_style_context(bar), "findbar");
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Find in page");
    gtk_widget_set_size_request(entry, 260, -1);
    gtk_box_pack_start(GTK_BOX(bar), entry, FALSE, FALSE, 0);
    GtkWidget *prev = gtk_button_new_with_label("↑");
    GtkWidget *next = gtk_button_new_with_label("↓");
    GtkWidget *close = gtk_button_new_with_label("✕");
    gtk_widget_set_tooltip_text(prev, "Previous match");
    gtk_widget_set_tooltip_text(next, "Next match");
    gtk_widget_set_tooltip_text(close, "Close find bar");
    gtk_box_pack_start(GTK_BOX(bar), prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), next, FALSE, FALSE, 0);
    GtkWidget *status = gtk_label_new("");
    gtk_box_pack_start(GTK_BOX(bar), status, FALSE, FALSE, 6);
    gtk_box_pack_end(GTK_BOX(bar), close, FALSE, FALSE, 0);
    g_signal_connect(entry, "changed", G_CALLBACK(on_find_changed), b);
    g_signal_connect(entry, "key-press-event", G_CALLBACK(on_find_key), b);
    g_signal_connect(prev, "clicked", G_CALLBACK(on_find_prev), b);
    g_signal_connect(next, "clicked", G_CALLBACK(on_find_next), b);
    g_signal_connect(close, "clicked", G_CALLBACK(on_find_close), b);
    b->find_entry = entry;
    b->find_status = status;
    return bar;
}

static void on_window_destroy(GtkWidget *w, gpointer data)
{
    (void)w;
    (void)data;
    gtk_main_quit();
}

static void browser_build(Browser *b)
{
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css, dino_css, -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    b->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(b->window), APP_NAME);
    gtk_window_set_default_size(GTK_WINDOW(b->window), 1100, 720);
    gtk_window_set_icon_from_file(GTK_WINDOW(b->window),
        "/usr/share/dino/icons/png/web-browser.png", NULL);
    gtk_window_set_wmclass(GTK_WINDOW(b->window), "dino-browser",
                           "Dino-browser");
    g_signal_connect(b->window, "destroy", G_CALLBACK(on_window_destroy), b);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(b->window), outer);

    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_style_context_add_class(gtk_widget_get_style_context(toolbar), "toolbar");
    GtkWidget *tb = toolbar;

    b->back_btn = tool_button("←", "Back (Alt+Left)", G_CALLBACK(on_back), b);
    b->fwd_btn = tool_button("→", "Forward (Alt+Right)", G_CALLBACK(on_forward), b);
    b->reload_btn = tool_button("↻", "Reload (Ctrl+R)", G_CALLBACK(on_reload), b);
    GtkWidget *home = tool_button("⌂", "Home page", G_CALLBACK(on_home), b);
    gtk_box_pack_start(GTK_BOX(tb), b->back_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b->fwd_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), b->reload_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), home, FALSE, FALSE, 0);

    b->entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(b->entry), "Search or enter address");
    gtk_widget_set_hexpand(b->entry, TRUE);
    g_signal_connect(b->entry, "activate", G_CALLBACK(on_entry_activate), b);
    gtk_box_pack_start(GTK_BOX(tb), b->entry, TRUE, TRUE, 0);

    b->star_btn = tool_button("☆", "Bookmark this page (Ctrl+D)",
                              G_CALLBACK(on_star), b);
    GtkWidget *newtab = tool_button("+", "New tab (Ctrl+T)",
                                    G_CALLBACK(on_new_tab), b);
    GtkWidget *menubtn = tool_button("☰", "Menu", G_CALLBACK(on_menu_button), b);
    gtk_box_pack_start(GTK_BOX(tb), b->star_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), newtab, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tb), menubtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), toolbar, FALSE, FALSE, 0);

    b->notebook = gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(b->notebook), TRUE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(b->notebook), FALSE);
    g_signal_connect(b->notebook, "switch-page", G_CALLBACK(on_switch_page), b);
    gtk_box_pack_start(GTK_BOX(outer), b->notebook, TRUE, TRUE, 0);

    b->find_bar = build_find_bar(b);
    gtk_widget_set_no_show_all(b->find_bar, TRUE);
    gtk_box_pack_start(GTK_BOX(outer), b->find_bar, FALSE, FALSE, 0);

    g_signal_connect(b->window, "key-press-event", G_CALLBACK(on_key_press), b);
}

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);
    g_set_application_name(APP_NAME);

    Browser *b = g_new0(Browser, 1);
    b->zoom = 1.0;
    char *config_dir = g_build_filename(g_get_user_config_dir(),
                                        "dino-browser", NULL);
    g_mkdir_with_parents(config_dir, 0755);
    b->bookmarks_file = g_build_filename(config_dir, "bookmarks.txt", NULL);
    b->history_file = g_build_filename(config_dir, "history.txt", NULL);
    g_free(config_dir);
    b->bookmarks = items_load(b->bookmarks_file, FALSE);
    b->history = items_load(b->history_file, TRUE);
    b->downloads_store = gtk_list_store_new(3, G_TYPE_STRING,
                                            G_TYPE_STRING, G_TYPE_STRING);

    b->context = webkit_web_context_new();
    b->settings = webkit_settings_new();
    webkit_settings_set_hardware_acceleration_policy(b->settings,
        WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    webkit_settings_set_enable_smooth_scrolling(b->settings, FALSE);
    webkit_settings_set_enable_developer_extras(b->settings, FALSE);
    g_signal_connect(b->context, "download-started",
                     G_CALLBACK(on_download_started), b);

    browser_build(b);
    gtk_widget_show_all(b->window);
    gtk_widget_hide(b->find_bar);

    if (argc > 1) {
        for (int i = 1; i < argc; i++)
            add_tab(b, argv[i], i == 1);
    } else {
        add_tab(b, HOME_PAGE, TRUE);
    }
    gtk_widget_grab_focus(b->entry);
    gtk_editable_select_region(GTK_EDITABLE(b->entry), 0, -1);

    gtk_main();

    items_save(b->bookmarks, b->bookmarks_file, FALSE);
    items_save(b->history, b->history_file, TRUE);
    g_ptr_array_unref(b->bookmarks);
    g_ptr_array_unref(b->history);
    g_object_unref(b->downloads_store);
    g_object_unref(b->settings);
    g_object_unref(b->context);
    g_free(b->bookmarks_file);
    g_free(b->history_file);
    g_free(b);
    return 0;
}
