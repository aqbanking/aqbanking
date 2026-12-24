/* Bounds and underflow regression tests for SWIFT MT535 and MT940 parsers. */
#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include "swift535_p.h"
#include "swift940_61.h"

#include <gwenhywfar/dbio_be.h>
#include <gwenhywfar/debug.h>
#include <gwenhywfar/error.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/plugin.h>
#include <gwenhywfar/syncio_memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern GWEN_PLUGIN *dbio_swift_factory(GWEN_PLUGIN_MANAGER *pm, const char *modName, const char *fileName);

static int g_failures = 0;

#define CHECK_EXPR(expr) \
  do { \
    if (!(expr)) { \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, (int)__LINE__, #expr); \
      g_failures++; \
    } \
  } while (0)

int main(GWEN_UNUSED int argc, GWEN_UNUSED char **argv)
{
  char *longPayload;
  AHB_SWIFT_TAG *tg;
  GWEN_DB_NODE *data;
  GWEN_DB_NODE *cfg;
  GWEN_DB_NODE *origGroup;
  GWEN_DB_NODE *feesGroup;
  const char *s;
  int rv;

  if (GWEN_Init()!=0)
    return 1;

  cfg = GWEN_DB_Group_new("cfg");
  CHECK_EXPR(cfg != NULL);

  longPayload = (char *)malloc(4500);
  CHECK_EXPR(longPayload != NULL);
  if (longPayload) {
    memcpy(longPayload, "ISIN   DE0005140008\n/DE/514000\n", 31);
    memset(longPayload + 31, 'S', 4200);
    longPayload[4231] = '\0';

    tg = AHB_SWIFT_Tag_new("35B", longPayload);
    data = GWEN_DB_Group_new("data");
    rv = AHB_SWIFT535_Parse_35B(tg, GWEN_DB_FLAGS_DEFAULT, data, cfg);
    CHECK_EXPR(rv == 0);
    s = GWEN_DB_GetCharValue(data, "uniqueId", 0, NULL);
    CHECK_EXPR(s != NULL && strcmp(s, "DE0005140008") == 0);
    s = GWEN_DB_GetCharValue(data, "name", 0, NULL);
    CHECK_EXPR(s != NULL && strlen(s) == 4200);
    GWEN_DB_Group_free(data);
    AHB_SWIFT_Tag_free(tg);
    free(longPayload);
  }

  tg = AHB_SWIFT_Tag_new("98C", ":PRIC//1 1 1");
  data = GWEN_DB_Group_new("data");
  rv = AHB_SWIFT535_Parse_98C(tg, GWEN_DB_FLAGS_DEFAULT, data, cfg);
  CHECK_EXPR(rv == 0);
  CHECK_EXPR(GWEN_DB_GetCharValue(data, "unitPriceDateTime", 0, NULL) == NULL);
  GWEN_DB_Group_free(data);
  AHB_SWIFT_Tag_free(tg);

  tg = AHB_SWIFT_Tag_new("98C", ":PRIC//20269999256161");
  data = GWEN_DB_Group_new("data");
  rv = AHB_SWIFT535_Parse_98C(tg, GWEN_DB_FLAGS_DEFAULT, data, cfg);
  CHECK_EXPR(rv == GWEN_ERROR_BAD_DATA);
  GWEN_DB_Group_free(data);
  AHB_SWIFT_Tag_free(tg);

  tg = AHB_SWIFT_Tag_new("98A", ":PRIC//20269999");
  data = GWEN_DB_Group_new("data");
  rv = AHB_SWIFT535_Parse_98A(tg, GWEN_DB_FLAGS_DEFAULT, data, cfg);
  CHECK_EXPR(rv == GWEN_ERROR_BAD_DATA);
  GWEN_DB_Group_free(data);
  AHB_SWIFT_Tag_free(tg);

  {
    static const char *const badLines[] = {
      "2601020102C100,00NTRFNONREF\n/OCMT/E",
      "2601020102C100,00NTRFNONREF\n/OCMT/EU",
      "2601020102C100,00NTRFNONREF\n/OCMT/EUR/",
      "2601020102C100,00NTRFNONREF\n/CHGS/X"
    };
    size_t idx;

    for (idx = 0; idx < sizeof(badLines) / sizeof(badLines[0]); idx++) {
      tg = AHB_SWIFT_Tag_new("61", badLines[idx]);
      data = GWEN_DB_Group_new("data");
      rv = AHB_SWIFT940_Parse_61(tg, GWEN_DB_FLAGS_DEFAULT, data, cfg);
      CHECK_EXPR(rv < 0);
      GWEN_DB_Group_free(data);
      AHB_SWIFT_Tag_free(tg);
    }
  }

  tg = AHB_SWIFT_Tag_new("61", "2601020102C100,00NTRFNONREF\n/OCMT/EUR12,34/CHGS/EUR/56,78/");
  data = GWEN_DB_Group_new("data");
  rv = AHB_SWIFT940_Parse_61(tg, GWEN_DB_FLAGS_DEFAULT, data, cfg);
  CHECK_EXPR(rv == 0);
  origGroup = GWEN_DB_GetGroup(data, GWEN_PATH_FLAGS_NAMEMUSTEXIST, "origvalue");
  feesGroup = GWEN_DB_GetGroup(data, GWEN_PATH_FLAGS_NAMEMUSTEXIST, "fees");
  CHECK_EXPR(origGroup != NULL);
  CHECK_EXPR(feesGroup != NULL);
  if (origGroup) {
    CHECK_EXPR(strcmp(GWEN_DB_GetCharValue(origGroup, "currency", 0, ""), "EUR") == 0);
    CHECK_EXPR(strcmp(GWEN_DB_GetCharValue(origGroup, "value", 0, ""), "12,34") == 0);
  }
  if (feesGroup) {
    CHECK_EXPR(strcmp(GWEN_DB_GetCharValue(feesGroup, "currency", 0, ""), "EUR") == 0);
    CHECK_EXPR(strcmp(GWEN_DB_GetCharValue(feesGroup, "value", 0, ""), "56,78") == 0);
  }
  GWEN_DB_Group_free(data);
  AHB_SWIFT_Tag_free(tg);

  /* Regression tests for infinite-loop on '}' / '{4:}' and closing brace without '-' */
  {
    static const char *const emptyBlockInputs[] = {
      "{4:}",
      "}",
      "{4:\n\n}"
    };
    const char *unterminatedBlock =
      "{4:\n:20:REF1\n:25:12345678/1234567890\n:28C:1/1\n:60F:C260101EUR0,00\n:62F:C260101EUR0,00}";
    GWEN_PLUGIN_MANAGER *pm;
    GWEN_PLUGIN *pl;
    GWEN_DBIO *dbio;
    size_t idx;

    pm = GWEN_PluginManager_new("dbio", "gwenhywfar");
    CHECK_EXPR(pm != NULL);
    pl = pm ? dbio_swift_factory(pm, "swift", NULL) : NULL;
    CHECK_EXPR(pl != NULL);
    if (pl) {
      dbio = GWEN_DBIO_Plugin_Factory(pl);
      CHECK_EXPR(dbio != NULL);
      if (dbio) {
        GWEN_DB_SetCharValue(cfg, GWEN_DB_FLAGS_OVERWRITE_VARS, "type", "mt940");
        for (idx = 0; idx < sizeof(emptyBlockInputs) / sizeof(emptyBlockInputs[0]); idx++) {
          GWEN_SYNCIO *sio;

          data = GWEN_DB_Group_new("data");
          sio = GWEN_SyncIo_Memory_fromBuffer((const uint8_t *)emptyBlockInputs[idx],
                                              (int)strlen(emptyBlockInputs[idx]));
          CHECK_EXPR(sio != NULL);
          if (sio) {
            GWEN_SyncIo_Connect(sio);
            rv = GWEN_DBIO_Import(dbio, sio, data, cfg, 0);
            CHECK_EXPR(rv < 0);
            GWEN_SyncIo_Disconnect(sio);
            GWEN_SyncIo_free(sio);
          }
          GWEN_DB_Group_free(data);
        }

        {
          GWEN_SYNCIO *sio;

          data = GWEN_DB_Group_new("data");
          sio = GWEN_SyncIo_Memory_fromBuffer((const uint8_t *)unterminatedBlock,
                                              (int)strlen(unterminatedBlock));
          CHECK_EXPR(sio != NULL);
          if (sio) {
            GWEN_SyncIo_Connect(sio);
            rv = GWEN_DBIO_Import(dbio, sio, data, cfg, 0);
            CHECK_EXPR(rv == 0);
            GWEN_SyncIo_Disconnect(sio);
            GWEN_SyncIo_free(sio);
          }
          GWEN_DB_Group_free(data);
        }

        GWEN_DBIO_free(dbio);
      }
      GWEN_Plugin_free(pl);
    }
    GWEN_PluginManager_free(pm);
  }

  GWEN_DB_Group_free(cfg);
  GWEN_Fini();
  return g_failures ? 1 : 0;
}
