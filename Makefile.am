SUBDIRS = lout dw dlib dpip lunasvg src doc dpid dpi test

dist_bin_SCRIPTS = vibedillo-install-hyphenation

EXTRA_DIST = README.md Doxyfile vibedillorc install-dpi-local d_size.h

sysconf_DATA = vibedillorc

desktopdir = $(datadir)/applications
desktop_DATA = vibedillo.desktop

appicon16dir = $(datadir)/icons/hicolor/16x16/apps/
appicon16_DATA = icons/16x16/vibedillo.png

appicon22dir = $(datadir)/icons/hicolor/22x22/apps/
appicon22_DATA = icons/22x22/vibedillo.png

appicon24dir = $(datadir)/icons/hicolor/24x24/apps/
appicon24_DATA = icons/24x24/vibedillo.png

appicon32dir = $(datadir)/icons/hicolor/32x32/apps/
appicon32_DATA = icons/32x32/vibedillo.png

appicon48dir = $(datadir)/icons/hicolor/48x48/apps/
appicon48_DATA = icons/48x48/vibedillo.png

appicon64dir = $(datadir)/icons/hicolor/64x64/apps/
appicon64_DATA = icons/64x64/vibedillo.png

appicon128dir = $(datadir)/icons/hicolor/128x128/apps/
appicon128_DATA = icons/128x128/vibedillo.png

appicon256dir = $(datadir)/icons/hicolor/256x256/apps/
appicon256_DATA = icons/256x256/vibedillo.png

APPICONS = $(appicon16_DATA) $(appicon22_DATA) $(appicon24_DATA) \
   $(appicon32_DATA) $(appicon48_DATA) $(appicon64_DATA) \
   $(appicon128_DATA) $(appicon256_DATA)

EXTRA_DIST += $(desktop_DATA) $(APPICONS)
