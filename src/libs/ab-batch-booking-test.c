/* Offline regression test for the batch-booking request data model. */
#include <aqbanking/banking.h>
#include <aqbanking/types/transaction.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/db.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); return 1; } } while (0)

int main(void)
{
  AB_TRANSACTION *t, *copy, *restored;
  GWEN_DB_NODE *db;
  CHECK(GWEN_Init()==0);
  t=AB_Transaction_new();
  CHECK(t);
  CHECK(AB_Transaction_GetBatchBookingRequested(t)==0);
  AB_Transaction_SetBatchBookingRequested(t, 1);
  copy=AB_Transaction_dup(t);
  CHECK(copy && AB_Transaction_GetBatchBookingRequested(copy)==1);
  db=GWEN_DB_Group_new("transaction");
  CHECK(AB_Transaction_toDb(copy, db)==0);
  restored=AB_Transaction_fromDb(db);
  CHECK(restored && AB_Transaction_GetBatchBookingRequested(restored)==1);
  AB_Transaction_free(restored);
  GWEN_DB_Group_free(db);
  AB_Transaction_free(copy);
  AB_Transaction_free(t);
  GWEN_Fini();
  return 0;
}
