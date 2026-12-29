AM_CPPFLAGS = \
	-I$(top_srcdir)

downloadsdir = $(libdir)/vibedillo/dpi/downloads
ftpdir = $(libdir)/vibedillo/dpi/ftp
cookiesdir = $(libdir)/vibedillo/dpi/cookies
downloads_PROGRAMS = downloads.dpi
ftp_PROGRAMS = ftp.filter.dpi
cookies_PROGRAMS = cookies.dpi

downloads_dpi_LDADD = @FLTK_LIBS@ \
	$(top_builddir)/dpip/libDpip.a \
	$(top_builddir)/dlib/libDlib.a
ftp_filter_dpi_LDADD = \
	$(top_builddir)/dpip/libDpip.a \
	$(top_builddir)/dlib/libDlib.a
cookies_dpi_LDADD = \
	$(top_builddir)/dpip/libDpip.a \
	$(top_builddir)/dlib/libDlib.a

downloads_dpi_CXXFLAGS = @FLTK_CXXFLAGS@

downloads_dpi_SOURCES = downloads.cc dpiutil.c dpiutil.h
ftp_filter_dpi_SOURCES = ftp.c dpiutil.c dpiutil.h
cookies_dpi_SOURCES = cookies.c dpiutil.c dpiutil.h
