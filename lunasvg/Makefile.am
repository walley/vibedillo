AUTOMAKE_OPTIONS = subdir-objects

AM_CPPFLAGS = \
	-I$(top_srcdir)/lunasvg/include \
	-I$(top_srcdir)/lunasvg/plutovg/include

AM_CFLAGS = -w
AM_CXXFLAGS = -std=c++17 -w

noinst_LIBRARIES = liblunasvg.a

liblunasvg_a_SOURCES = \
	include/lunasvg.h \
	source/graphics.cpp \
	source/graphics.h \
	source/lunasvg.cpp \
	source/svgelement.cpp \
	source/svgelement.h \
	source/svggeometryelement.cpp \
	source/svggeometryelement.h \
	source/svglayoutstate.cpp \
	source/svglayoutstate.h \
	source/svgpaintelement.cpp \
	source/svgpaintelement.h \
	source/svgparser.cpp \
	source/svgparserutils.h \
	source/svgproperty.cpp \
	source/svgproperty.h \
	source/svgrenderstate.cpp \
	source/svgrenderstate.h \
	source/svgtextelement.cpp \
	source/svgtextelement.h \
	plutovg/include/plutovg.h \
	plutovg/source/plutovg-blend.c \
	plutovg/source/plutovg-canvas.c \
	plutovg/source/plutovg-font.c \
	plutovg/source/plutovg-ft-math.c \
	plutovg/source/plutovg-ft-math.h \
	plutovg/source/plutovg-ft-raster.c \
	plutovg/source/plutovg-ft-raster.h \
	plutovg/source/plutovg-ft-stroker.c \
	plutovg/source/plutovg-ft-stroker.h \
	plutovg/source/plutovg-ft-types.h \
	plutovg/source/plutovg-matrix.c \
	plutovg/source/plutovg-paint.c \
	plutovg/source/plutovg-path.c \
	plutovg/source/plutovg-private.h \
	plutovg/source/plutovg-rasterize.c \
	plutovg/source/plutovg-stb-image.h \
	plutovg/source/plutovg-stb-image-write.h \
	plutovg/source/plutovg-stb-truetype.h \
	plutovg/source/plutovg-surface.c \
	plutovg/source/plutovg-utils.h

EXTRA_DIST = LICENSE.lunasvg LICENSE.plutovg
