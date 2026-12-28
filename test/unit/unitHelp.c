//
// FILE            unitHelp.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <dirent.h>                              // opendir, readdir
#include <pthread.h>                             // pthread_mutex_lock
#include <stdarg.h>                              // va_list
#include <stdio.h>                               // snprintf, vsnprintf
#include <stdlib.h>                              // mkdtemp, atexit
#include <string.h>                              // strlen, strstr
#include <unistd.h>                              // unlink, rmdir

#include "corAlloc/corAlloc.h"                   // corAlloc
#include "corAlloc/corAllocBufferInit.h"         // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h"        // corAllocBufferReset
#include "corAlloc/corAllocStrdup.h"             // corAllocStrdup
#include "corJson/CorJson.h"                     // CorJson
#include "corJson/corJsonCreate.h"               // corJsonCreate
#include "corJson/corJsonParse.h"                // corJsonParse
#include "corJson/corJsonRender.h"               // corJsonRender
#include "corJson/corJsonRenderSize.h"           // corJsonRenderSize

#include "unitHelp.h"



const char* leftOutWhy = NULL;
int         leftOuts   = 0;



// -----------------------------------------------------------------------------
//
// testAlloc - freed when the test's process ends: valgrind and the sanitizer see corCep's leaks, not the test's
//
static CorAlloc alloc;
static bool     allocReady = false;

static void allocFree(void)
{
  corAllocBufferReset(&alloc, false);
}

CorAlloc* testAlloc(void)
{
  if (allocReady == false)
  {
    corAllocBufferInit(&alloc, NULL, 0, 64 * 1024, NULL, "unit test");
    allocReady = true;
    atexit(allocFree);
  }

  return &alloc;
}



// -----------------------------------------------------------------------------
//
// tree, text -
//
CorNode* tree(const char* json)
{
  CorJson j;

  corJsonCreate(&j, testAlloc());
  return corJsonParse(&j, corAllocStrdup(testAlloc(), json));
}

const char* text(CorNode* nodeP)
{
  CorJson j;

  if (nodeP == NULL)
    return NULL;

  corJsonCreate(&j, testAlloc());
  j.spacesPerIndent = 0;                         // on one line, without a space
  j.nlString        = "";
  j.stringBeforeColon = "";
  j.stringAfterColon  = "";
  char* out = corAlloc(testAlloc(), corJsonRenderSize(&j, nodeP) + 1);
  corJsonRender(&j, nodeP, out);
  return out;
}



// -----------------------------------------------------------------------------
//
// rulesOf -
//
static void leftOut(const char* id, const char* why, void* ctx)
{
  (void) id;
  (void) ctx;
  leftOutWhy = corAllocStrdup(testAlloc(), why);
  ++leftOuts;
}

CepRules* rulesOf(const char* json)
{
  leftOutWhy = NULL;
  leftOuts   = 0;
  return rulesParse(tree(json), 1767225600, leftOut, NULL);   // now: 2026-01-01T00:00:00Z
}



// -----------------------------------------------------------------------------
//
// logCatch, logHas, logClear -
//
static pthread_mutex_t logMutex = PTHREAD_MUTEX_INITIALIZER;
static char            logText[256 * 1024];
static int             logLen = 0;

static void logTake(const char* line)
{
  pthread_mutex_lock(&logMutex);
  int n = snprintf(&logText[logLen], sizeof(logText) - logLen, "%s\n", line);
  if (logLen + n < (int) sizeof(logText))
    logLen += n;
  pthread_mutex_unlock(&logMutex);
}

void logCatch(void)
{
  cepLogHook = logTake;
}

bool logHas(const char* s)
{
  pthread_mutex_lock(&logMutex);
  bool has = (strstr(logText, s) != NULL);
  pthread_mutex_unlock(&logMutex);
  return has;
}

void logClear(void)
{
  pthread_mutex_lock(&logMutex);
  logLen     = 0;
  logText[0] = 0;
  pthread_mutex_unlock(&logMutex);
}



// -----------------------------------------------------------------------------
//
// tmpPath -
//
static char tmpDir[64] = "";

static void tmpRemove(void)
{
  DIR* dP = opendir(tmpDir);

  if (dP != NULL)
  {
    for (struct dirent* eP = readdir(dP); eP != NULL; eP = readdir(dP))
    {
      char path[400];
      snprintf(path, sizeof(path), "%s/%s", tmpDir, eP->d_name);
      if ((strcmp(eP->d_name, ".") != 0) && (strcmp(eP->d_name, "..") != 0))
        unlink(path);
    }
    closedir(dP);
  }
  rmdir(tmpDir);
}

char* tmpPath(const char* name)
{
  if (tmpDir[0] == 0)
  {
    strcpy(tmpDir, "/tmp/corCepUnit.XXXXXX");
    if (mkdtemp(tmpDir) == NULL)
      abort();
    atexit(tmpRemove);
  }

  return format("%s/%s", tmpDir, name);
}



// -----------------------------------------------------------------------------
//
// repeat, format -
//
char* repeat(const char* s, int n)
{
  int   len = strlen(s);
  char* out = corAlloc(testAlloc(), len * n + 1);

  for (int ix = 0; ix < n; ix++)
    memcpy(&out[ix * len], s, len);
  out[len * n] = 0;

  return out;
}

char* format(const char* fmt, ...)
{
  va_list args;

  va_start(args, fmt);
  int n = vsnprintf(NULL, 0, fmt, args);
  va_end(args);

  char* out = corAlloc(testAlloc(), n + 1);
  va_start(args, fmt);
  vsnprintf(out, n + 1, fmt, args);
  va_end(args);

  return out;
}
