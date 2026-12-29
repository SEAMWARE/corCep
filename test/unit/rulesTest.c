//
// FILE            rulesTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Rule entities read: what each member may be, and why a rule is left out
//
#include <string.h>                              // strcmp, strstr

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corTree/corTreeBuilder.h"              // corTreeArray

#include "corCep.h"
#include "cepTransport.h"
#include "mocks.h"
#include "unitHelp.h"



#define ACTION "[{\"entity\":\"urn:ngsi-ld:Light:desk\",\"set\":{\"on\":true}}]"
#define EVENTS "\"events\":[{\"event\":\"a\",\"entity\":\"urn:ngsi-ld:Door:1\",\"attribute\":\"open\"}," \
               "{\"event\":\"b\",\"type\":\"Door\",\"attribute\":\"open\"},{\"event\":\"c\",\"type\":\"Badge\",\"attribute\":\"seen\"}]"



// -----------------------------------------------------------------------------
//
// ruleWhy - why a rule with this 'when' and this 'then' is left out; "": it is not. more: other members
//
static const char* ruleWhy(const char* when, const char* then, const char* more)
{
  CepRules* rP = rulesOf(format("[{\"id\":\"urn:ngsi-ld:Rule:r\",\"type\":\"Rule\",\"when\":{\"json\":%s},\"then\":{\"json\":%s}%s}]", when, then, more));
  int       n  = rP->rules;

  rulesFree(rP);
  return (leftOuts == 0) && (n == 1) ? "" : (leftOutWhy != NULL) ? leftOutWhy : "skipped";
}

static const char* whenWhy(const char* when)       { return ruleWhy(when, ACTION, ""); }
static const char* patternWhy(const char* pattern) { return whenWhy(format("{%s,\"pattern\":%s}", EVENTS, pattern)); }
static const char* ifWhy(const char* cond)         { return whenWhy(format("{%s,\"pattern\":\"a\",\"if\":%s}", EVENTS, cond)); }
static const char* thenWhy(const char* then)       { return ruleWhy("{" EVENTS ",\"pattern\":\"a\"}", then, ""); }

typedef struct Case
{
  const char* text;
  const char* why;                               // the start of it; "": taken
} Case;

static void casesCheck(const char* (*fn)(const char*), const Case* caseV, int cases, const char* file)
{
  for (int ix = 0; ix < cases; ix++)
  {
    const char* why = fn(caseV[ix].text);
    bool        ok  = (caseV[ix].why[0] == 0) ? (why[0] == 0) : (strncmp(why, caseV[ix].why, strlen(caseV[ix].why)) == 0);

    corUnitTestCheck(ok, format("%s: '%s', not '%s'", caseV[ix].text, why, caseV[ix].why), file, __LINE__);
  }
}

#define CASES(fn, ...)                                                  \
  do                                                                    \
  {                                                                     \
    static const Case caseV[] = { __VA_ARGS__ };                        \
    casesCheck(fn, caseV, sizeof(caseV) / sizeof(caseV[0]), __FILE__);  \
  } while (0)



// -----------------------------------------------------------------------------
//
// when
//
COR_TEST(whenForms)
{
  CASES(whenWhy,
    { "{\"entity\":\"urn:ngsi-ld:Door:1\",\"attribute\":\"open\"}",                     "" },
    { "{\"entity\":\"door1\",\"type\":\"Door\",\"attribute\":\"open\",\"where\":\"open==true\"}", "" },
    { "[]",                                                                             "'when' - an object" },
    { "{\"attribute\":\"open\"}",                                                       "'when' names no 'entity' and no 'type'" },
    { "{\"entity\":\"urn:ngsi-ld:Door:1\"}",                                            "'when' names no 'attribute'" },
    { "{\"entity\":\"door1\",\"attribute\":\"open\"}",                                  "'when' names an entity whose id holds no type" },
    { "{\"entity\":\"urn:ngsi-ld:Door\",\"attribute\":\"open\"}",                       "'when' names an entity whose id holds no type" },
    { "{\"entity\":\"urn:ngsi-ld::1\",\"attribute\":\"open\"}",                         "'when' names an entity whose id holds no type" },
    { "{\"type\":\"Door\",\"attribute\":\"open\",\"where\":\"\"}",                      "'when': 'where' - an NGSI-LD q, a string" },
    { "{\"type\":\"Door\",\"attribute\":\"open\",\"where\":1}",                         "'when': 'where' - an NGSI-LD q, a string" },
    { "{\"pattern\":\"a\"}",                                                            "'when': a 'pattern' needs 'events'" },
    { "{\"events\":[]}",                                                                "'when': 'events' - a list of events" },
    { "{\"events\":{}}",                                                                "'when': 'events' - a list of events" },
    { "{\"events\":[1]}",                                                               "event 1 of 'events' - an object" },
    { "{\"events\":[{\"type\":\"Door\",\"attribute\":\"open\"}]}",                      "" },
    { "{" EVENTS "}",                                                                   "'when': 3 events need a 'pattern'" },
    { "{\"events\":[{\"type\":\"Door\",\"attribute\":\"open\"},{\"type\":\"Gate\",\"attribute\":\"open\"}],\"pattern\":\"open\"}",
                                                                                        "'events': two events named 'open'" },
    { "{" EVENTS ",\"pattern\":1}",                                                     "'pattern' - an event name or an object" },
    { "{" EVENTS ",\"pattern\":\"d\"}",                                                 "the pattern names 'd' - no such event in 'events'" });
}

COR_TEST(patterns)
{
  CASES(patternWhy,
    { "{\"any\":[\"a\",\"c\"]}",                                              "" },
    { "{\"none\":\"a\"}",                                                     "'pattern' names no kind" },
    { "{\"any\":\"a\"}",                                                      "'any' - a list of event names" },
    { "{\"any\":[]}",                                                         "'any' - a list of event names" },
    { "{\"any\":[1]}",                                                        "'any' - a list of event names" },
    { "{\"any\":[\"a\",\"a\"]}",                                              "'any' names 'a' twice" },
    { "{\"any\":[\"d\"]}",                                                    "the pattern names 'd'" },
    { "{\"seq\":[\"a\",\"a\"],\"within\":\"PT1S\"}",                          "" },
    { "{\"seq\":[\"a\"],\"within\":\"PT1S\"}",                                "'seq' - two steps or more" },
    { "{\"seq\":[\"a\",\"b\"]}",                                              "'seq' needs 'within'" },
    { "{\"all\":[\"a\",\"b\"],\"within\":5}",                                 "'all' needs 'within'" },
    { "{\"all\":[\"a\",\"b\"],\"within\":\"PT1S\",\"after\":\"c\"}",          "'after' - with 'absent' only" },
    { "{\"repeat\":[\"a\"]}",                                                 "'repeat' - an event name" },
    { "{\"repeat\":\"d\"}",                                                   "the pattern names 'd'" },
    { "{\"repeat\":\"a\",\"within\":\"PT1S\"}",                               "'repeat' needs 'min' - a number, 2 to 1000" },
    { "{\"repeat\":\"a\",\"within\":\"PT1S\",\"min\":1}",                     "'repeat' needs 'min' - a number, 2 to 1000" },
    { "{\"repeat\":\"a\",\"within\":\"PT1S\",\"min\":1001}",                  "'repeat' needs 'min' - a number, 2 to 1000" },
    { "{\"repeat\":\"a\",\"within\":\"PT1S\",\"min\":1000}",                  "" },
    { "{\"absent\":\"a\"}",                                                   "'absent' needs 'for'" },
    { "{\"absent\":\"a\",\"for\":\"PT1M\",\"after\":\"a\"}",                  "'absent': 'after' - the name of another event" },
    { "{\"absent\":\"a\",\"for\":\"PT1M\",\"after\":1}",                      "'absent': 'after' - the name of another event" },
    { "{\"absent\":\"a\",\"for\":\"PT1M\",\"after\":\"d\"}",                  "the pattern names 'd'" },
    { "{\"absent\":\"a\",\"for\":\"PT1M\",\"after\":\"b\"}",                  "" },
    { "{\"window\":\"a\"}",                                                   "'window' needs 'for'" },
    { "{\"window\":\"a\",\"for\":\"PT1M\"}",                                  "'window' needs an aggregate" },
    { "{\"window\":\"a\",\"for\":\"PT1M\",\"avg\":{\"gt\":1},\"max\":{\"gt\":1}}", "'window': one aggregate - 'avg' and 'max'" },
    { "{\"window\":\"a\",\"for\":\"PT1M\",\"avg\":1}",                        "'avg' - { \"gt\"" },
    { "{\"window\":\"a\",\"for\":\"PT1M\",\"avg\":{}}",                       "'avg' - { \"gt\"" },
    { "{\"window\":\"a\",\"for\":\"PT1M\",\"avg\":{\"above\":1}}",            "'avg' - { \"gt\"" },
    { "{\"window\":\"a\",\"for\":\"PT1M\",\"avg\":{\"gt\":\"1\"}}",           "'avg' - { \"gt\"" },
    { "{\"window\":\"a\",\"for\":\"PT1M\",\"count\":{\"ge\":1,\"le\":2.5}}",  "" });
}

//
// The steps of an 'all' are the bits of a 64-bit number
//
COR_TEST(allOf65)
{
  char* events = format("%s", "");
  char* names  = format("%s", "");

  for (int ix = 0; ix < 65; ix++)
  {
    events = format("%s%s{\"event\":\"e%d\",\"type\":\"Door\",\"attribute\":\"a%d\"}", events, (ix == 0) ? "" : ",", ix, ix);
    names  = format("%s%s\"e%d\"", names, (ix == 0) ? "" : ",", ix);
    if (ix == 63)
      COR_CHECK_STR(whenWhy(format("{\"events\":[%s],\"pattern\":{\"all\":[%s],\"within\":\"PT1S\"}}", events, names)), "");
  }
  COR_CHECK_STR(whenWhy(format("{\"events\":[%s],\"pattern\":{\"all\":[%s],\"within\":\"PT1S\"}}", events, names)), "'all' - 64 steps at most");
  COR_CHECK_STR(whenWhy(format("{\"events\":[%s],\"pattern\":{\"seq\":[%s],\"within\":\"PT1S\"}}", events, names)), "");
}

COR_TEST(schedules)
{
  CASES(whenWhy,
    { "{\"pattern\":{\"cron\":\"0 7 * * 1-5\"}}",                             "" },
    { "{\"pattern\":{\"cron\":7}}",                                           "'cron' - a string" },
    { "{\"pattern\":{\"cron\":\"0 7 * *\"}}",                                 "'cron' - 5 fields" },
    { "{\"pattern\":{\"cron\":\"0 0 30 2 *\"}}",                              "the schedule never fires" },
    { "{\"pattern\":{\"at\":\"07:00\"}}",                                     "" },
    { "{\"pattern\":{\"at\":\"07:00:30\",\"offset\":\"-PT30M\"}}",            "" },
    { "{\"pattern\":{\"at\":\"7:00\"}}",                                      "'at' - \"HH:MM\"" },
    { "{\"pattern\":{\"at\":\"24:00\"}}",                                     "'at' - \"HH:MM\"" },
    { "{\"pattern\":{\"at\":\"07:00:30x\"}}",                                 "'at' - \"HH:MM\"" },
    { "{\"pattern\":{\"at\":\"07:00\",\"offset\":30}}",                       "'offset' - an ISO 8601 duration" },
    { "{\"pattern\":{\"at\":\"07:00\",\"offset\":\"-30M\"}}",                 "'offset' - an ISO 8601 duration" },
    { "{\"pattern\":{\"at\":\"sunset\"}}",                                    "'at': 'sunset' needs the Rule's 'location'" },
    { "{\"pattern\":{\"at\":\"sunrise\"}}",                                   "'at': 'sunrise' needs the Rule's 'location'" });

  const char* sun = "{\"pattern\":{\"at\":\"sunset\"}}";
  COR_CHECK_STR(ruleWhy(sun, ACTION, ",\"location\":{\"type\":\"Point\",\"coordinates\":[-3.7,40]}"), "");
  COR_CHECK_STR(ruleWhy(sun, ACTION, ",\"location\":{\"type\":\"Point\",\"coordinates\":[-3.7,91]}"), "'location' - [ longitude -180..180, latitude -90..90 ]");
  COR_CHECK(strstr(ruleWhy(sun, ACTION, ",\"location\":{\"type\":\"LineString\",\"coordinates\":[[1,2],[3,4]]}"), "a Point") != NULL);
  COR_CHECK(strstr(ruleWhy(sun, ACTION, ",\"location\":{\"type\":\"Point\",\"coordinates\":[\"1\",2]}"), "a Point") != NULL);
  COR_CHECK_STR(ruleWhy(sun, ACTION, ",\"location\":{\"type\":\"Point\",\"coordinates\":[0,90]}"),
                "the schedule never fires (within 5 years for 'cron', a year for 'at')");
}

COR_TEST(supersedes)
{
  CASES(whenWhy,
    { "{" EVENTS ",\"pattern\":\"a\",\"supersedes\":[\"urn:ngsi-ld:Rule:x\"]}",                                     "'supersedes' - with a 'seq'" },
    { "{" EVENTS ",\"pattern\":{\"seq\":[\"a\",\"a\"],\"within\":\"PT1S\"},\"supersedes\":\"x\"}",                  "'supersedes' - a list of Rule ids" },
    { "{" EVENTS ",\"pattern\":{\"seq\":[\"a\",\"a\"],\"within\":\"PT1S\"},\"supersedes\":[]}",                     "'supersedes' - a list of Rule ids" },
    { "{" EVENTS ",\"pattern\":{\"seq\":[\"a\",\"a\"],\"within\":\"PT1S\"},\"supersedes\":[1]}",                    "'supersedes' - a list of Rule ids" },
    { "{" EVENTS ",\"pattern\":{\"seq\":[\"a\",\"a\"],\"within\":\"PT1S\"},\"supersedes\":[\"urn:ngsi-ld:Rule:x\"]}", "" });
}

COR_TEST(durations)
{
  long long ms;

  COR_CHECK(durationParse("P1DT2H3M4.5S", &ms));
  COR_CHECK_INT(ms, 93784500);

  static const char* bad[] = { "", "1S", "P", "PT", "PT1", "PT1X", "P1H", "P1M", "P1S", "PT1D", "PTT1S", "PT-1S", "PT0S", "PT0.0001S", "PTS" };
  for (int ix = 0; ix < (int) (sizeof(bad) / sizeof(bad[0])); ix++)
    corUnitTestCheck(durationParse(bad[ix], &ms) == false, bad[ix], __FILE__, __LINE__);
  COR_CHECK(durationParse(NULL, &ms) == false);
}



// -----------------------------------------------------------------------------
//
// if
//
COR_TEST(conditions)
{
  #define LEAF "{\"entity\":\"urn:ngsi-ld:Building:hq\",\"q\":\"occupied==true\"}"
  CASES(ifWhy,
    { LEAF,                                                 "" },
    { "[" LEAF "," LEAF "]",                                "" },
    { "{\"any\":[" LEAF ",[" LEAF "]]}",                    "" },
    { "{\"type\":\"Building\",\"q\":\"occupied==true\"}",   "" },
    { "1",                                                  "'if' - { \"entity\" or \"type\", \"q\" }" },
    { "{\"entity\":\"urn:ngsi-ld:Building:hq\"}",           "'if' - { \"entity\" or \"type\", \"q\" }" },
    { "{\"q\":\"occupied==true\"}",                         "'if' - { \"entity\" or \"type\", \"q\" }" },
    { "{\"entity\":\"hq\",\"q\":\"occupied==true\"}",       "'if' names an entity whose id holds no type" },
    { "[" LEAF ",[]]",                                      "'if' - an empty list inside a condition" },
    { "{\"all\":[]}",                                       "'if' - \"all\" is a list of one condition at least" },
    { "{\"any\":1}",                                        "'if' - \"any\" is a list of one condition at least" },
    { "{\"any\":[1]}",                                      "'if' - { \"entity\" or \"type\", \"q\" }" },
    { "{\"any\":[" LEAF "],\"all\":[" LEAF "]}",            "'if' - \"all\" and \"any\" in one condition" },
    { "{\"any\":[" LEAF "],\"q\":\"a\"}",                   "'if' - \"any\" with other members" },
    { "{\"any\":[" LEAF "],\"not\":1}",                     "'if' - \"any\" with other members" });

  COR_CHECK_STR(ifWhy(format("%s%s%s", repeat("{\"any\":[", 16), LEAF, repeat("]}", 16))), "");
  COR_CHECK_STR(ifWhy(format("%s%s%s", repeat("{\"any\":[", 17), LEAF, repeat("]}", 17))), "'if' - groups nested more than 16 deep");
}



// -----------------------------------------------------------------------------
//
// then, else
//
COR_TEST(actions)
{
  CASES(thenWhy,
    { "{}",                                                                       "'then' - a list of actions" },
    { "[]",                                                                       "'then' - a list of actions" },
    { "[1]",                                                                      "an action - an object" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\"}]",                                    "an action is one of 'set'" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"set\":{\"on\":true},\"toggle\":\"on\"}]", "an action is one of 'set'" },
    { "[{\"set\":{\"on\":true}}]",                                                "an action names its target" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"type\":\"Light\",\"set\":{\"on\":true}}]", "an action names its target" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"q\":\"on==true\",\"set\":{\"on\":true}}]", "an action's 'q' - with 'type' only" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"until\":\"b\",\"set\":{\"on\":true}}]", "'until' - with 'step' only" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"set\":{}}]",                         "'set' - an object of attributes and values" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"set\":1}]",                          "'set' - an object of attributes and values" },
    { "[{\"entity\":\"urn:ngsi-ld:Light:1\",\"toggle\":\"on\"}]",                  "" },
    { "[{\"delete\":\"urn:ngsi-ld:Alarm:1\"}]",                                   "" },
    { "[{\"delete\":\"urn:ngsi-ld:Alarm:1\",\"type\":\"Alarm\"}]",                "'delete': \"<id>\" names its target" },
    { "[{\"delete\":false,\"type\":\"Alarm\"}]",                                  "'delete' - true (the target" },
    { "[{\"delete\":true,\"type\":\"Alarm\",\"q\":\"old==true\"}]",               "" },
    { "[{\"create\":{\"type\":\"Alarm\"}}]",                                      "" },
    { "[{\"create\":{\"type\":\"Alarm\"},\"entity\":\"urn:ngsi-ld:Alarm:1\"}]",   "'create' makes its entity" },
    { "[{\"create\":1}]",                                                         "'create' - an object" },
    { "[{\"create\":{\"type\":\"\"}}]",                                           "'create' - the entity needs a \"type\"" },
    { "[{\"create\":{\"level\":1}}]",                                             "'create' - the entity needs a \"type\"" },
    { "[{\"create\":{\"type\":\"Alarm\",\"id\":\"alarm1\"}}]",                    "'create' - \"id\" is a URI" });
}

#define STEP(members) "[{\"type\":\"Light\",\"step\":{" members "}}]"
#define LEVEL         "\"attribute\":\"level\",\"by\":5"

COR_TEST(steps)
{
  CASES(thenWhy,
    { STEP(LEVEL ",\"every\":\"PT0.05S\",\"min\":0,\"max\":99.5,\"for\":\"PT1M\""), "" },
    { STEP("\"by\":5,\"every\":\"PT1S\""),                                        "'step' needs 'attribute' and 'by'" },
    { STEP("\"attribute\":\"level\",\"by\":0,\"every\":\"PT1S\""),                "'step' needs 'attribute' and 'by'" },
    { STEP("\"attribute\":\"level\",\"by\":\"5\",\"every\":\"PT1S\""),            "'step' needs 'attribute' and 'by'" },
    { "[{\"type\":\"Light\",\"step\":5}]",                                         "'step' needs 'attribute' and 'by'" },
    { STEP(LEVEL),                                                                "'step' needs 'every'" },
    { STEP(LEVEL ",\"every\":\"PT0.04S\""),                                       "'step' needs 'every'" },
    { STEP(LEVEL ",\"every\":\"PT1S\",\"for\":\"1 minute\""),                     "'step': 'for' - an ISO 8601 duration" },
    { "[{\"type\":\"Light\",\"until\":\"a\",\"step\":{" LEVEL ",\"every\":\"PT1S\"}}]", "'until' names 'a', an event of the pattern" },
    { "[{\"type\":\"Light\",\"until\":\"d\",\"step\":{" LEVEL ",\"every\":\"PT1S\"}}]", "'until' names 'd' - no such event" },
    { "[{\"type\":\"Light\",\"q\":\"room==${a.value}\",\"step\":{" LEVEL ",\"every\":\"PT1S\"}}]", "a 'step' with ${...} in its target - not yet" });

  //
  // Two steps until the same event: watched once
  //
  #define UNTIL "{\"type\":\"Light\",\"until\":\"c\",\"step\":{" LEVEL ",\"every\":\"PT1S\"}}"
  CepRules* rP = rulesOf("[{\"id\":\"urn:ngsi-ld:Rule:r\",\"when\":{\"json\":{" EVENTS ",\"pattern\":\"a\"}},\"then\":{\"json\":[" UNTIL "," UNTIL "]}}]");
  COR_CHECK_INT(rP->rules, 1);
  COR_CHECK_INT(rP->ruleV[0].untils, 1);
  COR_CHECK_INT(rP->ruleV[0].actionV[1].until, 0);
  COR_CHECK_INT(rP->watches, 2);
  rulesFree(rP);
}

COR_TEST(elseNeedsIf)
{
  const char* withIf = "{" EVENTS ",\"pattern\":\"a\",\"if\":" LEAF "}";

  COR_CHECK_STR(ruleWhy(withIf, ACTION, ",\"else\":{\"json\":" ACTION "}"), "");
  COR_CHECK_STR(ruleWhy(withIf, ACTION, ",\"else\":{\"json\":[]}"), "'else' - a list of actions");
  COR_CHECK_STR(ruleWhy(withIf, ACTION, ",\"else\":" ACTION), "'else' - a list of actions");
  COR_CHECK(strstr(ruleWhy("{" EVENTS ",\"pattern\":\"a\"}", ACTION, ",\"else\":{\"json\":" ACTION "}"), "'else' without an 'if'") != NULL);
}



// -----------------------------------------------------------------------------
//
// tenant, enabled, id
//
COR_TEST(ruleTenants)
{
  const char* when = "{" EVENTS ",\"pattern\":\"a\"}";

  cep.rulesTenant = "cep";
  COR_CHECK_STR(ruleWhy(when, ACTION, ",\"tenant\":\"north\""), "");
  COR_CHECK_STR(ruleWhy(when, ACTION, ",\"tenant\":[\"north\",1]"), "'tenant': an Array of String - 1 is not one");
  COR_CHECK_STR(ruleWhy(when, ACTION, ",\"tenant\":7"), "'tenant': a String, or an Array of String");
  COR_CHECK_STR(ruleWhy(when, ACTION, ",\"tenant\":[]"), "'tenant': an empty list - the rule would run nowhere");
  COR_CHECK_STR(ruleWhy(when, ACTION, ",\"tenant\":[\"north\",\"CEP\"]"), "'tenant': 'CEP' is the rules tenant - no rule runs there");

  CepRules* rP = rulesOf("[{\"id\":\"urn:ngsi-ld:Rule:r\",\"tenant\":[\"North\",\"\"],\"when\":{\"json\":{" EVENTS ",\"pattern\":\"a\"}},\"then\":{\"json\":" ACTION "}}]");
  COR_CHECK(ruleApplies(&rP->ruleV[0], "north"));
  COR_CHECK(ruleApplies(&rP->ruleV[0], ""));
  COR_CHECK(ruleApplies(&rP->ruleV[0], "south") == false);
  COR_CHECK(ruleApplies(&rP->ruleV[0], NULL));
  rulesFree(rP);
}

COR_TEST(rulesSkipped)
{
  CepRules* rP = rulesOf("[{\"type\":\"Rule\"},{\"id\":\"urn:ngsi-ld:Rule:off\",\"enabled\":false}]");

  COR_CHECK_INT(rP->rules, 0);
  COR_CHECK_INT(leftOuts, 1);
  COR_CHECK_STR(leftOutWhy, "a rule without an 'id'");
  rulesFree(rP);

  COR_CHECK(rulesOf("{}") == NULL);
  rulesFree(NULL);

  logCatch();                                    // no callback: the rule left out is logged
  rulesFree(rulesParse(tree("[{\"id\":\"urn:ngsi-ld:Rule:r\"}]"), 0, NULL, NULL));
  COR_CHECK(logHas("rule urn:ngsi-ld:Rule:r left out: 'when' - an object"));
}

//
// 40 rules on 40 entities, two on each attribute's one watch: a subscription for each, not for a rule
//
COR_TEST(watchesShared)
{
  char* rules = "";

  for (int ix = 0; ix < 40; ix++)
    rules = format("%s%s{\"id\":\"urn:ngsi-ld:Rule:%d\",\"fired\":%d,\"firedElse\":2,\"when\":{\"json\":{\"type\":\"Door\",\"attribute\":\"a%d\"}},\"then\":{\"json\":" ACTION "}}",
                   rules, (ix == 0) ? "" : ",", ix, ix, ix / 2);

  CepRules* rP = rulesOf(format("[%s]", rules));
  COR_CHECK_INT(rP->rules, 40);
  COR_CHECK_INT(rP->watches, 20);
  COR_CHECK_INT(rP->ruleV[39].eventV[0].watch, 19);
  COR_CHECK_STR(rP->watchV[0].attribute, "a0");
  COR_CHECK_INT(rP->ruleV[39].firedBase, 39);
  COR_CHECK_INT(rP->ruleV[39].firedElseBase, 2);
  rulesFree(rP);
}

static void* noMemory(size_t n, size_t size) { (void) n; (void) size; return NULL; }

COR_TEST(rulesNoMemory)
{
  CorNode* listP = tree("[]");

  callocMock = noMemory;
  COR_CHECK(rulesParse(listP, 0, NULL, NULL) == NULL);
}



// -----------------------------------------------------------------------------
//
// rulesLoad - the broker's answers
//
static int         answerStatus;
static const char* answerBody;
static bool        answered;

static bool answer(CorAlloc* allocP, const char* path, const char* query, CepResponse* respP)
{
  (void) allocP;
  COR_CHECK_STR(path, "/entities");
  COR_CHECK_STR(query, "type=Rule&options=keyValues&limit=1000&offset=0");
  COR_CHECK_STR(cepTenantNow, "cep");
  respP->status = answerStatus;
  respP->text   = (char*) answerBody;
  respP->body   = (answerBody != NULL) ? tree(answerBody) : NULL;
  strcpy(respP->error, "connection refused");
  return answered;
}

static int loaded(bool got, int status, const char* body)
{
  CepTransport transport = { .get = answer };

  cepTransport    = &transport;
  cep.rulesTenant = "cep";
  answered        = got;
  answerStatus    = status;
  answerBody      = body;
  logClear();
  logCatch();

  CepRules* rP = rulesLoad();
  int       n  = (rP != NULL) ? rP->rules : -1;

  if (rP != NULL)
    rulesFree(rP);
  return n;
}

COR_TEST(rulesRead)
{
  COR_CHECK_INT(loaded(true, 200, "[{\"id\":\"urn:ngsi-ld:Rule:r\",\"when\":{\"json\":{\"type\":\"Door\",\"attribute\":\"open\"}},\"then\":{\"json\":" ACTION "}}]"), 1);
  COR_CHECK(logHas("1 rule, 1 subscription\n"));
  COR_CHECK_INT(loaded(true, 404, "{\"type\":\"https://uri.etsi.org/ngsi-ld/errors/NonexistentTenant\"}"), 0);
  COR_CHECK_INT(loaded(true, 500, "{\"title\":\"broken\"}"), -1);
  COR_CHECK(logHas("the rules: GET /entities?type=Rule - {\"title\":\"broken\"}"));
  COR_CHECK_INT(loaded(true, 500, NULL), -1);
  COR_CHECK(logHas("no body"));
  COR_CHECK_INT(loaded(false, 0, NULL), -1);
  COR_CHECK(logHas("connection refused"));
  COR_CHECK_INT(loaded(true, 200, "{}"), -1);
  COR_CHECK(logHas("the broker's answer is not an array"));
}



// -----------------------------------------------------------------------------
//
// A duration no rule can wait for; a q nested so deep that its reader runs out of stack
//
COR_TEST(durationsNoneCanWait)
{
  static const char* const badV[]  = { "PTinfS", "PTnanS", "PT1e3S", "PT0x10S", "PT+1S", "P36526D", "PT999999999999999999999999H", "PT.S" };
  long long                ms;

  for (int ix = 0; ix < 8; ix++)
    corUnitTestCheck(durationParse(badV[ix], &ms) == false, badV[ix], __FILE__, __LINE__);
  COR_CHECK(durationParse("P36525D", &ms));
  COR_CHECK_INT(ms, 36525 * 86400000LL);
}

COR_TEST(nestedParentheses)
{
  #define DEEP(where, cond, q) rulesFree(rulesOf(format("[{\"id\":\"r\",\"when\":{\"json\":{\"type\":\"Door\",\"attribute\":\"open\",\"where\":\"%s\"," \
                               "\"if\":{\"type\":\"Hall\",\"q\":\"%s\"}}},\"then\":{\"json\":[{\"type\":\"Light\",\"q\":\"%s\",\"toggle\":\"on\"}]}}]", where, cond, q)))
  char* ok   = format("%sa==1%s", repeat("(", 64), repeat(")", 64));
  char* text = format("a==\\\"%s\\\\\\\"%s\\\"", repeat("(", 100), repeat("(", 100));
  char* deep = format("%sa==1%s", repeat("(", 65), repeat(")", 65));

  DEEP(ok, ok, ok);
  COR_CHECK_STR(leftOutWhy, NULL);
  DEEP(format("%s;%s", ok, ok), text, text);
  COR_CHECK_STR(leftOutWhy, NULL);
  DEEP(deep, ok, ok);
  COR_CHECK_STR(leftOutWhy, "'when': 'where' - parentheses more than 64 deep");
  DEEP(ok, deep, ok);
  COR_CHECK_STR(leftOutWhy, "'if' - a 'q' with parentheses more than 64 deep");
  DEEP(ok, ok, deep);
  COR_CHECK_STR(leftOutWhy, "an action's 'q' - parentheses more than 64 deep");
}
