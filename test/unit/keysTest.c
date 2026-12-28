//
// FILE            keysTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The keys: --jwks and --author-jwks one set, fetched again
//
#include <string.h>                              // strncmp, strlen

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corRest/corRestJwt.h"                  // corRestJwtVerify

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



static char why[600];

static CorRestJwtCheck check(const char* kid)
{
  CorRestJwtExpect expect  = { NULL, NULL, 1000, 0 };
  CorNode*         claimsP = NULL;

  return corRestJwtVerify(jwsSign(kid, "{\"exp\":2000}"), &expect, testAlloc(), &claimsP);
}

COR_TEST(twoSetsAreOne)
{
  char* one = tmpPath("one");
  char* two = tmpPath("two");

  fileSet(one, jwkSet("k1"));
  fileSet(two, jwkSet("k2"));
  COR_CHECK(keysInit(one, two, 1000, why, sizeof(why)));
  COR_CHECK_INT(check("k1"), CorRestJwtOk);
  COR_CHECK_INT(check("k2"), CorRestJwtOk);
  COR_CHECK_INT(check("k3"), CorRestJwtUnknownKey);
  keysStop();
  keysStop();                                    // once is enough
}

COR_TEST(none)
{
  COR_CHECK(keysInit(NULL, "", 1000, why, sizeof(why)));
  keysStop();
}

COR_TEST(notToStartWith)
{
  char* one = tmpPath("one");

  COR_CHECK(keysInit(NULL, one, 1000, why, sizeof(why)) == false);
  COR_CHECK(strncmp(why, format("--author-jwks %s: ", one), strlen(one) + 16) == 0);
}

COR_TEST(notASet)
{
  char* one = tmpPath("one");

  fileSet(one, "{\"keys\":1}");
  COR_CHECK(keysInit(one, NULL, 1000, why, sizeof(why)) == false);
  COR_CHECK_STR(why, format("--jwks %s: not a JWK Set", one));
}

static bool k2Known(void)   { return check("k2") == CorRestJwtOk; }
static bool notFetched(void) { return logHas("the keys not fetched again - the ones in use kept: --jwks"); }

COR_TEST(fetchedAgain)
{
  char* one = tmpPath("one");

  logCatch();
  fileSet(one, jwkSet("k1"));
  COR_CHECK(keysInit(one, NULL, 1000, why, sizeof(why)));
  fileSet(one, jwkSet("k2"));
  COR_CHECK_INT(check("k2"), CorRestJwtUnknownKey);
  keysRefreshNow();
  COR_CHECK(await(k2Known));
  COR_CHECK_INT(check("k1"), CorRestJwtUnknownKey);

  fileSet(one, "broken");
  keysRefreshNow();
  COR_CHECK(await(notFetched));
  COR_CHECK_INT(check("k2"), CorRestJwtOk);
  keysStop();
}

COR_TEST(fetchedAgainInTime)
{
  char* one = tmpPath("one");

  fileSet(one, jwkSet("k1"));
  COR_CHECK(keysInit(one, NULL, 1, why, sizeof(why)));
  fileSet(one, jwkSet("k2"));
  COR_CHECK(await(k2Known));
  keysStop();
}

static int noThread(pthread_t* tP, const pthread_attr_t* aP, void* (*fn)(void*), void* arg) { (void) tP; (void) aP; (void) fn; (void) arg; return 11; }

COR_TEST(noThreadForThem)
{
  char* one = tmpPath("one");

  fileSet(one, jwkSet("k1"));
  pthread_createMock = noThread;
  COR_CHECK(keysInit(one, NULL, 1000, why, sizeof(why)) == false);
  COR_CHECK_STR(why, "no thread for the key refresh");
}
