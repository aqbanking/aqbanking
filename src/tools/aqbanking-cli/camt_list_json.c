/* Included by listtrans.c; optional JSON-lines output leaves default CLI formatting unchanged. */
#include "../../libs/aqbanking/camt_batch_json.h"

#define AQB_JSON_MAX_DEPTH 32

static int aqbJsonIsHex(unsigned char c) {
  return (c>='0' && c<='9') || (c>='a' && c<='f') || (c>='A' && c<='F');
}

static void aqbJsonSkipWs(const unsigned char **pp) {
  /* Single-line JSONL forbids <0x20 control chars, so only ASCII space is permitted as whitespace. */
  while (**pp==' ')
    (*pp)++;
}

static int aqbJsonParseValue(const unsigned char **pp, int depth);

static int aqbJsonParseString(const unsigned char **pp) {
  const unsigned char *p=*pp;
  if (*p!='"')
    return 0;
  p++;
  while (*p && *p!='"') {
    if (*p<0x20 || *p==0x7f)
      return 0;
    if (*p=='\\') {
      p++;
      switch (*p) {
      case '"':
      case '\\':
      case '/':
      case 'b':
      case 'f':
      case 'n':
      case 'r':
      case 't':
        p++;
        break;
      case 'u':
        if (!aqbJsonIsHex(p[1]) || !aqbJsonIsHex(p[2]) || !aqbJsonIsHex(p[3]) || !aqbJsonIsHex(p[4]))
          return 0;
        p+=5;
        break;
      default:
        return 0;
      }
    }
    else {
      p++;
    }
  }
  if (*p!='"')
    return 0;
  *pp=p+1;
  return 1;
}

static int aqbJsonParseNumber(const unsigned char **pp) {
  const unsigned char *p=*pp;
  if (*p=='-')
    p++;
  if (*p=='0') {
    p++;
    if (*p>='0' && *p<='9')
      return 0;
  }
  else if (*p>='1' && *p<='9') {
    p++;
    while (*p>='0' && *p<='9')
      p++;
  }
  else {
    return 0;
  }
  if (*p=='.') {
    p++;
    if (*p<'0' || *p>'9')
      return 0;
    while (*p>='0' && *p<='9')
      p++;
  }
  if (*p=='e' || *p=='E') {
    p++;
    if (*p=='+' || *p=='-')
      p++;
    if (*p<'0' || *p>'9')
      return 0;
    while (*p>='0' && *p<='9')
      p++;
  }
  *pp=p;
  return 1;
}

static int aqbJsonParseArray(const unsigned char **pp, int depth) {
  const unsigned char *p=*pp;
  if (depth>AQB_JSON_MAX_DEPTH || *p!='[')
    return 0;
  p++;
  aqbJsonSkipWs(&p);
  if (*p==']') {
    *pp=p+1;
    return 1;
  }
  for (;;) {
    if (!aqbJsonParseValue(&p, depth))
      return 0;
    aqbJsonSkipWs(&p);
    if (*p==',') {
      p++;
      continue;
    }
    if (*p==']') {
      *pp=p+1;
      return 1;
    }
    return 0;
  }
}

static int aqbJsonParseObject(const unsigned char **pp, int depth) {
  const unsigned char *p=*pp;
  if (depth>AQB_JSON_MAX_DEPTH || *p!='{')
    return 0;
  p++;
  aqbJsonSkipWs(&p);
  if (*p=='}') {
    *pp=p+1;
    return 1;
  }
  for (;;) {
    aqbJsonSkipWs(&p);
    if (!aqbJsonParseString(&p))
      return 0;
    aqbJsonSkipWs(&p);
    if (*p!=':')
      return 0;
    p++;
    if (!aqbJsonParseValue(&p, depth))
      return 0;
    aqbJsonSkipWs(&p);
    if (*p==',') {
      p++;
      continue;
    }
    if (*p=='}') {
      *pp=p+1;
      return 1;
    }
    return 0;
  }
}

static int aqbJsonParseValue(const unsigned char **pp, int depth) {
  const unsigned char *p=*pp;
  aqbJsonSkipWs(&p);
  if (*p=='{') {
    if (!aqbJsonParseObject(&p, depth+1))
      return 0;
  }
  else if (*p=='[') {
    if (!aqbJsonParseArray(&p, depth+1))
      return 0;
  }
  else if (*p=='"') {
    if (!aqbJsonParseString(&p))
      return 0;
  }
  else if (*p=='t' && p[1]=='r' && p[2]=='u' && p[3]=='e') {
    p+=4;
  }
  else if (*p=='f' && p[1]=='a' && p[2]=='l' && p[3]=='s' && p[4]=='e') {
    p+=5;
  }
  else if (*p=='n' && p[1]=='u' && p[2]=='l' && p[3]=='l') {
    p+=4;
  }
  else if (*p=='-' || (*p>='0' && *p<='9')) {
    if (!aqbJsonParseNumber(&p))
      return 0;
  }
  else {
    return 0;
  }
  *pp=p;
  return 1;
}

/** Check whether preserved CAMT metadata is a single-line valid UTF-8 RFC 8259 JSON object without JSONL control chars.
 * @param s Preserved CAMT JSON string. @return Nonzero if valid inline JSON object.
 */
static int aqbValidInlineJsonObject(const char *s) {
  const unsigned char *p=(const unsigned char *)s;
  const unsigned char *scan;
  if (!p || *p!='{') return 0;
  if (aqbCountUtf8Chars(s)<0) return 0;
  for (scan=p; *scan; scan++) {
    if (*scan<0x20 || *scan==0x7f) return 0;
  }
  if (!aqbJsonParseObject(&p, 1)) return 0;
  return *p=='\0';
}

/** Serialize a booking and preserved CAMT metadata as a single JSON line.
 * @param t Native booking. @param b Output buffer. @return Zero on success.
 */
static int aqbTransactionJson(const AB_TRANSACTION *t, GWEN_BUFFER *b) {
  const char *s;
  const char *localBankCode;
  const char *localAccountNumber;
  GWEN_BUFFER *value=GWEN_Buffer_new(0, 256, 0, 1);
  const GWEN_DATE *date=AB_Transaction_GetDate(t);
  const GWEN_DATE *vdate=AB_Transaction_GetValutaDate(t);
  int rv;
  if (!value) return GWEN_ERROR_MEMORY_FULL;
  s=AB_Transaction_GetCamtDetailsJson(t);
  if (s && *s && !aqbValidInlineJsonObject(s)) {
    GWEN_Buffer_free(value);
    return GWEN_ERROR_BAD_DATA;
  }
  if (!date) date=AB_Transaction_GetValutaDate(t);
  if (date && GWEN_Date_toStringWithTemplate(date, "DD.MM.YYYY", value)<0) {
    GWEN_Buffer_free(value);
    return GWEN_ERROR_INVALID;
  }
  if (GWEN_Buffer_AppendString(b, "{\"date\":")<0 ||
      aqbJsonString(b, GWEN_Buffer_GetStart(value))<0) {
    GWEN_Buffer_free(value);
    return GWEN_ERROR_BUFFER_OVERFLOW;
  }
  GWEN_Buffer_Reset(value);
  if (vdate && GWEN_Date_toStringWithTemplate(vdate, "DD.MM.YYYY", value)<0) {
    GWEN_Buffer_free(value);
    return GWEN_ERROR_INVALID;
  }
  rv=aqbJsonField(b, "valutaDate", GWEN_Buffer_GetStart(value));
  if (rv<0) {
    GWEN_Buffer_free(value);
    return rv;
  }
  GWEN_Buffer_Reset(value);
  if (AB_Transaction_GetValue(t)) AB_Value_toHumanReadableString(AB_Transaction_GetValue(t), value, 2, 0);
  localBankCode=AB_Transaction_GetLocalBankCode(t);
  localAccountNumber=AB_Transaction_GetLocalAccountNumber(t);
  rv=aqbJsonField(b, "amount", GWEN_Buffer_GetStart(value));
  if (rv==0) rv=aqbJsonField(b, "localBankCode", localBankCode?localBankCode:"");
  if (rv==0) rv=aqbJsonField(b, "localAccountNumber", localAccountNumber?localAccountNumber:"");
  if (rv==0) rv=aqbJsonField(b, "localIban", AB_Transaction_GetLocalIban(t)?AB_Transaction_GetLocalIban(t):"");
  if (rv==0) rv=aqbJsonField(b, "remoteName", AB_Transaction_GetRemoteName(t)?AB_Transaction_GetRemoteName(t):"");
  if (rv==0) rv=aqbJsonField(b, "remoteIban", AB_Transaction_GetRemoteIban(t)?AB_Transaction_GetRemoteIban(t):"");
  if (rv==0) rv=aqbJsonField(b, "purpose", AB_Transaction_GetPurpose(t)?AB_Transaction_GetPurpose(t):"");
  if (rv==0 && (GWEN_Buffer_AppendString(b, ",\"camt\":")<0 ||
                GWEN_Buffer_AppendString(b, (s && *s)?s:"null")<0 ||
                GWEN_Buffer_AppendString(b, "}")<0)) {
    rv=GWEN_ERROR_BUFFER_OVERFLOW;
  }
  GWEN_Buffer_free(value);
  return rv;
}
