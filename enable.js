// SPDX-License-Identifier: BSD-2-Clause
const {Gio} = imports.gi;
const settings = new Gio.Settings({schema_id: 'org.gnome.shell'});
const uuid = 'bluewave@denislemire.github.io';
const enabled = settings.get_strv('enabled-extensions');
const disabled = settings.get_strv('disabled-extensions');
if (disabled.includes(uuid))
    settings.set_strv('disabled-extensions', disabled.filter(id => id !== uuid));
if (!enabled.includes(uuid))
    settings.set_strv('enabled-extensions', [...enabled, uuid]);
Gio.Settings.sync();
