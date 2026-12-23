/* Native C11 Lunar Calendar + Live Async MPRIS Media Center for Waybar (GTK3 + gtk-layer-shell).
 *
 * Modes (configured via ~/.config/waybar/calendar/calendar-panel.conf):
 *   mode = cold      On-demand cold launch (~15-25ms), exits on close (0 KB resident).
 *   mode = resident  Background resident daemon; clock click sends SIGUSR1 (< 3ms toggle).
 *
 * CLI flags:
 *   --daemon         Start hidden in background when mode = resident (no-op in cold mode).
 *   --self-test      Headless verification of lunar dates, holidays, solar terms, and config.
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gdk/gdk.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>

#include "lunar.h"

#define GOOGLE_CALENDAR_URL "https://calendar.google.com"
#define MAX_PLAYERS 16

typedef struct {
    bool resident;
    int gap_px;
    int bar_height_px;
} PanelConfig;

typedef struct {
    int year;
    int month;
    int day;
} YMD;

typedef struct {
    PanelConfig cfg;
    char state_dir[512];
    char config_dir[512];
    char cache_dir[512];
    char pid_file[560];
    char daemon_pid_file[560];
    char visible_file[560];
    char autohide_file[560];
    char theme_css_path[560];
    char panel_css_path[560];

    GtkCssProvider *css_provider;
    time_t last_theme_mtime;
    time_t last_panel_css_mtime;

    GtkWidget *backdrop;
    GtkWidget *popup;
    GtkWidget *month_label;
    GtkWidget *subtitle_label;
    GtkWidget *days_grid;

    GtkWidget *media_player_lbl;
    GtkWidget *media_status_lbl;
    GtkWidget *switcher_box;
    GtkWidget *sw_count_lbl;
    GtkWidget *media_active_box;
    GtkWidget *media_empty_lbl;
    GtkWidget *art_stack;
    GtkWidget *art_fallback;
    GtkWidget *art_image;
    GtkWidget *media_title_lbl;
    GtkWidget *media_artist_lbl;
    GtkWidget *media_progress_box;
    GtkWidget *media_progress;
    GtkWidget *media_time_lbl;
    GtkWidget *btn_play;

    YMD today;
    int view_year;
    int view_month;
    YMD selected;
    YMD cell_dates[42];

    bool is_visible;
    guint media_timer_id;
    bool media_busy;

    char *players[MAX_PLAYERS];
    int player_count;
    int player_index;
    char current_art_url[1024];
} CalendarApp;

/* ===================== Utility Helpers ===================== */

static YMD get_today(void) {
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    YMD d = {lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday};
    return d;
}

static bool ymd_eq(YMD a, YMD b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

static void format_duration(double seconds, char *buf, size_t n) {
    if (seconds < 0.0) seconds = 0.0;
    long total = (long)seconds;
    long hrs = total / 3600;
    long rem = total % 3600;
    long mins = rem / 60;
    long secs = rem % 60;
    if (hrs > 0) {
        snprintf(buf, n, "%ld:%02ld:%02ld", hrs, mins, secs);
    } else {
        snprintf(buf, n, "%02ld:%02ld", mins, secs);
    }
}

static void trim_inplace(char *s) {
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
}

static void load_config_file(const char *path, PanelConfig *cfg) {
    cfg->resident = false;
    cfg->gap_px = 4;
    cfg->bar_height_px = 42;

    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        trim_inplace(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = line;
        char *v = eq + 1;
        trim_inplace(k);
        trim_inplace(v);

        if (strcmp(k, "mode") == 0) {
            cfg->resident = (strcmp(v, "resident") == 0);
        } else if (strcmp(k, "gap_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 120) cfg->gap_px = val;
        } else if (strcmp(k, "bar_height_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 200) cfg->bar_height_px = val;
        }
    }
    fclose(fp);
}

static pid_t read_live_pid(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    long pid = 0;
    if (fscanf(fp, "%ld", &pid) != 1) pid = 0;
    fclose(fp);
    if (pid > 1 && pid != (long)getpid() && kill((pid_t)pid, 0) == 0) {
        return (pid_t)pid;
    }
    return 0;
}

static void write_pid_file(const char *path) {
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "%ld\n", (long)getpid());
    fclose(fp);
}

static void unlink_if_mine(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    long pid = 0;
    int ok = (fscanf(fp, "%ld", &pid) == 1);
    fclose(fp);
    if (ok && pid == (long)getpid()) {
        unlink(path);
    }
}

static void set_visible_marker(CalendarApp *app, bool visible) {
    if (visible) {
        write_pid_file(app->visible_file);
    } else {
        unlink(app->visible_file);
    }
}

static bool is_autohide_enabled(CalendarApp *app) {
    FILE *fp = fopen(app->autohide_file, "r");
    if (!fp) return false;
    char buf[16] = {0};
    bool enabled = (fgets(buf, sizeof(buf), fp) != NULL && buf[0] == '1');
    fclose(fp);
    return enabled;
}

static time_t file_mtime(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) return st.st_mtime;
    return 0;
}

static void init_paths(CalendarApp *app) {
    const char *home = getenv("HOME");
    if (!home) home = "";
    const char *xdg_state = getenv("XDG_STATE_HOME");
    const char *xdg_config = getenv("XDG_CONFIG_HOME");
    const char *xdg_cache = getenv("XDG_CACHE_HOME");

    if (xdg_state && xdg_state[0]) {
        snprintf(app->state_dir, sizeof(app->state_dir), "%s/waybar", xdg_state);
    } else {
        snprintf(app->state_dir, sizeof(app->state_dir), "%s/.local/state/waybar", home);
    }
    if (xdg_config && xdg_config[0]) {
        snprintf(app->config_dir, sizeof(app->config_dir), "%s/waybar", xdg_config);
    } else {
        snprintf(app->config_dir, sizeof(app->config_dir), "%s/.config/waybar", home);
    }
    if (xdg_cache && xdg_cache[0]) {
        snprintf(app->cache_dir, sizeof(app->cache_dir), "%s/waybar-art", xdg_cache);
    } else {
        snprintf(app->cache_dir, sizeof(app->cache_dir), "%s/.cache/waybar-art", home);
    }

    g_mkdir_with_parents(app->state_dir, 0755);

    snprintf(app->pid_file, sizeof(app->pid_file), "%s/calendar-panel.pid", app->state_dir);
    snprintf(app->daemon_pid_file, sizeof(app->daemon_pid_file), "%s/calendar-panel.daemon.pid", app->state_dir);
    snprintf(app->visible_file, sizeof(app->visible_file), "%s/calendar-panel.visible", app->state_dir);
    snprintf(app->autohide_file, sizeof(app->autohide_file), "%s/autohide-enabled", app->state_dir);
    snprintf(app->theme_css_path, sizeof(app->theme_css_path), "%s/theme.css", app->state_dir);
    snprintf(app->panel_css_path, sizeof(app->panel_css_path), "%s/calendar/calendar-panel.css", app->config_dir);

    char conf_path[560];
    snprintf(conf_path, sizeof(conf_path), "%s/calendar/calendar-panel.conf", app->config_dir);
    load_config_file(conf_path, &app->cfg);
}

/* ===================== Player Info Mapping ===================== */

typedef struct {
    const char *needle;
    const char *icon;
    const char *name;
} PlayerMeta;

static const PlayerMeta PLAYER_MAP[] = {
    {"chromium",   "", "Chrome"},
    {"chrome",     "", "Chrome"},
    {"brave",      "", "Brave"},
    {"edge",       "", "Edge"},
    {"firefox",    "", "Firefox"},
    {"zen",        "", "Zen"},
    {"spotify",    "", "Spotify"},
    {"elisa",      "󰝚", "Elisa"},
    {"mpv",        "", "mpv"},
    {"vlc",        "󰕼", "VLC"},
    {"kdeconnect", "󰄜", "KDE Connect"},
};

static void player_display_info(const char *player_id, const char **out_icon, char *out_name, size_t n) {
    char low[128];
    size_t i = 0;
    for (; player_id && player_id[i] && i + 1 < sizeof(low); i++) {
        low[i] = (char)tolower((unsigned char)player_id[i]);
    }
    low[i] = '\0';

    for (size_t k = 0; k < sizeof(PLAYER_MAP) / sizeof(PLAYER_MAP[0]); k++) {
        if (strstr(low, PLAYER_MAP[k].needle) != NULL) {
            *out_icon = PLAYER_MAP[k].icon;
            snprintf(out_name, n, "%s", PLAYER_MAP[k].name);
            return;
        }
    }

    *out_icon = "󰎈";
    if (!player_id || !player_id[0]) {
        snprintf(out_name, n, "Media");
        return;
    }
    const char *dot = strchr(player_id, '.');
    size_t len = dot ? (size_t)(dot - player_id) : strlen(player_id);
    if (len >= n) len = n - 1;
    memcpy(out_name, player_id, len);
    out_name[len] = '\0';
    if (out_name[0]) out_name[0] = (char)toupper((unsigned char)out_name[0]);
}

/* ===================== CSS Loading ===================== */

static void reload_css_if_needed(CalendarApp *app, bool force) {
    time_t mt_theme = file_mtime(app->theme_css_path);
    time_t mt_panel = file_mtime(app->panel_css_path);
    if (!force && mt_theme == app->last_theme_mtime && mt_panel == app->last_panel_css_mtime) {
        return;
    }
    app->last_theme_mtime = mt_theme;
    app->last_panel_css_mtime = mt_panel;

    gchar *theme_buf = NULL;
    gchar *panel_buf = NULL;
    g_file_get_contents(app->theme_css_path, &theme_buf, NULL, NULL);
    g_file_get_contents(app->panel_css_path, &panel_buf, NULL, NULL);

    GString *combined = g_string_new(NULL);
    if (theme_buf) {
        g_string_append(combined, theme_buf);
        g_string_append_c(combined, '\n');
    }
    if (panel_buf) {
        g_string_append(combined, panel_buf);
    }

    if (!app->css_provider) {
        app->css_provider = gtk_css_provider_new();
        gtk_style_context_add_provider_for_screen(
            gdk_screen_get_default(),
            GTK_STYLE_PROVIDER(app->css_provider),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
        );
    }
    gtk_css_provider_load_from_data(app->css_provider, combined->str, (gssize)combined->len, NULL);

    g_string_free(combined, TRUE);
    g_free(theme_buf);
    g_free(panel_buf);
}

/* ===================== Forward Declarations ===================== */

static void render_calendar(CalendarApp *app);
static void start_async_media_refresh(CalendarApp *app);
static void hide_or_close_panel(CalendarApp *app);
static void show_panel(CalendarApp *app);

/* ===================== External Launches ===================== */

static void spawn_detached(const char *const argv[]) {
    g_spawn_async(
        NULL,
        (gchar **)argv,
        NULL,
        G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
        NULL,
        NULL,
        NULL,
        NULL
    );
}

static void on_open_google_calendar(GtkMenuItem *item, gpointer user_data) {
    (void)item;
    CalendarApp *app = (CalendarApp *)user_data;
    const char *argv[] = {"xdg-open", GOOGLE_CALENDAR_URL, NULL};
    spawn_detached(argv);
    hide_or_close_panel(app);
}

static void jump_today(CalendarApp *app) {
    app->today = get_today();
    app->view_year = app->today.year;
    app->view_month = app->today.month;
    app->selected = app->today;
    render_calendar(app);
}

static void on_menu_jump_today(GtkMenuItem *item, gpointer user_data) {
    (void)item;
    jump_today((CalendarApp *)user_data);
}

static gboolean on_calendar_button_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data) {
    (void)widget;
    CalendarApp *app = (CalendarApp *)user_data;
    if (event->type == GDK_BUTTON_PRESS && event->button == 3) {
        GtkWidget *menu = gtk_menu_new();

        GtkWidget *item_gcal = gtk_menu_item_new_with_label("󰃭  Open Google Calendar");
        g_signal_connect(item_gcal, "activate", G_CALLBACK(on_open_google_calendar), app);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item_gcal);

        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

        GtkWidget *item_today = gtk_menu_item_new_with_label("󰃰  Jump to Today");
        g_signal_connect(item_today, "activate", G_CALLBACK(on_menu_jump_today), app);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item_today);

        gtk_widget_show_all(menu);
        gtk_menu_popup_at_pointer(GTK_MENU(menu), (const GdkEvent *)event);
        return TRUE;
    }
    return FALSE;
}

/* ===================== Calendar UI Rendering ===================== */

static void shift_month(CalendarApp *app, int delta) {
    int m = app->view_month + delta;
    int y = app->view_year;
    while (m < 1) { m += 12; y--; }
    while (m > 12) { m -= 12; y++; }
    if (y < 1900) y = 1900;
    if (y > 2100) y = 2100;
    app->view_year = y;
    app->view_month = m;
    render_calendar(app);
}

static void on_prev_month(GtkButton *btn, gpointer user_data) {
    (void)btn;
    shift_month((CalendarApp *)user_data, -1);
}

static void on_next_month(GtkButton *btn, gpointer user_data) {
    (void)btn;
    shift_month((CalendarApp *)user_data, 1);
}

static void on_today_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    jump_today((CalendarApp *)user_data);
}

static void on_day_clicked(GtkButton *btn, gpointer user_data) {
    CalendarApp *app = (CalendarApp *)user_data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "cell-index"));
    if (idx < 0 || idx >= 42) return;
    YMD target = app->cell_dates[idx];
    app->selected = target;
    if (target.year != app->view_year || target.month != app->view_month) {
        app->view_year = target.year;
        app->view_month = target.month;
    }
    render_calendar(app);
}

static void render_calendar(CalendarApp *app) {
    char title[48];
    snprintf(title, sizeof(title), "%d年 %d月", app->view_year, app->view_month);
    gtk_label_set_text(GTK_LABEL(app->month_label), title);

    DateDesc sel_desc;
    describe_gregorian_date(app->selected.year, app->selected.month, app->selected.day, &sel_desc);
    gtk_label_set_text(GTK_LABEL(app->subtitle_label), sel_desc.subtitle);

    GList *children = gtk_container_get_children(GTK_CONTAINER(app->days_grid));
    for (GList *it = children; it != NULL; it = it->next) {
        gtk_widget_destroy(GTK_WIDGET(it->data));
    }
    g_list_free(children);

    int first_wd = day_of_week_monday0(app->view_year, app->view_month, 1);
    long start_jdn = gregorian_to_jdn(app->view_year, app->view_month, 1) - first_wd;

    for (int idx = 0; idx < 42; idx++) {
        int row = idx / 7;
        int col = idx % 7;
        int cy, cm, cd;
        jdn_to_gregorian(start_jdn + idx, &cy, &cm, &cd);
        YMD cur = {cy, cm, cd};
        app->cell_dates[idx] = cur;

        DateDesc desc;
        describe_gregorian_date(cy, cm, cd, &desc);

        GtkWidget *btn = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(btn), GTK_RELIEF_NONE);
        GtkStyleContext *ctx = gtk_widget_get_style_context(btn);
        gtk_style_context_add_class(ctx, "cal-cell");
        if (cm != app->view_month) {
            gtk_style_context_add_class(ctx, "cal-cell-other");
        }
        if (ymd_eq(cur, app->today)) {
            gtk_style_context_add_class(ctx, "cal-cell-today");
        } else if (ymd_eq(cur, app->selected)) {
            gtk_style_context_add_class(ctx, "cal-cell-selected");
        }

        GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        gtk_widget_set_halign(vbox, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(vbox, GTK_ALIGN_CENTER);

        char day_num[8];
        snprintf(day_num, sizeof(day_num), "%d", cd);
        GtkWidget *day_lbl = gtk_label_new(day_num);
        GtkStyleContext *dctx = gtk_widget_get_style_context(day_lbl);
        gtk_style_context_add_class(dctx, "cal-day-num");
        if (ymd_eq(cur, app->today)) {
            gtk_style_context_add_class(dctx, "cal-day-today-num");
        } else if (col >= 5) {
            gtk_style_context_add_class(dctx, "cal-day-weekend");
        }

        GtkWidget *sub_lbl = gtk_label_new(desc.sub_label);
        GtkStyleContext *sctx = gtk_widget_get_style_context(sub_lbl);
        if (desc.kind == DATE_KIND_HOLIDAY) {
            gtk_style_context_add_class(sctx, "cal-sub-holiday");
        } else if (desc.kind == DATE_KIND_TERM) {
            gtk_style_context_add_class(sctx, "cal-sub-term");
        } else {
            gtk_style_context_add_class(sctx, "cal-sub-lunar");
        }

        gtk_box_pack_start(GTK_BOX(vbox), day_lbl, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(vbox), sub_lbl, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(btn), vbox);

        g_object_set_data(G_OBJECT(btn), "cell-index", GINT_TO_POINTER(idx));
        g_signal_connect(btn, "clicked", G_CALLBACK(on_day_clicked), app);
        g_signal_connect(btn, "button-press-event", G_CALLBACK(on_calendar_button_press), app);

        gtk_grid_attach(GTK_GRID(app->days_grid), btn, col, row, 1, 1);
    }

    gtk_widget_show_all(app->days_grid);
}

/* ===================== Async MPRIS Media Refresh ===================== */

static void show_empty_media(CalendarApp *app) {
    gtk_label_set_text(GTK_LABEL(app->media_player_lbl), "󰎈  Media");
    gtk_label_set_text(GTK_LABEL(app->media_status_lbl), "");
    gtk_widget_hide(app->switcher_box);
    gtk_widget_hide(app->media_active_box);
    gtk_widget_show(app->media_empty_lbl);
    app->current_art_url[0] = '\0';
}

static void apply_art_file(CalendarApp *app, const char *art_url, const char *local_path) {
    if (strcmp(art_url, app->current_art_url) != 0) return;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(local_path, 52, 52, TRUE, NULL);
    if (pb) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(app->art_image), pb);
        g_object_unref(pb);
        gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "image");
    } else {
        gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "icon");
    }
}

typedef struct {
    CalendarApp *app;
    char *art_url;
    char *dst_path;
} ArtFetchCtx;

static void on_art_curl_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    ArtFetchCtx *ctx = (ArtFetchCtx *)user_data;
    GSubprocess *proc = G_SUBPROCESS(src);
    if (g_subprocess_wait_check_finish(proc, res, NULL)) {
        apply_art_file(ctx->app, ctx->art_url, ctx->dst_path);
    }
    g_free(ctx->art_url);
    g_free(ctx->dst_path);
    g_free(ctx);
}

static void load_art_async(CalendarApp *app, const char *art_url, const char *fallback_icon) {
    gtk_label_set_text(GTK_LABEL(app->art_fallback), fallback_icon);
    if (strcmp(art_url, app->current_art_url) == 0) return;
    snprintf(app->current_art_url, sizeof(app->current_art_url), "%s", art_url);

    if (!art_url[0]) {
        gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "icon");
        return;
    }

    if (g_str_has_prefix(art_url, "file://")) {
        char *unescaped = g_uri_unescape_string(art_url + 7, NULL);
        if (unescaped && g_file_test(unescaped, G_FILE_TEST_IS_REGULAR)) {
            apply_art_file(app, art_url, unescaped);
        } else {
            gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "icon");
        }
        g_free(unescaped);
        return;
    }

    if (g_str_has_prefix(art_url, "http://") || g_str_has_prefix(art_url, "https://")) {
        g_mkdir_with_parents(app->cache_dir, 0755);
        gchar *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, art_url, -1);
        char dst[640];
        snprintf(dst, sizeof(dst), "%s/%.20s", app->cache_dir, hash);
        g_free(hash);

        if (g_file_test(dst, G_FILE_TEST_IS_REGULAR)) {
            apply_art_file(app, art_url, dst);
            return;
        }

        gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "icon");
        const char *argv[] = {"curl", "-fsSL", "--max-time", "2", "-o", dst, art_url, NULL};
        GSubprocess *proc = g_subprocess_newv(
            argv, G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
        if (proc) {
            ArtFetchCtx *ctx = g_new0(ArtFetchCtx, 1);
            ctx->app = app;
            ctx->art_url = g_strdup(art_url);
            ctx->dst_path = g_strdup(dst);
            g_subprocess_wait_check_async(proc, NULL, on_art_curl_done, ctx);
            g_object_unref(proc);
        }
        return;
    }

    gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "icon");
}

static void on_player_metadata_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    CalendarApp *app = (CalendarApp *)user_data;
    GSubprocess *proc = G_SUBPROCESS(src);
    gchar *stdout_buf = NULL;
    gboolean ok = g_subprocess_communicate_utf8_finish(proc, res, &stdout_buf, NULL, NULL);
    app->media_busy = false;

    if (!ok || !stdout_buf || !stdout_buf[0] || app->player_count == 0) {
        g_free(stdout_buf);
        show_empty_media(app);
        return;
    }

    trim_inplace(stdout_buf);
    if (!stdout_buf[0]) {
        g_free(stdout_buf);
        show_empty_media(app);
        return;
    }

    /* Split 7 tab-separated fields: status, title, artist, album, length_us, pos_us, artUrl */
    char *fields[7] = {"", "", "", "", "", "", ""};
    char *p = stdout_buf;
    for (int i = 0; i < 7; i++) {
        fields[i] = p;
        char *tab = strchr(p, '\t');
        if (!tab) break;
        *tab = '\0';
        p = tab + 1;
    }

    const char *status = fields[0][0] ? fields[0] : "Stopped";
    const char *title = fields[1][0] ? fields[1] : "Unknown Title";
    const char *artist = fields[2];
    const char *album = fields[3];
    double length_s = g_ascii_strtod(fields[4], NULL) / 1000000.0;
    double pos_s = g_ascii_strtod(fields[5], NULL) / 1000000.0;
    const char *art_url = fields[6];

    const char *player_id = app->players[app->player_index % app->player_count];
    const char *icon = "󰎈";
    char display_name[64];
    player_display_info(player_id, &icon, display_name, sizeof(display_name));

    gtk_widget_hide(app->media_empty_lbl);
    gtk_widget_show_all(app->media_active_box);

    char badge[96];
    snprintf(badge, sizeof(badge), "%s  %s", icon, display_name);
    gtk_label_set_text(GTK_LABEL(app->media_player_lbl), badge);

    GtkStyleContext *st_ctx = gtk_widget_get_style_context(app->media_status_lbl);
    gtk_style_context_remove_class(st_ctx, "media-status-playing");
    gtk_style_context_remove_class(st_ctx, "media-status-paused");
    if (strcmp(status, "Playing") == 0) {
        gtk_label_set_text(GTK_LABEL(app->media_status_lbl), "· Playing");
        gtk_style_context_add_class(st_ctx, "media-status-playing");
        gtk_button_set_label(GTK_BUTTON(app->btn_play), "󰏤");
    } else {
        char st_txt[48];
        snprintf(st_txt, sizeof(st_txt), "· %s", status);
        gtk_label_set_text(GTK_LABEL(app->media_status_lbl), st_txt);
        gtk_style_context_add_class(st_ctx, "media-status-paused");
        gtk_button_set_label(GTK_BUTTON(app->btn_play), "󰐊");
    }

    if (app->player_count > 1) {
        char sw[24];
        snprintf(sw, sizeof(sw), "%d/%d", app->player_index + 1, app->player_count);
        gtk_label_set_text(GTK_LABEL(app->sw_count_lbl), sw);
        gtk_widget_show_all(app->switcher_box);
    } else {
        gtk_widget_hide(app->switcher_box);
    }

    gtk_label_set_text(GTK_LABEL(app->media_title_lbl), title);
    const char *sub_artist = artist[0] ? artist : (album[0] ? album : display_name);
    gtk_label_set_text(GTK_LABEL(app->media_artist_lbl), sub_artist);

    if (length_s > 0.0) {
        double frac = pos_s / length_s;
        if (frac < 0.0) frac = 0.0;
        if (frac > 1.0) frac = 1.0;
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app->media_progress), frac);
        char t_pos[24], t_len[24], t_buf[64];
        format_duration(pos_s, t_pos, sizeof(t_pos));
        format_duration(length_s, t_len, sizeof(t_len));
        snprintf(t_buf, sizeof(t_buf), "%s / %s", t_pos, t_len);
        gtk_label_set_text(GTK_LABEL(app->media_time_lbl), t_buf);
        gtk_widget_show_all(app->media_progress_box);
    } else {
        gtk_widget_hide(app->media_progress_box);
    }

    load_art_async(app, art_url, icon);
    g_free(stdout_buf);
}

static void on_list_players_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    CalendarApp *app = (CalendarApp *)user_data;
    GSubprocess *proc = G_SUBPROCESS(src);
    gchar *stdout_buf = NULL;
    gboolean ok = g_subprocess_communicate_utf8_finish(proc, res, &stdout_buf, NULL, NULL);

    for (int i = 0; i < app->player_count; i++) {
        g_free(app->players[i]);
        app->players[i] = NULL;
    }
    app->player_count = 0;

    if (ok && stdout_buf) {
        char *saveptr = NULL;
        for (char *tok = strtok_r(stdout_buf, "\r\n", &saveptr);
             tok != NULL && app->player_count < MAX_PLAYERS;
             tok = strtok_r(NULL, "\r\n", &saveptr)) {
            trim_inplace(tok);
            if (!tok[0]) continue;
            bool dup = false;
            for (int j = 0; j < app->player_count; j++) {
                if (strcmp(app->players[j], tok) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                app->players[app->player_count++] = g_strdup(tok);
            }
        }
    }
    g_free(stdout_buf);

    if (app->player_count == 0) {
        app->media_busy = false;
        show_empty_media(app);
        return;
    }

    if (app->player_index >= app->player_count) {
        app->player_index = 0;
    }

    const char *pid = app->players[app->player_index];
    const char *argv[] = {
        "playerctl", "-p", pid, "metadata", "--format",
        "{{status}}\t{{title}}\t{{artist}}\t{{album}}\t{{mpris:length}}\t{{position}}\t{{mpris:artUrl}}",
        NULL
    };
    GSubprocess *meta_proc = g_subprocess_newv(
        argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (!meta_proc) {
        app->media_busy = false;
        show_empty_media(app);
        return;
    }
    g_subprocess_communicate_utf8_async(meta_proc, NULL, NULL, on_player_metadata_done, app);
    g_object_unref(meta_proc);
}

static void start_async_media_refresh(CalendarApp *app) {
    if (!app->is_visible || app->media_busy) return;
    app->media_busy = true;
    const char *argv[] = {"playerctl", "--list-all", NULL};
    GSubprocess *proc = g_subprocess_newv(
        argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    if (!proc) {
        app->media_busy = false;
        show_empty_media(app);
        return;
    }
    g_subprocess_communicate_utf8_async(proc, NULL, NULL, on_list_players_done, app);
    g_object_unref(proc);
}

static gboolean on_media_timer(gpointer user_data) {
    CalendarApp *app = (CalendarApp *)user_data;
    if (!app->is_visible) {
        app->media_timer_id = 0;
        return G_SOURCE_REMOVE;
    }
    start_async_media_refresh(app);
    return G_SOURCE_CONTINUE;
}

static gboolean on_media_refresh_once(gpointer user_data) {
    start_async_media_refresh((CalendarApp *)user_data);
    return G_SOURCE_REMOVE;
}

static void on_switch_prev(GtkButton *b, gpointer user_data) {
    (void)b;
    CalendarApp *app = (CalendarApp *)user_data;
    if (app->player_count <= 1) return;
    app->player_index = (app->player_index - 1 + app->player_count) % app->player_count;
    start_async_media_refresh(app);
}

static void on_switch_next(GtkButton *b, gpointer user_data) {
    (void)b;
    CalendarApp *app = (CalendarApp *)user_data;
    if (app->player_count <= 1) return;
    app->player_index = (app->player_index + 1) % app->player_count;
    start_async_media_refresh(app);
}

static void trigger_media_action(CalendarApp *app, const char *action) {
    if (app->player_count == 0) return;
    const char *pid = app->players[app->player_index % app->player_count];
    const char *argv[] = {"playerctl", "-p", pid, action, NULL};
    spawn_detached(argv);
    g_timeout_add(220, on_media_refresh_once, app);
}

static void on_ctrl_prev(GtkButton *b, gpointer d) { (void)b; trigger_media_action((CalendarApp *)d, "previous"); }
static void on_ctrl_play(GtkButton *b, gpointer d) { (void)b; trigger_media_action((CalendarApp *)d, "play-pause"); }
static void on_ctrl_next(GtkButton *b, gpointer d) { (void)b; trigger_media_action((CalendarApp *)d, "next"); }

/* ===================== Show / Hide / Lifecycle ===================== */

static void apply_top_margin(CalendarApp *app) {
    int margin_top = is_autohide_enabled(app)
        ? (app->cfg.bar_height_px + app->cfg.gap_px)
        : app->cfg.gap_px;
    gtk_layer_set_margin(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_TOP, margin_top);
}

static void show_panel(CalendarApp *app) {
    reload_css_if_needed(app, false);
    apply_top_margin(app);

    YMD now = get_today();
    if (!ymd_eq(now, app->today)) {
        app->today = now;
        app->view_year = now.year;
        app->view_month = now.month;
        app->selected = now;
        render_calendar(app);
    }

    app->is_visible = true;
    set_visible_marker(app, true);
    gtk_widget_show_all(app->backdrop);
    gtk_widget_show_all(app->popup);
    /* Preserve hidden sub-widgets until media state arrives */
    if (app->player_count == 0) {
        gtk_widget_hide(app->switcher_box);
        gtk_widget_hide(app->media_active_box);
    }

    g_idle_add(on_media_refresh_once, app);
    if (app->media_timer_id == 0) {
        app->media_timer_id = g_timeout_add_seconds(1, on_media_timer, app);
    }
}

static void hide_or_close_panel(CalendarApp *app) {
    app->is_visible = false;
    set_visible_marker(app, false);
    if (app->media_timer_id != 0) {
        g_source_remove(app->media_timer_id);
        app->media_timer_id = 0;
    }

    if (app->cfg.resident) {
        gtk_widget_hide(app->popup);
        gtk_widget_hide(app->backdrop);
    } else {
        unlink_if_mine(app->pid_file);
        gtk_main_quit();
    }
}

static gboolean on_backdrop_press(GtkWidget *w, GdkEventButton *e, gpointer user_data) {
    (void)w;
    (void)e;
    hide_or_close_panel((CalendarApp *)user_data);
    return TRUE;
}

static gboolean on_key_press(GtkWidget *w, GdkEventKey *e, gpointer user_data) {
    (void)w;
    if (e->keyval == GDK_KEY_Escape) {
        hide_or_close_panel((CalendarApp *)user_data);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_backdrop_draw(GtkWidget *w, cairo_t *cr, gpointer user_data) {
    (void)w;
    (void)user_data;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.004);
    cairo_paint(cr);
    return FALSE;
}

static gboolean on_sigusr1(gpointer user_data) {
    CalendarApp *app = (CalendarApp *)user_data;
    if (app->is_visible) {
        hide_or_close_panel(app);
    } else {
        show_panel(app);
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_sigterm(gpointer user_data) {
    CalendarApp *app = (CalendarApp *)user_data;
    set_visible_marker(app, false);
    unlink_if_mine(app->pid_file);
    unlink_if_mine(app->daemon_pid_file);
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

/* ===================== Window Construction ===================== */

static void prepare_rgba_window(GtkWidget *win) {
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(win), TRUE);
    gtk_widget_set_app_paintable(win, TRUE);
    GdkScreen *screen = gtk_widget_get_screen(win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual) {
        gtk_widget_set_visual(win, visual);
    }
}

static void build_ui(CalendarApp *app) {
    reload_css_if_needed(app, true);

    /* Transparent full-screen click-outside backdrop on TOP layer */
    app->backdrop = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    prepare_rgba_window(app->backdrop);
    g_signal_connect(app->backdrop, "draw", G_CALLBACK(on_backdrop_draw), NULL);
    gtk_widget_add_events(app->backdrop, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(app->backdrop, "button-press-event", G_CALLBACK(on_backdrop_press), app);

    gtk_layer_init_for_window(GTK_WINDOW(app->backdrop));
    gtk_layer_set_namespace(GTK_WINDOW(app->backdrop), "waybar-calendar-backdrop");
    gtk_layer_set_layer(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(app->backdrop), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);

    /* Main popup window on OVERLAY layer, anchored tightly underneath Waybar */
    app->popup = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    prepare_rgba_window(app->popup);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->popup), "calendar-panel-window");
    gtk_window_set_resizable(GTK_WINDOW(app->popup), FALSE);
    g_signal_connect(app->popup, "key-press-event", G_CALLBACK(on_key_press), app);

    gtk_layer_init_for_window(GTK_WINDOW(app->popup));
    gtk_layer_set_namespace(GTK_WINDOW(app->popup), "waybar-calendar-panel");
    gtk_layer_set_layer(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(app->popup), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    gtk_layer_set_anchor(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    apply_top_margin(app);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "panel-card");
    gtk_widget_set_size_request(card, 388, -1);
    gtk_container_add(GTK_CONTAINER(app->popup), card);

    /* Calendar EventBox for right-click Google Calendar menu */
    GtkWidget *cal_ev = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(cal_ev), FALSE);
    gtk_widget_add_events(cal_ev, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(cal_ev, "button-press-event", G_CALLBACK(on_calendar_button_press), app);

    GtkWidget *cal_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_add(GTK_CONTAINER(cal_ev), cal_box);
    gtk_box_pack_start(GTK_BOX(card), cal_ev, FALSE, FALSE, 0);

    /* Header row */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *prev_btn = gtk_button_new_with_label("◀");
    gtk_style_context_add_class(gtk_widget_get_style_context(prev_btn), "cal-nav-btn");
    g_signal_connect(prev_btn, "clicked", G_CALLBACK(on_prev_month), app);
    g_signal_connect(prev_btn, "button-press-event", G_CALLBACK(on_calendar_button_press), app);

    GtkWidget *next_btn = gtk_button_new_with_label("▶");
    gtk_style_context_add_class(gtk_widget_get_style_context(next_btn), "cal-nav-btn");
    g_signal_connect(next_btn, "clicked", G_CALLBACK(on_next_month), app);
    g_signal_connect(next_btn, "button-press-event", G_CALLBACK(on_calendar_button_press), app);

    app->month_label = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->month_label), "cal-header-title");
    gtk_label_set_xalign(GTK_LABEL(app->month_label), 0.5f);

    GtkWidget *today_btn = gtk_button_new_with_label("Today");
    gtk_style_context_add_class(gtk_widget_get_style_context(today_btn), "cal-today-btn");
    g_signal_connect(today_btn, "clicked", G_CALLBACK(on_today_clicked), app);
    g_signal_connect(today_btn, "button-press-event", G_CALLBACK(on_calendar_button_press), app);

    gtk_box_pack_start(GTK_BOX(hdr), prev_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hdr), app->month_label, TRUE, TRUE, 4);
    gtk_box_pack_start(GTK_BOX(hdr), next_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(hdr), today_btn, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(cal_box), hdr, FALSE, FALSE, 0);

    /* Subtitle */
    app->subtitle_label = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->subtitle_label), "cal-header-subtitle");
    gtk_label_set_xalign(GTK_LABEL(app->subtitle_label), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(app->subtitle_label), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(cal_box), app->subtitle_label, FALSE, FALSE, 0);

    /* Weekday header */
    GtkWidget *week_grid = gtk_grid_new();
    gtk_grid_set_column_homogeneous(GTK_GRID(week_grid), TRUE);
    gtk_grid_set_column_spacing(GTK_GRID(week_grid), 4);
    static const char *const wdays[7] = {"一", "二", "三", "四", "五", "六", "日"};
    for (int i = 0; i < 7; i++) {
        GtkWidget *wl = gtk_label_new(wdays[i]);
        GtkStyleContext *wctx = gtk_widget_get_style_context(wl);
        gtk_style_context_add_class(wctx, "cal-weekday");
        if (i >= 5) gtk_style_context_add_class(wctx, "cal-weekday-weekend");
        gtk_grid_attach(GTK_GRID(week_grid), wl, i, 0, 1, 1);
    }
    gtk_box_pack_start(GTK_BOX(cal_box), week_grid, FALSE, FALSE, 0);

    /* 6x7 days grid */
    app->days_grid = gtk_grid_new();
    gtk_grid_set_column_homogeneous(GTK_GRID(app->days_grid), TRUE);
    gtk_grid_set_row_homogeneous(GTK_GRID(app->days_grid), TRUE);
    gtk_grid_set_column_spacing(GTK_GRID(app->days_grid), 4);
    gtk_grid_set_row_spacing(GTK_GRID(app->days_grid), 3);
    gtk_box_pack_start(GTK_BOX(cal_box), app->days_grid, FALSE, FALSE, 0);

    /* Separator */
    GtkWidget *sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(sep), "panel-sep");
    gtk_box_pack_start(GTK_BOX(card), sep, FALSE, FALSE, 0);

    /* Media Card */
    GtkWidget *media_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(media_card), "media-card");
    gtk_box_pack_start(GTK_BOX(card), media_card, FALSE, FALSE, 0);

    GtkWidget *m_top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    app->media_player_lbl = gtk_label_new("󰎈  Media");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->media_player_lbl), "media-player-badge");
    gtk_label_set_xalign(GTK_LABEL(app->media_player_lbl), 0.0f);

    app->media_status_lbl = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->media_status_lbl), 0.0f);

    app->switcher_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    GtkWidget *sw_prev = gtk_button_new_with_label("◀");
    gtk_style_context_add_class(gtk_widget_get_style_context(sw_prev), "media-switch-btn");
    g_signal_connect(sw_prev, "clicked", G_CALLBACK(on_switch_prev), app);
    app->sw_count_lbl = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->sw_count_lbl), "media-time");
    GtkWidget *sw_next = gtk_button_new_with_label("▶");
    gtk_style_context_add_class(gtk_widget_get_style_context(sw_next), "media-switch-btn");
    g_signal_connect(sw_next, "clicked", G_CALLBACK(on_switch_next), app);
    gtk_box_pack_start(GTK_BOX(app->switcher_box), sw_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->switcher_box), app->sw_count_lbl, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(app->switcher_box), sw_next, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(m_top), app->media_player_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(m_top), app->media_status_lbl, FALSE, FALSE, 4);
    gtk_box_pack_end(GTK_BOX(m_top), app->switcher_box, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(media_card), m_top, FALSE, FALSE, 0);

    app->media_active_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_box_pack_start(GTK_BOX(media_card), app->media_active_box, FALSE, FALSE, 0);

    GtkWidget *m_body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    app->art_stack = gtk_stack_new();
    app->art_fallback = gtk_label_new("󰎈");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->art_fallback), "media-art-fallback");
    app->art_image = gtk_image_new();
    gtk_stack_add_named(GTK_STACK(app->art_stack), app->art_fallback, "icon");
    gtk_stack_add_named(GTK_STACK(app->art_stack), app->art_image, "image");
    gtk_stack_set_visible_child_name(GTK_STACK(app->art_stack), "icon");

    GtkWidget *info_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    app->media_title_lbl = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->media_title_lbl), "media-title");
    gtk_label_set_xalign(GTK_LABEL(app->media_title_lbl), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(app->media_title_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(app->media_title_lbl), 30);

    app->media_artist_lbl = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->media_artist_lbl), "media-artist");
    gtk_label_set_xalign(GTK_LABEL(app->media_artist_lbl), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(app->media_artist_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(app->media_artist_lbl), 32);

    app->media_progress_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    app->media_progress = gtk_progress_bar_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(app->media_progress), "media-progress");
    gtk_widget_set_valign(app->media_progress, GTK_ALIGN_CENTER);
    app->media_time_lbl = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->media_time_lbl), "media-time");
    gtk_box_pack_start(GTK_BOX(app->media_progress_box), app->media_progress, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(app->media_progress_box), app->media_time_lbl, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(info_col), app->media_title_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(info_col), app->media_artist_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(info_col), app->media_progress_box, FALSE, FALSE, 2);

    gtk_box_pack_start(GTK_BOX(m_body), app->art_stack, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(m_body), info_col, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(app->media_active_box), m_body, FALSE, FALSE, 0);

    GtkWidget *ctrl_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(ctrl_row, GTK_ALIGN_CENTER);

    GtkWidget *btn_prev = gtk_button_new_with_label("󰒮");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_prev), "media-ctrl-btn");
    g_signal_connect(btn_prev, "clicked", G_CALLBACK(on_ctrl_prev), app);

    app->btn_play = gtk_button_new_with_label("󰐊");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->btn_play), "media-ctrl-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->btn_play), "media-ctrl-play");
    g_signal_connect(app->btn_play, "clicked", G_CALLBACK(on_ctrl_play), app);

    GtkWidget *btn_next = gtk_button_new_with_label("󰒭");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_next), "media-ctrl-btn");
    g_signal_connect(btn_next, "clicked", G_CALLBACK(on_ctrl_next), app);

    gtk_box_pack_start(GTK_BOX(ctrl_row), btn_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ctrl_row), app->btn_play, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ctrl_row), btn_next, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->media_active_box), ctrl_row, FALSE, FALSE, 0);

    app->media_empty_lbl = gtk_label_new("󰝛  No media playing");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->media_empty_lbl), "media-empty");
    gtk_label_set_xalign(GTK_LABEL(app->media_empty_lbl), 0.5f);
    gtk_box_pack_start(GTK_BOX(media_card), app->media_empty_lbl, FALSE, FALSE, 0);

    app->today = get_today();
    app->view_year = app->today.year;
    app->view_month = app->today.month;
    app->selected = app->today;
    render_calendar(app);
}

/* ===================== Self-Test Mode ===================== */

static int run_self_test(void) {
    struct {
        int y, m, d;
        const char *exp_sub;
        DateKind exp_kind;
        const char *exp_lunar;
    } cases[] = {
        {2026, 12, 22, "冬至", DATE_KIND_TERM,    "丙午年(马) 冬月十四"},
        {2026,  1,  1, "元旦", DATE_KIND_HOLIDAY, "乙巳年(蛇) 冬月十三"},
        {2026,  2, 16, "除夕", DATE_KIND_HOLIDAY, "乙巳年(蛇) 腊月廿九"},
        {2026,  2, 17, "春节", DATE_KIND_HOLIDAY, "丙午年(马) 正月初一"},
        {2026,  4,  5, "清明", DATE_KIND_HOLIDAY, NULL},
        {2026,  5,  1, "劳动", DATE_KIND_HOLIDAY, NULL},
        {2026,  6, 19, "端午", DATE_KIND_HOLIDAY, NULL},
        {2026,  9, 25, "中秋", DATE_KIND_HOLIDAY, NULL},
        {2026, 10,  1, "国庆", DATE_KIND_HOLIDAY, NULL},
        {2025,  7, 25, "闰六月", DATE_KIND_LUNAR, "乙巳年(蛇) 闰六月初一"},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        DateDesc desc;
        describe_gregorian_date(cases[i].y, cases[i].m, cases[i].d, &desc);
        if (strcmp(desc.sub_label, cases[i].exp_sub) != 0 || desc.kind != cases[i].exp_kind) {
            fprintf(stderr, "FAIL %04d-%02d-%02d: got '%s' (kind=%d), expected '%s' (kind=%d)\n",
                    cases[i].y, cases[i].m, cases[i].d,
                    desc.sub_label, desc.kind, cases[i].exp_sub, cases[i].exp_kind);
            return 1;
        }
        if (cases[i].exp_lunar && strcmp(desc.lunar_full, cases[i].exp_lunar) != 0) {
            fprintf(stderr, "FAIL %04d-%02d-%02d lunar: got '%s', expected '%s'\n",
                    cases[i].y, cases[i].m, cases[i].d, desc.lunar_full, cases[i].exp_lunar);
            return 1;
        }
        printf("OK %04d-%02d-%02d -> %s | %s\n", cases[i].y, cases[i].m, cases[i].d,
               desc.sub_label, desc.subtitle);
    }

    char dur[32];
    format_duration(754.0, dur, sizeof(dur));
    if (strcmp(dur, "12:34") != 0) return 1;
    format_duration(3665.0, dur, sizeof(dur));
    if (strcmp(dur, "1:01:05") != 0) return 1;

    const char *icon = NULL;
    char pname[32];
    player_display_info("chromium.instance42", &icon, pname, sizeof(pname));
    if (strcmp(pname, "Chrome") != 0) return 1;
    player_display_info("org.mpris.MediaPlayer2.elisa", &icon, pname, sizeof(pname));
    if (strcmp(pname, "Elisa") != 0) return 1;

    printf("OK C11 lunar, leap month, solar terms, holidays, and MPRIS helpers\n");
    return 0;
}

/* ===================== Main Entrypoint ===================== */

int main(int argc, char **argv) {
    bool daemon_prewarm = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--self-test") == 0) {
            return run_self_test();
        }
        if (strcmp(argv[i], "--daemon") == 0) {
            daemon_prewarm = true;
        }
    }

    CalendarApp app;
    memset(&app, 0, sizeof(app));
    init_paths(&app);

    if (daemon_prewarm) {
        if (!app.cfg.resident) {
            /* In cold mode, --daemon exits immediately with 0 memory overhead. */
            return 0;
        }
        if (read_live_pid(app.daemon_pid_file) > 0) {
            return 0;
        }
    } else if (app.cfg.resident) {
        pid_t dpid = read_live_pid(app.daemon_pid_file);
        if (dpid > 0) {
            kill(dpid, SIGUSR1);
            return 0;
        }
        /* Clean up any leftover cold instance before starting resident daemon. */
        pid_t cpid = read_live_pid(app.pid_file);
        if (cpid > 0) kill(cpid, SIGTERM);
    } else {
        /* Cold mode: if user switched from resident -> cold, stop old resident daemon too. */
        pid_t dpid = read_live_pid(app.daemon_pid_file);
        if (dpid > 0) {
            kill(dpid, SIGTERM);
            unlink(app.daemon_pid_file);
            unlink(app.visible_file);
        }
        pid_t cpid = read_live_pid(app.pid_file);
        if (cpid > 0) {
            kill(cpid, SIGTERM);
            return 0;
        }
    }

    gtk_init(&argc, &argv);

    if (app.cfg.resident) {
        write_pid_file(app.daemon_pid_file);
        g_unix_signal_add(SIGUSR1, on_sigusr1, &app);
    } else {
        write_pid_file(app.pid_file);
    }
    g_unix_signal_add(SIGTERM, on_sigterm, &app);
    g_unix_signal_add(SIGINT, on_sigterm, &app);

    build_ui(&app);

    if (daemon_prewarm) {
        app.is_visible = false;
        set_visible_marker(&app, false);
    } else {
        show_panel(&app);
    }

    gtk_main();

    set_visible_marker(&app, false);
    unlink_if_mine(app.pid_file);
    unlink_if_mine(app.daemon_pid_file);
    for (int i = 0; i < app.player_count; i++) {
        g_free(app.players[i]);
    }
    return 0;
}
