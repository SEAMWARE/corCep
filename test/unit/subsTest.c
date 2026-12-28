//
// FILE            subsTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// corCep's subscriptions: one per watch and data tenant, an earlier run's removed, made again - against a broker of the
// test's that keeps them
//
#include <stdlib.h>                              // malloc
#include <string.h>                              // strcmp, strstr

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corTree/corTreeLookup.h"               // corTreeLookup

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



#define PRE "urn:ngsi-ld:Subscription:corcep-"



// -----------------------------------------------------------------------------
//
// The broker: "<tenant>:<id> " for each subscription it has. failVerb: a request it answers failStatus (0: not at all),
// failTimes times, in failTenant (NULL: any)
//
static char*       has        = "";
static char*       asked      = "";              // the requests that changed something, or would have
static CorRestVerb failVerb   = CorVerbPut;
static int         failStatus = 0;
static int         failTimes  = 0;
static const char* failTenant = NULL;
static const char* lastBody   = NULL;

static const char* tenantNow(void) { return (cepTenantNow != NULL) ? cepTenantNow : ""; }

static bool broker(CorAlloc* aP, CorRestVerb verb, const char* path, const char* query, CorNode* bodyP, CepResponse* rP)
{
  (void) aP;
  (void) query;
  memset(rP, 0, sizeof(*rP));

  if (verb != CorVerbGet)
    asked = format("%s%s%s ", asked, (verb == CorVerbPost) ? "+" : (verb == CorVerbDelete) ? "-" : "~", tenantNow());

  if ((verb == failVerb) && (failTimes > 0) && ((failTenant == NULL) || (strcmp(failTenant, tenantNow()) == 0)))
  {
    --failTimes;
    strcpy(rP->error, "connection refused");
    rP->status = failStatus;
    rP->text   = (failStatus == 400) ? "{\"title\":\"no\"}" : NULL;
    if (failStatus == 404)
      rP->body = tree("{\"type\":\"https://uri.etsi.org/ngsi-ld/errors/NonexistentTenant\"}");
    return failStatus != 0;
  }

  if (verb == CorVerbGet)
  {
    char* items = "";
    char* key   = format("%s:", tenantNow());
    for (char* p = strstr(has, format(" %s", key)); p != NULL; p = strstr(p + 1, format(" %s", key)))
    {
      char* id = p + 1 + strlen(key);
      items = format("%s%s{\"id\":\"%.*s\"}", items, (items[0] == 0) ? "" : ",", (int) strcspn(id, " "), id);
    }
    rP->status = 200;
    rP->body   = tree(format("[%s%s{\"noId\":1}]", items, (items[0] == 0) ? "" : ","));
    return true;
  }

  if (verb == CorVerbPost)
  {
    lastBody   = text(bodyP);
    has        = format("%s %s:%s ", has, tenantNow(), corTreeLookup(bodyP, "id")->value.s);
    rP->status = 201;
    return true;
  }

  //
  // DELETE, PATCH: /subscriptions/<id>, encoded
  //
  char* id = format("%s", path + sizeof("/subscriptions/") - 1);
  char* to = id;
  for (char* p = id; *p != 0; ++p)
  {
    if (strncmp(p, "%3A", 3) == 0)
    {
      *to++ = ':';
      p += 2;
    }
    else
      *to++ = *p;
  }
  *to = 0;

  char* at   = strstr(has, format(" %s:%s ", tenantNow(), id));
  rP->status = (at != NULL) ? 204 : 404;
  if ((at != NULL) && (verb == CorVerbDelete))
    has = format("%.*s%s", (int) (at - has), has, at + 2 + strlen(tenantNow()) + 1 + strlen(id));
  return true;
}

//
// hasNot, hasOne - is the subscription there
//
static bool hasOne(const char* tenant, const char* id) { return strstr(has, format(" %s:%s ", tenant, id)) != NULL; }

static CepRules* watches(const char* list)       // "a,b": a rule on each Door attribute, "a?q": with a where
{
  char* rules = "";
  char* copy  = format("%s", list);
  char* save  = NULL;

  for (char* a = strtok_r(copy, ",", &save); a != NULL; a = strtok_r(NULL, ",", &save))
  {
    char* q = strchr(a, '?');
    if (q != NULL)
      *q++ = 0;
    rules = format("%s%s{\"id\":\"urn:r:%s\",\"when\":{\"json\":{\"type\":\"Door\",\"attribute\":\"%s\"%s}},\"then\":{\"json\":[{\"type\":\"Light\",\"toggle\":\"on\"}]}}",
                   rules, (rules[0] == 0) ? "" : ",", a, a, (q != NULL) ? format(",\"where\":\"%s\"", q) : "");
  }
  return rulesOf(format("[%s]", rules));
}

static void start(const char* tenantList)
{
  brokerRequestMock = broker;
  logCatch();
  cep.rulesTenant = "cep";
  cep.tenants     = tenantList;
  cep.notifyBase  = "http://127.0.0.1:1";
  strcpy(cep.secret, "s3cret");
  tenantsRefresh(NULL, 0);
}

static void done(CepRules* rP)
{
  if (rP != NULL)
    rulesFree(rP);
  subsFree();
  tenantsFree();
}



// -----------------------------------------------------------------------------
//
// The Rule subscription
//
COR_TEST(ruleSubscription)
{
  start("");
  has = " cep:" PRE "7  cep:" PRE "rules  cep:urn:other  :" PRE "7 ";
  COR_CHECK(subsInit());
  COR_CHECK_STR(has, " cep:urn:other  :" PRE "7  cep:" PRE "rules ");
  COR_CHECK_STR(text(corTreeLookup(tree(lastBody), "notificationTrigger")), "[\"entityCreated\",\"entityUpdated\",\"entityDeleted\"]");
  COR_CHECK_STR(text(corTreeLookup(tree(lastBody), "watchedAttributes")), "[\"when\",\"then\",\"else\",\"author\",\"enabled\",\"name\",\"location\",\"tenant\"]");
  COR_CHECK(strstr(lastBody, "http://127.0.0.1:1/notify/s3cret/rules") != NULL);

  failVerb = CorVerbGet;                         // a tenant with nothing in it yet
  failStatus = 404;
  failTimes  = 1;
  COR_CHECK(subsInit());

  failStatus = 0;
  failTimes  = 1;
  COR_CHECK(subsInit() == false);
  COR_CHECK(logHas("GET /subscriptions (tenant cep): connection refused"));

  failVerb   = CorVerbPost;
  failStatus = 400;
  failTimes  = 1;
  COR_CHECK(subsInit() == false);
  COR_CHECK(logHas("POST subscription " PRE "rules (corCep: Rule (the rules)): {\"title\":\"no\"}"));

  failVerb   = CorVerbDelete;                    // one that stays: said, not a reason to stop
  failStatus = 500;
  failTimes  = 1;
  has        = " cep:" PRE "7 ";
  COR_CHECK(subsInit());
  COR_CHECK(logHas("DELETE subscription " PRE "7: no body"));
  done(NULL);
}



// -----------------------------------------------------------------------------
//
// The watches'
//
COR_TEST(oneForEachWatchAndTenant)
{
  start(",north");
  has = " north:" PRE "0 ";                      // an earlier run's
  CepRules* rP = watches("a,b?open==true");
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(has, " :" PRE "0  north:" PRE "0  :" PRE "1  north:" PRE "1 ");
  COR_CHECK_INT(rP->watchV[1].sub, 1);
  COR_CHECK(strstr(lastBody, "/notify/s3cret/1/north") != NULL);
  COR_CHECK(strstr(lastBody, "\"description\":\"corCep: Door b where open==true\"") != NULL);
  COR_CHECK(strstr(lastBody, "\"q\":\"open==true\"") != NULL);

  asked = "";
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(asked, "");
  rulesFree(rP);

  rP = watches("b?open==true,c");                // a goes, c comes, b's is not touched
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(asked, "+ +north - -north ");
  COR_CHECK_INT(rP->watchV[0].sub, 1);
  COR_CHECK_INT(rP->watchV[1].sub, 2);
  COR_CHECK(hasOne("", PRE "0") == false);
  done(rP);
}

COR_TEST(oneTenantOnly)                          // --tenant: swept by subsInit, not again
{
  cep.single = true;
  start("cep");
  COR_CHECK(subsInit());
  CepRules* rP = watches("a");
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(has, " cep:" PRE "rules  cep:" PRE "0 ");
  failVerb  = CorVerbGet;
  failTimes = 1;
  COR_CHECK(subsInit() == false);
  COR_CHECK(logHas("GET /subscriptions: connection refused"));
  done(rP);
}

COR_TEST(longWheres)
{
  start("");
  char*     q  = repeat("open==true;", 120);
  CepRules* rP = watches(format("a?%sx==1,a?%sx==2", q, q));

  COR_CHECK_INT(rP->watches, 2);
  COR_CHECK(subsApply(rP));
  COR_CHECK_INT(rP->watchV[0].sub, 0);
  COR_CHECK_INT(rP->watchV[1].sub, 1);
  COR_CHECK(strstr(lastBody, format("Door a where %sx==2\"", q)) != NULL);
  done(rP);
}

COR_TEST(manyWatches)
{
  start("");
  char* list = "a0";
  for (int ix = 1; ix < 40; ix++)
    list = format("%s,a%d", list, ix);
  CepRules* rP = watches(list);
  COR_CHECK(subsApply(rP));
  COR_CHECK_INT(rP->watchV[39].sub, 39);
  COR_CHECK(hasOne("", PRE "39"));
  done(rP);
}

//
// Not made: later (no answer, 5xx), or never (another 4xx)
//
COR_TEST(madeLater)
{
  start(",north");
  CepRules* rP = watches("a");

  failVerb   = CorVerbPost;
  failTenant = "north";
  failStatus = 503;
  failTimes  = 1;
  COR_CHECK(subsApply(rP) == false);
  COR_CHECK_STR(has, " :" PRE "0 ");
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(has, " :" PRE "0  north:" PRE "0 ");
  rulesFree(rP);

  rP = watches("a,b?no q");
  failStatus = 400;
  failTimes  = 1;
  COR_CHECK(subsApply(rP));
  COR_CHECK(logHas("POST subscription " PRE "1 (corCep: Door b where no q): {\"title\":\"no\"}"));
  done(rP);
}

COR_TEST(sweptLater)
{
  start(",north");
  CepRules* rP = watches("a");

  has        = " north:" PRE "5 ";
  failVerb   = CorVerbGet;
  failTenant = "north";
  failStatus = 0;
  failTimes  = 1;
  COR_CHECK(subsApply(rP) == false);
  COR_CHECK(logHas("GET /subscriptions (tenant north): connection refused"));
  COR_CHECK(hasOne("north", PRE "0"));           // made all the same: the events come

  COR_CHECK(subsApply(rP));
  COR_CHECK(hasOne("north", PRE "5") == false);
  COR_CHECK(hasOne("north", PRE "0"));           // swept with the old ones - and made again
  done(rP);
}



// -----------------------------------------------------------------------------
//
// Renewed (--renew-interval): a PATCH each; one gone is made again
//
COR_TEST(renewed)
{
  start(",north");
  CepRules* rP = watches("a,b");
  COR_CHECK(subsInit());
  COR_CHECK(subsApply(rP));
  asked = "";
  COR_CHECK(subsRenew() == false);
  COR_CHECK_STR(asked, "~cep ~ ~north ~ ~north ");

  failVerb   = CorVerbPatch;                     // refused, or not answered: said, nothing made again
  failStatus = 403;
  failTimes  = 1;
  COR_CHECK(subsRenew() == false);
  COR_CHECK(logHas("renewing subscription " PRE "rules (tenant cep): 403 no body"));
  failStatus = 0;
  failTimes  = 1;
  COR_CHECK(subsRenew() == false);
  COR_CHECK(logHas("renewing subscription " PRE "rules (tenant cep): connection refused"));

  failVerb   = CorVerbPost;                      // north's 0 not made: nothing of it to renew
  has        = " cep:" PRE "rules  :" PRE "0  :" PRE "1  north:" PRE "1 ";
  COR_CHECK(subsRenew());
  COR_CHECK(logHas("subscription " PRE "0 (tenant north) gone - made again"));
  asked = "";
  COR_CHECK(subsRenew() == false);
  COR_CHECK_STR(asked, "~cep ~ ~ ~north ");
  asked = "";
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(asked, "+north ");

  has = " :" PRE "0  :" PRE "1  north:" PRE "0  north:" PRE "1 ";
  COR_CHECK(subsRenew());                        // the Rule subscription: made here, the rules read again
  COR_CHECK(hasOne("cep", PRE "rules"));
  rulesFree(rP);

  rP = watches("b");                             // one not there any more is not deleted
  has = " cep:" PRE "rules  :" PRE "0  :" PRE "1  north:" PRE "1 ";
  subsRenew();
  asked = "";
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(asked, "- ");
  done(rP);
}



// -----------------------------------------------------------------------------
//
// Out of memory: made at the next turn
//
static int   allocsLeft;
static void* reallocFails(void* p, size_t size) { return (allocsLeft-- > 0) ? __real_realloc(p, size) : NULL; }
static char* strdupFails(const char* s)         { return (allocsLeft-- > 0) ? __real_strdup(s) : NULL; }

COR_TEST(noMemoryForASubscription)
{
  start("");
  CepRules* rP = watches("a");

  for (int ix = 0; ix < 4; ix++)                 // the tenants swept, the table, its key, its tenants
  {
    allocsLeft  = (ix < 2) ? ix : (ix == 2) ? 0 : 0;
    reallocMock = (ix != 2) ? reallocFails : NULL;
    strdupMock  = (ix == 2) ? strdupFails : NULL;
    COR_CHECK(subsApply(rP) == false);
    COR_CHECK_STR(has, "");
    reallocMock = NULL;
    strdupMock  = NULL;
  }
  COR_CHECK(subsApply(rP));
  COR_CHECK_STR(has, " :" PRE "0 ");
  done(rP);
}
