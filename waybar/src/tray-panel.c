/* Native C11 StatusNotifierWatcher + Overflow Dropdown Panel for Waybar (GTK3 + gtk-layer-shell + GDBus).
 *
 * Keeps the first `max_visible` StatusNotifierItems visible inside Waybar's native `tray` module,
 * hides any excess background apps from Waybar's tray, and exposes them in a glass-themed
 * GTK3 layer-shell dropdown panel with real SNI icons, left-click Activate, middle-click
 * SecondaryActivate, and right-click native DBusMenu (com.canonical.dbusmenu).
 *
 * Modes:
 *   --daemon         Resident StatusNotifierWatcher + WaybarTray control service + popup UI
 *   --watch          Zero-polling JSON stdout stream for Waybar custom/tray-overflow
 *   --toggle         Toggle the overflow dropdown panel via D-Bus
 *   --close          Hide the overflow dropdown panel via D-Bus
 *   --reload-config  Reload ~/.config/waybar/tray/tray-panel.conf and rebalance live
 *   --self-test      Headless unit tests (config parsing, overflow slicing, ARGB->RGBA, JSON)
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
#define PANEL_WIDTH_PX    286

typedef struct {
    int max_visible;
    int gap_px;
    int bar_height_px;
    int right_margin_px;
} TrayConfig;

typedef struct {
    char *full_id;
    char *bus_name;
    char *object_path;
    char *owner_unique;
    bool in_bar;

    /* Cached SNI metadata (primarily used for overflow UI & tooltip) */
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
    GPtrArray *seed_items; /* char* saved from Waybar before takeover */

    GPtrArray *items; /* TrayItem* */
    GPtrArray *hosts; /* TrayHost* */

    GFileMonitor *conf_monitor;
    guint conf_reload_timer;

    GtkCssProvider *css_provider;
    time_t last_theme_mtime;
    time_t last_panel_css_mtime;

    GtkWidget *backdrop;
    GtkWidget *popup;
    GtkWidget *header_count_lbl;
    GtkWidget *list_box;
    GtkWidget *empty_lbl;

    bool is_visible;
    bool submenu_open;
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

static void load_config_file(const char *path, TrayConfig *cfg) {
    cfg->max_visible = 3;
    cfg->gap_px = 4;
    cfg->bar_height_px = 42;
    cfg->right_margin_px = 360;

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

        if (strcmp(k, "max_visible") == 0) {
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
        }
    }
    fclose(fp);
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
    snprintf(app->pid_file, sizeof(app->pid_file), "%s/tray-panel.pid", app->state_dir);
    snprintf(app->visible_file, sizeof(app->visible_file), "%s/tray-panel.visible", app->state_dir);
    snprintf(app->autohide_file, sizeof(app->autohide_file), "%s/autohide-enabled", app->state_dir);
    snprintf(app->theme_css_path, sizeof(app->theme_css_path), "%s/theme.css", app->state_dir);
    snprintf(app->panel_css_path, sizeof(app->panel_css_path), "%s/tray/tray-panel.css", app->config_dir);

    load_config_file(app->conf_path, &app->cfg);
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
    GString *js = g_string_new("{");
    if (overflow_count <= 0) {
        g_string_append(js, "\"text\":\"\",\"class\":\"empty\",\"tooltip\":\"\"}");
        return g_string_free(js, FALSE);
    }

    const char *arrow = popup_open ? "󰅃" : "󰅀";
    const char *cls = popup_open ? "open" : "has-overflow";

    GString *tip = g_string_new("");
    g_string_append_printf(tip, "隐藏的后台应用 (%d/%d，顶栏上限 %d)",
                           overflow_count, total_count, max_visible);
    for (int i = 0; i < name_count; i++) {
        if (names[i] && names[i][0]) {
            g_string_append(tip, "\n• ");
            g_string_append(tip, names[i]);
        }
    }
    g_string_append(tip, "\n左键点击展开/收起下拉列表");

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
static void fetch_item_properties_async(TrayApp *app, TrayItem *item);

/* ===================== Core Overflow Slicing Logic ===================== */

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

static void rebalance_items(TrayApp *app, bool emit_dbus) {
    int max_v = app->cfg.max_visible;
    if (max_v < 0) max_v = 0;

    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        bool want_bar = ((int)i < max_v);
        if (want_bar && !it->in_bar) {
            it->in_bar = true;
            if (emit_dbus) {
                emit_snw_item_signal(app, "StatusNotifierItemRegistered", it->full_id);
            }
        } else if (!want_bar && it->in_bar) {
            it->in_bar = false;
            if (emit_dbus) {
                emit_snw_item_signal(app, "StatusNotifierItemUnregistered", it->full_id);
            }
            if (!it->props_loaded) {
                fetch_item_properties_async(app, it);
            }
        }
    }

    if (emit_dbus) {
        emit_status_changed(app);
        if (app->is_visible) {
            if (count_overflow(app->items) == 0) {
                hide_popup(app);
            } else {
                rebuild_popup_list(app);
            }
        }
    }
}

static TrayItem *find_item_by_full_id(TrayApp *app, const char *full_id) {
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
    it->in_bar = ((int)app->items->len < app->cfg.max_visible);

    g_ptr_array_add(app->items, it);

    if (it->in_bar) {
        if (emit_dbus) {
            emit_snw_item_signal(app, "StatusNotifierItemRegistered", it->full_id);
        }
    } else {
        fetch_item_properties_async(app, it);
    }

    if (emit_dbus) {
        emit_status_changed(app);
        if (app->is_visible && !it->in_bar) {
            rebuild_popup_list(app);
        }
    }
    return true;
}

static void remove_items_for_owner(TrayApp *app, const char *name_gone, bool emit_dbus) {
    bool changed = false;
    for (gint i = (gint)app->items->len - 1; i >= 0; i--) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, (guint)i);
        if ((it->owner_unique && strcmp(it->owner_unique, name_gone) == 0)
            || strcmp(it->bus_name, name_gone) == 0) {
            bool was_in_bar = it->in_bar;
            char *old_full = g_strdup(it->full_id);
            g_ptr_array_remove_index(app->items, (guint)i);
            if (was_in_bar && emit_dbus) {
                emit_snw_item_signal(app, "StatusNotifierItemUnregistered", old_full);
            }
            g_free(old_full);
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
    if (err) {
        g_error_free(err);
        g_free(ctx->full_id);
        g_free(ctx);
        return;
    }

    TrayItem *it = find_item_by_full_id(app, ctx->full_id);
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
        emit_status_changed(app);
        if (app->is_visible && !it->in_bar) {
            rebuild_popup_list(app);
        }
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

    /* Hint to the app to refresh its dynamic menu before we read layout */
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

typedef struct {
    TrayApp *app;
    char *full_id;
} RowClickCtx;

static void row_click_ctx_free(gpointer data, GClosure *closure) {
    (void)closure;
    RowClickCtx *ctx = (RowClickCtx *)data;
    if (!ctx) return;
    g_free(ctx->full_id);
    g_free(ctx);
}

static void on_row_main_clicked(GtkButton *btn, gpointer user_data) {
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayItem *it = find_item_by_full_id(ctx->app, ctx->full_id);
    if (!it) return;
    if (it->item_is_menu && it->menu_path && it->menu_path[0]) {
        open_item_dbusmenu(ctx->app, it, GTK_WIDGET(btn));
    } else {
        activate_item_method(ctx->app, it, "Activate");
        hide_popup(ctx->app);
    }
}

static gboolean on_row_main_button_press(GtkWidget *w, GdkEventButton *e, gpointer user_data) {
    RowClickCtx *ctx = (RowClickCtx *)user_data;
    TrayItem *it = find_item_by_full_id(ctx->app, ctx->full_id);
    if (!it) return FALSE;

    if (e->button == 3) {
        if (it->menu_path && it->menu_path[0]) {
            open_item_dbusmenu(ctx->app, it, w);
        } else {
            activate_item_method(ctx->app, it, "ContextMenu");
        }
        return TRUE;
    }
    if (e->button == 2) {
        activate_item_method(ctx->app, it, "SecondaryActivate");
        hide_popup(ctx->app);
        return TRUE;
    }
    return FALSE;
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

static void rebuild_popup_list(TrayApp *app) {
    if (!app->list_box) return;

    GList *children = gtk_container_get_children(GTK_CONTAINER(app->list_box));
    for (GList *l = children; l != NULL; l = l->next) {
        gtk_widget_destroy(GTK_WIDGET(l->data));
    }
    g_list_free(children);

    int ov = 0;
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (it->in_bar) continue;
        ov++;

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "tray-row");

        GtkWidget *main_btn = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(main_btn), "tray-row-main");
        gtk_button_set_relief(GTK_BUTTON(main_btn), GTK_RELIEF_NONE);
        gtk_widget_set_hexpand(main_btn, TRUE);
        gtk_widget_set_can_focus(main_btn, TRUE);

        GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *icon_w = make_item_icon_widget(it);
        gtk_widget_set_valign(icon_w, GTK_ALIGN_CENTER);

        GtkWidget *text_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        gtk_widget_set_valign(text_col, GTK_ALIGN_CENTER);

        const char *name = item_display_name(it);
        GtkWidget *title_lbl = gtk_label_new(name);
        gtk_style_context_add_class(gtk_widget_get_style_context(title_lbl), "tray-row-title");
        gtk_label_set_xalign(GTK_LABEL(title_lbl), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(title_lbl), 22);
        gtk_box_pack_start(GTK_BOX(text_col), title_lbl, FALSE, FALSE, 0);

        if (it->tooltip_desc && it->tooltip_desc[0] && strcmp(it->tooltip_desc, name) != 0) {
            GtkWidget *sub_lbl = gtk_label_new(it->tooltip_desc);
            gtk_style_context_add_class(gtk_widget_get_style_context(sub_lbl), "tray-row-sub");
            gtk_label_set_xalign(GTK_LABEL(sub_lbl), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(sub_lbl), PANGO_ELLIPSIZE_END);
            gtk_label_set_max_width_chars(GTK_LABEL(sub_lbl), 26);
            gtk_box_pack_start(GTK_BOX(text_col), sub_lbl, FALSE, FALSE, 0);
        }

        gtk_box_pack_start(GTK_BOX(inner), icon_w, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(inner), text_col, TRUE, TRUE, 0);
        gtk_container_add(GTK_CONTAINER(main_btn), inner);

        /* Tooltip */
        if (it->tooltip_desc && it->tooltip_desc[0]) {
            char tip[768];
            snprintf(tip, sizeof(tip), "%s\n%s\n左键: 激活 / 右键: 菜单", name, it->tooltip_desc);
            gtk_widget_set_tooltip_text(main_btn, tip);
        } else {
            char tip[320];
            snprintf(tip, sizeof(tip), "%s\n左键: 激活 / 右键: 菜单", name);
            gtk_widget_set_tooltip_text(main_btn, tip);
        }

        RowClickCtx *c1 = (RowClickCtx *)g_new0(RowClickCtx, 1);
        c1->app = app;
        c1->full_id = g_strdup(it->full_id);
        g_signal_connect_data(main_btn, "clicked", G_CALLBACK(on_row_main_clicked), c1, row_click_ctx_free, 0);

        RowClickCtx *c2 = (RowClickCtx *)g_new0(RowClickCtx, 1);
        c2->app = app;
        c2->full_id = g_strdup(it->full_id);
        g_signal_connect_data(main_btn, "button-press-event", G_CALLBACK(on_row_main_button_press), c2, row_click_ctx_free, 0);

        gtk_box_pack_start(GTK_BOX(row), main_btn, TRUE, TRUE, 0);

        if (it->menu_path && it->menu_path[0]) {
            GtkWidget *menu_btn = gtk_button_new_with_label("󰇙");
            gtk_style_context_add_class(gtk_widget_get_style_context(menu_btn), "tray-row-menu-btn");
            gtk_widget_set_valign(menu_btn, GTK_ALIGN_CENTER);
            gtk_widget_set_tooltip_text(menu_btn, "应用菜单");

            RowClickCtx *c3 = (RowClickCtx *)g_new0(RowClickCtx, 1);
            c3->app = app;
            c3->full_id = g_strdup(it->full_id);
            g_signal_connect_data(menu_btn, "clicked", G_CALLBACK(on_row_menu_clicked), c3, row_click_ctx_free, 0);

            gtk_box_pack_end(GTK_BOX(row), menu_btn, FALSE, FALSE, 0);
        }

        gtk_box_pack_start(GTK_BOX(app->list_box), row, FALSE, FALSE, 0);
    }

    char cnt_buf[32];
    snprintf(cnt_buf, sizeof(cnt_buf), "%d", ov);
    gtk_label_set_text(GTK_LABEL(app->header_count_lbl), cnt_buf);

    gtk_widget_show_all(app->list_box);
    if (ov == 0) {
        gtk_widget_show(app->empty_lbl);
        gtk_widget_hide(app->list_box);
    } else {
        gtk_widget_hide(app->empty_lbl);
        gtk_widget_show(app->list_box);
    }
}

static void show_popup(TrayApp *app) {
    if (count_overflow(app->items) == 0) return;

    reload_css_if_needed(app, false);
    apply_popup_margins(app);

    /* Refresh SNI metadata for overflow items */
    for (guint i = 0; i < app->items->len; i++) {
        TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
        if (!it->in_bar) {
            fetch_item_properties_async(app, it);
        }
    }

    rebuild_popup_list(app);
    gtk_widget_show_all(app->backdrop);
    gtk_widget_show_all(app->popup);
    if (count_overflow(app->items) > 0) {
        gtk_widget_hide(app->empty_lbl);
    }
    gtk_window_present(GTK_WINDOW(app->popup));

    app->is_visible = true;
    set_visible_marker(app, true);
    emit_status_changed(app);
}

static void hide_popup(TrayApp *app) {
    if (!app->is_visible) return;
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
    if (app->submenu_open) return TRUE;
    hide_popup(app);
    return TRUE;
}

static gboolean on_key_press(GtkWidget *w, GdkEventKey *e, gpointer user_data) {
    (void)w;
    if (e->keyval == GDK_KEY_Escape) {
        hide_popup((TrayApp *)user_data);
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

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "tray-card");
    gtk_widget_set_size_request(card, PANEL_WIDTH_PX, -1);
    gtk_container_add(GTK_CONTAINER(app->popup), card);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(hdr), "tray-header");
    GtkWidget *hdr_title = gtk_label_new("后台托盘应用");
    gtk_style_context_add_class(gtk_widget_get_style_context(hdr_title), "tray-header-title");
    gtk_label_set_xalign(GTK_LABEL(hdr_title), 0.0f);
    app->header_count_lbl = gtk_label_new("0");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->header_count_lbl), "tray-header-count");
    gtk_box_pack_start(GTK_BOX(hdr), hdr_title, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(hdr), app->header_count_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), hdr, FALSE, FALSE, 0);

    GtkWidget *sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(sep), "tray-sep");
    gtk_box_pack_start(GTK_BOX(card), sep, FALSE, FALSE, 0);

    app->list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->list_box), "tray-list");
    gtk_box_pack_start(GTK_BOX(card), app->list_box, FALSE, FALSE, 0);

    app->empty_lbl = gtk_label_new("没有隐藏的后台应用");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->empty_lbl), "tray-empty");
    gtk_box_pack_start(GTK_BOX(card), app->empty_lbl, FALSE, FALSE, 0);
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
        for (guint i = 0; i < app->items->len; i++) {
            TrayItem *it = (TrayItem *)g_ptr_array_index(app->items, i);
            if (it->in_bar) {
                g_variant_builder_add(&b, "s", it->full_id);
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
    if (it && !it->in_bar) {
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

        /* Verify item owner is still alive on session bus */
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

    /* Waybar won the startup race: preserve registered items, stop Waybar so our queued
     * RequestName immediately claims org.kde.StatusNotifierWatcher, then reload Waybar. */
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
    set_visible_marker(app, false);
    unlink_if_mine(app->pid_file);
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

static gboolean on_sighup(gpointer user_data) {
    TrayApp *app = (TrayApp *)user_data;
    load_config_file(app->conf_path, &app->cfg);
    rebalance_items(app, true);
    return G_SOURCE_CONTINUE;
}

/* ===================== --daemon Mode ===================== */

static int run_daemon(int argc, char **argv) {
    TrayApp app;
    memset(&app, 0, sizeof(app));
    init_paths(&app);
    app.items = g_ptr_array_new_with_free_func(tray_item_free);
    app.hosts = g_ptr_array_new_with_free_func(tray_host_free);
    app.seed_items = g_ptr_array_new_with_free_func(g_free);

    gtk_init(&argc, &argv);

    GError *err = NULL;
    app.conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!app.conn) {
        fprintf(stderr, "waybar-tray-panel: failed to connect session D-Bus: %s\n",
                err ? err->message : "unknown");
        if (err) g_error_free(err);
        return 1;
    }

    /* Check if another daemon instance is already active */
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
            /* Already running; exit cleanly without duplicating */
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

    /* Monitor tray-panel.conf for live hot-reload */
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
    g_ptr_array_unref(app.items);
    g_ptr_array_unref(app.hosts);
    g_ptr_array_unref(app.seed_items);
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
    /* 1. Config parsing */
    char tmp_path[] = "/tmp/waybar-tray-conf-XXXXXX";
    int fd = mkstemp(tmp_path);
    if (fd < 0) return 1;
    const char *sample_conf = "# test\nmax_visible = 4\ngap_px = 6\nbar_height_px = 40\nright_margin_px = 280\n";
    if (write(fd, sample_conf, strlen(sample_conf)) < 0) {
        close(fd);
        unlink(tmp_path);
        return 1;
    }
    close(fd);

    TrayConfig cfg;
    load_config_file(tmp_path, &cfg);
    unlink(tmp_path);
    if (cfg.max_visible != 4 || cfg.gap_px != 6 || cfg.bar_height_px != 40 || cfg.right_margin_px != 280) {
        fprintf(stderr, "FAIL config parsing\n");
        return 1;
    }

    /* 2. Overflow slicing, promotion on removal, and dynamic max_visible rebalance */
    TrayApp app;
    memset(&app, 0, sizeof(app));
    app.cfg.max_visible = 3;
    app.items = g_ptr_array_new_with_free_func(tray_item_free);
    app.hosts = g_ptr_array_new_with_free_func(tray_host_free);

    add_tray_item(&app, ":1.1", "/StatusNotifierItem", ":1.1", false);
    add_tray_item(&app, ":1.2", "/StatusNotifierItem", ":1.2", false);
    add_tray_item(&app, ":1.3", "/StatusNotifierItem", ":1.3", false);
    add_tray_item(&app, ":1.4", "/StatusNotifierItem", ":1.4", false);
    add_tray_item(&app, ":1.5", "/StatusNotifierItem", ":1.5", false);
    /* Duplicate should be ignored */
    if (add_tray_item(&app, ":1.4", "/StatusNotifierItem", ":1.4", false)) {
        fprintf(stderr, "FAIL duplicate accepted\n");
        return 1;
    }
    if (count_in_bar(app.items) != 3 || count_overflow(app.items) != 2) {
        fprintf(stderr, "FAIL initial split: bar=%d ov=%d\n",
                count_in_bar(app.items), count_overflow(app.items));
        return 1;
    }

    /* Remove visible item -> 4th item should promote to bar */
    remove_items_for_owner(&app, ":1.2", false);
    if (count_in_bar(app.items) != 3 || count_overflow(app.items) != 1) {
        fprintf(stderr, "FAIL promotion: bar=%d ov=%d\n",
                count_in_bar(app.items), count_overflow(app.items));
        return 1;
    }
    TrayItem *promoted = find_item_by_full_id(&app, ":1.4/StatusNotifierItem");
    if (!promoted || !promoted->in_bar) {
        fprintf(stderr, "FAIL :1.4 did not promote to bar\n");
        return 1;
    }

    /* Lower max_visible dynamically to 2 -> 3rd item moves to overflow */
    app.cfg.max_visible = 2;
    rebalance_items(&app, false);
    if (count_in_bar(app.items) != 2 || count_overflow(app.items) != 2) {
        fprintf(stderr, "FAIL rebalance: bar=%d ov=%d\n",
                count_in_bar(app.items), count_overflow(app.items));
        return 1;
    }

    /* 3. ARGB32 big-endian -> RGBA GdkPixbuf */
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

    /* 4. JSON formatting & escaping */
    const char *names[] = {"WeChat \"Beta\"", "Telegram\nDesktop"};
    char *j1 = format_waybar_json(0, 3, 3, false, NULL, 0);
    char *j2 = format_waybar_json(2, 5, 3, false, names, 2);
    if (strstr(j1, "\"text\":\"\"") == NULL
        || strstr(j2, "+2") == NULL
        || strstr(j2, "WeChat \\\"Beta\\\"") == NULL) {
        fprintf(stderr, "FAIL json format: j1=%s j2=%s\n", j1, j2);
        return 1;
    }
    g_free(j1);
    g_free(j2);
    g_ptr_array_unref(app.items);
    g_ptr_array_unref(app.hosts);

    printf("OK C11 tray watcher, overflow slicing, promotion, pixmap, and JSON helpers\n");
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
