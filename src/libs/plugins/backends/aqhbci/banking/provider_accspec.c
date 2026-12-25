/***************************************************************************
    begin       : Tue Jun 03 2018
    copyright   : (C) 2018 by Martin Preuss
    email       : martin@libchipcard.de

 ***************************************************************************
 *          Please see toplevel file COPYING for license details           *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include "provider_accspec.h"

#include <aqbanking/banking_be.h>
#include "aqbanking/i18n_l.h"

#include "aqhbci/banking/provider_l.h"
#include "aqhbci/banking/provider_job.h"
#include "aqhbci/ajobs/jobgettransactions_l.h"
#include "aqhbci/ajobs/jobgettrans_camt_l.h"
#include "aqhbci/joblayer/job_l.h"
#include "aqhbci/tan/tanmethod.h"
#include "aqhbci/msglayer/hbci_l.h"

#include <gwenhywfar/gui.h>



/* ------------------------------------------------------------------------------------------------
 * forward declarations
 * ------------------------------------------------------------------------------------------------
 */

static int _createTransactionLimitsForAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *acc,
                                              AB_TRANSACTION_LIMITS_LIST *tll);
static AB_ACCOUNT_SPEC *_createAccountSpecWithUserAndAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *a);
AB_REFERENCE_ACCOUNT *_copyRefAccountCb(AB_REFERENCE_ACCOUNT *ra, void *user_data);
static int _updateAccountSpecWithUserAndAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *a, AB_ACCOUNT_SPEC *as);
static void _copyAccountToAccountSpec(const AB_ACCOUNT *acc, AB_ACCOUNT_SPEC *as);
static int _updateAccountSpecWithRefAccounts(AB_PROVIDER *pro, AB_ACCOUNT *a, AB_ACCOUNT_SPEC *as);
static int _addAccountLimitsForJobType(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *acc, AB_TRANSACTION_LIMITS_LIST *tll, int jobType);


/* ------------------------------------------------------------------------------------------------
 * implementations
 * ------------------------------------------------------------------------------------------------
 */



int AH_Provider_UpdateAccountSpec(AB_PROVIDER *pro, AB_ACCOUNT_SPEC *as, int doLock)
{
  int rv;
  uint32_t aid=0;
  AB_ACCOUNT *a=NULL;
  uint32_t uid=0;
  AB_USER *u=NULL;
  AB_TRANSACTION_LIMITS_LIST *tll;

  DBG_INFO(AQHBCI_LOGDOMAIN, "Updating account spec for account %u", (unsigned int) AB_AccountSpec_GetUniqueId(as));

  /* get unique account id */
  aid=AB_AccountSpec_GetUniqueId(as);
  if (aid==0) {
    DBG_ERROR(AQHBCI_LOGDOMAIN, "Account has no unique id assigned, SNH!");
    return GWEN_ERROR_INTERNAL;
  }

  /* get corresponding account */
  rv=AB_Provider_GetAccount(pro, aid, doLock, doLock, &a);
  if (rv<0) {
    DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
    AB_Account_free(a);
    return rv;
  }
  assert(a);

  /* get user id */
  uid=AB_Account_GetUserId(a);
  if (uid==0) {
    DBG_ERROR(AQHBCI_LOGDOMAIN, "Account has no user id assigned, SNH!");
    return GWEN_ERROR_INTERNAL;
  }

  /* get user */
  rv=AB_Provider_GetUser(pro, uid, doLock, doLock, &u);
  if (rv<0) {
    DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
    AB_Account_free(a);
    return rv;
  }

  /* copy reference accounts */
  _updateAccountSpecWithRefAccounts(pro, a, as);

  /* create and set transaction limits per command */
  tll=AB_TransactionLimits_List_new();
  rv=_createTransactionLimitsForAccount(pro, u, a, tll);
  if (rv<0) {
    DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
    AB_TransactionLimits_List_free(tll);
    AB_User_free(u);
    AB_Account_free(a);
    return rv;
  }
  AB_AccountSpec_SetTransactionLimitsList(as, tll);

  AB_User_free(u);
  AB_Account_free(a);

  return 0;
}



int AH_Provider_CreateAndWriteAccountSpecWithUserAndAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *a)
{
  AB_ACCOUNT_SPEC *as;
  int rv;

  DBG_INFO(AQHBCI_LOGDOMAIN, "Creating account spec for user %u / account %u",
           (unsigned int) AB_User_GetUniqueId(u),
           (unsigned int) AB_Account_GetUniqueId(a));

  /* create account spec from given account using given user */
  as=_createAccountSpecWithUserAndAccount(pro, u, a);
  if (as==NULL) {
    DBG_INFO(AQHBCI_LOGDOMAIN, "here");
    return GWEN_ERROR_GENERIC;
  }

  /* write account spec to disk */
  rv=AB_Banking_WriteAccountSpec(AB_Provider_GetBanking(pro), as);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    AB_AccountSpec_free(as);
    return rv;
  }
  AB_AccountSpec_free(as);


  return 0;
}



AB_ACCOUNT_SPEC *_createAccountSpecWithUserAndAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *a)
{
  AB_ACCOUNT_SPEC *as;
  int rv;

  as=AB_AccountSpec_new();
  _copyAccountToAccountSpec(a, as);
  rv=_updateAccountSpecWithUserAndAccount(pro, u, a, as);
  if (rv<0) {
    DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
    AB_AccountSpec_free(as);
    return NULL;
  }

  return as;
}


AB_REFERENCE_ACCOUNT *_copyRefAccountCb(AB_REFERENCE_ACCOUNT *ra, void *user_data)
{
  AB_ACCOUNT_SPEC *as = (AB_ACCOUNT_SPEC *) user_data;
  AB_REFERENCE_ACCOUNT *ra_new = AB_ReferenceAccount_dup(ra);
  AB_AccountSpec_AddReferenceAccount(as, ra_new);
  return NULL;
}

int _updateAccountSpecWithRefAccounts(AB_PROVIDER *pro, AB_ACCOUNT *a,
                                      AB_ACCOUNT_SPEC *as)
{

  int rv;
  AB_ACCOUNT_SPEC *as_old = NULL;
  AB_REFERENCE_ACCOUNT_LIST *ral = NULL;
  /* copy reference accounts */
  rv = AB_Banking_GetAccountSpecByUniqueId(AB_Provider_GetBanking(pro),
                                           AB_Account_GetUniqueId(a), &as_old);
  if (rv >= 0) {
    /* we have an account spec alread, copy the reference account list to the new one */
    ral = AB_AccountSpec_GetRefAccountList(as_old);
    AB_ReferenceAccount_List_ForEach(ral, _copyRefAccountCb, (void *) as);
    AB_AccountSpec_free(as_old);
  }

  return 0;
}

int _updateAccountSpecWithUserAndAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *a, AB_ACCOUNT_SPEC *as)
{
  int rv;
  AB_TRANSACTION_LIMITS_LIST *tll;

  DBG_INFO(AQHBCI_LOGDOMAIN, "Updating account spec for account %u", (unsigned int) AB_Account_GetUniqueId(a));

  /* copy reference accounts */
  _updateAccountSpecWithRefAccounts(pro, a, as);
  /* create and set transaction limits per command */
  tll=AB_TransactionLimits_List_new();
  rv=_createTransactionLimitsForAccount(pro, u, a, tll);
  if (rv<0) {
    DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
    AB_TransactionLimits_List_free(tll);
    return rv;
  }
  AB_AccountSpec_SetTransactionLimitsList(as, tll);

  return 0;
}




void _copyAccountToAccountSpec(const AB_ACCOUNT *acc, AB_ACCOUNT_SPEC *as)
{
  assert(acc);
  assert(as);

  AB_AccountSpec_SetType(as, AB_Account_GetAccountType(acc));
  AB_AccountSpec_SetUniqueId(as, AB_Account_GetUniqueId(acc));
  AB_AccountSpec_SetBackendName(as, AB_Account_GetBackendName(acc));
  AB_AccountSpec_SetOwnerName(as, AB_Account_GetOwnerName(acc));
  AB_AccountSpec_SetAccountName(as, AB_Account_GetAccountName(acc));
  AB_AccountSpec_SetCurrency(as, AB_Account_GetCurrency(acc));
  AB_AccountSpec_SetIban(as, AB_Account_GetIban(acc));
  AB_AccountSpec_SetBic(as, AB_Account_GetBic(acc));

  AB_AccountSpec_SetCountry(as, AB_Account_GetCountry(acc));
  AB_AccountSpec_SetBankCode(as, AB_Account_GetBankCode(acc));
  AB_AccountSpec_SetBankName(as, AB_Account_GetBankName(acc));
  AB_AccountSpec_SetAccountNumber(as, AB_Account_GetAccountNumber(acc));
  AB_AccountSpec_SetSubAccountNumber(as, AB_Account_GetSubAccountId(acc));

}



int _createTransactionLimitsForAccount(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *acc,
                                       AB_TRANSACTION_LIMITS_LIST *tll)
{
  int rv;
  int i;
  int jobList[]= {
    AB_Transaction_CommandGetBalance,
    AB_Transaction_CommandGetTransactions,
    /*AB_Transaction_CommandLoadCellPhone, */
    AB_Transaction_CommandSepaTransfer,
    AB_Transaction_CommandSepaInternalTransfer,
    AB_Transaction_CommandSepaDebitNote,
    AB_Transaction_CommandSepaFlashDebitNote,
    AB_Transaction_CommandSepaCreateStandingOrder,
    AB_Transaction_CommandSepaModifyStandingOrder,
    AB_Transaction_CommandSepaDeleteStandingOrder,
    AB_Transaction_CommandSepaGetStandingOrders,
    AB_Transaction_CommandGetEStatements,
    AB_Transaction_CommandGetDepot,
    AB_Transaction_CommandUnknown
  };

  DBG_INFO(AQHBCI_LOGDOMAIN, "Creating transaction limits for account \"%u\"", (unsigned int)AB_Account_GetUniqueId(acc));
  DBG_INFO(AQHBCI_LOGDOMAIN,
           "You may see some messages like \"Job not supported with this account\" below, those are okay, please ignore");
  DBG_INFO(AQHBCI_LOGDOMAIN, "============ Ignore below ============");

  i=0;
  while (jobList[i]!=AB_Transaction_CommandUnknown) {
    int jobType;

    jobType=jobList[i];
    DBG_INFO(AQHBCI_LOGDOMAIN, "------------ %s ------------", AB_Transaction_Command_toString(jobType));

    rv=_addAccountLimitsForJobType(pro, u, acc, tll, jobType);
    if (rv<0) {
      DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
    }
    i++;
  } /* while i */
  DBG_INFO(AQHBCI_LOGDOMAIN, "============ Ignore above ============");

  return 0;
}



int _addAccountLimitsForJobType(AB_PROVIDER *pro, AB_USER *u, AB_ACCOUNT *acc, AB_TRANSACTION_LIMITS_LIST *tll, int jobType)
{
  AH_JOB *j=NULL;
  AB_TRANSACTION_LIMITS *limits=NULL;
  int rv;

  DBG_INFO(AQHBCI_LOGDOMAIN, "Creating transaction limits for job \"%s\"", AB_Transaction_Command_toString(jobType));
  DBG_INFO(AQHBCI_LOGDOMAIN, "- creating job");
  rv=AH_Provider_CreateHbciJob(pro, u, acc, jobType, &j);
  if (rv<0) {
    if (rv==GWEN_ERROR_NOT_AVAILABLE) {
      if (jobType==AB_Transaction_CommandGetTransactions) {
        AH_JOB *altJob;

        if (AH_Account_GetFlags(acc) & AH_BANK_FLAGS_PREFER_CAMT_DOWNLOAD) {
          altJob=AH_Job_GetTransactions_new(pro, u, acc);
          if (altJob!=NULL) {
            AH_Job_free(altJob);
            DBG_WARN(AQHBCI_LOGDOMAIN,
                     "CAMT transaction download not available for this account, but SWIFT is supported; "
                     "clear account flag \"preferCamtDownload\" to use SWIFT");
            GWEN_Gui_ProgressLog(0,
                                 GWEN_LoggerLevel_Warning,
                                 I18N("Job GetTransaction (CAMT) is not available for this account, "
                                      "but SWIFT is supported by your bank. "
                                      "Please clear account flag \"preferCamtDownload\" to use SWIFT "
                                      "(note: switching formats on an existing account may cause duplicate entries)."));
          }
          else {
            DBG_WARN(AQHBCI_LOGDOMAIN,
                     "Job GetTransaction not available for this account (neither CAMT nor SWIFT supported)");
            GWEN_Gui_ProgressLog(0,
                                 GWEN_LoggerLevel_Warning,
                                 I18N("Job GetTransaction is not available for this account (neither CAMT nor SWIFT supported)."));
          }
        }
        else {
          altJob=AH_Job_GetTransactionsCAMT_new(pro, u, acc);
          if (altJob!=NULL) {
            AH_Job_free(altJob);
            DBG_WARN(AQHBCI_LOGDOMAIN,
                     "SWIFT transaction download not available for this account, but CAMT is supported; "
                     "enable account flag \"preferCamtDownload\" to use CAMT");
            GWEN_Gui_ProgressLog(0,
                                 GWEN_LoggerLevel_Warning,
                                 I18N("Job GetTransaction (SWIFT) is not available for this account, "
                                      "but CAMT is supported by your bank. "
                                      "Please enable account flag \"preferCamtDownload\" to use CAMT "
                                      "(note: switching formats on an existing account may cause duplicate entries)."));
          }
          else {
            DBG_WARN(AQHBCI_LOGDOMAIN,
                     "Job GetTransaction not available for this account (neither SWIFT nor CAMT supported)");
            GWEN_Gui_ProgressLog(0,
                                 GWEN_LoggerLevel_Warning,
                                 I18N("Job GetTransaction is not available for this account (neither SWIFT nor CAMT supported)."));
          }
        }
      }
      else {
	DBG_NOTICE(AQHBCI_LOGDOMAIN, "Job \"%s\" is not available", AB_Transaction_Command_toString(jobType));
      }
    }
    else {
      DBG_INFO(AQHBCI_LOGDOMAIN, "here (%d)", rv);
      return rv;
    }
  }
  else {
    DBG_INFO(AQHBCI_LOGDOMAIN, "- getting limits");
    rv=AH_Job_GetLimits(j, &limits);
    if (rv<0) {
      DBG_INFO(AQHBCI_LOGDOMAIN, "Error getting limits for job \"%s\": %d", AB_Transaction_Command_toString(jobType), rv);
      AH_Job_free(j);
      return rv;
    }
    DBG_NOTICE(AQHBCI_LOGDOMAIN, "- adding limits");
    AB_TransactionLimits_List_Add(limits, tll);
    AH_Job_free(j);
  }

  return 0;
}





