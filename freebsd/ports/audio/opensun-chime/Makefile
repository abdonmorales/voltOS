PORTNAME=	opensun-chime
PORTVERSION=	2026.12
PORTREVISION=	1
CATEGORIES=	audio
DISTFILES=	# none: the files are in the OpenSun OS repository

MAINTAINER=	abdonm@cs.utexas.edu
COMMENT=	OpenSun OS startup chime
WWW=		https://github.com/abdonmorales/voltOS

LICENSE=	MIT

# canberra-gtk-play (only in the GTK 2 flavour of libcanberra) plays the
# chime through OSS, FreeBSD's own sound system; the script prefers pw-play
# or paplay where they are installed.
RUN_DEPENDS=	canberra-gtk-play:audio/libcanberra-gtk2

NO_ARCH=	yes
NO_BUILD=	yes

# The chime, its script and its autostart entry are shared with the Arch
# package (packages/opensun-chime), so both systems ship the same chime.
VOLTOS_SRC?=	${.CURDIR}/../../../../packages/${PORTNAME}

PLIST_FILES=	bin/voltos-startup-chime \
		etc/xdg/autostart/voltos-startup-chime.desktop \
		share/sounds/voltos/startup-chime.ogg

do-install:
	${MKDIR} ${STAGEDIR}${PREFIX}/share/sounds/voltos \
		${STAGEDIR}${PREFIX}/etc/xdg/autostart
	${INSTALL_DATA} ${VOLTOS_SRC}/startup-chime.ogg \
		${STAGEDIR}${PREFIX}/share/sounds/voltos/startup-chime.ogg
	${SED} -e 's|/usr/share/sounds/|${PREFIX}/share/sounds/|g' \
		${VOLTOS_SRC}/voltos-startup-chime \
		> ${STAGEDIR}${PREFIX}/bin/voltos-startup-chime
	${CHMOD} 755 ${STAGEDIR}${PREFIX}/bin/voltos-startup-chime
	${INSTALL_DATA} ${VOLTOS_SRC}/voltos-startup-chime.desktop \
		${STAGEDIR}${PREFIX}/etc/xdg/autostart/voltos-startup-chime.desktop

.include <bsd.port.mk>
