AM_CPPFLAGS = -I$(top_srcdir)/src/libs -I$(top_builddir)/src/libs $(gwenhywfar_includes) -I$(srcdir)/.. $(GWENGUI_GTK2_CFLAGS) $(GTK2_CFLAGS)


if WITH_GWENGUI_GTK2
noinst_PROGRAMS=abtest imptest test-dlg-setup
else
noinst_PROGRAMS=abtest imptest
endif

abtest_SOURCES=abtest.c
abtest_LDADD = $(aqbanking_internal_libs) $(gwenhywfar_libs)

imptest_SOURCES=imptest.c
imptest_LDADD = $(aqbanking_internal_libs) $(gwenhywfar_libs)


if WITH_GWENGUI_GTK2
test_dlg_setup_SOURCES = test-dlg-setup.c
test_dlg_setup_LDADD = \
  $(aqbanking_internal_libs) \
  $(gwenhywfar_libs) \
  $(GWENGUI_GTK2_LIBS) \
  $(GTK2_LIBS)
endif

check_LTLIBRARIES = libfints_imex_test.la
libfints_imex_test_la_SOURCES =
libfints_imex_test_la_LIBADD = \
  $(top_builddir)/src/libs/aqbanking/libaqbanking_base.la \
  $(top_builddir)/src/libs/plugins/libabplugins.la \
  $(top_builddir)/src/libs/cli/libaqcli.la

check_PROGRAMS = fints_imex_security_test
fints_imex_security_test_SOURCES = fints-imex-security-test.c
fints_imex_security_test_CPPFLAGS = $(AM_CPPFLAGS) \
  -I$(top_srcdir)/src/libs \
  -I$(top_srcdir)/src/libs/plugins/backends \
  -I$(top_srcdir)/src/libs/plugins/backends/aqhbci \
  -I$(top_builddir)/src/libs/plugins/backends/aqhbci \
  -I$(top_srcdir)/src/libs/plugins/parsers/swift
fints_imex_security_test_LDADD = \
  libfints_imex_test.la \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift_tag.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift940.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift940_25.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift940_60.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift940_61.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift940_86.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift940_ns.lo \
  $(top_builddir)/src/libs/plugins/parsers/swift/swift535.lo \
  $(gwenhywfar_libs) $(gmp_libs) $(i18n_libs) $(AQEBICS_LIBS)

TESTS = fints_imex_security_test

EXTRA_DIST = test-dlg-setup.c

#cpptest_SOURCES=cpptest.cpp
#cpptest_LDADD = $(aqbanking_internal_libs) $(top_builddir)/src/libs/aqbanking++/libaqbankingpp.la $(gwenhywfar_libs) -lstdc++

sources:
	for f in $(abtest_la_SOURCES); do \
	  echo $(subdir)/$$f >>$(top_srcdir)/i18nsources; \
	done

built_sources:


cppcheck:

typefiles:

typedefs:

