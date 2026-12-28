//
// FILE            pluginTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// cep.so: what coraine asks of a bridge plugin - registered, opened with its options, notified, closed
//
#include "../../src/cepPlugin.c"

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corTree/corTreeBuilder.h"              // corTreeArray

#include "mocks.h"
#include "unitHelp.h"



// -----------------------------------------------------------------------------
//
// coraine: its log, its tenants, its answers over HTTP
//
static pthread_mutex_t lock     = PTHREAD_MUTEX_INITIALIZER;
static char            queued[256];
static int             posts    = 0;
static bool            answers  = true;
static bool            reserves = true;
static const char*     reserved = "";

static void hostLog(int level, const char* file, int line, const char* function, const char* text)
{
  (void) level; (void) file; (void) line; (void) function;
  logTake(text);
}

static BridgeBroker host = { .logFunction = hostLog };

static bool broker(CorAlloc* aP, CorRestVerb verb, const char* path, const char* query, CorNode* bodyP, CepResponse* rP)
{
  (void) path; (void) query; (void) bodyP;
  memset(rP, 0, sizeof(*rP));
  strcpy(rP->error, "connection refused");
  if (answers == false)
    return false;
  pthread_mutex_lock(&lock);
  posts += (verb == CorVerbPost);
  pthread_mutex_unlock(&lock);
  rP->status = (verb == CorVerbGet) ? 200 : 201;
  rP->body   = (verb == CorVerbGet) ? corTreeArray(aP, NULL) : NULL;
  return true;
}

static bool subscribed(void)
{
  pthread_mutex_lock(&lock);
  bool yes = (posts > 0);
  pthread_mutex_unlock(&lock);
  return yes;
}

static bool reserve(const char* name)
{
  reserved = name;
  return reserves;
}

static void visit(void (*fn)(const char* name, void* ctx), void* ctx) { fn("north", ctx); }

static void* symbols(void* handle, const char* name)
{
  (void) handle;
  return (strcmp(name, "tenantReserve") == 0) ? (void*) reserve : (strcmp(name, "tenantDataVisit") == 0) ? (void*) visit : NULL;
}

static void* noSymbol(void* handle, const char* name) { (void) handle; (void) name; return NULL; }

static void queue(const char* which, const char* body, int bodyLen) { snprintf(queued, sizeof(queued), "%s %.*s", which, bodyLen, body); }

static int   threadsLeft;
static int   threadFails(pthread_t* tP, const pthread_attr_t* aP, void* (*fn)(void*), void* arg)
{
  return (threadsLeft-- > 0) ? __real_pthread_create(tP, aP, fn, arg) : 11;
}

static ssize_t noRandom(void* buf, size_t len, unsigned flags) { (void) buf; (void) len; (void) flags; return -1; }

static void start(void)                          // the options' defaults, as coraine's parse leaves them
{
  brokerArg         = (char*) "http://127.0.0.1:1/";
  rulesTenantArg    = (char*) "cep";
  brokerRequestMock = broker;
  dlsymMock         = symbols;
}



COR_TEST(registered)
{
  BridgeDriver driver;

  memset(&driver, 0, sizeof(driver));
  bridgeRegister(&driver);                       // a coraine before the inproc:// notifications: not to be opened
  COR_CHECK(driver.init == NULL);
  COR_CHECK_STR(driver.alias, "cep");

  memset(&driver, 0, sizeof(driver));
  driver.abiVersion = 10;
  bridgeRegister(&driver);
  COR_CHECK(driver.init == cepInit);
  COR_CHECK(driver.notify == cepNotify);
  COR_CHECK_STR(driver.notifySchemes, "inproc");
  COR_CHECK_STR(driver.versionInfo(), "corCep " CORCEP_VERSION);
  COR_CHECK_INT(driver.abiVersion, BRIDGE_ABI_VERSION);
  driver.close();                                // never opened
}

COR_TEST(optionsRefused)
{
  #define REFUSED(why) do { COR_CHECK_INT(cepInit("", &host), BRIDGE_ERR); COR_CHECK(logHas(why)); logClear(); cep.single = false; } while (0)
  start();
  brokerArg = (char*) "127.0.0.1:1026";
  REFUSED("--cep-broker 127.0.0.1:1026 - an http:// or https:// URL");

  start();
  tenantArg  = (char*) "north";
  tenantsArg = (char*) "north,south";
  REFUSED("--cep-tenant is one tenant for all");
  tenantsArg     = NULL;
  rulesTenantArg = (char*) "rules";
  REFUSED("--cep-tenant is one tenant for all");
  tenantArg      = NULL;
  rulesTenantArg = (char*) "";
  REFUSED("--cep-rules-tenant - a tenant of its own, not the default one");
  COR_CHECK_STR(reserved, "");

  start();
  tokenEnvArg = (char*) "CORCEP_NO_SUCH_VARIABLE";
  REFUSED("CORCEP_NO_SUCH_VARIABLE");
  tokenEnvArg = NULL;

  pdpArg = (char*) "http://pdp";
  REFUSED("--cep-pdp and --cep-author-jwks go together");
  authorJwksArg = tmpPath("none");
  REFUSED("--author-issuer");
  authorIssuerArg = (char*) "editor";
  REFUSED(format("--author-jwks %s: ", authorJwksArg));
}

COR_TEST(notStarted)
{
  start();
  getrandomMock = noRandom;
  REFUSED("no random bytes for the notification secret");
  getrandomMock = NULL;

  threadsLeft        = 0;
  pthread_createMock = threadFails;
  REFUSED("the actions' sender could not be started");
}

COR_TEST(noEngineThread)
{
  start();
  int  threads = 0;
  while ((threads < 50) && (engineStarted == false))   // the last thread it starts is the engine's
  {
    threadsLeft        = threads;
    pthread_createMock = threadFails;
    logClear();
    if (cepInit("", &host) == BRIDGE_OK)
      break;
    if (logHas("the engine's thread could not be started"))
      break;
    ++threads;
  }
  COR_CHECK(engineStarted == false);
  COR_CHECK(logHas("the engine's thread could not be started"));
  senderStop();
}

COR_TEST(openedAndClosed)
{
  start();
  COR_CHECK_INT(cepInit("", &host), BRIDGE_OK);
  COR_CHECK_STR(cep.broker, "http://127.0.0.1:1");
  COR_CHECK_STR(reserved, "cep");
  COR_CHECK(tenantVisitHook == visit);
  COR_CHECK_INT(strlen(cep.secret), 32);
  COR_CHECK(await(subscribed));
  cepClose();
  COR_CHECK(logHas("stopped (signal 15)"));
  cepClose();                                    // once is enough
}

COR_TEST(stateKept)
{
  start();
  tenantArg = (char*) "north";
  stateArg  = tmpPath("state");
  COR_CHECK_INT(cepInit("", &host), BRIDGE_OK);
  COR_CHECK_STR(reserved, "");                   // the rules' tenant is the data's
  COR_CHECK(await(subscribed));
  cepClose();
  COR_CHECK(logHas("stopped (signal 15) - the state written"));
  COR_CHECK_INT(access(stateArg, F_OK), 0);
}

COR_TEST(rulesTenantNotReserved)
{
  start();
  reserves = false;
  COR_CHECK_INT(cepInit("", &host), BRIDGE_OK);
  COR_CHECK(logHas("the rules tenant 'cep' is an ordinary one - a tenant of that name had data before it could be reserved."));
  cepClose();
}

COR_TEST(olderCoraine)
{
  start();
  dlsymMock   = noSymbol;
  tenantsArg  = (char*) "north";
  COR_CHECK_INT(cepInit("", &host), BRIDGE_OK);
  COR_CHECK(logHas("this coraine does not reserve tenants - the rules tenant 'cep' is an ordinary one"));
  COR_CHECK(tenantVisitHook == NULL);
  cepClose();
}

//
// coraine opens its plugins before its port: tried again - and a close in the wait is not held up by it
//
COR_TEST(closedBeforeTheBrokerAnswers)
{
  start();
  answers = false;
  COR_CHECK_INT(cepInit("", &host), BRIDGE_OK);
  usleep(750 * 1000);                            // the third wait, 800 ms, has just begun
  long long from = nowMs();
  cepClose();
  COR_CHECK(nowMs() - from < 400);
  COR_CHECK(logHas("connection refused"));
}

COR_TEST(notified)
{
  engineQueueMock = queue;
  cepLogHook      = NULL;
  logCatch();
  strcpy(cep.secret, "s3cret");
  COR_CHECK_INT(cepNotify("inproc://cep/notify/s3cret/3/north", "{\"metadata\":{},\"body\":{\"a\":1}}", "", false), BRIDGE_OK);
  COR_CHECK(strncmp(queued, "3/north {", 9) == 0);
  queued[0] = 0;
  COR_CHECK_INT(cepNotify("inproc://cep/notify/older/3", "{\"body\":{}}", "", false), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(cepNotify("inproc://cep/notify/s3cret/", "{\"body\":{}}", "", false), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(cepNotify(format("inproc://cep/notify/s3cret/%s", repeat("1", 128)), "{\"body\":{}}", "", false), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(cepNotify("inproc://cep/notify/s3cret/3", "{\"metadata\":{}}", "", false), BRIDGE_BAD_INPUT);
  COR_CHECK_INT(cepNotify("inproc://cep/notify/s3cret/3", "not json", "", false), BRIDGE_BAD_INPUT);
  COR_CHECK(logHas("a notification for 3 without a body - dropped"));
  COR_CHECK_STR(queued, "");
}
