//
// FILE            corCepTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// corCep's main: what it does not start without
//
#include <string.h>                              // memset
#include <sys/wait.h>                            // waitpid
#include <unistd.h>                              // fork, alarm

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



extern int  corCepMain(int argC, char* argV[]);  // src/corCep.c's main (makefile)

static bool subsAnswer = true;

static bool broker(CorAlloc* aP, CorRestVerb verb, const char* path, const char* query, CorNode* bodyP, CepResponse* rP)
{
  (void) aP; (void) path; (void) query; (void) bodyP;
  memset(rP, 0, sizeof(*rP));
  strcpy(rP->error, "connection refused");
  rP->status = (subsAnswer == false) ? 0 : (verb == CorVerbGet) ? 200 : 201;
  rP->body   = (rP->status == 200) ? tree("[]") : NULL;
  return subsAnswer;
}

static ssize_t noRandom(void* buf, size_t len, unsigned flags) { (void) buf; (void) len; (void) flags; return 4; }

static int threadsLeft;

static int threadFails(pthread_t* tP, const pthread_attr_t* aP, void* (*fn)(void*), void* arg)
{
  return (threadsLeft-- > 0) ? __real_pthread_create(tP, aP, fn, arg) : 11;
}

static int start(void)
{
  char* argV[] = { (char*) "corCep", (char*) "--broker", format("http://127.0.0.1:1/"), (char*) "--port", format("%d", freePort()), NULL };

  brokerRequestMock = broker;
  logCatch();
  return corCepMain(5, argV);
}

COR_TEST(noRandomBytes)
{
  getrandomMock = noRandom;
  COR_CHECK_INT(start(), 1);
}

COR_TEST(noListener)
{
  pthread_createMock = threadFails;
  COR_CHECK_INT(start(), 1);
  COR_CHECK(logHas("the listener: "));
}

COR_TEST(noBroker)
{
  subsAnswer = false;
  COR_CHECK_INT(start(), 1);
  COR_CHECK(logHas("connection refused"));
}

COR_TEST(noSender)
{
  //
  // The threads before the sender's first are the listener's: one more allowed at each turn, a process each
  //
  bool refused = false;

  for (threadsLeft = 1; (threadsLeft < 64) && (refused == false); threadsLeft++)
  {
    int   status = 0;
    pid_t pid    = fork();

    if (pid == 0)
    {
      pthread_createMock = threadFails;
      alarm(2);                                  // the sender started: the engine runs
      int rc = start();
      _exit(logHas("the actions' sender could not be started") ? 40 + rc : 0);
    }
    waitpid(pid, &status, 0);
    refused = WIFEXITED(status) && (WEXITSTATUS(status) == 41);
    if (WIFSIGNALED(status))
      break;
  }
  COR_CHECK(refused);
}
