/***************************************************************************
 begin       : Mon Mar 01 2004
 copyright   : (C) 2018 by Martin Preuss
 email       : martin@libchipcard.de

 ***************************************************************************
 * This file is part of the project "AqBanking".                           *
 * Please see toplevel file COPYING of that project for license details.   *
 ***************************************************************************/

/* This file is included by banking.c */

#include "aqbanking/backendsupport/swiftdescr.h"


#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_CSV
# include "src/libs/plugins/imexporters/csv/csv.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_ERI2
# include "src/libs/plugins/imexporters/eri2/eri2.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_OFX
# include "src/libs/plugins/imexporters/ofx/ofx.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_OPENHBCI1
# include "src/libs/plugins/imexporters/openhbci1/openhbci1.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_SWIFT
# include "src/libs/plugins/imexporters/swift/swift.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_XMLDB
# include "src/libs/plugins/imexporters/xmldb/xmldb.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_YELLOWNET
# include "src/libs/plugins/imexporters/yellownet/yellownet.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_SEPA
# include "src/libs/plugins/imexporters/sepa/sepa.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_CTXFILE
# include "src/libs/plugins/imexporters/ctxfile/ctxfile.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_Q43
# include "src/libs/plugins/imexporters/q43/q43.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_CAMT
# include "src/libs/plugins/imexporters/camt/camt.h"
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_XML
# include "src/libs/plugins/imexporters/xml/xml.h"
#endif



static int _readGlobalProfilesForImExporterFromFolder(AB_BANKING *ab, const char *name, const char *path, GWEN_DB_NODE *dbRoot);
static int _readUserProfilesForImExporter(AB_BANKING *ab, const char *name, GWEN_DB_NODE *dbRoot);
static int _readImExporterProfiles(AB_BANKING *ab, const char *path, GWEN_DB_NODE *dbRoot, int isGlobal);
static int _readAndAddProfileFile(const char *fname, GWEN_DB_NODE *dbRoot, int isGlobal);
static GWEN_DB_NODE *_getProfileFromFileOrSystem(AB_BANKING *ab,
                                                 const char *importerName,
                                                 const char *profileName,
                                                 const char *profileFile);



AB_IMEXPORTER *AB_Banking__CreateImExporterPlugin(AB_BANKING *ab, const char *modname)
{
  if (modname && *modname) {
#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_CSV
    if (strcasecmp(modname, "csv")==0)
      return AB_ImExporterCSV_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_ERI2
    if (strcasecmp(modname, "eri2")==0)
      return AB_ImExporterERI2_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_OFX
    if (strcasecmp(modname, "ofx")==0)
      return AB_ImExporterOFX_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_OPENHBCI1
    if (strcasecmp(modname, "ofx")==0)
      return AB_ImExporterOpenHBCI1_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_SWIFT
    if (strcasecmp(modname, "swift")==0)
      return AB_ImExporterSWIFT_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_XMLDB
    if (strcasecmp(modname, "xmldb")==0)
      return AB_ImExporterXMLDB_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_YELLOWNET
    if (strcasecmp(modname, "yellownet")==0)
      return AB_ImExporterYellowNet_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_SEPA
    if (strcasecmp(modname, "sepa")==0)
      return AB_ImExporterSEPA_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_CTXFILE
    if (strcasecmp(modname, "ctxfile")==0)
      return AB_ImExporterCtxFile_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_Q43
    if (strcasecmp(modname, "q43")==0)
      return AB_ImExporterQ43_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_CAMT
    if (strcasecmp(modname, "camt")==0)
      return AB_ImExporterCAMT_new(ab);
#endif

#ifdef AQBANKING_WITH_PLUGIN_IMEXPORTER_XML
    if (strcasecmp(modname, "xml")==0)
      return AB_ImExporterXML_new(ab);
#endif

    DBG_ERROR(AQBANKING_LOGDOMAIN, "Plugin [%s] not compiled-in", modname);
  }

  return NULL;
}



AB_IMEXPORTER *AB_Banking_FindImExporter(AB_BANKING *ab, const char *name)
{
  AB_IMEXPORTER *ie;

  assert(ab);
  assert(name);
  ie=AB_ImExporter_List_First(ab_imexporters);
  while (ie) {
    if (strcasecmp(AB_ImExporter_GetName(ie), name)==0)
      break;
    ie=AB_ImExporter_List_Next(ie);
  } /* while */

  return ie;
}



AB_IMEXPORTER *AB_Banking_GetImExporter(AB_BANKING *ab, const char *name)
{
  AB_IMEXPORTER *ie;

  assert(ab);
  assert(name);

  ie=AB_Banking_FindImExporter(ab, name);
  if (ie)
    return ie;
  ie=AB_Banking__CreateImExporterPlugin(ab, name);
  if (ie)
    AB_ImExporter_List_Add(ie, ab_imexporters);

  return ie;
}



void AB_Banking_FillGapsInTransaction(AB_BANKING *ab, AB_ACCOUNT *a, AB_TRANSACTION *t)
{
  assert(t);

  if (a) {
    const char *s;

    /* local account */
    s=AB_Account_GetCountry(a);
    if (!s || !*s)
      s="de";
    AB_Transaction_SetLocalCountry(t, s);
    AB_Transaction_SetRemoteCountry(t, s);

    s=AB_Account_GetBankCode(a);
    if (s && *s)
      AB_Transaction_SetLocalBankCode(t, s);

    s=AB_Account_GetAccountNumber(a);
    if (s && *s)
      AB_Transaction_SetLocalAccountNumber(t, s);

    s=AB_Account_GetOwnerName(a);
    if (s && *s)
      AB_Transaction_SetLocalName(t, s);

    s=AB_Account_GetBic(a);
    if (s && *s)
      AB_Transaction_SetLocalBic(t, s);

    s=AB_Account_GetIban(a);
    if (s && *s)
      AB_Transaction_SetLocalIban(t, s);
  }
}



int AB_Banking_GetEditImExporterProfileDialog(AB_BANKING *ab,
                                              const char *imExporterName,
                                              GWEN_DB_NODE *dbProfile,
                                              const char *testFileName,
                                              GWEN_DIALOG **pDlg)
{
  AB_IMEXPORTER *ie;
  int rv;

  ie=AB_Banking_GetImExporter(ab, imExporterName);
  if (ie==NULL) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here");
    return GWEN_ERROR_NO_DATA;
  }

  if (AB_ImExporter_GetFlags(ie) & AB_IMEXPORTER_FLAGS_GETPROFILEEDITOR_SUPPORTED) {
    GWEN_DIALOG *dlg=NULL;

    rv=AB_ImExporter_GetEditProfileDialog(ie, dbProfile, testFileName, &dlg);
    if (rv<0) {
      DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
      return rv;
    }

    *pDlg=dlg;
    return 0;
  }
  else {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "EditProfileDialog not supported by imExporter \"%s\"", imExporterName);
    return GWEN_ERROR_NOT_SUPPORTED;
  }
}



int AB_Banking_Import(AB_BANKING *ab,
                      const char *importerName,
                      AB_IMEXPORTER_CONTEXT *ctx,
                      GWEN_SYNCIO *sio,
                      GWEN_DB_NODE *dbProfile)
{
  AB_IMEXPORTER *ie;
  int rv;

  ie=AB_Banking_GetImExporter(ab, importerName);
  if (ie==NULL) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_ImExporter_Import(ie, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    return rv;
  }

  return 0;
}



int AB_Banking_Export(AB_BANKING *ab,
                      const char *exporterName,
                      AB_IMEXPORTER_CONTEXT *ctx,
                      GWEN_SYNCIO *sio,
                      GWEN_DB_NODE *dbProfile)
{
  AB_IMEXPORTER *ie;
  int rv;

  ie=AB_Banking_GetImExporter(ab, exporterName);
  if (ie==NULL) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_ImExporter_Export(ie, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    return rv;
  }

  return 0;
}



int AB_Banking_ImportLoadProfile(AB_BANKING *ab,
                                 const char *importerName,
                                 AB_IMEXPORTER_CONTEXT *ctx,
                                 GWEN_SYNCIO *sio,
                                 const char *profileName,
                                 const char *profileFile)
{
  GWEN_DB_NODE *dbProfile;
  int rv;

  dbProfile=_getProfileFromFileOrSystem(ab, importerName, profileName, profileFile);
  if (dbProfile==NULL) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Profile [%s] not found", profileName?profileName:"(null)");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_Banking_Import(ab, importerName, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbProfile);
    return rv;
  }
  GWEN_DB_Group_free(dbProfile);

  return 0;
}



int AB_Banking_ExportLoadProfile(AB_BANKING *ab,
                                 const char *exporterName,
                                 AB_IMEXPORTER_CONTEXT *ctx,
                                 GWEN_SYNCIO *sio,
                                 const char *profileName,
                                 const char *profileFile)
{
  GWEN_DB_NODE *dbProfile;
  int rv;

  dbProfile=_getProfileFromFileOrSystem(ab, exporterName, profileName, profileFile);
  if (dbProfile==NULL) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Profile [%s] not found", profileName?profileName:"(null)");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_Banking_Export(ab, exporterName, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbProfile);
    return rv;
  }
  GWEN_DB_Group_free(dbProfile);

  return 0;
}




int AB_Banking_ImportFromFile(AB_BANKING *ab,
                              const char *importerName,
                              AB_IMEXPORTER_CONTEXT *ctx,
                              const char *inputFileName,
                              GWEN_DB_NODE *dbProfile)
{
  GWEN_SYNCIO *sio;
  int rv;

  if (inputFileName) {
    sio=GWEN_SyncIo_File_new(inputFileName, GWEN_SyncIo_File_CreationMode_OpenExisting);
    GWEN_SyncIo_AddFlags(sio, GWEN_SYNCIO_FILE_FLAGS_READ);
    rv=GWEN_SyncIo_Connect(sio);
    if (rv<0) {
      DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
      GWEN_SyncIo_free(sio);
      return rv;
    }
  }
  else {
    sio=GWEN_SyncIo_File_fromStdin();
    GWEN_SyncIo_AddFlags(sio, GWEN_SYNCIO_FLAGS_DONTCLOSE);
  }

  rv=AB_Banking_Import(ab, importerName, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_Disconnect(sio);
    GWEN_SyncIo_free(sio);
    return rv;
  }

  GWEN_SyncIo_Disconnect(sio);
  GWEN_SyncIo_free(sio);

  return 0;
}



int AB_Banking_ExportToFile(AB_BANKING *ab,
                            const char *exporterName,
                            AB_IMEXPORTER_CONTEXT *ctx,
                            const char *outputFileName,
                            GWEN_DB_NODE *dbProfile)
{
  GWEN_SYNCIO *sio;
  int rv;

  if (outputFileName) {
    sio=GWEN_SyncIo_File_new(outputFileName, GWEN_SyncIo_File_CreationMode_CreateAlways);
    GWEN_SyncIo_AddFlags(sio,
                         GWEN_SYNCIO_FILE_FLAGS_READ |
                         GWEN_SYNCIO_FILE_FLAGS_WRITE |
                         GWEN_SYNCIO_FILE_FLAGS_UREAD |
                         GWEN_SYNCIO_FILE_FLAGS_UWRITE);
    rv=GWEN_SyncIo_Connect(sio);
    if (rv<0) {
      DBG_WARN(AQBANKING_LOGDOMAIN, "Failed to Connect() syncio (%d)", rv);
      GWEN_SyncIo_free(sio);
      return rv;
    }
  }
  else {
    sio=GWEN_SyncIo_File_fromStdout();
    GWEN_SyncIo_AddFlags(sio, GWEN_SYNCIO_FLAGS_DONTCLOSE);
  }

  rv=AB_Banking_Export(ab, exporterName, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_WARN(AQBANKING_LOGDOMAIN, "Failed to export (%d)", rv);
    GWEN_SyncIo_Disconnect(sio);
    GWEN_SyncIo_free(sio);
    return rv;
  }

  rv=GWEN_SyncIo_Disconnect(sio);
  if (rv<0) {
    DBG_WARN(AQBANKING_LOGDOMAIN, "Failed to Disconnect() syncio (%d)", rv);
    GWEN_SyncIo_free(sio);
    return rv;
  }
  GWEN_SyncIo_free(sio);

  return 0;
}



int AB_Banking_ImportFromFileLoadProfile(AB_BANKING *ab,
                                         const char *importerName,
                                         AB_IMEXPORTER_CONTEXT *ctx,
                                         const char *profileName,
                                         const char *profileFile,
                                         const char *inputFileName)
{
  GWEN_DB_NODE *dbProfile;
  int rv;

  dbProfile=_getProfileFromFileOrSystem(ab, importerName, profileName, profileFile);
  if (dbProfile==NULL) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Profile [%s] not found", profileName?profileName:"(null)");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_Banking_ImportFromFile(ab, importerName, ctx, inputFileName, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbProfile);
    return rv;
  }
  GWEN_DB_Group_free(dbProfile);

  return 0;
}



int AB_Banking_ExportToFileLoadProfile(AB_BANKING *ab,
                                       const char *exporterName,
                                       AB_IMEXPORTER_CONTEXT *ctx,
                                       const char *outputFileName,
                                       const char *profileName,
                                       const char *profileFile)
{
  GWEN_DB_NODE *dbProfile;
  int rv;

  dbProfile=_getProfileFromFileOrSystem(ab, exporterName, profileName, profileFile);
  if (dbProfile==NULL) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Profile [%s] not found", profileName?profileName:"(null)");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_Banking_ExportToFile(ab, exporterName, ctx, outputFileName, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbProfile);
    return rv;
  }
  GWEN_DB_Group_free(dbProfile);

  return 0;
}



int AB_Banking_ImportFromBuffer(AB_BANKING *ab,
                                const char *importerName,
                                AB_IMEXPORTER_CONTEXT *ctx,
                                const uint8_t *dataPtr,
                                uint32_t dataLen,
                                GWEN_DB_NODE *dbProfile)
{
  GWEN_BUFFER *buf;
  GWEN_SYNCIO *sio;
  int rv;

  buf=GWEN_Buffer_new((char *) dataPtr, dataLen, dataLen, 0);
  GWEN_Buffer_SetMode(buf, GWEN_BUFFER_MODE_READONLY);

  sio=GWEN_SyncIo_Memory_new(buf, 0);

  rv=AB_Banking_Import(ab, importerName, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_free(sio);
    GWEN_Buffer_free(buf);
    return rv;
  }

  GWEN_SyncIo_free(sio);
  GWEN_Buffer_free(buf);

  return 0;
}



int AB_Banking_ExportToBuffer(AB_BANKING *ab,
                              const char *exporterName,
                              AB_IMEXPORTER_CONTEXT *ctx,
                              GWEN_BUFFER *outputBuffer,
                              GWEN_DB_NODE *dbProfile)
{
  int rv;
  GWEN_SYNCIO *sio;

  sio=GWEN_SyncIo_Memory_new(outputBuffer, 0);
  rv=AB_Banking_Export(ab, exporterName, ctx, sio, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_SyncIo_free(sio);
    return rv;
  }
  GWEN_SyncIo_free(sio);

  return 0;
}



int AB_Banking_ImportFromBufferLoadProfile(AB_BANKING *ab,
                                           const char *importerName,
                                           AB_IMEXPORTER_CONTEXT *ctx,
                                           const char *profileName,
                                           const char *profileFile,
                                           const uint8_t *dataPtr,
                                           uint32_t dataLen)
{
  GWEN_DB_NODE *dbProfile;
  int rv;

  dbProfile=_getProfileFromFileOrSystem(ab, importerName, profileName, profileFile);
  if (dbProfile==NULL) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Profile [%s] not found", profileName?profileName:"(null)");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_Banking_ImportFromBuffer(ab, importerName, ctx, dataPtr, dataLen, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbProfile);
    return rv;
  }
  GWEN_DB_Group_free(dbProfile);

  return 0;
}



int AB_Banking_ExportToBufferLoadProfile(AB_BANKING *ab,
                                         const char *exporterName,
                                         AB_IMEXPORTER_CONTEXT *ctx,
                                         GWEN_BUFFER *outputBuffer,
                                         const char *profileName,
                                         const char *profileFile)
{
  GWEN_DB_NODE *dbProfile;
  int rv;

  dbProfile=_getProfileFromFileOrSystem(ab, exporterName, profileName, profileFile);
  if (dbProfile==NULL) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Profile [%s] not found", profileName?profileName:"(null)");
    return GWEN_ERROR_NO_DATA;
  }

  rv=AB_Banking_ExportToBuffer(ab, exporterName, ctx, outputBuffer, dbProfile);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbProfile);
    return rv;
  }
  GWEN_DB_Group_free(dbProfile);

  return 0;
}



GWEN_PLUGIN_DESCRIPTION_LIST2 *AB_Banking_GetImExporterDescrs(AB_BANKING *ab)
{
  assert(ab);
  if (ab_pluginManagerImExporter) {
    GWEN_PLUGIN_DESCRIPTION_LIST2 *l;

    l=GWEN_PluginManager_GetPluginDescrs(ab_pluginManagerImExporter);
    return l;
  }
  else {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "No plugin manager for imexporters");
    return NULL;
  }
}



int _readGlobalProfilesForImExporterFromFolder(AB_BANKING *ab, const char *name, const char *path, GWEN_DB_NODE *dbRoot)
{
  GWEN_BUFFER *buf;
  int rv;

  buf=GWEN_Buffer_new(0, 256, 0, 1);
  GWEN_Buffer_AppendString(buf, path);
  GWEN_Buffer_AppendString(buf, DIRSEP "aqbanking" DIRSEP AB_IMEXPORTER_FOLDER DIRSEP);
  rv=GWEN_Text_EscapeToBufferTolerant(name, buf);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Bad name for importer/exporter (%d)", rv);
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_AppendString(buf, DIRSEP "profiles");
  rv=_readImExporterProfiles(ab, GWEN_Buffer_GetStart(buf), dbRoot, 1);
  if (rv && rv!=GWEN_ERROR_NOT_FOUND) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Error reading profiles for \"%s\" from \"%s\" (%d)", name, path, rv);
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_free(buf);
  return rv;
}



int _readUserProfilesForImExporter(AB_BANKING *ab, const char *name, GWEN_DB_NODE *dbRoot)
{
  GWEN_BUFFER *buf;
  int rv;

  buf=GWEN_Buffer_new(0, 256, 0, 1);
  rv=AB_Banking_GetUserDataDir(ab, buf);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Could not get user data dir (%d)", rv);
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_AppendString(buf, DIRSEP AB_IMEXPORTER_FOLDER DIRSEP);
  rv=GWEN_Text_EscapeToBufferTolerant(name, buf);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Bad name for importer/exporter (%d)", rv);
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_AppendString(buf, DIRSEP "profiles");

  rv=_readImExporterProfiles(ab, GWEN_Buffer_GetStart(buf), dbRoot, 0);
  if (rv && rv!=GWEN_ERROR_NOT_FOUND) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Error reading users profiles");
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_free(buf);
  return rv;
}



int _readImExporterProfiles(AB_BANKING *ab, const char *path, GWEN_DB_NODE *dbRoot, int isGlobal)
{
  GWEN_STRINGLIST *slFiles;
  int rv;

  slFiles=GWEN_StringList_new();
  rv=GWEN_Directory_GetMatchingFilesRecursively(path, slFiles, "*.conf");
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_StringList_free(slFiles);
    return rv;
  }
  if (GWEN_StringList_Count(slFiles)<1) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "No profiles found in \"%s\"", path);
    GWEN_StringList_free(slFiles);
    return GWEN_ERROR_NOT_FOUND;
  }
  else {
    GWEN_STRINGLISTENTRY *se;

    se=GWEN_StringList_FirstEntry(slFiles);
    while (se) {
      const char *t;

      t=GWEN_StringListEntry_Data(se);
      if (t) {
        rv=_readAndAddProfileFile(t, dbRoot, isGlobal);
        if (rv<0) {
          DBG_INFO(AQBANKING_LOGDOMAIN, "Error reading profile file \"%s\" (%d), ignoring.", t, rv);
        }
      }
      se=GWEN_StringListEntry_Next(se);
    }
    GWEN_StringList_free(slFiles);
    return 0;
  }
}



int _readAndAddProfileFile(const char *fname, GWEN_DB_NODE *dbRoot, int isGlobal)
{
  GWEN_DB_NODE *dbT;
  int rv;
  
  dbT=GWEN_DB_Group_new("profile");
  rv=GWEN_DB_ReadFile(dbT, fname, GWEN_DB_FLAGS_DEFAULT | GWEN_PATH_FLAGS_CREATE_GROUP);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Could not read file \"%s\" (%d)", fname, rv);
    GWEN_DB_Group_free(dbT);
    return rv;
  }
  else {
    const char *s;
  
    s=GWEN_DB_GetCharValue(dbT, "name", 0, 0);
    if (!s) {
      DBG_ERROR(AQBANKING_LOGDOMAIN, "Bad file \"%s\" (no profile name)", fname);
    }
    else {
      GWEN_DB_NODE *dbTarget;
      DBG_INFO(AQBANKING_LOGDOMAIN, "File \"%s\" contains profile \"%s\"", fname, s);
  
      dbTarget=GWEN_DB_GetGroup(dbRoot, GWEN_DB_FLAGS_OVERWRITE_GROUPS, s);
      assert(dbTarget);
      GWEN_DB_AddGroupChildren(dbTarget, dbT);
      GWEN_DB_SetIntValue(dbTarget, GWEN_DB_FLAGS_OVERWRITE_VARS, "isGlobal", isGlobal);
      GWEN_DB_SetCharValue(dbTarget, GWEN_DB_FLAGS_OVERWRITE_VARS, "fileName", fname);
    } /* if name */
  } /* if file successfully read */
  GWEN_DB_Group_free(dbT);
  return 0;
}



GWEN_DB_NODE *AB_Banking_GetImExporterProfiles(AB_BANKING *ab, const char *name)
{
  GWEN_DB_NODE *dbRoot;
  int rv;
  GWEN_STRINGLIST *sl;
  GWEN_STRINGLISTENTRY *sentry;

  dbRoot=GWEN_DB_Group_new("profiles");

  sl=AB_Banking_GetGlobalDataDirs();
  assert(sl);

  sentry=GWEN_StringList_FirstEntry(sl);
  assert(sentry);

  while (sentry) {
    const char *pkgdatadir;

    pkgdatadir=GWEN_StringListEntry_Data(sentry);
    assert(pkgdatadir);

    rv=_readGlobalProfilesForImExporterFromFolder(ab, name, pkgdatadir, dbRoot);
    if (rv<0 && rv!=GWEN_ERROR_NOT_FOUND) {
      DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
      GWEN_StringList_free(sl);
      GWEN_DB_Group_free(dbRoot);
      return 0;
    }
    sentry=GWEN_StringListEntry_Next(sentry);
  }
  GWEN_StringList_free(sl);

  rv=_readUserProfilesForImExporter(ab, name, dbRoot);
  if (rv<0 && rv!=GWEN_ERROR_NOT_FOUND) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_DB_Group_free(dbRoot);
    return 0;
  }

  return dbRoot;
}



static int _isSafeImExporterPathSegment(const char *s)
{
  const unsigned char *p;

  if (s==NULL || *s=='\0')
    return 0;
  if (strcmp(s, ".")==0 || strcmp(s, "..")==0)
    return 0;
  for (p=(const unsigned char *)s; *p; p++) {
    if (*p<0x20 || *p==0x7f || *p=='/' || *p=='\\' || *p==':')
      return 0;
    if (p[0]=='.' && p[1]=='.')
      return 0;
  }
  return 1;
}



int AB_Banking_SaveLocalImExporterProfile(AB_BANKING *ab,
                                          const char *imexporterName,
                                          GWEN_DB_NODE *dbProfile,
                                          const char *fname)
{
  GWEN_BUFFER *buf;
  int rv;

  if (ab==NULL || dbProfile==NULL)
    return GWEN_ERROR_INVALID;
  if (!_isSafeImExporterPathSegment(imexporterName)) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Refusing unsafe imexporter name");
    return GWEN_ERROR_INVALID;
  }
  if (fname && *fname && !_isSafeImExporterPathSegment(fname)) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Refusing unsafe profile filename");
    return GWEN_ERROR_INVALID;
  }

  buf=GWEN_Buffer_new(0, 256, 0, 1);

  /* get folder for local user profiles */
  rv=AB_Banking_GetUserDataDir(ab, buf);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "Could not get user data dir");
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_AppendString(buf, DIRSEP AB_IMEXPORTER_FOLDER DIRSEP);
  rv=GWEN_Text_EscapeToBufferTolerant(imexporterName, buf);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "Bad name for importer/exporter (%d)", rv);
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_AppendString(buf, DIRSEP "profiles");

  /* make sure the path exists */
  rv=GWEN_Directory_GetPath(GWEN_Buffer_GetStart(buf), GWEN_PATH_FLAGS_CHECKROOT);
  if (rv<0) {
    DBG_INFO(AQBANKING_LOGDOMAIN, "here (%d)", rv);
    GWEN_Buffer_free(buf);
    return rv;
  }

  GWEN_Buffer_AppendString(buf, DIRSEP);
  if (fname && *fname)
    GWEN_Buffer_AppendString(buf, fname);
  else {
    const char *s;

    s=GWEN_DB_GetCharValue(dbProfile, "name", 0, NULL);
    if (s && *s) {
      FILE *f;

      rv=GWEN_Text_EscapeToBufferTolerant(s, buf);
      if (rv<0) {
        DBG_ERROR(AQBANKING_LOGDOMAIN,
                  "Bad profile name (%d)", rv);
        GWEN_Buffer_free(buf);
        return rv;
      }
      GWEN_Buffer_AppendString(buf, ".conf");

      f=fopen(GWEN_Buffer_GetStart(buf), "r");
      if (f) {
        DBG_ERROR(AQBANKING_LOGDOMAIN, "There already is a profile of that name");
        GWEN_Buffer_free(buf);
        fclose(f);
        return GWEN_ERROR_INVALID;
      }
    }
    else {
      DBG_ERROR(AQBANKING_LOGDOMAIN,
                "Missing profile name");
      GWEN_Buffer_free(buf);
      return GWEN_ERROR_INVALID;
    }
  }

  rv=GWEN_DB_WriteFile(dbProfile,
                       GWEN_Buffer_GetStart(buf),
                       GWEN_DB_FLAGS_DEFAULT);
  if (rv<0) {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "Error writing users profile (%d)", rv);
    GWEN_Buffer_free(buf);
    return rv;
  }
  GWEN_Buffer_free(buf);

  return 0;
}



int AB_Banking_FindDataFileForImExporter(AB_BANKING *ab, const char *imExpName, const char *fileName,
                                         GWEN_BUFFER *fullPathBuffer)
{
  GWEN_BUFFER *buf;
  int rv;
  GWEN_STRINGLIST *sl;

  if (!_isSafeImExporterPathSegment(imExpName) || !_isSafeImExporterPathSegment(fileName)) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Refusing unsafe imexporter name or data filename");
    return GWEN_ERROR_INVALID;
  }

  buf=GWEN_Buffer_new(0, 256, 0, 1);
  GWEN_Buffer_AppendString(buf,
                           DIRSEP
                           "aqbanking"
                           DIRSEP
                           AB_IMEXPORTER_FOLDER
                           DIRSEP);
  GWEN_Buffer_AppendString(buf, imExpName);
  GWEN_Buffer_AppendString(buf, DIRSEP "data" DIRSEP);
  GWEN_Buffer_AppendString(buf, fileName);


  sl=AB_Banking_GetGlobalDataDirs();
  if (sl) {
    rv=GWEN_Directory_FindFileInPaths(sl, GWEN_Buffer_GetStart(buf), fullPathBuffer);
    GWEN_StringList_free(sl);
    if (rv==0) {
      GWEN_Buffer_free(buf);
      return rv;
    }
  }
  GWEN_Buffer_Reset(buf);

  /* try local storage */
  if (AB_Banking_GetUserDataDir(ab, buf)) {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "Could not get user data dir");
    GWEN_Buffer_free(buf);
    return GWEN_ERROR_NOT_FOUND;
  }
  GWEN_Buffer_AppendString(buf, DIRSEP AB_IMEXPORTER_FOLDER DIRSEP);
  GWEN_Buffer_AppendString(buf, fileName);

  rv=GWEN_Directory_GetPath(GWEN_Buffer_GetStart(buf), GWEN_PATH_FLAGS_PATHMUSTEXIST);
  if (rv==0) {
    GWEN_Buffer_AppendString(fullPathBuffer, GWEN_Buffer_GetStart(buf));
    GWEN_Buffer_free(buf);
    return 0;
  }

  GWEN_Buffer_free(buf);

  return GWEN_ERROR_NOT_FOUND;
}



GWEN_STRINGLIST *AB_Banking_ListDataFilesForImExporter(AB_BANKING *ab, const char *imExpName, const char *fileMask)
{
  GWEN_STRINGLIST *slGlobalDataDirs;

  if (!_isSafeImExporterPathSegment(imExpName)) {
    DBG_ERROR(AQBANKING_LOGDOMAIN, "Refusing unsafe imexporter name");
    return NULL;
  }

  slGlobalDataDirs=AB_Banking_GetGlobalDataDirs();
  if (slGlobalDataDirs) {
    int rv;
    GWEN_BUFFER *pathBuffer;
    GWEN_STRINGLIST *slMatchingFiles;
    GWEN_STRINGLISTENTRY *seGlobalDataDir;

    slMatchingFiles=GWEN_StringList_new();

    pathBuffer=GWEN_Buffer_new(0, 256, 0, 1);
    seGlobalDataDir=GWEN_StringList_FirstEntry(slGlobalDataDirs);
    while (seGlobalDataDir) {
      GWEN_Buffer_AppendString(pathBuffer, GWEN_StringListEntry_Data(seGlobalDataDir));
      GWEN_Buffer_AppendString(pathBuffer,
			       DIRSEP
			       "aqbanking"
			       DIRSEP
			       AB_IMEXPORTER_FOLDER
			       DIRSEP);
      GWEN_Buffer_AppendString(pathBuffer, imExpName);
      GWEN_Buffer_AppendString(pathBuffer, DIRSEP "data");

      rv=GWEN_Directory_GetMatchingFilesRecursively(GWEN_Buffer_GetStart(pathBuffer), slMatchingFiles, fileMask);
      if (rv<0) {
	DBG_INFO(AQBANKING_LOGDOMAIN,
		 "Error listing matching files in folder \"%s\", ignoring",
		 GWEN_Buffer_GetStart(pathBuffer));
      }
      GWEN_Buffer_Reset(pathBuffer);

      seGlobalDataDir=GWEN_StringListEntry_Next(seGlobalDataDir);
    } /* while(seGlobalDataDir) */
    GWEN_Buffer_free(pathBuffer);
    GWEN_StringList_free(slGlobalDataDirs);

    if (GWEN_StringList_Count(slMatchingFiles)<1) {
      DBG_INFO(AQBANKING_LOGDOMAIN, "No matching data files");
      GWEN_StringList_free(slMatchingFiles);
      return NULL;
    }

    return slMatchingFiles;
  }
  return NULL;
}



GWEN_DB_NODE *AB_Banking_GetImExporterProfile(AB_BANKING *ab,
                                              const char *imExporterName,
                                              const char *profileName)
{
  GWEN_DB_NODE *dbProfiles;

  dbProfiles=AB_Banking_GetImExporterProfiles(ab, imExporterName);
  if (dbProfiles) {
    GWEN_DB_NODE *dbProfile;

    dbProfile=GWEN_DB_GetFirstGroup(dbProfiles);
    while (dbProfile) {
      const char *name;

      name=GWEN_DB_GetCharValue(dbProfile, "name", 0, 0);
      if (name && profileName && strcasecmp(name, profileName)==0)
        break;
      dbProfile=GWEN_DB_GetNextGroup(dbProfile);
    }
    if (!dbProfile) {
      DBG_ERROR(AQBANKING_LOGDOMAIN,
                "Profile \"%s\" for exporter \"%s\" not found",
                profileName, imExporterName);
      GWEN_DB_Group_free(dbProfiles);
      return NULL;
    }

    GWEN_DB_UnlinkGroup(dbProfile);
    GWEN_DB_Group_free(dbProfiles);
    return dbProfile;
  }
  else {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "No profiles found for exporter \"%s\"",
              imExporterName);
    return NULL;
  }

  return NULL;
}



GWEN_DB_NODE *AB_Banking_FindMatchingSwiftImExporterProfile(AB_BANKING *ab,
                                                            const char *imExporterName,
                                                            const char *family,
                                                            int version1,
                                                            int version2,
                                                            int version3)
{
  GWEN_DB_NODE *dbProfiles;

  dbProfiles=AB_Banking_GetImExporterProfiles(ab, imExporterName);
  if (dbProfiles) {
    GWEN_DB_NODE *dbProfile;

    dbProfile=GWEN_DB_GetFirstGroup(dbProfiles);
    while (dbProfile) {
      const char *name;
      AB_SWIFT_DESCR *swiftDescr;

      name=GWEN_DB_GetCharValue(dbProfile, "name", 0, 0);
      if (!name || !*name) {
        dbProfile=GWEN_DB_GetNextGroup(dbProfile);
        continue;
      }

      swiftDescr=AB_SwiftDescr_FromString(name);
      if (swiftDescr) {
        if (AB_SwiftDescr_Matches(swiftDescr, family, version1, version2, version3)) {
          AB_SwiftDescr_free(swiftDescr);
          break;
        }
      }
      AB_SwiftDescr_free(swiftDescr);

      dbProfile=GWEN_DB_GetNextGroup(dbProfile);
    }
    if (!dbProfile) {
      DBG_ERROR(AQBANKING_LOGDOMAIN,
                "Profile \"%s.%03d.%03d.%02d\" for exporter \"%s\" not found",
                family, version1, version2, version3,
                imExporterName);
      GWEN_DB_Group_free(dbProfiles);
      return NULL;
    }

    GWEN_DB_UnlinkGroup(dbProfile);
    GWEN_DB_Group_free(dbProfiles);
    return dbProfile;
  }
  else {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "No profiles found for exporter \"%s\"",
              imExporterName);
    return NULL;
  }

  return NULL;
}



AB_SWIFT_DESCR_LIST *AB_Banking_GetSwiftDescriptorsForImExporter(AB_BANKING *ab, const char *imExporterName)
{
  GWEN_DB_NODE *dbProfiles;

  dbProfiles=AB_Banking_GetImExporterProfiles(ab, imExporterName);
  if (dbProfiles) {
    GWEN_DB_NODE *dbProfile;
    AB_SWIFT_DESCR_LIST *descrList;

    descrList=AB_SwiftDescr_List_new();
    dbProfile=GWEN_DB_GetFirstGroup(dbProfiles);
    while (dbProfile) {
      const char *name;
      AB_SWIFT_DESCR *descr;

      name=GWEN_DB_GetCharValue(dbProfile, "name", 0, 0);
      if (!name || !*name) {
        dbProfile=GWEN_DB_GetNextGroup(dbProfile);
        continue;
      }

      descr=AB_SwiftDescr_FromString(name);
      if (descr) {
        DBG_INFO(AQBANKING_LOGDOMAIN, "Adding matching profile [%s]", name);
        AB_SwiftDescr_SetAlias1(descr, name);
        AB_SwiftDescr_List_Add(descr, descrList);
      }

      dbProfile=GWEN_DB_GetNextGroup(dbProfile);
    }
    GWEN_DB_Group_free(dbProfiles);

    if (AB_SwiftDescr_List_GetCount(descrList)==0) {
      AB_SwiftDescr_List_free(descrList);
      return NULL;
    }

    return descrList;
  }
  else {
    DBG_ERROR(AQBANKING_LOGDOMAIN,
              "No profiles found for exporter \"%s\"",
              imExporterName);
    return NULL;
  }

  return NULL;
}



GWEN_DB_NODE *_getProfileFromFileOrSystem(AB_BANKING *ab,
                                          const char *importerName,
                                          const char *profileName,
                                          const char *profileFile)
{
  GWEN_DB_NODE *dbProfile=NULL;

  if (profileFile && *profileFile) {
    int rv;

    dbProfile=GWEN_DB_Group_new("profile");
    rv=GWEN_DB_ReadFile(dbProfile, profileFile, GWEN_DB_FLAGS_DEFAULT);
    if (rv<0) {
      DBG_INFO(GWEN_LOGDOMAIN, "here (%d)", rv);
      GWEN_DB_Group_free(dbProfile);
      return NULL;
    }
  }
  else if (profileName && *profileName) {
    dbProfile=AB_Banking_GetImExporterProfile(ab, importerName, profileName);
  }
  else {
    dbProfile=AB_Banking_GetImExporterProfile(ab, importerName, "default");
  }

  if (dbProfile==NULL) {
    DBG_ERROR(GWEN_LOGDOMAIN, "Unable to load profile for imexporter \"%s\" (file=%s, name=%s)",
              importerName,
              profileFile?profileFile:"-none-",
              profileName?profileName:"-none");
  }

  return dbProfile;
}

