/***************************************************************************
 * Regression tests for AqFinTS session security fixes:                    *
 * - s_decrypt_hbci.c: lenDecKey underflow/overflow bounds + secret wipe   *
 * - s_sign_pintan.c: WriteSegment error must return NULL (no UAF/2x free) *
 * - s_verify.c / s_decrypt.c: NULL keyDescr guard (no NULL deref)         *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <gwenhywfar/buffer.h>
#include <gwenhywfar/cryptkeysym.h>
#include <gwenhywfar/db.h>
#include <gwenhywfar/debug.h>
#include <gwenhywfar/error.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/list1.h>
#include <gwenhywfar/misc.h>
#include <gwenhywfar/padd.h>
#include <gwenhywfar/text.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>


/* Block generated AqFinTS headers so this test compiles and runs under
 * make check regardless of --with-backends. */
#define AQFINTS_SESSION_DECRYPT_HBCI_H
#define AQFINTS_SESSION_SIGN_PINTAN_H
#define AQFINTS_SESSION_VERIFY_PINTAN_H
#define AQFINTS_SESSION_VERIFY_HBCI_H
#define AQFINTS_SESSION_DECRYPT_PINTAN_H
#define AQFINTS_SESSION_VERIFY_H
#define AQFINTS_SESSION_DECRYPT_H
#define AQFINTS_SESSION_DECODE_H
#define AQFINTS_PARSER_H
#define AQFINTS_LOGDOMAIN "aqfints"

#define AQFINTS_SEGMENT_RTFLAGS_ENCRYPTED 0x00010000
#define AQFINTS_SEGMENT_RTFLAGS_SIGNED    0x00020000
#define AQFINTS_MESSAGE_FLAGS_DELAYED_VERIFY 0x00000001

typedef enum {
  AQFINTS_CryptParams_CryptAlgoUnknown=0,
  AQFINTS_CryptParams_CryptAlgoTwoKeyTripleDes=13,
  AQFINTS_CryptParams_CryptAlgoAes256=14
} AQFINTS_CRYPTPARAMS_CRYPTALGO;

typedef struct AQFINTS_CRYPTPARAMS {
  AQFINTS_CRYPTPARAMS_CRYPTALGO cryptAlgo;
} AQFINTS_CRYPTPARAMS;

typedef struct AQFINTS_KEYDESCR {
  char *pin;
  char *tan;
} AQFINTS_KEYDESCR;

typedef struct AQFINTS_SEGMENT AQFINTS_SEGMENT;
GWEN_LIST_FUNCTION_DEFS(AQFINTS_SEGMENT, AQFINTS_Segment)

struct AQFINTS_SEGMENT {
  GWEN_LIST_ELEMENT(AQFINTS_SEGMENT)
  char *code;
  int segNum;
  uint32_t rtFlags;
  GWEN_DB_NODE *dbData;
};

static void AQFINTS_Segment_free(AQFINTS_SEGMENT *seg);
GWEN_LIST_FUNCTIONS(AQFINTS_SEGMENT, AQFINTS_Segment)

typedef struct AQFINTS_PARSER {
  AQFINTS_SEGMENT *defSeg;
} AQFINTS_PARSER;

typedef struct AQFINTS_SESSION {
  AQFINTS_PARSER *parser;
  int hbciVersion;
  int isServer;
  int failWriteSegmentOnCall;
  int writeSegmentCalls;
  int decryptKeyRv;
  uint32_t decryptKeyOutLen;
  uint8_t decryptKeyOutByte;
  int returnNullKeyDescr;
} AQFINTS_SESSION;

typedef struct AQFINTS_MESSAGE {
  AQFINTS_SEGMENT_LIST *segmentList;
  uint32_t flags;
  AQFINTS_KEYDESCR *crypter;
  AQFINTS_KEYDESCR *signer;
} AQFINTS_MESSAGE;


static AQFINTS_SEGMENT *AQFINTS_Segment_new(void)
{
  AQFINTS_SEGMENT *seg;

  GWEN_NEW_OBJECT(AQFINTS_SEGMENT, seg);
  GWEN_LIST_INIT(AQFINTS_SEGMENT, seg);
  return seg;
}


static void AQFINTS_Segment_free(AQFINTS_SEGMENT *seg)
{
  if (seg!=NULL) {
    GWEN_LIST_FINI(AQFINTS_SEGMENT, seg);
    free(seg->code);
    GWEN_DB_Group_free(seg->dbData);
    GWEN_FREE_OBJECT(seg);
  }
}


static void AQFINTS_Segment_copy(AQFINTS_SEGMENT *dst, const AQFINTS_SEGMENT *src)
{
  if (dst && src && src->code) {
    free(dst->code);
    dst->code=strdup(src->code);
  }
}


static void AQFINTS_Segment_SetSegmentNumber(AQFINTS_SEGMENT *seg, int n)
{
  if (seg)
    seg->segNum=n;
}


static void AQFINTS_Segment_SetDbData(AQFINTS_SEGMENT *seg, GWEN_DB_NODE *db)
{
  if (seg) {
    GWEN_DB_Group_free(seg->dbData);
    seg->dbData=db;
  }
}


static GWEN_DB_NODE *AQFINTS_Segment_GetDbData(const AQFINTS_SEGMENT *seg)
{
  return seg ? seg->dbData : NULL;
}


static const char *AQFINTS_Segment_GetCode(const AQFINTS_SEGMENT *seg)
{
  return seg ? seg->code : NULL;
}


static void AQFINTS_Segment_AddRuntimeFlags(AQFINTS_SEGMENT *seg, uint32_t fl)
{
  if (seg)
    seg->rtFlags|=fl;
}


static AQFINTS_CRYPTPARAMS_CRYPTALGO AQFINTS_CryptParams_GetCryptAlgo(const AQFINTS_CRYPTPARAMS *cp)
{
  return cp ? cp->cryptAlgo : AQFINTS_CryptParams_CryptAlgoUnknown;
}


static const char *AQFINTS_CryptParams_CryptAlgo_toString(AQFINTS_CRYPTPARAMS_CRYPTALGO a)
{
  switch (a) {
  case AQFINTS_CryptParams_CryptAlgoTwoKeyTripleDes:
    return "3DES";
  case AQFINTS_CryptParams_CryptAlgoAes256:
    return "AES256";
  default:
    return "UNKNOWN";
  }
}


static const AQFINTS_CRYPTPARAMS *AQFINTS_CryptParams_GetParamsForSecurityProfile(const char *name, int ver)
{
  static const AQFINTS_CRYPTPARAMS cpDes={ AQFINTS_CryptParams_CryptAlgoTwoKeyTripleDes };

  (void)name;
  (void)ver;
  return &cpDes;
}


static void AQFINTS_KeyDescr_free(AQFINTS_KEYDESCR *kd)
{
  if (kd) {
    free(kd->pin);
    free(kd->tan);
    free(kd);
  }
}


static void AQFINTS_KeyDescr_SetPin(AQFINTS_KEYDESCR *kd, const char *s)
{
  assert(kd);
  free(kd->pin);
  kd->pin=s ? strdup(s) : NULL;
}


static void AQFINTS_KeyDescr_SetTan(AQFINTS_KEYDESCR *kd, const char *s)
{
  assert(kd);
  free(kd->tan);
  kd->tan=s ? strdup(s) : NULL;
}


static const char *AQFINTS_KeyDescr_GetPin(const AQFINTS_KEYDESCR *kd) { return kd ? kd->pin : NULL; }
static const char *AQFINTS_KeyDescr_GetTan(const AQFINTS_KEYDESCR *kd) { return kd ? kd->tan : NULL; }
static const char *AQFINTS_KeyDescr_GetSystemId(const AQFINTS_KEYDESCR *kd) { (void)kd; return "0"; }
static int AQFINTS_KeyDescr_GetSignatureCounter(const AQFINTS_KEYDESCR *kd) { (void)kd; return 1; }
static int AQFINTS_KeyDescr_GetCountry(const AQFINTS_KEYDESCR *kd) { (void)kd; return 280; }
static const char *AQFINTS_KeyDescr_GetBankCode(const AQFINTS_KEYDESCR *kd) { (void)kd; return "10000000"; }
static const char *AQFINTS_KeyDescr_GetUserId(const AQFINTS_KEYDESCR *kd) { (void)kd; return "user"; }
static const char *AQFINTS_KeyDescr_GetKeyType(const AQFINTS_KEYDESCR *kd) { (void)kd; return "S"; }
static int AQFINTS_KeyDescr_GetKeyNumber(const AQFINTS_KEYDESCR *kd) { (void)kd; return 1; }
static int AQFINTS_KeyDescr_GetKeyVersion(const AQFINTS_KEYDESCR *kd) { (void)kd; return 1; }
static const char *AQFINTS_KeyDescr_GetSecurityProfileName(const AQFINTS_KEYDESCR *kd) { (void)kd; return "PIN"; }
static int AQFINTS_KeyDescr_GetSecurityProfileVersion(const AQFINTS_KEYDESCR *kd) { (void)kd; return 2; }


static AQFINTS_PARSER *AQFINTS_Session_GetParser(const AQFINTS_SESSION *sess)
{
  return sess ? sess->parser : NULL;
}


static int AQFINTS_Session_GetHbciVersion(const AQFINTS_SESSION *sess)
{
  return sess ? sess->hbciVersion : 300;
}


static int AQFINTS_Session_GetIsServer(const AQFINTS_SESSION *sess)
{
  return sess ? sess->isServer : 0;
}


static void AQFINTS_Session_LogMessage(AQFINTS_SESSION *sess,
                                       const uint8_t *ptr, uint32_t len, int rec, int crypt)
{
  (void)sess;
  (void)ptr;
  (void)len;
  (void)rec;
  (void)crypt;
}


static int AQFINTS_Session_DecryptSessionKey(AQFINTS_SESSION *sess,
                                             const AQFINTS_KEYDESCR *keyDescr,
                                             const AQFINTS_CRYPTPARAMS *cryptParams,
                                             const uint8_t *inPtr, uint32_t inLen,
                                             uint8_t *outPtr, uint32_t *outLen)
{
  uint32_t toWrite;

  (void)keyDescr;
  (void)cryptParams;
  (void)inPtr;
  (void)inLen;
  if (sess->decryptKeyRv<0)
    return sess->decryptKeyRv;
  toWrite=sess->decryptKeyOutLen;
  if (toWrite<=*outLen)
    memset(outPtr, sess->decryptKeyOutByte, toWrite);
  *outLen=sess->decryptKeyOutLen;
  return 0;
}


static int AQFINTS_Session_WriteSegment(AQFINTS_SESSION *sess, AQFINTS_SEGMENT *seg)
{
  (void)seg;
  sess->writeSegmentCalls++;
  if (sess->failWriteSegmentOnCall>0 && sess->writeSegmentCalls==sess->failWriteSegmentOnCall)
    return GWEN_ERROR_BAD_DATA;
  return 0;
}


static AQFINTS_KEYDESCR *AQFINTS_Session_ReadKeyDescrFromDbHead(GWEN_DB_NODE *db)
{
  (void)db;
  return NULL;
}


static AQFINTS_SEGMENT *AQFINTS_Parser_FindSegmentHighestVersionForProto(AQFINTS_PARSER *p, const char *code, int ver)
{
  (void)code;
  (void)ver;
  return p ? p->defSeg : NULL;
}


static int AQFINTS_Parser_ReadIntoSegmentList(AQFINTS_PARSER *p, AQFINTS_SEGMENT_LIST *sl,
                                              const uint8_t *ptr, uint32_t len)
{
  (void)p;
  (void)sl;
  (void)ptr;
  (void)len;
  return 0;
}


static int AQFINTS_Parser_ReadSegmentListToDb(AQFINTS_PARSER *p, AQFINTS_SEGMENT_LIST *sl)
{
  (void)p;
  (void)sl;
  return 0;
}


static AQFINTS_SEGMENT_LIST *AQFINTS_Message_GetSegmentList(const AQFINTS_MESSAGE *msg)
{
  return msg ? msg->segmentList : NULL;
}


static void AQFINTS_Message_AddFlags(AQFINTS_MESSAGE *msg, uint32_t fl) { if (msg) msg->flags|=fl; }
static void AQFINTS_Message_SubFlags(AQFINTS_MESSAGE *msg, uint32_t fl) { if (msg) msg->flags&=~fl; }
static void AQFINTS_Message_AddSigner(AQFINTS_MESSAGE *msg, AQFINTS_KEYDESCR *kd) { if (msg) msg->signer=kd; }
static void AQFINTS_Message_SetCrypter(AQFINTS_MESSAGE *msg, AQFINTS_KEYDESCR *kd) { if (msg) msg->crypter=kd; }


static int AQFINTS_Session_VerifySegmentsPinTan(AQFINTS_SESSION *sess, AQFINTS_SEGMENT *h, AQFINTS_SEGMENT *t,
                                                AQFINTS_SEGMENT *f, AQFINTS_SEGMENT *l, int v, const AQFINTS_KEYDESCR *kd)
{
  (void)sess; (void)h; (void)t; (void)f; (void)l; (void)v; (void)kd;
  return GWEN_ERROR_GENERIC;
}


static int AQFINTS_Session_VerifySegmentHbci(AQFINTS_SESSION *sess, AQFINTS_MESSAGE *m, AQFINTS_KEYDESCR *kd,
                                             AQFINTS_SEGMENT *h, AQFINTS_SEGMENT *t, AQFINTS_SEGMENT *f, AQFINTS_SEGMENT *l)
{
  (void)sess; (void)m; (void)kd; (void)h; (void)t; (void)f; (void)l;
  return GWEN_ERROR_GENERIC;
}


static int AQFINTS_Session_DecryptSegmentPinTan(AQFINTS_SESSION *sess, AQFINTS_SEGMENT *h, AQFINTS_SEGMENT *d,
                                                const AQFINTS_CRYPTPARAMS *cp, const AQFINTS_KEYDESCR *kd,
                                                AQFINTS_SEGMENT_LIST *sl)
{
  (void)sess; (void)h; (void)d; (void)cp; (void)kd; (void)sl;
  return GWEN_ERROR_GENERIC;
}


int AQFINTS_Session_DecryptSegmentHbci(AQFINTS_SESSION *sess,
                                       AQFINTS_SEGMENT *segCryptHead,
                                       AQFINTS_SEGMENT *segCryptData,
                                       const AQFINTS_CRYPTPARAMS *cryptParams,
                                       const AQFINTS_KEYDESCR *keyDescr,
                                       AQFINTS_SEGMENT_LIST *segmentList);
int AQFINTS_Session_SignSegmentPinTan(AQFINTS_SESSION *sess,
                                      AQFINTS_MESSAGE *message,
                                      const AQFINTS_KEYDESCR *keyDescr,
                                      AQFINTS_SEGMENT *segFirstToSign,
                                      AQFINTS_SEGMENT *segLastToSign,
                                      int sigHeadNum,
                                      int sigTailNum);
int AQFINTS_Session_VerifyMessage(AQFINTS_SESSION *sess, AQFINTS_MESSAGE *message);
int AQFINTS_Session_DecryptMessage(AQFINTS_SESSION *sess, AQFINTS_MESSAGE *message);

#include "backends/aqfints/libaqfints/session/hbci/s_decrypt_hbci.c"
#include "backends/aqfints/libaqfints/session/pintan/s_sign_pintan.c"
#include "backends/aqfints/libaqfints/session/s_verify.c"
#include "backends/aqfints/libaqfints/session/s_decrypt.c"


static int g_failures=0;

#define CHECK_EXPR(expr) \
  do { \
    if (!(expr)) { \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, (int)__LINE__, #expr); \
      g_failures++; \
    } \
  } while (0)


static void _testDecryptHbciKeyBounds(void)
{
  AQFINTS_SESSION sess;
  AQFINTS_CRYPTPARAMS cpDes;
  AQFINTS_CRYPTPARAMS cpAes;
  AQFINTS_KEYDESCR kd;
  const uint8_t dummyEnc[8]={ 1, 2, 3, 4, 5, 6, 7, 8 };
  GWEN_CRYPT_KEY *key;
  GWEN_BUFFER *decBuf;

  memset(&sess, 0, sizeof(sess));
  memset(&kd, 0, sizeof(kd));
  cpDes.cryptAlgo=AQFINTS_CryptParams_CryptAlgoTwoKeyTripleDes;
  cpAes.cryptAlgo=AQFINTS_CryptParams_CryptAlgoAes256;

  /* 1. Underflow: lenDecKey < 16 for 3DES must return NULL (no 4 GiB stack OOB) */
  sess.decryptKeyRv=0;
  sess.decryptKeyOutLen=8;
  sess.decryptKeyOutByte=0x41;
  key=_getDecryptedMessageKey(&sess, &cpDes, &kd, dummyEnc, sizeof(dummyEnc));
  CHECK_EXPR(key==NULL);

  /* 2. Underflow: lenDecKey < 32 for AES-256 must return NULL */
  sess.decryptKeyOutLen=16;
  key=_getDecryptedMessageKey(&sess, &cpAes, &kd, dummyEnc, sizeof(dummyEnc));
  CHECK_EXPR(key==NULL);

  /* 3. Overflow: lenDecKey > sizeof(bufDecKey) must return NULL */
  sess.decryptKeyOutLen=AQFINTS_DECRYPT_HBCI_MAXKEYBUF+128;
  key=_getDecryptedMessageKey(&sess, &cpAes, &kd, dummyEnc, sizeof(dummyEnc));
  CHECK_EXPR(key==NULL);

  /* 4. Valid 3DES (lenDecKey=32) and AES-256 (lenDecKey=64) must succeed */
  sess.decryptKeyOutLen=32;
  sess.decryptKeyOutByte=0x55;
  key=_getDecryptedMessageKey(&sess, &cpDes, &kd, dummyEnc, sizeof(dummyEnc));
  CHECK_EXPR(key!=NULL);
  GWEN_Crypt_Key_free(key);

  sess.decryptKeyOutLen=64;
  sess.decryptKeyOutByte=0xAA;
  key=_getDecryptedMessageKey(&sess, &cpAes, &kd, dummyEnc, sizeof(dummyEnc));
  CHECK_EXPR(key!=NULL);
  /* 5. Excessive lSource (> 64 MiB) in _getDecryptedMessage must fail closed */
  decBuf=_getDecryptedMessage(key, &cpAes, dummyEnc, (64U*1024U*1024U)+1U);
  CHECK_EXPR(decBuf==NULL);
  GWEN_Crypt_Key_free(key);
}


static void _testSignPinTanWriteSegmentErrorNoUaf(void)
{
  AQFINTS_SESSION sess;
  AQFINTS_PARSER parser;
  AQFINTS_SEGMENT *defSeg;
  AQFINTS_MESSAGE msg;
  AQFINTS_KEYDESCR kd;
  int rv;

  memset(&sess, 0, sizeof(sess));
  memset(&parser, 0, sizeof(parser));
  memset(&msg, 0, sizeof(msg));
  memset(&kd, 0, sizeof(kd));

  defSeg=AQFINTS_Segment_new();
  defSeg->code=strdup("HNSHK");
  parser.defSeg=defSeg;
  sess.parser=&parser;
  sess.hbciVersion=300;
  msg.segmentList=AQFINTS_Segment_List_new();

  /* Fail on _createSigHead WriteSegment -> must return error and NOT add freed segment */
  sess.failWriteSegmentOnCall=1;
  sess.writeSegmentCalls=0;
  rv=AQFINTS_Session_SignSegmentPinTan(&sess, &msg, &kd, NULL, NULL, 2, 3);
  CHECK_EXPR(rv<0);
  CHECK_EXPR(AQFINTS_Segment_List_GetCount(msg.segmentList)==0);

  /* Fail on _createSigTail WriteSegment -> must return error and NOT add freed tail */
  sess.failWriteSegmentOnCall=2;
  sess.writeSegmentCalls=0;
  rv=AQFINTS_Session_SignSegmentPinTan(&sess, &msg, &kd, NULL, NULL, 2, 3);
  CHECK_EXPR(rv<0);
  CHECK_EXPR(AQFINTS_Segment_List_GetCount(msg.segmentList)==1);

  AQFINTS_Segment_List_free(msg.segmentList);
  AQFINTS_Segment_free(defSeg);
}


static void _testVerifyAndDecryptNullKeyDescr(void)
{
  AQFINTS_SESSION sess;
  AQFINTS_MESSAGE msg;
  AQFINTS_SEGMENT *seg1;
  AQFINTS_SEGMENT *seg2;
  AQFINTS_SEGMENT *seg3;
  AQFINTS_SEGMENT *seg4;
  GWEN_DB_NODE *db;
  int rv;

  memset(&sess, 0, sizeof(sess));
  memset(&msg, 0, sizeof(msg));

  /* 1. VerifyMessage with ReadKeyDescrFromDbHead returning NULL -> GWEN_ERROR_BAD_DATA */
  msg.segmentList=AQFINTS_Segment_List_new();

  seg1=AQFINTS_Segment_new();
  seg1->code=strdup("HNSHK");
  db=GWEN_DB_Group_new("sigHead");
  GWEN_DB_SetCharValue(db, GWEN_DB_FLAGS_DEFAULT, "ctrlref", "12345");
  GWEN_DB_SetCharValue(db, GWEN_DB_FLAGS_DEFAULT, "secProfile/code", "PIN");
  AQFINTS_Segment_SetDbData(seg1, db);
  AQFINTS_Segment_List_Add(seg1, msg.segmentList);

  seg2=AQFINTS_Segment_new();
  seg2->code=strdup("HKIDN");
  AQFINTS_Segment_SetDbData(seg2, GWEN_DB_Group_new("body"));
  AQFINTS_Segment_List_Add(seg2, msg.segmentList);

  seg3=AQFINTS_Segment_new();
  seg3->code=strdup("HNSHA");
  db=GWEN_DB_Group_new("sigTail");
  GWEN_DB_SetCharValue(db, GWEN_DB_FLAGS_DEFAULT, "ctrlref", "12345");
  AQFINTS_Segment_SetDbData(seg3, db);
  AQFINTS_Segment_List_Add(seg3, msg.segmentList);

  rv=AQFINTS_Session_VerifyMessage(&sess, &msg);
  CHECK_EXPR(rv==GWEN_ERROR_BAD_DATA);
  AQFINTS_Segment_List_free(msg.segmentList);

  /* 2. DecryptMessage with ReadKeyDescrFromDbHead returning NULL -> GWEN_ERROR_BAD_DATA */
  msg.segmentList=AQFINTS_Segment_List_new();

  seg1=AQFINTS_Segment_new();
  seg1->code=strdup("HNHBK");
  AQFINTS_Segment_SetDbData(seg1, GWEN_DB_Group_new("head"));
  AQFINTS_Segment_List_Add(seg1, msg.segmentList);

  seg2=AQFINTS_Segment_new();
  seg2->code=strdup("HNVSK");
  db=GWEN_DB_Group_new("cryptHead");
  GWEN_DB_SetCharValue(db, GWEN_DB_FLAGS_DEFAULT, "secProfile/code", "RDH");
  AQFINTS_Segment_SetDbData(seg2, db);
  AQFINTS_Segment_List_Add(seg2, msg.segmentList);

  seg3=AQFINTS_Segment_new();
  seg3->code=strdup("HNVSD");
  AQFINTS_Segment_SetDbData(seg3, GWEN_DB_Group_new("cryptData"));
  AQFINTS_Segment_List_Add(seg3, msg.segmentList);

  seg4=AQFINTS_Segment_new();
  seg4->code=strdup("HNHBS");
  AQFINTS_Segment_SetDbData(seg4, GWEN_DB_Group_new("tail"));
  AQFINTS_Segment_List_Add(seg4, msg.segmentList);

  rv=AQFINTS_Session_DecryptMessage(&sess, &msg);
  CHECK_EXPR(rv==GWEN_ERROR_BAD_DATA);
  AQFINTS_Segment_List_free(msg.segmentList);
}


int main(int argc, char **argv)
{
  (void)argc;
  (void)argv;

  if (GWEN_Init()!=0)
    return 1;

  _testDecryptHbciKeyBounds();
  _testSignPinTanWriteSegmentErrorNoUaf();
  _testVerifyAndDecryptNullKeyDescr();

  GWEN_Fini();
  return g_failures ? 1 : 0;
}
