//
// FILE            patternTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The patterns over time, on a clock of the test's own: what fires, for which entity, and when
//
#include <stdlib.h>                              // setenv
#include <string.h>                              // strcmp
#include <time.h>                                // tzset

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corTree/corTreeLookup.h"               // corTreeLookup

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



#define THEN "\"then\":{\"json\":[{\"type\":\"Light\",\"set\":{\"on\":true}}]}"



// -----------------------------------------------------------------------------
//
// The rules under test, their state, and what fired: "<rule>(<entity>) ..." since the last fired()
//
static CepRules*    rP    = NULL;
static CepPatterns* psP   = NULL;
static const char*  fires = "";

static void fire(CepRule* ruleP, const char* entity, void* ctx)
{
  (void) ctx;
  fires = format("%s%s%s(%s)", fires, (fires[0] == 0) ? "" : " ", ruleP->id, (entity != NULL) ? entity : "-");
}

static const char* fired(void)
{
  const char* f = fires;
  fires = "";
  return f;
}

//
// rule - a Rule entity: events a, b, c - of any Door, Gate, Badge
//
static char* rule(const char* id, const char* pattern, const char* more)
{
  return format("{\"id\":\"%s\",\"when\":{\"json\":{\"events\":[{\"event\":\"a\",\"type\":\"Door\",\"attribute\":\"open\"},"
                "{\"event\":\"b\",\"type\":\"Gate\",\"attribute\":\"open\"},{\"event\":\"c\",\"type\":\"Badge\",\"attribute\":\"seen\"}],"
                "\"pattern\":%s%s}}," THEN "}", id, pattern, more);
}

static void rulesSet(const char* list, long long now)
{
  CepRules* newP = rulesOf(format("[%s]", list));

  COR_CHECK_STR(leftOutWhy, NULL);
  if (psP == NULL)
    psP = patternsNew(1767225600000LL, NULL);    // 2026-01-01T00:00:00Z at 0
  patternsAdopt(psP, newP, now);
  if (rP != NULL)
    rulesFree(rP);
  rP = newP;
}

static void done(void)
{
  patternsFree(psP);
  rulesFree(rP);
  psP = NULL;
  rP  = NULL;
}

//
// event - an event by the type of its entity; what fired
//
static const char* event(const char* type, const char* entity, long long now)
{
  for (int ix = 0; ix < rP->watches; ix++)
  {
    if (strcmp(rP->watchV[ix].type, type) == 0)
      patternsEvent(psP, rP, ix, entity, NULL, now, fire, NULL);
  }
  return fired();
}

static const char* value(double v, long long now)
{
  patternsEvent(psP, rP, 0, "s1", &v, now, fire, NULL);
  return fired();
}

static const char* timers(long long now, long long nextExpected)
{
  COR_CHECK_INT(patternsTimers(psP, rP, now, fire, NULL), nextExpected);
  return fired();
}



// -----------------------------------------------------------------------------
//
// any, seq, all, repeat
//
COR_TEST(any)
{
  rulesSet(rule("r", "{\"any\":[\"a\",\"b\"]}", ""), 0);
  COR_CHECK_STR(event("Door", "d1", 1), "r(d1)");
  COR_CHECK_STR(event("Gate", "g1", 2), "r(g1)");
  done();
}

COR_TEST(seqInOrderPerEntity)
{
  rulesSet(rule("r", "{\"seq\":[\"a\",\"b\",\"a\"],\"within\":\"PT1S\"}", ""), 0);
  COR_CHECK_STR(event("Gate", "x", 0), "");      // not its first step
  COR_CHECK_STR(event("Door", "x", 10), "");
  COR_CHECK_STR(event("Gate", "y", 20), "");     // another entity's
  COR_CHECK_STR(event("Gate", "x", 30), "");
  COR_CHECK_STR(event("Door", "x", 1010), "r(x)");   // 1 s after the first: within
  COR_CHECK_STR(event("Door", "x", 2000), "");
  COR_CHECK_STR(event("Gate", "x", 2100), "");
  COR_CHECK_STR(event("Door", "x", 3001), "");   // 1.001 s: the match is gone, this one starts another
  COR_CHECK_STR(event("Gate", "x", 3100), "");
  COR_CHECK_STR(event("Door", "x", 3200), "r(x)");
  done();
}

COR_TEST(allThree)
{
  rulesSet(rule("r", "{\"all\":[\"a\",\"b\",\"c\"],\"within\":\"PT1S\"}", ""), 0);
  COR_CHECK_STR(event("Badge", "x", 0), "");
  COR_CHECK_STR(event("Door", "x", 100), "");
  COR_CHECK_STR(event("Door", "x", 200), "");
  COR_CHECK_STR(event("Gate", "x", 300), "r(x)");
  done();
}

COR_TEST(allInAnyOrder)
{
  rulesSet(rule("r", "{\"all\":[\"a\",\"b\"],\"within\":\"PT1S\"}", ""), 0);
  COR_CHECK_STR(event("Gate", "x", 0), "");
  COR_CHECK_STR(event("Gate", "x", 100), "");    // again: a second open match
  COR_CHECK_STR(event("Door", "x", 200), "r(x)");
  COR_CHECK_STR(event("Door", "x", 300), "");    // the match done took them all
  COR_CHECK_STR(event("Gate", "x", 400), "r(x)");
  done();
}

COR_TEST(openMatchesBounded)
{
  rulesSet(rule("r", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT1H\"}", ""), 0);
  for (int ix = 0; ix < 40; ix++)
    event("Door", "x", ix);
  COR_CHECK_INT(patternsDropped(psP, "r"), 8);   // 32 kept
  COR_CHECK_INT(patternsDropped(psP, "s"), 0);
  COR_CHECK_INT(patternsDroppedValues(psP, "r"), 0);
  COR_CHECK_INT(patternsDroppedValues(psP, "s"), 0);
  COR_CHECK_STR(event("Gate", "x", 3600000), "r(x)");   // the oldest left started at 8: in time
  done();
}

COR_TEST(repeatWithin)
{
  rulesSet(rule("r", "{\"repeat\":\"a\",\"min\":3,\"within\":\"PT2S\"}", ""), 0);
  COR_CHECK_STR(event("Door", "x", 0), "");
  COR_CHECK_STR(event("Door", "x", 1500), "");
  COR_CHECK_STR(event("Door", "x", 2000), "");   // the first is 2 s old
  COR_CHECK_STR(event("Door", "x", 2100), "r(x)");
  COR_CHECK_STR(event("Door", "x", 2200), "");   // counted from nothing again
  COR_CHECK_STR(event("Gate", "x", 2200), "");   // not an event of the pattern
  done();
}



// -----------------------------------------------------------------------------
//
// absent, window
//
COR_TEST(absentPerEntity)
{
  rulesSet(rule("r", "{\"absent\":\"a\",\"for\":\"PT10S\"}", ""), 0);
  COR_CHECK_STR(timers(20000, 0), "");           // a rule on a type: nothing till an entity's first event
  event("Door", "x", 20000);
  event("Door", "y", 21000);
  COR_CHECK_STR(timers(29999, 30000), "");
  COR_CHECK_STR(timers(30000, 31000), "r(x)");
  COR_CHECK_STR(timers(31000, 0), "r(y)");
  COR_CHECK_STR(timers(99000, 0), "");           // once
  done();
}

COR_TEST(absentFromTheStart)
{
  rulesSet("{\"id\":\"r\",\"when\":{\"json\":{\"events\":[{\"event\":\"a\",\"entity\":\"urn:ngsi-ld:Door:1\",\"attribute\":\"open\"}],"
           "\"pattern\":{\"absent\":\"a\",\"for\":\"PT10S\"}}}," THEN "}", 5000);
  COR_CHECK_STR(timers(14999, 15000), "");
  COR_CHECK_STR(timers(15000, 0), "r(urn:ngsi-ld:Door:1)");
  done();
}

COR_TEST(absentAfter)
{
  rulesSet(rule("r", "{\"absent\":\"a\",\"for\":\"PT10S\",\"after\":\"b\"}", ""), 0);
  event("Gate", "x", 0);
  event("Door", "x", 1000);                      // cleared
  COR_CHECK_STR(timers(50000, 0), "");
  event("Gate", "x", 60000);
  COR_CHECK_STR(timers(70000, 0), "r(x)");
  done();
}

static char* window(const char* bounds)
{
  return format("{\"id\":\"w\",\"when\":{\"json\":{\"events\":[{\"event\":\"t\",\"entity\":\"urn:ngsi-ld:Oven:1\",\"attribute\":\"temp\"}],"
                "\"pattern\":{\"window\":\"t\",\"for\":\"PT10S\",%s}}}," THEN "}", bounds);
}

COR_TEST(windowAverage)
{
  double a;

  rulesSet(window("\"avg\":{\"gt\":20,\"lt\":100}"), 0);
  COR_CHECK(patternsAggregate(psP, &rP->ruleV[0], "", &a) == false);
  COR_CHECK_STR(value(10, 0), "");
  COR_CHECK_STR(value(40, 1000), "w(s1)");       // 25
  COR_CHECK_STR(value(40, 2000), "");            // 30: it holds already
  COR_CHECK_STR(value(900, 3000), "");           // 247: above lt
  COR_CHECK_STR(timers(13000, 0), "");           // all gone: no value, nothing holds
  COR_CHECK_STR(value(50, 14000), "w(s1)");
  COR_CHECK(patternsAggregate(psP, &rP->ruleV[0], "", &a));
  COR_CHECK_INT(a, 50);
  COR_CHECK(patternsAggregate(psP, &rP->ruleV[0], "other", &a) == false);
  done();
}

COR_TEST(windowMinMax)
{
  rulesSet(window("\"min\":{\"ge\":20}"), 0);
  COR_CHECK_STR(value(10, 0), "");
  COR_CHECK_STR(value(30, 1000), "");
  COR_CHECK_STR(value(20, 2000), "");
  COR_CHECK_STR(timers(10000, 12000), "w(s1)");  // the 10 leaves: the 30 is not the min of anything any more
  done();

  rulesSet(window("\"max\":{\"le\":20}"), 0);
  COR_CHECK_STR(value(30, 0), "");
  COR_CHECK_STR(value(10, 1000), "");
  COR_CHECK_STR(value(20, 2000), "");
  COR_CHECK_STR(timers(10000, 12000), "w(s1)");
  done();
}

COR_TEST(windowSumCount)
{
  rulesSet(window("\"sum\":{\"gt\":20}"), 0);
  COR_CHECK_STR(value(10, 0), "");
  COR_CHECK_STR(value(11, 1000), "w(s1)");
  done();

  rulesSet(window("\"count\":{\"lt\":2}"), 0);
  COR_CHECK_STR(value(1, 0), "w(s1)");
  COR_CHECK_STR(value(1, 1000), "");
  COR_CHECK_STR(timers(10000, 11000), "w(s1)");
  done();
}

COR_TEST(windowBounded)
{
  rulesSet(window("\"count\":{\"gt\":9999}"), 0);
  for (int ix = 0; ix < 9999; ix++)
    value(1, 1);
  COR_CHECK_STR(value(1, 2), "w(s1)");
  COR_CHECK_INT(patternsDroppedValues(psP, "w"), 0);
  value(1, 3);
  COR_CHECK_INT(patternsDroppedValues(psP, "w"), 1);
  done();
}

COR_TEST(windowNotANumber)
{
  psP = patternsNew(0, "north");                 // not a dry run: it is logged
  rulesSet(window("\"avg\":{\"gt\":20}"), 0);
  logCatch();
  patternsEvent(psP, rP, 0, "s1", NULL, 0, fire, NULL);
  COR_CHECK(logHas("rule w: s1's 'temp' is not a number - not in the window"));
  COR_CHECK_STR(fired(), "");
  done();
}



// -----------------------------------------------------------------------------
//
// cron, at - on the wall clock: 2026-01-01T00:00:00Z at 0
//
COR_TEST(cronTimers)
{
  setenv("TZ", "UTC", 1);
  tzset();
  rulesSet("{\"id\":\"r\",\"when\":{\"json\":{\"pattern\":{\"cron\":\"*/5 * * * *\"}}}," THEN "}", 0);
  COR_CHECK_STR(timers(0, 300000), "");
  COR_CHECK_STR(timers(300000, 600000), "r(-)");
  COR_CHECK_STR(timers(1300000, 1500000), "r(-)");   // late: once, not for each one missed
  done();
}

COR_TEST(scheduleFiresNoMore)
{
  setenv("TZ", "UTC", 1);
  tzset();
  psP = patternsNew(0, "");
  logCatch();
  rulesSet("{\"id\":\"r\",\"when\":{\"json\":{\"pattern\":{\"cron\":\"0 0 1 1 *\"}}}," THEN "}", 0);
  COR_CHECK(logHas("rule r: next "));
  memset(&rP->ruleV[0].cron, 0, sizeof(CepCron));    // no day matches
  patternsFree(psP);
  psP = patternsNew(0, "");
  patternsAdopt(psP, rP, 0);
  COR_CHECK(logHas("rule r: the schedule fires no more"));
  COR_CHECK_STR(timers(0, 0), "");
  done();
}



// -----------------------------------------------------------------------------
//
// supersedes: a double press, and a single one
//
COR_TEST(supersededWaits)
{
  rulesSet(format("%s,%s", rule("one", "\"a\"", ""), rule("two", "{\"seq\":[\"a\",\"a\"],\"within\":\"PT0.5S\"}", ",\"supersedes\":[\"one\",\"gone\"]")), 0);
  COR_CHECK_STR(event("Door", "x", 0), "");
  COR_CHECK_STR(timers(499, 500), "");
  COR_CHECK_STR(event("Door", "x", 499), "two(x)");
  COR_CHECK_STR(timers(2000, 0), "");            // cancelled, and the second press does not wait
  COR_CHECK_STR(event("Door", "x", 3000), "");
  COR_CHECK_STR(timers(3500, 0), "one(x)");      // a single one: late
  done();
}

COR_TEST(supersededSecondEventFiresTheFirst)
{
  rulesSet(format("%s,%s", rule("one", "\"a\"", ""), rule("three", "{\"repeat\":\"a\",\"min\":3,\"within\":\"PT1S\"}", ",\"supersedes\":[\"one\"]")), 0);
  COR_CHECK_STR(event("Door", "x", 0), "");
  COR_CHECK_STR(event("Door", "x", 100), "one(x)");
  COR_CHECK_STR(event("Door", "x", 200), "three(x)");
  COR_CHECK_STR(timers(9000, 0), "");
  done();
}



// -----------------------------------------------------------------------------
//
// A reload of the rules: the state kept if the 'when' is the same
//
COR_TEST(reloadKeepsState)
{
  char* seq = rule("r", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT1S\"}", "");

  rulesSet(seq, 0);
  event("Door", "x", 0);
  rulesSet(format("%s,%s", rule("other", "\"c\"", ""), seq), 100);
  COR_CHECK_STR(event("Gate", "x", 200), "r(x)");

  event("Door", "x", 300);
  rulesSet(rule("r", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT2S\"}", ""), 400);   // another 'when': afresh
  COR_CHECK_STR(event("Gate", "x", 500), "");

  event("Door", "x", 600);
  rulesSet("", 700);                             // gone, and back
  rulesSet(rule("r", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT2S\"}", ""), 800);
  COR_CHECK_STR(event("Gate", "x", 900), "");
  done();
}

COR_TEST(otherTenantsRules)
{
  psP = patternsNew(0, "south");
  rulesSet(format("%s,%s", rule("r", "\"a\"", ""), rule("s", "{\"repeat\":\"a\",\"min\":2,\"within\":\"PT1S\"}", "")), 0);
  char*  north = "north";
  char** north1 = &north;
  for (int ix = 0; ix < 2; ix++)
  {
    rP->ruleV[ix].tenantV = north1;
    rP->ruleV[ix].tenants = 1;
  }
  COR_CHECK_STR(event("Door", "x", 0), "");
  COR_CHECK_STR(event("Door", "x", 1), "");
  COR_CHECK_STR(timers(2, 0), "");
  done();
}



// -----------------------------------------------------------------------------
//
// The state written and read (--state): the monotonic clock starts again, the wall clock went on
//
static CorNode* saved(long long nowMono, long long nowWall)
{
  return tree(text(patternsSave(psP, testAlloc(), nowMono, nowWall)));
}

static int loadAdopt(CorNode* stateP, const char* rules, long long nowMono, long long nowWall)
{
  psP = patternsNew(1767225600000LL, NULL);
  int n = patternsLoad(psP, stateP, nowMono, nowWall);
  rulesSet(rules, nowMono);
  return n;
}

COR_TEST(statePatterns)
{
  char* rules = format("%s,%s,%s,%s", rule("s", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT10S\"}", ""), rule("r", "{\"repeat\":\"c\",\"min\":3,\"within\":\"PT10S\"}", ""),
                       rule("n", "{\"absent\":\"c\",\"for\":\"PT10S\"}", ""), rule("l", "{\"all\":[\"a\",\"b\"],\"within\":\"PT10S\"}", ""));

  rulesSet(rules, 0);
  event("Door", "x", 5000);
  event("Badge", "x", 5000);
  event("Badge", "x", 6000);
  CorNode* stateP = saved(7000, 1000000);
  done();

  COR_CHECK_INT(loadAdopt(stateP, rules, 100, 1002000), 4);   // 2 s later: 100 is 9000
  COR_CHECK_STR(timers(100, 7100), "");                       // absent: at 16000
  COR_CHECK_STR(event("Gate", "x", 200), "s(x) l(x)");
  COR_CHECK_STR(event("Badge", "x", 300), "r(x)");
  done();

  COR_CHECK_INT(loadAdopt(stateP, rules, 100, 1060000), 4);   // a minute later: the matches are too old
  COR_CHECK_STR(timers(100, 10100), "");                      // the absence passed meanwhile: again from now
  COR_CHECK_STR(event("Gate", "x", 200), "");
  COR_CHECK_STR(event("Badge", "x", 300), "");
  done();
}

COR_TEST(statePendingAndWindow)
{
  char* rules = format("%s,%s,%s", rule("one", "\"a\"", ""), rule("two", "{\"seq\":[\"a\",\"a\"],\"within\":\"PT5S\"}", ",\"supersedes\":[\"one\"]"), window("\"avg\":{\"gt\":20}"));

  rulesSet(rules, 0);
  event("Door", "x", 0);
  double v = 30;
  for (int ix = 0; ix < rP->watches; ix++)
  {
    if (strcmp(rP->watchV[ix].type, "Oven") == 0)
      patternsEvent(psP, rP, ix, "s1", &v, 0, fire, NULL);
  }
  COR_CHECK_STR(fired(), "w(s1)");
  CorNode* stateP = saved(1000, 1000000);
  done();

  COR_CHECK_INT(loadAdopt(stateP, rules, 0, 1000000), 3);
  COR_CHECK_STR(timers(4000, 9000), "one(x)");                // pending at 5000 - 1000; the window held already: no fire
  double a = 0;
  COR_CHECK(patternsAggregate(psP, &rP->ruleV[2], "", &a));
  COR_CHECK_INT(a, 30);
  done();

  COR_CHECK_INT(loadAdopt(stateP, rules, 0, 1010000), 3);
  COR_CHECK_STR(timers(0, 0), "");                            // ten seconds later: the waiting fire is dropped
  done();
}

COR_TEST(stateNotOne)
{
  psP = patternsNew(0, NULL);
  COR_CHECK_INT(patternsLoad(psP, tree("[]"), 0, 0), -1);
  COR_CHECK_INT(patternsLoad(psP, tree("{\"version\":2,\"rules\":[]}"), 0, 0), -1);
  COR_CHECK_INT(patternsLoad(psP, tree("{\"version\":1,\"rules\":1}"), 0, 0), -1);
  COR_CHECK_INT(patternsLoad(psP, tree("{\"version\":1,\"rules\":[{\"id\":\"r\"},{\"id\":\"r\",\"when\":\"\",\"parts\":[{}]}]}"), 0, 0), 1);
  patternsFree(psP);
  psP = NULL;
  patternsFree(NULL);
}

//
// A state file damaged: a step the rule does not have, a partition twice, members of other types
//
COR_TEST(stateDamaged)
{
  char* rules = format("%s,%s", rule("s", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT10S\"}", ""), rule("r", "{\"repeat\":\"c\",\"min\":3,\"within\":\"PT10S\"}", ""));

  rulesSet(rules, 0);
  const char* whenS = corTreeLookup(saved(0, 1)->value.head->next->next->value.head, "when")->value.s;
  const char* whenR = corTreeLookup(saved(0, 1)->value.head->next->next->value.head->next, "when")->value.s;
  if (strstr(whenS, "repeat") != NULL)
  {
    const char* t = whenS;
    whenS = whenR;
    whenR = t;
  }
  COR_CHECK(strstr(whenS, "seq") != NULL);
  done();

  CorNode* whenSP = tree("[\"\"]");
  CorNode* whenRP = tree("[\"\"]");
  whenSP->value.head->value.s = (char*) whenS;
  whenRP->value.head->value.s = (char*) whenR;
  const char* sText = text(whenSP->value.head);
  const char* rText = text(whenRP->value.head);

  CorNode* stateP = tree(format("{\"version\":1,\"rules\":["
    "{\"id\":\"s\",\"when\":%s,\"parts\":[{\"key\":\"x\",\"partials\":[[1000,1000000,\"0\"],[1000,-1,\"0\"],[1000,1,2],[1000,2,\"0\"],7,[1000,1,\"0\"]],"
      "\"ring\":[[1000,1.5],[\"x\",2]],\"sum\":7}]},"
    "{\"id\":\"r\",\"when\":%s,\"parts\":[{\"key\":\"x\",\"times\":[1000]},{\"key\":\"x\",\"times\":[1000,1001,1002,\"y\",1003,1004,1005,1006]}]}]}",
    sText, rText));

  COR_CHECK_INT(loadAdopt(stateP, rules, 0, 1007), 2);
  COR_CHECK_STR(event("Badge", "x", 0), "r(x)");              // of the eight times, the newest three count
  COR_CHECK_STR(event("Gate", "x", 1), "s(x)");               // of the five matches, the good one goes on
  done();
}



// -----------------------------------------------------------------------------
//
// Out of memory: the rule, or the event, does without; the next one is as before
//
static int allocsLeft;

static void* callocFails(size_t n, size_t size)       { return (allocsLeft-- > 0) ? __real_calloc(n, size) : NULL; }
static char* strdupFails(const char* s)               { return (allocsLeft-- > 0) ? __real_strdup(s) : NULL; }
static void* reallocFails(void* p, size_t size)       { (void) p; (void) size; return NULL; }
static void* mallocFails(size_t size)                 { (void) size; return NULL; }

COR_TEST(noMemoryForAState)
{
  CepRules* newP = rulesOf(format("[%s]", rule("r", "{\"repeat\":\"a\",\"min\":2,\"within\":\"PT1S\"}", "")));

  for (int ix = 0; ix < 5; ix++)                 // the array, the state, its id, its 'when'
  {
    psP = patternsNew(1, NULL);
    rP  = newP;

    allocsLeft = ix;
    if (ix < 3)
      callocMock = callocFails;
    if ((ix == 2) || (ix == 3) || (ix == 4))
    {
      allocsLeft = ix - 2;
      callocMock = NULL;
      strdupMock = strdupFails;
    }
    patternsAdopt(psP, rP, 0);
    callocMock = NULL;
    strdupMock = NULL;

    event("Door", "x", 0);
    COR_CHECK_STR(event("Door", "x", 1), (ix == 4) ? "r(x)" : "");
    COR_CHECK_STR(timers(1, 0), "");

    patternsAdopt(psP, rP, 0);                   // memory again
    event("Door", "x", 0);
    COR_CHECK_STR(event("Door", "x", 1), "r(x)");
    patternsFree(psP);
  }
  psP = NULL;
  rulesFree(newP);
  rP = NULL;

  callocMock = callocFails;
  allocsLeft = 0;
  COR_CHECK(patternsNew(0, NULL) == NULL);
}

COR_TEST(noMemoryForAChangedWhen)
{
  rulesSet(rule("r", "\"a\"", ""), 0);

  CepRules* newP = rulesOf(format("[%s]", rule("r", "{\"repeat\":\"a\",\"min\":2,\"within\":\"PT1S\"}", "")));
  strdupMock = strdupFails;
  allocsLeft = 0;
  patternsAdopt(psP, newP, 0);
  strdupMock = NULL;
  rulesFree(rP);
  rP = newP;
  event("Door", "x", 0);
  COR_CHECK_STR(event("Door", "x", 0), "");
  done();
}

COR_TEST(noMemoryForAnEvent)
{
  rulesSet(rule("r", "{\"repeat\":\"a\",\"min\":2,\"within\":\"PT1S\"}", ""), 0);

  for (int ix = 0; ix < 3; ix++)                 // the event's own array, the partition, its key
  {
    if (ix < 2)
      callocMock = callocFails;
    else
      strdupMock = strdupFails;
    allocsLeft = (ix < 2) ? ix : 0;
    COR_CHECK_STR(event("Door", "x", 0), "");
    callocMock = NULL;
    strdupMock = NULL;
  }
  reallocMock = reallocFails;
  COR_CHECK_STR(event("Door", "x", 0), "");
  reallocMock = NULL;
  COR_CHECK_STR(event("Door", "x", 0), "");      // the first one taken
  COR_CHECK_STR(event("Door", "x", 0), "r(x)");
  done();
}

COR_TEST(noMemoryForAWindow)
{
  rulesSet(window("\"count\":{\"ge\":1}"), 0);
  mallocMock = mallocFails;
  COR_CHECK_STR(value(1, 0), "");
  mallocMock = NULL;
  COR_CHECK_STR(value(1, 0), "w(s1)");
  done();
}

COR_TEST(noMemoryForSuperseded)
{
  rulesSet(format("%s,%s", rule("one", "\"a\"", ""), rule("two", "{\"seq\":[\"a\",\"a\"],\"within\":\"PT0.5S\"}", ",\"supersedes\":[\"one\"]")), 0);
  callocMock = callocFails;
  allocsLeft = 2;                                // two's partition, not one's
  COR_CHECK_STR(event("Door", "x", 0), "");
  callocMock = NULL;
  COR_CHECK_STR(timers(9000, 0), "");
  done();
}

COR_TEST(noMemoryForTheStateRead)
{
  CorNode* stateP = tree("{\"version\":1,\"rules\":[{\"id\":\"r\",\"when\":\"w\",\"parts\":[{\"key\":\"x\"}]}]}");

  psP = patternsNew(0, NULL);
  callocMock = callocFails;
  allocsLeft = 0;
  COR_CHECK_INT(patternsLoad(psP, stateP, 0, 0), 0);
  callocMock = NULL;
  patternsFree(psP);
  psP = NULL;
}

COR_TEST(rulesOfAnotherGeneration)
{
  rulesSet(rule("r", "\"a\"", ""), 0);
  CepRules* twoP = rulesOf(format("[%s,%s]", rule("r", "\"a\"", ""), rule("s", "\"a\"", "")));

  patternsEvent(psP, twoP, 0, "x", NULL, 0, fire, NULL);   // not adopted: its states are not there
  COR_CHECK_STR(fired(), "");
  COR_CHECK_INT(patternsTimers(psP, twoP, 0, fire, NULL), 0);
  COR_CHECK_INT(patternsTimers(psP, NULL, 0, fire, NULL), 0);
  rulesFree(twoP);
  done();
}



// -----------------------------------------------------------------------------
//
// Every entity of the type seen: those with nothing open are not kept
//
static int partitions(void)
{
  int n = 0;
  for (CorNode* pP = corTreeLookup(corTreeLookup(patternsSave(psP, testAlloc(), 0, 0), "rules")->value.head, "parts")->value.head; pP != NULL; pP = pP->next)
    ++n;
  return n;
}

COR_TEST(manyEntities)
{
  static const char* const patternV[] = { "{\"seq\":[\"a\",\"b\"],\"within\":\"PT1S\"}", "{\"all\":[\"a\",\"b\"],\"within\":\"PT1S\"}",
                                          "{\"repeat\":\"a\",\"min\":3,\"within\":\"PT1S\"}", "{\"absent\":\"b\",\"for\":\"PT1S\",\"after\":\"a\"}" };

  for (int px = 0; px < 4; px++)
  {
    rulesSet(rule("r", patternV[px], ""), 0);
    for (int ix = 0; ix < 5000; ix++)
    {
      event("Door", format("d%d", ix), ix * 10);
      if (px == 3)
        event("Gate", format("d%d", ix), ix * 10);
    }
    COR_CHECK(partitions() <= 1000);
    if (px == 2)
      event("Door", "d4990", 50000);
    COR_CHECK_STR(event((px == 2) ? "Door" : "Gate", "d4990", 50000), (px == 3) ? "" : "r(d4990)");   // one still open
    done();
  }
}

COR_TEST(manyEntitiesOpen)                       // nothing idle: 100 MiB of them, the ones made first dropped
{
  char* kb100 = repeat("x", 100 * 1024);

  logCatch();
  rulesSet(rule("r", "{\"seq\":[\"a\",\"b\"],\"within\":\"PT1H\"}", ""), 0);
  for (int ix = 0; ix < 800; ix++)
    event("Door", format("%d%s", ix, kb100), ix);
  COR_CHECK(partitions() < 400);
  COR_CHECK(logHas("rule r: matches open for too many entities - the "));
  COR_CHECK(patternsDropped(psP, "r") > 400);
  COR_CHECK_STR(event("Gate", format("0%s", kb100), 1000), "");
  COR_CHECK(event("Gate", format("799%s", kb100), 1000)[0] == 'r');
  done();
}
