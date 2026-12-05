/***************************************************************************
    begin       : Fri Dec 04 2026
    copyright   : (C) 2026 by AqBanking Contributors
    email       : security@aqbanking.de

 ***************************************************************************
 *          Please see toplevel file COPYING for license details           *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <aqbanking/banking.h>
#include <aqbanking/banking_be.h>
#include <aqbanking/backendsupport/httpsession.h>
#include <aqbanking/backendsupport/imexporter.h>
#include <aqbanking/backendsupport/imexporter_be.h>
#include <aqbanking/backendsupport/provider_be.h>
#include <aqbanking/backendsupport/user.h>
#include <aqbanking/types/imexporter_accountinfo.h>
#include <aqbanking/types/imexporter_context.h>
#include <aqbanking/types/transaction.h>
#include <aqbanking/types/value.h>

#include <aqbanking/backendsupport/siotlsext.h>

#include "aqbanking/banking_l.h"
#include "aqbanking/backendsupport/provider_l.h"
#include "aqhbci/banking/provider.h"
#include "aqhbci/banking/user_l.h"
#include "aqhbci/joblayer/jobqueue_l.h"
#include "aqhbci/joblayer/jobqueue_dispatch.h"
#include "aqhbci/msglayer/dialog_l.h"
#include "aqhbci/msglayer/hbci_l.h"
#include "aqhbci/msglayer/message_l.h"
#include "plugins/imexporters/camt/camt.h"
#include "plugins/imexporters/sepa/sepa.h"

#include <gwenhywfar/buffer.h>
#include <gwenhywfar/cgui.h>
#include <gwenhywfar/db.h>
#include <gwenhywfar/directory.h>
#include <gwenhywfar/gwendate.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/ssl_cert_descr.h>
#include <gwenhywfar/syncio_memory.h>
#include <gwenhywfar/syncio_tls.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef OS_WIN32
# include <direct.h>
# include <process.h>
#else
# include <unistd.h>
#endif


static void _removeTree(const char *path)
{
  GWEN_DIRECTORY *dir;

  if (!path || !*path)
    return;
  dir=GWEN_Directory_new();
  if (dir && GWEN_Directory_Open(dir, path)==0) {
    char entry[256];

    while (GWEN_Directory_Read(dir, entry, sizeof(entry))==0) {
      GWEN_BUFFER *childBuf;

      if (strcmp(entry, ".")==0 || strcmp(entry, "..")==0)
        continue;
      childBuf=GWEN_Buffer_new(0, 512, 0, 1);
      GWEN_Buffer_AppendString(childBuf, path);
      GWEN_Buffer_AppendByte(childBuf, '/');
      GWEN_Buffer_AppendString(childBuf, entry);
      if (remove(GWEN_Buffer_GetStart(childBuf))!=0)
        _removeTree(GWEN_Buffer_GetStart(childBuf));
      GWEN_Buffer_free(childBuf);
    }
    GWEN_Directory_Close(dir);
  }
  GWEN_Directory_free(dir);
#ifdef OS_WIN32
  _rmdir(path);
#else
  rmdir(path);
#endif
}


static int _readFileIntoBuffer(const char *path, GWEN_BUFFER *outBuf)
{
  FILE *f;
  char chunk[256];
  size_t n;

  f=fopen(path, "rb");
  if (f==NULL)
    return -1;
  while ((n=fread(chunk, 1, sizeof(chunk), f))>0) {
    GWEN_Buffer_AppendBytes(outBuf, chunk, (uint32_t)n);
  }
  fclose(f);
  return 0;
}



static int _testLogFormatStringAndLongVa(AB_BANKING *ab, const char *tmpDir)
{
  AB_TRANSACTION *t;
  char longPayload[600];
  char logPath[512];
  GWEN_BUFFER *content;
  const char *s;
  int rv;

  t=AB_Transaction_new();
  AB_Transaction_SetRemoteName(t, "Mallory %n%s%x%p");
  AB_Transaction_SetPurpose(t, "Invoice %n%n%s");
  AB_Banking_LogCmdInfoMsgForJob(ab, t, 1, "Attack %n%s%x: ");
  AB_Transaction_free(t);

  memset(longPayload, 'A', sizeof(longPayload)-1);
  longPayload[sizeof(longPayload)-1]=0;
  AB_Banking_LogMsgForJobId(ab, 1, "LONG:%s:END", longPayload);

  snprintf(logPath, sizeof(logPath), "%s/jobs/00/00/00/01.log", tmpDir);
  content=GWEN_Buffer_new(0, 1024, 0, 1);
  rv=_readFileIntoBuffer(logPath, content);
  if (rv<0) {
    fprintf(stderr, "FAIL: job log file not created at %s\n", logPath);
    GWEN_Buffer_free(content);
    return 1;
  }

  s=GWEN_Buffer_GetStart(content);
  if (strstr(s, "Attack %n%s%x: ")==NULL || strstr(s, "Mallory %n%s%x%p")==NULL) {
    fprintf(stderr, "FAIL: format string payload not logged literally\n");
    GWEN_Buffer_free(content);
    return 1;
  }
  if (strstr(s, "LONG:")==NULL || strstr(s, ":END")==NULL) {
    fprintf(stderr, "FAIL: >256-byte vsnprintf retry output missing\n");
    GWEN_Buffer_free(content);
    return 1;
  }

  GWEN_Buffer_free(content);
  return 0;
}



static int _testIso8859AndUtf8ToDtaBounds(void)
{
  GWEN_BUFFER *buf;
  const char *s;
  const unsigned char isoTrunc[2]={ 0xc3, 0x00 };
  const unsigned char isoNonTerm[2]={ 0xe4, 0xc3 };
  const unsigned char utf8Trunc1[1]={ 0xc3 };
  const unsigned char utf8Trunc2[2]={ 0xe2, 0x82 };
  const unsigned char utf8Valid[]={ 0xc3, 0x84, 0xc3, 0x9f, 0x00 };

  buf=GWEN_Buffer_new(0, 64, 0, 1);

  /* ISO-8859-1 -> UTF-8 with explicit size=1 ending on 0xc3 must not read past buffer */
  AB_Banking_Iso8859_1ToUtf8((const char *)isoNonTerm, 2, buf);
  if (GWEN_Buffer_GetUsedBytes(buf)==0) {
    fprintf(stderr, "FAIL: AB_Banking_Iso8859_1ToUtf8 returned empty\n");
    GWEN_Buffer_free(buf);
    return 1;
  }
  GWEN_Buffer_Reset(buf);

  AB_Banking_Iso8859_1ToUtf8((const char *)isoTrunc, 1, buf);
  if (GWEN_Buffer_GetUsedBytes(buf)==0) {
    fprintf(stderr, "FAIL: AB_Banking_Iso8859_1ToUtf8 size=1 failed\n");
    GWEN_Buffer_free(buf);
    return 1;
  }
  GWEN_Buffer_Reset(buf);

  AB_Banking_Iso8859_1ToUtf8("", 0, buf);
  if (GWEN_Buffer_GetUsedBytes(buf)!=0) {
    fprintf(stderr, "FAIL: AB_Banking_Iso8859_1ToUtf8 size=0 expected empty\n");
    GWEN_Buffer_free(buf);
    return 1;
  }
  GWEN_Buffer_Reset(buf);

  /* UTF-8 -> DTA with truncated multi-byte sequences at end of buffer must not OOB-read */
  AB_ImExporter_Utf8ToDta((const char *)utf8Trunc1, 1, buf);
  GWEN_Buffer_Reset(buf);

  AB_ImExporter_Utf8ToDta((const char *)utf8Trunc2, 2, buf);
  GWEN_Buffer_Reset(buf);

  /* DIN 66003 / DTAUS maps German Ä -> '[' and ß -> '~' */
  AB_ImExporter_Utf8ToDta((const char *)utf8Valid, -1, buf);
  s=GWEN_Buffer_GetStart(buf);
  if (strcmp(s, "[~")!=0) {
    fprintf(stderr, "FAIL: AB_ImExporter_Utf8ToDta expected '[~', got '%s'\n", s);
    GWEN_Buffer_free(buf);
    return 1;
  }

  GWEN_Buffer_free(buf);
  return 0;
}



static int _testHttpSessionEmptyLog(AB_PROVIDER *pro)
{
  AB_USER *u;
  GWEN_HTTP_SESSION *sess;
  const char *logStr;

  u=AB_User_new();
  sess=AB_HttpSession_new(pro, u, "https://example.invalid", "https", 443);
  Ab_HttpSession_AddLog(sess, "");
  Ab_HttpSession_AddLog(sess, "hello");
  logStr=AB_HttpSession_GetLog(sess);
  if (!logStr || strcmp(logStr, "hello\n")!=0) {
    fprintf(stderr, "FAIL: Ab_HttpSession_AddLog unexpected log '%s'\n", logStr?logStr:"(null)");
    GWEN_HttpSession_free(sess);
    AB_User_free(u);
    return 1;
  }
  GWEN_HttpSession_free(sess);
  AB_User_free(u);
  return 0;
}



static int _runRedactorCase(const char *input, unsigned int inputLen, int recurseHnvsd, GWEN_BUFFER *outBuf)
{
  GWEN_SYNCIO *sio;
  int rv;

  GWEN_Buffer_Reset(outBuf);
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);
  rv=AH_Msg_WriteRedactedLogData(input, inputLen, recurseHnvsd, sio);
  GWEN_SyncIo_free(sio);
  return rv;
}



static int _testHbciLogRedaction(void)
{
  GWEN_BUFFER *out;
  const char *s;
  int rv;

  out=GWEN_Buffer_new(0, 512, 0, 1);

  /* Case 1: HNSHA with escaped ?' and ?+ inside PIN and TAN */
  {
    const char *msg="HNSHA:5:2+12345++my?'pin?+1:987654'";
    rv=_runRedactorCase(msg, (unsigned int)strlen(msg), 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "my")!=NULL || strstr(s, "pin")!=NULL ||
        strstr(s, "987654")!=NULL || strstr(s, "?")!=NULL) {
      fprintf(stderr, "FAIL: HNSHA escaped PIN/TAN leaked: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  /* Case 2: Nested HNVSD containing @len@ binary quote before HNSHA */
  {
    const char *inner="HNSHK:2:4+PIN:1'HKCCS:3:1+@11@xml ' quote'HNSHA:5:2+ref++SuperSecret?'MYSECRET:654321'";
    char wrapped[512];
    int n;

    n=snprintf(wrapped, sizeof(wrapped), "HNHBK:1:3+000000000100'HNVSD:999:1+@%u@%s'HNHBS:6:1+1'",
               (unsigned int)strlen(inner), inner);
    rv=_runRedactorCase(wrapped, (unsigned int)n, 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "SuperSecret")!=NULL || strstr(s, "MYSECRET")!=NULL ||
        strstr(s, "654321")!=NULL || strstr(s, "xml ' quote")==NULL) {
      fprintf(stderr, "FAIL: HNVSD nested redaction failed: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  /* Case 3: HKPAE / DKPAE PIN change with escaped characters */
  {
    const char *msg="HKPAE:4:1+old?'pin+new?+pin'DKPAE:5:1+alpha+beta'";
    rv=_runRedactorCase(msg, (unsigned int)strlen(msg), 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "old")!=NULL || strstr(s, "new")!=NULL ||
        strstr(s, "alpha")!=NULL || strstr(s, "beta")!=NULL) {
      fprintf(stderr, "FAIL: HKPAE/DKPAE redaction failed: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  /* Case 4: Truncated/malformed @len@ fails closed without leaking following PIN */
  {
    const char *msg="HNVSD:999:1+@9999@HNSHA:5:2+ref++LeakMeSecret'";
    rv=_runRedactorCase(msg, (unsigned int)strlen(msg), 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "LeakMeSecret")!=NULL || strstr(s, "REDACTED")==NULL) {
      fprintf(stderr, "FAIL: malformed @len@ did not fail closed: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  /* Case 5: Embedded NUL byte inside HNSHA PIN must not halt redaction */
  {
    const char msg[]="HNSHA:5:2+ref++ab\0cd'";
    unsigned int msgLen=(unsigned int)(sizeof(msg)-1);
    unsigned int i;
    const char *raw;
    unsigned int rawLen;

    rv=_runRedactorCase(msg, msgLen, 1, out);
    raw=GWEN_Buffer_GetStart(out);
    rawLen=GWEN_Buffer_GetUsedBytes(out);
    if (rv<0) {
      fprintf(stderr, "FAIL: embedded NUL HNSHA returned %d\n", rv);
      GWEN_Buffer_free(out);
      return 1;
    }
    for (i=0; i+1<rawLen; i++) {
      if ((raw[i]=='a' && raw[i+1]=='b') || (raw[i]=='c' && raw[i+1]=='d')) {
        fprintf(stderr, "FAIL: embedded NUL HNSHA leaked PIN bytes\n");
        GWEN_Buffer_free(out);
        return 1;
      }
    }
  }

  /* Case 6: Unanchored @200@ in text field before HNSHA must not suppress redaction */
  {
    const char *msg="HKCCS:3:1+ref+Order @200@ EUR'HNSHA:4:2+ref++MYPIN:MYTAN'";
    rv=_runRedactorCase(msg, (unsigned int)strlen(msg), 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "MYPIN")!=NULL || strstr(s, "MYTAN")!=NULL ||
        strstr(s, "Order @200@ EUR")==NULL) {
      fprintf(stderr, "FAIL: unanchored @len@ bypassed HNSHA redaction: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  /* Case 7: Malformed HNVSD with trailing bytes after @0@ must fail closed */
  {
    const char *msg="HNVSD:999:1+@0@+HNSHA:4:2+ref++SECRET_PIN'";
    rv=_runRedactorCase(msg, (unsigned int)strlen(msg), 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "SECRET_PIN")!=NULL || strstr(s, "REDACTED")==NULL) {
      fprintf(stderr, "FAIL: malformed HNVSD trailing bytes leaked PIN: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  /* Case 8: Malformed HNVSD with prefix field before +@0@ must fail closed */
  {
    const char *msg="HNVSD:999:1+SECRET_PREFIX+@0@'";
    rv=_runRedactorCase(msg, (unsigned int)strlen(msg), 1, out);
    s=GWEN_Buffer_GetStart(out);
    if (rv<0 || strstr(s, "SECRET_PREFIX")!=NULL || strstr(s, "REDACTED")==NULL) {
      fprintf(stderr, "FAIL: malformed HNVSD prefix field leaked: [%s]\n", s);
      GWEN_Buffer_free(out);
      return 1;
    }
  }

  GWEN_Buffer_free(out);
  return 0;
}



static int _testHbciPathTraversalGuard(AB_PROVIDER *pro)
{
  AH_HBCI *hbci;
  AB_USER *u;
  GWEN_BUFFER *buf;
  int rv;

  hbci=AH_HBCI_new(pro);
  buf=GWEN_Buffer_new(0, 256, 0, 1);

  /* Malicious country/bank/user/customer/account segments must fail closed */
  u=AB_User_new();
  AB_User_SetCountry(u, "../etc");
  AB_User_SetBankCode(u, "10010010");
  AB_User_SetUserId(u, "user1");
  AB_User_SetCustomerId(u, "cust1");
  rv=AH_HBCI_AddBankPath(hbci, u, buf);
  if (rv==0) {
    fprintf(stderr, "FAIL: AH_HBCI_AddBankPath accepted ../etc country\n");
    AB_User_free(u);
    GWEN_Buffer_free(buf);
    AH_HBCI_free(hbci);
    return 1;
  }

  AB_User_SetCountry(u, "de");
  AB_User_SetBankCode(u, "..");
  rv=AH_HBCI_AddBankPath(hbci, u, buf);
  if (rv==0) {
    fprintf(stderr, "FAIL: AH_HBCI_AddBankPath accepted '..' bankCode\n");
    AB_User_free(u);
    GWEN_Buffer_free(buf);
    AH_HBCI_free(hbci);
    return 1;
  }

  AB_User_SetBankCode(u, "10010010");
  AB_User_SetUserId(u, "../../evil");
  rv=AH_HBCI_AddUserPath(hbci, u, buf);
  if (rv==0) {
    fprintf(stderr, "FAIL: AH_HBCI_AddUserPath accepted traversal userId\n");
    AB_User_free(u);
    GWEN_Buffer_free(buf);
    AH_HBCI_free(hbci);
    return 1;
  }

  AB_User_SetUserId(u, "user1");
  AB_User_SetCustomerId(u, "a\\b");
  rv=AH_HBCI_AddCustomerPath(hbci, u, buf);
  if (rv==0) {
    fprintf(stderr, "FAIL: AH_HBCI_AddCustomerPath accepted backslash customerId\n");
    AB_User_free(u);
    GWEN_Buffer_free(buf);
    AH_HBCI_free(hbci);
    return 1;
  }

  /* Valid path succeeds */
  AB_User_SetCustomerId(u, "cust1");
  GWEN_Buffer_Reset(buf);
  rv=AH_HBCI_AddCustomerPath(hbci, u, buf);
  if (rv!=0 || strstr(GWEN_Buffer_GetStart(buf), "10010010")==NULL) {
    fprintf(stderr, "FAIL: AH_HBCI_AddCustomerPath rejected valid input\n");
    AB_User_free(u);
    GWEN_Buffer_free(buf);
    AH_HBCI_free(hbci);
    return 1;
  }

  /* Object path rejects traversal */
  rv=AH_HBCI_AddObjectPath(hbci, "de", "10010010", "../acc", NULL, NULL, buf);
  if (rv==0) {
    fprintf(stderr, "FAIL: AH_HBCI_AddObjectPath accepted traversal accountId\n");
    AB_User_free(u);
    GWEN_Buffer_free(buf);
    AH_HBCI_free(hbci);
    return 1;
  }

  AB_User_free(u);
  GWEN_Buffer_free(buf);
  AH_HBCI_free(hbci);
  return 0;
}



static int _testSepaXmlEscaping(AB_BANKING *ab)
{
  AB_IMEXPORTER *ie;
  AB_IMEXPORTER_CONTEXT *ctx;
  AB_IMEXPORTER_ACCOUNTINFO *ai;
  AB_TRANSACTION *t;
  AB_VALUE *val;
  GWEN_DATE *dt;
  GWEN_DB_NODE *params;
  GWEN_BUFFER *outBuf;
  GWEN_SYNCIO *sio;
  const char *xml;
  int rv;

  ie=AB_ImExporterSEPA_new(ab);
  ctx=AB_ImExporterContext_new();
  ai=AB_ImExporterAccountInfo_new();
  AB_ImExporterAccountInfo_SetOwner(ai, "Alice <Owner> & Co");
  AB_ImExporterAccountInfo_SetIban(ai, "DE89<Evil/>&1");
  AB_ImExporterAccountInfo_SetBic(ai, "COBADE<Bic/>");

  t=AB_Transaction_new();
  AB_Transaction_SetLocalName(t, "Alice <Owner> & Co");
  AB_Transaction_SetLocalIban(t, "DE89<Evil/>&1");
  AB_Transaction_SetLocalBic(t, "COBADE<Bic/>");
  AB_Transaction_SetRemoteName(t, "Bob <Creditor>");
  AB_Transaction_SetRemoteIban(t, "DE44500105175407324931");
  AB_Transaction_SetRemoteBic(t, "GENODE<RemBic/>");
  AB_Transaction_SetEndToEndReference(t, "E2E<Tag/>&1");
  AB_Transaction_SetPurpose(t, "Test purpose & <check>");
  AB_Transaction_SetSequence(t, AB_Transaction_SequenceOnce);
  AB_Transaction_SetCreditorSchemeId(t, "DE98ZZZ<CSID/>");
  AB_Transaction_SetMandateId(t, "MNDT<1>");
  AB_Transaction_SetMandateDebitorName(t, "Ultmt<Debtor>&Co");

  dt=GWEN_Date_fromGregorian(2026, 12, 4);
  AB_Transaction_SetDate(t, dt);
  AB_Transaction_SetMandateDate(t, dt);
  GWEN_Date_free(dt);

  val=AB_Value_fromString("12.34");
  AB_Value_SetCurrency(val, "EUR\" injected=\"1");
  AB_Transaction_SetValue(t, val);
  AB_Value_free(val);

  AB_ImExporterAccountInfo_AddTransaction(ai, t);
  AB_ImExporterContext_AddAccountInfo(ctx, ai);

  /* Export pain.008.003.02 and verify all injected XML tags/attributes are escaped */
  params=GWEN_DB_Group_new("params");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "type", "008.003.02");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "xmlns",
                       "urn:iso:std:iso:20022:tech:xsd:pain.008.003.02");
  outBuf=GWEN_Buffer_new(0, 2048, 0, 1);
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);

  rv=AB_ImExporter_Export(ie, ctx, sio, params);
  GWEN_SyncIo_free(sio);
  xml=GWEN_Buffer_GetStart(outBuf);
  if (rv<0 || strstr(xml, "<Evil/>")!=NULL || strstr(xml, "<Bic/>")!=NULL ||
      strstr(xml, "<RemBic/>")!=NULL || strstr(xml, "<Tag/>")!=NULL ||
      strstr(xml, "<CSID/>")!=NULL || strstr(xml, "<Debtor>")!=NULL ||
      strstr(xml, "injected=\"1")!=NULL) {
    fprintf(stderr, "FAIL: SEPA pain.008 XML injection not escaped (rv=%d)\n%s\n", rv, xml);
    GWEN_Buffer_free(outBuf);
    GWEN_DB_Group_free(params);
    AB_ImExporterContext_free(ctx);
    AB_ImExporter_free(ie);
    return 1;
  }
  if (strstr(xml, "&lt;Evil/&gt;")==NULL || strstr(xml, "&quot;")==NULL) {
    fprintf(stderr, "FAIL: SEPA pain.008 missing expected XML escapes\n%s\n", xml);
    GWEN_Buffer_free(outBuf);
    GWEN_DB_Group_free(params);
    AB_ImExporterContext_free(ctx);
    AB_ImExporter_free(ie);
    return 1;
  }

  /* Export pain.001.003.03 as well */
  GWEN_Buffer_Reset(outBuf);
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "type", "001.003.03");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "xmlns",
                       "urn:iso:std:iso:20022:tech:xsd:pain.001.003.03");
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);
  rv=AB_ImExporter_Export(ie, ctx, sio, params);
  GWEN_SyncIo_free(sio);
  xml=GWEN_Buffer_GetStart(outBuf);
  if (rv<0 || strstr(xml, "<Evil/>")!=NULL || strstr(xml, "<Bic/>")!=NULL ||
      strstr(xml, "<RemBic/>")!=NULL || strstr(xml, "injected=\"1")!=NULL) {
    fprintf(stderr, "FAIL: SEPA pain.001 XML injection not escaped (rv=%d)\n%s\n", rv, xml);
    GWEN_Buffer_free(outBuf);
    GWEN_DB_Group_free(params);
    AB_ImExporterContext_free(ctx);
    AB_ImExporter_free(ie);
    return 1;
  }

  /* Legacy pain.001.001.02 / pain.008.001.01 NCName validation on xmlns suffix */
  GWEN_Buffer_Reset(outBuf);
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "type", "001.001.02");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "xmlns",
                       "urn:pain.001\"><evil/>");
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);
  rv=AB_ImExporter_Export(ie, ctx, sio, params);
  GWEN_SyncIo_free(sio);
  if (rv>=0) {
    fprintf(stderr, "FAIL: SEPA legacy pain.001 accepted non-NCName xmlns (rv=%d)\n", rv);
    GWEN_Buffer_free(outBuf);
    GWEN_DB_Group_free(params);
    AB_ImExporterContext_free(ctx);
    AB_ImExporter_free(ie);
    return 1;
  }

  GWEN_Buffer_Reset(outBuf);
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "type", "008.001.01");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "xmlns",
                       "urn:pain.008.001.01.aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);
  rv=AB_ImExporter_Export(ie, ctx, sio, params);
  GWEN_SyncIo_free(sio);
  if (rv>=0) {
    fprintf(stderr, "FAIL: SEPA legacy pain.008 accepted >64-char NCName xmlns (rv=%d)\n", rv);
    GWEN_Buffer_free(outBuf);
    GWEN_DB_Group_free(params);
    AB_ImExporterContext_free(ctx);
    AB_ImExporter_free(ie);
    return 1;
  }

  GWEN_Buffer_Reset(outBuf);
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "type", "001.001.02");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "xmlns",
                       "urn:iso:std:iso:20022:tech:xsd:pain.001.001.02");
  sio=GWEN_SyncIo_Memory_new(outBuf, 0);
  rv=AB_ImExporter_Export(ie, ctx, sio, params);
  GWEN_SyncIo_free(sio);
  if (rv<0) {
    fprintf(stderr, "FAIL: SEPA legacy pain.001 rejected valid NCName xmlns (rv=%d)\n", rv);
    GWEN_Buffer_free(outBuf);
    GWEN_DB_Group_free(params);
    AB_ImExporterContext_free(ctx);
    AB_ImExporter_free(ie);
    return 1;
  }

  GWEN_Buffer_free(outBuf);
  GWEN_DB_Group_free(params);
  AB_ImExporterContext_free(ctx);
  AB_ImExporter_free(ie);
  return 0;
}



static int _mockTlsAskCalls=0;
static AB_USER *_mockTlsUser=NULL;
static int _mockTlsSawOrphanGroup=0;

static int GWENHYWFAR_CB _mockTlsAskCertFn(GWEN_SYNCIO *sio, const GWEN_SSLCERTDESCR *cert)
{
  GWEN_DB_NODE *dbCerts;
  const char *sSha512;

  (void)sio;
  _mockTlsAskCalls++;
  if (_mockTlsUser && cert) {
    dbCerts=AB_User_GetCertDb(_mockTlsUser);
    sSha512=GWEN_SslCertDescr_GetFingerPrintSha512(cert);
    if (dbCerts && sSha512 &&
        GWEN_DB_GetGroup(dbCerts, GWEN_PATH_FLAGS_PATHMUSTEXIST | GWEN_PATH_FLAGS_NAMEMUSTEXIST, sSha512)!=NULL) {
      _mockTlsSawOrphanGroup=1;
    }
  }
  return GWEN_ERROR_USER_ABORTED;
}



static int _testSiotlsextCertLookup(GWEN_GUI *gui)
{
  AB_USER *u;
  GWEN_BUFFER *mem;
  GWEN_SYNCIO *baseSio;
  GWEN_SYNCIO *tlsSio;
  GWEN_SIO_TLS_CHECKCERT_FN checkFn;
  GWEN_SSLCERTDESCR *cert;
  GWEN_SSLCERTDESCR *certBad;
  GWEN_DB_NODE *dbCerts;
  GWEN_DB_NODE *dbMd5;
  int rv;

  (void)gui;
  _mockTlsAskCalls=0;
  _mockTlsSawOrphanGroup=0;

  u=AB_User_new();
  _mockTlsUser=u;
  mem=GWEN_Buffer_new(0, 16, 0, 1);
  baseSio=GWEN_SyncIo_Memory_new(mem, 1);
  tlsSio=GWEN_SyncIo_Tls_new(baseSio);
  GWEN_SyncIo_Tls_SetCheckCertFn(tlsSio, _mockTlsAskCertFn);
  AB_SioTlsExt_Extend(tlsSio, u);

  checkFn=GWEN_SyncIo_Tls_SetCheckCertFn(tlsSio, NULL);
  GWEN_SyncIo_Tls_SetCheckCertFn(tlsSio, checkFn);
  if (checkFn==NULL) {
    fprintf(stderr, "FAIL: AB_SioTlsExt_Extend did not register CheckCert callback\n");
    _mockTlsUser=NULL;
    AB_SioTlsExt_Unextend(tlsSio);
    GWEN_SyncIo_free(tlsSio);
    AB_User_free(u);
    return 1;
  }

  cert=GWEN_SslCertDescr_new();
  GWEN_SslCertDescr_SetFingerPrintSha512(cert, "AA:BB:CC:DD");
  GWEN_SslCertDescr_SetFingerPrint(cert, "11:22:33:44");
  GWEN_SslCertDescr_SetStatusFlags(cert, GWEN_SSL_CERT_FLAGS_INVALID);
  GWEN_SslCertDescr_SetStatusText(cert, "invalid");

  /* Unpinned cert must invoke ask callback and MUST NOT have created an orphan SHA-512 group during lookup */
  rv=checkFn(tlsSio, cert);
  if (rv==0 || _mockTlsAskCalls!=1 || _mockTlsSawOrphanGroup!=0) {
    fprintf(stderr, "FAIL: unpinned cert lookup accepted or created orphan group (rv=%d calls=%d orphan=%d)\n",
            rv, _mockTlsAskCalls, _mockTlsSawOrphanGroup);
    _mockTlsUser=NULL;
    GWEN_SslCertDescr_free(cert);
    AB_SioTlsExt_Unextend(tlsSio);
    GWEN_SyncIo_free(tlsSio);
    AB_User_free(u);
    return 1;
  }

  /* Reset certDb with ONLY a legacy MD5-keyed accepted entry (userResponse=0) */
  dbCerts=GWEN_DB_Group_new("certs");
  AB_User_SetCertDb(u, dbCerts);
  dbMd5=GWEN_DB_GetGroup(dbCerts, GWEN_DB_FLAGS_DEFAULT, "11:22:33:44");
  GWEN_SslCertDescr_toDb(cert, dbMd5);
  GWEN_DB_SetIntValue(dbMd5, GWEN_DB_FLAGS_OVERWRITE_VARS, "userResponse", 0);

  _mockTlsAskCalls=0;
  rv=checkFn(tlsSio, cert);
  if (rv!=0 || _mockTlsAskCalls!=0) {
    fprintf(stderr, "FAIL: legacy MD5 cert fallback failed (rv=%d calls=%d)\n", rv, _mockTlsAskCalls);
    _mockTlsUser=NULL;
    GWEN_SslCertDescr_free(cert);
    AB_SioTlsExt_Unextend(tlsSio);
    GWEN_SyncIo_free(tlsSio);
    AB_User_free(u);
    return 1;
  }
  if (GWEN_DB_GetGroup(dbCerts, GWEN_PATH_FLAGS_PATHMUSTEXIST | GWEN_PATH_FLAGS_NAMEMUSTEXIST, "AA:BB:CC:DD")!=NULL) {
    fprintf(stderr, "FAIL: SHA-512 lookup created orphan group during MD5 fallback\n");
    _mockTlsUser=NULL;
    GWEN_SslCertDescr_free(cert);
    AB_SioTlsExt_Unextend(tlsSio);
    GWEN_SyncIo_free(tlsSio);
    AB_User_free(u);
    return 1;
  }

  /* Same MD5 key with mismatched SHA-512 must fail closed (must not auto-accept from MD5 entry) */
  certBad=GWEN_SslCertDescr_new();
  GWEN_SslCertDescr_SetFingerPrintSha512(certBad, "FF:EE:DD:CC");
  GWEN_SslCertDescr_SetFingerPrint(certBad, "11:22:33:44");
  GWEN_SslCertDescr_SetStatusFlags(certBad, GWEN_SSL_CERT_FLAGS_INVALID);
  GWEN_SslCertDescr_SetStatusText(certBad, "invalid");
  _mockTlsAskCalls=0;
  rv=checkFn(tlsSio, certBad);
  if (rv==0 || _mockTlsAskCalls!=1) {
    fprintf(stderr, "FAIL: mismatched SHA-512 with same MD5 was accepted (rv=%d calls=%d)\n", rv, _mockTlsAskCalls);
    _mockTlsUser=NULL;
    GWEN_SslCertDescr_free(certBad);
    GWEN_SslCertDescr_free(cert);
    AB_SioTlsExt_Unextend(tlsSio);
    GWEN_SyncIo_free(tlsSio);
    AB_User_free(u);
    return 1;
  }

  _mockTlsUser=NULL;
  GWEN_SslCertDescr_free(certBad);
  GWEN_SslCertDescr_free(cert);
  AB_SioTlsExt_Unextend(tlsSio);
  GWEN_SyncIo_free(tlsSio);
  AB_User_free(u);
  return 0;
}



static int _testHbciSaveMessagePathGuard(AB_PROVIDER *pro)
{
  AH_HBCI *hbci;
  AB_USER *u;
  GWEN_DB_NODE *dbMsg;
  int rv;

  hbci=AH_HBCI_new(pro);
  u=AB_User_new();
  dbMsg=GWEN_DB_Group_new("msg");
  AB_User_SetCountry(u, "de");
  AB_User_SetBankCode(u, "10010010");
  AB_User_SetUserId(u, "user1");
  AB_User_SetCustomerId(u, "../evil");

  rv=AH_HBCI_SaveMessage(hbci, u, dbMsg);
  GWEN_DB_Group_free(dbMsg);
  AB_User_free(u);
  AH_HBCI_free(hbci);

  if (rv>=0) {
    fprintf(stderr, "FAIL: AH_HBCI_SaveMessage accepted traversal customerId (rv=%d)\n", rv);
    return 1;
  }
  return 0;
}



static int _testJobQueueSecurityStripping(AB_BANKING *ab)
{
  AB_PROVIDER *hbciPro;
  AB_USER *u;
  AH_DIALOG *dlg;
  AH_JOBQUEUE *jq;
  AH_MSG *msg;
  GWEN_DB_NODE *db;
  int rv;

  hbciPro=AH_Provider_new(ab, "aqhbci");
  u=AH_User_new(hbciPro);
  AB_User_SetCountry(u, "de");
  AB_User_SetBankCode(u, "10010010");
  AB_User_SetUserId(u, "user1");
  AB_User_SetCustomerId(u, "cust1");
  AH_User_SetCryptMode(u, AH_CryptMode_Rdh);

  dlg=AH_Dialog_new(u, hbciPro);
  db=GWEN_DB_Group_new("msg");

  /* Case 1: Encrypted request must reject stripped (unencrypted) response */
  jq=AH_JobQueue_new(u);
  AH_JobQueue_AddFlags(jq, AH_JOBQUEUE_FLAGS_CRYPT);
  msg=AH_Msg_new(dlg);
  rv=AH_JobQueue_DispatchMessage(jq, msg, db);
  AH_Msg_free(msg);
  AH_JobQueue_free(jq);
  if (rv!=AB_ERROR_SECURITY) {
    fprintf(stderr, "FAIL: stripped encryption not rejected (rv=%d)\n", rv);
    GWEN_DB_Group_free(db);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  /* Case 2: Signed request must reject stripped (unsigned) response */
  jq=AH_JobQueue_new(u);
  AH_JobQueue_AddFlags(jq, AH_JOBQUEUE_FLAGS_CRYPT | AH_JOBQUEUE_FLAGS_SIGN);
  msg=AH_Msg_new(dlg);
  AH_Msg_SetCrypterId(msg, "bank");
  rv=AH_JobQueue_DispatchMessage(jq, msg, db);
  AH_Msg_free(msg);
  AH_JobQueue_free(jq);
  if (rv!=AB_ERROR_SECURITY) {
    fprintf(stderr, "FAIL: stripped signature not rejected (rv=%d)\n", rv);
    GWEN_DB_Group_free(db);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  /* Case 3: BANK_DOESNT_SIGN allows encrypted response without bank signature */
  AH_User_AddFlags(u, AH_USER_FLAGS_BANK_DOESNT_SIGN);
  jq=AH_JobQueue_new(u);
  AH_JobQueue_AddFlags(jq, AH_JOBQUEUE_FLAGS_CRYPT | AH_JOBQUEUE_FLAGS_SIGN);
  msg=AH_Msg_new(dlg);
  AH_Msg_SetCrypterId(msg, "bank");
  rv=AH_JobQueue_DispatchMessage(jq, msg, db);
  AH_Msg_free(msg);
  AH_JobQueue_free(jq);
  if (rv!=0) {
    fprintf(stderr, "FAIL: BANK_DOESNT_SIGN encrypted response rejected (rv=%d)\n", rv);
    GWEN_DB_Group_free(db);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  /* Case 4: Unencrypted/unsigned anonymous queue still works */
  AH_User_SubFlags(u, AH_USER_FLAGS_BANK_DOESNT_SIGN);
  jq=AH_JobQueue_new(u);
  msg=AH_Msg_new(dlg);
  rv=AH_JobQueue_DispatchMessage(jq, msg, db);
  AH_Msg_free(msg);
  AH_JobQueue_free(jq);
  if (rv!=0) {
    fprintf(stderr, "FAIL: anonymous unencrypted/unsigned queue rejected (rv=%d)\n", rv);
    GWEN_DB_Group_free(db);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  /* Case 5: Valid crypter + valid signer passes */
  jq=AH_JobQueue_new(u);
  AH_JobQueue_AddFlags(jq, AH_JOBQUEUE_FLAGS_CRYPT | AH_JOBQUEUE_FLAGS_SIGN);
  msg=AH_Msg_new(dlg);
  AH_Msg_SetCrypterId(msg, "bank");
  AH_Msg_AddSignerId(msg, "bank");
  rv=AH_JobQueue_DispatchMessage(jq, msg, db);
  AH_Msg_free(msg);
  AH_JobQueue_free(jq);
  if (rv!=0) {
    fprintf(stderr, "FAIL: valid encrypted+signed response rejected (rv=%d)\n", rv);
    GWEN_DB_Group_free(db);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  GWEN_DB_Group_free(db);
  AH_Dialog_free(dlg);
  AB_User_free(u);
  AB_Provider_free(hbciPro);
  return 0;
}



static int _testHbciLogRedactionSizeFraming(AB_BANKING *ab)
{
  AB_PROVIDER *hbciPro;
  AB_USER *u;
  AH_DIALOG *dlg;
  AH_MSG *msg;
  GWEN_BUFFER *pinBuf;
  GWEN_BUFFER *logBuf;
  const char *logPath;
  const char *content;
  const char *sizeLine;
  const char *bodySep;
  unsigned int contentLen;
  unsigned int bodyLen;
  unsigned int headerSize=0;
  int rv;

  hbciPro=AH_Provider_new(ab, "aqhbci");
  u=AH_User_new(hbciPro);
  AB_User_SetCountry(u, "de");
  AB_User_SetBankCode(u, "10010010");
  AB_User_SetUserId(u, "user1");
  AB_User_SetCustomerId(u, "cust1");
  AH_User_SetCryptMode(u, AH_CryptMode_Pintan);

  dlg=AH_Dialog_new(u, hbciPro);
  msg=AH_Msg_new(dlg);
  pinBuf=GWEN_Buffer_new(0, 256, 0, 1);
  /* Malformed HNVSD causes redaction placeholder length to differ from raw input length */
  GWEN_Buffer_AppendString(pinBuf, "HNHBK:1:3+000000000100'HNVSD:999:1+@9999@HNSHA:5:2+12345++SuperSecretPin123456:987654'");

  AH_Msg_LogMessage(msg, pinBuf, 0, 0);
  logPath=AH_Dialog_GetLogFile(dlg);

  logBuf=GWEN_Buffer_new(0, 1024, 0, 1);
  rv=(logPath!=NULL)?_readFileIntoBuffer(logPath, logBuf):-1;
  if (rv<0) {
    fprintf(stderr, "FAIL: AH_Msg_LogMessage did not write log file\n");
    GWEN_Buffer_free(logBuf);
    GWEN_Buffer_free(pinBuf);
    AH_Msg_free(msg);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  content=GWEN_Buffer_GetStart(logBuf);
  contentLen=GWEN_Buffer_GetUsedBytes(logBuf);
  sizeLine=strstr(content, "size:");
  bodySep=strstr(content, "\n\n");
  if (!sizeLine || !bodySep || sscanf(sizeLine, "size: %u", &headerSize)!=1) {
    fprintf(stderr, "FAIL: could not parse size header in HBCI log\n");
    GWEN_Buffer_free(logBuf);
    GWEN_Buffer_free(pinBuf);
    AH_Msg_free(msg);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  bodyLen=contentLen-(unsigned int)((bodySep+2)-content);
  if (bodyLen>0 && content[contentLen-1]=='\n')
    bodyLen--;

  if (headerSize!=bodyLen || headerSize==GWEN_Buffer_GetUsedBytes(pinBuf) ||
      strstr(bodySep+2, "SuperSecretPin123456")!=NULL ||
      strstr(bodySep+2, "987654")!=NULL || strstr(bodySep+2, "REDACTED")==NULL) {
    fprintf(stderr, "FAIL: HBCI redacted log size framing mismatch (headerSize=%u bodyLen=%u rawLen=%u)\n",
            headerSize, bodyLen, GWEN_Buffer_GetUsedBytes(pinBuf));
    GWEN_Buffer_free(logBuf);
    GWEN_Buffer_free(pinBuf);
    AH_Msg_free(msg);
    AH_Dialog_free(dlg);
    AB_User_free(u);
    AB_Provider_free(hbciPro);
    return 1;
  }

  GWEN_Buffer_free(logBuf);
  GWEN_Buffer_free(pinBuf);
  AH_Msg_free(msg);
  AH_Dialog_free(dlg);
  AB_User_free(u);
  AB_Provider_free(hbciPro);
  return 0;
}



static int _testCamt052MissingAcct(AB_BANKING *ab)
{
  static const char badCamt[]=
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<Document xmlns=\"urn:iso:std:iso:20022:tech:xsd:camt.052.001.02\">"
    "<BkToCstmrAcctRpt><Rpt>"
    "<Ntry><Amt Ccy=\"EUR\">10.00</Amt><CdtDbtInd>CRDT</CdtDbtInd>"
    "<BookgDt><Dt>2026-12-04</Dt></BookgDt></Ntry>"
    "</Rpt></BkToCstmrAcctRpt></Document>";
  AB_IMEXPORTER *ie;
  AB_IMEXPORTER_CONTEXT *ctx;
  GWEN_DB_NODE *params;
  GWEN_SYNCIO *sio;
  int rv;

  ie=AB_ImExporterCAMT_new(ab);
  ctx=AB_ImExporterContext_new();
  params=GWEN_DB_Group_new("params");
  sio=GWEN_SyncIo_Memory_fromBuffer((const uint8_t *)badCamt, (int)(sizeof(badCamt)-1));

  rv=AB_ImExporter_Import(ie, ctx, sio, params);

  GWEN_SyncIo_free(sio);
  GWEN_DB_Group_free(params);
  AB_ImExporterContext_free(ctx);
  AB_ImExporter_free(ie);

  if (rv>=0) {
    fprintf(stderr, "FAIL: CAMT.052 without <Acct> should fail cleanly, got %d\n", rv);
    return 1;
  }
  return 0;
}



int main(int argc, char **argv)
{
  char baseTmp[192];
  char tmpDir[256];
  GWEN_GUI *gui;
  AB_BANKING *ab;
  AB_PROVIDER *pro;
  int failed=0;

  (void)argc;
  (void)argv;

  if (GWEN_Init()!=0) {
    fprintf(stderr, "FAIL: GWEN_Init failed\n");
    return 1;
  }

  gui=GWEN_Gui_CGui_new();
  GWEN_Gui_SetGui(gui);

  if (GWEN_Directory_GetTmpDirectory(baseTmp, sizeof(baseTmp))!=0)
    snprintf(baseTmp, sizeof(baseTmp), "/tmp");
#ifdef OS_WIN32
  snprintf(tmpDir, sizeof(tmpDir), "%s\\aqb-core-sec-test-%d", baseTmp, _getpid());
#else
  snprintf(tmpDir, sizeof(tmpDir), "%s/aqb-core-sec-test-%lu", baseTmp, (unsigned long)getpid());
#endif
  GWEN_Directory_Create(tmpDir);

  ab=AB_Banking_new("core_security_test", tmpDir, 0);
  pro=AB_Provider_new(ab, "aqhbci");

  failed+=_testLogFormatStringAndLongVa(ab, tmpDir);
  failed+=_testIso8859AndUtf8ToDtaBounds();
  failed+=_testHttpSessionEmptyLog(pro);
  failed+=_testHbciLogRedaction();
  failed+=_testHbciPathTraversalGuard(pro);
  failed+=_testSepaXmlEscaping(ab);
  failed+=_testSiotlsextCertLookup(gui);
  failed+=_testHbciSaveMessagePathGuard(pro);
  failed+=_testJobQueueSecurityStripping(ab);
  failed+=_testHbciLogRedactionSizeFraming(ab);
  failed+=_testCamt052MissingAcct(ab);

  AB_Provider_free(pro);
  AB_Banking_free(ab);
  GWEN_Gui_SetGui(NULL);
  GWEN_Gui_free(gui);
  _removeTree(tmpDir);
  GWEN_Fini();

  if (failed) {
    fprintf(stderr, "core-security-test: %d test(s) FAILED\n", failed);
    return 1;
  }

  fprintf(stderr, "core-security-test: ALL PASSED\n");
  return 0;
}
