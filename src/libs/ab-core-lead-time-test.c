/* Offline regression test for explicit local CORE minimum lead time. */
#include <aqbanking/banking.h>
#include <aqbanking/banking_transaction.h>
#include <aqbanking/types/transactionlimits.h>
#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/cgui.h>
#include <stdio.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); return 1; } } while (0)

static GWEN_DATE *dateAfter(int days)
{
  GWEN_DATE *today=GWEN_Date_CurrentDate();
  struct tm date={0};
  char text[16];
  date.tm_year=GWEN_Date_GetYear(today)-1900;
  date.tm_mon=GWEN_Date_GetMonth(today)-1;
  date.tm_mday=GWEN_Date_GetDay(today)+days;
  date.tm_hour=12;
  date.tm_isdst=-1;
  GWEN_Date_free(today);
  if (mktime(&date)==(time_t)-1 || !strftime(text, sizeof(text), "%Y%m%d", &date))
    return NULL;
  return GWEN_Date_fromStringWithTemplate(text, "YYYYMMDD");
}

int main(void)
{
  AB_TRANSACTION *t, *copy;
  AB_TRANSACTION_LIMITS *lim;
  GWEN_DATE *tomorrow, *today, *later;
  CHECK(GWEN_Init()==0);
  GWEN_Gui_SetGui(GWEN_Gui_CGui_new());
  t=AB_Transaction_new();
  lim=AB_TransactionLimits_new();
  tomorrow=dateAfter(1);
  today=dateAfter(0);
  later=dateAfter(4);
  CHECK(t && lim && tomorrow && today && later);
  AB_Transaction_SetCommand(t, AB_Transaction_CommandSepaDebitNote);
  AB_TransactionLimits_SetMinValueSetupTime(lim, 2);
  AB_TransactionLimits_SetMaxValueSetupTime(lim, 3);
  AB_Transaction_SetDate(t, tomorrow);
  CHECK(AB_Transaction_GetMinLeadDays(t)==0);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)<0);
  AB_Transaction_SetMinLeadDays(t, 1);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)==0);
  CHECK(AB_TransactionLimits_GetMinValueSetupTime(lim)==2);
  copy=AB_Transaction_dup(t);
  CHECK(AB_Transaction_GetMinLeadDays(copy)==1);
  AB_Transaction_free(copy);
  AB_Transaction_SetMinLeadDays(t, 3);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)<0);
  AB_Transaction_SetMinLeadDays(t, 1);
  AB_Transaction_SetCommand(t, AB_Transaction_CommandSepaTransfer);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)<0);
  AB_Transaction_SetCommand(t, AB_Transaction_CommandSepaFlashDebitNote);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)<0);
  AB_Transaction_SetCommand(t, AB_Transaction_CommandSepaDebitNote);
  AB_Transaction_SetDate(t, today);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)<0);
  AB_Transaction_SetDate(t, later);
  CHECK(AB_Banking_CheckTransactionAgainstLimits_Date(t, lim)<0);
  GWEN_Date_free(today);
  GWEN_Date_free(tomorrow);
  GWEN_Date_free(later);
  AB_TransactionLimits_free(lim);
  AB_Transaction_free(t);
  GWEN_Gui_SetGui(NULL);
  GWEN_Fini();
  return 0;
}
