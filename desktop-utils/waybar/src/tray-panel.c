/* Native C11 StatusNotifierWatcher + Drag-and-Drop Tray Manager for Waybar (GTK3 + gtk-layer-shell + GDBus).
 *
 * Manages which StatusNotifierItems are pinned to Waybar's native `tray` module and which are
 * hidden inside a glass-themed GTK3 layer-shell dropdown panel. Users can freely drag apps
 * between "顶栏显示" (or upward toward Waybar) and "隐藏区域", reorder pinned icons live,
 * activate/middle-click items, and open native DBusMenu (com.canonical.dbusmenu) right-click menus.
 *
 * Modes:
 *   --daemon         Resident StatusNotifierWatcher + WaybarTray control service + popup UI
 *   --watch          Zero-polling JSON stdout stream for Waybar custom/tray-overflow
 *   --toggle         Toggle the tray manager dropdown panel via D-Bus
 *   --close          Hide the tray manager dropdown panel via D-Bus
 *   --reload-config  Reload ~/.config/waybar/tray/tray-panel.conf and rebalance live
 *   --self-test      Headless unit tests (config, pinned order/persistence, auto slicing, ARGB->RGBA, JSON)
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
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

#define SNW_BUS_NAME      "org.kde.StatusNotifierWatcher"
#define SNW_OBJECT_PATH   "/StatusNotifierWatcher"
#define SNW_INTERFACE     "org.kde.StatusNotifierWatcher"
#define SNI_INTERFACE     "org.kde.StatusNotifierItem"
#define DBUSMENU_IFACE    "com.canonical.dbusmenu"

#define CTRL_BUS_NAME     "io.dotfiles.WaybarTray"
#define CTRL_OBJECT_PATH  "/WaybarTray"
#define CTRL_INTERFACE    "io.dotfiles.WaybarTray"

#define ICON_PX           20
#define PANEL_WIDTH_PX    304
#define DRAG_THRESHOLD_PX 6

typedef enum {
    DROP_ZONE_NONE = 0,
    DROP_ZONE_PINNED = 1,
    DROP_ZONE_HIDDEN = 2
} DropZone;

typedef struct {
    bool pinned_mode; /* true: only pinned apps appear on bar; false: legacy first-N auto mode */
    int max_visible;  /* used in legacy auto mode */
    int gap_px;
    int bar_height_px;
    int right_margin_px;
    GPtrArray *default_pinned; /* char* optional initial pinned keys from tray-panel.conf */
} TrayConfig;

typedef struct {
    char *full_id;
    char *bus_name;
    char *object_path;
    char *owner_unique;
    bool in_bar;

    /* Cached SNI metadata (used for stable pin keys, tray manager UI & tooltip) */
    char *id;
    char *title;
    char *tooltip_title;
    char *tooltip_desc;
    char *icon_name;
    char *icon_theme_path;
    char *menu_path;
    bool item_is_menu;
    GdkPixbuf *pixmap;
    bool props_loaded;
} TrayItem;

typedef struct {
    char *service;
    char *owner_unique;
} TrayHost;

typedef struct {
    TrayConfig cfg;

    char state_dir[512];
    char config_dir[512];
    char conf_path[560];
    char pinned_path[560];
    char pid_file[560];
    char visible_file[560];
    char autohide_file[560];
    char theme_css_path[560];
    char panel_css_path[560];

    GDBusConnection *conn;
    guint snw_reg_id;
    guint ctrl_reg_id;
    guint snw_name_id;
    guint ctrl_name_id;
    guint name_owner_sub_id;
    guint sni_sig_sub_id;

    bool watcher_acquired;
    bool takeover_in_progress;
    bool need_restart_waybar;
    GPtrArray *seed_items;   /* char* saved from Waybar before takeover */

    GPtrArray *items;        /* TrayItem* */
    GPtrArray *hosts;        /* TrayHost* */
    GPtrArray *pinned_keys;  /* char* persisted ordered pinned keys */
    GPtrArray *bar_order;    /* char* full_id currently exposed to Waybar in exact order */

    GFileMonitor *conf_monitor;
    guint conf_reload_timer;

    GtkCssProvider *css_provider;
    time_t last_theme_mtime;
    time_t last_panel_css_mtime;

    GtkWidget *backdrop;
    GtkWidget *popup;
    GtkWidget *card;
    GtkWidget *hdr_hint_lbl;

    GtkWidget *pinned_zone;
    GtkWidget *pinned_count_lbl;
    GtkWidget *pinned_list;
    GtkWidget *pinned_empty_lbl;

    GtkWidget *zone_sep;

    GtkWidget *hidden_zone;
    GtkWidget *hidden_count_lbl;
    GtkWidget *hidden_list;
    GtkWidget *hidden_empty_lbl;

    bool is_visible;
    bool submenu_open;
    bool pending_rebuild;

    /* In-window pointer drag state (Wayland gtk-layer-shell safe) */
    bool press_pending;
    bool drag_active;
    char *drag_full_id;
    GtkWidget *drag_src_row;
    double press_x;
    double press_y;
    DropZone hover_zone;
    int hover_pinned_idx;
} TrayApp;

/* ===================== D-Bus Introspection XML ===================== */

static const char WATCHER_XML[] =
    "<node>"
    "  <interface name='org.kde.StatusNotifierWatcher'>"
    "    <method name='RegisterStatusNotifierItem'>"
    "      <arg name='service' type='s' direction='in'/>"
    "    </method>"
    "    <method name='RegisterStatusNotifierHost'>"
    "      <arg name='service' type='s' direction='in'/>"
    "    </method>"
    "    <property name='RegisteredStatusNotifierItems' type='as' access='read'/>"
    "    <property name='IsStatusNotifierHostRegistered' type='b' access='read'/>"
    "    <property name='ProtocolVersion' type='i' access='read'/>"
    "    <signal name='StatusNotifierItemRegistered'>"
    "      <arg name='service' type='s'/>"
    "    </signal>"
    "    <signal name='StatusNotifierItemUnregistered'>"
    "      <arg name='service' type='s'/>"
    "    </signal>"
    "    <signal name='StatusNotifierHostRegistered'/>"
    "    <signal name='StatusNotifierHostUnregistered'/>"
    "  </interface>"
    "</node>";

static const char CONTROL_XML[] =
    "<node>"
    "  <interface name='io.dotfiles.WaybarTray'>"
    "    <method name='TogglePopup'/>"
    "    <method name='ClosePopup'/>"
    "    <method name='ReloadConfig'/>"
    "    <method name='GetStatus'>"
    "      <arg name='overflow_count' type='i' direction='out'/>"
    "      <arg name='total_count' type='i' direction='out'/>"
    "      <arg name='max_visible' type='i' direction='out'/>"
    "      <arg name='popup_open' type='b' direction='out'/>"
    "      <arg name='overflow_names' type='as' direction='out'/>"
    "    </method>"
    "    <signal name='StatusChanged'>"
    "      <arg name='overflow_count' type='i'/>"
    "      <arg name='total_count' type='i'/>"
    "      <arg name='max_visible' type='i'/>"
    "      <arg name='popup_open' type='b'/>"
    "      <arg name='overflow_names' type='as'/>"
    "    </signal>"
    "  </interface>"
    "</node>";

/* ===================== Utility Helpers ===================== */

static void trim_inplace(char *s) {
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
}

static void free_config_fields(TrayConfig *cfg) {
    if (cfg->default_pinned) {
        g_ptr_array_unref(cfg->default_pinned);
        cfg->default_pinned = NULL;
    }
}

static void add_unique_ci_key(GPtrArray *arr, const char *raw) {
    if (!arr || !raw) return;
    char *copy = g_strdup(raw);
    trim_inplace(copy);
    if (copy[0] == '\0') {
        g_free(copy);
        return;
    }
    for (guint i = 0; i < arr->len; i++) {
        const char *existing = (const char *)g_ptr_array_index(arr, i);
        if (g_ascii_strcasecmp(existing, copy) == 0) {
            g_free(copy);
            return;
        }
    }
    g_ptr_array_add(arr, copy);
}

static void load_config_file(const char *path, TrayConfig *cfg) {
    if (!cfg->default_pinned) {
        cfg->default_pinned = g_ptr_array_new_with_free_func(g_free);
    } else {
        g_ptr_array_set_size(cfg->default_pinned, 0);
    }

    cfg->pinned_mode = true;
    cfg->max_visible = 3;
    cfg->gap_px = 4;
    cfg->bar_height_px = 42;
    cfg->right_margin_px = 260;

    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[1024];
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
            if (g_ascii_strcasecmp(v, "auto") == 0) {
                cfg->pinned_mode = false;
            } else if (g_ascii_strcasecmp(v, "pinned") == 0) {
                cfg->pinned_mode = true;
            }
        } else if (strcmp(k, "max_visible") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 32) cfg->max_visible = val;
        } else if (strcmp(k, "gap_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 120) cfg->gap_px = val;
        } else if (strcmp(k, "bar_height_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 200) cfg->bar_height_px = val;
        } else if (strcmp(k, "right_margin_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 4000) cfg->right_margin_px = val;
        } else if (strcmp(k, "pinned_apps") == 0) {
            char **parts = g_strsplit(v, ",", -1);
            for (int i = 0; parts && parts[i]; i++) {
                add_unique_ci_key(cfg->default_pinned, parts[i]);
            }
            g_strfreev(parts);
        }
    }
    fclose(fp);
}

static void load_pinned_keys(TrayApp *app) {
    if (!app->pinned_keys) {
        app->pinned_keys = g_ptr_array_new_with_free_func(g_free);
    } else {
        g_ptr_array_set_size(app->pinned_keys, 0);
    }

    FILE *fp = fopen(app->pinned_path, "r");
    if (fp) {
        char line[512];
        while (fgets(line, sizeof(line), fp)) {
            trim_inplace(line);
            if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;
            add_unique_ci_key(app->pinned_keys, line);
        }
        fclose(fp);
        return;
    }

    /* First run before any user drag: seed from optional tray-panel.conf pinned_apps */
    if (app->cfg.default_pinned) {
        for (guint i = 0; i < app->cfg.default_pinned->len; i++) {
            add_unique_ci_key(app->pinned_keys,
                              (const char *)g_ptr_array_index(app->cfg.default_pinned, i));
        }
    }
}

static bool save_pinned_keys(TrayApp *app) {
    if (!app->pinned_path[0]) return false;
    char tmp_path[600];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", app->pinned_path);

    FILE *fp = fopen(tmp_path, "w");
    if (!fp) return false;

    fprintf(fp, "# Waybar 顶栏固定显示的托盘应用列表（按显示顺序，由托盘面板拖动自动维护）\n");
    for (guint i = 0; i < app->pinned_keys->len; i++) {
        const char *k = (const char *)g_ptr_array_index(app->pinned_keys, i);
        if (k && k[0]) {
            fprintf(fp, "%s\n", k);
        }
    }
    if (fclose(fp) != 0) {
        unlink(tmp_path);
        return false;
    }
    if (rename(tmp_path, app->pinned_path) != 0) {
        unlink(tmp_path);
        return false;
    }
    return true;
}

static time_t file_mtime(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) return st.st_mtime;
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

static void set_visible_marker(TrayApp *app, bool visible) {
    if (visible) {
        write_pid_file(app->visible_file);
    } else {
        unlink(app->visible_file);
    }
}

static bool is_autohide_enabled(TrayApp *app) {
    FILE *fp = fopen(app->autohide_file, "r");
    if (!fp) return false;
    char buf[16] = {0};
    bool enabled = (fgets(buf, sizeof(buf), fp) != NULL && buf[0] == '1');
    fclose(fp);
    return enabled;
}

static void init_paths(TrayApp *app) {
    const char *home = getenv("HOME");
    if (!home) home = "";
    const char *xdg_state = getenv("XDG_STATE_HOME");
    const char *xdg_config = getenv("XDG_CONFIG_HOME");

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

    g_mkdir_with_parents(app->state_dir, 0755);

    snprintf(app->conf_path, sizeof(app->conf_path), "%s/tray/tray-panel.conf", app->config_dir);
    snprintf(app->pinned_path, sizeof(app->pinned_path), "%s/tray-pinned.list", app->state_dir);
    snprintf(app->pid_file, sizeof(app->pid_file), "%s/tray-panel.pid", app->state_dir);
    snprintf(app->visible_file, sizeof(app->visible_file), "%s/tray-panel.visible", app->state_dir);
    snprintf(app->autohide_file, sizeof(app->autohide_file), "%s/autohide-enabled", app->state_dir);
    snprintf(app->theme_css_path, sizeof(app->theme_css_path), "%s/theme.css", app->state_dir);
    snprintf(app->panel_css_path, sizeof(app->panel_css_path), "%s/tray/tray-panel.css", app->config_dir);

    load_config_file(app->conf_path, &app->cfg);
    load_pinned_keys(app);
}

static void tray_item_free(gpointer data) {
    TrayItem *it = (TrayItem *)data;
    if (!it) return;
    g_free(it->full_id);
    g_free(it->bus_name);
    g_free(it->object_path);
    g_free(it->owner_unique);
    g_free(it->id);
    g_free(it->title);
    g_free(it->tooltip_title);
    g_free(it->tooltip_desc);
    g_free(it->icon_name);
    g_free(it->icon_theme_path);
    g_free(it->menu_path);
    if (it->pixmap) g_object_unref(it->pixmap);
    g_free(it);
}

static void tray_host_free(gpointer data) {
    TrayHost *h = (TrayHost *)data;
    if (!h) return;
    g_free(h->service);
    g_free(h->owner_unique);
    g_free(h);
}

static const char *item_display_name(const TrayItem *it) {
    if (it->title && it->title[0]) return it->title;
    if (it->tooltip_title && it->tooltip_title[0]) return it->tooltip_title;
    if (it->id && it->id[0]) return it->id;
    return it->bus_name ? it->bus_name : "Background App";
}

static void strip_markup_copy(const char *src, char *dst, size_t dst_size) {
    if (!dst || dst_size == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t j = 0;
    bool in_tag = false;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_size; i++) {
        char c = src[i];
        if (c == '<') {
            in_tag = true;
            continue;
        }
        if (c == '>') {
            in_tag = false;
            continue;
        }
        if (in_tag) continue;
        if (c == '\r' || c == '\n') c = ' ';
        dst[j++] = c;
    }
    dst[j] = '\0';
    trim_inplace(dst);
}

static bool is_generic_sni_id(const char *id) {
    if (!id || !id[0]) return true;
    if (g_ascii_strncasecmp(id, "chrome_status_icon", 18) == 0) return true;
    if (g_ascii_strcasecmp(id, "StatusNotifierItem") == 0) return true;
    if (g_ascii_strcasecmp(id, "appindicator") == 0) return true;
    return false;
}

static bool is_ephemeral_bus_name(const char *bus) {
    if (!bus || !bus[0]) return true;
    if (bus[0] == ':') return true;
    if (g_str_has_prefix(bus, "org.kde.StatusNotifierItem-")) return true;
    return false;
}

static char *sanitize_key_fragment(const char *src) {
    char buf[256];
    strip_markup_copy(src, buf, sizeof(buf));
    return g_strdup(buf);
}

/* Produce a restart-stable key for persisting pinned status across sessions. */
static char *item_persist_key(const TrayItem *it) {
    if (!it) return g_strdup("");
    if (!is_generic_sni_id(it->id)) {
        char *clean = sanitize_key_fragment(it->id);
        if (clean[0]) return clean;
        g_free(clean);
    }
    if (it->title && it->title[0]) {
        char *clean = sanitize_key_fragment(it->title);
        if (clean[0]) {
            char *res = g_strdup_printf("title:%s", clean);
            g_free(clean);
            return res;
        }
        g_free(clean);
    }
    if (it->tooltip_title && it->tooltip_title[0]) {
        char *clean = sanitize_key_fragment(it->tooltip_title);
        if (clean[0]) {
            char *res = g_strdup_printf("title:%s", clean);
            g_free(clean);
            return res;
        }
        g_free(clean);
    }
    if (!is_ephemeral_bus_name(it->bus_name)) {
        return g_strdup(it->bus_name);
    }
    if (it->id && it->id[0]) {
        char *clean = sanitize_key_fragment(it->id);
        if (clean[0]) return clean;
        g_free(clean);
    }
    return g_strdup(it->full_id ? it->full_id : "");
}

static bool pinned_key_matches_item(const char *pinned_key, const TrayItem *it, const char *computed_key) {
    if (!pinned_key || !pinned_key[0] || !it) return false;
    if (computed_key && computed_key[0] && g_ascii_strcasecmp(pinned_key, computed_key) == 0) {
        return true;
    }
    if (!is_generic_sni_id(it->id) && g_ascii_strcasecmp(pinned_key, it->id) == 0) {
        return true;
    }
    if (it->title && it->title[0] && g_ascii_strcasecmp(pinned_key, it->title) == 0) {
        return true;
    }
    if (it->tooltip_title && it->tooltip_title[0] && g_ascii_strcasecmp(pinned_key, it->tooltip_title) == 0) {
        return true;
    }
    return false;
}

static int find_pinned_index_for_item(const TrayApp *app, const TrayItem *it) {
    if (!app || !app->pinned_keys || !it) return -1;
    char *computed = item_persist_key(it);
    int found = -1;
    for (guint i = 0; i < app->pinned_keys->len; i++) {
        const char *pk = (const char *)g_ptr_array_index(app->pinned_keys, i);
        if (pinned_key_matches_item(pk, it, computed)) {
            found = (int)i;
            break;
        }
    }
    g_free(computed);
    return found;
}

/* ===================== ARGB32 -> RGBA Pixbuf Conversion ===================== */

static void free_pixbuf_rgba(guchar *pixels, gpointer data) {
    (void)data;
    g_free(pixels);
}

static GdkPixbuf *pixbuf_from_sni_argb(int width, int height, const uint8_t *argb, size_t len) {
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024) return NULL;
    size_t expected = (size_t)width * (size_t)height * 4;
    if (!argb || len < expected) return NULL;

    guchar *rgba = (guchar *)g_malloc(expected);
    for (size_t i = 0; i < expected; i += 4) {
        /* SNI IconPixmap uses network byte order (big-endian) ARGB32 */
        rgba[i + 0] = argb[i + 1]; /* R */
        rgba[i + 1] = argb[i + 2]; /* G */
        rgba[i + 2] = argb[i + 3]; /* B */
        rgba[i + 3] = argb[i + 0]; /* A */
    }

    GdkPixbuf *raw = gdk_pixbuf_new_from_data(
        rgba, GDK_COLORSPACE_RGB, TRUE, 8,
        width, height, width * 4,
        free_pixbuf_rgba, NULL
    );
    if (!raw) {
        g_free(rgba);
        return NULL;
    }
    if (width == ICON_PX && height == ICON_PX) {
        return raw;
    }
    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(raw, ICON_PX, ICON_PX, GDK_INTERP_BILINEAR);
    g_object_unref(raw);
    return scaled;
}

static GdkPixbuf *parse_best_sni_pixmap(GVariant *pixmap_array) {
    if (!pixmap_array || !g_variant_is_of_type(pixmap_array, G_VARIANT_TYPE("a(iiay)"))) {
        return NULL;
    }

    GVariantIter iter;
    g_variant_iter_init(&iter, pixmap_array);

    int best_w = 0, best_h = 0;
    GVariant *best_bytes = NULL;

    int w = 0, h = 0;
    GVariant *bytes_var = NULL;
    while (g_variant_iter_next(&iter, "(ii@ay)", &w, &h, &bytes_var)) {
        if (w > 0 && h > 0) {
            bool take = false;
            if (!best_bytes) {
                take = true;
            } else if (best_w < ICON_PX && w > best_w) {
                take = true;
            } else if (best_w >= ICON_PX && w >= ICON_PX && w < best_w) {
                take = true;
            }
            if (take) {
                if (best_bytes) g_variant_unref(best_bytes);
                best_bytes = bytes_var;
                best_w = w;
                best_h = h;
                bytes_var = NULL;
            }
        }
        if (bytes_var) g_variant_unref(bytes_var);
    }

    if (!best_bytes) return NULL;
    gsize n_bytes = 0;
    const uint8_t *raw = (const uint8_t *)g_variant_get_fixed_array(best_bytes, &n_bytes, 1);
    GdkPixbuf *pb = pixbuf_from_sni_argb(best_w, best_h, raw, (size_t)n_bytes);
    g_variant_unref(best_bytes);
    return pb;
}

static GdkPixbuf *load_icon_from_path_or_theme(const char *icon_name, const char *theme_path) {
    if (!icon_name || !icon_name[0]) return NULL;

    /* 1. Direct file path */
    if (icon_name[0] == '/' && access(icon_name, R_OK) == 0) {
        return gdk_pixbuf_new_from_file_at_scale(icon_name, ICON_PX, ICON_PX, TRUE, NULL);
    }

    /* 2. Custom IconThemePath */
    if (theme_path && theme_path[0]) {
        static const char *const exts[] = {"", ".png", ".svg", ".xpm"};
        for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
            char candidate[1024];
            snprintf(candidate, sizeof(candidate), "%s/%s%s", theme_path, icon_name, exts[i]);
            if (access(candidate, R_OK) == 0) {
                GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(candidate, ICON_PX, ICON_PX, TRUE, NULL);
                if (pb) return pb;
            }
        }
        GtkIconTheme *custom_theme = gtk_icon_theme_new();
        gtk_icon_theme_prepend_search_path(custom_theme, theme_path);
        GdkPixbuf *pb = gtk_icon_theme_load_icon(
            custom_theme, icon_name, ICON_PX,
            GTK_ICON_LOOKUP_FORCE_SIZE | GTK_ICON_LOOKUP_USE_BUILTIN, NULL
        );
        g_object_unref(custom_theme);
        if (pb) return pb;
    }

    /* 3. Default desktop icon theme */
    GtkIconTheme *def = gtk_icon_theme_get_default();
    if (def) {
        GdkPixbuf *pb = gtk_icon_theme_load_icon(
            def, icon_name, ICON_PX,
            GTK_ICON_LOOKUP_FORCE_SIZE | GTK_ICON_LOOKUP_USE_BUILTIN, NULL
        );
        if (pb) return pb;
    }
    return NULL;
}

/* ===================== JSON Formatting (for --watch) ===================== */

static void append_json_escaped(GString *out, const char *s) {
    if (!s) return;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  g_string_append(out, "\\\""); break;
            case '\\': g_string_append(out, "\\\\"); break;
            case '\b': g_string_append(out, "\\b"); break;
            case '\f': g_string_append(out, "\\f"); break;
            case '\n': g_string_append(out, "\\n"); break;
            case '\r': g_string_append(out, "\\r"); break;
            case '\t': g_string_append(out, "\\t"); break;
            default:
                if (*p < 0x20) {
                    g_string_append_printf(out, "\\u%04x", (unsigned int)*p);
                } else {
                    g_string_append_c(out, (char)*p);
                }
                break;
        }
    }
}

static char *format_waybar_json(int overflow_count, int total_count, int max_visible,
                                bool popup_open, const char *const *names, int name_count) {
    (void)max_visible;
    GString *js = g_string_new("{");
    if (total_count <= 0) {
        g_string_append(js, "\"text\":\"\",\"class\":\"empty\",\"tooltip\":\"\"}");
        return g_string_free(js, FALSE);
    }

    const char *arrow = popup_open ? "󰅃" : "󰅀";
    int in_bar_count = total_count - overflow_count;
    if (in_bar_count < 0) in_bar_count = 0;

    if (overflow_count <= 0) {
        const char *cls = popup_open ? "open" : "all-pinned";
        GString *tip = g_string_new("");
        g_string_append_printf(tip, "托盘应用管理（顶栏显示 %d 个，无隐藏）\n左键点击展开面板，可自由拖动显示或隐藏",
                               in_bar_count);
        g_string_append_printf(js, "\"text\":\"%s\",\"class\":\"%s\",\"tooltip\":\"", arrow, cls);
        append_json_escaped(js, tip->str);
        g_string_append(js, "\"}");
        g_string_free(tip, TRUE);
        return g_string_free(js, FALSE);
    }

    const char *cls = popup_open ? "open" : "has-overflow";
    GString *tip = g_string_new("");
    g_string_append_printf(tip, "隐藏的后台应用 (%d/%d，顶栏显示 %d)",
                           overflow_count, total_count, in_bar_count);
    for (int i = 0; i < name_count; i++) {
        if (names[i] && names[i][0]) {
            g_string_append(tip, "\n• ");
            g_string_append(tip, names[i]);
        }
    }
    g_string_append(tip, "\n左键点击展开管理，可拖动应用到顶栏显示或隐藏");

    g_string_append_printf(js, "\"text\":\"%s +%d\",\"class\":\"%s\",\"tooltip\":\"",
                           arrow, overflow_count, cls);
    append_json_escaped(js, tip->str);
    g_string_append(js, "\"}");

    g_string_free(tip, TRUE);
    return g_string_free(js, FALSE);
}

/* ===================== Forward Declarations ===================== */

static void emit_status_changed(TrayApp *app);
static void rebuild_popup_list(TrayApp *app);
static void hide_popup(TrayApp *app);
static void cancel_drag(TrayApp *app);
static void fetch_item_properties_async(TrayApp *app, TrayItem *item);

/* ===================== Core Pinned / Overflow Ordering Logic ===================== */

static int count_in_bar(const GPtrArray *items) {
    int n = 0;
    for (guint i = 0; i < items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(items, i);
        if (it->in_bar) n++;
    }
    return n;
}

static int count_overflow(const GPtrArray *items) {
    int n = 0;
    for (guint i = 0; i < items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(items, i);
        if (!it->in_bar) n++;
    }
    return n;
}

static void emit_snw_item_signal(TrayApp *app, const char *sig_name, const char *full_id) {
    if (!app->conn || !app->watcher_acquired || !full_id) return;
    g_dbus_connection_emit_signal(
        app->conn, NULL, SNW_OBJECT_PATH, SNW_INTERFACE, sig_name,
        g_variant_new("(s)", full_id), NULL
    );
}

typedef struct {
    TrayItem *item;
    int pin_rank;
    guint orig_idx;
} BarSortEntry;

static int cmp_bar_sort_entry(const void *a, const void *b) {
    const BarSortEntry *ea = (const BarSortEntry *)a;
    const BarSortEntry *eb = (const BarSortEntry *)b;
    if (ea->pin_rank != eb->pin_rank) return ea->pin_rank - eb->pin_rank;
    if (ea->orig_idx < eb->orig_idx) return -1;
    if (ea->orig_idx > eb->orig_idx) return 1;
    return 0;
}

/* Build ordered list of TrayItem* that should appear on Waybar's top bar. */
static GPtrArray *compute_desired_bar_items(TrayApp *app) {
    GPtrArray *desired = g_ptr_array_new();
    if (!app->items || app->items->len == 0) return desired;

    if (!app->cfg.pinned_mode) {
        int max_v = app->cfg.max_visible;
        if (max_v < 0) max_v = 0;
        for (guint i = 0; i < app->items->len && (int)desired->len < max_v; i++) {
            g_ptr_array_add(desired, g_ptr_array_index(app->items, i));
        }
        return desired;
    }

    BarSortEntry *entries = g_new0(BarSortEntry, app->items->len);
    guint n_entries = 0;
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        int rank = find_pinned_index_for_item(app, it);
        if (rank >= 0) {
            entries[n_entries].item = it;
            entries[n_entries].pin_rank = rank;
            entries[n_entries].orig_idx = i;
            n_entries++;
        }
    }
    if (n_entries > 1) {
        qsort(entries, n_entries, sizeof(BarSortEntry), cmp_bar_sort_entry);
    }
    for (guint i = 0; i < n_entries; i++) {
        g_ptr_array_add(desired, entries[i].item);
    }
    g_free(entries);
    return desired;
}

static bool str_array_contains(const GPtrArray *arr, const char *s) {
    for (guint i = 0; i < arr->len; i++) {
        if (strcmp((const char *)g_ptr_array_index(arr, i), s) == 0) return true;
    }
    return false;
}

static bool is_str_subsequence(const GPtrArray *sub, const GPtrArray *full) {
    guint j = 0;
    for (guint i = 0; i < full->len && j < sub->len; i++) {
        const char *f = (const char *)g_ptr_array_index(full, i);
        const char *s = (const char *)g_ptr_array_index(sub, j);
        if (strcmp(f, s) == 0) j++;
    }
    return j == sub->len;
}

static bool is_str_prefix(const GPtrArray *prefix, const GPtrArray *full) {
    if (prefix->len > full->len) return false;
    for (guint i = 0; i < prefix->len; i++) {
        if (strcmp((const char *)g_ptr_array_index(prefix, i),
                   (const char *)g_ptr_array_index(full, i)) != 0) {
            return false;
        }
    }
    return true;
}

static void sync_bar_order_dbus(TrayApp *app, GPtrArray *desired_ids, bool emit_dbus) {
    if (!app->bar_order) {
        app->bar_order = g_ptr_array_new_with_free_func(g_free);
    }

    if (emit_dbus && app->conn && app->watcher_acquired) {
        if (is_str_subsequence(desired_ids, app->bar_order)) {
            /* Fast path A: pure removals, relative order preserved -> zero flicker */
            for (guint i = 0; i < app->bar_order->len; i++) {
                const char *old_id = (const char *)g_ptr_array_index(app->bar_order, i);
                if (!str_array_contains(desired_ids, old_id)) {
                    emit_snw_item_signal(app, "StatusNotifierItemUnregistered", old_id);
                }
            }
        } else if (is_str_prefix(app->bar_order, desired_ids)) {
            /* Fast path B: pure append at end -> zero flicker */
            for (guint i = app->bar_order->len; i < desired_ids->len; i++) {
                const char *new_id = (const char *)g_ptr_array_index(desired_ids, i);
                emit_snw_item_signal(app, "StatusNotifierItemRegistered", new_id);
            }
        } else {
            /* General path: middle insertion or reordering -> diff from first changed slot */
            guint common = 0;
            while (common < app->bar_order->len && common < desired_ids->len
                   && strcmp((const char *)g_ptr_array_index(app->bar_order, common),
                             (const char *)g_ptr_array_index(desired_ids, common)) == 0) {
                common++;
            }
            for (guint i = common; i < app->bar_order->len; i++) {
                emit_snw_item_signal(app, "StatusNotifierItemUnregistered",
                                     (const char *)g_ptr_array_index(app->bar_order, i));
            }
            for (guint i = common; i < desired_ids->len; i++) {
                emit_snw_item_signal(app, "StatusNotifierItemRegistered",
                                     (const char *)g_ptr_array_index(desired_ids, i));
            }
        }
    }

    g_ptr_array_set_size(app->bar_order, 0);
    for (guint i = 0; i < desired_ids->len; i++) {
        g_ptr_array_add(app->bar_order, g_strdup((const char *)g_ptr_array_index(desired_ids, i)));
    }
}

static void rebalance_items(TrayApp *app, bool emit_dbus) {
    GPtrArray *desired = compute_desired_bar_items(app);

    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        it->in_bar = false;
    }

    GPtrArray *desired_ids = g_ptr_array_new();
    for (guint i = 0; i < desired->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(desired, i);
        it->in_bar = true;
        g_ptr_array_add(desired_ids, it->full_id);
    }

    sync_bar_order_dbus(app, desired_ids, emit_dbus);

    g_ptr_array_unref(desired_ids);
    g_ptr_array_unref(desired);

    if (emit_dbus) {
        emit_status_changed(app);
        if (app->is_visible) {
            if (app->press_pending || app->drag_active) {
                app->pending_rebuild = true;
            } else if (app->items->len == 0) {
                hide_popup(app);
            } else {
                rebuild_popup_list(app);
            }
        }
    }
}

static void pin_item_at_visual_index(TrayApp *app, TrayItem *target, int visual_idx, bool emit_dbus) {
    if (!app || !target) return;
    if (!app->pinned_keys) {
        app->pinned_keys = g_ptr_array_new_with_free_func(g_free);
    }

    /* Switch into pinned mode if user explicitly drags/pins */
    app->cfg.pinned_mode = true;

    /* Snapshot current active pinned items excluding `target` so we can map visual_idx
     * accurately into app->pinned_keys while preserving any offline pinned apps. */
    GPtrArray *active_bar = compute_desired_bar_items(app);
    GPtrArray *other_bar = g_ptr_array_new();
    for (guint i = 0; i < active_bar->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(active_bar, i);
        if (it != target) {
            g_ptr_array_add(other_bar, it);
        }
    }
    g_ptr_array_unref(active_bar);

    char *key = item_persist_key(target);
    if (!key || !key[0]) {
        g_free(key);
        g_ptr_array_unref(other_bar);
        return;
    }

    /* Remove any existing pinned entry matching this item */
    for (gint i = (gint)app->pinned_keys->len - 1; i >= 0; i--) {
        const char *pk = (const char *)g_ptr_array_index(app->pinned_keys, (guint)i);
        if (pinned_key_matches_item(pk, target, key)) {
            g_ptr_array_remove_index(app->pinned_keys, (guint)i);
        }
    }

    int insert_pos = (int)app->pinned_keys->len;
    if (visual_idx < 0) visual_idx = 0;
    if (visual_idx < (int)other_bar->len) {
        TrayItem *anchor = (TrayItem *)g_ptr_array_index(other_bar, (guint)visual_idx);
        int anchor_pos = find_pinned_index_for_item(app, anchor);
        if (anchor_pos >= 0) {
            insert_pos = anchor_pos;
        }
    }
    g_ptr_array_unref(other_bar);

    if (insert_pos < 0) insert_pos = 0;
    if (insert_pos > (int)app->pinned_keys->len) insert_pos = (int)app->pinned_keys->len;
    g_ptr_array_insert(app->pinned_keys, insert_pos, key);

    save_pinned_keys(app);
    rebalance_items(app, emit_dbus);
}

static void unpin_item(TrayApp *app, TrayItem *target, bool emit_dbus) {
    if (!app || !target || !app->pinned_keys) return;
    app->cfg.pinned_mode = true;

    char *key = item_persist_key(target);
    bool removed = false;
    for (gint i = (gint)app->pinned_keys->len - 1; i >= 0; i--) {
        const char *pk = (const char *)g_ptr_array_index(app->pinned_keys, (guint)i);
        if (pinned_key_matches_item(pk, target, key)) {
            g_ptr_array_remove_index(app->pinned_keys, (guint)i);
            removed = true;
        }
    }
    g_free(key);

    if (removed) {
        save_pinned_keys(app);
    }
    rebalance_items(app, emit_dbus);
}

static TrayItem *find_item_by_full_id(TrayApp *app, const char *full_id) {
    if (!full_id) return NULL;
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (strcmp(it->full_id, full_id) == 0) return it;
    }
    return NULL;
}

static TrayItem *find_item_by_owner_path(TrayApp *app, const char *owner_unique, const char *object_path) {
    if (!owner_unique || !object_path) return NULL;
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (it->owner_unique && strcmp(it->owner_unique, owner_unique) == 0
            && strcmp(it->object_path, object_path) == 0) {
            return it;
        }
    }
    return NULL;
}

static bool add_tray_item(TrayApp *app, const char *bus_name, const char *object_path,
                          const char *owner_unique, bool emit_dbus) {
    if (!bus_name || !bus_name[0] || !object_path || object_path[0] != '/') return false;

    char *full_id = g_strdup_printf("%s%s", bus_name, object_path);
    if (find_item_by_full_id(app, full_id) != NULL
        || (owner_unique && find_item_by_owner_path(app, owner_unique, object_path) != NULL)) {
        g_free(full_id);
        return false;
    }

    TrayItem *it = (TrayItem *)g_new0(TrayItem, 1);
    it->full_id = full_id;
    it->bus_name = g_strdup(bus_name);
    it->object_path = g_strdup(object_path);
    it->owner_unique = owner_unique ? g_strdup(owner_unique) : g_strdup(bus_name);
    it->in_bar = false;

    g_ptr_array_add(app->items, it);

    /* Always fetch SNI metadata for every item so pinned matching & popup UI have real icons/titles. */
    if (app->conn) {
        fetch_item_properties_async(app, it);
    }

    rebalance_items(app, emit_dbus);
    return true;
}

static void remove_items_for_owner(TrayApp *app, const char *name_gone, bool emit_dbus) {
    bool changed = false;
    for (gint i = (gint)app->items->len - 1; i >= 0; i--) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, (guint)i);
        if ((it->owner_unique && strcmp(it->owner_unique, name_gone) == 0)
            || strcmp(it->bus_name, name_gone) == 0) {
            if (app->drag_active && app->drag_full_id && strcmp(app->drag_full_id, it->full_id) == 0) {
                cancel_drag(app);
            }
            g_ptr_array_remove_index(app->items, (guint)i);
            changed = true;
        }
    }
    if (changed) {
        rebalance_items(app, emit_dbus);
    }
}

static void remove_hosts_for_owner(TrayApp *app, const char *name_gone) {
    bool had_hosts = (app->hosts->len > 0);
    for (gint i = (gint)app->hosts->len - 1; i >= 0; i--) {
        TrayHost *h = (TrayHost *)g_ptr_array_index(app->hosts, (guint)i);
        if ((h->owner_unique && strcmp(h->owner_unique, name_gone) == 0)
            || strcmp(h->service, name_gone) == 0) {
            g_ptr_array_remove_index(app->hosts, (guint)i);
        }
    }
    if (had_hosts && app->hosts->len == 0 && app->conn && app->watcher_acquired) {
        g_dbus_connection_emit_signal(
            app->conn, NULL, SNW_OBJECT_PATH, SNW_INTERFACE,
            "StatusNotifierHostUnregistered", NULL, NULL
        );
    }
}

/* ===================== Async SNI Property Fetching ===================== */

typedef struct {
    TrayApp *app;
    char *full_id;
} PropFetchCtx;

static void on_sni_get_all_done(GObject *source, GAsyncResult *res, gpointer user_data) {
    PropFetchCtx *ctx = (PropFetchCtx *)user_data;
    TrayApp *app = ctx->app;
    GError *err = NULL;

    GVariant *ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
    TrayItem *it = find_item_by_full_id(app, ctx->full_id);
    if (err) {
        g_error_free(err);
        if (it) {
            it->props_loaded = true;
            rebalance_items(app, true);
        }
        g_free(ctx->full_id);
        g_free(ctx);
        return;
    }

    if (it && ret) {
        GVariant *dict = NULL;
        g_variant_get(ret, "(@a{sv})", &dict);
        if (dict) {
            GVariantIter iter;
            const char *key = NULL;
            GVariant *val = NULL;
            g_variant_iter_init(&iter, dict);

            while (g_variant_iter_next(&iter, "{&sv}", &key, &val)) {
                if (strcmp(key, "Id") == 0 && g_variant_is_of_type(val, G_VARIANT_TYPE_STRING)) {
                    g_free(it->id);
                    it->id = g_strdup(g_variant_get_string(val, NULL));
                } else if (strcmp(key, "Title") == 0 && g_variant_is_of_type(val, G_VARIANT_TYPE_STRING)) {
                    g_free(it->title);
                    it->title = g_strdup(g_variant_get_string(val, NULL));
                } else if (strcmp(key, "IconName") == 0 && g_variant_is_of_type(val, G_VARIANT_TYPE_STRING)) {
                    g_free(it->icon_name);
                    it->icon_name = g_strdup(g_variant_get_string(val, NULL));
                } else if (strcmp(key, "IconThemePath") == 0 && g_variant_is_of_type(val, G_VARIANT_TYPE_STRING)) {
                    g_free(it->icon_theme_path);
                    it->icon_theme_path = g_strdup(g_variant_get_string(val, NULL));
                } else if (strcmp(key, "Menu") == 0
                           && (g_variant_is_of_type(val, G_VARIANT_TYPE_OBJECT_PATH)
                               || g_variant_is_of_type(val, G_VARIANT_TYPE_STRING))) {
                    g_free(it->menu_path);
                    it->menu_path = g_strdup(g_variant_get_string(val, NULL));
                } else if (strcmp(key, "ItemIsMenu") == 0 && g_variant_is_of_type(val, G_VARIANT_TYPE_BOOLEAN)) {
                    it->item_is_menu = g_variant_get_boolean(val);
                } else if (strcmp(key, "IconPixmap") == 0) {
                    GdkPixbuf *pb = parse_best_sni_pixmap(val);
                    if (pb) {
                        if (it->pixmap) g_object_unref(it->pixmap);
                        it->pixmap = pb;
                    }
                } else if (strcmp(key, "ToolTip") == 0
                           && g_variant_is_of_type(val, G_VARIANT_TYPE("(sa(iiay)ss)"))) {
                    const char *tt_icon = NULL, *tt_title = NULL, *tt_desc = NULL;
                    GVariant *tt_pix = NULL;
                    g_variant_get(val, "(&s@a(iiay)&s&s)", &tt_icon, &tt_pix, &tt_title, &tt_desc);
                    g_free(it->tooltip_title);
                    g_free(it->tooltip_desc);
                    char clean_t[256], clean_d[512];
                    strip_markup_copy(tt_title, clean_t, sizeof(clean_t));
                    strip_markup_copy(tt_desc, clean_d, sizeof(clean_d));
                    it->tooltip_title = g_strdup(clean_t);
                    it->tooltip_desc = g_strdup(clean_d);
                    if (tt_pix) g_variant_unref(tt_pix);
                }
                g_variant_unref(val);
            }
            g_variant_unref(dict);
        }
        it->props_loaded = true;
        /* Rebalance now that Id/Title are available for pinned_keys matching */
        rebalance_items(app, true);
    }

    if (ret) g_variant_unref(ret);
    g_free(ctx->full_id);
    g_free(ctx);
}

static void fetch_item_properties_async(TrayApp *app, TrayItem *item) {
    if (!app->conn || !item) return;
    PropFetchCtx *ctx = (PropFetchCtx *)g_new0(PropFetchCtx, 1);
    ctx->app = app;
    ctx->full_id = g_strdup(item->full_id);

    g_dbus_connection_call(
        app->conn,
        item->bus_name,
        item->object_path,
        "org.freedesktop.DBus.Properties",
        "GetAll",
        g_variant_new("(s)", SNI_INTERFACE),
        G_VARIANT_TYPE("(a{sv})"),
        G_DBUS_CALL_FLAGS_NONE,
        2000,
        NULL,
        on_sni_get_all_done,
        ctx
    );
}

/* ===================== DBusMenu (com.canonical.dbusmenu) ===================== */

typedef struct {
    TrayApp *app;
    char *bus_name;
    char *menu_path;
    int item_id;
} MenuActCtx;

static void menu_act_ctx_free(gpointer data, GClosure *closure) {
    (void)closure;
    MenuActCtx *ctx = (MenuActCtx *)data;
    if (!ctx) return;
    g_free(ctx->bus_name);
    g_free(ctx->menu_path);
    g_free(ctx);
}

static void on_dbusmenu_item_activate(GtkMenuItem *mi, gpointer user_data) {
    (void)mi;
    MenuActCtx *ctx = (MenuActCtx *)user_data;
    TrayApp *app = ctx->app;
    if (app->conn) {
        g_dbus_connection_call(
            app->conn,
            ctx->bus_name,
            ctx->menu_path,
            DBUSMENU_IFACE,
            "Event",
            g_variant_new("(isvu)", (gint32)ctx->item_id, "clicked",
                          g_variant_new_string(""), (guint32)time(NULL)),
            NULL,
            G_DBUS_CALL_FLAGS_NONE,
            1500,
            NULL,
            NULL,
            NULL
        );
    }
    app->submenu_open = false;
    hide_popup(app);
}

static void build_gtk_menu_from_layout(TrayApp *app, const char *bus_name,
                                       const char *menu_path, GtkWidget *gtk_menu,
                                       GVariant *children_av) {
    GVariantIter iter;
    g_variant_iter_init(&iter, children_av);
    GVariant *child_box = NULL;

    while (g_variant_iter_next(&iter, "v", &child_box)) {
        if (!g_variant_is_of_type(child_box, G_VARIANT_TYPE("(ia{sv}av)"))) {
            g_variant_unref(child_box);
            continue;
        }
        gint32 id = 0;
        GVariant *props = NULL;
        GVariant *sub_children = NULL;
        g_variant_get(child_box, "(i@a{sv}@av)", &id, &props, &sub_children);

        bool visible = true;
        bool enabled = true;
        const char *type = "standard";
        const char *label = "";
        const char *toggle_type = "";
        gint32 toggle_state = -1;
        const char *children_display = "";

        GVariantIter piter;
        const char *pk = NULL;
        GVariant *pv = NULL;
        g_variant_iter_init(&piter, props);
        while (g_variant_iter_next(&piter, "{&sv}", &pk, &pv)) {
            if (strcmp(pk, "visible") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_BOOLEAN)) {
                visible = g_variant_get_boolean(pv);
            } else if (strcmp(pk, "enabled") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_BOOLEAN)) {
                enabled = g_variant_get_boolean(pv);
            } else if (strcmp(pk, "type") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_STRING)) {
                type = g_variant_get_string(pv, NULL);
            } else if (strcmp(pk, "label") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_STRING)) {
                label = g_variant_get_string(pv, NULL);
            } else if (strcmp(pk, "toggle-type") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_STRING)) {
                toggle_type = g_variant_get_string(pv, NULL);
            } else if (strcmp(pk, "toggle-state") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_INT32)) {
                toggle_state = g_variant_get_int32(pv);
            } else if (strcmp(pk, "children-display") == 0 && g_variant_is_of_type(pv, G_VARIANT_TYPE_STRING)) {
                children_display = g_variant_get_string(pv, NULL);
            }
            g_variant_unref(pv);
        }

        if (visible) {
            GtkWidget *mi = NULL;
            if (strcmp(type, "separator") == 0) {
                mi = gtk_separator_menu_item_new();
            } else if (strcmp(toggle_type, "checkmark") == 0 || strcmp(toggle_type, "radio") == 0) {
                mi = gtk_check_menu_item_new_with_mnemonic(label);
                if (strcmp(toggle_type, "radio") == 0) {
                    gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(mi), TRUE);
                }
                gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mi), toggle_state == 1);
            } else {
                mi = gtk_menu_item_new_with_mnemonic(label);
            }

            if (mi) {
                gtk_widget_set_sensitive(mi, enabled ? TRUE : FALSE);
                gsize n_sub = g_variant_n_children(sub_children);
                if (n_sub > 0 || strcmp(children_display, "submenu") == 0) {
                    GtkWidget *sub = gtk_menu_new();
                    build_gtk_menu_from_layout(app, bus_name, menu_path, sub, sub_children);
                    gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi), sub);
                } else if (strcmp(type, "separator") != 0 && enabled) {
                    MenuActCtx *act = (MenuActCtx *)g_new0(MenuActCtx, 1);
                    act->app = app;
                    act->bus_name = g_strdup(bus_name);
                    act->menu_path = g_strdup(menu_path);
                    act->item_id = id;
                    g_signal_connect_data(
                        mi, "activate",
                        G_CALLBACK(on_dbusmenu_item_activate),
                        act, menu_act_ctx_free, 0
                    );
                }
                gtk_menu_shell_append(GTK_MENU_SHELL(gtk_menu), mi);
            }
        }

        g_variant_unref(props);
        g_variant_unref(sub_children);
        g_variant_unref(child_box);
    }
}

static gboolean destroy_menu_idle(gpointer user_data) {
    GtkWidget *menu = GTK_WIDGET(user_data);
    gtk_widget_destroy(menu);
    return G_SOURCE_REMOVE;
}

static void on_dbusmenu_done(GtkMenuShell *shell, gpointer user_data) {
    TrayApp *app = (TrayApp *)user_data;
    app->submenu_open = false;
    g_idle_add(destroy_menu_idle, shell);
}

static void open_item_dbusmenu(TrayApp *app, TrayItem *it, GtkWidget *anchor_widget) {
    if (!app->conn || !it || !it->menu_path || !it->menu_path[0]) return;

    GVariant *about = g_dbus_connection_call_sync(
        app->conn, it->bus_name, it->menu_path, DBUSMENU_IFACE,
        "AboutToShow", g_variant_new("(i)", 0), NULL,
        G_DBUS_CALL_FLAGS_NONE, 500, NULL, NULL
    );
    if (about) g_variant_unref(about);

    static const char *const props[] = {
        "label", "enabled", "visible", "type",
        "toggle-type", "toggle-state", "children-display", "icon-name",
        NULL
    };
    GVariant *reply = g_dbus_connection_call_sync(
        app->conn, it->bus_name, it->menu_path, DBUSMENU_IFACE,
        "GetLayout", g_variant_new("(ii^as)", 0, -1, props),
        G_VARIANT_TYPE("(u(ia{sv}av))"),
        G_DBUS_CALL_FLAGS_NONE, 1200, NULL, NULL
    );
    if (!reply) return;

    guint32 rev = 0;
    gint32 root_id = 0;
    GVariant *root_props = NULL;
    GVariant *root_children = NULL;
    g_variant_get(reply, "(u(i@a{sv}@av))", &rev, &root_id, &root_props, &root_children);

    if (root_children && g_variant_n_children(root_children) > 0) {
        GtkWidget *menu = gtk_menu_new();
        build_gtk_menu_from_layout(app, it->bus_name, it->menu_path, menu, root_children);
        g_signal_connect(menu, "selection-done", G_CALLBACK(on_dbusmenu_done), app);
        gtk_widget_show_all(menu);
        app->submenu_open = true;
        if (anchor_widget && gtk_widget_get_realized(anchor_widget)) {
            gtk_menu_popup_at_widget(
                GTK_MENU(menu), anchor_widget,
                GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, NULL
            );
        } else {
            gtk_menu_popup_at_pointer(GTK_MENU(menu), NULL);
        }
    }

    if (root_props) g_variant_unref(root_props);
    if (root_children) g_variant_unref(root_children);
    g_variant_unref(reply);
}

static void activate_item_method(TrayApp *app, TrayItem *it, const char *method) {
    if (!app->conn || !it) return;
    g_dbus_connection_call(
        app->conn, it->bus_name, it->object_path, SNI_INTERFACE,
        method, g_variant_new("(ii)", 0, 0), NULL,
        G_DBUS_CALL_FLAGS_NONE, 1500, NULL, NULL, NULL
    );
}

/* ===================== CSS & Popup Window ===================== */

static void reload_css_if_needed(TrayApp *app, bool force) {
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

    GString *combined = g_string_new("");
    if (theme_buf) {
        g_string_append(combined, theme_buf);
        g_string_append_c(combined, '\n');
    }
    if (panel_buf) {
        g_string_append(combined, panel_buf);
    }

    if (!app->css_provider) {
        app->css_provider = gtk_css_provider_new();
        GdkScreen *screen = gdk_screen_get_default();
        if (screen) {
            gtk_style_context_add_provider_for_screen(
                screen, GTK_STYLE_PROVIDER(app->css_provider),
                GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
            );
        }
    }
    gtk_css_provider_load_from_data(app->css_provider, combined->str, (gssize)combined->len, NULL);

    g_string_free(combined, TRUE);
    g_free(theme_buf);
    g_free(panel_buf);
}

static void apply_popup_margins(TrayApp *app) {
    int top_margin = app->cfg.gap_px;
    if (is_autohide_enabled(app)) {
        top_margin += app->cfg.bar_height_px;
    }
    gtk_layer_set_margin(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_TOP, top_margin);

    int r_margin = app->cfg.right_margin_px;
    GdkDisplay *disp = gdk_display_get_default();
    if (disp) {
        GdkMonitor *mon = gdk_display_get_primary_monitor(disp);
        if (!mon) mon = gdk_display_get_monitor(disp, 0);
        if (mon) {
            GdkRectangle geom;
            gdk_monitor_get_geometry(mon, &geom);
            int max_r = geom.width - PANEL_WIDTH_PX - 24;
            if (max_r < 8) max_r = 8;
            if (r_margin > max_r) r_margin = max_r;
        }
    }
    if (r_margin < 8) r_margin = 8;
    gtk_layer_set_margin(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_RIGHT, r_margin);
}

/* ===================== Drag-and-Drop Helpers ===================== */

static void set_popup_cursor(TrayApp *app, const char *cursor_name) {
    if (!app->popup || !gtk_widget_get_realized(app->popup)) return;
    GdkWindow *win = gtk_widget_get_window(app->popup);
    if (!win) return;
    if (!cursor_name) {
        gdk_window_set_cursor(win, NULL);
        return;
    }
    GdkDisplay *disp = gdk_window_get_display(win);
    GdkCursor *cur = gdk_cursor_new_from_name(disp, cursor_name);
    gdk_window_set_cursor(win, cur);
    if (cur) g_object_unref(cur);
}

static void clear_drop_highlights(TrayApp *app) {
    if (app->pinned_zone) {
        gtk_style_context_remove_class(gtk_widget_get_style_context(app->pinned_zone), "drop-target");
    }
    if (app->hidden_zone) {
        gtk_style_context_remove_class(gtk_widget_get_style_context(app->hidden_zone), "drop-target");
    }
    if (app->pinned_list) {
        GList *children = gtk_container_get_children(GTK_CONTAINER(app->pinned_list));
        for (GList *l = children; l != NULL; l = l->next) {
            GtkStyleContext *sc = gtk_widget_get_style_context(GTK_WIDGET(l->data));
            gtk_style_context_remove_class(sc, "drop-before");
            gtk_style_context_remove_class(sc, "drop-after");
        }
        g_list_free(children);
    }
}

static GtkWidget *make_item_icon_widget(TrayItem *it) {
    GdkPixbuf *pb = load_icon_from_path_or_theme(it->icon_name, it->icon_theme_path);
    if (!pb && it->pixmap) {
        pb = g_object_ref(it->pixmap);
    }
    if (!pb && it->id && it->id[0]) {
        pb = load_icon_from_path_or_theme(it->id, NULL);
    }
    if (pb) {
        GtkWidget *img = gtk_image_new_from_pixbuf(pb);
        g_object_unref(pb);
        gtk_style_context_add_class(gtk_widget_get_style_context(img), "tray-row-icon");
        return img;
    }
    GtkWidget *lbl = gtk_label_new("󰘔");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "tray-row-fallback-icon");
    return lbl;
}

static void update_drag_hint_label(TrayApp *app, const char *text, bool active) {
    if (!app->hdr_hint_lbl) return;
    gtk_label_set_text(GTK_LABEL(app->hdr_hint_lbl), text ? text : "拖动调整显示与隐藏");
    GtkStyleContext *sc = gtk_widget_get_style_context(app->hdr_hint_lbl);
    if (active) {
        gtk_style_context_add_class(sc, "active");
    } else {
        gtk_style_context_remove_class(sc, "active");
    }
}

static void cancel_drag(TrayApp *app) {
    bool was_active = app->drag_active || app->press_pending;
    app->press_pending = false;
    app->drag_active = false;
    app->hover_zone = DROP_ZONE_NONE;
    app->hover_pinned_idx = 0;

    if (app->drag_src_row) {
        gtk_style_context_remove_class(gtk_widget_get_style_context(app->drag_src_row), "dragging");
        app->drag_src_row = NULL;
    }
    g_free(app->drag_full_id);
    app->drag_full_id = NULL;

    clear_drop_highlights(app);
    update_drag_hint_label(app, "拖动调整显示与隐藏", false);
    set_popup_cursor(app, NULL);

    if (was_active && app->pending_rebuild) {
        app->pending_rebuild = false;
        if (app->is_visible) {
            rebuild_popup_list(app);
        }
    }
}

static void update_drag_target(TrayApp *app, GtkWidget *src_widget, double ev_x, double ev_y) {
    gint cx = 0, cy = 0;
    if (!gtk_widget_translate_coordinates(src_widget, app->card, (gint)ev_x, (gint)ev_y, &cx, &cy)) {
        return;
    }

    clear_drop_highlights(app);

    /* If dragged far sideways outside the panel (below the top bar), mark as cancel */
    if (cy >= 0 && (cx < -160 || cx > PANEL_WIDTH_PX + 160)) {
        app->hover_zone = DROP_ZONE_NONE;
        update_drag_hint_label(app, "松开以取消拖动", true);
        return;
    }

    /* Determine boundary between pinned zone (top) and hidden zone (bottom).
     * Dragging upward onto the Waybar top bar itself (cy < 0) always targets PINNED. */
    gint sep_y = 0;
    if (app->zone_sep) {
        GtkAllocation sep_alloc;
        gtk_widget_get_allocation(app->zone_sep, &sep_alloc);
        gint sx = 0, sy = 0;
        if (gtk_widget_translate_coordinates(app->zone_sep, app->card, 0, 0, &sx, &sy)) {
            sep_y = sy + sep_alloc.height / 2;
        }
    }

    if (cy < sep_y) {
        app->hover_zone = DROP_ZONE_PINNED;
        gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_zone), "drop-target");
        update_drag_hint_label(app, "松开以固定到 Waybar 顶栏", true);

        /* Compute exact insertion slot among currently displayed pinned rows */
        GList *rows = gtk_container_get_children(GTK_CONTAINER(app->pinned_list));
        int count = (int)g_list_length(rows);
        int slot = 0;
        GtkWidget *mark_row = NULL;
        bool mark_after = false;

        int idx = 0;
        for (GList *l = rows; l != NULL; l = l->next, idx++) {
            GtkWidget *r = GTK_WIDGET(l->data);
            GtkAllocation ra;
            gtk_widget_get_allocation(r, &ra);
            gint rx = 0, ry = 0;
            if (!gtk_widget_translate_coordinates(r, app->card, 0, 0, &rx, &ry)) continue;
            int mid = ry + ra.height / 2;
            if (cy < mid) {
                slot = idx;
                mark_row = r;
                mark_after = false;
                break;
            }
            slot = idx + 1;
            mark_row = r;
            mark_after = true;
        }
        g_list_free(rows);

        /* Adjust visual index if dragging an already-pinned item downward past itself */
        int adjusted_slot = slot;
        if (app->drag_src_row && gtk_widget_get_parent(app->drag_src_row) == app->pinned_list) {
            GList *r2 = gtk_container_get_children(GTK_CONTAINER(app->pinned_list));
            int self_idx = g_list_index(r2, app->drag_src_row);
            g_list_free(r2);
            if (self_idx >= 0 && slot > self_idx) {
                adjusted_slot = slot - 1;
            }
        }
        if (adjusted_slot < 0) adjusted_slot = 0;
        if (adjusted_slot > count) adjusted_slot = count;
        app->hover_pinned_idx = adjusted_slot;

        if (mark_row && mark_row != app->drag_src_row) {
            gtk_style_context_add_class(
                gtk_widget_get_style_context(mark_row),
                mark_after ? "drop-after" : "drop-before"
            );
        }
    } else {
        app->hover_zone = DROP_ZONE_HIDDEN;
        gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_zone), "drop-target");
        update_drag_hint_label(app, "松开以移至隐藏区域", true);
    }
}

/* ===================== Row Interaction Callbacks ===================== */

typedef struct {
    TrayApp *app;
    char *full_id;
    GtkWidget *row_widget;
} RowClickCtx;

static void row_click_ctx_free(gpointer data, GClosure *closure) {
    (void)closure;
    RowClickCtx *ctx = (RowClickCtx *)data;
    if (!ctx) return;
    g_free(ctx->full_id);
    g_free(ctx);
}

static gboolean on_row_ev_button_press(GtkWidget *w, GdkEventButton *e, gpointer user_data) {
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayApp *app = ctx->app;
    TrayItem *it = find_item_by_full_id(app, ctx->full_id);
    if (!it) return FALSE;

    if (e->button == 3) {
        if (it->menu_path && it->menu_path[0]) {
            open_item_dbusmenu(app, it, w);
        } else {
            activate_item_method(app, it, "ContextMenu");
        }
        return TRUE;
    }
    if (e->button == 2) {
        activate_item_method(app, it, "SecondaryActivate");
        hide_popup(app);
        return TRUE;
    }
    if (e->button == 1 && e->type == GDK_BUTTON_PRESS) {
        cancel_drag(app);
        app->press_pending = true;
        app->drag_active = false;
        app->drag_full_id = g_strdup(ctx->full_id);
        app->drag_src_row = ctx->row_widget;
        app->press_x = e->x;
        app->press_y = e->y;
        return TRUE;
    }
    return FALSE;
}

static gboolean on_row_ev_motion(GtkWidget *w, GdkEventMotion *e, gpointer user_data) {
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayApp *app = ctx->app;

    if (!app->press_pending && !app->drag_active) return FALSE;
    if (!app->drag_full_id || strcmp(app->drag_full_id, ctx->full_id) != 0) return FALSE;

    if (!app->drag_active) {
        double dx = e->x - app->press_x;
        double dy = e->y - app->press_y;
        if (dx * dx + dy * dy < (double)(DRAG_THRESHOLD_PX * DRAG_THRESHOLD_PX)) {
            return TRUE;
        }
        TrayItem *it = find_item_by_full_id(app, ctx->full_id);
        if (!it) {
            cancel_drag(app);
            return TRUE;
        }
        app->drag_active = true;
        if (app->drag_src_row) {
            gtk_style_context_add_class(gtk_widget_get_style_context(app->drag_src_row), "dragging");
        }
        set_popup_cursor(app, "grabbing");
    }

    update_drag_target(app, w, e->x, e->y);
    return TRUE;
}

static gboolean on_row_ev_button_release(GtkWidget *w, GdkEventButton *e, gpointer user_data) {
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayApp *app = ctx->app;

    if (e->button != 1) return FALSE;
    if (!app->press_pending && !app->drag_active) return FALSE;
    if (!app->drag_full_id || strcmp(app->drag_full_id, ctx->full_id) != 0) return FALSE;

    bool was_drag = app->drag_active;
    DropZone zone = app->hover_zone;
    int target_idx = app->hover_pinned_idx;
    char *item_id = g_strdup(ctx->full_id);

    cancel_drag(app);

    TrayItem *it = find_item_by_full_id(app, item_id);
    g_free(item_id);
    if (!it) return TRUE;

    if (!was_drag) {
        /* Short left-click -> normal tray Activate / DBusMenu */
        if (it->item_is_menu && it->menu_path && it->menu_path[0]) {
            open_item_dbusmenu(app, it, w);
        } else {
            activate_item_method(app, it, "Activate");
            hide_popup(app);
        }
        return TRUE;
    }

    /* Commit drag drop */
    if (zone == DROP_ZONE_PINNED) {
        pin_item_at_visual_index(app, it, target_idx, true);
    } else if (zone == DROP_ZONE_HIDDEN) {
        unpin_item(app, it, true);
    }
    return TRUE;
}

static void on_row_pin_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayApp *app = ctx->app;
    TrayItem *it = find_item_by_full_id(app, ctx->full_id);
    if (!it) return;

    if (it->in_bar) {
        unpin_item(app, it, true);
    } else {
        int cur_bar = count_in_bar(app->items);
        pin_item_at_visual_index(app, it, cur_bar, true);
    }
}

static void on_row_menu_clicked(GtkButton *btn, gpointer user_data) {
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayItem *it = find_item_by_full_id(ctx->app, ctx->full_id);
    if (!it) return;
    if (it->menu_path && it->menu_path[0]) {
        open_item_dbusmenu(ctx->app, it, GTK_WIDGET(btn));
    } else {
        activate_item_method(ctx->app, it, "ContextMenu");
    }
}

static GtkWidget *build_item_row(TrayApp *app, TrayItem *it) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(row), "tray-row");
    if (it->in_bar) {
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "tray-row-pinned");
    }

    GtkWidget *ev = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(ev), FALSE);
    gtk_event_box_set_above_child(GTK_EVENT_BOX(ev), TRUE);
    gtk_widget_add_events(ev, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    gtk_style_context_add_class(gtk_widget_get_style_context(ev), "tray-row-main");
    gtk_widget_set_hexpand(ev, TRUE);

    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(inner), "tray-row-inner");

    GtkWidget *grip = gtk_label_new("󰇜");
    gtk_style_context_add_class(gtk_widget_get_style_context(grip), "tray-drag-grip");
    gtk_widget_set_valign(grip, GTK_ALIGN_CENTER);

    GtkWidget *icon_w = make_item_icon_widget(it);
    gtk_widget_set_valign(icon_w, GTK_ALIGN_CENTER);

    GtkWidget *text_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_valign(text_col, GTK_ALIGN_CENTER);

    const char *name = item_display_name(it);
    GtkWidget *title_lbl = gtk_label_new(name);
    gtk_style_context_add_class(gtk_widget_get_style_context(title_lbl), "tray-row-title");
    gtk_label_set_xalign(GTK_LABEL(title_lbl), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(title_lbl), 18);
    gtk_box_pack_start(GTK_BOX(text_col), title_lbl, FALSE, FALSE, 0);

    if (it->tooltip_desc && it->tooltip_desc[0] && strcmp(it->tooltip_desc, name) != 0) {
        GtkWidget *sub_lbl = gtk_label_new(it->tooltip_desc);
        gtk_style_context_add_class(gtk_widget_get_style_context(sub_lbl), "tray-row-sub");
        gtk_label_set_xalign(GTK_LABEL(sub_lbl), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(sub_lbl), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(sub_lbl), 22);
        gtk_box_pack_start(GTK_BOX(text_col), sub_lbl, FALSE, FALSE, 0);
    }

    gtk_box_pack_start(GTK_BOX(inner), grip, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(inner), icon_w, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(inner), text_col, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(ev), inner);

    /* Tooltip */
    const char *drag_hint = it->in_bar
        ? "拖动到下方隐藏 / 拖动排序 / 左键激活 / 右键菜单"
        : "拖动到上方顶栏显示 / 左键激活 / 右键菜单";
    if (it->tooltip_desc && it->tooltip_desc[0]) {
        char tip[768];
        snprintf(tip, sizeof(tip), "%s\n%s\n%s", name, it->tooltip_desc, drag_hint);
        gtk_widget_set_tooltip_text(ev, tip);
    } else {
        char tip[384];
        snprintf(tip, sizeof(tip), "%s\n%s", name, drag_hint);
        gtk_widget_set_tooltip_text(ev, tip);
    }

    RowClickCtx *c_press = (RowClickCtx *)g_new0(RowClickCtx, 1);
    c_press->app = app;
    c_press->full_id = g_strdup(it->full_id);
    c_press->row_widget = row;
    g_signal_connect_data(ev, "button-press-event", G_CALLBACK(on_row_ev_button_press),
                          c_press, row_click_ctx_free, 0);

    RowClickCtx *c_motion = (RowClickCtx *)g_new0(RowClickCtx, 1);
    c_motion->app = app;
    c_motion->full_id = g_strdup(it->full_id);
    c_motion->row_widget = row;
    g_signal_connect_data(ev, "motion-notify-event", G_CALLBACK(on_row_ev_motion),
                          c_motion, row_click_ctx_free, 0);

    RowClickCtx *c_rel = (RowClickCtx *)g_new0(RowClickCtx, 1);
    c_rel->app = app;
    c_rel->full_id = g_strdup(it->full_id);
    c_rel->row_widget = row;
    g_signal_connect_data(ev, "button-release-event", G_CALLBACK(on_row_ev_button_release),
                          c_rel, row_click_ctx_free, 0);

    gtk_box_pack_start(GTK_BOX(row), ev, TRUE, TRUE, 0);

    /* Right-side action buttons: menu + one-click pin/hide */
    if (it->menu_path && it->menu_path[0]) {
        GtkWidget *menu_btn = gtk_button_new_with_label("󰇙");
        gtk_style_context_add_class(gtk_widget_get_style_context(menu_btn), "tray-row-menu-btn");
        gtk_widget_set_valign(menu_btn, GTK_ALIGN_CENTER);
        gtk_widget_set_tooltip_text(menu_btn, "应用菜单");

        RowClickCtx *c_menu = (RowClickCtx *)g_new0(RowClickCtx, 1);
        c_menu->app = app;
        c_menu->full_id = g_strdup(it->full_id);
        c_menu->row_widget = row;
        g_signal_connect_data(menu_btn, "clicked", G_CALLBACK(on_row_menu_clicked),
                              c_menu, row_click_ctx_free, 0);

        gtk_box_pack_end(GTK_BOX(row), menu_btn, FALSE, FALSE, 0);
    }

    GtkWidget *pin_btn = gtk_button_new_with_label(it->in_bar ? "󰐄" : "󰐃");
    gtk_style_context_add_class(gtk_widget_get_style_context(pin_btn), "tray-row-pin-btn");
    if (it->in_bar) {
        gtk_style_context_add_class(gtk_widget_get_style_context(pin_btn), "pinned");
    }
    gtk_widget_set_valign(pin_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(pin_btn, it->in_bar ? "移至隐藏区域" : "固定到 Waybar 顶栏");

    RowClickCtx *c_pin = (RowClickCtx *)g_new0(RowClickCtx, 1);
    c_pin->app = app;
    c_pin->full_id = g_strdup(it->full_id);
    c_pin->row_widget = row;
    g_signal_connect_data(pin_btn, "clicked", G_CALLBACK(on_row_pin_clicked),
                          c_pin, row_click_ctx_free, 0);

    gtk_box_pack_end(GTK_BOX(row), pin_btn, FALSE, FALSE, 0);
    return row;
}

static void clear_container_children(GtkWidget *box) {
    if (!box) return;
    GList *children = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList *l = children; l != NULL; l = l->next) {
        gtk_widget_destroy(GTK_WIDGET(l->data));
    }
    g_list_free(children);
}

static void rebuild_popup_list(TrayApp *app) {
    if (!app->pinned_list || !app->hidden_list) return;

    clear_container_children(app->pinned_list);
    clear_container_children(app->hidden_list);

    /* 1. Pinned / On-bar items in exact bar_order */
    GPtrArray *bar_items = compute_desired_bar_items(app);
    int pinned_cnt = 0;
    for (guint i = 0; i < bar_items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(bar_items, i);
        if (!it->in_bar) continue;
        GtkWidget *row = build_item_row(app, it);
        gtk_box_pack_start(GTK_BOX(app->pinned_list), row, FALSE, FALSE, 0);
        pinned_cnt++;
    }
    g_ptr_array_unref(bar_items);

    /* 2. Hidden / Overflow items */
    int hidden_cnt = 0;
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (it->in_bar) continue;
        GtkWidget *row = build_item_row(app, it);
        gtk_box_pack_start(GTK_BOX(app->hidden_list), row, FALSE, FALSE, 0);
        hidden_cnt++;
    }

    char cnt_buf[32];
    snprintf(cnt_buf, sizeof(cnt_buf), "%d", pinned_cnt);
    gtk_label_set_text(GTK_LABEL(app->pinned_count_lbl), cnt_buf);

    snprintf(cnt_buf, sizeof(cnt_buf), "%d", hidden_cnt);
    gtk_label_set_text(GTK_LABEL(app->hidden_count_lbl), cnt_buf);

    gtk_widget_show_all(app->pinned_list);
    gtk_widget_show_all(app->hidden_list);

    if (pinned_cnt == 0) {
        gtk_widget_show(app->pinned_empty_lbl);
        gtk_widget_hide(app->pinned_list);
    } else {
        gtk_widget_hide(app->pinned_empty_lbl);
        gtk_widget_show(app->pinned_list);
    }

    if (hidden_cnt == 0) {
        gtk_widget_show(app->hidden_empty_lbl);
        gtk_widget_hide(app->hidden_list);
    } else {
        gtk_widget_hide(app->hidden_empty_lbl);
        gtk_widget_show(app->hidden_list);
    }
}

static void show_popup(TrayApp *app) {
    if (app->items->len == 0) return;

    reload_css_if_needed(app, false);
    apply_popup_margins(app);

    /* Refresh SNI metadata only for items not yet loaded so open popup does not churn mid-click */
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (!it->props_loaded) {
            fetch_item_properties_async(app, it);
        }
    }

    rebuild_popup_list(app);
    gtk_widget_show_all(app->backdrop);
    gtk_widget_show_all(app->popup);

    /* Re-apply empty hint visibility after show_all */
    if (count_in_bar(app->items) > 0) {
        gtk_widget_hide(app->pinned_empty_lbl);
    } else {
        gtk_widget_hide(app->pinned_list);
    }
    if (count_overflow(app->items) > 0) {
        gtk_widget_hide(app->hidden_empty_lbl);
    } else {
        gtk_widget_hide(app->hidden_list);
    }

    gtk_window_present(GTK_WINDOW(app->popup));

    app->is_visible = true;
    set_visible_marker(app, true);
    emit_status_changed(app);
}

static void hide_popup(TrayApp *app) {
    if (!app->is_visible) return;
    cancel_drag(app);
    app->is_visible = false;
    app->submenu_open = false;
    set_visible_marker(app, false);
    if (app->popup) gtk_widget_hide(app->popup);
    if (app->backdrop) gtk_widget_hide(app->backdrop);
    emit_status_changed(app);
}

static gboolean on_backdrop_press(GtkWidget *w, GdkEventButton *e, gpointer user_data) {
    (void)w;
    (void)e;
    TrayApp *app = (TrayApp *)user_data;
    if (app->submenu_open || app->press_pending || app->drag_active) return TRUE;
    hide_popup(app);
    return TRUE;
}

static gboolean on_key_press(GtkWidget *w, GdkEventKey *e, gpointer user_data) {
    (void)w;
    TrayApp *app = (TrayApp *)user_data;
    if (e->keyval == GDK_KEY_Escape) {
        if (app->drag_active) {
            cancel_drag(app);
        } else {
            hide_popup(app);
        }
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

static void build_ui(TrayApp *app) {
    reload_css_if_needed(app, true);

    /* Full-screen click-outside backdrop */
    app->backdrop = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    prepare_rgba_window(app->backdrop);
    g_signal_connect(app->backdrop, "draw", G_CALLBACK(on_backdrop_draw), NULL);
    gtk_widget_add_events(app->backdrop, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(app->backdrop, "button-press-event", G_CALLBACK(on_backdrop_press), app);

    gtk_layer_init_for_window(GTK_WINDOW(app->backdrop));
    gtk_layer_set_namespace(GTK_WINDOW(app->backdrop), "waybar-tray-backdrop");
    gtk_layer_set_layer(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(app->backdrop), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);

    /* Main dropdown popup */
    app->popup = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    prepare_rgba_window(app->popup);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->popup), "tray-panel-window");
    gtk_window_set_resizable(GTK_WINDOW(app->popup), FALSE);
    g_signal_connect(app->popup, "key-press-event", G_CALLBACK(on_key_press), app);

    gtk_layer_init_for_window(GTK_WINDOW(app->popup));
    gtk_layer_set_namespace(GTK_WINDOW(app->popup), "waybar-tray-panel");
    gtk_layer_set_layer(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(app->popup), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    gtk_layer_set_anchor(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    apply_popup_margins(app);

    app->card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->card), "tray-card");
    gtk_widget_set_size_request(app->card, PANEL_WIDTH_PX, -1);
    gtk_container_add(GTK_CONTAINER(app->popup), app->card);

    /* Top panel header */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(hdr), "tray-header");
    GtkWidget *hdr_title = gtk_label_new("托盘应用管理");
    gtk_style_context_add_class(gtk_widget_get_style_context(hdr_title), "tray-header-title");
    gtk_label_set_xalign(GTK_LABEL(hdr_title), 0.0f);
    app->hdr_hint_lbl = gtk_label_new("拖动调整显示与隐藏");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hdr_hint_lbl), "tray-header-hint");
    gtk_box_pack_start(GTK_BOX(hdr), hdr_title, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(hdr), app->hdr_hint_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->card), hdr, FALSE, FALSE, 0);

    GtkWidget *top_sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(top_sep), "tray-sep");
    gtk_box_pack_start(GTK_BOX(app->card), top_sep, FALSE, FALSE, 0);

    /* Zone 1: Pinned on Waybar top bar */
    app->pinned_zone = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_zone), "tray-zone");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_zone), "tray-zone-pinned");

    GtkWidget *phdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(phdr), "tray-section-hdr");
    GtkWidget *ptitle = gtk_label_new("󰐃  顶栏显示");
    gtk_style_context_add_class(gtk_widget_get_style_context(ptitle), "tray-section-title");
    gtk_style_context_add_class(gtk_widget_get_style_context(ptitle), "pinned");
    gtk_label_set_xalign(GTK_LABEL(ptitle), 0.0f);
    app->pinned_count_lbl = gtk_label_new("0");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_count_lbl), "tray-header-count");
    gtk_box_pack_start(GTK_BOX(phdr), ptitle, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(phdr), app->pinned_count_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->pinned_zone), phdr, FALSE, FALSE, 0);

    app->pinned_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_list), "tray-list");
    gtk_box_pack_start(GTK_BOX(app->pinned_zone), app->pinned_list, FALSE, FALSE, 0);

    app->pinned_empty_lbl = gtk_label_new("拖动应用到此处或顶栏方向以显示");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_empty_lbl), "tray-drop-hint");
    gtk_box_pack_start(GTK_BOX(app->pinned_zone), app->pinned_empty_lbl, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(app->card), app->pinned_zone, FALSE, FALSE, 0);

    /* Divider between pinned zone and hidden zone */
    app->zone_sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->zone_sep), "tray-sep");
    gtk_box_pack_start(GTK_BOX(app->card), app->zone_sep, FALSE, FALSE, 0);

    /* Zone 2: Hidden / Overflow apps */
    app->hidden_zone = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_zone), "tray-zone");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_zone), "tray-zone-hidden");

    GtkWidget *hhdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(hhdr), "tray-section-hdr");
    GtkWidget *htitle = gtk_label_new("󰈉  隐藏区域");
    gtk_style_context_add_class(gtk_widget_get_style_context(htitle), "tray-section-title");
    gtk_label_set_xalign(GTK_LABEL(htitle), 0.0f);
    app->hidden_count_lbl = gtk_label_new("0");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_count_lbl), "tray-header-count");
    gtk_box_pack_start(GTK_BOX(hhdr), htitle, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(hhdr), app->hidden_count_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->hidden_zone), hhdr, FALSE, FALSE, 0);

    app->hidden_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_list), "tray-list");
    gtk_box_pack_start(GTK_BOX(app->hidden_zone), app->hidden_list, FALSE, FALSE, 0);

    app->hidden_empty_lbl = gtk_label_new("拖动应用到此处以从顶栏隐藏");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_empty_lbl), "tray-drop-hint");
    gtk_box_pack_start(GTK_BOX(app->hidden_zone), app->hidden_empty_lbl, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(app->card), app->hidden_zone, FALSE, FALSE, 0);
}

/* ===================== Control Interface Status Emission ===================== */

static GVariant *build_status_tuple(TrayApp *app) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("as"));
    int ov = 0;
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (!it->in_bar) {
            ov++;
            g_variant_builder_add(&b, "s", item_display_name(it));
        }
    }
    return g_variant_new("(iiibas)", ov, (gint32)app->items->len,
                         (gint32)app->cfg.max_visible,
                         (gboolean)app->is_visible, &b);
}

static void emit_status_changed(TrayApp *app) {
    if (!app->conn) return;
    g_dbus_connection_emit_signal(
        app->conn, NULL, CTRL_OBJECT_PATH, CTRL_INTERFACE,
        "StatusChanged", build_status_tuple(app), NULL
    );
}

/* ===================== D-Bus Method Handlers ===================== */

static void handle_watcher_method(GDBusConnection *conn, const gchar *sender,
                                  const gchar *object_path, const gchar *interface_name,
                                  const gchar *method_name, GVariant *parameters,
                                  GDBusMethodInvocation *invocation, gpointer user_data) {
    (void)conn;
    (void)object_path;
    (void)interface_name;
    TrayApp *app = (TrayApp *)user_data;

    if (strcmp(method_name, "RegisterStatusNotifierItem") == 0) {
        const char *service = NULL;
        g_variant_get(parameters, "(&s)", &service);
        if (service && service[0]) {
            if (service[0] == '/') {
                add_tray_item(app, sender, service, sender, true);
            } else {
                const char *slash = strchr(service, '/');
                if (slash) {
                    char *bus = g_strndup(service, (gsize)(slash - service));
                    add_tray_item(app, bus, slash, sender, true);
                    g_free(bus);
                } else {
                    add_tray_item(app, service, "/StatusNotifierItem", sender, true);
                }
            }
        }
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }

    if (strcmp(method_name, "RegisterStatusNotifierHost") == 0) {
        const char *service = NULL;
        g_variant_get(parameters, "(&s)", &service);
        bool exists = false;
        for (guint i = 0; i < app->hosts->len; i++) {
            TrayHost *h = (TrayHost *)g_ptr_array_index(app->hosts, i);
            if (strcmp(h->service, service) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists && service && service[0]) {
            bool was_empty = (app->hosts->len == 0);
            TrayHost *h = (TrayHost *)g_new0(TrayHost, 1);
            h->service = g_strdup(service);
            h->owner_unique = g_strdup(sender);
            g_ptr_array_add(app->hosts, h);
            if (was_empty && app->conn && app->watcher_acquired) {
                g_dbus_connection_emit_signal(
                    app->conn, NULL, SNW_OBJECT_PATH, SNW_INTERFACE,
                    "StatusNotifierHostRegistered", NULL, NULL
                );
            }
        }
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }

    g_dbus_method_invocation_return_error(
        invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
        "Unknown method: %s", method_name
    );
}

static GVariant *handle_watcher_get_property(GDBusConnection *conn, const gchar *sender,
                                             const gchar *object_path, const gchar *interface_name,
                                             const gchar *property_name, GError **error,
                                             gpointer user_data) {
    (void)conn;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    TrayApp *app = (TrayApp *)user_data;

    if (strcmp(property_name, "RegisteredStatusNotifierItems") == 0) {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("as"));
        if (app->bar_order) {
            for (guint i = 0; i < app->bar_order->len; i++) {
                g_variant_builder_add(&b, "s", (const char *)g_ptr_array_index(app->bar_order, i));
            }
        }
        return g_variant_builder_end(&b);
    }
    if (strcmp(property_name, "IsStatusNotifierHostRegistered") == 0) {
        return g_variant_new_boolean(app->hosts->len > 0);
    }
    if (strcmp(property_name, "ProtocolVersion") == 0) {
        return g_variant_new_int32(0);
    }

    g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY,
                "Unknown property: %s", property_name);
    return NULL;
}

static void handle_control_method(GDBusConnection *conn, const gchar *sender,
                                  const gchar *object_path, const gchar *interface_name,
                                  const gchar *method_name, GVariant *parameters,
                                  GDBusMethodInvocation *invocation, gpointer user_data) {
    (void)conn;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)parameters;
    TrayApp *app = (TrayApp *)user_data;

    if (strcmp(method_name, "TogglePopup") == 0) {
        if (app->is_visible) {
            hide_popup(app);
        } else {
            show_popup(app);
        }
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (strcmp(method_name, "ClosePopup") == 0) {
        hide_popup(app);
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (strcmp(method_name, "ReloadConfig") == 0) {
        load_config_file(app->conf_path, &app->cfg);
        load_pinned_keys(app);
        rebalance_items(app, true);
        if (app->is_visible) {
            apply_popup_margins(app);
        }
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (strcmp(method_name, "GetStatus") == 0) {
        g_dbus_method_invocation_return_value(invocation, build_status_tuple(app));
        return;
    }

    g_dbus_method_invocation_return_error(
        invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
        "Unknown method: %s", method_name
    );
}

static const GDBusInterfaceVTable WATCHER_VTABLE = {
    .method_call = handle_watcher_method,
    .get_property = handle_watcher_get_property,
    .set_property = NULL,
};

static const GDBusInterfaceVTable CONTROL_VTABLE = {
    .method_call = handle_control_method,
    .get_property = NULL,
    .set_property = NULL,
};

/* ===================== D-Bus Signals & Startup Takeover ===================== */

static void on_name_owner_changed(GDBusConnection *conn, const gchar *sender_name,
                                  const gchar *object_path, const gchar *interface_name,
                                  const gchar *signal_name, GVariant *parameters,
                                  gpointer user_data) {
    (void)conn;
    (void)sender_name;
    (void)object_path;
    (void)interface_name;
    (void)signal_name;
    TrayApp *app = (TrayApp *)user_data;

    const char *name = NULL, *old_owner = NULL, *new_owner = NULL;
    g_variant_get(parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
    if (new_owner && new_owner[0] == '\0' && name && name[0]) {
        remove_items_for_owner(app, name, true);
        remove_hosts_for_owner(app, name);
    }
}

static void on_sni_item_signal(GDBusConnection *conn, const gchar *sender_name,
                               const gchar *object_path, const gchar *interface_name,
                               const gchar *signal_name, GVariant *parameters,
                               gpointer user_data) {
    (void)conn;
    (void)interface_name;
    (void)signal_name;
    (void)parameters;
    TrayApp *app = (TrayApp *)user_data;

    TrayItem *it = find_item_by_owner_path(app, sender_name, object_path);
    if (it && (!it->props_loaded || !it->in_bar || app->is_visible)) {
        fetch_item_properties_async(app, it);
    }
}

static bool get_pid_comm(pid_t pid, char *buf, size_t n) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%ld/comm", (long)pid);
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    bool ok = (fgets(buf, (int)n, fp) != NULL);
    fclose(fp);
    if (ok) trim_inplace(buf);
    return ok;
}

static void seed_items_from_existing_watcher(TrayApp *app) {
    GVariant *ret = g_dbus_connection_call_sync(
        app->conn, SNW_BUS_NAME, SNW_OBJECT_PATH,
        "org.freedesktop.DBus.Properties", "Get",
        g_variant_new("(ss)", SNW_INTERFACE, "RegisteredStatusNotifierItems"),
        G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL
    );
    if (!ret) return;

    GVariant *val = NULL;
    g_variant_get(ret, "(v)", &val);
    if (val && g_variant_is_of_type(val, G_VARIANT_TYPE("as"))) {
        GVariantIter iter;
        const char *s = NULL;
        g_variant_iter_init(&iter, val);
        while (g_variant_iter_next(&iter, "&s", &s)) {
            if (s && s[0]) {
                g_ptr_array_add(app->seed_items, g_strdup(s));
            }
        }
    }
    if (val) g_variant_unref(val);
    g_variant_unref(ret);
}

static void apply_seeded_items(TrayApp *app) {
    if (!app->seed_items || app->seed_items->len == 0) return;
    for (guint i = 0; i < app->seed_items->len; i++) {
        const char *full = (const char *)g_ptr_array_index(app->seed_items, i);
        const char *slash = strchr(full, '/');
        if (!slash) continue;
        char *bus = g_strndup(full, (gsize)(slash - full));

        GVariant *ow = g_dbus_connection_call_sync(
            app->conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
            "org.freedesktop.DBus", "GetNameOwner",
            g_variant_new("(s)", bus), G_VARIANT_TYPE("(s)"),
            G_DBUS_CALL_FLAGS_NONE, 500, NULL, NULL
        );
        if (ow) {
            const char *unique = NULL;
            g_variant_get(ow, "(&s)", &unique);
            add_tray_item(app, bus, slash, unique, false);
            g_variant_unref(ow);
        }
        g_free(bus);
    }
    g_ptr_array_set_size(app->seed_items, 0);
    emit_status_changed(app);
}

static void trigger_waybar_reload_async(TrayApp *app) {
    char script[600];
    snprintf(script, sizeof(script), "%s/scripts/autohide.sh", app->config_dir);
    if (access(script, X_OK) == 0) {
        const char *argv[] = {"bash", script, "--reload", NULL};
        g_spawn_async(NULL, (gchar **)argv, NULL,
                      G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, NULL);
    } else {
        const char *argv[] = {"waybar", NULL};
        g_spawn_async(NULL, (gchar **)argv, NULL,
                      G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, NULL);
    }
}

static void maybe_takeover_from_waybar(TrayApp *app) {
    if (app->takeover_in_progress || !app->conn) return;

    GVariant *ow = g_dbus_connection_call_sync(
        app->conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "GetNameOwner",
        g_variant_new("(s)", SNW_BUS_NAME), G_VARIANT_TYPE("(s)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL
    );
    if (!ow) return;

    const char *owner = NULL;
    g_variant_get(ow, "(&s)", &owner);

    GVariant *pid_var = g_dbus_connection_call_sync(
        app->conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "GetConnectionUnixProcessID",
        g_variant_new("(s)", owner), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL
    );
    g_variant_unref(ow);
    if (!pid_var) return;

    guint32 pid = 0;
    g_variant_get(pid_var, "(u)", &pid);
    g_variant_unref(pid_var);

    if (pid == 0 || (pid_t)pid == getpid()) return;

    char comm[64] = {0};
    if (!get_pid_comm((pid_t)pid, comm, sizeof(comm))) return;
    if (strcmp(comm, "waybar") != 0 && strcmp(comm, ".waybar-wrapped") != 0) return;

    app->takeover_in_progress = true;
    app->need_restart_waybar = true;
    seed_items_from_existing_watcher(app);

    kill((pid_t)pid, SIGTERM);
}

static void on_watcher_name_acquired(GDBusConnection *conn, const gchar *name, gpointer user_data) {
    (void)conn;
    (void)name;
    TrayApp *app = (TrayApp *)user_data;
    app->watcher_acquired = true;
    app->takeover_in_progress = false;

    apply_seeded_items(app);

    if (app->need_restart_waybar) {
        app->need_restart_waybar = false;
        trigger_waybar_reload_async(app);
    }
}

static void on_watcher_name_lost(GDBusConnection *conn, const gchar *name, gpointer user_data) {
    (void)conn;
    (void)name;
    TrayApp *app = (TrayApp *)user_data;
    app->watcher_acquired = false;
    maybe_takeover_from_waybar(app);
}

/* ===================== Config File Hot-Reload ===================== */

static gboolean on_conf_reload_debounced(gpointer user_data) {
    TrayApp *app = (TrayApp *)user_data;
    app->conf_reload_timer = 0;
    load_config_file(app->conf_path, &app->cfg);
    load_pinned_keys(app);
    rebalance_items(app, true);
    if (app->is_visible) {
        apply_popup_margins(app);
    }
    return G_SOURCE_REMOVE;
}

static void on_conf_changed(GFileMonitor *mon, GFile *file, GFile *other,
                            GFileMonitorEvent ev, gpointer user_data) {
    (void)mon;
    (void)file;
    (void)other;
    if (ev != G_FILE_MONITOR_EVENT_CHANGED
        && ev != G_FILE_MONITOR_EVENT_CREATED
        && ev != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT) {
        return;
    }
    TrayApp *app = (TrayApp *)user_data;
    if (app->conf_reload_timer != 0) {
        g_source_remove(app->conf_reload_timer);
    }
    app->conf_reload_timer = g_timeout_add(150, on_conf_reload_debounced, app);
}

/* ===================== Signal Handlers ===================== */

static gboolean on_sigterm(gpointer user_data) {
    TrayApp *app = (TrayApp *)user_data;
    cancel_drag(app);
    set_visible_marker(app, false);
    unlink_if_mine(app->pid_file);
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

static gboolean on_sighup(gpointer user_data) {
    TrayApp *app = (TrayApp *)user_data;
    load_config_file(app->conf_path, &app->cfg);
    load_pinned_keys(app);
    rebalance_items(app, true);
    return G_SOURCE_CONTINUE;
}

/* ===================== --daemon Mode ===================== */

static int run_daemon(int argc, char **argv) {
    TrayApp app;
    memset(&app, 0, sizeof(app));
    app.items = g_ptr_array_new_with_free_func(tray_item_free);
    app.hosts = g_ptr_array_new_with_free_func(tray_host_free);
    app.seed_items = g_ptr_array_new_with_free_func(g_free);
    app.pinned_keys = g_ptr_array_new_with_free_func(g_free);
    app.bar_order = g_ptr_array_new_with_free_func(g_free);
    init_paths(&app);

    gtk_init(&argc, &argv);

    GError *err = NULL;
    app.conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!app.conn) {
        fprintf(stderr, "waybar-tray-panel: failed to connect session D-Bus: %s\n",
                err ? err->message : "unknown");
        if (err) g_error_free(err);
        return 1;
    }

    GVariant *existing = g_dbus_connection_call_sync(
        app.conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "NameHasOwner",
        g_variant_new("(s)", CTRL_BUS_NAME), G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL
    );
    if (existing) {
        gboolean owned = FALSE;
        g_variant_get(existing, "(b)", &owned);
        g_variant_unref(existing);
        if (owned) {
            return 0;
        }
    }

    write_pid_file(app.pid_file);
    build_ui(&app);

    GDBusNodeInfo *snw_node = g_dbus_node_info_new_for_xml(WATCHER_XML, &err);
    if (!snw_node) {
        fprintf(stderr, "waybar-tray-panel: watcher XML error: %s\n", err ? err->message : "");
        return 1;
    }
    GDBusNodeInfo *ctrl_node = g_dbus_node_info_new_for_xml(CONTROL_XML, &err);
    if (!ctrl_node) {
        fprintf(stderr, "waybar-tray-panel: control XML error: %s\n", err ? err->message : "");
        return 1;
    }

    app.snw_reg_id = g_dbus_connection_register_object(
        app.conn, SNW_OBJECT_PATH, snw_node->interfaces[0], &WATCHER_VTABLE, &app, NULL, &err
    );
    if (app.snw_reg_id == 0) {
        fprintf(stderr, "waybar-tray-panel: register watcher failed: %s\n", err ? err->message : "");
        return 1;
    }

    app.ctrl_reg_id = g_dbus_connection_register_object(
        app.conn, CTRL_OBJECT_PATH, ctrl_node->interfaces[0], &CONTROL_VTABLE, &app, NULL, &err
    );
    if (app.ctrl_reg_id == 0) {
        fprintf(stderr, "waybar-tray-panel: register control failed: %s\n", err ? err->message : "");
        return 1;
    }

    g_dbus_node_info_unref(snw_node);
    g_dbus_node_info_unref(ctrl_node);

    app.name_owner_sub_id = g_dbus_connection_signal_subscribe(
        app.conn, "org.freedesktop.DBus", "org.freedesktop.DBus",
        "NameOwnerChanged", "/org/freedesktop/DBus", NULL,
        G_DBUS_SIGNAL_FLAGS_NONE, on_name_owner_changed, &app, NULL
    );
    app.sni_sig_sub_id = g_dbus_connection_signal_subscribe(
        app.conn, NULL, SNI_INTERFACE, NULL, NULL, NULL,
        G_DBUS_SIGNAL_FLAGS_NONE, on_sni_item_signal, &app, NULL
    );

    app.ctrl_name_id = g_bus_own_name_on_connection(
        app.conn, CTRL_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE,
        NULL, NULL, &app, NULL
    );
    app.snw_name_id = g_bus_own_name_on_connection(
        app.conn, SNW_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_NONE,
        on_watcher_name_acquired, on_watcher_name_lost, &app, NULL
    );

    GFile *cf = g_file_new_for_path(app.conf_path);
    app.conf_monitor = g_file_monitor_file(cf, G_FILE_MONITOR_NONE, NULL, NULL);
    g_object_unref(cf);
    if (app.conf_monitor) {
        g_signal_connect(app.conf_monitor, "changed", G_CALLBACK(on_conf_changed), &app);
    }

    g_unix_signal_add(SIGTERM, on_sigterm, &app);
    g_unix_signal_add(SIGINT, on_sigterm, &app);
    g_unix_signal_add(SIGHUP, on_sighup, &app);

    gtk_main();

    set_visible_marker(&app, false);
    unlink_if_mine(app.pid_file);
    if (app.conf_monitor) g_object_unref(app.conf_monitor);
    if (app.name_owner_sub_id) g_dbus_connection_signal_unsubscribe(app.conn, app.name_owner_sub_id);
    if (app.sni_sig_sub_id) g_dbus_connection_signal_unsubscribe(app.conn, app.sni_sig_sub_id);
    if (app.snw_name_id) g_bus_unown_name(app.snw_name_id);
    if (app.ctrl_name_id) g_bus_unown_name(app.ctrl_name_id);
    if (app.snw_reg_id) g_dbus_connection_unregister_object(app.conn, app.snw_reg_id);
    if (app.ctrl_reg_id) g_dbus_connection_unregister_object(app.conn, app.ctrl_reg_id);
    g_object_unref(app.conn);
    free_config_fields(&app.cfg);
    g_ptr_array_unref(app.items);
    g_ptr_array_unref(app.hosts);
    g_ptr_array_unref(app.seed_items);
    g_ptr_array_unref(app.pinned_keys);
    g_ptr_array_unref(app.bar_order);
    return 0;
}

/* ===================== --watch Mode (Zero-Polling Waybar Custom Module) ===================== */

typedef struct {
    GMainLoop *loop;
    GDBusConnection *conn;
} WatchCtx;

static void print_status_variant(GVariant *params, WatchCtx *ctx) {
    gint32 ov = 0, total = 0, max_v = 3;
    gboolean open = FALSE;
    GVariant *names_var = NULL;
    g_variant_get(params, "(iiib@as)", &ov, &total, &max_v, &open, &names_var);

    gsize n = 0;
    const gchar **names = g_variant_get_strv(names_var, &n);
    char *json = format_waybar_json(ov, total, max_v, open ? true : false,
                                    (const char *const *)names, (int)n);
    if (fputs(json, stdout) == EOF || fputc('\n', stdout) == EOF || fflush(stdout) == EOF) {
        g_main_loop_quit(ctx->loop);
    }
    g_free(json);
    g_free(names);
    g_variant_unref(names_var);
}

static void print_empty_status(WatchCtx *ctx) {
    if (fputs("{\"text\":\"\",\"class\":\"empty\",\"tooltip\":\"\"}\n", stdout) == EOF
        || fflush(stdout) == EOF) {
        g_main_loop_quit(ctx->loop);
    }
}

static void on_watch_get_status_done(GObject *src, GAsyncResult *res, gpointer user_data) {
    WatchCtx *ctx = (WatchCtx *)user_data;
    GVariant *ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, NULL);
    if (ret) {
        print_status_variant(ret, ctx);
        g_variant_unref(ret);
    } else {
        print_empty_status(ctx);
    }
}

static void on_watch_status_signal(GDBusConnection *conn, const gchar *sender,
                                   const gchar *path, const gchar *iface,
                                   const gchar *sig, GVariant *params,
                                   gpointer user_data) {
    (void)conn;
    (void)sender;
    (void)path;
    (void)iface;
    (void)sig;
    print_status_variant(params, (WatchCtx *)user_data);
}

static void on_watch_daemon_appeared(GDBusConnection *conn, const gchar *name,
                                     const gchar *owner, gpointer user_data) {
    (void)name;
    (void)owner;
    WatchCtx *ctx = (WatchCtx *)user_data;
    g_dbus_connection_call(
        conn, CTRL_BUS_NAME, CTRL_OBJECT_PATH, CTRL_INTERFACE,
        "GetStatus", NULL, G_VARIANT_TYPE("(iiibas)"),
        G_DBUS_CALL_FLAGS_NONE, 1500, NULL, on_watch_get_status_done, ctx
    );
}

static void on_watch_daemon_vanished(GDBusConnection *conn, const gchar *name, gpointer user_data) {
    (void)conn;
    (void)name;
    print_empty_status((WatchCtx *)user_data);
}

static gboolean on_watch_term(gpointer user_data) {
    WatchCtx *ctx = (WatchCtx *)user_data;
    g_main_loop_quit(ctx->loop);
    return G_SOURCE_REMOVE;
}

static int run_watch(void) {
    signal(SIGPIPE, SIG_IGN);

    GError *err = NULL;
    GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!conn) {
        printf("{\"text\":\"\",\"class\":\"empty\",\"tooltip\":\"\"}\n");
        fflush(stdout);
        if (err) g_error_free(err);
        return 1;
    }

    WatchCtx ctx = {
        .loop = g_main_loop_new(NULL, FALSE),
        .conn = conn,
    };

    print_empty_status(&ctx);

    guint sub = g_dbus_connection_signal_subscribe(
        conn, CTRL_BUS_NAME, CTRL_INTERFACE, "StatusChanged",
        CTRL_OBJECT_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
        on_watch_status_signal, &ctx, NULL
    );
    guint watcher = g_bus_watch_name_on_connection(
        conn, CTRL_BUS_NAME, G_BUS_NAME_WATCHER_FLAGS_NONE,
        on_watch_daemon_appeared, on_watch_daemon_vanished, &ctx, NULL
    );

    g_unix_signal_add(SIGTERM, on_watch_term, &ctx);
    g_unix_signal_add(SIGINT, on_watch_term, &ctx);

    g_main_loop_run(ctx.loop);

    g_bus_unwatch_name(watcher);
    g_dbus_connection_signal_unsubscribe(conn, sub);
    g_main_loop_unref(ctx.loop);
    g_object_unref(conn);
    return 0;
}

/* ===================== One-Shot Control Commands ===================== */

static int run_control_call(const char *method) {
    GError *err = NULL;
    GDBusConnection *conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!conn) {
        if (err) g_error_free(err);
        return 1;
    }
    GVariant *ret = g_dbus_connection_call_sync(
        conn, CTRL_BUS_NAME, CTRL_OBJECT_PATH, CTRL_INTERFACE,
        method, NULL, NULL, G_DBUS_CALL_FLAGS_NONE, 1500, NULL, &err
    );
    if (err) {
        g_error_free(err);
        g_object_unref(conn);
        return 1;
    }
    if (ret) g_variant_unref(ret);
    g_object_unref(conn);
    return 0;
}

/* ===================== Headless Self-Test ===================== */

static int run_self_test(void) {
    /* 1. Config parsing (pinned mode + default pinned_apps + legacy auto fields) */
    char tmp_path[] = "/tmp/waybar-tray-conf-XXXXXX";
    int fd = mkstemp(tmp_path);
    if (fd < 0) return 1;
    const char *sample_conf =
        "# test\n"
        "mode = pinned\n"
        "max_visible = 4\n"
        "gap_px = 6\n"
        "bar_height_px = 40\n"
        "right_margin_px = 280\n"
        "pinned_apps = fcitx, title:WeChat\n";
    if (write(fd, sample_conf, strlen(sample_conf)) < 0) {
        close(fd);
        unlink(tmp_path);
        return 1;
    }
    close(fd);

    TrayConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    load_config_file(tmp_path, &cfg);
    unlink(tmp_path);
    if (!cfg.pinned_mode || cfg.max_visible != 4 || cfg.gap_px != 6
        || cfg.bar_height_px != 40 || cfg.right_margin_px != 280
        || cfg.default_pinned->len != 2) {
        fprintf(stderr, "FAIL config parsing\n");
        free_config_fields(&cfg);
        return 1;
    }
    free_config_fields(&cfg);

    /* 2. Pinned mode: explicit drag-pin, reorder, unpin, and persistence */
    char pin_path[] = "/tmp/waybar-tray-pin-XXXXXX";
    int pfd = mkstemp(pin_path);
    if (pfd < 0) return 1;
    close(pfd);
    unlink(pin_path);

    TrayApp app;
    memset(&app, 0, sizeof(app));
    app.cfg.pinned_mode = true;
    app.cfg.max_visible = 3;
    snprintf(app.pinned_path, sizeof(app.pinned_path), "%s", pin_path);
    app.items = g_ptr_array_new_with_free_func(tray_item_free);
    app.hosts = g_ptr_array_new_with_free_func(tray_host_free);
    app.pinned_keys = g_ptr_array_new_with_free_func(g_free);
    app.bar_order = g_ptr_array_new_with_free_func(g_free);

    add_tray_item(&app, ":1.1", "/StatusNotifierItem", ":1.1", false);
    add_tray_item(&app, ":1.2", "/StatusNotifierItem", ":1.2", false);
    add_tray_item(&app, ":1.3", "/StatusNotifierItem", ":1.3", false);

    TrayItem *it1 = find_item_by_full_id(&app, ":1.1/StatusNotifierItem");
    TrayItem *it2 = find_item_by_full_id(&app, ":1.2/StatusNotifierItem");
    TrayItem *it3 = find_item_by_full_id(&app, ":1.3/StatusNotifierItem");
    it1->id = g_strdup("fcitx");
    it2->id = g_strdup("chrome_status_icon_1");
    it2->title = g_strdup("WeChat");
    it3->id = g_strdup("flameshot");

    /* Initially all hidden in pinned mode when pinned_keys is empty */
    rebalance_items(&app, false);
    if (count_in_bar(app.items) != 0 || count_overflow(app.items) != 3) {
        fprintf(stderr, "FAIL initial pinned split: bar=%d ov=%d\n",
                count_in_bar(app.items), count_overflow(app.items));
        return 1;
    }

    /* Pin WeChat (generic chrome_status_icon_1 -> should key by title:WeChat) then fcitx at slot 0 */
    pin_item_at_visual_index(&app, it2, 0, false);
    pin_item_at_visual_index(&app, it1, 0, false);
    if (count_in_bar(app.items) != 2 || count_overflow(app.items) != 1
        || app.bar_order->len != 2
        || strcmp((const char *)g_ptr_array_index(app.bar_order, 0), it1->full_id) != 0
        || strcmp((const char *)g_ptr_array_index(app.bar_order, 1), it2->full_id) != 0) {
        fprintf(stderr, "FAIL pin & order\n");
        return 1;
    }

    /* Reorder: drag WeChat above fcitx (visual index 0) */
    pin_item_at_visual_index(&app, it2, 0, false);
    if (strcmp((const char *)g_ptr_array_index(app.bar_order, 0), it2->full_id) != 0
        || strcmp((const char *)g_ptr_array_index(app.bar_order, 1), it1->full_id) != 0) {
        fprintf(stderr, "FAIL reorder pinned items\n");
        return 1;
    }

    /* Reload persisted pinned keys from disk & verify WeChat still matches even with new bus/chrome_status_icon_2 */
    load_pinned_keys(&app);
    g_free(it2->id);
    it2->id = g_strdup("chrome_status_icon_2");
    rebalance_items(&app, false);
    if (!it2->in_bar || !it1->in_bar || it3->in_bar) {
        fprintf(stderr, "FAIL persisted reload match\n");
        return 1;
    }

    /* Unpin fcitx -> hidden */
    unpin_item(&app, it1, false);
    if (count_in_bar(app.items) != 1 || it1->in_bar || !it2->in_bar) {
        fprintf(stderr, "FAIL unpin item\n");
        return 1;
    }
    unlink(pin_path);

    /* 3. Legacy auto mode slicing & promotion */
    app.cfg.pinned_mode = false;
    app.cfg.max_visible = 2;
    rebalance_items(&app, false);
    if (count_in_bar(app.items) != 2 || count_overflow(app.items) != 1) {
        fprintf(stderr, "FAIL auto mode split\n");
        return 1;
    }
    remove_items_for_owner(&app, ":1.1", false);
    if (count_in_bar(app.items) != 2 || count_overflow(app.items) != 0) {
        fprintf(stderr, "FAIL auto mode promotion\n");
        return 1;
    }

    /* 4. ARGB32 big-endian -> RGBA GdkPixbuf */
    uint8_t argb[4 * 4 * 4];
    for (size_t i = 0; i < sizeof(argb); i += 4) {
        argb[i + 0] = 0xFF; /* A */
        argb[i + 1] = 0x12; /* R */
        argb[i + 2] = 0x34; /* G */
        argb[i + 3] = 0x56; /* B */
    }
    GdkPixbuf *pb = pixbuf_from_sni_argb(4, 4, argb, sizeof(argb));
    if (!pb || gdk_pixbuf_get_width(pb) != ICON_PX || gdk_pixbuf_get_height(pb) != ICON_PX) {
        fprintf(stderr, "FAIL pixbuf conversion\n");
        return 1;
    }
    g_object_unref(pb);

    /* 5. JSON formatting & escaping */
    const char *names[] = {"WeChat \"Beta\"", "Telegram\nDesktop"};
    char *j0 = format_waybar_json(0, 0, 3, false, NULL, 0);
    char *j1 = format_waybar_json(0, 3, 3, false, NULL, 0);
    char *j2 = format_waybar_json(2, 5, 3, false, names, 2);
    if (strstr(j0, "\"class\":\"empty\"") == NULL
        || strstr(j1, "\"class\":\"all-pinned\"") == NULL
        || strstr(j2, "+2") == NULL
        || strstr(j2, "WeChat \\\"Beta\\\"") == NULL) {
        fprintf(stderr, "FAIL json format: j0=%s j1=%s j2=%s\n", j0, j1, j2);
        return 1;
    }
    g_free(j0);
    g_free(j1);
    g_free(j2);
    free_config_fields(&app.cfg);
    g_ptr_array_unref(app.items);
    g_ptr_array_unref(app.hosts);
    g_ptr_array_unref(app.pinned_keys);
    g_ptr_array_unref(app.bar_order);

    printf("OK C11 tray watcher, drag-pinning, ordering, persistence, pixmap, and JSON helpers\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 2) {
        if (strcmp(argv[1], "--self-test") == 0) {
            return run_self_test();
        }
        if (strcmp(argv[1], "--daemon") == 0) {
            return run_daemon(argc, argv);
        }
        if (strcmp(argv[1], "--watch") == 0) {
            return run_watch();
        }
        if (strcmp(argv[1], "--toggle") == 0) {
            return run_control_call("TogglePopup");
        }
        if (strcmp(argv[1], "--close") == 0) {
            return run_control_call("ClosePopup");
        }
        if (strcmp(argv[1], "--reload-config") == 0) {
            return run_control_call("ReloadConfig");
        }
    }
    /* Default invocation toggles the popup */
    return run_control_call("TogglePopup");
}
