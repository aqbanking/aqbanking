SUBDIRS=parsers imexporters bankinfo backends


noinst_LTLIBRARIES=libabplugins.la
libabplugins_la_SOURCES=dummy.c
libabplugins_la_LIBADD=\
  backends/libabbackends.la \
  bankinfo/libabbankinfo.la \
  imexporters/libabimexporters.la

check_LTLIBRARIES = libimex_vop_key_test.la
libimex_vop_key_test_la_SOURCES = dummy.c
libimex_vop_key_test_la_LIBADD = \
  $(top_builddir)/src/libs/aqbanking/libaqbanking_base.la \
  libabplugins.la \
  $(top_builddir)/src/libs/cli/libaqcli.la

check_PROGRAMS = imex_vop_key_security_test aqfints_slog_security_test aqfints_session_security_test
imex_vop_key_security_test_SOURCES = imex-vop-key-security-test.c
imex_vop_key_security_test_CPPFLAGS = $(AM_CPPFLAGS) \
  $(gwenhywfar_includes) \
  -I$(aqbanking_symlinkdir) \
  -I$(top_srcdir)/src/libs \
  -I$(top_srcdir)/src/libs/plugins/backends \
  -I$(top_srcdir)/src/libs/plugins/backends/aqhbci \
  -I$(top_builddir)/src/libs/plugins/backends/aqhbci \
  -I$(top_srcdir)/src/libs/plugins/backends/aqfints \
  -I$(top_builddir)/src/libs/plugins/backends/aqfints \
  -DERI2_XML_SRC=\"$(abs_srcdir)/imexporters/eri2/eriformat.xml\"
imex_vop_key_security_test_LDADD = \
  libimex_vop_key_test.la \
  $(gwenhywfar_libs) $(gmp_libs) $(i18n_libs) $(AQEBICS_LIBS)

aqfints_slog_security_test_SOURCES = aqfints-slog-security-test.c
aqfints_slog_security_test_CPPFLAGS = $(AM_CPPFLAGS) \
  $(gwenhywfar_includes) \
  -I$(aqbanking_symlinkdir) \
  -I$(top_srcdir)/src/libs \
  -I$(top_builddir)/src/libs \
  -I$(top_srcdir)/src/libs/plugins/backends/aqfints
aqfints_slog_security_test_LDADD = $(gwenhywfar_libs)

aqfints_session_security_test_SOURCES = aqfints-session-security-test.c
aqfints_session_security_test_CPPFLAGS = $(AM_CPPFLAGS) \
  $(gwenhywfar_includes) \
  -I$(aqbanking_symlinkdir) \
  -I$(top_srcdir)/src/libs \
  -I$(top_builddir)/src/libs \
  -I$(top_srcdir)/src/libs/plugins/backends/aqfints
aqfints_session_security_test_LDADD = $(gwenhywfar_libs)

TESTS = imex_vop_key_security_test aqfints_slog_security_test aqfints_session_security_test



sources:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d sources; \
	done


built_sources:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d built_sources; \
	done ;


cppcheck:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d cppcheck; \
	done


typefiles:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d typefiles; \
	done

typedefs:
	for d in $(SUBDIRS); do \
	  $(MAKE) -C $$d typedefs; \
	done

