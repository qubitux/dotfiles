/* Native C11 zero-polling Wayland (gtk-layer-shell) top-edge hover auto-hide daemon for Waybar on Niri.
 *
 * Uses idempotent Waybar signals configured in config-autohide.json:
 *   - SIGUSR1 -> show
 *   - SIGUSR2 -> hide
 *
 * When Waybar is hidden:
 *   - A 2px invisible OVERLAY trigger strip sits at the very top edge (y = 0..2px).
 *   - Touching the top edge fires enter-notify-event, sends SIGUSR1 (show), and arms leave_sensor.
 * When Waybar is visible:
 *   - Waybar floats on OVERLAY (exclusive = false, so underlying windows never jump).
 *   - A transparent TOP-layer leave sensor covers the area below y = 48px.
 *   - Moving downward off Waybar immediately hides the leave sensor (zero blocked clicks)
 *     and sends SIGUSR2 (hide) after a 260ms grace delay (paused while Rofi/Fuzzel/Calendar Panel is visible).
 */

#define _POSIX_C_SOURCE 200809L

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <cairo.h>
#include <gdk/gdk.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>

#define TRIGGER_HEIGHT_PX 2
#define BAR_CLEARANCE_PX  48
#define HIDE_DELAY_MS     260
#define POPUP_RECHECK_MS  400

typedef struct {
    char state_dir[512];
    char pid_file[560];
    char calendar_visible_file[560];
    char tray_visible_file[560];
    char workspaces_visible_file[560];

    GtkWidget *top_trigger;
    GtkWidget *leave_sensor;

    bool bar_shown;
    guint hide_timer_id;
    guint arm_timer_id;
} AutoHideApp;

static void init_paths(AutoHideApp *app) {
    const char *home = getenv("HOME");
    if (!home) home = "";
    const char *xdg_state = getenv("XDG_STATE_HOME");
    if (xdg_state && xdg_state[0]) {
        snprintf(app->state_dir, sizeof(app->state_dir), "%s/waybar", xdg_state);
    } else {
        snprintf(app->state_dir, sizeof(app->state_dir), "%s/.local/state/waybar", home);
    }
    g_mkdir_with_parents(app->state_dir, 0755);
    snprintf(app->pid_file, sizeof(app->pid_file), "%s/autohide.pid", app->state_dir);
    snprintf(app->calendar_visible_file, sizeof(app->calendar_visible_file),
             "%s/calendar-panel.visible", app->state_dir);
    snprintf(app->tray_visible_file, sizeof(app->tray_visible_file),
             "%s/tray-panel.visible", app->state_dir);
    snprintf(app->workspaces_visible_file, sizeof(app->workspaces_visible_file),
             "%s/workspaces-panel.visible", app->state_dir);
}

static bool proc_running_exact(const char *name) {
    const char *argv[] = {"pgrep", "-x", name, NULL};
    gint exit_status = 1;
    if (!g_spawn_sync(NULL, (gchar **)argv, NULL,
                      G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, NULL, &exit_status, NULL)) {
        return false;
    }
    return exit_status == 0;
}

static bool has_active_popup(AutoHideApp *app) {
    /* Works seamlessly for both cold and resident calendar-panel modes and tray overflow popup. */
    if (access(app->calendar_visible_file, F_OK) == 0
        || access(app->tray_visible_file, F_OK) == 0
        || access(app->workspaces_visible_file, F_OK) == 0) {
        return true;
    }
    return proc_running_exact("rofi")
        || proc_running_exact(".rofi-wrapped")
        || proc_running_exact("fuzzel");
}

static bool send_signal_to_comm(const char *sig_flag, const char *comm) {
    const char *argv[] = {"pkill", sig_flag, "-x", comm, NULL};
    gint exit_status = 1;
    if (!g_spawn_sync(NULL, (gchar **)argv, NULL,
                      G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, NULL, &exit_status, NULL)) {
        return false;
    }
    return exit_status == 0;
}

static void send_waybar_signal(const char *sig_flag) {
    /* On NixOS Waybar's /proc/<pid>/comm is ".waybar-wrapped"; fallback to "waybar" on other distros. */
    if (!send_signal_to_comm(sig_flag, ".waybar-wrapped")) {
        send_signal_to_comm(sig_flag, "waybar");
    }
}

static void send_waybar_show(void) {
    send_waybar_signal("-SIGUSR1");
}

static void send_waybar_hide(void) {
    send_waybar_signal("-SIGUSR2");
}

static gboolean on_sensor_draw(GtkWidget *w, cairo_t *cr, gpointer user_data) {
    (void)w;
    (void)user_data;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.004);
    cairo_paint(cr);
    return FALSE;
}

static GtkWidget *make_transparent_sensor(
    GtkLayerShellLayer layer,
    int height,
    bool anchor_bottom,
    int margin_top,
    const char *ns
) {
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(win), TRUE);
    gtk_widget_set_app_paintable(win, TRUE);

    GdkScreen *screen = gtk_widget_get_screen(win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual) {
        gtk_widget_set_visual(win, visual);
    }
    g_signal_connect(win, "draw", G_CALLBACK(on_sensor_draw), NULL);

    GtkWidget *ev = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(ev), FALSE);
    gtk_widget_add_events(ev, GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK | GDK_POINTER_MOTION_MASK);
    if (height > 0) {
        gtk_widget_set_size_request(ev, -1, height);
    }
    gtk_container_add(GTK_CONTAINER(win), ev);

    gtk_layer_init_for_window(GTK_WINDOW(win));
    gtk_layer_set_namespace(GTK_WINDOW(win), ns);
    gtk_layer_set_layer(GTK_WINDOW(win), layer);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(win), 0);
    gtk_layer_set_keyboard_mode(GTK_WINDOW(win), GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_BOTTOM, anchor_bottom ? TRUE : FALSE);
    if (margin_top > 0) {
        gtk_layer_set_margin(GTK_WINDOW(win), GTK_LAYER_SHELL_EDGE_TOP, margin_top);
    }
    return win;
}

static void cancel_timers(AutoHideApp *app) {
    if (app->hide_timer_id != 0) {
        g_source_remove(app->hide_timer_id);
        app->hide_timer_id = 0;
    }
    if (app->arm_timer_id != 0) {
        g_source_remove(app->arm_timer_id);
        app->arm_timer_id = 0;
    }
}

static gboolean on_arm_leave_sensor(gpointer user_data) {
    AutoHideApp *app = (AutoHideApp *)user_data;
    app->arm_timer_id = 0;
    if (app->bar_shown) {
        gtk_widget_show_all(app->leave_sensor);
    } else {
        gtk_widget_show_all(app->top_trigger);
    }
    return G_SOURCE_REMOVE;
}

static gboolean on_do_hide(gpointer user_data) {
    AutoHideApp *app = (AutoHideApp *)user_data;
    app->hide_timer_id = 0;
    if (has_active_popup(app)) {
        app->hide_timer_id = g_timeout_add(POPUP_RECHECK_MS, on_do_hide, app);
        return G_SOURCE_REMOVE;
    }
    app->bar_shown = false;
    send_waybar_hide();
    gtk_widget_hide(app->leave_sensor);
    gtk_widget_show_all(app->top_trigger);
    return G_SOURCE_REMOVE;
}

static gboolean on_top_enter(GtkWidget *w, GdkEventCrossing *e, gpointer user_data) {
    (void)w;
    (void)e;
    AutoHideApp *app = (AutoHideApp *)user_data;
    cancel_timers(app);
    gtk_widget_hide(app->top_trigger);
    app->bar_shown = true;
    send_waybar_show();
    app->arm_timer_id = g_timeout_add(120, on_arm_leave_sensor, app);
    return FALSE;
}

static gboolean on_leave_enter(GtkWidget *w, GdkEventCrossing *e, gpointer user_data) {
    (void)w;
    (void)e;
    AutoHideApp *app = (AutoHideApp *)user_data;
    gtk_widget_hide(app->leave_sensor);
    gtk_widget_show_all(app->top_trigger);
    if (app->hide_timer_id != 0) {
        g_source_remove(app->hide_timer_id);
    }
    app->hide_timer_id = g_timeout_add(HIDE_DELAY_MS, on_do_hide, app);
    return FALSE;
}

static void write_pid(AutoHideApp *app) {
    FILE *fp = fopen(app->pid_file, "r");
    if (fp) {
        long old_pid = 0;
        if (fscanf(fp, "%ld", &old_pid) == 1 && old_pid > 1 && old_pid != (long)getpid()) {
            kill((pid_t)old_pid, SIGTERM);
        }
        fclose(fp);
    }
    fp = fopen(app->pid_file, "w");
    if (fp) {
        fprintf(fp, "%ld\n", (long)getpid());
        fclose(fp);
    }
}

static void cleanup_pid(AutoHideApp *app) {
    FILE *fp = fopen(app->pid_file, "r");
    if (!fp) return;
    long pid = 0;
    int ok = (fscanf(fp, "%ld", &pid) == 1);
    fclose(fp);
    if (ok && pid == (long)getpid()) {
        unlink(app->pid_file);
    }
}

static gboolean on_sigterm(gpointer user_data) {
    AutoHideApp *app = (AutoHideApp *)user_data;
    cleanup_pid(app);
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
    AutoHideApp app;
    memset(&app, 0, sizeof(app));
    init_paths(&app);
    write_pid(&app);

    gtk_init(&argc, &argv);

    g_unix_signal_add(SIGTERM, on_sigterm, &app);
    g_unix_signal_add(SIGINT, on_sigterm, &app);

    app.top_trigger = make_transparent_sensor(
        GTK_LAYER_SHELL_LAYER_OVERLAY, TRIGGER_HEIGHT_PX, false, 0, "waybar-autohide-trigger");
    app.leave_sensor = make_transparent_sensor(
        GTK_LAYER_SHELL_LAYER_TOP, 0, true, BAR_CLEARANCE_PX, "waybar-autohide-leave");

    g_signal_connect(gtk_bin_get_child(GTK_BIN(app.top_trigger)),
                     "enter-notify-event", G_CALLBACK(on_top_enter), &app);
    g_signal_connect(gtk_bin_get_child(GTK_BIN(app.leave_sensor)),
                     "enter-notify-event", G_CALLBACK(on_leave_enter), &app);

    app.bar_shown = false;
    gtk_widget_show_all(app.top_trigger);
    gtk_widget_hide(app.leave_sensor);

    /* Idempotent hide: ensures Waybar stays hidden on startup without ever toggling it visible. */
    send_waybar_hide();

    gtk_main();
    cleanup_pid(&app);
    return 0;
}
