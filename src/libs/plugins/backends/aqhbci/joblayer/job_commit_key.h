/***************************************************************************
    begin       : Mon Mar 01 2004
    copyright   : (C) 2020 by Martin Preuss
    email       : martin@libchipcard.de

 ***************************************************************************
 *          Please see toplevel file COPYING for license details           *
 ***************************************************************************/

#ifndef AH_JOB_COMMIT_KEY_H
#define AH_JOB_COMMIT_KEY_H

#include "aqhbci/joblayer/job_l.h"


void AH_Job_Commit_Key(AH_JOB *j, GWEN_DB_NODE *dbRd);
void AH_Job_Commit_KeyWithSecurity(AH_JOB *j, GWEN_DB_NODE *dbRd, GWEN_DB_NODE *dbSecurity);



#endif




