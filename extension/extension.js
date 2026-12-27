// SPDX-License-Identifier: BSD-2-Clause
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import St from 'gi://St';
import {Extension, gettext as _, ngettext} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import {QuickMenuToggle, SystemIndicator} from 'resource:///org/gnome/shell/ui/quickSettings.js';

const BUS = 'org.freebsd.Bluewave1';
const PATH = '/org/freebsd/Bluewave1';
const ICON = 'bluetooth-symbolic';
// The service reports errors in English. An empty msgid would return the catalog header.
const localized = text => text ? _(text) : text;

const BluewaveToggle = GObject.registerClass(class BluewaveToggle extends QuickMenuToggle {
    _init() {
        super._init({title: _('Bluetooth'), subtitle: _('Checking…'), iconName: ICON, toggleMode: false});
        this.menu.setHeader(ICON, _('Bluetooth'), 'Bluewave');
        this.connect('clicked', () => this.menu.open());
    }
});

const BluewaveIndicator = GObject.registerClass(class BluewaveIndicator extends SystemIndicator {
    _init() {
        super._init();
        this.icon = this._addIndicator();
        this.icon.icon_name = 'bluetooth-active-symbolic';
        this.icon.visible = false;
        this.toggle = new BluewaveToggle();
        this.quickSettingsItems.push(this.toggle);
    }
});

export default class BluewaveExtension extends Extension {
    enable() {
        this._cancel = new Gio.Cancellable();
        this._indicator = new BluewaveIndicator();
        Main.panel.statusArea.quickSettings.addExternalIndicator(this._indicator);
        this._indicator.toggle.menu.connect('open-state-changed', (_, open) => {
            if (open) this._refresh();
        });
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 15, () => {
            this._refresh();
            return GLib.SOURCE_CONTINUE;
        });
        this._refresh();
    }

    async _call(method, params, signature) {
        const response = await Gio.DBus.session.call(BUS, PATH, BUS, method, params,
            new GLib.VariantType(signature), Gio.DBusCallFlags.NONE, 15000, this._cancel);
        return response.deepUnpack();
    }

    async _refresh() {
        if (this._pending) return;
        const cancel = this._cancel;
        this._pending = true;
        try {
            const snapshot = await this._call('Snapshot', null, '(asa(sssbbbix))');
            if (this._cancel === cancel) this._render(...snapshot);
        } catch (error) {
            if (this._cancel === cancel) {
                console.error(error);
                this._render([], [], _('Service unavailable'));
            }
        } finally {
            if (this._cancel === cancel) this._pending = false;
        }
    }

    async _check(address, name) {
        const cancel = this._cancel;
        this._checking = address;
        this._refresh();
        try {
            const [value] = await this._call('CheckBattery', new GLib.Variant('(s)', [address]), '(i)');
            if (this._cancel === cancel) Main.notify(name, _('Battery level · %d%%').format(value));
        } catch (error) {
            if (this._cancel === cancel) {
                Gio.DBusError.strip_remote_error(error);
                Main.notify('Bluewave', localized(error.message));
            }
        } finally {
            if (this._cancel === cancel) {
                this._checking = null;
                this._refresh();
            }
        }
    }

    _render(nodes, devices, error = null) {
        const {toggle, icon} = this._indicator;
        const connected = devices.filter(d => d[2]);
        const paired = devices.filter(d => !d[2] && d[4]);
        const saved = devices.filter(d => !d[2] && !d[4]);
        toggle.checked = nodes.length > 0;
        icon.visible = connected.length > 0;
        if (connected.length === 1) {
            const [, name, , , , , level] = connected[0];
            toggle.subtitle = level < 0 ? name : `${name} · ${level}%`;
        } else {
            toggle.subtitle = error ?? (!nodes.length ? _('No adapter') :
                connected.length ? ngettext('%d connected', '%d connected', connected.length)
                    .format(connected.length) : _('Not connected'));
        }
        const menu = toggle.menu;
        const key = JSON.stringify([devices, error, nodes, this._checking, Math.floor(Date.now() / 60000)]);
        if (key === this._key) return;
        this._key = key;
        menu.removeAll();
        for (const [title, group] of [[_('Connected'), connected], [_('Paired'), paired], [_('Saved'), saved]]) {
            if (!group.length) continue;
            menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem(title));
            for (const [address, name, , , , eligible, level, timestamp] of group.slice(0, 8)) {
                const row = new PopupMenu.PopupMenuItem(name);
                if (eligible) {
                    const minutes = Math.max(0, Math.floor((Date.now() / 1000 - timestamp) / 60));
                    const age = minutes ? _('%dm ago').format(minutes) : _('just now');
                    const text = this._checking === address ? _('Checking…') :
                        level < 0 ? _('Check battery') : `${level}% · ${age}`;
                    row.add_child(new St.Label({text, x_expand: true, x_align: 2, y_align: 2}));
                    row.connect('activate', () => this._check(address, name));
                    row.setSensitive(!this._checking);
                } else {
                    row.connect('activate', () => this._open());
                }
                menu.addMenuItem(row);
            }
        }
        if (!devices.length)
            menu.addMenuItem(new PopupMenu.PopupMenuItem(error ?? toggle.subtitle, {reactive: false}));
        menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        menu.addAction(_('Bluetooth Settings…'), () => this._open());
    }

    _open() {
        const path = '@PREFIX@/bin/bluewave';
        Gio.Subprocess.new([path], Gio.SubprocessFlags.NONE);
        Main.panel.closeQuickSettings();
    }

    disable() {
        this._key = null;
        this._cancel.cancel();
        this._cancel = null;
        GLib.source_remove(this._timer);
        this._indicator.quickSettingsItems.forEach(item => item.destroy());
        this._indicator.destroy();
        this._indicator = null;
        this._pending = false;
        this._checking = null;
    }
}
