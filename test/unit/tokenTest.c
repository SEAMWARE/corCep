//
// FILE            tokenTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The bearer token: a variable's, or a command's - run again when it is due
//
#include <stdio.h>                               // fopen
#include <stdlib.h>                              // setenv
#include <string.h>                              // strlen
#include <time.h>                                // time

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "../../src/token.c"
#include "mocks.h"
#include "unitHelp.h"



static char why[600];

static const char* init(const char* envVar, const char* cmd)
{
  why[0] = 0;
  return tokenInit(envVar, cmd, why, sizeof(why)) ? "" : why;
}

//
// jwt - a token with this payload, unsigned
//
static char* jwt(const char* payload)
{
  static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  char*             out   = format("e30.%s", repeat(" ", strlen(payload) * 2));
  char*             p     = &out[4];
  int               len   = strlen(payload);

  for (int ix = 0; ix < len; ix += 3)
  {
    unsigned v = (unsigned char) payload[ix] << 16;
    if (ix + 1 < len) v |= (unsigned char) payload[ix + 1] << 8;
    if (ix + 2 < len) v |= (unsigned char) payload[ix + 2];
    *p++ = b64[v >> 18];
    *p++ = b64[(v >> 12) & 63];
    if (ix + 1 < len) *p++ = b64[(v >> 6) & 63];
    if (ix + 2 < len) *p++ = b64[v & 63];
  }
  strcpy(p, ".x");
  return out;
}

COR_TEST(fixed)
{
  COR_CHECK_STR(init(NULL, NULL), "");
  COR_CHECK_STR(tokenGet(testAlloc()), NULL);
  COR_CHECK(tokenRefused() == false);

  COR_CHECK_STR(init("CEP_T", "echo a"), "--token-env and --token-command - one of them");
  unsetenv("CEP_T");
  COR_CHECK_STR(init("CEP_T", NULL), "--token-env CEP_T - the variable is not set");
  setenv("CEP_T", "", 1);
  COR_CHECK_STR(init("CEP_T", NULL), "--token-env CEP_T - the variable is not set");
  setenv("CEP_T", "secret", 1);
  COR_CHECK_STR(init("CEP_T", NULL), "");
  COR_CHECK_STR(tokenGet(testAlloc()), "secret");
  COR_CHECK(tokenRefused() == false);
}

COR_TEST(commandFailing)
{
  COR_CHECK_STR(init(NULL, "exit 3"), "--token-command: 'exit 3' failed");
  COR_CHECK_STR(init(NULL, "echo a; false"), "--token-command: 'echo a; false' failed");
  COR_CHECK_STR(init(NULL, "true"), "--token-command: 'true' printed no token");
  COR_CHECK_STR(init(NULL, "echo"), "--token-command: 'echo' printed no token");
}

static FILE* noProcess(const char* cmd, const char* mode) { (void) cmd; (void) mode; return NULL; }

COR_TEST(commandNotRun)
{
  popenMock = noProcess;
  COR_CHECK_STR(init(NULL, "echo a"), "--token-command: 'echo a' could not be run");
}

COR_TEST(commandAgain)
{
  char* path = tmpPath("n");

  logCatch();
  COR_CHECK_STR(init(NULL, format("echo x >> %s; [ $(wc -l < %s) != 3 ] && echo t$(wc -l < %s)", path, path, path)), "");
  COR_CHECK_STR(tokenGet(testAlloc()), "t1");
  COR_CHECK_STR(tokenGet(testAlloc()), "t1");    // no 'exp': kept 5 min
  COR_CHECK(tokenRefused());
  COR_CHECK_STR(tokenGet(testAlloc()), "t2");
  tokenRefused();
  COR_CHECK_STR(tokenGet(testAlloc()), "t2");    // the third run fails
  COR_CHECK(logHas("' failed - the old token kept"));
  COR_CHECK_STR(tokenGet(testAlloc()), "t2");    // not again at once
  COR_CHECK(renewAt > time(NULL) + 5);
}

COR_TEST(expiry)
{
  COR_CHECK_INT(jwtExp("no jwt"), 0);
  COR_CHECK_INT(jwtExp("a.b"), 0);
  COR_CHECK_INT(jwtExp("a.b*c.d"), 0);
  COR_CHECK_INT(jwtExp(jwt("{\"sub\":\"x\"}")), 0);
  COR_CHECK_INT(jwtExp(jwt("{\"sub\":\"x\",\"exp\" : 1900000000,\"b\":1}")), 1900000000);
  COR_CHECK_INT(jwtExp(jwt(format("{\"b\":\"\xfb\xef\xbe\xff\xff\xff\",\"exp\":1900000000,\"c\":\"%s\"}", repeat("roles", 2000)))), 1900000000);   // longer than what is read of it

  long long now = time(NULL);
  COR_CHECK_STR(init(NULL, format("echo %s", jwt(format("{\"exp\":%lld}", now + 1000)))), "");
  COR_CHECK_INT(renewAt, now + 940);             // a minute before
  COR_CHECK_STR(init(NULL, format("echo %s", jwt(format("{\"exp\":%lld}", now + 30)))), "");
  COR_CHECK_INT(renewAt, now + 30);
  COR_CHECK_STR(init(NULL, format("echo %s", jwt(format("{\"exp\":%lld}", now - 30)))), "");
  COR_CHECK(renewAt >= now + 300);
}

static char* noStrdup(const char* s) { (void) s; return NULL; }

COR_TEST(noMemoryForAToken)
{
  COR_CHECK_STR(init(NULL, "echo one"), "");
  strdupMock = noStrdup;
  COR_CHECK_STR(init(NULL, "echo two"), "--token-command: out of memory");
  strdupMock = NULL;
  COR_CHECK_STR(tokenGet(testAlloc()), "one");
}
