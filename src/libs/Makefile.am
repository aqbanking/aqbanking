DIST_SUBDIRS=cli aqbanking aqbankingpp plugins
SUBDIRS=cli aqbanking plugins

AM_CPPFLAGS = $(gwenhywfar_includes) -I$(aqbanking_symlinkdir)


lib_LTLIBRARIES=libaqbanking.la

libaqbanking_la_SOURCES= dummy.c
libaqbanking_la_LDFLAGS = -no-undefined -version-info @AQBANKING_SO_CURRENT@:@AQBANKING_SO_REVISION@:@AQBANKING_SO_AGE@
libaqbanking_la_LIBADD= $(gwenhywfar_libs) $(gmp_libs) $(i18n_libs) $(AQEBICS_LIBS) \
  aqbanking/libaqbanking_base.la \
  plugins/libabplugins.la \
  cli/libaqcli.la



noinst_PROGRAMS = testlib ab_value_test
check_LTLIBRARIES = libaqbanking_test.la
check_PROGRAMS = core_security_test

# Build and link a test program to verify the linker flags
testlib_SOURCES = testlib.c
testlib_LDADD = libaqbanking.la $(gwenhywfar_libs)

# Another test program to verify the parsing of decimal numbers
ab_value_test_SOURCES = ab-value-test.c
ab_value_test_LDADD = libaqbanking.la $(gwenhywfar_libs)

# Combined convenience archive for internal security regression tests
libaqbanking_test_la_SOURCES = dummy.c
libaqbanking_test_la_LIBADD = \
  aqbanking/libaqbanking_base.la \
  plugins/libabplugins.la \
  cli/libaqcli.la

# Security regression test program for core AqBanking & AqHBCI fixes
core_security_test_CPPFLAGS = $(AM_CPPFLAGS) -I$(top_srcdir)/src/libs -I$(top_srcdir)/src/libs/plugins/backends -I$(top_srcdir)/src/libs/plugins/backends/aqhbci -I$(top_builddir)/src/libs/plugins/backends/aqhbci
core_security_test_SOURCES = core-security-test.c
core_security_test_LDADD = \
  libaqbanking_test.la \
  $(gwenhywfar_libs) $(gmp_libs) $(i18n_libs) $(AQEBICS_LIBS)


TESTS = testlib ab_value_test core_security_test



sources:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d sources; \
	done

built_sources:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d built_sources; \
	done ;


typefiles:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d typefiles; \
	done

typedefs:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d typedefs; \
	done


cppcheck:
	for f in $(libaqbanking_la_SOURCES); do \
	  cppcheck --force $$f ; \
	done
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d cppcheck; \
	done


