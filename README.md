# Bluewave

A FreeBSD Bluetooth Quick Settings menu for GNOME Shell 51, with a GTK4/libadwaita app and an unprivileged C service activated on the session bus.

## FreeBSD package

With the BSD³ GNOME 51 repository configured, install `freebsd-bluewave` using pkg. Sign out and back in, then enable Bluewave in Extensions. A previous per-user copy takes precedence over system files. Move the old Bluewave extension, desktop entry and session bus service out of ~/.local/share before switching.

## Build and install

On FreeBSD with the base Bluetooth tools and development headers, install pkgconf, gettext-tools, libadwaita and GNOME Shell. Device setup also uses kgx and sudo. Run as the desktop user.

```sh
make test
make install
make enable
~/.local/bin/bluewave
```

The install targets use the default ~/.local directories. Log out and back in for Shell to discover the extension. When updating, a new session also picks up changes to the D-Bus service. Disable Bluewave in Extensions to hide the tile.

## Use

- Open Bluetooth in Quick Settings to see connections and offline devices. The tile opens the menu and indicates adapter presence. It does not power-cycle the radio.
- Select a connected headset in the menu or press its battery button in the app. The check looks up the Hands-Free service and briefly opens an RFCOMM control connection. This can compete with another hands-free client. Avoid during calls. No audio stream is opened.
- Readings expire after 30 minutes or when a poll observes a changed or closed link. Check again to refresh. Standard HFP battery indicators use percent. Single Apple accessory battery reports use ten steps, displayed at the top of each range. Unsupported devices have no numeric reading. BLE GATT, audio routing, connect/disconnect and forgetting devices are outside this version.
- **Saved** means an entry in /etc/bluetooth/hosts. **Refresh Paired Devices** runs a fixed address filter via sudo in Console. Only addresses from /var/db/hcsecd.keys go into the user's private cache at ~/.cache/bluewave/paired. This is a snapshot of persisted Classic link keys. It can be stale or incomplete. Refresh after pairing or removing devices. Connected devices take precedence over offline lists.
- **Pair New Device** opens FreeBSD bluetooth-config scan in Console via sudo. Follow its prompts. It can edit system Bluetooth configuration and restart services. The app refreshes connections every ten seconds. The extension refreshes on opening and every fifteen seconds.

## Translations

Text follows the session language, with English for anything untranslated. To add a language, append its code to `po/LINGUAS`, then

```sh
make update-po LINGUAS=
msginit --locale=es --input=po/freebsd-bluewave.pot --output-file=po/es.po
```

Edit the new catalog and run `make test`. After changing interface text, `make update-po` refreshes the catalogs.

## Diagnostics

`./bluewaved --status` inspects local devices directly. To include the desktop service's cached readings use

```sh
gdbus call --session -d org.freebsd.Bluewave1 -o /org/freebsd/Bluewave1 --method org.freebsd.Bluewave1.Snapshot
```

The response contains controller names and rows of address, name, controller (empty when offline), address-book membership, paired snapshot membership, battery check eligibility, level (-1 when unknown), and Unix check time. Only encrypted Classic links qualify for a check. Eligibility does not guarantee headset support.

Tests use a private session bus and synthetic pairing data. They read local controller state and never pair devices.
