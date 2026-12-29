//
// FILE            engineTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The engine: events to rules to actions, the steps, the 'if', the statistics, the queue, the reloads - the way to the
// broker (CepTransport) and the clock are the test's
//
#include <errno.h>                               // ETIMEDOUT
#include <unistd.h>                              // access, F_OK

#include "../../src/engine.c"
#include "mocks.h"
#include "unitHelp.h"



// -----------------------------------------------------------------------------
//
// The broker: what it answers to a GET, what it is asked to do ("<rule> <action> <what> <id> <body>|")
//
static const char* rulesBody   = "[]";
static int         rulesStatus = 200;
static const char* getBody     = "[]";
static int         getStatus   = 200;            // 0: no answer
static const char* gets        = "";
static const char* asked       = "";
static const char* stats       = "";
static int         statsStatus = 204;
static bool        applyOk     = true;
static int         applies     = 0;
static bool        renewGone   = false;
static int         renews      = 0;
static int         drainLeft   = 0;
static const char* stopAt      = NULL;           // an action with this in it stops the engine
static long long   clockMs     = 1000000;
static int         clockStep   = 0;

static long long clockNow(void) { return clockMs += clockStep; }

static bool fakeGet(CorAlloc* aP, const char* path, const char* query, CepResponse* rP)
{
  bool        isRules = (strcmp(path, "/entities") == 0) && (strncmp(query, "type=Rule&", 10) == 0);
  const char* body    = isRules ? rulesBody : getBody;

  (void) aP;
  if (isRules == false)
    gets = format("%s%s?%s|", gets, path, query);
  rP->status = isRules ? rulesStatus : getStatus;
  rP->text   = (char*) body;
  rP->body   = (body != NULL) ? tree(body) : NULL;
  strcpy(rP->error, "connection refused");
  return rP->status != 0;
}

static bool fakeStats(CorAlloc* aP, const char* path, CorNode* bodyP, CepResponse* rP)
{
  (void) aP;
  stats      = format("%s%s %s %s|", stats, cepTenantNow, path, text(bodyP));
  rP->status = statsStatus;
  rP->text   = NULL;
  strcpy(rP->error, "connection refused");
  return statsStatus != 0;
}

static void action(const char* ruleId, int action, const char* what, const char* id, const char* body, const char* author)
{
  asked = format("%s%s %d %s%s%s %s%s%s%s%s|", asked, ruleId, action, tenantNow(), (tenantNow()[0] != 0) ? ":" : "", what, id, (body[0] != 0) ? " " : "", (body[0] != 0) ? text(tree(body)) : "",
                 (author != NULL) ? " by " : "", (author != NULL) ? author : "");
  if ((stopAt != NULL) && (strstr(asked, stopAt) != NULL))
    cepStopping = SIGTERM;
}

static void fakePatch(const char* r, int a, const char* id, const char* body, const char* author)  { action(r, a, "PATCH", id, body, author); }
static void fakeCreate(const char* r, int a, const char* id, const char* body, const char* author) { action(r, a, "POST", id, body, author); }
static void fakeDel(const char* r, int a, const char* id, const char* author)                      { action(r, a, "DELETE", id, "", author); }
static int  fakeDrain(long long ms)                                                                { (void) ms; return drainLeft; }
static bool fakeRenew(void)                                                                        { ++renews; return renewGone; }

static bool fakeApply(CepRules* rP)
{
  ++applies;
  for (int ix = 0; ix < rP->watches; ix++)
    rP->watchV[ix].sub = ix + 10;
  return applyOk;
}

static const CepTransport fake = { "fake", fakeGet, fakeStats, fakePatch, fakeCreate, fakeDel, fakeDrain, fakeApply, fakeRenew };

static const char* took(const char** pP)         // what came since the last look
{
  const char* s = *pP;
  *pP = "";
  return s;
}



// -----------------------------------------------------------------------------
//
// rule - a Rule entity: a door's 'open' fires it, a gate's is 'until'
//
#define EVENTS "\"events\":[{\"event\":\"open\",\"type\":\"Door\",\"attribute\":\"open\"},{\"event\":\"shut\",\"entity\":\"urn:ngsi-ld:Gate:1\",\"attribute\":\"shut\"}]"

static char* ruleMore(const char* id, const char* more, const char* then, const char* other)
{
  return format("{\"id\":\"%s\",\"when\":{\"json\":{" EVENTS ",\"pattern\":\"open\"%s}},\"then\":{\"json\":[%s]}%s}", id, more, then, other);
}

static char* rule(const char* then) { return format("[%s]", ruleMore("urn:r:1", "", then, "")); }

static CorAlloc work;

static void start(const char* list)
{
  corAllocBufferInit(&work, NULL, 0, 16 * 1024, NULL, "engine test");
  nowMsMock       = clockNow;
  cepTransport    = &fake;
  cep.rulesTenant = "cep";
  if (cep.tenants == NULL)
    cep.tenants = "";
  cepExitOnStop = false;
  logCatch();
  rulesBody = list;
  workAt    = clockMs;
  rulesReload();
}

static void done(void)
{
  engineFree(&work);
  engineQueueFree();
}

static void door(const char* id, const char* value)   // an event of the first watch
{
  workAt = clockMs;
  eventHandle(&work, 10, "", format("{\"data\":[{\"id\":\"%s\",\"open\":%s}]}", id, value));
}

static void gate(void)
{
  workAt = clockMs;
  eventHandle(&work, 11, "", format("{\"data\":[{\"id\":\"urn:ngsi-ld:Gate:1\",\"shut\":true}]}"));
}

#define PROP(v) "{\"type\":\"Property\",\"value\":" v "}"



// -----------------------------------------------------------------------------
//
// The actions
//
COR_TEST(setOne)
{
  start(rule("{\"entity\":\"l1\",\"set\":{\"on\":true,\"at\":{\"a\":1}}}"));
  door("d1", "true");
  COR_CHECK_STR(asked, "urn:r:1 1 PATCH l1 {\"on\":" PROP("true") ",\"at\":" PROP("{\"a\":1}") "}|");
  COR_CHECK_STR(gets, "");
  COR_CHECK(logHas("rule urn:r:1 fired (d1)\n"));
  done();
}

COR_TEST(groups)
{
  char* q = repeat("room==1;", 400);

  start(rule(format("{\"type\":\"Light\",\"q\":\"%son==true\",\"set\":{\"on\":true}},{\"type\":\"Old\",\"delete\":true}", q)));
  getBody = "[{\"id\":\"l1\"},{\"noId\":1},{\"id\":\"l2\"}]";
  door("d1", "true");
  COR_CHECK_STR(asked, "urn:r:1 1 PATCH l1 {\"on\":" PROP("true") "}|urn:r:1 1 PATCH l2 {\"on\":" PROP("true") "}|urn:r:1 2 DELETE l1|urn:r:1 2 DELETE l2|");
  COR_CHECK_STR(gets, format("/entities?type=Light&q=%son%%3D%%3Dtrue&options=keyValues&limit=1000&offset=0|"
                             "/entities?type=Old&options=keyValues&limit=1000&offset=0|", repeat("room%3D%3D1%3B", 400)));

  took(&asked);
  getBody   = "{\"title\":\"busy\"}";
  getStatus = 503;
  door("d1", "true");
  COR_CHECK_STR(asked, "");
  COR_CHECK(logHas("rule urn:r:1: action 1 - GET /entities: {\"title\":\"busy\"}"));
  COR_CHECK(logHas("rule urn:r:1 fired (d1) - an action failed"));
  done();
}

COR_TEST(toggles)
{
  start(rule("{\"entity\":\"l 1\",\"toggle\":\"on\"}"));
  getBody = "{\"id\":\"l 1\",\"on\":true}";
  door("d1", "true");
  COR_CHECK_STR(gets, "/entities/l%201?attrs=on&options=keyValues|");
  COR_CHECK_STR(took(&asked), "urn:r:1 1 PATCH l 1 {\"on\":" PROP("false") "}|");

  getStatus = 0;
  door("d1", "true");
  COR_CHECK_STR(asked, "");
  COR_CHECK(logHas("action 1 - l 1: connection refused"));
  done();

  getStatus = 200;
  getBody   = "[{\"id\":\"l1\",\"on\":\"yes\"},{\"id\":\"l2\"},{\"id\":\"l3\",\"on\":false}]";
  start(rule("{\"type\":\"Light\",\"toggle\":\"on\"}"));
  door("d1", "true");
  COR_CHECK_STR(asked, "urn:r:1 1 PATCH l3 {\"on\":" PROP("true") "}|");
  COR_CHECK(logHas("action 1 - toggle l1: on is not a boolean"));
  done();
}

COR_TEST(creates)
{
  start(rule("{\"create\":{\"type\":\"Alarm\",\"level\":3}},{\"create\":{\"id\":\"urn:a:${open.value}\",\"type\":\"Alarm\"}}"));
  door("d1", "7");
  COR_CHECK(strncmp(asked, "urn:r:1 1 POST urn:ngsi-ld:Alarm:1-", 35) == 0);
  COR_CHECK(strstr(asked, ",\"type\":\"Alarm\",\"level\":" PROP("3") "}|urn:r:1 2 POST urn:a:7 {\"id\":\"urn:a:7\",\"type\":\"Alarm\"}|") != NULL);

  took(&asked);
  door("d1", "\"a b\"");
  COR_CHECK(strstr(asked, "urn:r:1 2") == NULL);
  COR_CHECK(logHas("rule urn:r:1: action 2 - "));
  done();
}



// -----------------------------------------------------------------------------
//
// if, else
//
COR_TEST(conditions)
{
  #define LEAF(q) "{\"entity\":\"urn:ngsi-ld:Building:hq\",\"q\":\"" q "\"}"
  #define SET     "{\"entity\":\"l1\",\"set\":{\"on\":true}}"
  start(format("[%s,%s]", ruleMore("r1", ",\"if\":{\"any\":[" LEAF("a==1") ",[" LEAF("b==1") "," LEAF("c==1") "]]}", SET, ""),
               ruleMore("r2", ",\"if\":[" LEAF("d==1") "]", SET, ",\"else\":{\"json\":[{\"entity\":\"l2\",\"set\":{\"on\":false}}]}")));
  getBody = "[]";
  door("d1", "true");
  COR_CHECK_STR(took(&asked), "r2 2 PATCH l2 {\"on\":" PROP("false") "}|");
  COR_CHECK(logHas("rule r1: 'if' any(a==1 | all(b==1; c==1)) does not hold - not fired (d1)"));
  COR_CHECK(logHas("rule r2: 'if' d==1 does not hold - else (d1)"));
  COR_CHECK(logHas("rule r2 fired - else (d1)"));
  COR_CHECK(strncmp(gets, "/entities?type=Building&id=urn%3Angsi-ld%3ABuilding%3Ahq&q=a%3D%3D1&options=keyValues&limit=1|", 94) == 0);

  getBody = "[{\"id\":\"urn:ngsi-ld:Building:hq\"}]";
  door("d1", "true");
  COR_CHECK_STR(took(&asked), "r1 1 PATCH l1 {\"on\":" PROP("true") "}|r2 1 PATCH l1 {\"on\":" PROP("true") "}|");

  getStatus = 500;
  getBody   = NULL;
  door("d1", "true");
  COR_CHECK_STR(took(&asked), "r2 2 PATCH l2 {\"on\":" PROP("false") "}|");
  COR_CHECK(logHas("rule r2: 'if' d==1 - not known, taken as false: GET /entities: no body"));
  done();
}

COR_TEST(longCondition)
{
  char* q = repeat("a==1;", 600);

  start(format("[%s]", ruleMore("r1", format(",\"if\":{\"type\":\"Building\",\"q\":\"%sb==1\"}", q), SET, "")));
  door("d1", "true");
  COR_CHECK_STR(gets, format("/entities?type=Building&q=%sb%%3D%%3D1&options=keyValues&limit=1|", repeat("a%3D%3D1%3B", 600)));
  done();
}

COR_TEST(conditionInWords)
{
  char         buf[30];
  CepCondition kidV[3];
  CepCondition all = { .kind = CondAll, .kidV = kidV, .kids = 3 };

  memset(kidV, 0, sizeof(kidV));
  for (int ix = 0; ix < 3; ix++)
    kidV[ix].q = "level==100";
  condText(&all, buf, sizeof(buf));
  COR_CHECK_STR(buf, "all(level==100; level==100; l");
  condText(&all, buf, 17);
  COR_CHECK_STR(buf, "all(level==100; ");
  condText(&all, buf, 5);
  COR_CHECK_STR(buf, "all(");
}



// -----------------------------------------------------------------------------
//
// step ... until
//
#define STEP(more) "{\"entity\":\"l1\",\"step\":{\"attribute\":\"level\",\"by\":20,\"every\":\"PT1S\"" more "},\"until\":\"shut\"}"

static long long steps(int ms)                  // <ms> later: how long till the next step, 0: none
{
  clockMs += ms;
  long long next = steppersRun(&work, clockMs);
  return (next == 0) ? 0 : next - clockMs;
}

COR_TEST(stepToABound)
{
  start(rule(STEP(",\"max\":50")));
  getBody = "{\"id\":\"l1\",\"level\":15}";
  door("d1", "true");
  COR_CHECK_INT(steps(0), 1000);
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("35") "}|");
  COR_CHECK_INT(steps(999), 1);
  COR_CHECK_STR(took(&asked), "");
  COR_CHECK_INT(steps(1), 0);
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("50") "}|");
  COR_CHECK(logHas("rule urn:r:1: step of level stopped - at its bound"));
  done();

  start(rule("{\"type\":\"Light\",\"step\":{\"attribute\":\"level\",\"by\":-0.5,\"min\":1,\"every\":\"PT1S\"}}"));
  getBody = "[{\"id\":\"l1\",\"level\":1.75},{\"id\":\"l2\"},{\"noId\":1},{\"id\":\"l3\",\"level\":1}]";
  door("d1", "true");
  COR_CHECK(logHas("rule urn:r:1: step - l2 has no number 'level', left out"));
  steps(0);
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("1.25") "}|");
  steps(5000);                                   // late: one step, not five
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("1") "}|");
  COR_CHECK_INT(steps(1000), 0);
  done();
}

COR_TEST(stepStopped)
{
  start(rule(STEP(",\"for\":\"PT2.5S\"")));
  getBody = "{\"id\":\"l1\",\"level\":15}";
  door("d1", "true");
  steps(0);
  gate();                                        // until
  COR_CHECK_INT(steps(1000), 0);
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("35") "}|");

  door("d1", "true");
  door("d1", "true");                            // again: from the start, one step only
  door("d2", "true");                            // another door's: a step of its own
  steps(0);
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("35") "}|urn:r:1 0 PATCH l1 {\"level\":" PROP("35") "}|");
  steps(1000);
  COR_CHECK_INT(steps(1000), 500);     // the time limit is next
  COR_CHECK_INT(steps(500), 0);
  COR_CHECK(logHas("rule urn:r:1: step of level stopped - its time limit"));

  getStatus = 404;
  door("d1", "true");
  COR_CHECK_INT(steps(0), 0);
  getStatus = 200;
  getBody   = "{\"id\":\"l1\"}";
  door("d1", "true");
  COR_CHECK_INT(steps(0), 0);
  COR_CHECK(logHas("rule urn:r:1: step of level stopped - no target"));
  done();
}

COR_TEST(stepsOfTwoTenants)
{
  cep.tenants = ",north";
  start(rule(STEP("")));
  getBody = "{\"id\":\"l1\",\"level\":15}";
  door("d1", "true");
  workAt = clockMs;
  eventHandle(&work, 10, "north", format("{\"data\":[{\"id\":\"d1\",\"open\":true}]}"));
  gate();                                        // the default tenant's
  steps(0);
  COR_CHECK_STR(asked, "urn:r:1 0 north:PATCH l1 {\"level\":" PROP("35") "}|");
  done();
}

COR_TEST(stepOfARuleGone)
{
  start(rule(STEP("")));
  getBody = "{\"id\":\"l1\",\"level\":15}";
  door("d1", "true");
  rulesReload();
  COR_CHECK(steps(0) != 0);                      // the same rules: it goes on
  rulesBody = "[]";
  rulesReload();
  COR_CHECK_INT(steps(1000), 0);
  COR_CHECK(statsList == NULL);
  done();
}

//
// stepsBack - the engine as after a restart: the steps saved read again, then the rules
//
static void stepsBack(CorNode* savedP, const char* list, int expected)
{
  done();
  COR_CHECK_INT(steppersLoad(savedP, clockMs, clockMs + 500000), expected);
  start(list);
}

COR_TEST(stepsOverARestart)
{
  char* list = rule(STEP(",\"max\":100"));

  start(list);
  getBody = "{\"id\":\"l1\",\"level\":15}";
  door("d1", "true");
  steps(0);
  took(&asked);
  CorNode* topP = tree("{}");
  corTreeChildAdd(topP, tree(text(steppersSave(testAlloc(), clockMs, clockMs + 500000))));
  topP->value.head->name = "steps";

  stepsBack(topP, list, 1);
  steps(1000);
  COR_CHECK_STR(took(&asked), "urn:r:1 0 PATCH l1 {\"level\":" PROP("55") "}|");
  gate();                                        // its 'until' found again
  COR_CHECK_INT(steps(1000), 0);

  stepsBack(topP, rule(SET), 1);
  COR_CHECK(logHas("rule urn:r:1: step of level not continued - the rule steps it no more"));
  stepsBack(topP, "[]", 1);
  COR_CHECK(logHas("rule urn:r:1: step of level not continued - the rule is gone"));
  stepsBack(topP, format("[%s]", ruleMore("urn:r:1", "", STEP(""), ",\"tenant\":\"north\"")), 1);
  COR_CHECK(logHas("rule urn:r:1: step of level not continued - the rule runs in its tenant no more"));

  COR_CHECK_INT(steppersLoad(tree("{\"steps\":[{\"rule\":1},{\"rule\":\"r\",\"key\":\"\",\"attribute\":\"a\",\"nextAt\":1,\"endAt\":2,"
                                  "\"targets\":[[\"l1\",1],[\"l2\",1.5],[\"l3\",\"x\"],[1,1],7]}]}"), 0, 0), 1);
  COR_CHECK_INT(stepperPending->n, 2);
  COR_CHECK_STR(stepperPending->tenant, "");
  done();
}

//
// The rules not read at the start: the steps and the matches of --state wait for them - in the file too
//
COR_TEST(restartWithoutRules)
{
  char* list = format("[{\"id\":\"r1\",\"when\":{\"json\":{" EVENTS ",\"pattern\":{\"repeat\":\"open\",\"min\":2,\"within\":\"PT1H\"}}},\"then\":{\"json\":[%s]}}]", SET);

  stateFile = tmpPath("state");
  start(list);
  door("d1", "true");
  COR_CHECK(stateSave());
  done();

  rulesStatus = 503;
  stateLoad();
  start(list);
  COR_CHECK(logHas("the rules not read - the 0 running kept; read again in 1 s"));
  COR_CHECK_INT(steppersLoad(tree("{\"steps\":[{\"rule\":\"r\",\"key\":\"\",\"attribute\":\"a\",\"nextAt\":1,\"endAt\":2,\"targets\":[]}]}"), 0, 0), 1);
  COR_CHECK(strstr(text(steppersSave(testAlloc(), 0, 0)), "\"rule\":\"r\"") != NULL);
  COR_CHECK(stateSave());
  done();

  stateLoad();                                   // stopped then, and started again
  start(list);
  rulesStatus = 200;
  rulesReload();
  door("d1", "true");
  COR_CHECK_STR(asked, "r1 1 PATCH l1 {\"on\":" PROP("true") "}|");
  done();
}



// -----------------------------------------------------------------------------
//
// The statistics
//
COR_TEST(statistics)
{
  start(format("[%s]", ruleMore("r 1", "", "{\"entity\":\"l1\",\"toggle\":\"on\"}", ",\"fired\":5,\"firedElse\":2")));
  getStatus     = 404;
  getBody       = "{}";
  statsInterval = 0;
  door("d1", "true");
  statsFlush(&work, false);
  COR_CHECK(strncmp(stats, "cep /entities/r%201/attrs {\"fired\":" PROP("6") ",\"firedAt\":{\"type\":\"Property\",\"value\":{\"@type\":\"DateTime\",\"@value\":\"20", 100) == 0);
  COR_CHECK(strstr(stats, "\"firedElse\":" PROP("2")) != NULL);
  COR_CHECK(strstr(stats, "\"lastError\":{\"type\":\"Property\",\"value\":\"action 1: l1: {}\",\"observedAt\":\"20") != NULL);

  took(&stats);
  statsFlush(&work, true);
  COR_CHECK_STR(stats, "");                      // nothing new

  actionReport(format("r 1\n1\n1\nPATCH l1: dropped"));
  COR_CHECK(logHas("rule r 1: action 1 - PATCH l1: dropped"));
  statsInterval = 1000;
  statsFlush(&work, false);
  COR_CHECK_STR(stats, "");
  statsStatus = 0;
  statsFlush(&work, true);
  COR_CHECK(strstr(stats, "\"droppedActions\":" PROP("1")) != NULL);
  COR_CHECK(strstr(stats, "\"value\":\"action 1: PATCH l1: dropped\"") != NULL);
  COR_CHECK(logHas("rule r 1: its statistics not written - connection refused"));

  actionReport(format("r 1\n0\n0\nPATCH l1: 400"));
  COR_CHECK(logHas("rule r 1: step - PATCH l1: 400"));
  COR_CHECK_STR(statsList->lastError, "step: PATCH l1: 400");
  statsStatus = 500;
  statsFlush(&work, true);
  COR_CHECK(logHas("rule r 1: its statistics not written - no body"));
  actionReport(format("gone\n1\n0\nwhy"));
  actionReport(format("r 1\n1"));                // not a report
  COR_CHECK_STR(statsList->lastError, "step: PATCH l1: 400");
  done();
}

COR_TEST(statisticsOfWhatWasDropped)
{
  start(format("[{\"id\":\"s\",\"when\":{\"json\":{" EVENTS ",\"pattern\":{\"seq\":[\"open\",\"shut\"],\"within\":\"PT1H\"}}},\"then\":{\"json\":[" SET "]}},"
               "{\"id\":\"w\",\"when\":{\"json\":{" EVENTS ",\"pattern\":{\"window\":\"open\",\"for\":\"PT1H\",\"sum\":{\"gt\":1e9}}}},\"then\":{\"json\":[" SET "]}}]"));
  for (int ix = 0; ix < 33; ix++)
    door("d1", "1");
  for (int ix = 33; ix < 10001; ix++)
    patternsEvent(patterns, rules, 0, "d1", &(double) { 1 }, workAt, fireCb, &work);
  statsFlush(&work, true);
  COR_CHECK(strstr(stats, "/entities/s/attrs {\"fired\":" PROP("0") ",\"droppedMatches\":" PROP("9969") "}|") != NULL);
  COR_CHECK(strstr(stats, "/entities/w/attrs {\"fired\":" PROP("0") ",\"droppedValues\":" PROP("1") "}|") != NULL);
  done();
}



// -----------------------------------------------------------------------------
//
// Notifications that are not what they should be
//
COR_TEST(oddNotifications)
{
  start(rule(SET));
  eventHandle(&work, 10, "nowhere", format("{}"));
  COR_CHECK(logHas("a notification from tenant nowhere - not one the rules run in, ignored"));
  eventHandle(&work, 99, "", format("{\"data\":[{\"id\":\"d1\",\"open\":true}]}"));
  eventHandle(&work, 10, "", format("not json"));
  COR_CHECK(logHas("a notification without 'data' - ignored"));
  eventHandle(&work, 10, "", format("{\"data\":{}}"));
  eventHandle(&work, 10, "", format("{\"data\":[7,{\"open\":true},{\"id\":\"d1\",\"shut\":true}]}"));
  COR_CHECK_STR(asked, "");
  eventHandle(&work, 10, "", format("{\"data\":[7,{\"id\":\"d1\",\"open\":2.5}]}"));
  COR_CHECK(asked[0] != 0);
  done();
}



// -----------------------------------------------------------------------------
//
// The rules read again
//
COR_TEST(reloadTriedAgain)
{
  static const int waits[] = { 1000, 2000, 4000, 8000, 16000, 30000, 30000 };

  start(rule(SET));
  rulesStatus = 0;
  for (int ix = 0; ix < 7; ix++)
  {
    rulesReload();
    COR_CHECK_INT(reloadAt, clockMs + waits[ix]);
  }
  COR_CHECK(logHas("the rules not read - the 1 running kept; read again in 30 s"));
  door("d1", "true");
  COR_CHECK(took(&asked)[0] != 0);

  rulesStatus = 200;
  rulesReload();
  COR_CHECK_INT(reloadAt, 0);

  applyOk = false;                               // a subscription the broker does not make now
  rulesReload();
  COR_CHECK_INT(reloadAt, clockMs + 1000);
  rulesReload();
  COR_CHECK_INT(reloadAt, clockMs + 2000);
  COR_CHECK(logHas("not every subscription made - again in 2 s"));
  applyOk = true;
  rulesReload();
  COR_CHECK_INT(reloadAt, 0);
  COR_CHECK_INT(reloadAfterMs, 0);
  done();
}



// -----------------------------------------------------------------------------
//
// The author's rights, asked when the rules are read
//
static const char* mayAsked = "";

static bool verified(CorAlloc* aP, const char* jws, CorNode* whenP, CorNode* thenP, CorNode* elseP, char** tokenP, char* why, int whyLen)
{
  (void) aP; (void) jws; (void) whenP; (void) thenP; (void) elseP; (void) why; (void) whyLen;
  *tokenP = "token";
  return true;
}

static int may(CorAlloc* aP, const char* token, const char* method, const char* path, const char* body, char* why, int whyLen)
{
  (void) aP;
  mayAsked = format("%s%s:%s %s %s %s|", mayAsked, tenantNow(), token, method, path, (body != NULL) ? text(tree(body)) : "-");
  snprintf(why, whyLen, "no");
  return (strcmp(tenantNow(), "north") == 0) ? 0 : 1;
}

COR_TEST(rightsAsked)
{
  char why[100];

  authorVerifyMock = verified;
  authorMayMock    = may;
  cep.tenants      = ",north,south";
  authorInit("http://pdp", "editor", why, sizeof(why));
  start(format("[%s,%s]", ruleMore("r1", "", "{\"create\":{\"type\":\"A\"}},{\"entity\":\"l1\",\"toggle\":\"on\"},{\"type\":\"A\",\"delete\":true}," SET
                                   ",{\"entity\":\"l${open.value}\",\"toggle\":\"on\"},{\"entity\":\"l1\",\"step\":{\"attribute\":\"a\",\"by\":1,\"every\":\"PT1S\"}}", ""),
               ruleMore("r2", "", "{\"delete\":\"l2\"}", ",\"tenant\":\"south\"")));

  #define ON "/ngsi-ld/v1/entities/l1/attrs {\"on\":" PROP("true") "}|"
  COR_CHECK_STR(mayAsked, ":token PATCH " ON "north:token PATCH " ON ":token PATCH " ON "north:token PATCH " ON "south:token DELETE /ngsi-ld/v1/entities/l2 -|");
  Item* iP = dequeue(1);
  COR_CHECK_STR(iP->which, "action");
  COR_CHECK_STR(iP->body, "r1\n2\n0\ntenant north: no");
  free(iP->body);
  free(iP);

  door("d1", "1");
  COR_CHECK(strstr(asked, "PATCH l1 {\"on\":" PROP("true") "} by token|") != NULL);
  COR_CHECK_STR(authorOf("r1"), "token");
  COR_CHECK_STR(authorOf("gone"), "");           // no PDP says yes to it
  authorInit(NULL, NULL, why, sizeof(why));
  COR_CHECK_STR(authorOf("gone"), NULL);
  done();
}



// -----------------------------------------------------------------------------
//
// The queue
//
static const char* next(void)
{
  Item* iP = dequeue(1);
  if (iP == NULL)
    return "none";
  const char* s = format("%s:%s", iP->which, iP->body);
  free(iP->body);
  free(iP);
  return s;
}

COR_TEST(queueBounded)
{
  logCatch();
  queueMax = 4;
  engineQueue("rules", "", 0);
  engineQueue("rules", "again", 5);              // one waits already
  engineQueue("1", "a", 1);
  engineQueue("action", "x", 1);
  for (int ix = 0; ix < 5; ix++)
    engineQueue("2", format("%d", ix), 1);
  COR_CHECK(logHas("the event queue is full (4 notifications) - the oldest dropped till it drains"));
  COR_CHECK_STR(next(), "rules:");
  COR_CHECK_STR(next(), "action:x");
  COR_CHECK_STR(next(), "2:1");
  COR_CHECK_STR(next(), "2:2");
  COR_CHECK(logHas("the event queue has room again - 2 notifications dropped while it was full"));
  COR_CHECK_STR(next(), "2:3");
  COR_CHECK_STR(next(), "2:4");
  COR_CHECK_STR(next(), "none");

  queueMax = 1;                                  // the last in the queue dropped: the new one goes behind what is left
  engineQueue("rules", "", 0);
  engineQueue("1", "a", 1);
  engineQueue("1", "b", 1);
  COR_CHECK_STR(next(), "rules:");
  COR_CHECK_STR(next(), "1:b");
  engineQueue("1", "a", 1);
  engineQueue("1", "b", 1);
  COR_CHECK_STR(next(), "1:b");
  COR_CHECK_STR(next(), "none");
}

COR_TEST(queueBoundedInBytes)
{
  char* big = repeat("0123456789abcdef", 1024 * 1024);   // 16 MiB

  logCatch();
  for (int ix = 0; ix < 5; ix++)
    engineQueue(format("%d", ix), big, 16 * 1024 * 1024);
  COR_CHECK_INT(queueEvents, 4);
  COR_CHECK_STR(queueHead->which, "1");
  engineQueueFree();
  COR_CHECK_INT(queueBytes, 0);
}

COR_TEST(queueNoWaitWhenStopping)
{
  cepStopping = SIGTERM;
  COR_CHECK(dequeue(100000) == NULL);
}

static int   allocsLeft;
static void* mallocFails(size_t size)           { return (allocsLeft-- > 0) ? __real_malloc(size) : NULL; }
static void* callocFails(size_t n, size_t size) { return (allocsLeft-- > 0) ? __real_calloc(n, size) : NULL; }
static char* strdupFails(const char* s)         { return (allocsLeft-- > 0) ? __real_strdup(s) : NULL; }

COR_TEST(noMemoryInTheQueue)
{
  for (int ix = 0; ix < 2; ix++)
  {
    allocsLeft = ix;
    mallocMock = mallocFails;
    engineQueue("1", "a", 1);
    mallocMock = NULL;
    COR_CHECK_STR(next(), "none");
  }
}

COR_TEST(noMemoryForAStep)
{
  start(rule(STEP("")));
  getBody = "{\"id\":\"l1\",\"level\":15}";

  statsOf(&rules->ruleV[0]);
  for (int ix = 0; ix < 5; ix++)                 // the rule, the tenant, the partition, the attribute, the target
  {
    logClear();
    allocsLeft = ix;
    strdupMock = strdupFails;
    ruleFire(&work, &rules->ruleV[0], "d1");
    strdupMock = NULL;
    COR_CHECK(logHas("action 1 - step: out of memory"));
    COR_CHECK_INT(steps(0), 0);
  }
  logClear();
  allocsLeft = 0;
  callocMock = callocFails;
  ruleFire(&work, &rules->ruleV[0], "d1");
  callocMock = NULL;
  COR_CHECK(logHas("action 1 - step: out of memory"));

  CorNode* savedP = tree("{\"steps\":[{\"rule\":\"r\",\"key\":\"\",\"attribute\":\"a\",\"nextAt\":1,\"endAt\":2,\"targets\":[[\"l1\",1]]}]}");
  for (int ix = 0; ix < 2; ix++)
  {
    allocsLeft = ix * 4;
    strdupMock = strdupFails;
    COR_CHECK_INT(steppersLoad(savedP, 0, 0), 0);
    strdupMock = NULL;
  }
  done();
}

COR_TEST(noMemoryForStatistics)
{
  rulesStatus = 200;
  start("[]");
  CepRules* rP = rulesOf(rule(SET));

  allocsLeft = 0;
  callocMock = callocFails;
  COR_CHECK(statsOf(&rP->ruleV[0]) == NULL);
  ruleFire(&work, &rP->ruleV[0], "d1");          // it fires all the same
  callocMock = NULL;
  COR_CHECK(asked[0] != 0);
  strdupMock = strdupFails;
  allocsLeft = 0;
  COR_CHECK(statsOf(&rP->ruleV[0]) == NULL);
  strdupMock = NULL;
  rulesFree(rP);
  done();
}



// -----------------------------------------------------------------------------
//
// The loop: engineRun, on a clock that goes 100 ms further at every look, its waits over at once; an action stops it
//
static int noWait(pthread_cond_t* cP, pthread_mutex_t* mP, const struct timespec* tP)
{
  (void) cP;
  (void) mP;
  (void) tP;
  return ETIMEDOUT;
}

static void visit(void (*fn)(const char* name, void* ctx), void* ctx)
{
  fn("", ctx);
  if (clockMs > 1020000)                         // new in the broker, 20 s later
    fn("north", ctx);
}

COR_TEST(theLoop)
{
  char* absent = "{\"id\":\"a\",\"when\":{\"json\":{\"events\":[{\"event\":\"open\",\"entity\":\"urn:ngsi-ld:Door:1\",\"attribute\":\"open\"}],"
                 "\"pattern\":{\"absent\":\"open\",\"for\":\"PT40S\"}}},\"then\":{\"json\":[{\"entity\":\"l9\",\"set\":{\"on\":true}}]},\"tenant\":\"\"}";

  start("[]");
  done();
  tenantVisitHook = visit;
  cep.tenants     = NULL;
  stateFile       = tmpPath("state");
  rulesBody       = format("[%s,%s]", ruleMore("r1", "", SET, ""), absent);
  clockStep       = 100;
  pthread_cond_timedwaitMock = noWait;
  stopAt          = "a 1 PATCH l9";
  renewInterval   = 25;
  renewGone       = true;
  drainLeft       = 2;
  applies         = 0;

  engineQueue("10", "{\"data\":[{\"id\":\"d1\",\"open\":true}]}", 35);
  engineQueue("action", "r1\n1\n0\nwhy", 11);
  engineQueue("rules", "", 0);
  engineRun();

  COR_CHECK(strncmp(asked, "r1 1 PATCH l1 ", 14) == 0);
  COR_CHECK(strstr(asked, "a 1 PATCH l9 ") != NULL);
  COR_CHECK(logHas("rule r1: action 1 - why"));
  COR_CHECK(logHas("tenant north: the rules run in it"));
  COR_CHECK_INT(renews, 1);
  COR_CHECK_INT(applies, 4);                     // the start, the "rules" item, the new tenant, one gone at the renewal
  COR_CHECK(logHas("stopping: 2 actions not sent"));
  COR_CHECK(logHas("stopped (signal 15) - the state written"));
  COR_CHECK(strstr(stats, "/entities/a/attrs") != NULL);
  COR_CHECK_INT(access(stateFile, F_OK), 0);
  engineQueueFree();
}



// -----------------------------------------------------------------------------
//
// What an event may not do
//
COR_TEST(createdTypeNotAString)
{
  start(rule("{\"create\":{\"type\":\"${open.value}\",\"level\":3}}"));
  door("d1", "7");
  door("d1", "{\"a\":[1]}");
  COR_CHECK_STR(asked, "");
  COR_CHECK(logHas("rule urn:r:1: action 1 - create: \"type\" is not an entity type after its ${...}"));
  door("d1", "\"Alarm\"");
  COR_CHECK(strncmp(asked, "urn:r:1 1 POST urn:ngsi-ld:Alarm:1-", 35) == 0);
  done();
}

COR_TEST(manySteps)
{
  start(rule("{\"entity\":\"l1\",\"step\":{\"attribute\":\"level\",\"by\":1,\"every\":\"PT1S\",\"for\":\"P1D\"}}"));
  rules->ruleV[0].partitioned = true;
  getBody = "{\"id\":\"l1\",\"level\":15}";
  for (int ix = 0; ix < 10000; ix++)
  {
    Stepper* sP = stepperNew("urn:r:1", "", format("d%d", ix), "level", 0);
    sP->next    = stepperList;
    stepperList = sP;
  }
  door("d10000", "true");
  COR_CHECK(logHas("rule urn:r:1: action 1 - step: 10000 are running already"));
  door("d9999", "true");                         // one of them again: in its place
  COR_CHECK_STR(stepperList->key, "d9999");
  COR_CHECK_INT(stepperList->n, 1);
  done();
}
