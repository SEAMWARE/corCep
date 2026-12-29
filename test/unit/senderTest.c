//
// FILE            senderTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The actions on their way: in order per target, tried again, dropped - the broker and the PDP are the test's
//
#include <stdarg.h>                              // va_list
#include <stdio.h>                               // snprintf, vsnprintf
#include <string.h>                              // strstr
#include <time.h>                                // nanosleep

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



// -----------------------------------------------------------------------------
//
// The broker: what it got, one line each, and what it answers; held: no answer till the test lets go. The reports the
// engine gets
//
static pthread_mutex_t lock  = PTHREAD_MUTEX_INITIALIZER;
static char            sent[64 * 1024];
static char            reports[64 * 1024];
static int             sends;
static int             failures;                 // the first so many answered <failStatus>
static int             failStatus;               // 0: no answer
static bool            held;
static int             mayAnswer;
static bool            reported;

static void sleepMs(int ms)
{
  struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
  nanosleep(&ts, NULL);
}

static void append(char* buf, int size, const char* fmt, ...)
{
  int     len = strlen(buf);
  va_list args;

  va_start(args, fmt);
  vsnprintf(&buf[len], size - len, fmt, args);
  va_end(args);
}

static bool broker(CorAlloc* aP, CorRestVerb verb, const char* path, const char* query, const char* body, CepResponse* rP)
{
  (void) aP;
  (void) query;
  pthread_mutex_lock(&lock);
  append(sent, sizeof(sent), "%s %s %s%s%s\n", (verb == CorVerbPost) ? "POST" : (verb == CorVerbDelete) ? "DELETE" : "PATCH", (cepTenantNow != NULL) ? cepTenantNow : "-", path,
         (body != NULL) ? " " : "", (body != NULL) ? body : "");
  ++sends;
  while (held)
  {
    pthread_mutex_unlock(&lock);
    sleepMs(5);
    pthread_mutex_lock(&lock);
  }
  rP->status = (failures-- > 0) ? failStatus : (verb == CorVerbPost) ? 201 : 204;
  strcpy(rP->error, "connection refused");
  pthread_mutex_unlock(&lock);
  return rP->status != 0;
}

static int may(CorAlloc* aP, const char* token, const char* method, const char* path, const char* body, char* why, int whyLen)
{
  (void) aP;
  pthread_mutex_lock(&lock);
  append(sent, sizeof(sent), "may %s %s %s %s\n", token, method, path, (body != NULL) ? body : "-");
  pthread_mutex_unlock(&lock);
  snprintf(why, whyLen, "the PDP's word");
  return mayAnswer;
}

static void queue(const char* which, const char* body, int bodyLen)
{
  pthread_mutex_lock(&lock);
  append(reports, sizeof(reports), "%s: %.*s\n", which, bodyLen, body);
  reported = true;
  pthread_mutex_unlock(&lock);
}

static bool isReported(void) { return reported; }
static bool isSent(void)     { return sends > 0; }

static void start(int retryForS)
{
  brokerRequestTextMock = broker;
  authorMayMock         = may;
  engineQueueMock       = queue;
  tenantUse("north");
  COR_CHECK(senderStart(retryForS));
}

static void done(void)
{
  COR_CHECK_INT(senderDrain(5000), 0);
  senderStop();
  senderStop();                                  // once is enough
}



COR_TEST(sentInOrder)
{
  start(30);
  senderCreate("r", 1, "urn:a", "{\"id\":\"urn:a\"}", NULL);
  senderPatch("r", 2, "urn:a", "{\"on\":true}", NULL);
  senderDelete("r", 3, "urn:a", NULL);
  done();
  COR_CHECK_STR(sent, "POST north /entities {\"id\":\"urn:a\"}\nPATCH north /entities/urn%3Aa/attrs {\"on\":true}\nDELETE north /entities/urn%3Aa\n");
  COR_CHECK_STR(reports, "");
}

COR_TEST(longId)
{
  char* id = repeat("a", 1100);

  start(30);
  senderPatch("r", 1, id, "{}", NULL);
  done();
  COR_CHECK_STR(sent, format("PATCH north /entities/%s/attrs {}\n", id));
}

COR_TEST(triedAgain)
{
  failures   = 2;
  failStatus = 503;
  start(30);
  long long from = nowMs();
  senderPatch("r", 1, "a", "{}", NULL);
  done();
  COR_CHECK_INT(sends, 3);
  COR_CHECK(nowMs() - from >= 750);              // 250 ms, then 500
  COR_CHECK_STR(reports, "");
}

COR_TEST(outOfTime)
{
  failures   = 1000;
  failStatus = 0;
  start(1);
  senderPatch("r", 1, "a", "{}", NULL);
  COR_CHECK(await(isReported));
  COR_CHECK_STR(reports, "action: r\n1\n1\nPATCH a (tenant north): connection refused - dropped, not sent within 1 s\n");
  COR_CHECK_INT(sends, 3);
  done();
}

COR_TEST(refusedForGood)
{
  failures   = 1;
  failStatus = 400;
  start(30);
  senderCreate("r", 1, "a", "{}", NULL);
  COR_CHECK(await(isReported));
  COR_CHECK_INT(sends, 1);
  COR_CHECK_STR(reports, "action: r\n1\n0\nPOST a (tenant north): no body\n");
  done();
}

COR_TEST(deletedAlready)
{
  failures   = 1;
  failStatus = 404;
  start(30);
  senderDelete("r", 1, "a", NULL);
  done();
  COR_CHECK_STR(reports, "");
  COR_CHECK_INT(sends, 1);
}

COR_TEST(whatIsRetried)
{
  COR_CHECK(retriable(false, 0));
  COR_CHECK(retriable(true, 408));
  COR_CHECK(retriable(true, 429));
  COR_CHECK(retriable(true, 500));
  COR_CHECK(retriable(true, 404) == false);
}

COR_TEST(authorsRights)
{
  mayAnswer = 1;
  start(30);
  senderPatch("r", 1, "urn:a", "{}", "token");
  senderDelete("r", 1, "urn:a", "token");
  senderCreate("r", 1, "urn:a", "{}", "token");
  COR_CHECK_INT(senderDrain(5000), 0);
  COR_CHECK_STR(sent, "may token PATCH /ngsi-ld/v1/entities/urn:a/attrs {}\nPATCH north /entities/urn%3Aa/attrs {}\n"
                      "may token DELETE /ngsi-ld/v1/entities/urn:a -\nDELETE north /entities/urn%3Aa\n"
                      "may token POST /ngsi-ld/v1/entities {}\nPOST north /entities {}\n");
  mayAnswer = 0;
  sends     = 0;
  senderPatch("r", 1, "urn:a", "{}", "token");
  COR_CHECK(await(isReported));
  COR_CHECK_STR(reports, "action: r\n1\n0\nthe PDP's word\n");
  COR_CHECK_INT(sends, 0);
  senderStop();
}

COR_TEST(noWordFromThePdp)
{
  mayAnswer = -1;
  start(0);
  senderPatch("r", 1, "urn:a", "{}", "token");
  COR_CHECK(await(isReported));
  COR_CHECK_STR(reports, "action: r\n1\n1\nthe PDP's word - dropped, not sent within 0 s\n");
  COR_CHECK_INT(sends, 0);
  done();
}

//
// 100 wait for a target at most: the oldest not out yet goes
//
COR_TEST(fullQueue)
{
  held = true;
  start(30);
  senderPatch("r", 0, "a", "0", NULL);
  COR_CHECK(await(isSent));
  for (int ix = 1; ix < 102; ix++)
    senderPatch("r", ix, "a", format("%d", ix), NULL);
  COR_CHECK_STR(reports, "action: r\n1\n1\nPATCH a: dropped - 100 waiting for it already\naction: r\n2\n1\nPATCH a: dropped - 100 waiting for it already\n");
  COR_CHECK_INT(senderDrain(1), 100);            // a stop does not wait for ever
  held = false;
  done();
  COR_CHECK_INT(sends, 100);
  COR_CHECK(strstr(sent, "/attrs 0\nPATCH north /entities/a/attrs 3\n") != NULL);
  COR_CHECK(strstr(sent, "/attrs 101\n") != NULL);
}

COR_TEST(fullQueueBetweenTries)
{
  failures   = 1;
  failStatus = 503;
  start(30);
  senderPatch("r", 0, "a", "0", NULL);
  COR_CHECK(await(isSent));
  sleepMs(50);                                   // the 0 waits for its second try
  for (int ix = 1; ix < 101; ix++)
    senderPatch("r", ix, "a", format("%d", ix), NULL);
  COR_CHECK_STR(reports, "action: r\n0\n1\nPATCH a: dropped - 100 waiting for it already\n");
  done();
  COR_CHECK_INT(sends, 101);
  COR_CHECK(strstr(sent, "/attrs 0\nPATCH north /entities/a/attrs 1\n") != NULL);
}

COR_TEST(stoppedWithSomeLeft)
{
  failures   = 1000;
  failStatus = 503;
  mayAnswer  = 1;
  start(30);
  senderPatch("r", 0, "a", "0", "token");
  senderPatch("r", 0, "a", "1", NULL);
  senderPatch("r", 0, "b", "1", NULL);
  COR_CHECK_INT(senderDrain(1900), 3);
  senderStop();
  COR_CHECK_INT(senderDrain(0), 0);
}



static int   allocsLeft;
static void* callocFails(size_t n, size_t size) { return (allocsLeft-- > 0) ? __real_calloc(n, size) : NULL; }
static char* strdupFails(const char* s)         { return (allocsLeft-- > 0) ? __real_strdup(s) : NULL; }
static int   noThread(pthread_t* tP, const pthread_attr_t* aP, void* (*fn)(void*), void* arg) { (void) tP; (void) aP; (void) fn; (void) arg; return 11; }

COR_TEST(noMemoryForARequest)
{
  engineQueueMock = queue;
  for (int ix = 0; ix < 7; ix++)                 // the request, the target; the rule, the body, the author, the entity, the tenant
  {
    allocsLeft = (ix < 2) ? ix : ix - 2;
    callocMock = (ix < 2) ? callocFails : NULL;
    strdupMock = (ix < 2) ? NULL : strdupFails;
    reports[0] = 0;
    senderPatch("r", 1, "a", "{}", "token");
    callocMock = NULL;
    strdupMock = NULL;
    COR_CHECK_STR(reports, "action: r\n1\n1\nout of memory\n");
  }
  COR_CHECK_INT(senderDrain(0), 0);

  reports[0] = 0;
  allocsLeft = 0;
  strdupMock = strdupFails;
  senderDelete(repeat("r", 1500), 1, "a", NULL);   // a rule's id of any length
  strdupMock = NULL;
  COR_CHECK_INT(strlen(reports), 8 + 1023 + 1);
}

COR_TEST(noThreadToSend)
{
  pthread_createMock = noThread;
  COR_CHECK(senderStart(30) == false);
  senderStop();
}



// -----------------------------------------------------------------------------
//
// A broker that does not take them: 64 MiB of requests wait at most, whatever their targets - the oldest go
//
COR_TEST(tooManyInAll)
{
  char* mb = format("\"%s\"", repeat("0123456789abcdef", 64 * 1024 - 1));

  engineQueueMock       = queue;
  brokerRequestTextMock = broker;
  held                  = true;
  COR_CHECK(senderStart(30));
  tenantUse("north");
  senderPatch("r", 0, "a", "0", NULL);           // out
  COR_CHECK(await(isSent));
  senderPatch("r", 1, "a", mb, NULL);
  for (int ix = 2; ix < 80; ix++)
    senderCreate("r", ix, format("e%d", ix), mb, NULL);
  COR_CHECK(strncmp(reports, "action: r\n1\n1\nPATCH a: dropped - too many requests waiting for the broker\n"
                             "action: r\n2\n1\nPOST e2: dropped - too many requests waiting for the broker\n", 140) == 0);
  int left = senderDrain(0);
  COR_CHECK((left >= 62) && (left <= 65));
  sent[0] = 0;
  held    = false;
  COR_CHECK_INT(senderDrain(10000), 0);
  COR_CHECK_INT(sends, left);
  senderStop();
}
