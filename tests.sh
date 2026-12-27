#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
set -eu
cache=$(mktemp -d)
trap 'rm -rf "$cache/stage"; rm -f "$cache/bluewave/paired" "$cache/error"; rmdir "$cache/bluewave" "$cache"' EXIT
export XDG_CACHE_HOME="$cache"
mkdir "$cache/bluewave"
filter=$(sed -n '/^    NF ==/,/print tolower/p' bluewave-pairings)
printf '%s\n' 'AA:BB:CC:DD:EE:FF 00000000000000000000000000000000' 'invalid record' |
    /usr/bin/awk "$filter" > "$cache/bluewave/paired"
test "$(cat "$cache/bluewave/paired")" = aa:bb:cc:dd:ee:ff
# The extension must find the installed catalog through its own directory.
make DESTDIR="$cache/stage" install >/dev/null
share=$(make DESTDIR="$cache/stage" -V ROOT)/share
translate() {
    env -u LANGUAGE LC_ALL=pt_BR.UTF-8 \
        TEXTDOMAINDIR="$share/gnome-shell/extensions/bluewave@denislemire.github.io/locale" \
        gettext -d freebsd-bluewave "$1"
}
test "$(translate 'Paired devices')" = 'Dispositivos pareados'
test "$(translate 'Bluetooth Settings…')" = 'Configurações de Bluetooth…'
test "$(translate 'Another check is in progress')" = 'Já há outra verificação em andamento'
test "$(translate 'Headset did not report a battery level')" = 'O fone não informou o nível da bateria'
grep -q '^Comment\[pt_BR\]=Dispositivos Bluetooth e baterias de fones$' "$share/applications/org.freebsd.Bluewave.desktop"
dbus-run-session -- sh -eu -c '
./bluewaved &
pid=$!
trap "kill $pid" EXIT
gdbus wait --session --timeout 5 org.freebsd.Bluewave1
call() {
    gdbus call --session -d org.freebsd.Bluewave1 -o /org/freebsd/Bluewave1 --method org.freebsd.Bluewave1."$@"
}
call Snapshot | grep -q aa:bb:cc:dd:ee:ff
if call CheckBattery invalid 2>"$XDG_CACHE_HOME/error"; then exit 1; fi
grep -q Bluewave1.Disconnected "$XDG_CACHE_HOME/error"
'
