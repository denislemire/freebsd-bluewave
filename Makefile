# SPDX-License-Identifier: BSD-2-Clause
PREFIX?=	${HOME}/.local
LOCALBASE?=	/usr/local
CFLAGS+=	-Wall -Wextra -Wno-unused-parameter -DL2CAP_SOCKET_CHECKED
EXT=		share/gnome-shell/extensions/bluewave@denislemire.github.io
DBUS=		share/dbus-1/services/org.freebsd.Bluewave1.service
DESKTOP=	share/applications/org.freebsd.Bluewave.desktop
ROOT=		${DESTDIR}${PREFIX}

all: bluewaved bluewave

bluewaved: service.c hfp.c bluewave.h
	${CC} ${CPPFLAGS} ${CFLAGS} -o $@ service.c hfp.c ${LDFLAGS} -lbluetooth `pkg-config --cflags --libs gio-2.0`

bluewave: app.c bluewave.h paths.h
	${CC} ${CPPFLAGS} ${CFLAGS} -o $@ app.c ${LDFLAGS} `pkg-config --cflags --libs libadwaita-1`

paths.h: FORCE
	printf '%s\n' '#define PREFIX "${PREFIX}"' '#define LOCALBASE "${LOCALBASE}"' > paths.h.tmp
	cmp -s paths.h.tmp paths.h || mv paths.h.tmp paths.h
	rm -f paths.h.tmp

install: all
	mkdir -p "${ROOT}/bin" "${ROOT}/libexec" "${ROOT}/${EXT}" "${ROOT}/${DBUS:H}" "${ROOT}/${DESKTOP:H}"
	install -m 755 bluewave "${ROOT}/bin/"
	install -m 755 bluewaved "${ROOT}/libexec/"
	sed 's|@LOCALBASE@|${LOCALBASE}|g' bluewave-pairings > "${ROOT}/libexec/bluewave-pairings"
	chmod 755 "${ROOT}/libexec/bluewave-pairings"
	install -m 644 extension/metadata.json "${ROOT}/${EXT}/"
	sed 's|@PREFIX@|${PREFIX}|g' extension/extension.js > "${ROOT}/${EXT}/extension.js"
	printf '%s\n' '[D-BUS Service]' 'Name=org.freebsd.Bluewave1' 'Exec="${PREFIX}/libexec/bluewaved"' > "${ROOT}/${DBUS}"
	printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=Bluewave' 'Comment=Bluetooth devices and headset batteries' 'Keywords=Bluetooth;Headphones;Battery;' 'Icon=bluetooth-symbolic' 'Categories=Settings;HardwareSettings;' 'Exec="${PREFIX}/bin/bluewave"' > "${ROOT}/${DESKTOP}"
	chmod 644 "${ROOT}/${DBUS}" "${ROOT}/${DESKTOP}" "${ROOT}/${EXT}/extension.js"

enable:
	gjs enable.js

test: all
	${CC} ${CPPFLAGS} ${CFLAGS} -o test-hfp test-hfp.c ${LDFLAGS} -lbluetooth `pkg-config --cflags --libs gio-2.0`
	./test-hfp
	sh tests.sh

clean:
	rm -f bluewave bluewaved test-hfp paths.h paths.h.tmp

FORCE: .PHONY
