/***************************************************************************
 begin       : Thu Jun 18 2009
 copyright   : (C) 2026 by Martin Preuss
 email       : martin@libchipcard.de

 ***************************************************************************
 * This file is part of the project "AqBanking".                           *
 * Please see toplevel file COPYING of that project for license details.   *
 ***************************************************************************/

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#define AQBANKING_NOWARN_DEPRECATED

#include "abgui_p.h"

#include <gwenhywfar/mdigest.h>
#include <gwenhywfar/text.h>
#include <gwenhywfar/misc.h>
#include <gwenhywfar/debug.h>
#include <gwenhywfar/directory.h>

#ifdef OS_WIN32
#  include <io.h>
#endif
#ifdef ENABLE_GUI_CALLBACK_FOR_OPTICAL_TAN
#  include <ctype.h>
#  include <string.h>
#  ifdef OS_WIN32
#    include <process.h>
#  else
#    include <errno.h>
#    include <sys/types.h>
#    include <sys/wait.h>
#    include <unistd.h>
#  endif
#endif



/* ------------------------------------------------------------------------------------------------
 * defines
 * ------------------------------------------------------------------------------------------------
 */

# ifndef MAX_PATH
#   define MAX_PATH 256
# endif



/* ------------------------------------------------------------------------------------------------
 * forward declarations
 * ------------------------------------------------------------------------------------------------
 */

GWEN_INHERIT(GWEN_GUI, AB_GUI)
static void GWENHYWFAR_CB _freeData(void *bp, void *p);
static int GWENHYWFAR_CB _checkCert(GWEN_GUI *gui, const GWEN_SSLCERTDESCR *cd, GWEN_SYNCIO *sio, uint32_t guiid);
static int GWENHYWFAR_CB _writeDialogPrefs(GWEN_GUI *gui, const char *groupName, GWEN_DB_NODE *db);
static int GWENHYWFAR_CB _readDialogPrefs(GWEN_GUI *gui, const char *groupName, const char *altName, GWEN_DB_NODE **pDb);
static int _hashPair(const char *token, const char *pin, GWEN_BUFFER *buf);
#ifdef ENABLE_GUI_CALLBACK_FOR_OPTICAL_TAN
static int _isSafeOpticalMimeType(const char *s);
#ifdef OS_WIN32
static char *_quoteWin32Arg(const char *s);
#endif
static int _runOpticalTanTool(const char *tool, const char *mimeType, const char *challenge);
static int GWENHYWFAR_CB _getPasswordCli(GWEN_GUI *gui,
					 uint32_t flags,
					 const char *token,
					 const char *title,
					 const char *text,
					 char *buffer,
					 int minLen,
					 int maxLen,
					 GWEN_GUI_PASSWORD_METHOD methodId,
					 GWEN_DB_NODE *methodParams,
					 uint32_t guiid);
#endif



/* ------------------------------------------------------------------------------------------------
 * implementations
 * ------------------------------------------------------------------------------------------------
 */

GWEN_GUI *AB_Gui_new(AB_BANKING *ab)
{
  GWEN_GUI *gui;

  gui=GWEN_Gui_new();
  AB_Gui_Extend(gui, ab);

  return gui;
}



void AB_Gui_Extend(GWEN_GUI *gui, AB_BANKING *ab)
{
  AB_GUI *xgui;

  assert(gui);
  GWEN_NEW_OBJECT(AB_GUI, xgui);
  GWEN_INHERIT_SETDATA(GWEN_GUI, AB_GUI, gui, xgui, _freeData);

  xgui->banking=ab;
  xgui->checkCertFn=GWEN_Gui_SetCheckCertFn(gui, _checkCert);
  xgui->readDialogPrefsFn=GWEN_Gui_SetReadDialogPrefsFn(gui, _readDialogPrefs);
  xgui->writeDialogPrefsFn=GWEN_Gui_SetWriteDialogPrefsFn(gui, _writeDialogPrefs);
  xgui->getPasswordFn=NULL;
  xgui->opticalTanTool=NULL;
}



void AB_Gui_Unextend(GWEN_GUI *gui)
{
  AB_GUI *xgui;

  assert(gui);
  xgui=GWEN_INHERIT_GETDATA(GWEN_GUI, AB_GUI, gui);
  assert(xgui);

  /* reset callbacks which point into AB_GUI */
  GWEN_Gui_SetCheckCertFn(gui, xgui->checkCertFn);

  /* unlink from GWEN_GUI object */
  DBG_INFO(AQBANKING_LOGDOMAIN, "Unlinking GUI from banking object");
  GWEN_Gui_SetReadDialogPrefsFn(gui, xgui->readDialogPrefsFn);
  GWEN_Gui_SetWriteDialogPrefsFn(gui, xgui->writeDialogPrefsFn);

  if (NULL!=xgui->getPasswordFn) {
    GWEN_Gui_SetGetPasswordFn(gui, xgui->getPasswordFn);
  }
  GWEN_INHERIT_UNLINK(GWEN_GUI, AB_GUI, gui);
  GWEN_FREE_OBJECT(xgui);
}



int AB_Gui_SetCliCallbackForOpticalTan(GWEN_GUI *gui, const char *tool)
{
#ifdef ENABLE_GUI_CALLBACK_FOR_OPTICAL_TAN
  AB_GUI *xgui;
  GWEN_GUI_GETPASSWORD_FN originalGetPassword;

  assert(gui);
  assert(tool);
  xgui=GWEN_INHERIT_GETDATA(GWEN_GUI, AB_GUI, gui);
  assert(xgui);

  xgui->opticalTanTool=tool;
  originalGetPassword=GWEN_Gui_SetGetPasswordFn(gui, _getPasswordCli);
  if (NULL==xgui->getPasswordFn)
    xgui->getPasswordFn=originalGetPassword;
#endif
  return 0;
}



void GWENHYWFAR_CB _freeData(void *bp, void *p)
{
  AB_GUI *xgui;

  xgui=(AB_GUI *) p;
  assert(xgui);
  GWEN_FREE_OBJECT(xgui);
}



int _hashPair(const char *token, const char *pin, GWEN_BUFFER *buf)
{
  GWEN_MDIGEST *md;
  int rv;

  /* hash token and pin */
  md=GWEN_MDigest_Md5_new();
  rv=GWEN_MDigest_Begin(md);
  if (rv==0)
    rv=GWEN_MDigest_Update(md, (const uint8_t *)token, strlen(token));
  if (rv==0)
    rv=GWEN_MDigest_Update(md, (const uint8_t *)pin, strlen(pin));
  if (rv==0)
    rv=GWEN_MDigest_End(md);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Hash error (%d)", rv);
    GWEN_MDigest_free(md);
    return rv;
  }

  GWEN_Text_ToHexBuffer((const char *)GWEN_MDigest_GetDigestPtr(md), GWEN_MDigest_GetDigestSize(md), buf, 0, 0, 0);
  GWEN_MDigest_free(md);
  return 0;
}



int GWENHYWFAR_CB _checkCert(GWEN_GUI *gui, const GWEN_SSLCERTDESCR *cd, GWEN_SYNCIO *sio, uint32_t guiid)
{
  AB_GUI *xgui;
  const char *hash;
  const char *status;
  GWEN_BUFFER *hbuf;
  int rv;
  int result=GWEN_ERROR_USER_ABORTED;

  assert(gui);
  xgui=GWEN_INHERIT_GETDATA(GWEN_GUI, AB_GUI, gui);
  assert(xgui);

  hash=GWEN_SslCertDescr_GetFingerPrint(cd);
  status=GWEN_SslCertDescr_GetStatusText(cd);

  hbuf=GWEN_Buffer_new(0, 64, 0, 1);
  _hashPair(hash, status, hbuf);

  /* lock certificate data */
  rv=AB_Banking_LockSharedConfig(xgui->banking, "certs");
  if (rv<0) {
    /* fallback */
    DBG_WARN(AQBANKING_LOGDOMAIN, "Could not lock certs db, asking user (%d)", rv);
    result=xgui->checkCertFn(gui, cd, sio, guiid);
  }
  else {
    GWEN_DB_NODE *dbCerts=NULL;
    int i;

    /* load certificate data */
    rv=AB_Banking_LoadSharedConfig(xgui->banking, "certs", &dbCerts);
    if (rv<0) {
      DBG_INFO(AQBANKING_LOGDOMAIN, "Could not load certs (%d)", rv);
      dbCerts=GWEN_DB_Group_new("certs");
    }

    /* lookup cert or ask */
    i=GWEN_DB_GetIntValue(dbCerts, GWEN_Buffer_GetStart(hbuf), 0, 1);
    if (i==0) {
      DBG_NOTICE(AQBANKING_LOGDOMAIN, "Automatically accepting certificate [%s]", hash);
      result=0;
    }
    else {
      /* no info in the cert cache.
       * If in non-interactive mode we check whether the certificate is valid. If so
       * and the GUI flags allow us to accept valid certs we do so. Otherwise we ask the
       * user (only if not in non-interactive mode)
       */
      if (GWEN_Gui_GetFlags(gui) & GWEN_GUI_FLAGS_NONINTERACTIVE) {
        uint32_t fl;

        fl=GWEN_SslCertDescr_GetStatusFlags(cd);
        if (fl==GWEN_SSL_CERT_FLAGS_OK) {
          if (GWEN_Gui_GetFlags(gui) & GWEN_GUI_FLAGS_ACCEPTVALIDCERTS) {
            DBG_NOTICE(AQBANKING_LOGDOMAIN, "Automatically accepting valid new certificate [%s]", hash);
            GWEN_Buffer_free(hbuf);
            AB_Banking_UnlockSharedConfig(xgui->banking, "certs");
            GWEN_DB_Group_free(dbCerts);
            return 0;
          }
          else {
	    DBG_NOTICE(AQBANKING_LOGDOMAIN, "Automatically rejecting certificate [%s] (noninteractive)", hash);
	    GWEN_Buffer_free(hbuf);
	    AB_Banking_UnlockSharedConfig(xgui->banking, "certs");
            GWEN_DB_Group_free(dbCerts);
            return GWEN_ERROR_USER_ABORTED;
          }
        } /* if cert is valid */
        else {
          if (GWEN_Gui_GetFlags(gui) & GWEN_GUI_FLAGS_REJECTINVALIDCERTS) {
            DBG_NOTICE(AQBANKING_LOGDOMAIN, "Automatically rejecting invalid certificate [%s] (noninteractive)", hash);
            GWEN_Buffer_free(hbuf);
            AB_Banking_UnlockSharedConfig(xgui->banking, "certs");
            GWEN_DB_Group_free(dbCerts);
            return GWEN_ERROR_USER_ABORTED;
          }
        }
      } /* if non-interactive */

      if (xgui->checkCertFn) {
        result=xgui->checkCertFn(gui, cd, sio, guiid);
        if (result==0) {
          GWEN_DB_SetIntValue(dbCerts, GWEN_DB_FLAGS_OVERWRITE_VARS, GWEN_Buffer_GetStart(hbuf), result);
        }
      }
    }

    /* write new certs */
    DBG_DEBUG(AQBANKING_LOGDOMAIN, "Saving certs");
    rv=AB_Banking_SaveSharedConfig(xgui->banking, "certs", dbCerts);
    if (rv<0) {
      DBG_WARN(AQBANKING_LOGDOMAIN, "Could not write certs db (%d)", rv);
    }

    /* unlock certs */
    DBG_DEBUG(AQBANKING_LOGDOMAIN, "Unlocking certs");
    rv=AB_Banking_UnlockSharedConfig(xgui->banking, "certs");
    if (rv<0) {
      DBG_NOTICE(AQBANKING_LOGDOMAIN, "Could not unlock certs db (%d)", rv);
    }
    GWEN_DB_Group_free(dbCerts);
  }

  GWEN_Buffer_free(hbuf);

  DBG_DEBUG(AQBANKING_LOGDOMAIN, "Returning %d", result);

  return result;
}



int GWENHYWFAR_CB _readDialogPrefs(GWEN_GUI *gui, const char *groupName, const char *altName, GWEN_DB_NODE **pDb)
{
  AB_GUI *xgui;

  DBG_INFO(AQBANKING_LOGDOMAIN, "Reading dialog preferences for \"%s\"", groupName);

  assert(gui);
  xgui=GWEN_INHERIT_GETDATA(GWEN_GUI, AB_GUI, gui);
  assert(xgui);

  if (groupName && *groupName) {
    int rv;
    const char *s;
    GWEN_DB_NODE *db;
    GWEN_BUFFER *nbuf;

    nbuf=GWEN_Buffer_new(0, 64, 0, 1);
    s=GWEN_Gui_GetName();
    if (s && *s) {
      GWEN_Buffer_AppendString(nbuf, s);
      GWEN_Buffer_AppendString(nbuf, "_");
    }
    GWEN_Buffer_AppendString(nbuf, groupName);

    rv=AB_Banking_LoadSharedConfig(xgui->banking, GWEN_Buffer_GetStart(nbuf), &db);
    if (rv<0) {
      DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
      GWEN_Buffer_free(nbuf);
      return rv;
    }
    *pDb=db;
    GWEN_Buffer_free(nbuf);
    return 0;
  }
  else {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "No groupName");
    return GWEN_ERROR_NO_DATA;
  }
}



int GWENHYWFAR_CB _writeDialogPrefs(GWEN_GUI *gui, const char *groupName, GWEN_DB_NODE *db)
{
  AB_GUI *xgui;

  DBG_INFO(AQBANKING_LOGDOMAIN, "Writing dialog preferences for \"%s\"", groupName);

  assert(gui);
  xgui=GWEN_INHERIT_GETDATA(GWEN_GUI, AB_GUI, gui);
  assert(xgui);

  if (groupName && *groupName && db) {
    int rv;
    const char *s;
    GWEN_BUFFER *nbuf;

    nbuf=GWEN_Buffer_new(0, 64, 0, 1);
    s=GWEN_Gui_GetName();
    if (s && *s) {
      GWEN_Buffer_AppendString(nbuf, s);
      GWEN_Buffer_AppendString(nbuf, "_");
    }
    GWEN_Buffer_AppendString(nbuf, groupName);

    /* lock configuration */
    rv=AB_Banking_LockSharedConfig(xgui->banking, GWEN_Buffer_GetStart(nbuf));
    if (rv==0) {
      /* save configuration */
      rv=AB_Banking_SaveSharedConfig(xgui->banking, GWEN_Buffer_GetStart(nbuf), db);
      if (rv<0) {
	DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
      }

      /* unlock configuration */
      rv=AB_Banking_UnlockSharedConfig(xgui->banking, GWEN_Buffer_GetStart(nbuf));
      if (rv<0) {
        DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
      }
    }
    GWEN_Buffer_free(nbuf);
  }

  return 0;
}



#ifdef ENABLE_GUI_CALLBACK_FOR_OPTICAL_TAN
static int _isSafeOpticalMimeType(const char *s)
{
  size_t len=0;
  size_t slashCount=0;
  size_t partLen=0;

  if (s==NULL || *s=='\0')
    return 0;
  while (*s) {
    unsigned char c=(unsigned char)*s;

    len++;
    if (len>128)
      return 0;
    if (c=='/') {
      if (partLen==0 || slashCount>0)
        return 0;
      slashCount++;
      partLen=0;
    }
    else if (isalnum(c) || c=='.' || c=='+' || c=='-') {
      if (partLen==0 && c=='-')
        return 0;
      partLen++;
    }
    else {
      return 0;
    }
    s++;
  }
  return (slashCount==1 && partLen>0)?1:0;
}



#ifdef OS_WIN32
static char *_quoteWin32Arg(const char *s)
{
  size_t len=2;
  const char *p;
  char *out;
  char *dst;
  size_t bsCount=0;

  if (s==NULL)
    return NULL;
  for (p=s; *p; p++) {
    if (*p=='\r' || *p=='\n')
      return NULL;
    if (*p=='\\') {
      bsCount++;
      len++;
    }
    else if (*p=='"') {
      len+=bsCount+2;
      bsCount=0;
    }
    else {
      bsCount=0;
      len++;
    }
  }
  len+=bsCount;

  out=(char *)malloc(len+1);
  if (out==NULL)
    return NULL;
  dst=out;
  *dst++='"';
  bsCount=0;
  for (p=s; *p; p++) {
    if (*p=='\\') {
      bsCount++;
      *dst++='\\';
    }
    else if (*p=='"') {
      while (bsCount>0) {
        *dst++='\\';
        bsCount--;
      }
      *dst++='\\';
      *dst++='"';
    }
    else {
      bsCount=0;
      *dst++=*p;
    }
  }
  while (bsCount>0) {
    *dst++='\\';
    bsCount--;
  }
  *dst++='"';
  *dst='\0';
  return out;
}
#endif



static int _runOpticalTanTool(const char *tool, const char *mimeType, const char *challenge)
{
  if (tool==NULL || *tool=='\0' || mimeType==NULL || challenge==NULL)
    return -1;
#ifdef OS_WIN32
  {
    char *q0;
    char *q1;
    char *q2;
    const char *argv[4];
    int rv;

    q0=_quoteWin32Arg(tool);
    q1=_quoteWin32Arg(mimeType);
    q2=_quoteWin32Arg(challenge);
    if (q0==NULL || q1==NULL || q2==NULL) {
      free(q0);
      free(q1);
      free(q2);
      return -1;
    }
    argv[0]=q0;
    argv[1]=q1;
    argv[2]=q2;
    argv[3]=NULL;
    rv=(int)_spawnvp(_P_WAIT, tool, argv);
    free(q0);
    free(q1);
    free(q2);
    return rv;
  }
#else
  {
    pid_t pid;
    int status=0;

    pid=fork();
    if (pid<0) {
      DBG_ERROR(AQBANKING_LOGDOMAIN, "fork() failed for optical TAN tool (%s)", strerror(errno));
      return -1;
    }
    if (pid==0) {
      char *argv[4];

      argv[0]=strdup(tool);
      argv[1]=strdup(mimeType);
      argv[2]=strdup(challenge);
      argv[3]=NULL;
      if (argv[0] && argv[1] && argv[2])
        execvp(argv[0], argv);
      _exit(127);
    }
    while (waitpid(pid, &status, 0)<0) {
      if (errno!=EINTR) {
        DBG_ERROR(AQBANKING_LOGDOMAIN, "waitpid() failed for optical TAN tool (%s)", strerror(errno));
        return -1;
      }
    }
    if (WIFEXITED(status))
      return WEXITSTATUS(status);
    return -1;
  }
#endif
}



int GWENHYWFAR_CB _getPasswordCli(GWEN_GUI *gui,
				  uint32_t flags,
				  const char *token,
				  const char *title,
				  const char *text,
				  char *buffer,
				  int minLen,
				  int maxLen,
				  GWEN_GUI_PASSWORD_METHOD methodId,
				  GWEN_DB_NODE *methodParams,
				  uint32_t guiid)
{
  const char *challenge;
  char imageFile [MAX_PATH];
  int ret;
  AB_GUI *xgui;

  assert(gui);
  xgui=GWEN_INHERIT_GETDATA(GWEN_GUI, AB_GUI, gui);
  assert(xgui);

  challenge=NULL;
  imageFile[0]='\0';
  if ((NULL!=xgui->opticalTanTool) &&
      (0!=(flags & GWEN_GUI_INPUT_FLAGS_TAN)) &&
      (GWEN_Gui_PasswordMethod_OpticalHHD==methodId)) {
    int tanMethod;
    const char *mimeType;
    const char *imageData;
    uint32_t imageSize;

    tanMethod=GWEN_DB_GetIntValue(methodParams, "tanMethodId", 0, AB_BANKING_TANMETHOD_TEXT);
    switch(tanMethod) {
    case AB_BANKING_TANMETHOD_CHIPTAN_OPTIC:
      mimeType="text/x-flickercode";
      challenge=GWEN_DB_GetCharValue(methodParams, "challenge", 0, NULL);
      if ((NULL==challenge) || ('\0'==challenge [0])) {
	DBG_WARN(AQBANKING_LOGDOMAIN, "no flicker code found");
	challenge=NULL;
      }
      break;

    case AB_BANKING_TANMETHOD_CHIPTAN_QR:
    case AB_BANKING_TANMETHOD_PHOTOTAN:
      mimeType =GWEN_DB_GetCharValue(methodParams, "mimeType",  0, NULL);
      imageData=GWEN_DB_GetBinValue(methodParams, "imageData", 0, NULL, 0, &imageSize);
      if ((NULL == mimeType) || (NULL == imageData) || (0 == imageSize)) {
        DBG_WARN(AQBANKING_LOGDOMAIN, "no optical challenge found");
      }
      else if (!_isSafeOpticalMimeType(mimeType)) {
        DBG_ERROR(AQBANKING_LOGDOMAIN, "Rejected unsafe optical TAN MIME type");
        mimeType=NULL;
      }
      else {
#ifndef OS_WIN32
	int fd;
#endif
	FILE *fp=NULL;

        if (GWEN_Directory_GetTmpDirectory(imageFile, sizeof(imageFile) - 14)<0) {
          DBG_ERROR(AQBANKING_LOGDOMAIN, "Could not determine temporary directory");
        }
        else if (strlen(imageFile) + 14 >= sizeof(imageFile)) {
          DBG_ERROR(AQBANKING_LOGDOMAIN, "Temporary directory path too long");
        }
        else {
#ifdef OS_WIN32
          strncat(imageFile, "\\image.XXXXXX", 14);
          if (mktemp(imageFile)!=NULL)
            fp=fopen(imageFile, "wb");
#else
          strncat(imageFile, "/image.XXXXXX", 14);
          fd = mkstemp(imageFile);
          if (0>fd)
            fp=NULL;
          else {
            fp=fdopen(fd, "wb");
            if (NULL==fp) {
              close(fd);
              remove(imageFile);
            }
          }
#endif
          if (NULL==fp) {
            DBG_ERROR(AQBANKING_LOGDOMAIN, "can't open %s", imageFile);
          }
          else {
            if (imageSize != fwrite(imageData, 1, imageSize, fp)) {
              DBG_ERROR(AQBANKING_LOGDOMAIN, "can't write %s", imageFile);
              fclose(fp);
              remove(imageFile);
            }
            else {
              fclose(fp);
              challenge=imageFile;
            }
          }
        }
      }
      break;

    default:
      mimeType=NULL;
      challenge=NULL;
      break;
    }

    if ((NULL!=mimeType) && (NULL!=challenge)) {
      if (!_isSafeOpticalMimeType(mimeType)) {
        DBG_ERROR(AQBANKING_LOGDOMAIN, "Rejected unsafe optical TAN MIME type");
      }
      else {
        ret=_runOpticalTanTool(xgui->opticalTanTool, mimeType, challenge);
        if (0!=ret) {
          DBG_ERROR(AQBANKING_LOGDOMAIN, "optical TAN tool (%s) returned %d", xgui->opticalTanTool, ret);
        }
      }
    }
  }

  ret=xgui->getPasswordFn(gui, flags, token, title, text, buffer, minLen, maxLen, methodId, methodParams, guiid);
  if (challenge==imageFile)
    remove(imageFile);
  return ret;
}
#endif




