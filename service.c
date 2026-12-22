// SPDX-License-Identifier: BSD-2-Clause
#include "bluewave.h"
#include <bluetooth.h>
#include <err.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int battery(bdaddr_t addr);
static const char xml[] = "<node><interface name='" BUS "'>"
                          "<method name='Snapshot'><arg type='as' direction='out'/>"
                          "<arg type='a" ROW "' direction='out'/></method>"
                          "<method name='CheckBattery'><arg type='s' direction='in'/>"
                          "<arg type='i' direction='out'/></method>"
                          "</interface></node>";

typedef struct {
    char address[18], controller[HCI_DEVNAME_SIZE];
    char *name;
    gboolean eligible, paired;
    unsigned handle;
} Device;

static GPtrArray *devices;
static GHashTable *readings;
static GMainLoop *loop;
static const char *program;
static gboolean busy;
static int failure;

typedef struct {
    char controller[HCI_DEVNAME_SIZE];
    unsigned handle;
    int level;
    gint64 when;
} Reading;

static void destroy_device(gpointer data)
{
    Device *d = data;
    g_free(d->name);
    g_free(d);
}

static Device *device(const bdaddr_t *addr)
{
    char key[18];
    bt_ntoa(addr, key);
    for (guint i = 0; i < devices->len; i++) {
        Device *d = devices->pdata[i];
        if (!strcmp(key, d->address))
            return d;
    }
    Device *d = g_new0(Device, 1);
    g_strlcpy(d->address, key, sizeof(d->address));
    g_ptr_array_add(devices, d);
    return d;
}

static int controller(int fd, const struct bt_devinfo *info, void *arg)
{
    struct ng_btsocket_hci_raw_con_list list = {.num_connections = NG_HCI_MAX_CON_NUM};
    g_autofree ng_hci_node_con_ep *links = g_new0(ng_hci_node_con_ep, list.num_connections);
    list.connections = links;
    if (ioctl(fd, SIOC_HCI_RAW_NODE_GET_CON_LIST, &list) < 0) {
        failure = errno;
        return 1;
    }
    g_variant_builder_add(arg, "s", info->devname);
    for (unsigned i = 0; i < list.num_connections; i++) {
        ng_hci_node_con_ep *link = &links[i];
        if (link->state != NG_HCI_CON_OPEN || link->link_type == NG_HCI_LINK_SCO)
            continue;
        Device *d = device(&link->bdaddr);
        g_strlcpy(d->controller, info->devname, sizeof(d->controller));
        d->handle = link->con_handle;
        d->eligible = link->link_type == NG_HCI_LINK_ACL && link->encryption_mode != 0;
    }
    return 0;
}

static gboolean expired(gpointer key, gpointer data, gpointer unused)
{
    Reading *r = data;
    if (g_get_real_time() / G_USEC_PER_SEC - r->when >= 1800)
        return TRUE;
    for (guint i = 0; i < devices->len; i++) {
        Device *d = devices->pdata[i];
        if (!strcmp(key, d->address) && d->eligible && d->handle == r->handle &&
            !strcmp(r->controller, d->controller))
            return FALSE;
    }
    return TRUE;
}

static GVariant *snapshot(void)
{
    g_autoptr(GVariantBuilder) nodes = g_variant_builder_new(G_VARIANT_TYPE("as"));
    g_autoptr(GVariantBuilder) rows = g_variant_builder_new(G_VARIANT_TYPE("a" ROW));
    g_ptr_array_set_size(devices, 0);
    failure = 0;
    if (bt_devenum(controller, nodes) < 0 && errno != EAFNOSUPPORT && errno != EPROTONOSUPPORT &&
        errno != ENOENT && errno != ENXIO)
        failure = errno;
    if (failure)
        return NULL;
    bt_sethostent(1);
    struct hostent *h;
    while ((h = bt_gethostent())) {
        Device *d = device((bdaddr_t *)h->h_addr);
        g_free(d->name);
        d->name = g_utf8_make_valid(h->h_name, -1);
    }
    bt_endhostent();
    g_autofree char *file = g_build_filename(g_get_user_cache_dir(), "bluewave", "paired", NULL);
    g_autofree char *contents = NULL;
    if (g_file_get_contents(file, &contents, NULL, NULL)) {
        g_auto(GStrv) lines = g_strsplit(contents, "\n", -1);
        for (int i = 0; lines[i]; i++) {
            bdaddr_t addr;
            if (strlen(lines[i]) == 17 && bt_aton(lines[i], &addr))
                device(&addr)->paired = TRUE;
        }
    }
    g_hash_table_foreach_remove(readings, expired, NULL);
    for (guint i = 0; i < devices->len; i++) {
        Device *d = devices->pdata[i];
        Reading *r = g_hash_table_lookup(readings, d->address);
        g_variant_builder_add(rows, ROW, d->address, d->name ? d->name : d->address, d->controller,
                              d->name != NULL, d->paired, d->eligible, r ? r->level : -1,
                              r ? r->when : (gint64)0);
    }
    return g_variant_new(SNAPSHOT, nodes, rows);
}

typedef struct {
    GDBusMethodInvocation *call;
    char address[18];
    Reading reading;
} Probe;

static void finished(GObject *obj, GAsyncResult *res, gpointer data)
{
    Probe *p = data;
    g_autofree char *out = NULL;
    g_autofree char *message = NULL;
    guint64 value;
    busy = FALSE;
    if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(obj), res, &out, &message, NULL) &&
        g_subprocess_get_successful(G_SUBPROCESS(obj)) &&
        g_ascii_string_to_unsigned(g_strstrip(out), 10, 0, 100, &value, NULL)) {
        p->reading.level = value;
        p->reading.when = g_get_real_time() / G_USEC_PER_SEC;
        g_hash_table_replace(readings, g_strdup(p->address),
                             g_memdup2(&p->reading, sizeof(Reading)));
        g_dbus_method_invocation_return_value(p->call, g_variant_new("(i)", (int)value));
    } else {
        g_dbus_method_invocation_return_dbus_error(
            p->call, BUS ".Unavailable",
            message && *message ? g_strstrip(message) : "Headset did not report a battery level");
    }
    g_free(p);
}

static void method(GDBusConnection *bus, const char *sender, const char *path, const char *iface,
                   const char *name, GVariant *params, GDBusMethodInvocation *call, gpointer data)
{
    g_autoptr(GVariant) state = snapshot();
    if (!state) {
        g_dbus_method_invocation_return_dbus_error(call, BUS ".Controller", g_strerror(failure));
        return;
    }
    g_variant_ref_sink(state);
    if (!strcmp(name, "Snapshot")) {
        g_dbus_method_invocation_return_value(call, state);
        return;
    }
    if (busy) {
        g_dbus_method_invocation_return_dbus_error(call, BUS ".Busy",
                                                   "Another check is in progress");
        return;
    }
    const char *address;
    g_variant_get(params, "(&s)", &address);
    for (guint i = 0; i < devices->len; i++) {
        Device *d = devices->pdata[i];
        if (strcmp(d->address, address) || !d->eligible)
            continue;
        g_autoptr(GError) error = NULL;
        g_autoptr(GSubprocess) worker =
            g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE,
                             &error, program, "--probe", address, NULL);
        if (!worker) {
            g_dbus_method_invocation_return_gerror(call, error);
            return;
        }
        Probe *p = g_new0(Probe, 1);
        p->call = call;
        g_strlcpy(p->address, address, sizeof(p->address));
        g_strlcpy(p->reading.controller, d->controller, sizeof(p->reading.controller));
        p->reading.handle = d->handle;
        busy = TRUE;
        g_subprocess_communicate_utf8_async(worker, NULL, NULL, finished, p);
        return;
    }
    g_dbus_method_invocation_return_dbus_error(
        call, BUS ".Disconnected", "Requires an encrypted Classic Bluetooth connection");
}

static void acquired(GDBusConnection *bus, const char *name, gpointer data)
{
    static const GDBusInterfaceVTable vtable = {.method_call = method};
    GDBusNodeInfo *node = data;
    if (!g_dbus_connection_register_object(bus, PATH, node->interfaces[0], &vtable, NULL, NULL,
                                           NULL))
        errx(1, "Cannot register D-Bus object");
}

static void lost(GDBusConnection *bus, const char *name, gpointer data) { g_main_loop_quit(loop); }

int main(int argc, char **argv)
{
    program = argv[0];
    if (argc == 3 && !strcmp(argv[1], "--probe")) {
        bdaddr_t addr;
        if (!bt_aton(argv[2], &addr))
            return 1;
        int n = battery(addr);
        if (n < 0)
            return 1;
        printf("%d\n", n);
        return 0;
    }
    devices = g_ptr_array_new_with_free_func(destroy_device);
    readings = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    if (argc == 2 && !strcmp(argv[1], "--status")) {
        GVariant *v = snapshot();
        if (!v)
            errx(1, "%s", g_strerror(failure));
        puts(g_variant_print(v, TRUE));
        return 0;
    }
    g_autoptr(GDBusNodeInfo) node = g_dbus_node_info_new_for_xml(xml, NULL);
    loop = g_main_loop_new(NULL, FALSE);
    guint owner = g_bus_own_name(G_BUS_TYPE_SESSION, BUS, G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE,
                                 acquired, NULL, lost, node, NULL);
    g_main_loop_run(loop);
    g_bus_unown_name(owner);
    return 0;
}
