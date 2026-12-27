/* Native C11 NIRI_SOCKET Proxy + Per-Workspace Icon Limiter & Drag-and-Drop Manager for Waybar.
 *
 * Proxies Niri's EventStream for Waybar's native `niri/workspaces` (workspace-taskbar) module so each
 * workspace displays up to its configured `max_icons` app icons in user-chosen order. Excess or hidden
 * windows appear in a glass-themed GTK3 layer-shell dropdown panel with real desktop app icons,
 * drag-and-drop promotion/hiding/reordering, per-workspace quota controls, click-to-focus, and close.
 *
 * Modes:
 *   --daemon         Resident NIRI_SOCKET proxy + WaybarWorkspaces D-Bus service + popup UI
 *   --watch          Zero-polling JSON stdout stream for Waybar custom/workspaces-overflow
 *   --toggle         Toggle the workspaces manager dropdown panel via D-Bus
 *   --close          Hide the workspaces manager dropdown panel via D-Bus
 *   --reload-config  Reload ~/.config/waybar/workspaces/workspaces-panel.conf live
 *   --proxy-socket   Print the proxy socket path for launching Waybar
 *   --self-test      Headless unit tests (JSON parser, config overrides, slicing/drag/reorder, watch JSON)
 */

#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gdk/gdk.h>
#include <gio/gdesktopappinfo.h>
#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>

#define CTRL_BUS_NAME     "io.dotfiles.WaybarWorkspaces"
#define CTRL_OBJECT_PATH  "/WaybarWorkspaces"
#define CTRL_INTERFACE    "io.dotfiles.WaybarWorkspaces"

#define ICON_PX           20
#define PANEL_WIDTH_PX    324
#define DRAG_THRESHOLD_PX 6

typedef enum {
    DROP_ZONE_NONE = 0,
    DROP_ZONE_PINNED = 1,
    DROP_ZONE_HIDDEN = 2
} DropZone;

/* ===================== Minimal Self-Contained JSON DOM ===================== */

typedef enum {
    J_NULL = 0,
    J_BOOL,
    J_INT,
    J_UINT,
    J_DOUBLE,
    J_STRING,
    J_ARRAY,
    J_OBJECT
} JsonType;

typedef struct JsonVal JsonVal;

typedef struct {
    char *key;
    JsonVal *val;
} JsonPair;

struct JsonVal {
    JsonType type;
    union {
        bool b;
        int64_t i;
        uint64_t u;
        double d;
        char *s;
        struct {
            JsonVal **items;
            size_t len;
            size_t cap;
        } arr;
        struct {
            JsonPair *pairs;
            size_t len;
            size_t cap;
        } obj;
    } v;
};

static void json_free(JsonVal *jv) {
    if (!jv) return;
    if (jv->type == J_STRING) {
        g_free(jv->v.s);
    } else if (jv->type == J_ARRAY) {
        for (size_t i = 0; i < jv->v.arr.len; i++) {
            json_free(jv->v.arr.items[i]);
        }
        g_free(jv->v.arr.items);
    } else if (jv->type == J_OBJECT) {
        for (size_t i = 0; i < jv->v.obj.len; i++) {
            g_free(jv->v.obj.pairs[i].key);
            json_free(jv->v.obj.pairs[i].val);
        }
        g_free(jv->v.obj.pairs);
    }
    g_free(jv);
}

static void skip_ws(const char **p) {
    while (**p && (**p == ' ' || **p == '\t' || **p == '\r' || **p == '\n')) (*p)++;
}

static JsonVal *json_parse_value(const char **p, int depth);

static char *json_parse_string_raw(const char **p) {
    if (**p != '"') return NULL;
    (*p)++;
    GString *out = g_string_new("");
    while (**p && **p != '"') {
        char c = *(*p)++;
        if (c == '\\') {
            char esc = *(*p)++;
            if (!esc) break;
            switch (esc) {
                case '"':  g_string_append_c(out, '"'); break;
                case '\\': g_string_append_c(out, '\\'); break;
                case '/':  g_string_append_c(out, '/'); break;
                case 'b':  g_string_append_c(out, '\b'); break;
                case 'f':  g_string_append_c(out, '\f'); break;
                case 'n':  g_string_append_c(out, '\n'); break;
                case 'r':  g_string_append_c(out, '\r'); break;
                case 't':  g_string_append_c(out, '\t'); break;
                case 'u': {
                    unsigned int cp = 0;
                    for (int i = 0; i < 4 && **p; i++) {
                        char h = *(*p)++;
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned int)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned int)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= (unsigned int)(h - 'A' + 10);
                    }
                    /* Handle UTF-16 surrogate pairs */
                    if (cp >= 0xD800 && cp <= 0xDBFF && (*p)[0] == '\\' && (*p)[1] == 'u') {
                        *p += 2;
                        unsigned int low = 0;
                        for (int i = 0; i < 4 && **p; i++) {
                            char h = *(*p)++;
                            low <<= 4;
                            if (h >= '0' && h <= '9') low |= (unsigned int)(h - '0');
                            else if (h >= 'a' && h <= 'f') low |= (unsigned int)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') low |= (unsigned int)(h - 'A' + 10);
                        }
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    g_string_append_unichar(out, (gunichar)cp);
                    break;
                }
                default:
                    g_string_append_c(out, esc);
                    break;
            }
        } else {
            g_string_append_c(out, c);
        }
    }
    if (**p == '"') (*p)++;
    return g_string_free(out, FALSE);
}

static JsonVal *json_parse_value(const char **p, int depth) {
    if (depth > 64) return NULL;
    skip_ws(p);
    if (!**p) return NULL;

    if (strncmp(*p, "null", 4) == 0) {
        *p += 4;
        JsonVal *v = g_new0(JsonVal, 1);
        v->type = J_NULL;
        return v;
    }
    if (strncmp(*p, "true", 4) == 0) {
        *p += 4;
        JsonVal *v = g_new0(JsonVal, 1);
        v->type = J_BOOL;
        v->v.b = true;
        return v;
    }
    if (strncmp(*p, "false", 5) == 0) {
        *p += 5;
        JsonVal *v = g_new0(JsonVal, 1);
        v->type = J_BOOL;
        v->v.b = false;
        return v;
    }
    if (**p == '"') {
        char *s = json_parse_string_raw(p);
        if (!s) return NULL;
        JsonVal *v = g_new0(JsonVal, 1);
        v->type = J_STRING;
        v->v.s = s;
        return v;
    }
    if (**p == '[') {
        (*p)++;
        JsonVal *v = g_new0(JsonVal, 1);
        v->type = J_ARRAY;
        skip_ws(p);
        if (**p == ']') {
            (*p)++;
            return v;
        }
        while (**p) {
            JsonVal *item = json_parse_value(p, depth + 1);
            if (!item) {
                json_free(v);
                return NULL;
            }
            if (v->v.arr.len == v->v.arr.cap) {
                v->v.arr.cap = v->v.arr.cap ? v->v.arr.cap * 2 : 8;
                v->v.arr.items = g_renew(JsonVal *, v->v.arr.items, v->v.arr.cap);
            }
            v->v.arr.items[v->v.arr.len++] = item;
            skip_ws(p);
            if (**p == ',') {
                (*p)++;
                continue;
            }
            if (**p == ']') {
                (*p)++;
                return v;
            }
            json_free(v);
            return NULL;
        }
        json_free(v);
        return NULL;
    }
    if (**p == '{') {
        (*p)++;
        JsonVal *v = g_new0(JsonVal, 1);
        v->type = J_OBJECT;
        skip_ws(p);
        if (**p == '}') {
            (*p)++;
            return v;
        }
        while (**p) {
            skip_ws(p);
            char *key = json_parse_string_raw(p);
            if (!key) {
                json_free(v);
                return NULL;
            }
            skip_ws(p);
            if (**p != ':') {
                g_free(key);
                json_free(v);
                return NULL;
            }
            (*p)++;
            JsonVal *val = json_parse_value(p, depth + 1);
            if (!val) {
                g_free(key);
                json_free(v);
                return NULL;
            }
            if (v->v.obj.len == v->v.obj.cap) {
                v->v.obj.cap = v->v.obj.cap ? v->v.obj.cap * 2 : 8;
                v->v.obj.pairs = g_renew(JsonPair, v->v.obj.pairs, v->v.obj.cap);
            }
            v->v.obj.pairs[v->v.obj.len].key = key;
            v->v.obj.pairs[v->v.obj.len].val = val;
            v->v.obj.len++;
            skip_ws(p);
            if (**p == ',') {
                (*p)++;
                continue;
            }
            if (**p == '}') {
                (*p)++;
                return v;
            }
            json_free(v);
            return NULL;
        }
        json_free(v);
        return NULL;
    }
    if (**p == '-' || isdigit((unsigned char)**p)) {
        const char *start = *p;
        bool neg = (**p == '-');
        if (neg) (*p)++;
        while (isdigit((unsigned char)**p)) (*p)++;
        bool is_float = false;
        if (**p == '.') {
            is_float = true;
            (*p)++;
            while (isdigit((unsigned char)**p)) (*p)++;
        }
        if (**p == 'e' || **p == 'E') {
            is_float = true;
            (*p)++;
            if (**p == '+' || **p == '-') (*p)++;
            while (isdigit((unsigned char)**p)) (*p)++;
        }
        JsonVal *v = g_new0(JsonVal, 1);
        if (is_float) {
            v->type = J_DOUBLE;
            v->v.d = strtod(start, NULL);
        } else if (neg) {
            v->type = J_INT;
            v->v.i = strtoll(start, NULL, 10);
        } else {
            v->type = J_UINT;
            v->v.u = strtoull(start, NULL, 10);
        }
        return v;
    }
    return NULL;
}

static JsonVal *json_parse(const char *src) {
    if (!src) return NULL;
    const char *p = src;
    return json_parse_value(&p, 0);
}

static const JsonVal *json_obj_get(const JsonVal *obj, const char *key) {
    if (!obj || obj->type != J_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->v.obj.len; i++) {
        if (strcmp(obj->v.obj.pairs[i].key, key) == 0) {
            return obj->v.obj.pairs[i].val;
        }
    }
    return NULL;
}

static const char *json_as_str(const JsonVal *v, const char *def) {
    if (!v || v->type != J_STRING) return def;
    return v->v.s;
}

static bool json_as_bool(const JsonVal *v, bool def) {
    if (!v || v->type != J_BOOL) return def;
    return v->v.b;
}

static uint64_t json_as_u64(const JsonVal *v, uint64_t def) {
    if (!v) return def;
    if (v->type == J_UINT) return v->v.u;
    if (v->type == J_INT && v->v.i >= 0) return (uint64_t)v->v.i;
    if (v->type == J_DOUBLE && v->v.d >= 0.0) return (uint64_t)v->v.d;
    return def;
}

static int json_as_int(const JsonVal *v, int def) {
    if (!v) return def;
    if (v->type == J_INT) return (int)v->v.i;
    if (v->type == J_UINT) return (int)v->v.u;
    if (v->type == J_DOUBLE) return (int)v->v.d;
    return def;
}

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

/* ===================== Data Structures ===================== */

typedef struct {
    char *key;       /* workspace name or decimal idx string e.g. "1", "browser" */
    int max_icons;
} WsLimitOverride;

typedef struct {
    int max_icons;
    int gap_px;
    int bar_height_px;
    int left_margin_px;
    GPtrArray *overrides; /* WsLimitOverride* from workspaces-panel.conf */
} WsConfig;

typedef struct {
    uint64_t id;
    int idx;
    char *name;
    char *output;
    bool is_active;
    bool is_focused;
    bool is_urgent;
    uint64_t active_window_id;
    bool has_active_window;
} NiriWorkspace;

typedef struct {
    uint64_t id;
    uint64_t workspace_id;
    bool has_workspace;
    char *app_id;
    char *title;
    int64_t pid;
    bool has_pid;
    bool is_focused;
    bool is_floating;
    bool is_urgent;
    int col;
    int tile;
    bool has_scrolling_pos;

    /* Per-window display management */
    int manual_state; /* 0 = auto, 1 = pinned to bar, -1 = explicitly hidden */
    int manual_order; /* order inside pinned bar list */
    bool in_bar;
    int bar_slot;
} NiriWindow;

typedef struct {
    GSocketConnection *conn;
    GOutputStream *out;
} WaybarClient;

typedef struct {
    WsConfig cfg;
    GPtrArray *runtime_limits; /* WsLimitOverride* persisted in state/workspaces-limits.conf */

    char state_dir[512];
    char config_dir[512];
    char conf_path[560];
    char limits_path[560];
    char pid_file[560];
    char visible_file[560];
    char autohide_file[560];
    char theme_css_path[560];
    char panel_css_path[560];
    char real_niri_sock[560];
    char proxy_sock_path[560];

    GDBusConnection *dbus_conn;
    guint ctrl_reg_id;
    guint ctrl_name_id;

    GSocketService *proxy_service;
    GSocketConnection *upstream_conn;
    GDataInputStream *upstream_in;
    guint reconnect_timer;
    guint takeover_timer;

    GPtrArray *waybar_clients; /* WaybarClient* */
    char *last_workspaces_json;
    char *last_kbd_json;

    GPtrArray *workspaces;     /* NiriWorkspace* */
    GPtrArray *windows;        /* NiriWindow* */
    uint64_t selected_ws_id;

    GHashTable *icon_cache;    /* char* app_id -> GdkPixbuf* (or NULL sentinel) */

    GFileMonitor *conf_monitor;
    guint conf_reload_timer;

    GtkCssProvider *css_provider;
    time_t last_theme_mtime;
    time_t last_panel_css_mtime;

    GtkWidget *backdrop;
    GtkWidget *popup;
    GtkWidget *card;
    GtkWidget *hdr_hint_lbl;
    GtkWidget *tabs_box;

    GtkWidget *pinned_zone;
    GtkWidget *pinned_count_lbl;
    GtkWidget *limit_lbl;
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

    /* Wayland-safe pointer drag state */
    bool press_pending;
    bool drag_active;
    uint64_t drag_win_id;
    GtkWidget *drag_src_row;
    double press_x;
    double press_y;
    DropZone hover_zone;
    int hover_pinned_idx;
} WsApp;

/* ===================== D-Bus Control XML ===================== */

static const char CONTROL_XML[] =
    "<node>"
    "  <interface name='io.dotfiles.WaybarWorkspaces'>"
    "    <method name='TogglePopup'/>"
    "    <method name='ClosePopup'/>"
    "    <method name='ReloadConfig'/>"
    "    <method name='GetStatus'>"
    "      <arg name='overflow_count' type='i' direction='out'/>"
    "      <arg name='total_windows' type='i' direction='out'/>"
    "      <arg name='popup_open' type='b' direction='out'/>"
    "      <arg name='summary_lines' type='as' direction='out'/>"
    "    </method>"
    "    <signal name='StatusChanged'>"
    "      <arg name='overflow_count' type='i'/>"
    "      <arg name='total_windows' type='i'/>"
    "      <arg name='popup_open' type='b'/>"
    "      <arg name='summary_lines' type='as'/>"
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

static void override_free(gpointer data) {
    WsLimitOverride *ov = (WsLimitOverride *)data;
    if (!ov) return;
    g_free(ov->key);
    g_free(ov);
}

static void ws_free(gpointer data) {
    NiriWorkspace *w = (NiriWorkspace *)data;
    if (!w) return;
    g_free(w->name);
    g_free(w->output);
    g_free(w);
}

static void win_free(gpointer data) {
    NiriWindow *w = (NiriWindow *)data;
    if (!w) return;
    g_free(w->app_id);
    g_free(w->title);
    g_free(w);
}

static void waybar_client_free(gpointer data) {
    WaybarClient *c = (WaybarClient *)data;
    if (!c) return;
    if (c->conn) g_object_unref(c->conn);
    g_free(c);
}

static void free_config_fields(WsConfig *cfg) {
    if (cfg->overrides) {
        g_ptr_array_unref(cfg->overrides);
        cfg->overrides = NULL;
    }
}

static void set_override_in_array(GPtrArray *arr, const char *key, int limit) {
    if (!arr || !key || !key[0]) return;
    if (limit < 0) limit = 0;
    if (limit > 32) limit = 32;
    for (guint i = 0; i < arr->len; i++) {
        WsLimitOverride *ov = (WsLimitOverride *)g_ptr_array_index(arr, i);
        if (g_ascii_strcasecmp(ov->key, key) == 0) {
            ov->max_icons = limit;
            return;
        }
    }
    WsLimitOverride *ov = g_new0(WsLimitOverride, 1);
    ov->key = g_strdup(key);
    ov->max_icons = limit;
    g_ptr_array_add(arr, ov);
}

static void load_config_file(const char *path, WsConfig *cfg) {
    if (!cfg->overrides) {
        cfg->overrides = g_ptr_array_new_with_free_func(override_free);
    } else {
        g_ptr_array_set_size(cfg->overrides, 0);
    }

    cfg->max_icons = 3;
    cfg->gap_px = 4;
    cfg->bar_height_px = 42;
    cfg->left_margin_px = 52;

    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[512];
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

        if (strcmp(k, "max_icons") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 32) cfg->max_icons = val;
        } else if (strcmp(k, "gap_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 120) cfg->gap_px = val;
        } else if (strcmp(k, "bar_height_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 200) cfg->bar_height_px = val;
        } else if (strcmp(k, "left_margin_px") == 0) {
            int val = atoi(v);
            if (val >= 0 && val <= 4000) cfg->left_margin_px = val;
        } else if (g_str_has_prefix(k, "workspace.") && g_str_has_suffix(k, ".max_icons")) {
            size_t pre = strlen("workspace.");
            size_t suf = strlen(".max_icons");
            size_t klen = strlen(k);
            if (klen > pre + suf) {
                char *ws_key = g_strndup(k + pre, klen - pre - suf);
                trim_inplace(ws_key);
                if (ws_key[0]) {
                    set_override_in_array(cfg->overrides, ws_key, atoi(v));
                }
                g_free(ws_key);
            }
        }
    }
    fclose(fp);
}

static void load_runtime_limits(WsApp *app) {
    if (!app->runtime_limits) {
        app->runtime_limits = g_ptr_array_new_with_free_func(override_free);
    } else {
        g_ptr_array_set_size(app->runtime_limits, 0);
    }
    FILE *fp = fopen(app->limits_path, "r");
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
        if (k[0]) {
            set_override_in_array(app->runtime_limits, k, atoi(v));
        }
    }
    fclose(fp);
}

static bool save_runtime_limits(WsApp *app) {
    if (!app->limits_path[0]) return false;
    char tmp_path[600];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", app->limits_path);
    FILE *fp = fopen(tmp_path, "w");
    if (!fp) return false;
    fprintf(fp, "# 每个工作区顶栏显示应用图标上限（由工作区管理面板实时维护）\n");
    for (guint i = 0; i < app->runtime_limits->len; i++) {
        WsLimitOverride *ov = (WsLimitOverride *)g_ptr_array_index(app->runtime_limits, i);
        if (ov->key && ov->key[0]) {
            fprintf(fp, "%s = %d\n", ov->key, ov->max_icons);
        }
    }
    if (fclose(fp) != 0) {
        unlink(tmp_path);
        return false;
    }
    if (rename(tmp_path, app->limits_path) != 0) {
        unlink(tmp_path);
        return false;
    }
    return true;
}

static void workspace_key_buf(const NiriWorkspace *ws, char *buf, size_t n) {
    if (ws->name && ws->name[0]) {
        snprintf(buf, n, "%s", ws->name);
    } else {
        snprintf(buf, n, "%d", ws->idx);
    }
}

static int find_override_in_array(const GPtrArray *arr, const NiriWorkspace *ws) {
    if (!arr || !ws) return -1;
    char idx_str[32];
    snprintf(idx_str, sizeof(idx_str), "%d", ws->idx);
    if (ws->name && ws->name[0]) {
        for (guint i = 0; i < arr->len; i++) {
            WsLimitOverride *ov = (WsLimitOverride *)g_ptr_array_index(arr, i);
            if (g_ascii_strcasecmp(ov->key, ws->name) == 0) return ov->max_icons;
        }
    }
    for (guint i = 0; i < arr->len; i++) {
        WsLimitOverride *ov = (WsLimitOverride *)g_ptr_array_index(arr, i);
        if (strcmp(ov->key, idx_str) == 0) return ov->max_icons;
    }
    return -1;
}

static int get_workspace_max_icons(const WsApp *app, const NiriWorkspace *ws) {
    int v = find_override_in_array(app->runtime_limits, ws);
    if (v >= 0) return v;
    v = find_override_in_array(app->cfg.overrides, ws);
    if (v >= 0) return v;
    return app->cfg.max_icons;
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

static void set_visible_marker(WsApp *app, bool visible) {
    if (visible) {
        write_pid_file(app->visible_file);
    } else {
        unlink(app->visible_file);
    }
}

static bool is_autohide_enabled(WsApp *app) {
    FILE *fp = fopen(app->autohide_file, "r");
    if (!fp) return false;
    char buf[16] = {0};
    bool enabled = (fgets(buf, sizeof(buf), fp) != NULL && buf[0] == '1');
    fclose(fp);
    return enabled;
}

static void compute_proxy_socket_path(char *buf, size_t n) {
    const char *xdg_rt = getenv("XDG_RUNTIME_DIR");
    if (xdg_rt && xdg_rt[0]) {
        snprintf(buf, n, "%s/waybar-niri-proxy.sock", xdg_rt);
    } else {
        snprintf(buf, n, "/tmp/waybar-niri-proxy-%lu.sock", (unsigned long)getuid());
    }
}

static void detect_real_niri_socket(WsApp *app) {
    const char *env_sock = getenv("NIRI_SOCKET");
    if (env_sock && env_sock[0] && strcmp(env_sock, app->proxy_sock_path) != 0) {
        snprintf(app->real_niri_sock, sizeof(app->real_niri_sock), "%s", env_sock);
        return;
    }

    /* Fallback: scan $XDG_RUNTIME_DIR for niri.*.sock */
    const char *xdg_rt = getenv("XDG_RUNTIME_DIR");
    if (xdg_rt && xdg_rt[0]) {
        GDir *dir = g_dir_open(xdg_rt, 0, NULL);
        if (dir) {
            const char *ent = NULL;
            while ((ent = g_dir_read_name(dir)) != NULL) {
                if (g_str_has_prefix(ent, "niri.") && g_str_has_suffix(ent, ".sock")) {
                    snprintf(app->real_niri_sock, sizeof(app->real_niri_sock), "%s/%s", xdg_rt, ent);
                    break;
                }
            }
            g_dir_close(dir);
        }
    }
}

static void init_paths(WsApp *app) {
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

    snprintf(app->conf_path, sizeof(app->conf_path), "%s/workspaces/workspaces-panel.conf", app->config_dir);
    snprintf(app->limits_path, sizeof(app->limits_path), "%s/workspaces-limits.conf", app->state_dir);
    snprintf(app->pid_file, sizeof(app->pid_file), "%s/workspaces-panel.pid", app->state_dir);
    snprintf(app->visible_file, sizeof(app->visible_file), "%s/workspaces-panel.visible", app->state_dir);
    snprintf(app->autohide_file, sizeof(app->autohide_file), "%s/autohide-enabled", app->state_dir);
    snprintf(app->theme_css_path, sizeof(app->theme_css_path), "%s/theme.css", app->state_dir);
    snprintf(app->panel_css_path, sizeof(app->panel_css_path), "%s/workspaces/workspaces-panel.css", app->config_dir);
    compute_proxy_socket_path(app->proxy_sock_path, sizeof(app->proxy_sock_path));
    detect_real_niri_socket(app);

    load_config_file(app->conf_path, &app->cfg);
    load_runtime_limits(app);
}

/* ===================== Forward Declarations ===================== */

static void emit_status_changed(WsApp *app);
static void broadcast_filtered_windows(WsApp *app);
static void rebuild_popup(WsApp *app);
static void hide_popup(WsApp *app);
static void cancel_drag(WsApp *app);

/* ===================== Workspace / Window Lookup & Visibility ===================== */

static NiriWorkspace *find_workspace_by_id(const WsApp *app, uint64_t id) {
    if (!app->workspaces) return NULL;
    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        if (ws->id == id) return ws;
    }
    return NULL;
}

static NiriWindow *find_window_by_id(const WsApp *app, uint64_t id) {
    if (!app->windows) return NULL;
    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        if (w->id == id) return w;
    }
    return NULL;
}

static const char *window_display_title(const NiriWindow *w) {
    if (w->title && w->title[0]) return w->title;
    if (w->app_id && w->app_id[0]) return w->app_id;
    return "Window";
}

static int cmp_win_layout(const void *a, const void *b) {
    const NiriWindow *wa = *(const NiriWindow *const *)a;
    const NiriWindow *wb = *(const NiriWindow *const *)b;
    if (wa->has_scrolling_pos != wb->has_scrolling_pos) {
        return wa->has_scrolling_pos ? -1 : 1;
    }
    if (wa->col != wb->col) return wa->col - wb->col;
    if (wa->tile != wb->tile) return wa->tile - wb->tile;
    if (wa->id < wb->id) return -1;
    if (wa->id > wb->id) return 1;
    return 0;
}

static int cmp_win_pinned(const void *a, const void *b) {
    const NiriWindow *wa = *(const NiriWindow *const *)a;
    const NiriWindow *wb = *(const NiriWindow *const *)b;
    if (wa->manual_order != wb->manual_order) return wa->manual_order - wb->manual_order;
    return cmp_win_layout(a, b);
}

static int cmp_ws_order(const void *a, const void *b) {
    const NiriWorkspace *wa = *(const NiriWorkspace *const *)a;
    const NiriWorkspace *wb = *(const NiriWorkspace *const *)b;
    const char *oa = wa->output ? wa->output : "";
    const char *ob = wb->output ? wb->output : "";
    int oc = strcmp(oa, ob);
    if (oc != 0) return oc;
    if (wa->idx != wb->idx) return wa->idx - wb->idx;
    if (wa->id < wb->id) return -1;
    if (wa->id > wb->id) return 1;
    return 0;
}

static void recompute_workspace_visibility(WsApp *app, const NiriWorkspace *ws) {
    int limit = get_workspace_max_icons(app, ws);
    if (limit < 0) limit = 0;

    GPtrArray *pinned = g_ptr_array_new();
    GPtrArray *auto_w = g_ptr_array_new();
    GPtrArray *hidden = g_ptr_array_new();

    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        if (!w->has_workspace || w->workspace_id != ws->id) continue;
        w->in_bar = false;
        w->bar_slot = -1;
        if (w->manual_state > 0) {
            g_ptr_array_add(pinned, w);
        } else if (w->manual_state < 0) {
            g_ptr_array_add(hidden, w);
        } else {
            g_ptr_array_add(auto_w, w);
        }
    }

    if (pinned->len > 1) qsort(pinned->pdata, pinned->len, sizeof(NiriWindow *), cmp_win_pinned);
    if (auto_w->len > 1) qsort(auto_w->pdata, auto_w->len, sizeof(NiriWindow *), cmp_win_layout);

    int slot = 0;
    for (guint i = 0; i < pinned->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(pinned, i);
        if (slot < limit) {
            w->in_bar = true;
            w->bar_slot = slot;
            w->manual_order = slot;
            slot++;
        } else {
            w->manual_state = 0;
        }
    }
    for (guint i = 0; i < auto_w->len && slot < limit; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(auto_w, i);
        w->in_bar = true;
        w->bar_slot = slot++;
    }

    g_ptr_array_unref(pinned);
    g_ptr_array_unref(auto_w);
    g_ptr_array_unref(hidden);
}

static void recompute_all_visibility(WsApp *app) {
    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        w->in_bar = false;
        w->bar_slot = -1;
    }
    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        recompute_workspace_visibility(app, ws);
    }
}

static int count_ws_windows(const WsApp *app, uint64_t ws_id, int *out_in_bar, int *out_hidden) {
    int tot = 0, bar = 0, hid = 0;
    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        if (w->has_workspace && w->workspace_id == ws_id) {
            tot++;
            if (w->in_bar) bar++;
            else hid++;
        }
    }
    if (out_in_bar) *out_in_bar = bar;
    if (out_hidden) *out_hidden = hid;
    return tot;
}

static int count_total_overflow(const WsApp *app, int *out_total_windows) {
    int tot = 0, ov = 0;
    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        if (!w->has_workspace) continue;
        tot++;
        if (!w->in_bar) ov++;
    }
    if (out_total_windows) *out_total_windows = tot;
    return ov;
}

static GPtrArray *get_ws_bar_windows(const WsApp *app, uint64_t ws_id) {
    GPtrArray *res = g_ptr_array_new();
    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        if (w->has_workspace && w->workspace_id == ws_id && w->in_bar) {
            g_ptr_array_add(res, w);
        }
    }
    /* Sort by bar_slot */
    for (guint i = 1; i < res->len; i++) {
        NiriWindow *key = (NiriWindow *)g_ptr_array_index(res, i);
        gint j = (gint)i - 1;
        while (j >= 0 && ((NiriWindow *)g_ptr_array_index(res, (guint)j))->bar_slot > key->bar_slot) {
            res->pdata[j + 1] = res->pdata[j];
            j--;
        }
        res->pdata[j + 1] = key;
    }
    return res;
}

static GPtrArray *get_ws_hidden_windows(const WsApp *app, uint64_t ws_id) {
    GPtrArray *res = g_ptr_array_new();
    for (guint i = 0; i < app->windows->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
        if (w->has_workspace && w->workspace_id == ws_id && !w->in_bar) {
            g_ptr_array_add(res, w);
        }
    }
    if (res->len > 1) qsort(res->pdata, res->len, sizeof(NiriWindow *), cmp_win_layout);
    return res;
}

static void pin_window_at_slot(WsApp *app, NiriWindow *target, int slot, bool notify) {
    if (!app || !target || !target->has_workspace) return;
    NiriWorkspace *ws = find_workspace_by_id(app, target->workspace_id);
    if (!ws) return;

    int limit = get_workspace_max_icons(app, ws);
    if (limit <= 0) {
        char key[128];
        workspace_key_buf(ws, key, sizeof(key));
        set_override_in_array(app->runtime_limits, key, 1);
        save_runtime_limits(app);
        limit = 1;
    }

    GPtrArray *cur_bar = get_ws_bar_windows(app, ws->id);
    GPtrArray *ordered = g_ptr_array_new();
    for (guint i = 0; i < cur_bar->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(cur_bar, i);
        if (w != target) g_ptr_array_add(ordered, w);
    }
    g_ptr_array_unref(cur_bar);

    if (slot < 0) slot = 0;
    if (slot > (int)ordered->len) slot = (int)ordered->len;
    g_ptr_array_insert(ordered, slot, target);

    /* Keep first `limit` pinned in exact drag order; push overflow tail back to auto/hidden */
    for (guint i = 0; i < ordered->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(ordered, i);
        if ((int)i < limit) {
            w->manual_state = 1;
            w->manual_order = (int)i;
        } else {
            w->manual_state = 0;
            w->manual_order = 0;
        }
    }
    g_ptr_array_unref(ordered);

    recompute_workspace_visibility(app, ws);
    if (notify) {
        broadcast_filtered_windows(app);
        emit_status_changed(app);
        if (app->is_visible && !app->press_pending && !app->drag_active) {
            rebuild_popup(app);
        }
    }
}

static void hide_window_from_bar(WsApp *app, NiriWindow *target, bool notify) {
    if (!app || !target || !target->has_workspace) return;
    NiriWorkspace *ws = find_workspace_by_id(app, target->workspace_id);
    if (!ws) return;

    /* Freeze remaining bar windows' order while hiding `target` */
    GPtrArray *cur_bar = get_ws_bar_windows(app, ws->id);
    int ord = 0;
    for (guint i = 0; i < cur_bar->len; i++) {
        NiriWindow *w = (NiriWindow *)g_ptr_array_index(cur_bar, i);
        if (w == target) continue;
        w->manual_state = 1;
        w->manual_order = ord++;
    }
    g_ptr_array_unref(cur_bar);

    target->manual_state = -1;
    target->manual_order = 0;

    recompute_workspace_visibility(app, ws);
    if (notify) {
        broadcast_filtered_windows(app);
        emit_status_changed(app);
        if (app->is_visible && !app->press_pending && !app->drag_active) {
            rebuild_popup(app);
        }
    }
}

static void adjust_workspace_limit(WsApp *app, NiriWorkspace *ws, int delta) {
    if (!app || !ws) return;
    int cur = get_workspace_max_icons(app, ws);
    int next = cur + delta;
    if (next < 0) next = 0;
    if (next > 32) next = 32;
    if (next == cur) return;

    char key[128];
    workspace_key_buf(ws, key, sizeof(key));
    set_override_in_array(app->runtime_limits, key, next);
    save_runtime_limits(app);

    recompute_workspace_visibility(app, ws);
    broadcast_filtered_windows(app);
    emit_status_changed(app);
    if (app->is_visible) {
        rebuild_popup(app);
    }
}

/* ===================== Filtered WindowsChanged JSON Builder ===================== */

static char *build_filtered_windows_event_json(const WsApp *app) {
    GString *js = g_string_new("{\"WindowsChanged\":{\"windows\":[");
    bool first = true;

    for (guint wi = 0; wi < app->workspaces->len; wi++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, wi);
        GPtrArray *bar_wins = get_ws_bar_windows(app, ws->id);
        for (guint i = 0; i < bar_wins->len; i++) {
            NiriWindow *w = (NiriWindow *)g_ptr_array_index(bar_wins, i);
            if (!first) g_string_append_c(js, ',');
            first = false;

            g_string_append_printf(js, "{\"id\":%" PRIu64 ",\"title\":", w->id);
            if (w->title) {
                g_string_append_c(js, '"');
                append_json_escaped(js, w->title);
                g_string_append_c(js, '"');
            } else {
                g_string_append(js, "null");
            }
            g_string_append(js, ",\"app_id\":");
            if (w->app_id) {
                g_string_append_c(js, '"');
                append_json_escaped(js, w->app_id);
                g_string_append_c(js, '"');
            } else {
                g_string_append(js, "null");
            }
            if (w->has_pid) {
                g_string_append_printf(js, ",\"pid\":%" PRId64, w->pid);
            } else {
                g_string_append(js, ",\"pid\":null");
            }
            g_string_append_printf(
                js,
                ",\"workspace_id\":%" PRIu64
                ",\"is_focused\":%s,\"is_floating\":%s,\"is_urgent\":%s"
                ",\"layout\":{\"pos_in_scrolling_layout\":[%d,1]}}",
                w->workspace_id,
                w->is_focused ? "true" : "false",
                w->is_floating ? "true" : "false",
                w->is_urgent ? "true" : "false",
                (int)(i + 1)
            );
        }
        g_ptr_array_unref(bar_wins);
    }

    g_string_append(js, "]}}\n");
    return g_string_free(js, FALSE);
}

/* ===================== Watch JSON Formatting ===================== */

static char *format_waybar_json(int overflow_count, int total_windows, bool popup_open,
                                const char *const *lines, int line_count) {
    GString *js = g_string_new("{");
    if (total_windows <= 0) {
        g_string_append(js, "\"text\":\"\",\"class\":\"empty\",\"tooltip\":\"\"}");
        return g_string_free(js, FALSE);
    }

    const char *arrow = popup_open ? "󰅃" : "󰅀";
    if (overflow_count <= 0) {
        const char *cls = popup_open ? "open" : "all-visible";
        GString *tip = g_string_new("");
        g_string_append_printf(tip, "工作区窗口管理（共 %d 个窗口，全部已显示在顶栏）\n左键点击展开面板，可调整上限与拖动排序",
                               total_windows);
        g_string_append_printf(js, "\"text\":\"%s\",\"class\":\"%s\",\"tooltip\":\"", arrow, cls);
        append_json_escaped(js, tip->str);
        g_string_append(js, "\"}");
        g_string_free(tip, TRUE);
        return g_string_free(js, FALSE);
    }

    const char *cls = popup_open ? "open" : "has-overflow";
    GString *tip = g_string_new("");
    g_string_append_printf(tip, "隐藏的工作区应用 (%d/%d)", overflow_count, total_windows);
    for (int i = 0; i < line_count; i++) {
        if (lines[i] && lines[i][0]) {
            g_string_append(tip, "\n• ");
            g_string_append(tip, lines[i]);
        }
    }
    g_string_append(tip, "\n左键点击展开面板，可自由拖动显示或隐藏");

    g_string_append_printf(js, "\"text\":\"%s +%d\",\"class\":\"%s\",\"tooltip\":\"",
                           arrow, overflow_count, cls);
    append_json_escaped(js, tip->str);
    g_string_append(js, "\"}");

    g_string_free(tip, TRUE);
    return g_string_free(js, FALSE);
}

/* ===================== Niri IPC One-Shot Action Helper ===================== */

static char *send_niri_raw_request(const char *sock_path, const char *req_line) {
    if (!sock_path || !sock_path[0] || !req_line) return NULL;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return NULL;

    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return NULL;
    }

    size_t len = strlen(req_line);
    const char *p = req_line;
    while (len > 0) {
        ssize_t w = write(fd, p, len);
        if (w <= 0) {
            close(fd);
            return NULL;
        }
        p += w;
        len -= (size_t)w;
    }
    if (req_line[strlen(req_line) - 1] != '\n') {
        if (write(fd, "\n", 1) != 1) {
            close(fd);
            return NULL;
        }
    }

    GString *reply = g_string_new("");
    char buf[4096];
    for (;;) {
        ssize_t r = read(fd, buf, sizeof(buf));
        if (r <= 0) break;
        g_string_append_len(reply, buf, r);
        if (memchr(buf, '\n', (size_t)r) != NULL) break;
    }
    close(fd);
    return g_string_free(reply, FALSE);
}

static void send_niri_focus_window(WsApp *app, uint64_t win_id) {
    char req[128];
    snprintf(req, sizeof(req), "{\"Action\":{\"FocusWindow\":{\"id\":%" PRIu64 "}}}\n", win_id);
    g_free(send_niri_raw_request(app->real_niri_sock, req));
}

static void send_niri_close_window(WsApp *app, uint64_t win_id) {
    char req[128];
    snprintf(req, sizeof(req), "{\"Action\":{\"CloseWindow\":{\"id\":%" PRIu64 "}}}\n", win_id);
    g_free(send_niri_raw_request(app->real_niri_sock, req));
}

static void send_niri_move_window_to_workspace(WsApp *app, uint64_t win_id, const NiriWorkspace *ws) {
    if (!ws) return;
    GString *req = g_string_new("");
    if (ws->name && ws->name[0]) {
        g_string_append_printf(req,
            "{\"Action\":{\"MoveWindowToWorkspace\":{\"window_id\":%" PRIu64 ",\"reference\":{\"Name\":\"",
            win_id);
        append_json_escaped(req, ws->name);
        g_string_append(req, "\"},\"focus\":false}}}\n");
    } else {
        g_string_append_printf(req,
            "{\"Action\":{\"MoveWindowToWorkspace\":{\"window_id\":%" PRIu64
            ",\"reference\":{\"Index\":%d},\"focus\":false}}}\n",
            win_id, ws->idx);
    }
    g_free(send_niri_raw_request(app->real_niri_sock, req->str));
    g_string_free(req, TRUE);
}

/* ===================== Waybar Proxy Broadcasting ===================== */

static bool write_all_nonblock(GOutputStream *out, const char *data, size_t len) {
    gsize written = 0;
    return g_output_stream_write_all(out, data, len, &written, NULL, NULL) ? true : false;
}

static void broadcast_line_to_waybar(WsApp *app, const char *line_with_nl) {
    if (!app->waybar_clients || !line_with_nl) return;
    size_t len = strlen(line_with_nl);
    for (gint i = (gint)app->waybar_clients->len - 1; i >= 0; i--) {
        WaybarClient *c = (WaybarClient *)g_ptr_array_index(app->waybar_clients, (guint)i);
        if (!write_all_nonblock(c->out, line_with_nl, len)) {
            g_ptr_array_remove_index(app->waybar_clients, (guint)i);
        }
    }
}

static void broadcast_filtered_windows(WsApp *app) {
    char *js = build_filtered_windows_event_json(app);
    broadcast_line_to_waybar(app, js);
    g_free(js);
}

/* ===================== Niri Event Parsing ===================== */

static void parse_window_object(const JsonVal *obj, NiriWindow *dst) {
    dst->id = json_as_u64(json_obj_get(obj, "id"), 0);
    const JsonVal *ws_v = json_obj_get(obj, "workspace_id");
    if (ws_v && ws_v->type != J_NULL) {
        dst->has_workspace = true;
        dst->workspace_id = json_as_u64(ws_v, 0);
    } else {
        dst->has_workspace = false;
        dst->workspace_id = 0;
    }

    g_free(dst->app_id);
    const char *aid = json_as_str(json_obj_get(obj, "app_id"), NULL);
    dst->app_id = aid ? g_strdup(aid) : NULL;

    g_free(dst->title);
    const char *tit = json_as_str(json_obj_get(obj, "title"), NULL);
    dst->title = tit ? g_strdup(tit) : NULL;

    const JsonVal *pid_v = json_obj_get(obj, "pid");
    if (pid_v && (pid_v->type == J_INT || pid_v->type == J_UINT)) {
        dst->has_pid = true;
        dst->pid = (pid_v->type == J_INT) ? pid_v->v.i : (int64_t)pid_v->v.u;
    } else {
        dst->has_pid = false;
    }

    dst->is_focused = json_as_bool(json_obj_get(obj, "is_focused"), false);
    dst->is_floating = json_as_bool(json_obj_get(obj, "is_floating"), false);
    dst->is_urgent = json_as_bool(json_obj_get(obj, "is_urgent"), false);

    const JsonVal *layout = json_obj_get(obj, "layout");
    const JsonVal *pos = json_obj_get(layout, "pos_in_scrolling_layout");
    if (pos && pos->type == J_ARRAY && pos->v.arr.len >= 2) {
        dst->has_scrolling_pos = true;
        dst->col = json_as_int(pos->v.arr.items[0], 0);
        dst->tile = json_as_int(pos->v.arr.items[1], 0);
    } else {
        dst->has_scrolling_pos = false;
        dst->col = 999999;
        dst->tile = 999999;
    }
}

static void handle_niri_event_line(WsApp *app, const char *line) {
    if (!line || !line[0]) return;
    JsonVal *root = json_parse(line);
    if (!root || root->type != J_OBJECT) {
        json_free(root);
        return;
    }

    char *line_nl = g_strdup_printf("%s\n", line);
    const JsonVal *payload = NULL;

    if ((payload = json_obj_get(root, "WorkspacesChanged")) != NULL) {
        const JsonVal *arr = json_obj_get(payload, "workspaces");
        g_ptr_array_set_size(app->workspaces, 0);
        if (arr && arr->type == J_ARRAY) {
            for (size_t i = 0; i < arr->v.arr.len; i++) {
                const JsonVal *wo = arr->v.arr.items[i];
                if (!wo || wo->type != J_OBJECT) continue;
                NiriWorkspace *ws = g_new0(NiriWorkspace, 1);
                ws->id = json_as_u64(json_obj_get(wo, "id"), 0);
                ws->idx = json_as_int(json_obj_get(wo, "idx"), (int)(i + 1));
                const char *nm = json_as_str(json_obj_get(wo, "name"), NULL);
                ws->name = nm ? g_strdup(nm) : NULL;
                const char *out = json_as_str(json_obj_get(wo, "output"), NULL);
                ws->output = out ? g_strdup(out) : NULL;
                ws->is_active = json_as_bool(json_obj_get(wo, "is_active"), false);
                ws->is_focused = json_as_bool(json_obj_get(wo, "is_focused"), false);
                ws->is_urgent = json_as_bool(json_obj_get(wo, "is_urgent"), false);
                const JsonVal *aw = json_obj_get(wo, "active_window_id");
                if (aw && aw->type != J_NULL) {
                    ws->has_active_window = true;
                    ws->active_window_id = json_as_u64(aw, 0);
                }
                g_ptr_array_add(app->workspaces, ws);
            }
            if (app->workspaces->len > 1) {
                qsort(app->workspaces->pdata, app->workspaces->len, sizeof(NiriWorkspace *), cmp_ws_order);
            }
        }
        g_free(app->last_workspaces_json);
        app->last_workspaces_json = g_strdup(line_nl);

        recompute_all_visibility(app);
        broadcast_line_to_waybar(app, line_nl);
        broadcast_filtered_windows(app);
        emit_status_changed(app);
        if (app->is_visible) {
            if (app->press_pending || app->drag_active) app->pending_rebuild = true;
            else rebuild_popup(app);
        }
    } else if ((payload = json_obj_get(root, "WorkspaceActivated")) != NULL) {
        uint64_t wid = json_as_u64(json_obj_get(payload, "id"), 0);
        bool focused = json_as_bool(json_obj_get(payload, "focused"), false);
        NiriWorkspace *act = find_workspace_by_id(app, wid);
        if (act) {
            for (guint i = 0; i < app->workspaces->len; i++) {
                NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
                if (focused) ws->is_focused = (ws->id == wid);
                if (ws->output && act->output && strcmp(ws->output, act->output) == 0) {
                    ws->is_active = (ws->id == wid);
                }
            }
        }
        broadcast_line_to_waybar(app, line_nl);
    } else if ((payload = json_obj_get(root, "WorkspaceActiveWindowChanged")) != NULL) {
        uint64_t wid = json_as_u64(json_obj_get(payload, "workspace_id"), 0);
        NiriWorkspace *ws = find_workspace_by_id(app, wid);
        if (ws) {
            const JsonVal *aw = json_obj_get(payload, "active_window_id");
            if (aw && aw->type != J_NULL) {
                ws->has_active_window = true;
                ws->active_window_id = json_as_u64(aw, 0);
            } else {
                ws->has_active_window = false;
                ws->active_window_id = 0;
            }
        }
        broadcast_line_to_waybar(app, line_nl);
    } else if ((payload = json_obj_get(root, "WorkspaceUrgencyChanged")) != NULL) {
        uint64_t wid = json_as_u64(json_obj_get(payload, "id"), 0);
        NiriWorkspace *ws = find_workspace_by_id(app, wid);
        if (ws) ws->is_urgent = json_as_bool(json_obj_get(payload, "urgent"), false);
        broadcast_line_to_waybar(app, line_nl);
    } else if ((payload = json_obj_get(root, "WindowsChanged")) != NULL) {
        const JsonVal *arr = json_obj_get(payload, "windows");
        GPtrArray *next_wins = g_ptr_array_new_with_free_func(win_free);
        if (arr && arr->type == J_ARRAY) {
            for (size_t i = 0; i < arr->v.arr.len; i++) {
                const JsonVal *wo = arr->v.arr.items[i];
                if (!wo || wo->type != J_OBJECT) continue;
                NiriWindow *nw = g_new0(NiriWindow, 1);
                parse_window_object(wo, nw);
                NiriWindow *old = find_window_by_id(app, nw->id);
                if (old && old->has_workspace == nw->has_workspace && old->workspace_id == nw->workspace_id) {
                    nw->manual_state = old->manual_state;
                    nw->manual_order = old->manual_order;
                }
                g_ptr_array_add(next_wins, nw);
            }
        }
        g_ptr_array_unref(app->windows);
        app->windows = next_wins;

        recompute_all_visibility(app);
        broadcast_filtered_windows(app);
        emit_status_changed(app);
        if (app->is_visible) {
            if (app->press_pending || app->drag_active) app->pending_rebuild = true;
            else rebuild_popup(app);
        }
    } else if ((payload = json_obj_get(root, "WindowOpenedOrChanged")) != NULL) {
        const JsonVal *wo = json_obj_get(payload, "window");
        if (wo && wo->type == J_OBJECT) {
            uint64_t wid = json_as_u64(json_obj_get(wo, "id"), 0);
            NiriWindow *existing = find_window_by_id(app, wid);
            if (existing) {
                uint64_t prev_ws = existing->workspace_id;
                bool prev_has_ws = existing->has_workspace;
                parse_window_object(wo, existing);
                if (prev_has_ws != existing->has_workspace || prev_ws != existing->workspace_id) {
                    existing->manual_state = 0;
                    existing->manual_order = 0;
                }
            } else {
                NiriWindow *nw = g_new0(NiriWindow, 1);
                parse_window_object(wo, nw);
                g_ptr_array_add(app->windows, nw);
            }
            if (json_as_bool(json_obj_get(wo, "is_focused"), false)) {
                for (guint i = 0; i < app->windows->len; i++) {
                    NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
                    w->is_focused = (w->id == wid);
                }
            }
            recompute_all_visibility(app);
            broadcast_filtered_windows(app);
            emit_status_changed(app);
            if (app->is_visible) {
                if (app->press_pending || app->drag_active) app->pending_rebuild = true;
                else rebuild_popup(app);
            }
        }
    } else if ((payload = json_obj_get(root, "WindowClosed")) != NULL) {
        uint64_t wid = json_as_u64(json_obj_get(payload, "id"), 0);
        for (gint i = (gint)app->windows->len - 1; i >= 0; i--) {
            NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, (guint)i);
            if (w->id == wid) {
                if ((app->press_pending || app->drag_active) && app->drag_win_id == wid) {
                    cancel_drag(app);
                }
                g_ptr_array_remove_index(app->windows, (guint)i);
                break;
            }
        }
        recompute_all_visibility(app);
        broadcast_filtered_windows(app);
        emit_status_changed(app);
        if (app->is_visible) {
            if (app->press_pending || app->drag_active) app->pending_rebuild = true;
            else rebuild_popup(app);
        }
    } else if ((payload = json_obj_get(root, "WindowFocusChanged")) != NULL) {
        const JsonVal *idv = json_obj_get(payload, "id");
        bool has_focus = (idv && idv->type != J_NULL);
        uint64_t fid = has_focus ? json_as_u64(idv, 0) : 0;
        bool visible_focus = false;
        for (guint i = 0; i < app->windows->len; i++) {
            NiriWindow *w = (NiriWindow *)g_ptr_array_index(app->windows, i);
            w->is_focused = (has_focus && w->id == fid);
            if (w->is_focused && w->in_bar) visible_focus = true;
        }
        if (visible_focus) {
            broadcast_line_to_waybar(app, line_nl);
        } else {
            broadcast_line_to_waybar(app, "{\"WindowFocusChanged\":{\"id\":null}}\n");
        }
        if (app->is_visible && !app->press_pending && !app->drag_active) {
            rebuild_popup(app);
        }
    } else if ((payload = json_obj_get(root, "WindowLayoutsChanged")) != NULL) {
        const JsonVal *changes = json_obj_get(payload, "changes");
        if (changes && changes->type == J_ARRAY) {
            for (size_t i = 0; i < changes->v.arr.len; i++) {
                const JsonVal *pair = changes->v.arr.items[i];
                if (!pair || pair->type != J_ARRAY || pair->v.arr.len < 2) continue;
                uint64_t wid = json_as_u64(pair->v.arr.items[0], 0);
                NiriWindow *w = find_window_by_id(app, wid);
                if (!w) continue;
                const JsonVal *pos = json_obj_get(pair->v.arr.items[1], "pos_in_scrolling_layout");
                if (pos && pos->type == J_ARRAY && pos->v.arr.len >= 2) {
                    w->has_scrolling_pos = true;
                    w->col = json_as_int(pos->v.arr.items[0], 0);
                    w->tile = json_as_int(pos->v.arr.items[1], 0);
                }
            }
            recompute_all_visibility(app);
            broadcast_filtered_windows(app);
            emit_status_changed(app);
            if (app->is_visible) {
                if (app->press_pending || app->drag_active) app->pending_rebuild = true;
                else rebuild_popup(app);
            }
        }
    } else if (json_obj_get(root, "KeyboardLayoutsChanged") != NULL) {
        g_free(app->last_kbd_json);
        app->last_kbd_json = g_strdup(line_nl);
        broadcast_line_to_waybar(app, line_nl);
    } else if (json_obj_get(root, "KeyboardLayoutSwitched") != NULL) {
        broadcast_line_to_waybar(app, line_nl);
    }

    g_free(line_nl);
    json_free(root);
}

/* ===================== Upstream Niri EventStream Connection ===================== */

static gboolean connect_upstream_cb(gpointer user_data);

static void on_upstream_line_read(GObject *src, GAsyncResult *res, gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    GError *err = NULL;
    gsize len = 0;
    char *line = g_data_input_stream_read_line_finish_utf8(G_DATA_INPUT_STREAM(src), res, &len, &err);
    if (!line) {
        if (err) g_error_free(err);
        if (app->upstream_in) {
            g_object_unref(app->upstream_in);
            app->upstream_in = NULL;
        }
        if (app->upstream_conn) {
            g_object_unref(app->upstream_conn);
            app->upstream_conn = NULL;
        }
        if (app->reconnect_timer == 0) {
            app->reconnect_timer = g_timeout_add(1000, connect_upstream_cb, app);
        }
        return;
    }

    handle_niri_event_line(app, line);
    g_free(line);

    if (app->upstream_in) {
        g_data_input_stream_read_line_async(
            app->upstream_in, G_PRIORITY_DEFAULT, NULL, on_upstream_line_read, app
        );
    }
}

static bool connect_upstream_niri(WsApp *app) {
    if (!app->real_niri_sock[0]) detect_real_niri_socket(app);
    if (!app->real_niri_sock[0]) return false;

    GSocketClient *client = g_socket_client_new();
    GSocketAddress *addr = g_unix_socket_address_new(app->real_niri_sock);
    GError *err = NULL;
    GSocketConnection *conn = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, &err);
    g_object_unref(addr);
    g_object_unref(client);

    if (!conn) {
        if (err) g_error_free(err);
        return false;
    }

    GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
    const char *req = "\"EventStream\"\n";
    if (!write_all_nonblock(out, req, strlen(req))) {
        g_object_unref(conn);
        return false;
    }

    app->upstream_conn = conn;
    app->upstream_in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(conn)));
    g_data_input_stream_set_newline_type(app->upstream_in, G_DATA_STREAM_NEWLINE_TYPE_LF);

    g_data_input_stream_read_line_async(
        app->upstream_in, G_PRIORITY_DEFAULT, NULL, on_upstream_line_read, app
    );
    return true;
}

static gboolean connect_upstream_cb(gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    if (connect_upstream_niri(app)) {
        app->reconnect_timer = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

/* ===================== Proxy Listener (SO_PEERCRED Waybar Detection) ===================== */

static bool is_waybar_peer(GSocketConnection *conn) {
    GSocket *sock = g_socket_connection_get_socket(conn);
    if (!sock) return false;
    int fd = g_socket_get_fd(sock);
    struct ucred cred;
    socklen_t clen = sizeof(cred);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &clen) != 0 || cred.pid <= 0) {
        return false;
    }
    char path[64], comm[64] = {0};
    snprintf(path, sizeof(path), "/proc/%ld/comm", (long)cred.pid);
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    bool ok = (fgets(comm, sizeof(comm), fp) != NULL);
    fclose(fp);
    if (!ok) return false;
    trim_inplace(comm);
    return (strcmp(comm, "waybar") == 0 || strcmp(comm, ".waybar-wrapped") == 0);
}

typedef struct {
    WsApp *app;
    GSocketConnection *conn;
    GDataInputStream *in;
    bool is_waybar;
} ProxyClientCtx;

static void proxy_client_ctx_free(ProxyClientCtx *ctx) {
    if (!ctx) return;
    if (ctx->in) g_object_unref(ctx->in);
    if (ctx->conn) g_object_unref(ctx->conn);
    g_free(ctx);
}

static void on_proxy_client_line(GObject *src, GAsyncResult *res, gpointer user_data) {
    ProxyClientCtx *ctx = (ProxyClientCtx *)user_data;
    WsApp *app = ctx->app;
    GError *err = NULL;
    gsize len = 0;
    char *line = g_data_input_stream_read_line_finish_utf8(G_DATA_INPUT_STREAM(src), res, &len, &err);
    if (!line) {
        if (err) g_error_free(err);
        proxy_client_ctx_free(ctx);
        return;
    }

    char *trimmed = g_strdup(line);
    trim_inplace(trimmed);

    if (ctx->is_waybar && strcmp(trimmed, "\"EventStream\"") == 0) {
        GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(ctx->conn));
        const char *ok_resp = "{\"Ok\":\"Handled\"}\n";
        if (write_all_nonblock(out, ok_resp, strlen(ok_resp))) {
            if (app->last_workspaces_json) {
                write_all_nonblock(out, app->last_workspaces_json, strlen(app->last_workspaces_json));
            }
            char *wins_js = build_filtered_windows_event_json(app);
            write_all_nonblock(out, wins_js, strlen(wins_js));
            g_free(wins_js);
            if (app->last_kbd_json) {
                write_all_nonblock(out, app->last_kbd_json, strlen(app->last_kbd_json));
            }

            WaybarClient *wc = g_new0(WaybarClient, 1);
            wc->conn = g_object_ref(ctx->conn);
            wc->out = out;
            g_ptr_array_add(app->waybar_clients, wc);
        }
        g_free(trimmed);
        g_free(line);
        proxy_client_ctx_free(ctx);
        return;
    }

    /* Forward all non-EventStream requests (actions, queries, non-Waybar clients) transparently */
    char *reply = send_niri_raw_request(app->real_niri_sock, line);
    if (reply) {
        GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(ctx->conn));
        write_all_nonblock(out, reply, strlen(reply));
        g_free(reply);
    }

    g_free(trimmed);
    g_free(line);

    /* Continue serving subsequent requests on the same connection if client keeps it open */
    g_data_input_stream_read_line_async(
        ctx->in, G_PRIORITY_DEFAULT, NULL, on_proxy_client_line, ctx
    );
}

static gboolean on_proxy_incoming(GSocketService *service, GSocketConnection *conn,
                                  GObject *source_object, gpointer user_data) {
    (void)service;
    (void)source_object;
    WsApp *app = (WsApp *)user_data;

    ProxyClientCtx *ctx = g_new0(ProxyClientCtx, 1);
    ctx->app = app;
    ctx->conn = g_object_ref(conn);
    ctx->is_waybar = is_waybar_peer(conn);
    ctx->in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(conn)));
    g_data_input_stream_set_newline_type(ctx->in, G_DATA_STREAM_NEWLINE_TYPE_LF);

    g_data_input_stream_read_line_async(
        ctx->in, G_PRIORITY_DEFAULT, NULL, on_proxy_client_line, ctx
    );
    return TRUE;
}

static bool start_proxy_listener(WsApp *app) {
    unlink(app->proxy_sock_path);
    app->proxy_service = g_socket_service_new();
    GSocketAddress *addr = g_unix_socket_address_new(app->proxy_sock_path);
    GError *err = NULL;
    bool ok = g_socket_listener_add_address(
        G_SOCKET_LISTENER(app->proxy_service),
        addr, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT,
        NULL, NULL, &err
    );
    g_object_unref(addr);
    if (!ok) {
        fprintf(stderr, "waybar-workspaces-panel: bind %s failed: %s\n",
                app->proxy_sock_path, err ? err->message : "unknown");
        if (err) g_error_free(err);
        return false;
    }
    chmod(app->proxy_sock_path, 0600);
    g_signal_connect(app->proxy_service, "incoming", G_CALLBACK(on_proxy_incoming), app);
    g_socket_service_start(app->proxy_service);
    return true;
}

static bool is_waybar_running(void) {
    const char *names[] = {".waybar-wrapped", "waybar"};
    for (size_t i = 0; i < 2; i++) {
        const char *argv[] = {"pgrep", "-x", names[i], NULL};
        gint st = 1;
        if (g_spawn_sync(NULL, (gchar **)argv, NULL,
                         G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                         NULL, NULL, NULL, NULL, &st, NULL) && st == 0) {
            return true;
        }
    }
    return false;
}

static gboolean maybe_reload_waybar_for_proxy(gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    app->takeover_timer = 0;
    if (app->waybar_clients->len == 0 && is_waybar_running()) {
        char script[600];
        snprintf(script, sizeof(script), "%s/scripts/autohide.sh", app->config_dir);
        if (access(script, X_OK) == 0) {
            const char *argv[] = {"bash", script, "--reload", NULL};
            g_spawn_async(NULL, (gchar **)argv, NULL,
                          G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                          NULL, NULL, NULL, NULL);
        }
    }
    return G_SOURCE_REMOVE;
}

/* ===================== Desktop App Icon Resolution ===================== */

static GdkPixbuf *resolve_app_icon_uncached(const char *app_id) {
    if (!app_id || !app_id[0]) return NULL;
    GtkIconTheme *theme = gtk_icon_theme_get_default();
    if (!theme) return NULL;

    /* 1. Direct desktop file lookup: <app_id>.desktop & lowercased */
    char *lower = g_ascii_strdown(app_id, -1);
    const char *cands[2] = {app_id, lower};
    for (int i = 0; i < 2; i++) {
        char *df = g_strdup_printf("%s.desktop", cands[i]);
        GDesktopAppInfo *info = g_desktop_app_info_new(df);
        g_free(df);
        if (info) {
            GIcon *gicon = g_app_info_get_icon(G_APP_INFO(info));
            if (gicon) {
                GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(
                    theme, gicon, ICON_PX, GTK_ICON_LOOKUP_FORCE_SIZE | GTK_ICON_LOOKUP_USE_BUILTIN
                );
                if (ii) {
                    GdkPixbuf *pb = gtk_icon_info_load_icon(ii, NULL);
                    g_object_unref(ii);
                    if (pb) {
                        g_object_unref(info);
                        g_free(lower);
                        return pb;
                    }
                }
            }
            g_object_unref(info);
        }
    }

    /* 2. Direct icon theme lookup by app_id */
    for (int i = 0; i < 2; i++) {
        GdkPixbuf *pb = gtk_icon_theme_load_icon(
            theme, cands[i], ICON_PX,
            GTK_ICON_LOOKUP_FORCE_SIZE | GTK_ICON_LOOKUP_USE_BUILTIN, NULL
        );
        if (pb) {
            g_free(lower);
            return pb;
        }
    }

    /* 3. Scan installed desktop entries matching StartupWMClass or desktop ID suffix */
    GList *all = g_app_info_get_all();
    GdkPixbuf *found = NULL;
    for (GList *l = all; l != NULL && !found; l = l->next) {
        if (!G_IS_DESKTOP_APP_INFO(l->data)) continue;
        GDesktopAppInfo *di = G_DESKTOP_APP_INFO(l->data);
        const char *wm = g_desktop_app_info_get_startup_wm_class(di);
        const char *did = g_app_info_get_id(G_APP_INFO(di));
        bool match = false;
        if (wm && g_ascii_strcasecmp(wm, app_id) == 0) match = true;
        else if (did) {
            char *dot_suf = g_strdup_printf(".%s.desktop", lower);
            char *did_l = g_ascii_strdown(did, -1);
            if (g_str_has_suffix(did_l, dot_suf)) match = true;
            g_free(did_l);
            g_free(dot_suf);
        }
        if (match) {
            GIcon *gicon = g_app_info_get_icon(G_APP_INFO(di));
            if (gicon) {
                GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(
                    theme, gicon, ICON_PX, GTK_ICON_LOOKUP_FORCE_SIZE | GTK_ICON_LOOKUP_USE_BUILTIN
                );
                if (ii) {
                    found = gtk_icon_info_load_icon(ii, NULL);
                    g_object_unref(ii);
                }
            }
        }
    }
    g_list_free_full(all, g_object_unref);
    g_free(lower);
    return found;
}

static GtkWidget *make_window_icon_widget(WsApp *app, const NiriWindow *w) {
    GdkPixbuf *pb = NULL;
    if (w->app_id && w->app_id[0]) {
        if (app->icon_cache && g_hash_table_contains(app->icon_cache, w->app_id)) {
            pb = (GdkPixbuf *)g_hash_table_lookup(app->icon_cache, w->app_id);
        } else {
            pb = resolve_app_icon_uncached(w->app_id);
            if (app->icon_cache) {
                g_hash_table_insert(app->icon_cache, g_strdup(w->app_id), pb);
            }
        }
    }
    if (pb) {
        GtkWidget *img = gtk_image_new_from_pixbuf(pb);
        gtk_style_context_add_class(gtk_widget_get_style_context(img), "ws-row-icon");
        return img;
    }
    GtkWidget *lbl = gtk_label_new("󰣆");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "ws-row-fallback-icon");
    return lbl;
}

/* ===================== CSS & Popup Margins ===================== */

static void reload_css_if_needed(WsApp *app, bool force) {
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

static void apply_popup_margins(WsApp *app) {
    int top_margin = app->cfg.gap_px;
    if (is_autohide_enabled(app)) {
        top_margin += app->cfg.bar_height_px;
    }
    gtk_layer_set_margin(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_TOP, top_margin);

    int l_margin = app->cfg.left_margin_px;
    if (l_margin < 8) l_margin = 8;
    gtk_layer_set_margin(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_LEFT, l_margin);
}

/* ===================== Drag-and-Drop Helpers (Wayland-Safe) ===================== */

static void set_popup_cursor(WsApp *app, const char *cursor_name) {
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

static void update_drag_hint_label(WsApp *app, const char *text, bool active) {
    if (!app->hdr_hint_lbl) return;
    gtk_label_set_text(GTK_LABEL(app->hdr_hint_lbl), text ? text : "拖动调整顶栏显示与顺序");
    GtkStyleContext *sc = gtk_widget_get_style_context(app->hdr_hint_lbl);
    if (active) gtk_style_context_add_class(sc, "active");
    else gtk_style_context_remove_class(sc, "active");
}

static void clear_drop_highlights(WsApp *app) {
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

static void cancel_drag(WsApp *app) {
    bool was_active = app->drag_active || app->press_pending;
    app->press_pending = false;
    app->drag_active = false;
    app->drag_win_id = 0;
    app->hover_zone = DROP_ZONE_NONE;
    app->hover_pinned_idx = 0;

    if (app->drag_src_row) {
        gtk_style_context_remove_class(gtk_widget_get_style_context(app->drag_src_row), "dragging");
        app->drag_src_row = NULL;
    }
    clear_drop_highlights(app);
    update_drag_hint_label(app, "拖动调整顶栏显示与顺序", false);
    set_popup_cursor(app, NULL);

    if (was_active && app->pending_rebuild) {
        app->pending_rebuild = false;
        if (app->is_visible) rebuild_popup(app);
    }
}

static void update_drag_target(WsApp *app, GtkWidget *src_widget, double ev_x, double ev_y) {
    gint cx = 0, cy = 0;
    if (!gtk_widget_translate_coordinates(src_widget, app->card, (gint)ev_x, (gint)ev_y, &cx, &cy)) {
        return;
    }

    clear_drop_highlights(app);

    if (cy >= 0 && (cx < -160 || cx > PANEL_WIDTH_PX + 160)) {
        app->hover_zone = DROP_ZONE_NONE;
        update_drag_hint_label(app, "松开以取消拖动", true);
        return;
    }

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
        update_drag_hint_label(app, "松开以在工作区顶栏显示", true);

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

/* ===================== Row Context Menu & Click Callbacks ===================== */

typedef struct {
    WsApp *app;
    uint64_t win_id;
    uint64_t target_ws_id;
    GtkWidget *row_widget;
} WinCtx;

static void win_ctx_free(gpointer data, GClosure *closure) {
    (void)closure;
    g_free(data);
}

static gboolean destroy_menu_idle(gpointer user_data) {
    gtk_widget_destroy(GTK_WIDGET(user_data));
    return G_SOURCE_REMOVE;
}

static void on_ctx_menu_done(GtkMenuShell *shell, gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    app->submenu_open = false;
    g_idle_add(destroy_menu_idle, shell);
}

static void on_ctx_focus(GtkMenuItem *mi, gpointer user_data) {
    (void)mi;
    WinCtx *ctx = (WinCtx *)user_data;
    send_niri_focus_window(ctx->app, ctx->win_id);
    ctx->app->submenu_open = false;
    hide_popup(ctx->app);
}

static void on_ctx_toggle_pin(GtkMenuItem *mi, gpointer user_data) {
    (void)mi;
    WinCtx *ctx = (WinCtx *)user_data;
    NiriWindow *w = find_window_by_id(ctx->app, ctx->win_id);
    if (w) {
        if (w->in_bar) {
            hide_window_from_bar(ctx->app, w, true);
        } else {
            int in_bar_cnt = 0;
            count_ws_windows(ctx->app, w->workspace_id, &in_bar_cnt, NULL);
            pin_window_at_slot(ctx->app, w, in_bar_cnt, true);
        }
    }
    ctx->app->submenu_open = false;
}

static void on_ctx_move_ws(GtkMenuItem *mi, gpointer user_data) {
    (void)mi;
    WinCtx *ctx = (WinCtx *)user_data;
    NiriWorkspace *ws = find_workspace_by_id(ctx->app, ctx->target_ws_id);
    if (ws) {
        send_niri_move_window_to_workspace(ctx->app, ctx->win_id, ws);
    }
    ctx->app->submenu_open = false;
}

static void on_ctx_close(GtkMenuItem *mi, gpointer user_data) {
    (void)mi;
    WinCtx *ctx = (WinCtx *)user_data;
    send_niri_close_window(ctx->app, ctx->win_id);
    ctx->app->submenu_open = false;
}

static void open_window_context_menu(WsApp *app, NiriWindow *w, GtkWidget *anchor) {
    GtkWidget *menu = gtk_menu_new();

    GtkWidget *mi_focus = gtk_menu_item_new_with_label("聚焦此窗口");
    WinCtx *c1 = g_new0(WinCtx, 1);
    c1->app = app;
    c1->win_id = w->id;
    g_signal_connect_data(mi_focus, "activate", G_CALLBACK(on_ctx_focus), c1, win_ctx_free, 0);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_focus);

    GtkWidget *mi_pin = gtk_menu_item_new_with_label(w->in_bar ? "从顶栏隐藏" : "固定到顶栏显示");
    WinCtx *c2 = g_new0(WinCtx, 1);
    c2->app = app;
    c2->win_id = w->id;
    g_signal_connect_data(mi_pin, "activate", G_CALLBACK(on_ctx_toggle_pin), c2, win_ctx_free, 0);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_pin);

    if (app->workspaces->len > 1) {
        GtkWidget *mi_move = gtk_menu_item_new_with_label("移动到工作区");
        GtkWidget *sub = gtk_menu_new();
        for (guint i = 0; i < app->workspaces->len; i++) {
            NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
            if (w->has_workspace && ws->id == w->workspace_id) continue;
            char lbl[96];
            if (ws->name && ws->name[0]) snprintf(lbl, sizeof(lbl), "工作区 %s", ws->name);
            else snprintf(lbl, sizeof(lbl), "工作区 %d", ws->idx);
            GtkWidget *sm = gtk_menu_item_new_with_label(lbl);
            WinCtx *cm = g_new0(WinCtx, 1);
            cm->app = app;
            cm->win_id = w->id;
            cm->target_ws_id = ws->id;
            g_signal_connect_data(sm, "activate", G_CALLBACK(on_ctx_move_ws), cm, win_ctx_free, 0);
            gtk_menu_shell_append(GTK_MENU_SHELL(sub), sm);
        }
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi_move), sub);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_move);
    }

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    GtkWidget *mi_close = gtk_menu_item_new_with_label("关闭窗口");
    WinCtx *c3 = g_new0(WinCtx, 1);
    c3->app = app;
    c3->win_id = w->id;
    g_signal_connect_data(mi_close, "activate", G_CALLBACK(on_ctx_close), c3, win_ctx_free, 0);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_close);

    g_signal_connect(menu, "selection-done", G_CALLBACK(on_ctx_menu_done), app);
    gtk_widget_show_all(menu);
    app->submenu_open = true;
    if (anchor && gtk_widget_get_realized(anchor)) {
        gtk_menu_popup_at_widget(GTK_MENU(menu), anchor, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, NULL);
    } else {
        gtk_menu_popup_at_pointer(GTK_MENU(menu), NULL);
    }
}

static gboolean on_row_ev_button_press(GtkWidget *w, GdkEventButton *e, gpointer user_data) {
    WinCtx *ctx = (WinCtx *)user_data;
    WsApp *app = ctx->app;
    NiriWindow *win = find_window_by_id(app, ctx->win_id);
    if (!win) return FALSE;

    if (e->button == 3) {
        open_window_context_menu(app, win, w);
        return TRUE;
    }
    if (e->button == 2) {
        send_niri_close_window(app, win->id);
        return TRUE;
    }
    if (e->button == 1 && e->type == GDK_BUTTON_PRESS) {
        cancel_drag(app);
        app->press_pending = true;
        app->drag_active = false;
        app->drag_win_id = win->id;
        app->drag_src_row = ctx->row_widget;
        app->press_x = e->x;
        app->press_y = e->y;
        return TRUE;
    }
    return FALSE;
}

static gboolean on_row_ev_motion(GtkWidget *w, GdkEventMotion *e, gpointer user_data) {
    WinCtx *ctx = (WinCtx *)user_data;
    WsApp *app = ctx->app;

    if (!app->press_pending && !app->drag_active) return FALSE;
    if (app->drag_win_id != ctx->win_id) return FALSE;

    if (!app->drag_active) {
        double dx = e->x - app->press_x;
        double dy = e->y - app->press_y;
        if (dx * dx + dy * dy < (double)(DRAG_THRESHOLD_PX * DRAG_THRESHOLD_PX)) {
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
    (void)w;
    WinCtx *ctx = (WinCtx *)user_data;
    WsApp *app = ctx->app;

    if (e->button != 1) return FALSE;
    if (!app->press_pending && !app->drag_active) return FALSE;
    if (app->drag_win_id != ctx->win_id) return FALSE;

    bool was_drag = app->drag_active;
    DropZone zone = app->hover_zone;
    int target_idx = app->hover_pinned_idx;
    uint64_t wid = ctx->win_id;

    cancel_drag(app);

    NiriWindow *win = find_window_by_id(app, wid);
    if (!win) return TRUE;

    if (!was_drag) {
        send_niri_focus_window(app, win->id);
        hide_popup(app);
        return TRUE;
    }

    if (zone == DROP_ZONE_PINNED) {
        pin_window_at_slot(app, win, target_idx, true);
    } else if (zone == DROP_ZONE_HIDDEN) {
        hide_window_from_bar(app, win, true);
    }
    return TRUE;
}

static void on_row_pin_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WinCtx *ctx = (WinCtx *)user_data;
    NiriWindow *win = find_window_by_id(ctx->app, ctx->win_id);
    if (!win) return;
    if (win->in_bar) {
        hide_window_from_bar(ctx->app, win, true);
    } else {
        int in_bar_cnt = 0;
        count_ws_windows(ctx->app, win->workspace_id, &in_bar_cnt, NULL);
        pin_window_at_slot(ctx->app, win, in_bar_cnt, true);
    }
}

static void on_row_close_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WinCtx *ctx = (WinCtx *)user_data;
    send_niri_close_window(ctx->app, ctx->win_id);
}

static void on_tab_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WinCtx *ctx = (WinCtx *)user_data;
    ctx->app->selected_ws_id = ctx->target_ws_id;
    rebuild_popup(ctx->app);
}

static void on_limit_dec(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WsApp *app = (WsApp *)user_data;
    NiriWorkspace *ws = find_workspace_by_id(app, app->selected_ws_id);
    if (ws) adjust_workspace_limit(app, ws, -1);
}

static void on_limit_inc(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WsApp *app = (WsApp *)user_data;
    NiriWorkspace *ws = find_workspace_by_id(app, app->selected_ws_id);
    if (ws) adjust_workspace_limit(app, ws, +1);
}

/* ===================== Popup UI Builder ===================== */

static GtkWidget *build_window_row(WsApp *app, NiriWindow *w) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(row), "ws-row");
    if (w->in_bar) {
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "ws-row-pinned");
    }
    if (w->is_focused) {
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "ws-row-focused");
    }

    GtkWidget *ev = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(ev), FALSE);
    gtk_event_box_set_above_child(GTK_EVENT_BOX(ev), TRUE);
    gtk_widget_add_events(ev, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    gtk_style_context_add_class(gtk_widget_get_style_context(ev), "ws-row-main");
    gtk_widget_set_hexpand(ev, TRUE);

    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(inner), "ws-row-inner");

    GtkWidget *grip = gtk_label_new("󰇜");
    gtk_style_context_add_class(gtk_widget_get_style_context(grip), "ws-drag-grip");
    gtk_widget_set_valign(grip, GTK_ALIGN_CENTER);

    GtkWidget *icon_w = make_window_icon_widget(app, w);
    gtk_widget_set_valign(icon_w, GTK_ALIGN_CENTER);

    GtkWidget *text_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_valign(text_col, GTK_ALIGN_CENTER);

    const char *title = window_display_title(w);
    GtkWidget *title_lbl = gtk_label_new(title);
    gtk_style_context_add_class(gtk_widget_get_style_context(title_lbl), "ws-row-title");
    gtk_label_set_xalign(GTK_LABEL(title_lbl), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(title_lbl), 20);
    gtk_box_pack_start(GTK_BOX(text_col), title_lbl, FALSE, FALSE, 0);

    if (w->app_id && w->app_id[0] && strcmp(w->app_id, title) != 0) {
        GtkWidget *sub_lbl = gtk_label_new(w->app_id);
        gtk_style_context_add_class(gtk_widget_get_style_context(sub_lbl), "ws-row-sub");
        gtk_label_set_xalign(GTK_LABEL(sub_lbl), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(sub_lbl), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(sub_lbl), 24);
        gtk_box_pack_start(GTK_BOX(text_col), sub_lbl, FALSE, FALSE, 0);
    }

    gtk_box_pack_start(GTK_BOX(inner), grip, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(inner), icon_w, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(inner), text_col, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(ev), inner);

    char tip[512];
    snprintf(tip, sizeof(tip), "%s%s%s\n%s",
             title,
             (w->app_id && w->app_id[0]) ? "\n" : "",
             (w->app_id && w->app_id[0]) ? w->app_id : "",
             w->in_bar ? "拖动排序或拖至下方隐藏 / 左键聚焦 / 右键菜单"
                       : "拖动至上方在顶栏显示 / 左键聚焦 / 右键菜单");
    gtk_widget_set_tooltip_text(ev, tip);

    WinCtx *c1 = g_new0(WinCtx, 1);
    c1->app = app; c1->win_id = w->id; c1->row_widget = row;
    g_signal_connect_data(ev, "button-press-event", G_CALLBACK(on_row_ev_button_press), c1, win_ctx_free, 0);

    WinCtx *c2 = g_new0(WinCtx, 1);
    c2->app = app; c2->win_id = w->id; c2->row_widget = row;
    g_signal_connect_data(ev, "motion-notify-event", G_CALLBACK(on_row_ev_motion), c2, win_ctx_free, 0);

    WinCtx *c3 = g_new0(WinCtx, 1);
    c3->app = app; c3->win_id = w->id; c3->row_widget = row;
    g_signal_connect_data(ev, "button-release-event", G_CALLBACK(on_row_ev_button_release), c3, win_ctx_free, 0);

    gtk_box_pack_start(GTK_BOX(row), ev, TRUE, TRUE, 0);

    /* Close button */
    GtkWidget *close_btn = gtk_button_new_with_label("󰅖");
    gtk_style_context_add_class(gtk_widget_get_style_context(close_btn), "ws-row-close-btn");
    gtk_widget_set_valign(close_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(close_btn, "关闭窗口");
    WinCtx *cc = g_new0(WinCtx, 1);
    cc->app = app; cc->win_id = w->id;
    g_signal_connect_data(close_btn, "clicked", G_CALLBACK(on_row_close_clicked), cc, win_ctx_free, 0);
    gtk_box_pack_end(GTK_BOX(row), close_btn, FALSE, FALSE, 0);

    /* Pin / Hide toggle button */
    GtkWidget *pin_btn = gtk_button_new_with_label(w->in_bar ? "󰐄" : "󰐃");
    gtk_style_context_add_class(gtk_widget_get_style_context(pin_btn), "ws-row-pin-btn");
    if (w->in_bar) gtk_style_context_add_class(gtk_widget_get_style_context(pin_btn), "pinned");
    gtk_widget_set_valign(pin_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(pin_btn, w->in_bar ? "移至隐藏区域" : "显示到顶栏");
    WinCtx *cp = g_new0(WinCtx, 1);
    cp->app = app; cp->win_id = w->id;
    g_signal_connect_data(pin_btn, "clicked", G_CALLBACK(on_row_pin_clicked), cp, win_ctx_free, 0);
    gtk_box_pack_end(GTK_BOX(row), pin_btn, FALSE, FALSE, 0);

    return row;
}

static void clear_box(GtkWidget *box) {
    if (!box) return;
    GList *children = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList *l = children; l != NULL; l = l->next) {
        gtk_widget_destroy(GTK_WIDGET(l->data));
    }
    g_list_free(children);
}

static void ensure_valid_selected_workspace(WsApp *app) {
    if (app->selected_ws_id != 0) {
        NiriWorkspace *cur = find_workspace_by_id(app, app->selected_ws_id);
        if (cur && count_ws_windows(app, cur->id, NULL, NULL) > 0) return;
    }
    /* Prefer focused workspace if it has windows */
    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        if (ws->is_focused && count_ws_windows(app, ws->id, NULL, NULL) > 0) {
            app->selected_ws_id = ws->id;
            return;
        }
    }
    /* Next prefer first workspace with overflow */
    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        int hid = 0;
        count_ws_windows(app, ws->id, NULL, &hid);
        if (hid > 0) {
            app->selected_ws_id = ws->id;
            return;
        }
    }
    /* Otherwise first populated workspace */
    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        if (count_ws_windows(app, ws->id, NULL, NULL) > 0) {
            app->selected_ws_id = ws->id;
            return;
        }
    }
    app->selected_ws_id = 0;
}

static void rebuild_popup(WsApp *app) {
    if (!app->pinned_list || !app->hidden_list || !app->tabs_box) return;

    ensure_valid_selected_workspace(app);

    /* 1. Rebuild workspace selector tabs */
    clear_box(app->tabs_box);
    int populated_ws = 0;
    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        int in_bar = 0, hid = 0;
        int tot = count_ws_windows(app, ws->id, &in_bar, &hid);
        if (tot == 0) continue;
        populated_ws++;

        char key[64], lbl[96];
        workspace_key_buf(ws, key, sizeof(key));
        if (hid > 0) snprintf(lbl, sizeof(lbl), "%s +%d", key, hid);
        else snprintf(lbl, sizeof(lbl), "%s", key);

        GtkWidget *tbtn = gtk_button_new_with_label(lbl);
        gtk_style_context_add_class(gtk_widget_get_style_context(tbtn), "ws-tab-btn");
        if (ws->id == app->selected_ws_id) {
            gtk_style_context_add_class(gtk_widget_get_style_context(tbtn), "active");
        }
        if (hid > 0) {
            gtk_style_context_add_class(gtk_widget_get_style_context(tbtn), "has-overflow");
        }
        WinCtx *ct = g_new0(WinCtx, 1);
        ct->app = app;
        ct->target_ws_id = ws->id;
        g_signal_connect_data(tbtn, "clicked", G_CALLBACK(on_tab_clicked), ct, win_ctx_free, 0);
        gtk_box_pack_start(GTK_BOX(app->tabs_box), tbtn, FALSE, FALSE, 0);
    }
    gtk_widget_show_all(app->tabs_box);
    if (populated_ws <= 1) gtk_widget_hide(app->tabs_box);
    else gtk_widget_show(app->tabs_box);

    /* 2. Rebuild selected workspace's shown and hidden lists */
    clear_box(app->pinned_list);
    clear_box(app->hidden_list);

    NiriWorkspace *sel = find_workspace_by_id(app, app->selected_ws_id);
    int limit = sel ? get_workspace_max_icons(app, sel) : app->cfg.max_icons;
    int bar_cnt = 0, hid_cnt = 0;

    if (sel) {
        GPtrArray *bar_wins = get_ws_bar_windows(app, sel->id);
        for (guint i = 0; i < bar_wins->len; i++) {
            NiriWindow *w = (NiriWindow *)g_ptr_array_index(bar_wins, i);
            gtk_box_pack_start(GTK_BOX(app->pinned_list), build_window_row(app, w), FALSE, FALSE, 0);
            bar_cnt++;
        }
        g_ptr_array_unref(bar_wins);

        GPtrArray *hid_wins = get_ws_hidden_windows(app, sel->id);
        for (guint i = 0; i < hid_wins->len; i++) {
            NiriWindow *w = (NiriWindow *)g_ptr_array_index(hid_wins, i);
            gtk_box_pack_start(GTK_BOX(app->hidden_list), build_window_row(app, w), FALSE, FALSE, 0);
            hid_cnt++;
        }
        g_ptr_array_unref(hid_wins);
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "%d/%d", bar_cnt, limit);
    gtk_label_set_text(GTK_LABEL(app->pinned_count_lbl), buf);
    snprintf(buf, sizeof(buf), "上限 %d", limit);
    gtk_label_set_text(GTK_LABEL(app->limit_lbl), buf);
    snprintf(buf, sizeof(buf), "%d", hid_cnt);
    gtk_label_set_text(GTK_LABEL(app->hidden_count_lbl), buf);

    gtk_widget_show_all(app->pinned_list);
    gtk_widget_show_all(app->hidden_list);

    if (bar_cnt == 0) {
        gtk_widget_show(app->pinned_empty_lbl);
        gtk_widget_hide(app->pinned_list);
    } else {
        gtk_widget_hide(app->pinned_empty_lbl);
        gtk_widget_show(app->pinned_list);
    }

    if (hid_cnt == 0) {
        gtk_widget_show(app->hidden_empty_lbl);
        gtk_widget_hide(app->hidden_list);
    } else {
        gtk_widget_hide(app->hidden_empty_lbl);
        gtk_widget_show(app->hidden_list);
    }
}

static void show_popup(WsApp *app) {
    int tot = 0;
    count_total_overflow(app, &tot);
    if (tot == 0) return;

    reload_css_if_needed(app, false);
    apply_popup_margins(app);

    /* Reset selection to currently focused workspace if populated, else overflow workspace */
    app->selected_ws_id = 0;
    rebuild_popup(app);

    gtk_widget_show_all(app->backdrop);
    gtk_widget_show_all(app->popup);

    /* Re-apply empty/tab visibility after show_all */
    rebuild_popup(app);
    gtk_window_present(GTK_WINDOW(app->popup));

    app->is_visible = true;
    set_visible_marker(app, true);
    emit_status_changed(app);
}

static void hide_popup(WsApp *app) {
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
    WsApp *app = (WsApp *)user_data;
    if (app->submenu_open || app->press_pending || app->drag_active) return TRUE;
    hide_popup(app);
    return TRUE;
}

static gboolean on_key_press(GtkWidget *w, GdkEventKey *e, gpointer user_data) {
    (void)w;
    WsApp *app = (WsApp *)user_data;
    if (e->keyval == GDK_KEY_Escape) {
        if (app->drag_active) cancel_drag(app);
        else hide_popup(app);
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
    if (visual) gtk_widget_set_visual(win, visual);
}

static void build_ui(WsApp *app) {
    reload_css_if_needed(app, true);

    /* Full-screen click-outside backdrop */
    app->backdrop = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    prepare_rgba_window(app->backdrop);
    g_signal_connect(app->backdrop, "draw", G_CALLBACK(on_backdrop_draw), NULL);
    gtk_widget_add_events(app->backdrop, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(app->backdrop, "button-press-event", G_CALLBACK(on_backdrop_press), app);

    gtk_layer_init_for_window(GTK_WINDOW(app->backdrop));
    gtk_layer_set_namespace(GTK_WINDOW(app->backdrop), "waybar-workspaces-backdrop");
    gtk_layer_set_layer(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(app->backdrop), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->backdrop), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);

    /* Main dropdown popup (direct card child, NO GtkOverlay pass-through) */
    app->popup = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    prepare_rgba_window(app->popup);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->popup), "ws-panel-window");
    gtk_window_set_resizable(GTK_WINDOW(app->popup), FALSE);
    g_signal_connect(app->popup, "key-press-event", G_CALLBACK(on_key_press), app);

    gtk_layer_init_for_window(GTK_WINDOW(app->popup));
    gtk_layer_set_namespace(GTK_WINDOW(app->popup), "waybar-workspaces-panel");
    gtk_layer_set_layer(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(app->popup), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    gtk_layer_set_anchor(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(app->popup), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
    apply_popup_margins(app);

    app->card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->card), "ws-card");
    gtk_widget_set_size_request(app->card, PANEL_WIDTH_PX, -1);
    gtk_container_add(GTK_CONTAINER(app->popup), app->card);

    /* Header */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(hdr), "ws-header");
    GtkWidget *hdr_title = gtk_label_new("工作区窗口管理");
    gtk_style_context_add_class(gtk_widget_get_style_context(hdr_title), "ws-header-title");
    gtk_label_set_xalign(GTK_LABEL(hdr_title), 0.0f);
    app->hdr_hint_lbl = gtk_label_new("拖动调整顶栏显示与顺序");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hdr_hint_lbl), "ws-header-hint");
    gtk_box_pack_start(GTK_BOX(hdr), hdr_title, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(hdr), app->hdr_hint_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->card), hdr, FALSE, FALSE, 0);

    /* Workspace tabs strip */
    app->tabs_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->tabs_box), "ws-tabs");
    gtk_box_pack_start(GTK_BOX(app->card), app->tabs_box, FALSE, FALSE, 0);

    GtkWidget *top_sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(top_sep), "ws-sep");
    gtk_box_pack_start(GTK_BOX(app->card), top_sep, FALSE, FALSE, 0);

    /* Zone 1: Shown on Waybar */
    app->pinned_zone = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_zone), "ws-zone");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_zone), "ws-zone-pinned");

    GtkWidget *phdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(phdr), "ws-section-hdr");
    GtkWidget *ptitle = gtk_label_new("󰐃  顶栏显示");
    gtk_style_context_add_class(gtk_widget_get_style_context(ptitle), "ws-section-title");
    gtk_style_context_add_class(gtk_widget_get_style_context(ptitle), "pinned");
    gtk_label_set_xalign(GTK_LABEL(ptitle), 0.0f);

    /* Per-workspace max_icons stepper (- / 上限 N / +) */
    GtkWidget *stepper = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(stepper), "ws-stepper");
    GtkWidget *dec_btn = gtk_button_new_with_label("−");
    gtk_style_context_add_class(gtk_widget_get_style_context(dec_btn), "ws-step-btn");
    gtk_widget_set_tooltip_text(dec_btn, "减少此工作区顶栏显示上限");
    g_signal_connect(dec_btn, "clicked", G_CALLBACK(on_limit_dec), app);

    app->limit_lbl = gtk_label_new("上限 3");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->limit_lbl), "ws-limit-lbl");

    GtkWidget *inc_btn = gtk_button_new_with_label("+");
    gtk_style_context_add_class(gtk_widget_get_style_context(inc_btn), "ws-step-btn");
    gtk_widget_set_tooltip_text(inc_btn, "增加此工作区顶栏显示上限");
    g_signal_connect(inc_btn, "clicked", G_CALLBACK(on_limit_inc), app);

    gtk_box_pack_start(GTK_BOX(stepper), dec_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(stepper), app->limit_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(stepper), inc_btn, FALSE, FALSE, 0);

    app->pinned_count_lbl = gtk_label_new("0/3");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_count_lbl), "ws-header-count");

    gtk_box_pack_start(GTK_BOX(phdr), ptitle, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(phdr), app->pinned_count_lbl, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(phdr), stepper, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->pinned_zone), phdr, FALSE, FALSE, 0);

    app->pinned_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_list), "ws-list");
    gtk_box_pack_start(GTK_BOX(app->pinned_zone), app->pinned_list, FALSE, FALSE, 0);

    app->pinned_empty_lbl = gtk_label_new("拖动窗口到此处以在顶栏显示");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pinned_empty_lbl), "ws-drop-hint");
    gtk_box_pack_start(GTK_BOX(app->pinned_zone), app->pinned_empty_lbl, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(app->card), app->pinned_zone, FALSE, FALSE, 0);

    /* Divider */
    app->zone_sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->zone_sep), "ws-sep");
    gtk_box_pack_start(GTK_BOX(app->card), app->zone_sep, FALSE, FALSE, 0);

    /* Zone 2: Hidden / Overflow windows */
    app->hidden_zone = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_zone), "ws-zone");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_zone), "ws-zone-hidden");

    GtkWidget *hhdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(hhdr), "ws-section-hdr");
    GtkWidget *htitle = gtk_label_new("󰈉  隐藏区域");
    gtk_style_context_add_class(gtk_widget_get_style_context(htitle), "ws-section-title");
    gtk_label_set_xalign(GTK_LABEL(htitle), 0.0f);
    app->hidden_count_lbl = gtk_label_new("0");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_count_lbl), "ws-header-count");
    gtk_box_pack_start(GTK_BOX(hhdr), htitle, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(hhdr), app->hidden_count_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->hidden_zone), hhdr, FALSE, FALSE, 0);

    app->hidden_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_list), "ws-list");
    gtk_box_pack_start(GTK_BOX(app->hidden_zone), app->hidden_list, FALSE, FALSE, 0);

    app->hidden_empty_lbl = gtk_label_new("拖动窗口到此处以从顶栏隐藏");
    gtk_style_context_add_class(gtk_widget_get_style_context(app->hidden_empty_lbl), "ws-drop-hint");
    gtk_box_pack_start(GTK_BOX(app->hidden_zone), app->hidden_empty_lbl, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(app->card), app->hidden_zone, FALSE, FALSE, 0);
}

/* ===================== D-Bus Control Service ===================== */

static GVariant *build_status_tuple(WsApp *app) {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("as"));
    int tot = 0;
    int ov = count_total_overflow(app, &tot);

    for (guint i = 0; i < app->workspaces->len; i++) {
        NiriWorkspace *ws = (NiriWorkspace *)g_ptr_array_index(app->workspaces, i);
        GPtrArray *hid = get_ws_hidden_windows(app, ws->id);
        if (hid->len > 0) {
            char key[64];
            workspace_key_buf(ws, key, sizeof(key));
            GString *line = g_string_new("");
            g_string_append_printf(line, "工作区 %s (+%u): ", key, hid->len);
            for (guint j = 0; j < hid->len && j < 4; j++) {
                NiriWindow *w = (NiriWindow *)g_ptr_array_index(hid, j);
                if (j > 0) g_string_append(line, ", ");
                g_string_append(line, window_display_title(w));
            }
            if (hid->len > 4) g_string_append(line, " ...");
            g_variant_builder_add(&b, "s", line->str);
            g_string_free(line, TRUE);
        }
        g_ptr_array_unref(hid);
    }

    return g_variant_new("(iibas)", (gint32)ov, (gint32)tot, (gboolean)app->is_visible, &b);
}

static void emit_status_changed(WsApp *app) {
    if (!app->dbus_conn) return;
    g_dbus_connection_emit_signal(
        app->dbus_conn, NULL, CTRL_OBJECT_PATH, CTRL_INTERFACE,
        "StatusChanged", build_status_tuple(app), NULL
    );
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
    WsApp *app = (WsApp *)user_data;

    if (strcmp(method_name, "TogglePopup") == 0) {
        if (app->is_visible) hide_popup(app);
        else show_popup(app);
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
        load_runtime_limits(app);
        recompute_all_visibility(app);
        broadcast_filtered_windows(app);
        emit_status_changed(app);
        if (app->is_visible) {
            apply_popup_margins(app);
            rebuild_popup(app);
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

static const GDBusInterfaceVTable CONTROL_VTABLE = {
    .method_call = handle_control_method,
    .get_property = NULL,
    .set_property = NULL,
};

/* ===================== Config File Hot-Reload & Signals ===================== */

static gboolean on_conf_reload_debounced(gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    app->conf_reload_timer = 0;
    load_config_file(app->conf_path, &app->cfg);
    recompute_all_visibility(app);
    broadcast_filtered_windows(app);
    emit_status_changed(app);
    if (app->is_visible) {
        apply_popup_margins(app);
        rebuild_popup(app);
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
    WsApp *app = (WsApp *)user_data;
    if (app->conf_reload_timer != 0) g_source_remove(app->conf_reload_timer);
    app->conf_reload_timer = g_timeout_add(150, on_conf_reload_debounced, app);
}

static gboolean on_sigterm(gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    cancel_drag(app);
    set_visible_marker(app, false);
    unlink_if_mine(app->pid_file);
    unlink(app->proxy_sock_path);
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

static gboolean on_sighup(gpointer user_data) {
    WsApp *app = (WsApp *)user_data;
    load_config_file(app->conf_path, &app->cfg);
    load_runtime_limits(app);
    recompute_all_visibility(app);
    broadcast_filtered_windows(app);
    emit_status_changed(app);
    return G_SOURCE_CONTINUE;
}

/* ===================== --daemon Mode ===================== */

static void icon_cache_val_free(gpointer data) {
    if (data) g_object_unref(data);
}

static int run_daemon(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);

    WsApp app;
    memset(&app, 0, sizeof(app));
    app.workspaces = g_ptr_array_new_with_free_func(ws_free);
    app.windows = g_ptr_array_new_with_free_func(win_free);
    app.waybar_clients = g_ptr_array_new_with_free_func(waybar_client_free);
    app.runtime_limits = g_ptr_array_new_with_free_func(override_free);
    app.icon_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, icon_cache_val_free);
    init_paths(&app);

    gtk_init(&argc, &argv);

    GError *err = NULL;
    app.dbus_conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!app.dbus_conn) {
        fprintf(stderr, "waybar-workspaces-panel: session D-Bus error: %s\n",
                err ? err->message : "unknown");
        if (err) g_error_free(err);
        return 1;
    }

    GVariant *existing = g_dbus_connection_call_sync(
        app.dbus_conn, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "NameHasOwner",
        g_variant_new("(s)", CTRL_BUS_NAME), G_VARIANT_TYPE("(b)"),
        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL
    );
    if (existing) {
        gboolean owned = FALSE;
        g_variant_get(existing, "(b)", &owned);
        g_variant_unref(existing);
        if (owned) return 0;
    }

    write_pid_file(app.pid_file);
    build_ui(&app);

    GDBusNodeInfo *ctrl_node = g_dbus_node_info_new_for_xml(CONTROL_XML, &err);
    if (!ctrl_node) {
        fprintf(stderr, "waybar-workspaces-panel: control XML error: %s\n", err ? err->message : "");
        return 1;
    }
    app.ctrl_reg_id = g_dbus_connection_register_object(
        app.dbus_conn, CTRL_OBJECT_PATH, ctrl_node->interfaces[0], &CONTROL_VTABLE, &app, NULL, &err
    );
    g_dbus_node_info_unref(ctrl_node);
    if (app.ctrl_reg_id == 0) {
        fprintf(stderr, "waybar-workspaces-panel: register control failed: %s\n", err ? err->message : "");
        return 1;
    }
    app.ctrl_name_id = g_bus_own_name_on_connection(
        app.dbus_conn, CTRL_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE,
        NULL, NULL, &app, NULL
    );

    if (!start_proxy_listener(&app)) {
        return 1;
    }
    if (!connect_upstream_niri(&app)) {
        app.reconnect_timer = g_timeout_add(1000, connect_upstream_cb, &app);
    }

    /* If Waybar was launched before daemon (e.g. direct Niri spawn-at-startup), reload it once */
    app.takeover_timer = g_timeout_add(700, maybe_reload_waybar_for_proxy, &app);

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
    unlink(app.proxy_sock_path);
    if (app.conf_monitor) g_object_unref(app.conf_monitor);
    if (app.proxy_service) g_object_unref(app.proxy_service);
    if (app.upstream_in) g_object_unref(app.upstream_in);
    if (app.upstream_conn) g_object_unref(app.upstream_conn);
    if (app.ctrl_name_id) g_bus_unown_name(app.ctrl_name_id);
    if (app.ctrl_reg_id) g_dbus_connection_unregister_object(app.dbus_conn, app.ctrl_reg_id);
    g_object_unref(app.dbus_conn);
    g_free(app.last_workspaces_json);
    g_free(app.last_kbd_json);
    free_config_fields(&app.cfg);
    g_ptr_array_unref(app.runtime_limits);
    g_ptr_array_unref(app.workspaces);
    g_ptr_array_unref(app.windows);
    g_ptr_array_unref(app.waybar_clients);
    g_hash_table_unref(app.icon_cache);
    return 0;
}

/* ===================== --watch Mode ===================== */

typedef struct {
    GMainLoop *loop;
    GDBusConnection *conn;
} WatchCtx;

static void print_status_variant(GVariant *params, WatchCtx *ctx) {
    gint32 ov = 0, tot = 0;
    gboolean open = FALSE;
    GVariant *lines_var = NULL;
    g_variant_get(params, "(iib@as)", &ov, &tot, &open, &lines_var);

    gsize n = 0;
    const gchar **lines = g_variant_get_strv(lines_var, &n);
    char *json = format_waybar_json(ov, tot, open ? true : false, (const char *const *)lines, (int)n);
    if (fputs(json, stdout) == EOF || fputc('\n', stdout) == EOF || fflush(stdout) == EOF) {
        g_main_loop_quit(ctx->loop);
    }
    g_free(json);
    g_free(lines);
    g_variant_unref(lines_var);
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
    (void)conn; (void)sender; (void)path; (void)iface; (void)sig;
    print_status_variant(params, (WatchCtx *)user_data);
}

static void on_watch_daemon_appeared(GDBusConnection *conn, const gchar *name,
                                     const gchar *owner, gpointer user_data) {
    (void)name; (void)owner;
    WatchCtx *ctx = (WatchCtx *)user_data;
    g_dbus_connection_call(
        conn, CTRL_BUS_NAME, CTRL_OBJECT_PATH, CTRL_INTERFACE,
        "GetStatus", NULL, G_VARIANT_TYPE("(iibas)"),
        G_DBUS_CALL_FLAGS_NONE, 1500, NULL, on_watch_get_status_done, ctx
    );
}

static void on_watch_daemon_vanished(GDBusConnection *conn, const gchar *name, gpointer user_data) {
    (void)conn; (void)name;
    print_empty_status((WatchCtx *)user_data);
}

static gboolean on_watch_term(gpointer user_data) {
    g_main_loop_quit(((WatchCtx *)user_data)->loop);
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

    WatchCtx ctx = { .loop = g_main_loop_new(NULL, FALSE), .conn = conn };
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
    /* 1. Config & per-workspace max_icons overrides */
    char tmp_path[] = "/tmp/waybar-ws-conf-XXXXXX";
    int fd = mkstemp(tmp_path);
    if (fd < 0) return 1;
    const char *sample_conf =
        "max_icons = 2\n"
        "workspace.1.max_icons = 3\n"
        "workspace.browser.max_icons = 1\n"
        "gap_px = 6\n"
        "left_margin_px = 64\n";
    if (write(fd, sample_conf, strlen(sample_conf)) < 0) {
        close(fd);
        unlink(tmp_path);
        return 1;
    }
    close(fd);

    WsApp app;
    memset(&app, 0, sizeof(app));
    app.workspaces = g_ptr_array_new_with_free_func(ws_free);
    app.windows = g_ptr_array_new_with_free_func(win_free);
    app.waybar_clients = g_ptr_array_new_with_free_func(waybar_client_free);
    app.runtime_limits = g_ptr_array_new_with_free_func(override_free);
    load_config_file(tmp_path, &app.cfg);
    unlink(tmp_path);

    if (app.cfg.max_icons != 2 || app.cfg.gap_px != 6 || app.cfg.left_margin_px != 64
        || app.cfg.overrides->len != 2) {
        fprintf(stderr, "FAIL ws config parsing\n");
        return 1;
    }

    /* 2. Niri WorkspacesChanged + WindowsChanged parsing & per-workspace icon capping */
    handle_niri_event_line(&app,
        "{\"WorkspacesChanged\":{\"workspaces\":["
        "{\"id\":10,\"idx\":1,\"name\":null,\"output\":\"eDP-1\",\"is_active\":true,\"is_focused\":true,\"is_urgent\":false,\"active_window_id\":101},"
        "{\"id\":20,\"idx\":2,\"name\":\"browser\",\"output\":\"eDP-1\",\"is_active\":false,\"is_focused\":false,\"is_urgent\":false,\"active_window_id\":201}"
        "]}}");

    handle_niri_event_line(&app,
        "{\"WindowsChanged\":{\"windows\":["
        "{\"id\":101,\"title\":\"Ghostty\",\"app_id\":\"com.mitchellh.ghostty\",\"pid\":100,\"workspace_id\":10,\"is_focused\":true,\"is_floating\":false,\"is_urgent\":false,\"layout\":{\"pos_in_scrolling_layout\":[1,1]}},"
        "{\"id\":102,\"title\":\"Code\",\"app_id\":\"code\",\"pid\":101,\"workspace_id\":10,\"is_focused\":false,\"is_floating\":false,\"is_urgent\":false,\"layout\":{\"pos_in_scrolling_layout\":[2,1]}},"
        "{\"id\":103,\"title\":\"Files\",\"app_id\":\"org.gnome.Nautilus\",\"pid\":102,\"workspace_id\":10,\"is_focused\":false,\"is_floating\":false,\"is_urgent\":false,\"layout\":{\"pos_in_scrolling_layout\":[3,1]}},"
        "{\"id\":104,\"title\":\"WeChat\",\"app_id\":\"wechat\",\"pid\":103,\"workspace_id\":10,\"is_focused\":false,\"is_floating\":false,\"is_urgent\":false,\"layout\":{\"pos_in_scrolling_layout\":[4,1]}},"
        "{\"id\":201,\"title\":\"Firefox\",\"app_id\":\"firefox\",\"pid\":200,\"workspace_id\":20,\"is_focused\":false,\"is_floating\":false,\"is_urgent\":false,\"layout\":{\"pos_in_scrolling_layout\":[1,1]}},"
        "{\"id\":202,\"title\":\"Chrome\",\"app_id\":\"chromium\",\"pid\":201,\"workspace_id\":20,\"is_focused\":false,\"is_floating\":false,\"is_urgent\":false,\"layout\":{\"pos_in_scrolling_layout\":[2,1]}}"
        "]}}");

    int b1 = 0, h1 = 0, b2 = 0, h2 = 0;
    count_ws_windows(&app, 10, &b1, &h1);
    count_ws_windows(&app, 20, &b2, &h2);
    if (b1 != 3 || h1 != 1 || b2 != 1 || h2 != 1) {
        fprintf(stderr, "FAIL per-ws cap: ws1=(%d,%d) ws2=(%d,%d)\n", b1, h1, b2, h2);
        return 1;
    }

    /* 3. Drag hidden window 104 into slot 0 -> pushes tail 103 to hidden, reorders [104, 101, 102] */
    NiriWindow *w104 = find_window_by_id(&app, 104);
    NiriWindow *w103 = find_window_by_id(&app, 103);
    pin_window_at_slot(&app, w104, 0, false);
    GPtrArray *bar1 = get_ws_bar_windows(&app, 10);
    if (bar1->len != 3
        || ((NiriWindow *)g_ptr_array_index(bar1, 0))->id != 104
        || ((NiriWindow *)g_ptr_array_index(bar1, 1))->id != 101
        || ((NiriWindow *)g_ptr_array_index(bar1, 2))->id != 102
        || w103->in_bar) {
        fprintf(stderr, "FAIL drag promote & cap eviction\n");
        return 1;
    }
    g_ptr_array_unref(bar1);

    /* 4. Drag visible window 101 to hidden -> stays hidden, 103 (auto) fills 3rd slot */
    NiriWindow *w101 = find_window_by_id(&app, 101);
    hide_window_from_bar(&app, w101, false);
    if (w101->in_bar || !w103->in_bar) {
        fprintf(stderr, "FAIL hide window from bar\n");
        return 1;
    }

    /* 5. Verify filtered WindowsChanged JSON only includes in_bar windows (3 + 1 = 4) */
    char *evt = build_filtered_windows_event_json(&app);
    JsonVal *parsed = json_parse(evt);
    const JsonVal *warr = json_obj_get(json_obj_get(parsed, "WindowsChanged"), "windows");
    if (!warr || warr->type != J_ARRAY || warr->v.arr.len != 4) {
        fprintf(stderr, "FAIL filtered WindowsChanged JSON: %s\n", evt);
        return 1;
    }
    json_free(parsed);
    g_free(evt);

    /* 6. Watch JSON formatting */
    const char *slines[] = {"工作区 1 (+1): Ghostty"};
    char *j0 = format_waybar_json(0, 0, false, NULL, 0);
    char *j1 = format_waybar_json(0, 4, false, NULL, 0);
    char *j2 = format_waybar_json(2, 6, false, slines, 1);
    if (strstr(j0, "\"class\":\"empty\"") == NULL
        || strstr(j1, "\"class\":\"all-visible\"") == NULL
        || strstr(j2, "+2") == NULL) {
        fprintf(stderr, "FAIL watch JSON\n");
        return 1;
    }
    g_free(j0); g_free(j1); g_free(j2);

    free_config_fields(&app.cfg);
    g_ptr_array_unref(app.runtime_limits);
    g_ptr_array_unref(app.workspaces);
    g_ptr_array_unref(app.windows);
    g_ptr_array_unref(app.waybar_clients);
    g_free(app.last_workspaces_json);

    printf("OK C11 workspaces proxy, JSON parser, per-workspace max_icons, drag/reorder, and watch helpers\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 2) {
        if (strcmp(argv[1], "--self-test") == 0) return run_self_test();
        if (strcmp(argv[1], "--daemon") == 0) return run_daemon(argc, argv);
        if (strcmp(argv[1], "--watch") == 0) return run_watch();
        if (strcmp(argv[1], "--toggle") == 0) return run_control_call("TogglePopup");
        if (strcmp(argv[1], "--close") == 0) return run_control_call("ClosePopup");
        if (strcmp(argv[1], "--reload-config") == 0) return run_control_call("ReloadConfig");
        if (strcmp(argv[1], "--proxy-socket") == 0) {
            char sock[560];
            compute_proxy_socket_path(sock, sizeof(sock));
            printf("%s\n", sock);
            return 0;
        }
    }
    return run_control_call("TogglePopup");
}
