//
// FILE            listenerTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The notification port: what is taken, what is refused
//
#include <stdio.h>                               // snprintf
#include <stdlib.h>                              // atoi
#include <string.h>                              // strcpy, strrchr

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



static char queued[400];

static void queue(const char* which, const char* body, int bodyLen)
{
  snprintf(queued, sizeof(queued), "%s: %.*s", which, bodyLen, (bodyLen > 0) ? body : "");
}

static int noThread(pthread_t* tP, const pthread_attr_t* aP, void* (*fn)(void*), void* arg) { (void) tP; (void) aP; (void) fn; (void) arg; return 11; }

COR_TEST(notifications)
{
  engineQueueMock = queue;
  strcpy(cep.secret, "s3cret");
  cep.port = freePort();
  COR_CHECK(listenerStart());

  COR_CHECK_INT(httpPost(cep.port, "/notify/s3cret/3/north", "{\"data\":[]}"), 204);
  COR_CHECK_STR(queued, "3/north: {\"data\":[]}");
  queued[0] = 0;
  COR_CHECK_INT(httpPost(cep.port, "/notify/other/3", "{}"), 404);
  COR_CHECK_INT(httpPost(cep.port, "/notify/s3cret/", "{}"), 404);
  COR_CHECK_INT(httpPost(cep.port, format("/notify/s3cret/%s", repeat("1", 128)), "{}"), 404);
  COR_CHECK_INT(httpPost(cep.port, "/", "{}"), 404);
  COR_CHECK_STR(queued, "");
  COR_CHECK_INT(httpPost(cep.port, format("/notify/s3cret/%s", repeat("1", 127)), "{}"), 204);
  COR_CHECK_STR(queued, format("%s: {}", repeat("1", 127)));
}

COR_TEST(notOpened)
{
  logCatch();
  cep.port = freePort();
  pthread_createMock = noThread;
  COR_CHECK(listenerStart() == false);
  COR_CHECK(logHas("the listener: no thread"));
  pthread_createMock = NULL;

  cep.port = atoi(strrchr(httpStart(NULL), ':') + 1);   // taken
  COR_CHECK(listenerStart() == false);
  httpStop();
  COR_CHECK(logHas(format("the listener: port %d could not be opened", cep.port)));
}
