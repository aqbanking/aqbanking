/***************************************************************************
 * Regression tests for AqFinTS session log redaction (s_log.c).           *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <gwenhywfar/buffer.h>
#include <gwenhywfar/db.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/syncio_memory.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


/* Minimal stubs for AQFINTS_SESSION accessors used by s_log.c so this test
 * builds and executes under make check regardless of --with-backends. */
#define AQFINTS_SESSION_H
#define AQFINTS_PARSER_H
#define AQFINTS_LOGDOMAIN "aqfints"

typedef struct AQFINTS_SESSION {
  const char *logFile;
  int hbciVersion;
  const char *appRegKey;
  const char *appVersion;
} AQFINTS_SESSION;

static const char *AQFINTS_Session_GetLogFile(const AQFINTS_SESSION *sess)
{
  return sess ? sess->logFile : NULL;
}

static int AQFINTS_Session_GetHbciVersion(const AQFINTS_SESSION *sess)
{
  return sess ? sess->hbciVersion : 0;
}

static const char *AQFINTS_Session_GetAppRegKey(const AQFINTS_SESSION *sess)
{
  return sess ? sess->appRegKey : NULL;
}

static const char *AQFINTS_Session_GetAppVersion(const AQFINTS_SESSION *sess)
{
  return sess ? sess->appVersion : NULL;
}

void AQFINTS_Session_LogMessage(AQFINTS_SESSION *sess,
                                const uint8_t *ptrLogData,
                                uint32_t lenLogData,
                                int rec,
                                int crypt);

#include "backends/aqfints/libaqfints/session/s_log.c"


static int g_failures=0;


#define CHECK_EXPR(expr) \
  do { \
    if (!(expr)) { \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, (int)__LINE__, #expr); \
      g_failures++; \
    } \
  } while (0)


static int _runRedactor(const uint8_t *input, uint32_t inputLen, GWEN_BUFFER *outBuf)
{
  GWEN_SYNCIO *sio;
  int rv;

  GWEN_Buffer_Reset(outBuf);
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);
  if (sio==NULL)
    return GWEN_ERROR_MEMORY_FULL;
  rv=_logRedactedBuffer(input, inputLen, sio, 0);
  GWEN_SyncIo_free(sio);
  return rv;
}


static int _readFileToBuffer(const char *path, GWEN_BUFFER *outBuf)
{
  FILE *fp;
  char chunk[256];
  size_t n;

  GWEN_Buffer_Reset(outBuf);
  fp=fopen(path, "rb");
  if (fp==NULL)
    return -1;
  while ((n=fread(chunk, 1, sizeof(chunk), fp))>0) {
    GWEN_Buffer_AppendBytes(outBuf, chunk, (uint32_t)n);
  }
  fclose(fp);
  return 0;
}


int main(int argc, char **argv)
{
  GWEN_BUFFER *out;
  const char *s;
  int rv;

  (void)argc;
  (void)argv;

  if (GWEN_Init()!=0)
    return 1;

  out=GWEN_Buffer_new(0, 512, 0, 1);
  CHECK_EXPR(out!=NULL);
  if (out==NULL) {
    GWEN_Fini();
    return 1;
  }

  /* 1. Unanchored @200@ in text field before HNSHA must not suppress redaction */
  {
    const char *msg="HKCCS:3:1+ref+Order @200@ EUR'HNSHA:4:2+ref++MYPIN:MYTAN'";

    rv=_runRedactor((const uint8_t *)msg, (uint32_t)strlen(msg), out);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(rv==0);
    CHECK_EXPR(strstr(s, "Order @200@ EUR")!=NULL);
    CHECK_EXPR(strstr(s, "MYPIN")==NULL);
    CHECK_EXPR(strstr(s, "MYTAN")==NULL);
  }

  /* 2. Malformed HNVSD with trailing fields after @0@ must fail closed */
  {
    const char *msg="HNVSD:999:1+@0@+HNSHA:4:2+ref++SECRET_PIN'";

    rv=_runRedactor((const uint8_t *)msg, (uint32_t)strlen(msg), out);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(rv==0);
    CHECK_EXPR(strstr(s, "SECRET_PIN")==NULL);
    CHECK_EXPR(strstr(s, "HNSHA")==NULL);
  }

  /* 3. Malformed HNVSD with extra prefix before +@0@ must fail closed */
  {
    const char *msg="HNVSD:999:1+SECRET_PREFIX+@0@'";

    rv=_runRedactor((const uint8_t *)msg, (uint32_t)strlen(msg), out);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(rv==0);
    CHECK_EXPR(strstr(s, "SECRET_PREFIX")==NULL);
  }

  /* 4. Valid nested HNVSD containing anchored binary @len@ quote before HNSHA */
  {
    const char *inner="HNSHK:2:4+PIN:1'HKCCS:3:1+@11@xml ' quote'HNSHA:5:2+ref++Super?'Pin:654321'";
    char wrapped[512];
    int n;

    n=snprintf(wrapped, sizeof(wrapped), "HNHBK:1:3+000000000100'HNVSD:999:1+@%u@%s'HNHBS:6:1+1'",
               (unsigned int)strlen(inner), inner);
    rv=_runRedactor((const uint8_t *)wrapped, (uint32_t)n, out);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(rv==0);
    CHECK_EXPR(strstr(s, "xml ' quote")!=NULL);
    CHECK_EXPR(strstr(s, "Super")==NULL);
    CHECK_EXPR(strstr(s, "Pin")==NULL);
    CHECK_EXPR(strstr(s, "654321")==NULL);
  }

  /* 5. HNSHA with binary signature ending in '?' before +PIN:TAN must redact PIN/TAN */
  {
    const char *msg="HNSHA:4:2+ref+@3@ab?+MYPIN:MYTAN'";

    rv=_runRedactor((const uint8_t *)msg, (uint32_t)strlen(msg), out);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(rv==0);
    CHECK_EXPR(strstr(s, "MYPIN")==NULL);
    CHECK_EXPR(strstr(s, "MYTAN")==NULL);
  }

  /* 6. Truncated/overflowed anchored @9999@ before HNSHA must fail closed */
  {
    const char *msg="HKCCS:3:1+@9999@HNSHA:5:2+ref++LeakMeSecret'";

    rv=_runRedactor((const uint8_t *)msg, (uint32_t)strlen(msg), out);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(rv==0);
    CHECK_EXPR(strstr(s, "LeakMeSecret")==NULL);
  }

  /* 7. HKPAE / DKPAE with ?-escapes and embedded NUL byte inside PIN */
  {
    const char msg[]="HKPAE:4:1+old?'pin+new?+pin'DKPAE:5:1+ab\0cd+ef'";
    uint32_t msgLen=(uint32_t)(sizeof(msg)-1);
    const char *raw;
    uint32_t rawLen;
    uint32_t i;

    rv=_runRedactor((const uint8_t *)msg, msgLen, out);
    CHECK_EXPR(rv==0);
    raw=GWEN_Buffer_GetStart(out);
    rawLen=GWEN_Buffer_GetUsedBytes(out);
    for (i=0; i+1<rawLen; i++) {
      CHECK_EXPR(!(raw[i]=='o' && raw[i+1]=='l'));
      CHECK_EXPR(!(raw[i]=='n' && raw[i+1]=='e'));
      CHECK_EXPR(!(raw[i]=='a' && raw[i+1]=='b'));
      CHECK_EXPR(!(raw[i]=='c' && raw[i+1]=='d'));
      CHECK_EXPR(!(raw[i]=='e' && raw[i+1]=='f'));
    }
  }

  /* 8. End-to-end AQFINTS_Session_LogMessage file logging + NULL buffer guard */
  {
    char logPath[256];
    AQFINTS_SESSION sess;
    const char *msg="HKCCS:3:1+ref+Order @200@ EUR'HNSHA:4:2+ref++FilePin:FileTan'";

    snprintf(logPath, sizeof(logPath), "/tmp/aqfints-slog-test-%lu.log", (unsigned long)getpid());
    unlink(logPath);

    sess.logFile=logPath;
    sess.hbciVersion=300;
    sess.appRegKey="testapp";
    sess.appVersion="1.0";

    /* NULL buffer with non-zero length must be safely ignored */
    AQFINTS_Session_LogMessage(&sess, NULL, 10, 0, 0);
    CHECK_EXPR(access(logPath, F_OK)!=0);

    AQFINTS_Session_LogMessage(&sess, (const uint8_t *)msg, (uint32_t)strlen(msg), 0, 0);
    CHECK_EXPR(_readFileToBuffer(logPath, out)==0);
    s=GWEN_Buffer_GetStart(out);
    CHECK_EXPR(strstr(s, "Order @200@ EUR")!=NULL);
    CHECK_EXPR(strstr(s, "FilePin")==NULL);
    CHECK_EXPR(strstr(s, "FileTan")==NULL);
    unlink(logPath);
  }

  GWEN_Buffer_free(out);
  GWEN_Fini();
  return g_failures ? 1 : 0;
}
