/***************************************************************************
    begin       : Wed Jan 12 2022
    copyright   : (C) 2020 by Martin Preuss
    email       : martin@libchipcard.de

 ***************************************************************************
 *          Please see toplevel file COPYING for license details           *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif


#include "jobqueue_bpd.h"
#include "aqhbci/banking/user_l.h"

#include "aqbanking/i18n_l.h"

#include <gwenhywfar/db.h>
#include <gwenhywfar/debug.h>



/* ------------------------------------------------------------------------------------------------
 * definitions
 * ------------------------------------------------------------------------------------------------
 */

#define AH_JOBQUEUE_CHECKADDR_RESULT_CONTAINS_TYPE 1
#define AH_JOBQUEUE_CHECKADDR_RESULT_CONTAINS_ADDR 2



/* ------------------------------------------------------------------------------------------------
 * forward declarations
 * ------------------------------------------------------------------------------------------------
 */

static int _getJobGroup(GWEN_DB_NODE *dbJob, const char *groupName, GWEN_DB_NODE **pResult);
static void _readLanguages(GWEN_DB_NODE *dbRd, AH_BPD *bpd);
static void _readVersions(GWEN_DB_NODE *dbRd, AH_BPD *bpd);
static void _readCommParams(GWEN_DB_NODE *dbJob, AH_BPD *bpd);
static void _checkCommParams(const AB_USER *user, const AH_BPD *newBpd);
static GWEN_BUFFER *_normalizeUrlToBuffer(const char *urlString);
static GWEN_BUFFER *_urlToBuffer(const GWEN_URL *url);
static int _hasMatchingServerTypeAndAddr(const char *currentAddr, int currentType, const AH_BPD_ADDR_LIST *addrList);
static void _logMatchingAddresses(const AH_BPD_ADDR_LIST *addrList, int currentType);
static void _readPinTanBpd(GWEN_DB_NODE *dbJob, AH_BPD *bpd, int protocolVersion);
static void _readBpdJobs(GWEN_DB_NODE *dbJob, AH_BPD *bpd, GWEN_MSGENGINE *msgEngine);
static int _isBpdJobSegment(GWEN_MSGENGINE *msgEngine, const char *segmentName, int segmentVersion);
static void _dumpBpdAddr(const AH_BPD_ADDR *ba);



/* ------------------------------------------------------------------------------------------------
 * implementations
 * ------------------------------------------------------------------------------------------------
 */



void AH_JobQueue_ReadBpd(AH_JOBQUEUE *jq, GWEN_DB_NODE *dbResponses)
{
  GWEN_DB_NODE *dbBpd=NULL;
  AH_BPD *bpd;
  const char *p;
  int rv;
  AB_USER *user;
  GWEN_MSGENGINE *msgEngine;

  DBG_DEBUG(AQHBCI_LOGDOMAIN, "Extracting BPD");
  user=AH_JobQueue_GetUser(jq);
  msgEngine=AH_User_GetMsgEngine(user);
  assert(msgEngine);

  rv=_getJobGroup(dbResponses, "bpd", &dbBpd);
  if (rv>=0) {
    DBG_NOTICE(AQHBCI_LOGDOMAIN, "Found BPD, replacing existing");

    /* create new BPD */
    bpd=AH_Bpd_new();

    /* read version */
    AH_Bpd_SetBpdVersion(bpd, GWEN_DB_GetIntValue(dbBpd, "version", 0, 0));

    /* read bank name */
    p=GWEN_DB_GetCharValue(dbBpd, "name", 0, 0);
    if (p)
      AH_Bpd_SetBankName(bpd, p);

    /* read message and job limits */
    AH_Bpd_SetJobTypesPerMsg(bpd, GWEN_DB_GetIntValue(dbBpd, "jobtypespermsg", 0, 0));
    AH_Bpd_SetMaxMsgSize(bpd, GWEN_DB_GetIntValue(dbBpd, "maxmsgsize", 0, 0));

    _readLanguages(dbBpd, bpd);
    _readVersions(dbBpd, bpd);
    _readCommParams(dbResponses, bpd);
    _checkCommParams(user, bpd);
    _readPinTanBpd(dbResponses, bpd, GWEN_MsgEngine_GetProtocolVersion(msgEngine));
    _readBpdJobs(dbResponses, bpd, msgEngine);

    /* set BPD */
    AH_User_SetBpd(user, bpd);
  }
  else {
    DBG_INFO(AQHBCI_LOGDOMAIN, "No BPD in responses");
  }
}



int _getJobGroup(GWEN_DB_NODE *dbJob, const char *groupName, GWEN_DB_NODE **pResult)
{
  GWEN_DB_NODE *dbRd;

  dbRd=GWEN_DB_GetGroup(dbJob, GWEN_PATH_FLAGS_NAMEMUSTEXIST, groupName);
  if (dbRd==NULL) {
    DBG_DEBUG(AQHBCI_LOGDOMAIN, "Group \"%s\" not found in response", groupName);
    return GWEN_ERROR_NOT_FOUND;
  }

  dbRd=GWEN_DB_GetGroup(dbRd, GWEN_PATH_FLAGS_NAMEMUSTEXIST, "data");
  if (dbRd==NULL) {
    DBG_ERROR(AQHBCI_LOGDOMAIN, "Missing \"data\" group inside group \"%s\"", groupName);
    return GWEN_ERROR_INVALID;
  }

  dbRd=GWEN_DB_GetGroup(dbRd, GWEN_PATH_FLAGS_NAMEMUSTEXIST, groupName);
  if (dbRd==NULL) {
    DBG_ERROR(AQHBCI_LOGDOMAIN, "Missing effective group \"%s\" inside response", groupName);
    return GWEN_ERROR_INVALID;
  }

  *pResult=dbRd;
  return 0;
}



void _readLanguages(GWEN_DB_NODE *dbRd, AH_BPD *bpd)
{
  GWEN_DB_NODE *n;

  /* read languages */
  n=GWEN_DB_GetGroup(dbRd, GWEN_PATH_FLAGS_NAMEMUSTEXIST, "languages");
  if (n) {
    int i;

    for (i=0;; i++) {
      int k;

      k=GWEN_DB_GetIntValue(n, "language", i, 0);
      if (k) {
        if (AH_Bpd_AddLanguage(bpd, k)) {
          DBG_ERROR(AQHBCI_LOGDOMAIN, "Too many languages (%d)", i);
          break;
        }
      }
      else
        break;
    } /* for */
  } /* if languages */

}



void _readVersions(GWEN_DB_NODE *dbRd, AH_BPD *bpd)
{
  GWEN_DB_NODE *n;

  /* read supported version */
  n=GWEN_DB_GetGroup(dbRd, GWEN_PATH_FLAGS_NAMEMUSTEXIST, "versions");
  if (n) {
    int i;

    for (i=0;; i++) {
      int k;

      k=GWEN_DB_GetIntValue(n, "version", i, 0);
      if (k) {
        if (AH_Bpd_AddHbciVersion(bpd, k)) {
          DBG_ERROR(AQHBCI_LOGDOMAIN, "Too many versions (%d)", i);
          break;
        }
      }
      else
        break;
    } /* for */
  } /* if versions */
}



void _readCommParams(GWEN_DB_NODE *dbJob, AH_BPD *bpd)
{
  int rv;
  GWEN_DB_NODE *dbRd=NULL;

  /* communication parameters */
  rv=_getJobGroup(dbJob, "ComData", &dbRd);
  if (rv==0) {
    GWEN_DB_NODE *currService;

    DBG_DEBUG(AQHBCI_LOGDOMAIN, "Found communication infos");

    currService=GWEN_DB_FindFirstGroup(dbRd, "service");
    while (currService) {
      AH_BPD_ADDR *ba;

      ba=AH_BpdAddr_FromDb(currService);
      if (ba) {
        _dumpBpdAddr(ba); /* debug */
        AH_Bpd_AddAddr(bpd, ba);
      }
      currService=GWEN_DB_FindNextGroup(currService, "service");
    }
  } /* if ComData found */
}



void _checkCommParams(const AB_USER *user, const AH_BPD *newBpd)
{
  if (user && newBpd) {
    const GWEN_URL *url;
    const AH_BPD_ADDR_LIST *addrList;
    int checkResult;
  
    addrList=AH_Bpd_GetAddrList(newBpd);

    url=AH_User_GetServerUrl(user);
    if (addrList && url) {
      GWEN_BUFFER *ubuf;
      const char *currentBankAddr;
      int t;

      ubuf=_urlToBuffer(url);
      if (AH_User_GetCryptMode(user)==AH_CryptMode_Pintan)
        t=AH_BPD_AddrTypeSSL;
      else
        t=AH_BPD_AddrTypeTCP;
      currentBankAddr=GWEN_Buffer_GetStart(ubuf);

      checkResult=_hasMatchingServerTypeAndAddr(GWEN_Buffer_GetStart(ubuf), t, addrList);
      if (checkResult & AH_JOBQUEUE_CHECKADDR_RESULT_CONTAINS_ADDR)
        GWEN_Gui_ProgressLog2(0, GWEN_LoggerLevel_Info, I18N("New bank info confirms current server address (%s)"), currentBankAddr);
      else {
        if (checkResult & AH_JOBQUEUE_CHECKADDR_RESULT_CONTAINS_TYPE) {
          GWEN_Gui_ProgressLog2(0,
                                GWEN_LoggerLevel_Warning,
                                I18N("Bank server address changed (was: %s), please consider using one of the following:"),
                                currentBankAddr);
          _logMatchingAddresses(addrList, t);
        }
        else {
          GWEN_Gui_ProgressLog2(0, GWEN_LoggerLevel_Warning, I18N("New bank info no longer contains an appropriate server address"));
        }
      }
      GWEN_Buffer_free(ubuf);
    }
  }
}



GWEN_BUFFER *_urlToBuffer(const GWEN_URL *url)
{
  GWEN_BUFFER *ubuf;
  const char *s;

  ubuf=GWEN_Buffer_new(0, 256, 0, 1);
  s=GWEN_Url_GetServer(url);
  if (s && *s)
    GWEN_Buffer_AppendString(ubuf, s);
  s=GWEN_Url_GetPath(url);
  if (s && *s)
    GWEN_Buffer_AppendString(ubuf, s);
  return ubuf;
}



GWEN_BUFFER *_normalizeUrlToBuffer(const char *urlString)
{
  if (urlString) {
    GWEN_URL *url;

    url=GWEN_Url_fromString(urlString);
    if (url) {
      GWEN_BUFFER *ubuf;

      ubuf=_urlToBuffer(url);
      GWEN_Url_free(url);
      return ubuf;
    }
  }
  return NULL;
}



int _hasMatchingServerTypeAndAddr(const char *currentAddr, int currentType, const AH_BPD_ADDR_LIST *addrList)
{
  int result=0;

  if (addrList) {
    const AH_BPD_ADDR *ba;

    ba=AH_BpdAddr_List_First(addrList);
    while(ba) {
      if (AH_BpdAddr_GetType(ba)==currentType) {
        const char *newAddr;

        result|=AH_JOBQUEUE_CHECKADDR_RESULT_CONTAINS_TYPE;
        newAddr=AH_BpdAddr_GetAddr(ba);
        if (newAddr && *newAddr) {
          GWEN_BUFFER *newAddrBuf;

          newAddrBuf=_normalizeUrlToBuffer(newAddr);
          if (newAddrBuf && strcasecmp(currentAddr, GWEN_Buffer_GetStart(newAddrBuf))==0)
            result|=AH_JOBQUEUE_CHECKADDR_RESULT_CONTAINS_ADDR;
          GWEN_Buffer_free(newAddrBuf);
        }
      }
      ba=AH_BpdAddr_List_Next(ba);
    }
  }
  return result;
}



void _logMatchingAddresses(const AH_BPD_ADDR_LIST *addrList, int currentType)
{
  if (addrList) {
    const AH_BPD_ADDR *ba;

    ba=AH_BpdAddr_List_First(addrList);
    while(ba) {
      if (AH_BpdAddr_GetType(ba)==currentType) {
        const char *newAddr;

        newAddr=AH_BpdAddr_GetAddr(ba);
        if (newAddr && *newAddr)
          GWEN_Gui_ProgressLog2(0, GWEN_LoggerLevel_Warning, "- %s", newAddr);
      }
      ba=AH_BpdAddr_List_Next(ba);
    }
  }
}



void _readPinTanBpd(GWEN_DB_NODE *dbJob, AH_BPD *bpd, int protocolVersion)
{
  int rv;
  GWEN_DB_NODE *dbRd=NULL;

  /* special extension of BPD for PIN/TAN mode */
  rv=_getJobGroup(dbJob, "PinTanBPD", &dbRd);
  if (rv==0) {
    GWEN_DB_NODE *bn;
    GWEN_DB_NODE *currJob;

    bn=AH_Bpd_GetBpdJobs(bpd, protocolVersion);
    assert(bn);

    currJob=GWEN_DB_FindFirstGroup(dbRd, "job");
    while (currJob) {
      const char *jobName;
      int needTAN;
      GWEN_DB_NODE *dbJob;

      jobName=GWEN_DB_GetCharValue(currJob, "job", 0, 0);
      if (!jobName || !*jobName) {
        DBG_WARN(AQHBCI_LOGDOMAIN, "Ignoring PIN/TAN BPD entry without job name");
        currJob=GWEN_DB_FindNextGroup(currJob, "job");
        continue;
      }
      dbJob=GWEN_DB_GetGroup(bn, GWEN_DB_FLAGS_DEFAULT, jobName);
      if (dbJob==NULL) {
        DBG_WARN(AQHBCI_LOGDOMAIN, "Could not create PIN/TAN BPD group for job \"%s\"", jobName);
        currJob=GWEN_DB_FindNextGroup(currJob, "job");
        continue;
      }
      needTAN=strcasecmp(GWEN_DB_GetCharValue(currJob, "needTan", 0, "N"), "J")==0;
      GWEN_DB_SetIntValue(dbJob, GWEN_DB_FLAGS_OVERWRITE_VARS, "needTan", needTAN);
      currJob=GWEN_DB_FindNextGroup(currJob, "job");
    } /* while */
  } /* if PIN/TAN extension found */
}



void _readBpdJobs(GWEN_DB_NODE *dbJob, AH_BPD *bpd, GWEN_MSGENGINE *msgEngine)
{
  GWEN_DB_NODE *n;

  /* check for BPD jobs */
  n=GWEN_DB_GetFirstGroup(dbJob);
  while (n) {
    GWEN_DB_NODE *dbRd;

    dbRd=GWEN_DB_GetGroup(n, GWEN_PATH_FLAGS_NAMEMUSTEXIST, "data");
    if (dbRd)
      dbRd=GWEN_DB_GetFirstGroup(dbRd);
    if (dbRd) {
      const char *segmentName;
      int segmentVersion;

      /* check for BPD job */
      segmentName=GWEN_DB_GroupName(dbRd);
      segmentVersion=GWEN_DB_GetIntValue(dbRd, "head/version", 0, 0);
      if (_isBpdJobSegment(msgEngine, segmentName, segmentVersion)) {
        GWEN_DB_NODE *dbBpdJobs;
        GWEN_DB_NODE *dbNewBpdJob;
        char numbuffer[32];

        DBG_NOTICE(AQHBCI_LOGDOMAIN, "Found BPD job \"%s\"", segmentName);
        dbBpdJobs=AH_Bpd_GetBpdJobs(bpd, GWEN_MsgEngine_GetProtocolVersion(msgEngine));
        assert(dbBpdJobs);
        dbNewBpdJob=GWEN_DB_GetGroup(dbBpdJobs, GWEN_DB_FLAGS_DEFAULT, segmentName);
        assert(dbNewBpdJob);

        if (GWEN_Text_NumToString(segmentVersion, numbuffer, sizeof(numbuffer)-1, 0)<1) {
          DBG_NOTICE(AQHBCI_LOGDOMAIN, "Buffer too small");
          abort();
        }
        dbNewBpdJob=GWEN_DB_GetGroup(dbNewBpdJob, GWEN_DB_FLAGS_OVERWRITE_GROUPS, numbuffer);
        assert(dbNewBpdJob);

        GWEN_DB_AddGroupChildren(dbNewBpdJob, dbRd);
        /* remove "head" and "segment" group */
        GWEN_DB_DeleteGroup(dbNewBpdJob, "head");
        GWEN_DB_DeleteGroup(dbNewBpdJob, "segment");
        DBG_DEBUG(AQHBCI_LOGDOMAIN, "Added BPD Job %s:%d", segmentName, segmentVersion);
      }
    }
    n=GWEN_DB_GetNextGroup(n);
  } /* while */
}



int _isBpdJobSegment(GWEN_MSGENGINE *msgEngine, const char *segmentName, int segmentVersion)
{
  GWEN_XMLNODE *xmlDescrForSegNameAndVer;

  DBG_DEBUG(AQHBCI_LOGDOMAIN, "Checking whether \"%s\" version %d is a BPD job", segmentName, segmentVersion);
  /* get segment description (first try id, then code) */
  xmlDescrForSegNameAndVer=GWEN_MsgEngine_FindNodeByProperty(msgEngine, "SEG", "id", segmentVersion, segmentName);
  if (xmlDescrForSegNameAndVer==NULL)
    xmlDescrForSegNameAndVer=GWEN_MsgEngine_FindNodeByProperty(msgEngine, "SEG", "code", segmentVersion, segmentName);
  if (xmlDescrForSegNameAndVer) {
    DBG_DEBUG(AQHBCI_LOGDOMAIN, "Found a candidate");
    if (atoi(GWEN_XMLNode_GetProperty(xmlDescrForSegNameAndVer, "isbpdjob", "0"))) {
      DBG_DEBUG(AQHBCI_LOGDOMAIN, "Segment \"%s\" is a BPD job", segmentName);
      return 1;
    }
    else {
      DBG_DEBUG(AQHBCI_LOGDOMAIN, "Segment \"%s\" is known but not as a BPD job", segmentName);
    }
  }
  else {
    DBG_WARN(AQHBCI_LOGDOMAIN, "Did not find segment \"%s\" (%d)", segmentName, segmentVersion);
  }
  return 0;
}



void _dumpBpdAddr(const AH_BPD_ADDR *ba)
{
  GWEN_BUFFER *tbuf;
  const char *s;

  tbuf=GWEN_Buffer_new(0, 256, 0, 1);

  switch (AH_BpdAddr_GetType(ba)) {
  case AH_BPD_AddrTypeTCP:
    GWEN_Buffer_AppendString(tbuf, "TCP: ");
    break;
  case AH_BPD_AddrTypeBTX:
    GWEN_Buffer_AppendString(tbuf, "BTX: ");
    break;
  case AH_BPD_AddrTypeSSL:
    GWEN_Buffer_AppendString(tbuf, "SSL: ");
    break;
  default:
    GWEN_Buffer_AppendString(tbuf, "<UNK>: ");
    break;
  }

  s=AH_BpdAddr_GetAddr(ba);
  if (s && *s)
    GWEN_Buffer_AppendString(tbuf, s);
  else
    GWEN_Buffer_AppendString(tbuf, "<empty>");

  s=AH_BpdAddr_GetSuffix(ba);
  if (s && *s) {
    GWEN_Buffer_AppendString(tbuf, ", ");
    GWEN_Buffer_AppendString(tbuf, s);
  }

  GWEN_Buffer_AppendString(tbuf, ", ");
  switch (AH_BpdAddr_GetFType(ba)) {
  case AH_BPD_FilterTypeNone:
    GWEN_Buffer_AppendString(tbuf, "none");
    break;
  case AH_BPD_FilterTypeBase64:
    GWEN_Buffer_AppendString(tbuf, "base64");
    break;
  case AH_BPD_FilterTypeUUE:
    GWEN_Buffer_AppendString(tbuf, "uue");
    break;
  default:
    GWEN_Buffer_AppendString(tbuf, "<unk>");
    break;
  }

  DBG_DEBUG(AQHBCI_LOGDOMAIN, "Server address found: %s", GWEN_Buffer_GetStart(tbuf));
  GWEN_Gui_ProgressLog2(0,
                        GWEN_LoggerLevel_Info,
                        I18N("Server address found: %s"),
                        GWEN_Buffer_GetStart(tbuf));
  GWEN_Buffer_free(tbuf);
}


