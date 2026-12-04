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
#include <aqbanking/banking_bankinfo.h>
#include <aqbanking/banking_imex.h>
#include <aqbanking/backendsupport/imexporter.h>
#include <aqbanking/backendsupport/imexporter_be.h>
#include <aqbanking/backendsupport/msgengine.h>
#include <aqbanking/types/imexporter_context.h>

#include "aqhbci/msglayer/msgcrypt_rxh_common.h"
#include "plugins/imexporters/csv/csv.h"
#include "plugins/parsers/swift/swift_l.h"
#include "plugins/parsers/swift/swift940_86.h"
#include "plugins/parsers/swift/swift_tag.h"

#include <gwenhywfar/buffer.h>
#include <gwenhywfar/cgui.h>
#include <gwenhywfar/db.h>
#include <gwenhywfar/directory.h>
#include <gwenhywfar/gwendate.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/msgengine.h>
#include <gwenhywfar/syncio_memory.h>
#include <gwenhywfar/xml.h>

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



static int _testCsvNullValueFromDb(AB_BANKING *ab)
{
  static const char csvData[]="10;EUR\n";
  AB_IMEXPORTER *ie;
  AB_IMEXPORTER_CONTEXT *ctx;
  GWEN_DB_NODE *params;
  GWEN_DB_NODE *subParams;
  GWEN_DB_NODE *cols;
  GWEN_SYNCIO *sio;
  int rv;

  ie=AB_ImExporterCSV_new(ab);
  if (ie==NULL) {
    fprintf(stderr, "FAIL: AB_ImExporterCSV_new returned NULL\n");
    return 1;
  }
  ctx=AB_ImExporterContext_new();
  params=GWEN_DB_Group_new("params");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "commaDecimal", ",");
  GWEN_DB_SetCharValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "commaThousands", ".");
  GWEN_DB_SetIntValue(params, GWEN_DB_FLAGS_OVERWRITE_VARS, "ignoreLines", 0);
  subParams=GWEN_DB_GetGroup(params, GWEN_DB_FLAGS_DEFAULT, "params");
  GWEN_DB_SetCharValue(subParams, GWEN_DB_FLAGS_OVERWRITE_VARS, "delimiter", ";");
  GWEN_DB_SetIntValue(subParams, GWEN_DB_FLAGS_OVERWRITE_VARS, "title", 0);
  cols=GWEN_DB_GetGroup(subParams, GWEN_DB_FLAGS_DEFAULT, "columns");
  GWEN_DB_SetCharValue(cols, GWEN_DB_FLAGS_OVERWRITE_VARS, "1", "units");
  GWEN_DB_SetCharValue(cols, GWEN_DB_FLAGS_OVERWRITE_VARS, "2", "value/currency");

  sio=GWEN_SyncIo_Memory_fromBuffer((const uint8_t *)csvData, (int)(sizeof(csvData)-1));
  rv=AB_ImExporter_Import(ie, ctx, sio, params);

  GWEN_SyncIo_free(sio);
  GWEN_DB_Group_free(params);
  AB_ImExporterContext_free(ctx);
  AB_ImExporter_free(ie);

  if (rv<0) {
    fprintf(stderr, "FAIL: CSV import with missing value/value failed unexpectedly (%d)\n", rv);
    return 1;
  }
  return 0;
}



static int _testBankingImexPathTraversal(AB_BANKING *ab)
{
  GWEN_BUFFER *outBuf;
  GWEN_DB_NODE *dbProf;
  GWEN_STRINGLIST *sl;
  int rv;

  outBuf=GWEN_Buffer_new(0, 256, 0, 1);
  dbProf=GWEN_DB_Group_new("profile");
  GWEN_DB_SetCharValue(dbProf, GWEN_DB_FLAGS_OVERWRITE_VARS, "name", "test");

  rv=AB_Banking_FindDataFileForImExporter(ab, "xml", "../etc/passwd", outBuf);
  if (rv>=0) {
    fprintf(stderr, "FAIL: FindDataFileForImExporter accepted ../etc/passwd\n");
    GWEN_DB_Group_free(dbProf);
    GWEN_Buffer_free(outBuf);
    return 1;
  }

  rv=AB_Banking_FindDataFileForImExporter(ab, "../evil", "camt.xml", outBuf);
  if (rv>=0) {
    fprintf(stderr, "FAIL: FindDataFileForImExporter accepted ../evil imexporter\n");
    GWEN_DB_Group_free(dbProf);
    GWEN_Buffer_free(outBuf);
    return 1;
  }

  rv=AB_Banking_FindDataFileForImExporter(ab, "xml", "sub\\file.xml", outBuf);
  if (rv>=0) {
    fprintf(stderr, "FAIL: FindDataFileForImExporter accepted backslash filename\n");
    GWEN_DB_Group_free(dbProf);
    GWEN_Buffer_free(outBuf);
    return 1;
  }

  rv=AB_Banking_SaveLocalImExporterProfile(ab, "xml", dbProf, "../escape.conf");
  if (rv>=0) {
    fprintf(stderr, "FAIL: SaveLocalImExporterProfile accepted ../escape.conf\n");
    GWEN_DB_Group_free(dbProf);
    GWEN_Buffer_free(outBuf);
    return 1;
  }

  rv=AB_Banking_SaveLocalImExporterProfile(ab, "../evil", dbProf, "ok.conf");
  if (rv>=0) {
    fprintf(stderr, "FAIL: SaveLocalImExporterProfile accepted ../evil imexporter\n");
    GWEN_DB_Group_free(dbProf);
    GWEN_Buffer_free(outBuf);
    return 1;
  }

  sl=AB_Banking_ListDataFilesForImExporter(ab, "../evil", "*.xml");
  if (sl!=NULL) {
    fprintf(stderr, "FAIL: ListDataFilesForImExporter accepted ../evil imexporter\n");
    GWEN_StringList_free(sl);
    GWEN_DB_Group_free(dbProf);
    GWEN_Buffer_free(outBuf);
    return 1;
  }

  GWEN_DB_Group_free(dbProf);
  GWEN_Buffer_free(outBuf);
  return 0;
}



static int _testMsgRxhBounds(void)
{
  if (AH_MsgRxh_GetParameters(AH_CryptMode_Rdh, -1)!=NULL ||
      AH_MsgRxh_GetParameters(AH_CryptMode_Rdh, -100)!=NULL ||
      AH_MsgRxh_GetParameters(AH_CryptMode_Rdh, 11)!=NULL ||
      AH_MsgRxh_GetParameters(AH_CryptMode_Rdh, 999)!=NULL ||
      AH_MsgRxh_GetParameters(AH_CryptMode_Rah, -1)!=NULL ||
      AH_MsgRxh_GetParameters(AH_CryptMode_Rah, 11)!=NULL) {
    fprintf(stderr, "FAIL: AH_MsgRxh_GetParameters accepted out-of-bounds version\n");
    return 1;
  }
  if (AH_MsgRxh_GetParameters(AH_CryptMode_Rdh, 10)==NULL ||
      AH_MsgRxh_GetParameters(AH_CryptMode_Rah, 10)==NULL) {
    fprintf(stderr, "FAIL: AH_MsgRxh_GetParameters rejected valid RDH-10/RAH-10\n");
    return 1;
  }
  return 0;
}



static int _testMsgEngineLittleEndianAndShifts(void)
{
  GWEN_MSGENGINE *e;
  GWEN_MSGENGINE_TYPEREAD_PTR typeReadFn;
  GWEN_XMLNODE *node;
  GWEN_BUFFER *msgbuf;
  GWEN_BUFFER *vbuf;
  const uint8_t leWord[2]={ 0x34, 0x12 };
  const uint8_t leDword[4]={ 0x78, 0x56, 0x34, 0x12 };
  const uint8_t beHighDword[4]={ 0x80, 0x00, 0x00, 0x01 };
  int rv;

  e=AB_MsgEngine_new();
  typeReadFn=GWEN_MsgEngine_GetTypeReadFunction(e);
  if (typeReadFn==NULL) {
    fprintf(stderr, "FAIL: AB_MsgEngine has NULL TypeRead function\n");
    GWEN_MsgEngine_free(e);
    return 1;
  }
  vbuf=GWEN_Buffer_new(0, 64, 0, 1);

  /* Little-endian word: 0x34, 0x12 -> 0x1234 = 4660 */
  node=GWEN_XMLNode_new(GWEN_XMLNodeTypeTag, "ELEM");
  GWEN_XMLNode_SetProperty(node, "type", "word");
  GWEN_XMLNode_SetProperty(node, "bigEndian", "0");
  msgbuf=GWEN_Buffer_new(0, 16, 0, 1);
  GWEN_Buffer_AppendBytes(msgbuf, (const char *)leWord, sizeof(leWord));
  GWEN_Buffer_Rewind(msgbuf);
  rv=typeReadFn(e, msgbuf, node, vbuf, 0, NULL);
  if (rv!=0 || strcmp(GWEN_Buffer_GetStart(vbuf), "4660")!=0) {
    fprintf(stderr, "FAIL: LE word expected 4660, got '%s' (rv=%d)\n", GWEN_Buffer_GetStart(vbuf), rv);
    GWEN_Buffer_free(msgbuf);
    GWEN_XMLNode_free(node);
    GWEN_Buffer_free(vbuf);
    GWEN_MsgEngine_free(e);
    return 1;
  }
  GWEN_Buffer_free(msgbuf);
  GWEN_XMLNode_free(node);
  GWEN_Buffer_Reset(vbuf);

  /* Little-endian dword: 0x78, 0x56, 0x34, 0x12 -> 0x12345678 = 305419896 */
  node=GWEN_XMLNode_new(GWEN_XMLNodeTypeTag, "ELEM");
  GWEN_XMLNode_SetProperty(node, "type", "dword");
  GWEN_XMLNode_SetProperty(node, "bigEndian", "0");
  msgbuf=GWEN_Buffer_new(0, 16, 0, 1);
  GWEN_Buffer_AppendBytes(msgbuf, (const char *)leDword, sizeof(leDword));
  GWEN_Buffer_Rewind(msgbuf);
  rv=typeReadFn(e, msgbuf, node, vbuf, 0, NULL);
  if (rv!=0 || strcmp(GWEN_Buffer_GetStart(vbuf), "305419896")!=0) {
    fprintf(stderr, "FAIL: LE dword expected 305419896, got '%s' (rv=%d)\n", GWEN_Buffer_GetStart(vbuf), rv);
    GWEN_Buffer_free(msgbuf);
    GWEN_XMLNode_free(node);
    GWEN_Buffer_free(vbuf);
    GWEN_MsgEngine_free(e);
    return 1;
  }
  GWEN_Buffer_free(msgbuf);
  GWEN_XMLNode_free(node);
  GWEN_Buffer_Reset(vbuf);

  /* Big-endian dword with MSB=0x80 must not trigger signed left-shift UB */
  node=GWEN_XMLNode_new(GWEN_XMLNodeTypeTag, "ELEM");
  GWEN_XMLNode_SetProperty(node, "type", "dword");
  GWEN_XMLNode_SetProperty(node, "bigEndian", "1");
  msgbuf=GWEN_Buffer_new(0, 16, 0, 1);
  GWEN_Buffer_AppendBytes(msgbuf, (const char *)beHighDword, sizeof(beHighDword));
  GWEN_Buffer_Rewind(msgbuf);
  rv=typeReadFn(e, msgbuf, node, vbuf, 0, NULL);
  if (rv!=0 || strcmp(GWEN_Buffer_GetStart(vbuf), "2147483649")!=0) {
    fprintf(stderr, "FAIL: BE high dword expected 2147483649, got '%s' (rv=%d)\n", GWEN_Buffer_GetStart(vbuf), rv);
    GWEN_Buffer_free(msgbuf);
    GWEN_XMLNode_free(node);
    GWEN_Buffer_free(vbuf);
    GWEN_MsgEngine_free(e);
    return 1;
  }
  GWEN_Buffer_free(msgbuf);
  GWEN_XMLNode_free(node);
  GWEN_Buffer_free(vbuf);
  GWEN_MsgEngine_free(e);
  return 0;
}



static int _testSwiftDatesAndUmlauts(void)
{
  const char *p;
  unsigned int bleft;
  GWEN_DATE *dt;
  GWEN_DATE *refDt;
  AHB_SWIFT_TAG *tg;
  GWEN_DB_NODE *dbData;
  GWEN_DB_NODE *cfg;
  int rv;

  /* Valid YYMMDD */
  p="261204";
  bleft=6;
  dt=AHB_SWIFT_ReadDateYYMMDD(&p, &bleft);
  if (dt==NULL || GWEN_Date_GetYear(dt)!=2026 || GWEN_Date_GetMonth(dt)!=12 || GWEN_Date_GetDay(dt)!=4) {
    fprintf(stderr, "FAIL: valid SWIFT YYMMDD rejected\n");
    GWEN_Date_free(dt);
    return 1;
  }
  GWEN_Date_free(dt);

  /* Non-digit YYMMDD must be rejected */
  p="26ab04";
  bleft=6;
  dt=AHB_SWIFT_ReadDateYYMMDD(&p, &bleft);
  if (dt!=NULL) {
    fprintf(stderr, "FAIL: non-digit SWIFT YYMMDD accepted\n");
    GWEN_Date_free(dt);
    return 1;
  }

  /* Non-ASCII bytes in YYMMDD must be rejected without signed-char ctype UB */
  p="\xc3\xa4\xc3\xb6\xc3\xbc";
  bleft=6;
  dt=AHB_SWIFT_ReadDateYYMMDD(&p, &bleft);
  if (dt!=NULL) {
    fprintf(stderr, "FAIL: UTF-8 umlaut SWIFT YYMMDD accepted\n");
    GWEN_Date_free(dt);
    return 1;
  }

  /* Non-digit MMDD with reference must be rejected */
  refDt=GWEN_Date_fromGregorian(2026, 12, 4);
  p="12ab";
  bleft=4;
  dt=AHB_SWIFT_ReadDateMMDDWithReference(&p, &bleft, refDt);
  if (dt!=NULL) {
    fprintf(stderr, "FAIL: non-digit SWIFT MMDD accepted\n");
    GWEN_Date_free(dt);
    GWEN_Date_free(refDt);
    return 1;
  }

  p="1204";
  bleft=4;
  dt=AHB_SWIFT_ReadDateMMDDWithReference(&p, &bleft, refDt);
  if (dt==NULL || GWEN_Date_GetMonth(dt)!=12 || GWEN_Date_GetDay(dt)!=4) {
    fprintf(stderr, "FAIL: valid SWIFT MMDD rejected\n");
    GWEN_Date_free(dt);
    GWEN_Date_free(refDt);
    return 1;
  }
  GWEN_Date_free(dt);
  GWEN_Date_free(refDt);

  /* Structured :86: with German UTF-8 umlauts must parse cleanly without signed-char UB */
  tg=AHB_SWIFT_Tag_new("86", "166?20SVWZ+\xc3\x9c""berweisung f\xc3\xbc""r M\xc3\xbc""ller?32J\xc3\xb6""rg B\xc3\xa4""cker");
  dbData=GWEN_DB_Group_new("tx");
  cfg=GWEN_DB_Group_new("cfg");
  rv=AHB_SWIFT940_Parse_86(tg, GWEN_DB_FLAGS_DEFAULT, dbData, cfg);
  AHB_SWIFT_Tag_free(tg);
  GWEN_DB_Group_free(cfg);
  GWEN_DB_Group_free(dbData);
  if (rv!=0) {
    fprintf(stderr, "FAIL: AHB_SWIFT940_Parse_86 failed on UTF-8 umlauts (%d)\n", rv);
    return 1;
  }

  /* Unstructured :86: with KTO/BLZ + umlauts */
  tg=AHB_SWIFT_Tag_new("86", "KTO/BLZ 12345678/10010010 M\xc3\xbc""ller \xc3\x9f");
  dbData=GWEN_DB_Group_new("tx");
  cfg=GWEN_DB_Group_new("cfg");
  rv=AHB_SWIFT940_Parse_86(tg, GWEN_DB_FLAGS_DEFAULT, dbData, cfg);
  AHB_SWIFT_Tag_free(tg);
  GWEN_DB_Group_free(cfg);
  GWEN_DB_Group_free(dbData);
  if (rv!=0) {
    fprintf(stderr, "FAIL: unstructured AHB_SWIFT940_Parse_86 failed on UTF-8 umlauts (%d)\n", rv);
    return 1;
  }

  return 0;
}



static int _testSharedDataDirCasePreservation(const char *mixedTmpDir)
{
  AB_BANKING *abMixed;
  GWEN_BUFFER *buf;
  const char *s;
  int rv;

  abMixed=AB_Banking_new("case_test", mixedTmpDir, 0);
  buf=GWEN_Buffer_new(0, 256, 0, 1);
  rv=AB_Banking_GetSharedDataDir(abMixed, "MyShare", buf);
  s=GWEN_Buffer_GetStart(buf);
  if (rv!=0 || strncmp(s, mixedTmpDir, strlen(mixedTmpDir))!=0 || strstr(s, "myshare")==NULL) {
    fprintf(stderr, "FAIL: AB_Banking_GetSharedDataDir corrupted dataDir case: '%s' (expected prefix '%s')\n",
            s?s:"(null)", mixedTmpDir);
    GWEN_Buffer_free(buf);
    AB_Banking_free(abMixed);
    return 1;
  }

  /* Non-ASCII IBAN check must fail cleanly without signed-char toupper UB */
  if (AB_Banking_CheckIban("DE89\xc3\xa4""00400440532013000")==0) {
    fprintf(stderr, "FAIL: AB_Banking_CheckIban accepted non-ASCII IBAN\n");
    GWEN_Buffer_free(buf);
    AB_Banking_free(abMixed);
    return 1;
  }

  GWEN_Buffer_free(buf);
  AB_Banking_free(abMixed);
  return 0;
}



int main(int argc, char **argv)
{
  char baseTmp[192];
  char tmpDir[256];
  GWEN_GUI *gui;
  AB_BANKING *ab;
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
  snprintf(tmpDir, sizeof(tmpDir), "%s\\AqB-FintsImexSecTest-%d", baseTmp, _getpid());
#else
  snprintf(tmpDir, sizeof(tmpDir), "%s/AqB-FintsImexSecTest-%lu", baseTmp, (unsigned long)getpid());
#endif
  GWEN_Directory_Create(tmpDir);

  ab=AB_Banking_new("fints_imex_security_test", tmpDir, 0);

  failed+=_testCsvNullValueFromDb(ab);
  failed+=_testBankingImexPathTraversal(ab);
  failed+=_testMsgRxhBounds();
  failed+=_testMsgEngineLittleEndianAndShifts();
  failed+=_testSwiftDatesAndUmlauts();
  failed+=_testSharedDataDirCasePreservation(tmpDir);

  AB_Banking_free(ab);
  GWEN_Gui_SetGui(NULL);
  GWEN_Gui_free(gui);
  _removeTree(tmpDir);
  GWEN_Fini();

  if (failed) {
    fprintf(stderr, "fints-imex-security-test: %d test(s) FAILED\n", failed);
    return 1;
  }

  fprintf(stderr, "fints-imex-security-test: ALL PASSED\n");
  return 0;
}
