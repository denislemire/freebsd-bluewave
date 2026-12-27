# SPDX-License-Identifier: BSD-2-Clause
PREFIX?=	${HOME}/.local
LOCALBASE?=	/usr/local
CFLAGS+=	-Wall -Wextra -Wno-unused-parameter -DL2CAP_SOCKET_CHECKED
EXT=		share/gnome-shell/extensions/bluewave@denislemire.github.io
DBUS=		share/dbus-1/services/org.freebsd.Bluewave1.service
DESKTOP=	share/applications/org.freebsd.Bluewave.desktop
ROOT=		${DESTDIR}${PREFIX}
DOMAIN=		freebsd-bluewave
LINGUAS!=	cat po/LINGUAS
SOURCES=	app.c service.c extension/extension.js bluewave.desktop.in

all: bluewaved bluewave bluewave.desktop ${LINGUAS:%=locale/%/LC_MESSAGES/${DOMAIN}.mo}

bluewaved: service.c hfp.c bluewave.h
	${CC} ${CPPFLAGS} ${CFLAGS} -o $@ service.c hfp.c ${LDFLAGS} -lbluetooth `pkg-config --cflags --libs gio-2.0`

bluewave: app.c bluewave.h paths.h
	${CC} ${CPPFLAGS} ${CFLAGS} -o $@ app.c ${LDFLAGS} `pkg-config --cflags --libs libadwaita-1`

paths.h: FORCE
	printf '%s\n' '#define PREFIX "${PREFIX}"' '#define LOCALBASE "${LOCALBASE}"' > paths.h.tmp
	cmp -s paths.h.tmp paths.h || mv paths.h.tmp paths.h
	rm -f paths.h.tmp

.for l in ${LINGUAS}
locale/$l/LC_MESSAGES/${DOMAIN}.mo: po/$l.po
	mkdir -p ${@D}
	msgfmt --check --statistics -o $@ po/$l.po
.endfor

bluewave.desktop: bluewave.desktop.in po/LINGUAS ${LINGUAS:%=po/%.po}
	msgfmt --desktop --template=bluewave.desktop.in -d po -o $@

# Service errors are plain English on the bus and translated by the app and extension.
update-po:
	xgettext --from-code=UTF-8 --add-location=file --package-name=${DOMAIN} \
		--msgid-bugs-address=https://github.com/denislemire/freebsd-bluewave/issues \
		--keyword=_ --keyword=C_:1c,2 --keyword=g_dbus_method_invocation_return_dbus_error:3 \
		-o po/${DOMAIN}.pot ${SOURCES}
.for l in ${LINGUAS}
	msgmerge --quiet --update --backup=none --add-location=file po/$l.po po/${DOMAIN}.pot
.endfor

install: all
	mkdir -p "${ROOT}/bin" "${ROOT}/libexec" "${ROOT}/${EXT}" "${ROOT}/${DBUS:H}" "${ROOT}/${DESKTOP:H}"
	install -m 755 bluewave "${ROOT}/bin/"
	install -m 755 bluewaved "${ROOT}/libexec/"
	sed 's|@LOCALBASE@|${LOCALBASE}|g' bluewave-pairings > "${ROOT}/libexec/bluewave-pairings"
	chmod 755 "${ROOT}/libexec/bluewave-pairings"
	install -m 644 extension/metadata.json "${ROOT}/${EXT}/"
	sed 's|@PREFIX@|${PREFIX}|g' extension/extension.js > "${ROOT}/${EXT}/extension.js"
	printf '%s\n' '[D-BUS Service]' 'Name=org.freebsd.Bluewave1' 'Exec="${PREFIX}/libexec/bluewaved"' > "${ROOT}/${DBUS}"
	sed 's|@PREFIX@|${PREFIX}|g' bluewave.desktop > "${ROOT}/${DESKTOP}"
	chmod 644 "${ROOT}/${DBUS}" "${ROOT}/${DESKTOP}" "${ROOT}/${EXT}/extension.js"
.for l in ${LINGUAS}
	mkdir -p "${ROOT}/share/locale/$l/LC_MESSAGES"
	install -m 644 locale/$l/LC_MESSAGES/${DOMAIN}.mo "${ROOT}/share/locale/$l/LC_MESSAGES/"
.endfor
# Shell reads a per-user extension's catalogs from its own locale directory.
	ln -sfn ../../../locale "${ROOT}/${EXT}/locale"

enable:
	gjs enable.js

test: all
	${CC} ${CPPFLAGS} ${CFLAGS} -o test-hfp test-hfp.c ${LDFLAGS} -lbluetooth `pkg-config --cflags --libs gio-2.0`
	./test-hfp
	sh tests.sh

clean:
	rm -f bluewave bluewaved bluewave.desktop test-hfp paths.h paths.h.tmp po/${DOMAIN}.pot
	rm -rf locale

FORCE: .PHONY
