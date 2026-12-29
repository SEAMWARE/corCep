//
// FILE            authorTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The author's rights: a rule's signature, and what the policy decision point (PDP) says of each request
//
#include <string.h>                              // strcmp, strstr

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "../../src/author.c"
#include "mocks.h"
#include "unitHelp.h"



static char why[600];

COR_TEST(options)
{
  COR_CHECK(authorInit(NULL, "", why, sizeof(why)));
  COR_CHECK(authorOn() == false);
  COR_CHECK(authorInit("http://pdp", NULL, why, sizeof(why)) == false);
  COR_CHECK_STR(why, "--pdp and --author-issuer go together (and --author-jwks)");
  COR_CHECK(authorInit("http://pdp", "editor", why, sizeof(why)));
  COR_CHECK(authorOn());
}

COR_TEST(sameJson)
{
  static const struct { const char* a; const char* b; bool same; } caseV[] =
  {
    { "[1]",               "[1.0]",                 true },
    { "[1.5]",             "[1.25]",                false },
    { "[1]",               "[\"1\"]",               false },
    { "[1]",               "[1,2]",                 false },
    { "[\"a\"]",           "[\"b\"]",               false },
    { "[true,null]",       "[true,null]",           true },
    { "[true]",            "[false]",               false },
    { "{\"a\":1,\"b\":[]}", "{\"b\":[],\"a\":1}",   true },
    { "{\"a\":1}",         "{\"a\":1,\"b\":2}",     false },
    { "{\"a\":1}",         "{\"b\":1}",             false }
  };

  for (int ix = 0; ix < (int) (sizeof(caseV) / sizeof(caseV[0])); ix++)
    corUnitTestCheck(treeEqual(tree(caseV[ix].a), tree(caseV[ix].b)) == caseV[ix].same, caseV[ix].a, __FILE__, __LINE__);

  CorNode none = { 0 };
  none.type = CorNone;
  COR_CHECK(treeEqual(&none, &none) == false);
}



// -----------------------------------------------------------------------------
//
// The signature
//
#define WHEN "{\"type\":\"Door\",\"attribute\":\"open\"}"
#define THEN "[{\"type\":\"Light\",\"toggle\":\"on\"}]"

static const char* verified(const char* jws, const char* then, const char* elseText)
{
  char* token = NULL;

  why[0] = 0;
  if (authorVerify(testAlloc(), jws, tree(WHEN), tree(then), (elseText != NULL) ? tree(elseText) : NULL, &token, why, sizeof(why)) == false)
    return why;
  return (strcmp(token, jws) == 0) ? "" : "another token";
}

COR_TEST(signature)
{
  char* keys = tmpPath("keys");

  fileSet(keys, jwkSet("k1"));
  authorInit("http://pdp", "editor", why, sizeof(why));
  COR_CHECK(keysInit(NULL, keys, 1000, why, sizeof(why)));

  long long exp  = time(NULL) + 1000;
  char*     good = jwsSign("k1", format("{\"iss\":\"editor\",\"exp\":%lld,\"rule\":{\"when\":%s,\"then\":%s}}", exp, WHEN, THEN));
  char*     full = jwsSign("k1", format("{\"iss\":\"editor\",\"exp\":%lld,\"rule\":{\"when\":%s,\"then\":%s,\"else\":%s}}", exp, WHEN, THEN, THEN));

  COR_CHECK_STR(verified(good, THEN, NULL), "");
  COR_CHECK_STR(verified(full, THEN, THEN), "");
  COR_CHECK(strstr(verified(NULL, THEN, NULL), "not signed") != NULL);
  COR_CHECK(strstr(verified(good, "[]", NULL), "signs another rule") != NULL);
  COR_CHECK(strstr(verified(good, THEN, THEN), "signs another rule") != NULL);
  COR_CHECK(strstr(verified(full, THEN, NULL), "signs another rule") != NULL);
  COR_CHECK(strstr(verified(jwsSign("k1", format("{\"iss\":\"editor\",\"exp\":%lld}", exp)), THEN, NULL), "signs another rule") != NULL);
  COR_CHECK(strstr(verified(jwsSign("k1", format("{\"iss\":\"other\",\"exp\":%lld}", exp)), THEN, NULL), "'author': ") != NULL);

  //
  // A key not in the set: the keys are fetched again
  //
  char* other = jwsSign("k2", format("{\"iss\":\"editor\",\"exp\":%lld,\"rule\":{\"when\":%s,\"then\":%s}}", exp, WHEN, THEN));
  fileSet(keys, jwkSet("k2"));
  COR_CHECK(strstr(verified(other, THEN, NULL), "'author': ") != NULL);
  struct timespec ms10 = { 0, 10000000 };
  for (int ix = 0; (ix < 500) && (verified(other, THEN, NULL)[0] != 0); ix++)
    nanosleep(&ms10, NULL);
  COR_CHECK_STR(verified(other, THEN, NULL), "");
  keysStop();
}



// -----------------------------------------------------------------------------
//
// The PDP
//
static const char* pdpBody   = "{\"result\":true}";
static int         pdpStatus = 200;

static const char* pdpAnswer(const char* request, int* statusP)
{
  (void) request;
  *statusP = pdpStatus;
  return pdpBody;
}

static int may(const char* path)
{
  why[0] = 0;
  return authorMay(testAlloc(), "token", "PATCH", path, "{\"on\":true}", why, sizeof(why));
}

static void decisionsFree(void)
{
  while (decisions != NULL)
  {
    Decision* dP = decisions;
    decisions = dP->next;
    free(dP->key);
    free(dP);
  }
}

COR_TEST(asked)
{
  authorInit(httpStart(pdpAnswer), "editor", why, sizeof(why));
  tenantUse("north");

  COR_CHECK_INT(may("/a"), 1);
  COR_CHECK_INT(may("/a"), 1);
  COR_CHECK_INT(httpRequests(), 1);              // kept a minute
  COR_CHECK(strstr(httpRequest(0), "\"ngsild-tenant\"") != NULL);

  pdpBody = "{\"result\":false}";
  COR_CHECK_INT(may("/a"), 1);
  COR_CHECK_INT(may("/b"), 0);
  COR_CHECK_STR(why, "PATCH /b: the rule's author may not - the PDP says no");
  pdpBody = "{}";                                // OPA: undefined
  COR_CHECK_INT(may("/c"), 0);
  pdpBody = "[";
  COR_CHECK_INT(may("/d"), 0);

  int n = httpRequests();
  pdpStatus = 500;
  COR_CHECK_INT(may("/e"), -1);
  COR_CHECK(strstr(why, "): not a 200") != NULL);
  COR_CHECK_INT(may("/e"), -1);                  // not an answer: asked again
  COR_CHECK_INT(httpRequests(), n + 2);

  COR_CHECK_INT(authorMay(testAlloc(), "", "DELETE", "/a", NULL, why, sizeof(why)), 0);
  COR_CHECK_STR(why, "DELETE /a: the rule is gone - its author not known");
  httpStop();
  decisionsFree();
}

COR_TEST(pdpGone)
{
  authorInit(format("http://127.0.0.1:%d", freePort()), "editor", why, sizeof(why));
  COR_CHECK_INT(may("/a"), -1);
  COR_CHECK(strstr(why, "the PDP (http://127.0.0.1:") == why);
  COR_CHECK(strstr(why, "not a 200") == NULL);
}

static void* noCalloc(size_t n, size_t size) { (void) n; (void) size; return NULL; }
static char* noStrdup(const char* s)         { (void) s; return NULL; }

COR_TEST(noMemoryForTheAsking)
{
  authorInit("http://127.0.0.1:1", "editor", why, sizeof(why));
  callocMock = noCalloc;
  COR_CHECK_INT(may("/a"), -1);
  COR_CHECK_STR(why, "the PDP (http://127.0.0.1:1) could not be asked");
  decisionPut("k", true, 0);
  callocMock = NULL;
  strdupMock = noStrdup;
  decisionPut("k", true, 0);
  strdupMock = NULL;
  COR_CHECK_INT(decisionGet("k", 0), -1);
}

COR_TEST(decisionsKept)
{
  for (int ix = 0; ix < 1200; ix++)
    decisionPut(format("k%d", ix), true, 1000);
  COR_CHECK_INT(kept, 1000);
  COR_CHECK_INT(decisionGet("k199", 1000), -1);
  COR_CHECK_INT(decisionGet("k200", 1000), 1);
  COR_CHECK_INT(decisionGet("k200", 61000), -1);
  decisionPut("new", false, 61000);
  COR_CHECK_INT(kept, 1);
  COR_CHECK_INT(decisionGet("new", 61000), 0);
  decisionsFree();
}



// -----------------------------------------------------------------------------
//
// A yes in one tenant is none in another; the decisions kept are not without bound
//
COR_TEST(askedForEachTenant)
{
  authorInit(httpStart(pdpAnswer), "editor", why, sizeof(why));
  pdpBody = "{\"result\":true}";
  tenantUse("north");
  COR_CHECK_INT(may("/a"), 1);
  pdpBody = "{\"result\":false}";
  tenantUse("south");
  COR_CHECK_INT(may("/a"), 0);
  tenantUse(NULL);
  COR_CHECK_INT(may("/a"), 0);
  tenantUse("north");
  COR_CHECK_INT(may("/a"), 1);
  COR_CHECK_INT(httpRequests(), 3);
  httpStop();
  decisionsFree();
}

COR_TEST(largeBodies)
{
  char*     mb    = repeat("0123456789abcdef", 64 * 1024);
  long long bytes = 0;

  for (int ix = 0; ix < 40; ix++)
    decisionPut(format("%d %s", ix, mb), true, 1000);
  for (Decision* dP = decisions; dP != NULL; dP = dP->next)
    bytes += strlen(dP->key);
  COR_CHECK((bytes > 14LL * 1024 * 1024) && (bytes <= 16LL * 1024 * 1024));
  COR_CHECK_INT(decisionGet(format("39 %s", mb), 1000), 1);
  COR_CHECK_INT(decisionGet(format("0 %s", mb), 1000), -1);
  decisionsFree();
}
