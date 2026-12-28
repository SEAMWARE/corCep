//
// FILE            tenantsTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The data tenants: --tenants' list, the broker's, or coraine's own
//
#include <string.h>                              // strcpy

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



// -----------------------------------------------------------------------------
//
// names - the data tenants after a refresh, "|" after each; new: how many it said are new
//
static int added;

static const char* names(void)
{
  const char* out = "";

  added = tenantsRefresh(NULL, 0);
  for (int ix = 0; ix < tenants; ix++)
    out = format("%s%s|", out, tenantV[ix].name);
  return out;
}

static const char* listed(const char* list)
{
  cep.tenants = list;
  const char* out = names();
  tenantsFree();
  return out;
}

COR_TEST(theList)
{
  logCatch();
  cep.rulesTenant = "cep";
  COR_CHECK_STR(listed("north,south"), "north|south|");
  COR_CHECK_STR(listed(",north"), "|north|");
  COR_CHECK_STR(listed("north,"), "north||");
  COR_CHECK_STR(listed("north,,south"), "north||south|");
  COR_CHECK_STR(listed(""), "|");
  COR_CHECK_STR(listed("north,north"), "north|");
  COR_CHECK_STR(listed("north,cep,CEP"), "north|");   // the rules tenant is never one

  cep.single      = true;                        // --tenant: the rules and the data in one
  cep.rulesTenant = "north";
  COR_CHECK_STR(listed("north"), "north|");
}

COR_TEST(manyOfThem)
{
  logCatch();
  cep.tenants = format("t0%s", repeat(",t0", 3));
  for (int ix = 1; ix < 40; ix++)
    cep.tenants = format("%s,t%d", cep.tenants, ix);

  names();
  COR_CHECK_INT(added, 40);
  COR_CHECK_INT(tenants, 40);
  COR_CHECK_STR(tenantOf("t39")->name, "t39");
  COR_CHECK(tenantOf("t40") == NULL);
  COR_CHECK(tenantOf(NULL) == NULL);
  names();
  COR_CHECK_INT(added, 0);
  tenantsFree();
}



// -----------------------------------------------------------------------------
//
// The broker's - GET /admin/tenants
//
static const char* adminBody;
static int         adminStatus;

static bool admin(CorAlloc* allocP, const char* path, CepResponse* respP)
{
  (void) allocP;
  COR_CHECK_STR(path, "/admin/tenants");
  COR_CHECK_STR(cepTenantNow, NULL);
  respP->status = adminStatus;
  respP->text   = (char*) adminBody;
  respP->body   = (adminBody != NULL) ? tree(adminBody) : NULL;
  strcpy(respP->error, "connection refused");
  return adminStatus != 0;
}

COR_TEST(theBrokers)
{
  logCatch();
  cep.rulesTenant    = "cep";
  brokerAdminGetMock = admin;

  adminStatus = 0;                               // no answer: the default tenant alone, said once
  COR_CHECK_STR(names(), "|");
  COR_CHECK(logHas("the broker's tenants not known (GET /admin/tenants: connection refused) - the default tenant only"));
  logClear();
  adminStatus = 404;
  COR_CHECK_STR(names(), "|");
  COR_CHECK(logHas("not known") == false);

  adminStatus = 200;
  adminBody   = "[\"north\",7,\"cep\"]";
  tenantUse("before");
  COR_CHECK_STR(names(), "|north|");
  COR_CHECK_INT(added, 1);
  COR_CHECK_STR(cepTenantNow, "before");
  COR_CHECK(tenantOf("north")->seen);

  adminBody = "[]";                              // north gone from the list: its state stays
  COR_CHECK_STR(names(), "|north|");
  COR_CHECK(tenantOf("north")->seen == false);

  adminBody = "{}";
  names();
  COR_CHECK(logHas("the broker's tenants not known (GET /admin/tenants: {})"));
  tenantsFree();

  adminStatus = 500;
  adminBody   = NULL;
  COR_CHECK_STR(names(), "|");
  tenantsFree();
}

static void visit(void (*fn)(const char* name, void* ctx), void* ctx)
{
  fn("", ctx);
  fn("north", ctx);
}

COR_TEST(corainesOwn)
{
  logCatch();
  tenantVisitHook = visit;
  COR_CHECK_STR(names(), "|north|");
  tenantsFree();
}



// -----------------------------------------------------------------------------
//
// Out of memory: a tenant not made now is made at the next refresh
//
static int   allocsLeft;
static void* callocFails(size_t n, size_t size)  { return (allocsLeft-- > 0) ? __real_calloc(n, size) : NULL; }
static void* reallocFails(void* p, size_t size)  { return (allocsLeft-- > 0) ? __real_realloc(p, size) : NULL; }
static char* strdupFails(const char* s)          { return (allocsLeft-- > 0) ? __real_strdup(s) : NULL; }

COR_TEST(noMemory)
{
  logCatch();
  cep.tenants = "north";

  for (int ix = 0; ix < 2; ix++)                 // the names seen, the tenants
  {
    allocsLeft  = ix;
    reallocMock = reallocFails;
    COR_CHECK_STR(names(), "");
    reallocMock = NULL;
  }
  for (int ix = 0; ix < 2; ix++)                 // the ${...} values, the patterns
  {
    allocsLeft = ix;
    callocMock = callocFails;
    COR_CHECK_STR(names(), "");
    callocMock = NULL;
  }
  for (int ix = 0; ix < 3; ix++)                 // the list, a name seen, the tenant's
  {
    allocsLeft = ix;
    strdupMock = strdupFails;
    COR_CHECK_STR(names(), "");
    strdupMock = NULL;
  }

  COR_CHECK_STR(names(), "north|");
  tenantsFree();
}
