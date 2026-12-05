/***************************************************************************
 begin       : Mon Oct 28 2019
 copyright   : (C) 2019 by Martin Preuss
 email       : martin@libchipcard.de

 ***************************************************************************
 * This file is part of the project "AqBanking".                           *
 * Please see toplevel file COPYING of that project for license details.   *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif


#include "./session.h"

#include "libaqfints/parser/parser.h"

#include "aqbanking/version.h"

#include <gwenhywfar/gwenhywfar.h>
#include <gwenhywfar/directory.h>
#include <gwenhywfar/misc.h>
#include <gwenhywfar/debug.h>
#include <gwenhywfar/text.h>
#include <gwenhywfar/syncio_file.h>


#define AQFINTS_LOG_MAX_BIN_LEN (64U * 1024U * 1024U)
#define AQFINTS_LOG_MAX_HNVSD_DEPTH 4



/* ------------------------------------------------------------------------------------------------
 * forward declarations
 * ------------------------------------------------------------------------------------------------
 */


static uint32_t _findSegmentLen(const uint8_t *p, uint32_t bleft, int *pHadError);
static int _writeMaskedBytes(GWEN_SYNCIO *sio, uint32_t count);
static int _anonFields(const uint8_t *psegment, uint32_t slen, int minPlusCount, GWEN_SYNCIO *sio);
static int _anonHnvsd(const uint8_t *psegment, uint32_t slen, GWEN_SYNCIO *sio, int depth);
static int _logRedactedBuffer(const uint8_t *ptrLogData, uint32_t lenLogData, GWEN_SYNCIO *sio, int depth);
static int _setCharValue(GWEN_DB_NODE *n, uint32_t flags, const char *path, const char *val);


/* ------------------------------------------------------------------------------------------------
 * implementations
 * ------------------------------------------------------------------------------------------------
 */



void AQFINTS_Session_LogMessage(AQFINTS_SESSION *sess,
                                const uint8_t *ptrLogData,
                                uint32_t lenLogData,
                                int rec,
                                int crypt)
{
  GWEN_DB_NODE *db;
  GWEN_SYNCIO *sio;
  const char *logFile;
  int vmajor, vminor, vpatchlevel, vbuild;
  char vbuf[32];
  int rv;

  assert(sess);

  if (lenLogData>0 && ptrLogData==NULL) {
    DBG_ERROR(AQFINTS_LOGDOMAIN, "NULL log buffer with non-zero length");
    return;
  }

  logFile=AQFINTS_Session_GetLogFile(sess);
  if (!logFile) {
    DBG_ERROR(AQFINTS_LOGDOMAIN, "No log file, logging disabled for this dialog");
    return;
  }
  DBG_INFO(AQFINTS_LOGDOMAIN, "Logging to file [%s]", logFile);

  db=GWEN_DB_Group_new("header");

  GWEN_DB_SetIntValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "hbciVersion", AQFINTS_Session_GetHbciVersion(sess));

  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "crypt", crypt?"yes":"no");
  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "sender", rec?"bank":"user");
  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "direction", rec?"inbound":"outbound");
  GWEN_Version(&vmajor, &vminor, &vpatchlevel, &vbuild);
  snprintf(vbuf, sizeof(vbuf)-1, "%d.%d.%d.%d", vmajor, vminor, vpatchlevel, vbuild);
  vbuf[sizeof(vbuf)-1]=0;
  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "gwenhywfar", vbuf);
  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "aqhbci", AQBANKING_VERSION_FULL_STRING);
  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "appname", AQFINTS_Session_GetAppRegKey(sess));
  _setCharValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "appversion", AQFINTS_Session_GetAppVersion(sess));
  GWEN_DB_SetIntValue(db, GWEN_DB_FLAGS_OVERWRITE_VARS, "size", lenLogData);
  if (GWEN_Directory_GetPath(logFile, GWEN_PATH_FLAGS_VARIABLE)) {
    DBG_ERROR(AQFINTS_LOGDOMAIN, "Path \"%s\" is not available, cannot log", logFile);
    GWEN_DB_Group_free(db);
    return;
  }

  sio=GWEN_SyncIo_File_new(logFile, GWEN_SyncIo_File_CreationMode_OpenAlways);
  GWEN_SyncIo_AddFlags(sio,
                       GWEN_SYNCIO_FILE_FLAGS_READ |
                       GWEN_SYNCIO_FILE_FLAGS_WRITE |
                       GWEN_SYNCIO_FILE_FLAGS_UREAD |
                       GWEN_SYNCIO_FILE_FLAGS_UWRITE |
                       GWEN_SYNCIO_FILE_FLAGS_APPEND);
  rv=GWEN_SyncIo_Connect(sio);
  if (rv<0) {
    DBG_INFO(GWEN_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_free(sio);
    GWEN_DB_Group_free(db);
    return;
  }

  /* write header */
  rv=GWEN_DB_WriteToIo(db, sio,
                       GWEN_DB_FLAGS_WRITE_SUBGROUPS |
                       GWEN_DB_FLAGS_DETAILED_GROUPS |
                       GWEN_DB_FLAGS_USE_COLON|
                       GWEN_DB_FLAGS_OMIT_TYPES);
  if (rv<0) {
    DBG_INFO(AQFINTS_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_Disconnect(sio);
    GWEN_SyncIo_free(sio);
    GWEN_DB_Group_free(db);
    return;
  }

  /* append empty line to separate header from data */
  rv=GWEN_SyncIo_WriteForced(sio, (const uint8_t *) "\n", 1);
  if (rv<0) {
    DBG_INFO(AQFINTS_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_Disconnect(sio);
    GWEN_SyncIo_free(sio);
    GWEN_DB_Group_free(db);
    return;
  }

  /* write data */
  if (lenLogData>0) {
    rv=_logRedactedBuffer(ptrLogData, lenLogData, sio, 0);
    if (rv<0) {
      DBG_INFO(AQFINTS_LOGDOMAIN, "here (%d)", rv);
      GWEN_SyncIo_Disconnect(sio);
      GWEN_SyncIo_free(sio);
      GWEN_DB_Group_free(db);
      return;
    }
  }

  /* add LF for better readability */
  rv=GWEN_SyncIo_WriteForced(sio, (const uint8_t *) "\n", 1);
  if (rv<0) {
    DBG_INFO(AQFINTS_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_Disconnect(sio);
    GWEN_SyncIo_free(sio);
    GWEN_DB_Group_free(db);
    return;
  }

  /* close layer */
  rv=GWEN_SyncIo_Disconnect(sio);
  if (rv<0) {
    DBG_INFO(GWEN_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_free(sio);
    GWEN_DB_Group_free(db);
    return;
  }

  GWEN_SyncIo_free(sio);

  GWEN_DB_Group_free(db);
  DBG_DEBUG(AQFINTS_LOGDOMAIN, "Message logged");
}



uint32_t _findSegmentLen(const uint8_t *p, uint32_t bleft, int *pHadError)
{
  uint32_t i=0;
  int escaped=0;
  int atElemStart=0;

  if (pHadError)
    *pHadError=0;

  while (i<bleft) {
    if (escaped) {
      escaped=0;
      atElemStart=0;
      i++;
      continue;
    }
    if (p[i]=='?') {
      escaped=1;
      atElemStart=0;
      i++;
      continue;
    }
    if (p[i]=='@' && atElemStart) {
      uint32_t j=i+1;
      uint32_t blen=0;
      int hasDigit=0;
      int overflow=0;

      while (j<bleft && p[j]>='0' && p[j]<='9') {
        uint32_t digit=(uint32_t)(p[j]-'0');

        if (blen>(AQFINTS_LOG_MAX_BIN_LEN-digit)/10U) {
          overflow=1;
          break;
        }
        blen=(blen*10U)+digit;
        hasDigit=1;
        j++;
      }
      if (overflow) {
        if (pHadError)
          *pHadError=1;
        return bleft;
      }
      if (hasDigit && j<bleft && p[j]=='@') {
        uint32_t payloadStart=j+1;

        if (blen<=(bleft-payloadStart)) {
          i=payloadStart+blen;
          atElemStart=0;
          continue;
        }
        if (pHadError)
          *pHadError=1;
        return bleft;
      }
    }
    if (p[i]=='\'')
      return i+1;
    if (p[i]=='+' || p[i]==':')
      atElemStart=1;
    else
      atElemStart=0;
    i++;
  }

  return bleft;
}



int _writeMaskedBytes(GWEN_SYNCIO *sio, uint32_t count)
{
  static const uint8_t stars[65]="****************************************************************";

  while (count>0) {
    uint32_t chunk=(count>64U)?64U:count;
    int rv;

    rv=GWEN_SyncIo_WriteForced(sio, stars, chunk);
    if (rv<0)
      return rv;
    count-=chunk;
  }
  return 0;
}



int _anonFields(const uint8_t *psegment, uint32_t slen, int minPlusCount, GWEN_SYNCIO *sio)
{
  int plusCount=0;
  int lastWasEscape=0;
  int atElemStart=0;
  uint32_t idx=0;

  while (idx<slen) {
    uint8_t ch=psegment[idx];
    int redact=0;
    int segDone=0;
    int err;

    if (lastWasEscape) {
      lastWasEscape=0;
      atElemStart=0;
      if (plusCount>=minPlusCount)
        redact=1;
    }
    else if (ch=='@' && atElemStart) {
      uint32_t j=idx+1;
      uint32_t blen=0;
      int hasDigit=0;
      int overflow=0;

      while (j<slen && psegment[j]>='0' && psegment[j]<='9') {
        uint32_t digit=(uint32_t)(psegment[j]-'0');

        if (blen>(AQFINTS_LOG_MAX_BIN_LEN-digit)/10U) {
          overflow=1;
          break;
        }
        blen=(blen*10U)+digit;
        hasDigit=1;
        j++;
      }
      if (overflow) {
        return _writeMaskedBytes(sio, slen-idx);
      }
      if (hasDigit && j<slen && psegment[j]=='@') {
        uint32_t payloadStart=j+1;

        if (blen<=(slen-payloadStart)) {
          uint32_t total=(payloadStart-idx)+blen;

          if (plusCount>=minPlusCount)
            err=_writeMaskedBytes(sio, total);
          else
            err=GWEN_SyncIo_WriteForced(sio, psegment+idx, total);
          if (err<0) {
            DBG_INFO(AQFINTS_LOGDOMAIN, "here (%d)", err);
            return err;
          }
          idx+=total;
          atElemStart=0;
          continue;
        }
        return _writeMaskedBytes(sio, slen-idx);
      }
      atElemStart=0;
      if (plusCount>=minPlusCount)
        redact=1;
    }
    else if (ch=='?') {
      lastWasEscape=1;
      atElemStart=0;
      if (plusCount>=minPlusCount)
        redact=1;
    }
    else if (ch=='\'') {
      segDone=1;
      atElemStart=0;
    }
    else if (ch=='+') {
      plusCount++;
      atElemStart=1;
    }
    else if (ch==':') {
      atElemStart=1;
    }
    else {
      atElemStart=0;
      if (plusCount>=minPlusCount)
        redact=1;
    }

    if (redact)
      err=GWEN_SyncIo_WriteForced(sio, (const uint8_t *) "*", 1);
    else
      err=GWEN_SyncIo_WriteForced(sio, &ch, 1);
    if (err<0) {
      DBG_INFO(AQFINTS_LOGDOMAIN, "here (%d)", err);
      return err;
    }
    idx++;
    if (segDone)
      break;
  }

  return 0;
}



int _anonHnvsd(const uint8_t *psegment, uint32_t slen, GWEN_SYNCIO *sio, int depth)
{
  uint32_t i=0;
  int rv;

  while (i<slen && psegment[i]!='+')
    i++;
  if (i+1<slen && psegment[i]=='+' && psegment[i+1]=='@') {
    uint32_t j=i+2;
    uint32_t blen=0;
    int hasDigit=0;
    int overflow=0;

    while (j<slen && psegment[j]>='0' && psegment[j]<='9') {
      uint32_t digit=(uint32_t)(psegment[j]-'0');

      if (blen>(AQFINTS_LOG_MAX_BIN_LEN-digit)/10U) {
        overflow=1;
        break;
      }
      blen=(blen*10U)+digit;
      hasDigit=1;
      j++;
    }
    if (!overflow && hasDigit && j<slen && psegment[j]=='@') {
      uint32_t payloadStart=j+1;

      if (blen<=(slen-payloadStart) &&
          ((payloadStart+blen==slen) ||
           (payloadStart+blen+1==slen && psegment[payloadStart+blen]=='\''))) {
        rv=GWEN_SyncIo_WriteForced(sio, psegment, payloadStart);
        if (rv<0)
          return rv;
        if (blen>0) {
          if (depth<AQFINTS_LOG_MAX_HNVSD_DEPTH)
            rv=_logRedactedBuffer(psegment+payloadStart, blen, sio, depth+1);
          else
            rv=_writeMaskedBytes(sio, blen);
          if (rv<0)
            return rv;
        }
        if (payloadStart+blen<slen) {
          rv=GWEN_SyncIo_WriteForced(sio, psegment+payloadStart+blen, 1);
          if (rv<0)
            return rv;
        }
        return 0;
      }
    }
  }

  /* malformed HNVSD: fail closed by masking all payload bytes after '+' */
  return _anonFields(psegment, slen, 1, sio);
}



int _logRedactedBuffer(const uint8_t *ptrLogData, uint32_t lenLogData, GWEN_SYNCIO *sio, int depth)
{
  const uint8_t *p=ptrLogData;
  uint32_t bleft=lenLogData;
  int rv;

  while (bleft>0) {
    uint32_t slen;
    int hadError=0;

    if (*p=='\'') {
      rv=GWEN_SyncIo_WriteForced(sio, p, 1);
      if (rv<0)
        return rv;
      p++;
      bleft--;
      continue;
    }

    slen=_findSegmentLen(p, bleft, &hadError);
    if (hadError)
      return _writeMaskedBytes(sio, bleft);
    if (slen==0 || slen>bleft)
      return GWEN_ERROR_BAD_DATA;

    if (slen>=6 && strncasecmp((const char *) p, "HNSHA:", 6)==0)
      rv=_anonFields(p, slen, 3, sio);
    else if (slen>=6 && (strncasecmp((const char *) p, "HKPAE:", 6)==0 ||
                         strncasecmp((const char *) p, "DKPAE:", 6)==0))
      rv=_anonFields(p, slen, 1, sio);
    else if (slen>=6 && strncasecmp((const char *) p, "HNVSD:", 6)==0)
      rv=_anonHnvsd(p, slen, sio, depth);
    else
      rv=GWEN_SyncIo_WriteForced(sio, p, slen);
    if (rv<0)
      return rv;

    p+=slen;
    bleft-=slen;
  }

  return 0;
}




int _setCharValue(GWEN_DB_NODE *n, uint32_t flags, const char *path, const char *val)
{
  return GWEN_DB_SetCharValue(n, flags, path, val?val:"<empty>");
}





