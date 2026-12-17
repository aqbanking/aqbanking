#include <gwenhywfar/buffer.h>
#include <aqbanking/banking.h>
#include <stdio.h>
#include <string.h>

char *input = "1,361.54";

int main(int argc, char *argv[])
{
  AB_VALUE *value;
  GWEN_BUFFER *buf, *buf2;
  int result = 0;

  if (argc > 1)
    input = argv[1];
  value = AB_Value_fromString(input);

  buf = GWEN_Buffer_new(NULL, 300, 0, 0);
  AB_Value_toString(value, buf);
  if (strcmp(GWEN_Buffer_GetStart(buf), "136154/100") != 0)
    result = -1;

  buf2 = GWEN_Buffer_new(NULL, 300, 0, 0);
  AB_Value_toHumanReadableString(value, buf2, 2, 0);
  if ((strcmp(GWEN_Buffer_GetStart(buf2), "1361.54") != 0)
      && (strcmp(GWEN_Buffer_GetStart(buf2), "1361,54") != 0))
    result = -1;

  printf("Storing %s internally as rational number %s; as double: %s\n",
         input, GWEN_Buffer_GetStart(buf), GWEN_Buffer_GetStart(buf2));

  GWEN_Buffer_free(buf);
  GWEN_Buffer_free(buf2);
  AB_Value_free(value);

  if (argc <= 1) {
    AB_VALUE *v25;
    AB_VALUE *v64;
    AB_VALUE *bad;
    GWEN_BUFFER *vbuf;

    v25 = AB_Value_fromString("0.1234567890123456789012345");
    if (!v25)
      return -1;
    vbuf = GWEN_Buffer_new(NULL, 300, 0, 1);
    AB_Value_toString(v25, vbuf);
    if (strcmp(GWEN_Buffer_GetStart(vbuf), "1234567890123456789012345/10000000000000000000000000") != 0)
      result = -1;
    GWEN_Buffer_free(vbuf);
    AB_Value_free(v25);

    v64 = AB_Value_fromString("1.0000000000000000000000000000000000000000000000000000000000000001");
    if (!v64)
      return -1;
    if (AB_Value_GetValueAsDouble(v64) < 0.99 || AB_Value_GetValueAsDouble(v64) > 1.01)
      result = -1;
    AB_Value_free(v64);

    bad = AB_Value_fromString("123/0");
    if (bad) {
      AB_Value_free(bad);
      return -1;
    }
    bad = AB_Value_fromString(".");
    if (bad) {
      AB_Value_free(bad);
      return -1;
    }

    /* Regression test: >=128-digit human-readable formatting must not abort */
    {
      char bigStr[160];
      AB_VALUE *vbig;
      AB_VALUE *vzero;
      AB_VALUE *vnum;
      AB_VALUE *vtwo;
      GWEN_BUFFER *hbuf;
      int drv;

      bigStr[0] = '1';
      memset(bigStr + 1, '0', 150);
      bigStr[151] = '\0';
      vbig = AB_Value_fromString(bigStr);
      if (!vbig)
        return -1;
      hbuf = GWEN_Buffer_new(NULL, 64, 0, 1);
      AB_Value_toHumanReadableString(vbig, hbuf, 2, 0);
      if (GWEN_Buffer_GetUsedBytes(hbuf) < 150)
        result = -1;
      GWEN_Buffer_free(hbuf);
      AB_Value_free(vbig);

      /* High-precision dynamic buffer fallback */
      vnum = AB_Value_fromString("10");
      if (!vnum)
        return -1;
      hbuf = GWEN_Buffer_new(NULL, 32, 0, 1);
      AB_Value_toHumanReadableString(vnum, hbuf, 140, 0);
      if (GWEN_Buffer_GetUsedBytes(hbuf) < 140)
        result = -1;
      GWEN_Buffer_free(hbuf);

      /* Division by zero must return error instead of SIGFPE */
      vzero = AB_Value_fromString("0");
      if (!vzero) {
        AB_Value_free(vnum);
        return -1;
      }
      drv = AB_Value_DivValue(vnum, vzero);
      if (drv >= 0)
        result = -1;
      AB_Value_free(vzero);

      /* NULL arguments must fail closed instead of aborting via assert() */
      vtwo = AB_Value_fromString("2");
      if (!vtwo) {
        AB_Value_free(vnum);
        return -1;
      }
      if (AB_Value_DivValue(NULL, vtwo) >= 0 ||
          AB_Value_DivValue(vnum, NULL) >= 0 ||
          AB_Value_DivValue(NULL, NULL) >= 0)
        result = -1;
      hbuf = GWEN_Buffer_new(NULL, 32, 0, 1);
      AB_Value_toString(NULL, hbuf);
      AB_Value_toString(vnum, NULL);
      AB_Value_toHumanReadableString(NULL, hbuf, 2, 0);
      AB_Value_toHumanReadableString(vnum, NULL, 2, 0);
      if (GWEN_Buffer_GetUsedBytes(hbuf) != 0)
        result = -1;
      GWEN_Buffer_free(hbuf);

      /* Non-zero division still works */
      drv = AB_Value_DivValue(vnum, vtwo);
      if (drv != 0 || AB_Value_GetValueAsDouble(vnum) < 4.99 || AB_Value_GetValueAsDouble(vnum) > 5.01)
        result = -1;
      AB_Value_free(vtwo);
      AB_Value_free(vnum);
    }
  }

  return result;
}
