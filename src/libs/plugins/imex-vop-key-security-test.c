/***************************************************************************
 * Regression tests for ERI2, OFX, Q43, imexporter encoders, VoP result,   *
 * AqHBCI job/jobqueue secret handling, and openhbci1 plugin dispatch.     *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <aqbanking/banking.h>
#include <aqbanking/banking_be.h>
#include <aqbanking/backendsupport/imexporter.h>
#include <aqbanking/backendsupport/imexporter_be.h>
#include <aqbanking/types/imexporter_context.h>
#include <aqbanking/types/imexporter_accountinfo.h>
#include <aqbanking/types/transaction.h>

#include "imexporters/eri2/eri2.h"
#include "imexporters/ofx/ofx.h"
#include "imexporters/q43/q43.h"

#include "aqhbci/admjobs/vop_result.h"
#include "aqhbci/joblayer/jobqueue_l.h"

#include <gwenhywfar/buffer.h>
#include <gwenhywfar/cgui.h>
#include <gwenhywfar/db.h>
#include <gwenhywfar/error.h>
#include <gwenhywfar/gui.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/pathmanager.h>
#include <gwenhywfar/syncio_memory.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


static int g_failures=0;


#define CHECK_EXPR(expr) \
  do { \
    if (!(expr)) { \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, (int)__LINE__, #expr); \
      g_failures++; \
    } \
  } while (0)


static int _copyFile(const char *srcPath, const char *dstPath)
{
  FILE *inFp;
  FILE *outFp;
  char buf[4096];
  size_t n;

  inFp=fopen(srcPath, "rb");
  if (inFp==NULL)
    return -1;
  outFp=fopen(dstPath, "wb");
  if (outFp==NULL) {
    fclose(inFp);
    return -1;
  }
  while ((n=fread(buf, 1, sizeof(buf), inFp))>0) {
    if (fwrite(buf, 1, n, outFp)!=n) {
      fclose(inFp);
      fclose(outFp);
      return -1;
    }
  }
  fclose(inFp);
  if (fclose(outFp)!=0)
    return -1;
  return 0;
}


static int _testImExporterEncoders(void)
{
  char *dtaBuf;
  char *isoBuf;
  GWEN_BUFFER *out;

  /* Exact-length non-NUL-terminated buffers catch any 1-byte OOB read under ASan */
  dtaBuf=(char *)malloc(4);
  isoBuf=(char *)malloc(4);
  CHECK_EXPR(dtaBuf!=NULL && isoBuf!=NULL);
  if (dtaBuf==NULL || isoBuf==NULL) {
    free(dtaBuf);
    free(isoBuf);
    return 1;
  }

  dtaBuf[0]='A';
  dtaBuf[1]=0x5b; /* AE -> UTF-8 C3 84 */
  dtaBuf[2]=0x7e; /* ss -> UTF-8 C3 9F */
  dtaBuf[3]='Z';

  isoBuf[0]='A';
  isoBuf[1]=(char)0xe4; /* ae -> UTF-8 C3 A4 */
  isoBuf[2]=(char)0xdf; /* ss -> UTF-8 C3 9F */
  isoBuf[3]='Z';

  out=GWEN_Buffer_new(0, 32, 0, 1);
  AB_ImExporter_DtaToUtf8(dtaBuf, 4, out);
  CHECK_EXPR(strcmp(GWEN_Buffer_GetStart(out), "A\xc3\x84\xc3\x9f" "Z")==0);
  GWEN_Buffer_Reset(out);

  AB_ImExporter_DtaToUtf8(dtaBuf, 0, out);
  AB_ImExporter_DtaToUtf8(dtaBuf, -2, out);
  AB_ImExporter_DtaToUtf8(dtaBuf, INT_MIN, out);
  AB_ImExporter_DtaToUtf8(NULL, 4, out);
  AB_ImExporter_DtaToUtf8(dtaBuf, 4, NULL);
  CHECK_EXPR(GWEN_Buffer_GetUsedBytes(out)==0);

  AB_ImExporter_Iso8859_1ToUtf8(isoBuf, 4, out);
  CHECK_EXPR(strcmp(GWEN_Buffer_GetStart(out), "A\xc3\xa4\xc3\x9f" "Z")==0);
  GWEN_Buffer_Reset(out);

  AB_ImExporter_Iso8859_1ToUtf8(isoBuf, 0, out);
  AB_ImExporter_Iso8859_1ToUtf8(isoBuf, -2, out);
  AB_ImExporter_Iso8859_1ToUtf8(isoBuf, INT_MIN, out);
  AB_ImExporter_Iso8859_1ToUtf8(NULL, 4, out);
  AB_ImExporter_Iso8859_1ToUtf8(isoBuf, 4, NULL);
  CHECK_EXPR(GWEN_Buffer_GetUsedBytes(out)==0);

  GWEN_Buffer_free(out);
  free(dtaBuf);
  free(isoBuf);
  return 0;
}


static int _testVopResultLifecycle(void)
{
  AH_VOP_RESULT *vr;

  CHECK_EXPR(AH_VopResultCode_fromString(NULL)==AH_VopResultCodeNone);
  CHECK_EXPR(AH_VopResultCode_fromString("RCVC")==AH_VopResultCodeMatch);
  CHECK_EXPR(AH_VopResultCode_fromString("RVMC")==AH_VopResultCodeCloseMatch);
  CHECK_EXPR(AH_VopResultCode_fromString("RVNM")==AH_VopResultCodeNoMatch);
  CHECK_EXPR(AH_VopResultCode_fromString("RVNA")==AH_VopResultCodeNotAvailable);
  CHECK_EXPR(AH_VopResultCode_fromString("PDNG")==AH_VopResultCodePending);
  CHECK_EXPR(AH_VopResultCode_fromString("UNKNOWN")==AH_VopResultCodeNone);

  vr=AH_VopResult_new();
  CHECK_EXPR(vr!=NULL);
  if (vr!=NULL) {
    AH_VopResult_SetLocalBic(vr, "TESTDEFFXXX");
    AH_VopResult_SetRemoteIban(vr, "DE89370400440532013000");
    AH_VopResult_SetRemoteName(vr, "Test Recipient");
    AH_VopResult_SetAltRemoteName(vr, "Test Recipient GmbH");
    AH_VopResult_SetResult(vr, AH_VopResultCodeCloseMatch);
    CHECK_EXPR(strcmp(AH_VopResult_GetLocalBic(vr), "TESTDEFFXXX")==0);
    CHECK_EXPR(strcmp(AH_VopResult_GetRemoteIban(vr), "DE89370400440532013000")==0);
    CHECK_EXPR(strcmp(AH_VopResult_GetRemoteName(vr), "Test Recipient")==0);
    CHECK_EXPR(strcmp(AH_VopResult_GetAltRemoteName(vr), "Test Recipient GmbH")==0);
    AH_VopResult_free(vr);
  }
  return 0;
}


static int _importWithBuffer(AB_IMEXPORTER *ie, const uint8_t *data, uint32_t len, AB_IMEXPORTER_CONTEXT *ctx)
{
  GWEN_SYNCIO *sio;
  GWEN_DB_NODE *params;
  int rv;

  sio=GWEN_SyncIo_Memory_fromBuffer(data, (int)len);
  if (sio==NULL)
    return GWEN_ERROR_MEMORY_FULL;
  GWEN_SyncIo_Connect(sio);
  params=GWEN_DB_Group_new("params");
  rv=AB_ImExporter_Import(ie, ctx, sio, params);
  GWEN_DB_Group_free(params);
  GWEN_SyncIo_Disconnect(sio);
  GWEN_SyncIo_free(sio);
  return rv;
}


static int _testQ43BoundsAndDigits(AB_BANKING *ab)
{
  AB_IMEXPORTER *ie;
  AB_IMEXPORTER_CONTEXT *ctx;
  const char *shortRec88="88\n";
  const uint8_t nonAsciiRec[3]={ 0x80, 0xff, '\n' };
  char validDoc[512];
  char rec11[82];
  char rec22[82];
  char rec33[82];
  char rec88[82];
  int rv;

  ie=AB_ImExporterQ43_new(ab);
  CHECK_EXPR(ie!=NULL);
  if (ie==NULL)
    return 1;

  /* 1. Short record 88 must fail cleanly without OOB read at p+20 */
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)shortRec88, (uint32_t)strlen(shortRec88), ctx);
  CHECK_EXPR(rv==GWEN_ERROR_BAD_DATA);
  AB_ImExporterContext_free(ctx);

  /* 2. High-byte record header must fail cleanly without signed-char UB */
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, nonAsciiRec, (uint32_t)sizeof(nonAsciiRec), ctx);
  CHECK_EXPR(rv==GWEN_ERROR_BAD_DATA);
  AB_ImExporterContext_free(ctx);

  /* 3. Valid Q43 document with full-length record 88 succeeds */
  memset(rec11, ' ', 80);
  memcpy(rec11, "11", 2);
  memcpy(rec11+2, "12345678", 8);
  memcpy(rec11+10, "0000123456", 10);
  memcpy(rec11+47, "978", 3);
  rec11[80]='\n';
  rec11[81]='\0';

  memset(rec22, ' ', 80);
  memcpy(rec22, "22", 2);
  memcpy(rec22+10, "260115", 6);
  memcpy(rec22+16, "260115", 6);
  rec22[27]='2';
  memcpy(rec22+28, "00000000012345", 14);
  rec22[80]='\n';
  rec22[81]='\0';

  memset(rec33, ' ', 80);
  memcpy(rec33, "33", 2);
  rec33[80]='\n';
  rec33[81]='\0';

  memset(rec88, ' ', 80);
  memcpy(rec88, "88999999999999999999000003", 26);
  rec88[80]='\n';
  rec88[81]='\0';

  snprintf(validDoc, sizeof(validDoc), "%s%s%s%s", rec11, rec22, rec33, rec88);
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)validDoc, (uint32_t)strlen(validDoc), ctx);
  CHECK_EXPR(rv==0);
  CHECK_EXPR(AB_ImExporterContext_GetFirstAccountInfo(ctx)!=NULL);
  AB_ImExporterContext_free(ctx);

  /* 4. Record 22 with non-digit high-byte dates must not crash */
  rec22[10]=(char)0xff;
  rec22[16]=(char)0xfe;
  snprintf(validDoc, sizeof(validDoc), "%s%s%s%s", rec11, rec22, rec33, rec88);
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)validDoc, (uint32_t)strlen(validDoc), ctx);
  CHECK_EXPR(rv==0);
  AB_ImExporterContext_free(ctx);

  AB_ImExporter_free(ie);
  return 0;
}


static int _testOfxMissingAccountAndLeaks(AB_BANKING *ab)
{
  AB_IMEXPORTER *ie;
  AB_IMEXPORTER_CONTEXT *ctx;
  static const char *ofxNoAcctTran=
    "<OFX><BANKMSGSRSV1><STMTTRNRS><STMTRS><CURDEF>EUR"
    "<BANKTRANLIST><STMTTRN><TRNTYPE>DEBIT<DTPOSTED>20260101"
    "<TRNAMT>-10.00<FITID>1<NAME>Test</STMTTRN></BANKTRANLIST>"
    "</STMTRS></STMTTRNRS></BANKMSGSRSV1></OFX>";
  static const char *ofxNoAcctLedgerBal=
    "<OFX><BANKMSGSRSV1><STMTTRNRS><STMTRS><CURDEF>EUR"
    "<LEDGERBAL><BALAMT>100.00<DTASOF>20260101</LEDGERBAL>"
    "</STMTRS></STMTTRNRS></BANKMSGSRSV1></OFX>";
  static const char *ofxNoAcctAvailBal=
    "<OFX><BANKMSGSRSV1><STMTTRNRS><STMTRS><CURDEF>EUR"
    "<AVAILBAL><BALAMT>100.00<DTASOF>20260101</AVAILBAL>"
    "</STMTRS></STMTTRNRS></BANKMSGSRSV1></OFX>";
  static const char *ofxNoAcctInvTran=
    "<OFX><INVSTMTMSGSRSV1><INVSTMTTRNRS><INVSTMTRS><CURDEF>EUR"
    "<INVTRANLIST><BUYSTOCK><INVBUY><INVTRAN><FITID>1<DTTRADE>20260101"
    "<MEMO>Buy</INVTRAN><SECID><UNIQUEID>12345<UNIQUEIDTYPE>CUSIP</SECID>"
    "<UNITS>2<UNITPRICE>10<TOTAL>-20</INVBUY><BUYTYPE>BUY</BUYSTOCK>"
    "</INVTRANLIST></INVSTMTRS></INVSTMTTRNRS></INVSTMTMSGSRSV1></OFX>";
  static const char *ofxIgnoreNested=
    "<OFX><FOO><BAR></BAR></FOO></OFX>";
  static const char *ofxValidBankDates=
    "<OFX><BANKMSGSRSV1><STMTTRNRS><STMTRS><CURDEF>EUR"
    "<BANKACCTFROM><BANKID>12345678<ACCTID>0000123456<ACCTTYPE>CHECKING</BANKACCTFROM>"
    "<BANKTRANLIST><DTSTART>20260101<DTEND>20260131"
    "<STMTTRN><TRNTYPE>DEBIT<DTPOSTED>20260101<TRNAMT>-10.00<FITID>1<NAME>Test</STMTTRN>"
    "</BANKTRANLIST></STMTRS></STMTTRNRS></BANKMSGSRSV1></OFX>";
  static const char *ofxValidInvAll=
    "<OFX><INVSTMTMSGSRSV1><INVSTMTTRNRS><INVSTMTRS><CURDEF>EUR"
    "<INVACCTFROM><BROKERID>BRK1<ACCTID>ACC1</INVACCTFROM>"
    "<INVTRANLIST><DTSTART>20260101<DTEND>20260131"
    "<BUYSTOCK><INVBUY><INVTRAN><FITID>1<DTTRADE>20260101<MEMO>Buy</INVTRAN>"
    "<SECID><UNIQUEID>12345<UNIQUEIDTYPE>CUSIP</SECID>"
    "<UNITS>2<UNITPRICE>10<TOTAL>-20</INVBUY><BUYTYPE>BUY</BUYSTOCK>"
    "<BUYMF><INVBUY><INVTRAN><FITID>4<DTTRADE>20260104<MEMO>BuyMF</INVTRAN>"
    "<SECID><UNIQUEID>54321<UNIQUEIDTYPE>CUSIP</SECID>"
    "<UNITS>1<UNITPRICE>15<TOTAL>-15</INVBUY><BUYTYPE>BUY</BUYMF>"
    "<INCOME><INVTRAN><FITID>2<DTTRADE>20260102<MEMO>Div</INVTRAN>"
    "<SECID><UNIQUEID>12345<UNIQUEIDTYPE>CUSIP</SECID>"
    "<INCOMETYPE>DIV<TOTAL>5.00</INCOME>"
    "<REINVEST><INVTRAN><FITID>3<DTTRADE>20260103<MEMO>Reinv</INVTRAN>"
    "<SECID><UNIQUEID>12345<UNIQUEIDTYPE>CUSIP</SECID>"
    "<INCOMETYPE>DIV<TOTAL>-5.00<UNITS>0.5<UNITPRICE>10</REINVEST>"
    "</INVTRANLIST></INVSTMTRS></INVSTMTTRNRS></INVSTMTMSGSRSV1></OFX>";
  int rv;

  ie=AB_ImExporterOFX_new(ab);
  CHECK_EXPR(ie!=NULL);
  if (ie==NULL)
    return 1;

  /* Nested unknown/ignored tags exercise AIO_OfxGroup_Ignore_EndTag without heap-use-after-free */
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxIgnoreNested, (uint32_t)strlen(ofxIgnoreNested), ctx);
  CHECK_EXPR(rv==0);
  AB_ImExporterContext_free(ctx);

  /* Valid bank statement with DTSTART/DTEND exercises BANKTRANLIST FreeData under LSan */
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxValidBankDates, (uint32_t)strlen(ofxValidBankDates), ctx);
  CHECK_EXPR(rv==0);
  CHECK_EXPR(AB_ImExporterContext_GetFirstAccountInfo(ctx)!=NULL);
  AB_ImExporterContext_free(ctx);

  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxNoAcctTran, (uint32_t)strlen(ofxNoAcctTran), ctx);
  CHECK_EXPR(rv<0);
  AB_ImExporterContext_free(ctx);

  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxNoAcctLedgerBal, (uint32_t)strlen(ofxNoAcctLedgerBal), ctx);
  CHECK_EXPR(rv<0);
  AB_ImExporterContext_free(ctx);

  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxNoAcctAvailBal, (uint32_t)strlen(ofxNoAcctAvailBal), ctx);
  CHECK_EXPR(rv<0);
  AB_ImExporterContext_free(ctx);

  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxNoAcctInvTran, (uint32_t)strlen(ofxNoAcctInvTran), ctx);
  CHECK_EXPR(rv<0);
  AB_ImExporterContext_free(ctx);

  /* Valid investment statement exercises BUYSTOCK/INCOME/REINVEST free paths under LSan */
  ctx=AB_ImExporterContext_new();
  rv=_importWithBuffer(ie, (const uint8_t *)ofxValidInvAll, (uint32_t)strlen(ofxValidInvAll), ctx);
  CHECK_EXPR(rv==0);
  CHECK_EXPR(AB_ImExporterContext_GetFirstAccountInfo(ctx)!=NULL);
  AB_ImExporterContext_free(ctx);

  AB_ImExporter_free(ie);
  return 0;
}


static void _buildEri2Rec1(uint8_t *out, const char *amount13)
{
  memset(out, ' ', 128);
  memcpy(out+0, "0012345678", 10);
  memcpy(out+10, "EUR", 3);
  memcpy(out+13, "99999", 5);
  memcpy(out+18, "99999", 5);
  out[23]='2';
  memcpy(out+24, "001", 3);
  memcpy(out+27, "00001", 5);
  out[32]='0';
  memcpy(out+33, "00001", 5);
  memcpy(out+38, "0000098765", 10);
  memcpy(out+48, "TEST PAYEE", 10);
  out[72]='0';
  memcpy(out+73, amount13, 13);
  out[86]='C';
  memcpy(out+87, "260101", 6);
  memcpy(out+93, "260101", 6);
  memcpy(out+99, "0001", 4);
  memcpy(out+103, "00001", 5);
  memcpy(out+108, "REF1234567890123", 16);
  memcpy(out+124, "01", 2);
  out[128]='\n';
}


static void _buildEri2Rec2(uint8_t *out, char numExtra)
{
  memset(out, ' ', 128);
  memcpy(out+0, "0012345678", 10);
  memcpy(out+10, "EUR", 3);
  memcpy(out+13, "99999", 5);
  memcpy(out+18, "99999", 5);
  out[23]='3';
  memcpy(out+56, "PURPOSE LINE 1", 14);
  memcpy(out+88, "PURPOSE LINE 2", 14);
  out[120]=numExtra;
  out[128]='\n';
}


static void _buildEri2Rec3(uint8_t *out, uint8_t b3, uint8_t b4, uint8_t b5)
{
  memset(out, ' ', 128);
  memcpy(out+0, "0012345678", 10);
  memcpy(out+10, "EUR", 3);
  memcpy(out+13, "99999", 5);
  memcpy(out+18, "99999", 5);
  out[23]='4';
  memset(out+24, b3, 32);
  memset(out+56, b4, 32);
  memset(out+88, b5, 32);
  out[128]='\n';
}


static int _testEri2StackBofAndSafety(AB_BANKING *ab, const char *tmpRoot)
{
  char dir1[512];
  char dir2[512];
  char dir3[512];
  char xmlDst[512];
  AB_IMEXPORTER *ie;
  AB_IMEXPORTER_CONTEXT *ctx;
  uint8_t doc[4 * 129];
  int rv;

  snprintf(dir1, sizeof(dir1), "%s/aqbanking", tmpRoot);
  snprintf(dir2, sizeof(dir2), "%s/aqbanking/imexporters", tmpRoot);
  snprintf(dir3, sizeof(dir3), "%s/aqbanking/imexporters/eri2", tmpRoot);
  snprintf(xmlDst, sizeof(xmlDst), "%s/aqbanking/imexporters/eri2/eriformat.xml", tmpRoot);

  CHECK_EXPR(mkdir(dir1, 0700)==0);
  CHECK_EXPR(mkdir(dir2, 0700)==0);
  CHECK_EXPR(mkdir(dir3, 0700)==0);
  CHECK_EXPR(_copyFile(ERI2_XML_SRC, xmlDst)==0);

  GWEN_PathManager_AddPath(AB_PM_LIBNAME, AB_PM_LIBNAME, AB_PM_DATADIR, tmpRoot);

  ie=AB_ImExporterERI2_new(ab);
  CHECK_EXPR(ie!=NULL);
  if (ie!=NULL) {
    AB_IMEXPORTER_ACCOUNTINFO *nullAcc;
    AB_IMEXPORTER_ACCOUNTINFO *iea;
    const AB_TRANSACTION *t;
    const char *purpose;

    /* 1. 96-byte ISO-8859-1 umlauts expand to 192 UTF-8 bytes in HandleRec4 (was 95-byte stack BOF) */
    _buildEri2Rec1(doc, "0000000012345");
    _buildEri2Rec2(doc+129, '2');
    _buildEri2Rec3(doc+2*129, 'A', 'B', 'C');
    _buildEri2Rec3(doc+3*129, 0xe4, 0xf6, 0xfc);

    ctx=AB_ImExporterContext_new();
    /* Also pre-populate an AccountInfo with NULL accountNumber to verify strcmp guard */
    nullAcc=AB_ImExporterAccountInfo_new();
    AB_ImExporterContext_AddAccountInfo(ctx, nullAcc);

    rv=_importWithBuffer(ie, doc, (uint32_t)sizeof(doc), ctx);
    CHECK_EXPR(rv==0);
    iea=AB_ImExporterContext_GetFirstAccountInfo(ctx);
    while (iea!=NULL) {
      const char *an=AB_ImExporterAccountInfo_GetAccountNumber(iea);

      if (an && strcmp(an, "12345678")==0)
        break;
      iea=AB_ImExporterAccountInfo_List_Next(iea);
    }
    CHECK_EXPR(iea!=NULL);
    if (iea!=NULL) {
      t=AB_ImExporterAccountInfo_GetFirstTransaction(iea, 0, 0);
      CHECK_EXPR(t!=NULL);
      if (t!=NULL) {
        purpose=AB_Transaction_GetPurpose(t);
        CHECK_EXPR(purpose!=NULL && strlen(purpose)>=192);
      }
    }
    AB_ImExporterContext_free(ctx);

    /* 2. Malformed Amount must fail closed with GWEN_ERROR_BAD_DATA instead of NULL deref */
    _buildEri2Rec1(doc, "ABCDEFGHIJKLM");
    ctx=AB_ImExporterContext_new();
    rv=_importWithBuffer(ie, doc, 129, ctx);
    CHECK_EXPR(rv==GWEN_ERROR_BAD_DATA);
    AB_ImExporterContext_free(ctx);

    /* 3. Truncated RecordType3 (declares 2, only 1 follows) must return GWEN_ERROR_BAD_DATA, not 0 */
    _buildEri2Rec1(doc, "0000000012345");
    _buildEri2Rec2(doc+129, '2');
    _buildEri2Rec3(doc+2*129, 'A', 'B', 'C');
    ctx=AB_ImExporterContext_new();
    rv=_importWithBuffer(ie, doc, 3*129, ctx);
    CHECK_EXPR(rv==GWEN_ERROR_BAD_DATA);
    AB_ImExporterContext_free(ctx);

    AB_ImExporter_free(ie);
  }

  unlink(xmlDst);
  rmdir(dir3);
  rmdir(dir2);
  rmdir(dir1);
  return 0;
}


static int _testOpenHbci1Dispatch(AB_BANKING *ab)
{
#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_OPENHBCI1
  AB_IMEXPORTER_CONTEXT *ctx;
  GWEN_SYNCIO *sio;
  GWEN_DB_NODE *dbProfile;
  const uint8_t emptyBuf[1]={ '\n' };
  int rv;

  /* Before the fix, AB_Banking__CreateImExporterPlugin matched "ofx" instead of
   * "openhbci1", so AB_Banking_Import(ab, "openhbci1", ...) returned GWEN_ERROR_NOT_FOUND. */
  ctx=AB_ImExporterContext_new();
  dbProfile=GWEN_DB_Group_new("profile");
  sio=GWEN_SyncIo_Memory_fromBuffer(emptyBuf, 1);
  GWEN_SyncIo_Connect(sio);
  rv=AB_Banking_Import(ab, "openhbci1", ctx, sio, dbProfile);
  CHECK_EXPR(rv!=GWEN_ERROR_NOT_FOUND);
  GWEN_SyncIo_Disconnect(sio);
  GWEN_SyncIo_free(sio);
  GWEN_DB_Group_free(dbProfile);
  AB_ImExporterContext_free(ctx);
#else
  (void)ab;
#endif
  return 0;
}


static int _testJobQueueSecretWipe(void)
{
  AB_USER *u;
  AH_JOBQUEUE *jq;

  u=AB_User_new();
  CHECK_EXPR(u!=NULL);
  if (u!=NULL) {
    jq=AH_JobQueue_new(u);
    CHECK_EXPR(jq!=NULL);
    if (jq!=NULL) {
      AH_JobQueue_SetUsedPin(jq, "mock-pin-12345");
      AH_JobQueue_SetUsedPin(jq, AH_JobQueue_GetUsedPin(jq));
      CHECK_EXPR(AH_JobQueue_GetUsedPin(jq)!=NULL &&
                 strcmp(AH_JobQueue_GetUsedPin(jq), "mock-pin-12345")==0);
      AH_JobQueue_SetUsedPin(jq, "mock-pin-67890");
      AH_JobQueue_SetUsedTan(jq, "mock-tan-111111");
      AH_JobQueue_SetUsedTan(jq, AH_JobQueue_GetUsedTan(jq));
      CHECK_EXPR(AH_JobQueue_GetUsedTan(jq)!=NULL &&
                 strcmp(AH_JobQueue_GetUsedTan(jq), "mock-tan-111111")==0);
      AH_JobQueue_SetUsedTan(jq, "mock-tan-222222");
      AH_JobQueue_free(jq);
    }
    AB_User_free(u);
  }
  return 0;
}


int main(int argc, char **argv)
{
  GWEN_GUI *gui;
  AB_BANKING *ab;
  char tmpRoot[256];
  char cfgDir[320];

  (void)argc;
  (void)argv;

  if (GWEN_Init()!=0)
    return 1;

  gui=GWEN_Gui_CGui_new();
  if (gui!=NULL) {
    GWEN_Gui_AddFlags(gui, GWEN_GUI_FLAGS_NONINTERACTIVE);
    GWEN_Gui_SetGui(gui);
  }

  snprintf(tmpRoot, sizeof(tmpRoot), "/tmp/aqb-imex-vop-test-%lu", (unsigned long)getpid());
  snprintf(cfgDir, sizeof(cfgDir), "%s/cfg", tmpRoot);
  CHECK_EXPR(mkdir(tmpRoot, 0700)==0);
  CHECK_EXPR(mkdir(cfgDir, 0700)==0);

  ab=AB_Banking_new("imex_vop_key_security_test", cfgDir, 0);
  CHECK_EXPR(ab!=NULL);
  if (ab!=NULL) {
    CHECK_EXPR(AB_Banking_Init(ab)==0);
    _testImExporterEncoders();
    _testVopResultLifecycle();
    _testQ43BoundsAndDigits(ab);
    _testOfxMissingAccountAndLeaks(ab);
    _testEri2StackBofAndSafety(ab, tmpRoot);
    _testOpenHbci1Dispatch(ab);
    _testJobQueueSecretWipe();
    AB_Banking_Fini(ab);
    AB_Banking_free(ab);
  }

  rmdir(cfgDir);
  rmdir(tmpRoot);
  if (gui!=NULL) {
    GWEN_Gui_SetGui(NULL);
    GWEN_Gui_free(gui);
  }
  GWEN_Fini();
  return g_failures ? 1 : 0;
}
