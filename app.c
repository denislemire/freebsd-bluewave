// SPDX-License-Identifier: BSD-2-Clause
#include "bluewave.h"
#include "paths.h"
#include <adwaita.h>
#include <glib/gi18n.h>
#include <locale.h>
#define DOMAIN "freebsd-bluewave"

static GtkWidget *window, *page, *refresh;
static GDBusConnection *bus;
static AdwToastOverlay *overlay;
static gboolean pending, checking;
static GVariant *last;
static gboolean update(gpointer data);

// The service reports errors in English, so translate its messages here.
// An empty msgid would return the catalog header.
static const char *localized(const char *text) { return *text ? _(text) : text; }

static void toast(const char *message)
{
    AdwToast *t = adw_toast_new(message);
    adw_toast_set_use_markup(t, FALSE);
    adw_toast_overlay_add_toast(overlay, t);
}

static void checked(GObject *obj, GAsyncResult *res, gpointer data)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) result = g_dbus_connection_call_finish(bus, res, &error);
    checking = FALSE;
    if (!window)
        return;
    gtk_widget_set_sensitive(page, TRUE);
    if (error) {
        g_dbus_error_strip_remote_error(error);
        toast(localized(error->message));
    } else {
        int value;
        g_variant_get(result, "(i)", &value);
        g_autofree char *message = g_strdup_printf(_("Headset battery · %d%%"), value);
        toast(message);
    }
    update(NULL);
}

static void check(GtkButton *button, gpointer data)
{
    if (checking)
        return;
    checking = TRUE;
    gtk_widget_set_sensitive(page, FALSE);
    toast(_("Checking headset battery…"));
    g_dbus_connection_call(bus, BUS, PATH, BUS, "CheckBattery", g_variant_new("(s)", (char *)data),
                           G_VARIANT_TYPE("(i)"), 0, 15000, NULL, checked, NULL);
}

static void pair(AdwActionRow *button, gpointer data)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GSubprocess) proc =
        data ? g_subprocess_new(0, &error, LOCALBASE "/bin/kgx", "--",
                                PREFIX "/libexec/bluewave-pairings", NULL)
             : g_subprocess_new(0, &error, LOCALBASE "/bin/kgx", "--", LOCALBASE "/bin/sudo",
                                "/usr/sbin/bluetooth-config", "scan", NULL);
    if (!proc)
        toast(error->message);
}

static GtkWidget *row(const char *title, const char *subtitle, const char *icon)
{
    GtkWidget *r = adw_action_row_new();
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(r), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(r), title);
    adw_action_row_set_subtitle(ADW_ACTION_ROW(r), subtitle);
    adw_action_row_add_prefix(ADW_ACTION_ROW(r), gtk_image_new_from_icon_name(icon));
    return r;
}

static void render(GVariant *state)
{
    g_auto(GStrv) nodes = NULL;
    g_autoptr(GVariantIter) iter = NULL;
    g_variant_get(state, "(^asa" ROW ")", &nodes, &iter);
    g_autofree char *adapters = g_strjoinv(", ", nodes);
    GtkWidget *content = adw_preferences_page_new();
    AdwPreferencesGroup *connected = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    AdwPreferencesGroup *paired = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(paired, _("Paired devices"));
    adw_preferences_group_set_description(paired,
                                          _("Offline devices from the last pairing list refresh."));
    AdwPreferencesGroup *saved = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(connected, _("Connected"));
    adw_preferences_group_set_title(saved, _("Saved devices"));
    adw_preferences_group_set_description(
        saved, _("Names from the FreeBSD Bluetooth address book. Pairing may still be required."));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(content), connected);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(content), paired);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(content), saved);
    const char *address, *name, *adapter;
    gboolean known, bonded, eligible;
    int level, active = 0, other = 0, bonds = 0;
    gint64 timestamp;
    while (g_variant_iter_next(iter, "(&s&s&sbbbix)", &address, &name, &adapter, &known, &bonded,
                               &eligible, &level, &timestamp)) {
        gboolean online = adapter[0] != 0;
        g_autofree char *detail =
            known ? g_strdup(address)
                  : g_strdup(bonded ? C_("device", "Paired") : _("Temporary connection"));
        if (online && level >= 0) {
            g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(timestamp);
            g_autofree char *when = g_date_time_format(date, "%H:%M");
            g_free(detail);
            detail = g_strdup_printf(_("%s · Checked at %s"), address, when);
        }
        if (online && bonded) {
            char *old = detail;
            detail = g_strdup_printf("%s · %s", C_("device", "Paired"), old);
            g_free(old);
        }
        GtkWidget *r =
            row(name, detail, online ? "bluetooth-active-symbolic" : "bluetooth-symbolic");
        if (level >= 0) {
            g_autofree char *text = g_strdup_printf("%d%%", level);
            GtkWidget *label = gtk_label_new(text);
            gtk_widget_add_css_class(label, "heading");
            adw_action_row_add_suffix(ADW_ACTION_ROW(r), label);
        }
        if (eligible) {
            GtkWidget *b = gtk_button_new_from_icon_name("battery-symbolic");
            gtk_widget_set_tooltip_text(b, _("Check headset battery"));
            gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
            gtk_widget_add_css_class(b, "flat");
            g_object_set_data_full(G_OBJECT(b), "address", g_strdup(address), g_free);
            g_signal_connect(b, "clicked", G_CALLBACK(check),
                             g_object_get_data(G_OBJECT(b), "address"));
            adw_action_row_add_suffix(ADW_ACTION_ROW(r), b);
            adw_action_row_set_activatable_widget(ADW_ACTION_ROW(r), b);
        }
        adw_preferences_group_add(online ? connected : bonded ? paired : saved, r);
        if (online)
            active++;
        else if (bonded)
            bonds++;
        else
            other++;
    }
    if (!active)
        adw_preferences_group_add(
            connected, row(nodes[0] ? _("No devices connected") : _("No Bluetooth adapter"),
                           nodes[0] ? _("Turn on a saved device or pair a new one.")
                                    : _("Check the Bluetooth controller."),
                           "bluetooth-disconnected-symbolic"));
    gtk_widget_set_visible(GTK_WIDGET(paired), bonds > 0);
    gtk_widget_set_visible(GTK_WIDGET(saved), other > 0);

    AdwPreferencesGroup *setup = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(setup, _("Device setup"));
    GtkWidget *pair_button =
        row(_("Pair New Device…"), _("Classic Bluetooth"), "list-add-symbolic");
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(pair_button), TRUE);
    g_signal_connect(pair_button, "activated", G_CALLBACK(pair), NULL);
    adw_preferences_group_add(setup, pair_button);
    GtkWidget *sync = row(_("Refresh Paired Devices…"), _("Import device addresses from hcsecd"),
                          "view-refresh-symbolic");
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(sync), TRUE);
    g_signal_connect(sync, "activated", G_CALLBACK(pair), GINT_TO_POINTER(1));
    adw_preferences_group_add(setup, sync);
    adw_preferences_group_set_description(
        setup, _("These actions open Console and require administrator access."));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(content), setup);
    AdwPreferencesGroup *info = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(info, _("Bluetooth adapter"));
    adw_preferences_group_add(info, row(nodes[0] ? adapters : _("Unavailable"),
                                        "FreeBSD · Bluewave", "bluetooth-symbolic"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(content), info);
    gtk_widget_set_sensitive(content, !checking);
    adw_toast_overlay_set_child(overlay, content);
    page = content;
}

static void updated(GObject *obj, GAsyncResult *res, gpointer data)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) result = g_dbus_connection_call_finish(bus, res, &error);
    pending = FALSE;
    if (!window)
        return;
    gtk_widget_set_sensitive(refresh, TRUE);
    if (!result) {
        g_dbus_error_strip_remote_error(error);
        GtkWidget *status = adw_status_page_new();
        adw_status_page_set_title(ADW_STATUS_PAGE(status), _("Bluetooth unavailable"));
        adw_status_page_set_description(ADW_STATUS_PAGE(status), localized(error->message));
        adw_toast_overlay_set_child(overlay, status);
        page = status;
        g_clear_pointer(&last, g_variant_unref);
    } else if (!last || !g_variant_equal(last, result)) {
        g_clear_pointer(&last, g_variant_unref);
        last = g_variant_ref(result);
        render(result);
    }
}

static gboolean update(gpointer data)
{
    if (!window)
        return G_SOURCE_REMOVE;
    if (!pending && !checking) {
        pending = TRUE;
        gtk_widget_set_sensitive(refresh, FALSE);
        g_dbus_connection_call(bus, BUS, PATH, BUS, "Snapshot", NULL, G_VARIANT_TYPE(SNAPSHOT), 0,
                               5000, NULL, updated, NULL);
    }
    return G_SOURCE_CONTINUE;
}

static void refresh_clicked(GtkButton *button, gpointer data) { update(NULL); }

static void activate(GtkApplication *app, gpointer data)
{
    if (!window) {
        bus = g_application_get_dbus_connection(G_APPLICATION(app));
        window = adw_application_window_new(app);
        g_object_add_weak_pointer(G_OBJECT(window), (gpointer *)&window);
        gtk_window_set_title(GTK_WINDOW(window), _("Bluetooth"));
        gtk_window_set_default_size(GTK_WINDOW(window), 490, 570);
        GtkWidget *view = adw_toolbar_view_new();
        GtkWidget *header = adw_header_bar_new();
        refresh = gtk_button_new_from_icon_name("view-refresh-symbolic");
        gtk_widget_set_tooltip_text(refresh, _("Refresh connections"));
        g_signal_connect(refresh, "clicked", G_CALLBACK(refresh_clicked), NULL);
        adw_header_bar_pack_start(ADW_HEADER_BAR(header), refresh);
        adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), header);
        overlay = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
        adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), GTK_WIDGET(overlay));
        adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), view);
        update(NULL);
        g_timeout_add_seconds(10, update, NULL);
    }
    gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    bindtextdomain(DOMAIN, PREFIX "/share/locale");
    bind_textdomain_codeset(DOMAIN, "UTF-8");
    textdomain(DOMAIN);
    g_autoptr(AdwApplication) app =
        adw_application_new("org.freebsd.Bluewave", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    return g_application_run(G_APPLICATION(app), argc, argv);
}
