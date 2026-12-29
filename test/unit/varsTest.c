//
// FILE            varsTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ${...} in an action: which names a rule may use, and what comes out for a fire
//
#include <string.h>                              // strstr, strlen

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



// -----------------------------------------------------------------------------
//
// ruleOf - one rule on event t (a temperature of any Oven) and event https://example.org/door.open, with this action
//
static CepRules* ruleOf(const char* pattern, const char* action)
{
  return rulesOf(format("[{\"id\":\"r\",\"when\":{\"json\":{\"events\":[{\"event\":\"t\",\"type\":\"Oven\",\"attribute\":\"temp\"},"
                        "{\"type\":\"Oven\",\"attribute\":\"https://example.org/door.open\"}],\"pattern\":%s}},\"then\":{\"json\":[%s]}}]", pattern, action));
}

#define ANY "{\"any\":[\"t\",\"https://example.org/door.open\"]}"

static const char* why(const char* pattern, const char* s)
{
  rulesFree(ruleOf(pattern, format("{\"type\":\"Panel\",\"set\":{\"text\":[\"%s\"]}}", s)));
  return (leftOutWhy != NULL) ? leftOutWhy : "";
}

COR_TEST(names)
{
  COR_CHECK_STR(why(ANY, "${entity} ${t.entity} ${t.value} ${https://example.org/door.open.value}"), "");
  COR_CHECK_STR(why(ANY, "no variable, $ {t} and $t"), "");
  COR_CHECK_STR(why(ANY, "${t"), "'${t' - a '${' without its '}'");
  COR_CHECK_STR(why(ANY, "${x}"), "'${x}' - ${entity}, or ${<event>.entity|value|avg|min|max|sum|count}");
  COR_CHECK_STR(why(ANY, "${u.value}"), "'${u.value}' - no event 'u' in the rule's pattern");
  COR_CHECK_STR(why(ANY, "${t.unit}"), "'${t.unit}' - 'unit': entity, value, or a window's aggregate");
  COR_CHECK_STR(why(ANY, "${t.avg}"), "'${t.avg}' - avg: a window rule's own aggregate only");
  COR_CHECK_STR(why("{\"window\":\"t\",\"for\":\"PT1M\",\"avg\":{\"gt\":1}}", "${t.avg}"), "");
  COR_CHECK_STR(why("{\"window\":\"t\",\"for\":\"PT1M\",\"avg\":{\"gt\":1}}", "${t.max}"), "'${t.max}' - max: a window rule's own aggregate only");
}



// -----------------------------------------------------------------------------
//
// resolved - the action's member for a fire of entity o1, t's latest value <json>; "why: ..." if it cannot be
//
static const char* resolved(const char* action, const char* json, const char* entity)
{
  CepRules*    rP  = ruleOf(ANY, action);
  CepVars*     vP  = varsNew();
  CepPatterns* psP = patternsNew(0, NULL);
  CepAction    out;
  char         reason[256] = "";
  const char*  result;

  COR_CHECK_STR(leftOutWhy, NULL);
  if (json != NULL)
    varsNote(vP, "r", (entity != NULL) ? entity : "", "t", "o1", json);
  varsNote(vP, "r", "other", "t", "other", "\"another partition's\"");

  if (varsAction(testAlloc(), vP, psP, &rP->ruleV[0], entity, &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)) == false)
    result = format("why: %s", reason);
  else if (out.set != NULL)
    result = text(out.set);
  else
    result = format("%s", (out.entity != NULL) ? out.entity : out.q);

  varsFree(vP);
  patternsFree(psP);
  rulesFree(rP);
  return result;
}

#define SET(v) "{\"type\":\"Panel\",\"set\":{\"text\":" v "}}"

COR_TEST(wholeValues)
{
  COR_CHECK_STR(resolved(SET("\"${t.value}\""), "21.5", "o1"), "{\"text\":21.5}");
  COR_CHECK_STR(resolved(SET("\"${t.value}\""), "{\"a\":[1,true]}", "o1"), "{\"text\":{\"a\":[1,true]}}");
  COR_CHECK_STR(resolved(SET("\"${t.value}\""), "\"a \\\"quoted\\\" one\"", "o1"), "{\"text\":\"a \\\"quoted\\\" one\"}");
  COR_CHECK_STR(resolved(SET("\"${t.entity}\""), "1", "o1"), "{\"text\":\"o1\"}");
  COR_CHECK_STR(resolved(SET("\"${entity}\""), "1", "o1"), "{\"text\":\"o1\"}");
  COR_CHECK_STR(resolved(SET("[\"${t.value}\",{\"n\":7,\"b\":false}]"), "3", "o1"), "{\"text\":[3,{\"n\":7,\"b\":false}]}");
  COR_CHECK_STR(resolved(SET("\"${t.value}\""), "{", "o1"), "why: ${t.value} - its value is not JSON");
}

COR_TEST(valuesInText)
{
  COR_CHECK_STR(resolved(SET("\"${t.entity}: ${t.value} degrees\""), "21.5", "o1"), "{\"text\":\"o1: 21.5 degrees\"}");
  COR_CHECK_STR(resolved(SET("\"says ${t.value}!\""), "\"\"", "o1"), "{\"text\":\"says !\"}");
  COR_CHECK_STR(resolved(SET("\"it says ${t.value}\""), "\"a \\\"quote\\\"\\n\\\\\"", "o1"), "{\"text\":\"it says a \\\"quote\\\"\\n\\\\\"}");

  char* longOne = repeat("0123456789", 300);     // longer than the text it goes into
  COR_CHECK_STR(resolved(SET("\"<${t.value}|${t.value}> and more text after it\""), format("\"%s\"", longOne), "o1"),
                format("{\"text\":\"<%s|%s> and more text after it\"}", longOne, longOne));
}

COR_TEST(valuesMissing)
{
  COR_CHECK_STR(resolved(SET("\"${t.value}\""), NULL, "o1"), "why: ${t.value} - no 't' event yet");
  COR_CHECK_STR(resolved(SET("[1,\"a ${t.value}\"]"), NULL, "o1"), "why: ${t.value} - no 't' event yet");
  COR_CHECK_STR(resolved(SET("\"${entity}\""), "1", NULL), "why: ${entity} - the rule fired for no entity (a schedule)");
  COR_CHECK_STR(resolved("{\"entity\":\"urn:ngsi-ld:Light:${t.value}\",\"toggle\":\"on\"}", NULL, "o1"), "why: ${t.value} - no 't' event yet");
}

COR_TEST(valuesInAnId)
{
  #define TOGGLE "{\"entity\":\"urn:ngsi-ld:Light:${t.value}\",\"toggle\":\"on\"}"
  COR_CHECK_STR(resolved(TOGGLE, "\"room-2-14\"", "o1"), "urn:ngsi-ld:Light:room-2-14");
  COR_CHECK_STR(resolved(TOGGLE, "7", "o1"), "urn:ngsi-ld:Light:7");
  COR_CHECK_STR(resolved(TOGGLE, "\"a b\"", "o1"), "why: ${t.value} = \"a b\" - not for an entity id");
  COR_CHECK_STR(resolved(TOGGLE, "{\"a\":1}", "o1"), "why: ${t.value} = {\"a\":1} - not for an entity id");
}

COR_TEST(valuesInACreatesId)
{
  #define CREATE "{\"create\":{\"id\":\"urn:ngsi-ld:Alarm:${t.value}\",\"type\":\"Alarm\"}}"
  COR_CHECK_STR(resolved(CREATE, "3", "o1"), "{\"id\":\"urn:ngsi-ld:Alarm:3\",\"type\":\"Alarm\"}");
  COR_CHECK_STR(resolved(CREATE, "\"a b\"", "o1"), "why: create: \"id\" is not an entity id after its ${...}");
}

COR_TEST(valuesInAQ)
{
  #define Q(q) "{\"type\":\"Light\",\"q\":\"" q "\",\"toggle\":\"on\"}"
  COR_CHECK_STR(resolved(Q("level<${t.value}"), "7", "o1"), "level<7");
  COR_CHECK_STR(resolved(Q("on==${t.value}"), "true", "o1"), "on==true");
  COR_CHECK_STR(resolved(Q("room==\\\"${t.value}\\\""), "\"2-14\"", "o1"), "room==\"2-14\"");
  COR_CHECK(strstr(resolved(Q("room==${t.value}"), "\"2-14\"", "o1"), "why: ${t.value} = \"2-14\" - not for the q") != NULL);
  COR_CHECK(strstr(resolved(Q("room==\\\"${t.value}\\\""), "\"2\\\"|on\"", "o1"), "not for the q") != NULL);
  COR_CHECK(strstr(resolved(Q("level<${t.value}"), "null", "o1"), "not for the q") != NULL);
  COR_CHECK(strstr(resolved(Q("level<${t.value}"), "[1]", "o1"), "not for the q") != NULL);
}

COR_TEST(dottedAndLongNames)
{
  CepRules*    rP  = ruleOf(ANY, SET("\"${https://example.org/door.open.value}\""));
  CepVars*     vP  = varsNew();
  CepAction    out;
  char         reason[256] = "";

  COR_CHECK_STR(leftOutWhy, NULL);
  if (rP->rules == 1)
  {
    varsNote(vP, "r", "o1", "https://example.org/door.open", "o1", "true");
    COR_CHECK(varsAction(testAlloc(), vP, NULL, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)));
    COR_CHECK_STR(text(out.set), "{\"text\":true}");
  }
  rulesFree(rP);

  char* name = repeat("n", 300);
  rP = rulesOf(format("[{\"id\":\"r\",\"when\":{\"json\":{\"type\":\"Oven\",\"attribute\":\"%s\"}},\"then\":{\"json\":[{\"type\":\"Panel\",\"set\":{\"v\":\"${%s.value}\"}}]}}]", name, name));
  COR_CHECK_INT(rP->rules, 1);
  varsNote(vP, "r", "o1", name, "o1", "5");
  COR_CHECK(varsAction(testAlloc(), vP, NULL, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)));
  COR_CHECK_STR(text(out.set), "{\"v\":5}");
  rulesFree(rP);
  varsFree(vP);
}

static void fires(CepRule* ruleP, const char* entity, void* ctx) { (void) ruleP; (void) entity; (void) ctx; }

COR_TEST(aggregates)
{
  CepRules*    rP  = ruleOf("{\"window\":\"t\",\"for\":\"PT1M\",\"avg\":{\"gt\":1}}", SET("\"${t.avg}\""));
  CepPatterns* psP = patternsNew(1, NULL);
  CepVars*     vP  = varsNew();
  CepAction    out;
  char         reason[256] = "";
  double       v = 2.5;

  COR_CHECK(varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)) == false);
  COR_CHECK_STR(reason, "${t} - the window has no value");
  patternsAdopt(psP, rP, 0);
  patternsEvent(psP, rP, 0, "o1", &v, 0, fires, NULL);
  COR_CHECK(varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)));
  COR_CHECK_STR(text(out.set), "{\"text\":2.5}");
  patternsFree(psP);
  varsFree(vP);
  rulesFree(rP);
}



// -----------------------------------------------------------------------------
//
// The records: the latest of each, dropped with their rule
//
static const char* latest(CepVars* vP, CepRules* rP)
{
  CepAction out;
  char      reason[256] = "";

  if (varsAction(testAlloc(), vP, NULL, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)) == false)
    return "none";
  return text(out.set);
}

COR_TEST(recordsKept)
{
  CepRules* rP    = ruleOf(ANY, SET("\"${t.value}\""));
  CepRules* noneP = rulesOf("[]");
  CepVars*  vP    = varsNew();

  varsNote(vP, "gone", "o1", "t", "o1", "1");
  varsNote(vP, "r", "o1", "t", "o1", "1");
  varsNote(vP, "r", "o1", "t", "o1", "2");
  varsNote(vP, "gone too", "o1", "t", "o1", "1");
  varsKeep(vP, rP);
  COR_CHECK_STR(latest(vP, rP), "{\"text\":2}");
  varsKeep(vP, noneP);
  COR_CHECK_STR(latest(vP, rP), "none");
  varsNote(vP, "r", "o1", "t", "o1", "3");
  varsKeep(vP, NULL);
  COR_CHECK_STR(latest(vP, rP), "none");

  varsFree(vP);
  varsFree(NULL);
  rulesFree(rP);
  rulesFree(noneP);
}

static int   allocsLeft;
static void* noMemory(size_t n, size_t size) { (void) n; (void) size; return NULL; }
static char* strdupFails(const char* s)      { return (allocsLeft-- > 0) ? __real_strdup(s) : NULL; }

COR_TEST(recordsNoMemory)
{
  CepRules* rP = ruleOf(ANY, SET("\"${t.value}\""));
  CepVars*  vP = varsNew();

  callocMock = noMemory;
  varsNote(vP, "r", "o1", "t", "o1", "1");
  callocMock = NULL;
  COR_CHECK_STR(latest(vP, rP), "none");

  for (int ix = 0; ix < 5; ix++)                 // the rule, the partition, the event; the entity, the value
  {
    allocsLeft = ix;
    strdupMock = strdupFails;
    varsNote(vP, "r", "o1", "t", "o1", "1");
    strdupMock = NULL;
    COR_CHECK_STR(latest(vP, rP), "none");
  }

  varsNote(vP, "r", "o1", "t", "o1", "1");
  for (int ix = 0; ix < 2; ix++)
  {
    allocsLeft = ix;
    strdupMock = strdupFails;
    varsNote(vP, "r", "o1", "t", "o1", "2");
    strdupMock = NULL;
    COR_CHECK_STR(latest(vP, rP), "{\"text\":1}");
  }

  varsFree(vP);
  rulesFree(rP);
}



// -----------------------------------------------------------------------------
//
// A value of the wrong kind, or a large one
//
static const char* createWith(const char* typeText, const char* value)
{
  static char  reason[256];
  CepRules*    rP  = ruleOf(ANY, format("{\"create\":{\"type\":\"%s\",\"n\":1}}", typeText));
  CepVars*     vP  = varsNew();
  CepPatterns* psP = patternsNew(0, NULL);
  CepAction    out;

  reason[0] = 0;
  varsNote(vP, "r", "o1", "t", "o1", value);
  bool        ok     = varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason));
  const char* result = ok ? text(out.set) : reason;
  patternsFree(psP);
  varsFree(vP);
  rulesFree(rP);
  return result;
}

COR_TEST(createdType)
{
  const char* bad = "create: \"type\" is not an entity type after its ${...}";

  COR_CHECK_STR(createWith("${t.value}", "\"Alarm\""), "{\"type\":\"Alarm\",\"n\":1}");
  COR_CHECK_STR(createWith("${t.value}", "5"), bad);
  COR_CHECK_STR(createWith("${t.value}", "{\"a\":1}"), bad);
  COR_CHECK_STR(createWith("${t.value}", "true"), bad);
  COR_CHECK_STR(createWith("${t.value}", "\"\""), bad);
}

COR_TEST(largeValues)
{
  CepRules*    rP  = ruleOf(ANY, format("{\"type\":\"Panel\",\"set\":{\"text\":\"%s\"}}", repeat("${t.value} ", 9)));
  CepVars*     vP  = varsNew();
  CepPatterns* psP = patternsNew(0, NULL);
  char*        mb  = format("\"%s\"", repeat("0123456789abcdef", 64 * 1024 - 1));
  CepAction    out;
  char         reason[256] = "";

  varsNote(vP, "r", "o0", "t", "o0", mb);
  COR_CHECK(varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o0", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)) == false);
  COR_CHECK_STR(reason, "the values of its ${...} are more than 8 MiB");
  rulesFree(rP);

  //
  // One of each of 70 ovens: 64 MiB of them at most - the first gone, the latest kept, and one noted again since
  //
  rP = ruleOf(ANY, SET("\"${t.value}\""));
  logCatch();
  for (int ix = 1; ix < 70; ix++)
  {
    varsNote(vP, "r", format("o%d", ix), "t", "o", mb);
    varsNote(vP, "r", "o0", "t", "o0", "7");
  }
  COR_CHECK(logHas("more than 64 MiB"));
  COR_CHECK(varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o1", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)) == false);
  COR_CHECK_STR(reason, "${t.value} - no 't' event yet");
  COR_CHECK(varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o69", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)));
  COR_CHECK(varsAction(testAlloc(), vP, psP, &rP->ruleV[0], "o0", &rP->ruleV[0].actionV[0], &out, reason, sizeof(reason)));
  varsFree(vP);
  patternsFree(psP);
  rulesFree(rP);
}
