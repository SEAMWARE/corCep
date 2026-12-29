//
// FILE            dryrunTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// POST /dry-run: the token, the body, the replay
//
#include "../../src/dryrun.c"

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "mocks.h"
#include "unitHelp.h"



// -----------------------------------------------------------------------------
//
// run - a body replayed: the answer as text, or "why: ..."; fires: a list of them only
//
static const char* run(const char* body)
{
  char     why[512] = "";
  CorNode* outP     = replay(testAlloc(), (body != NULL) ? tree(body) : NULL, why, sizeof(why));

  return (outP != NULL) ? text(outP) : format("why: %s", why);
}

static const char* fires(const char* body)
{
  char     why[512] = "";
  CorNode* outP     = replay(testAlloc(), tree(body), why, sizeof(why));

  return (outP != NULL) ? text(corTreeLookup(outP, "fires")) : format("why: %s", why);
}

#define RULE(id, pattern, more, then) "{\"id\":\"" id "\",\"when\":{\"json\":{\"events\":[" \
  "{\"event\":\"open\",\"type\":\"Door\",\"attribute\":\"open\",\"where\":\"open!=0\"},{\"event\":\"shut\",\"type\":\"Door\",\"attribute\":\"shut\"}]," \
  "\"pattern\":" pattern more "}},\"then\":{\"json\":[" then "]}}"
#define SET   "{\"entity\":\"l1\",\"set\":{\"on\":true}}"
#define START "\"start\":\"2026-11-17T18:00:00Z\""
#define FIRE(at, time, more) "{\"at\":" at ",\"time\":\"2026-11-17T" time "Z\",\"rule\":\"r\",\"entity\":\"d1\"" more "}"
#define L1    ",\"fired\":true,\"actions\":[{\"set\":{\"on\":true},\"entities\":[\"l1\"]}]"



// -----------------------------------------------------------------------------
//
// What is not a dry run
//
COR_TEST(refused)
{
  static const char* const badV[][2] =
  {
    { "[]",                                                       "the body: a JSON object - { \"rules\": [...], \"events\": [...] }" },
    { "{}",                                                       "'rules': a list of Rule entities (keyValues), one at least" },
    { "{\"rules\":{}}",                                           "'rules': a list of Rule entities (keyValues), one at least" },
    { "{\"rules\":[]}",                                           "'rules': a list of Rule entities (keyValues), one at least" },
    { "{\"rules\":[1],\"events\":1}",                             "'events': a list" },
    { "{\"rules\":[1],\"entities\":1}",                           "'entities': a list" },
    { "{\"rules\":[1],\"entities\":[1]}",                         "'entities': an entity: an object with a string 'id' and 'type'" },
    { "{\"rules\":[1],\"entities\":[{\"id\":\"a\"}]}",            "'entities': an entity: an object with a string 'id' and 'type'" },
    { "{\"rules\":[1],\"start\":5}",                              "'start': an ISO 8601 date-time after 1970 (2026-11-17T18:00:00Z)" },
    { "{\"rules\":[1],\"start\":\"1969-01-01T00:00:00Z\"}",       "'start': an ISO 8601 date-time after 1970 (2026-11-17T18:00:00Z)" },
    { "{\"rules\":[1],\"events\":[7]}",                           "'events' [0]: { \"at\", \"entity\", \"type\" (optional), \"attribute\", \"value\" }" },
    { "{\"rules\":[1],\"events\":[{\"entity\":\"a\",\"attribute\":\"b\"}]}",
                                                                  "'events' [0]: { \"at\", \"entity\", \"type\" (optional), \"attribute\", \"value\" }" },
    { "{\"rules\":[1],\"events\":[{\"entity\":\"a\",\"attribute\":\"b\",\"value\":1}]}",
                                                                  "'events' [0]: 'at' - ms from the start, or an ISO 8601 duration (PT0.5S)" },
    { "{\"rules\":[1],\"events\":[{\"at\":1.5,\"entity\":\"a\",\"attribute\":\"b\",\"value\":1}]}",
                                                                  "'events' [0]: 'at' - ms from the start, or an ISO 8601 duration (PT0.5S)" },
    { "{\"rules\":[1],\"for\":\"an hour\"}",                      "'for': an ISO 8601 duration (PT1H)" },
    { "{\"rules\":[1],\"for\":\"P32D\"}",                         "the replay lasts 31 days at most ('for', or the last event + 1 hour)" },
    { "{\"rules\":[1],\"events\":[{\"at\":\"P31D\",\"entity\":\"a\",\"attribute\":\"b\",\"value\":1}]}",
                                                                  "the replay lasts 31 days at most ('for', or the last event + 1 hour)" }
  };

  for (int ix = 0; ix < (int) (sizeof(badV) / sizeof(badV[0])); ix++)
    COR_CHECK_STR(run(badV[ix][0]), format("why: %s", badV[ix][1]));
  COR_CHECK_STR(run(NULL), "why: the body: a JSON object - { \"rules\": [...], \"events\": [...] }");
  COR_CHECK_STR(run(format("{\"rules\":[0%s]}", repeat(",0", 100))), "why: 'rules': 100 at most");
  COR_CHECK_STR(run(format("{\"rules\":[0],\"events\":[0%s]}", repeat(",0", 10000))), "why: 'events': 10000 at most");
}

COR_TEST(startTimes)
{
  static const struct { const char* s; long long ms; } goodV[] =
  {
    { "2026-11-17T18:00:00Z",          1794938400000 },
    { "2026-11-17T18:00:00.25Z",       1794938400250 },
    { "2026-11-17T18:00:00.1234567Z",  1794938400123 },
    { "2026-11-17T19:30:00+01:30",     1794938400000 },
    { "2026-11-17T16:00:00.5-02:00",   1794938400500 }
  };
  static const char* const badV[] = { "today", "2026-11-17T18:00:00", "2026-11-17T18:00:00ZZ", "2026-11-17T18:00:00+one", "2026-11-17T18:00:00 Z" };
  long long                ms;

  for (int ix = 0; ix < 5; ix++)
  {
    ms = 0;
    COR_CHECK(isoParse(goodV[ix].s, &ms));
    COR_CHECK_INT(ms, goodV[ix].ms);
    COR_CHECK(isoParse(badV[ix], &ms) == false);
  }
  COR_CHECK_STR(isoOf(testAlloc(), 1794938400007), "2026-11-17T18:00:00.007Z");
}



// -----------------------------------------------------------------------------
//
// The replay
//
COR_TEST(eventsInTimeOrder)
{
  COR_CHECK_STR(run("{\"rules\":[" RULE("r", "{\"seq\":[\"open\",\"shut\"],\"within\":\"PT10S\"}", "", SET) ",{\"id\":\"bad\"},7]," START ",\"events\":["
                    "{\"at\":\"PT5S\",\"entity\":\"d1\",\"attribute\":\"shut\",\"value\":1},"
                    "{\"at\":\"PT0S\",\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":true},"
                    "{\"at\":30000,\"entity\":\"d1\",\"attribute\":\"open\",\"value\":true}],\"for\":\"PT20S\"}"),
                "{\"start\":\"2026-11-17T18:00:00.000Z\",\"end\":20000,\"fires\":[" FIRE("5000", "18:00:05.000", L1) "],"
                "\"leftOut\":[{\"rule\":\"bad\",\"why\":\"'when' - an object\"},{\"why\":\"a rule without an 'id'\"}],\"truncated\":false}");
}

COR_TEST(sameTimeInTheRequestsOrder)
{
  #define AT0(attr) "{\"at\":\"P0D\",\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"" attr "\",\"value\":1}"
  const char* seq = "{\"rules\":[" RULE("r", "{\"seq\":[\"open\",\"shut\"],\"within\":\"PT10S\"}", "", SET) "]," START ",\"events\":[%s,%s]}";
  char*       one = format("%.*s" AT0("open") "," AT0("shut") "]}", (int) (strstr(seq, "%s") - seq), seq);
  char*       two = format("%.*s" AT0("shut") "," AT0("open") "]}", (int) (strstr(seq, "%s") - seq), seq);

  COR_CHECK_STR(fires(one), "[" FIRE("0", "18:00:00.000", L1) "]");
  COR_CHECK_STR(fires(two), "[]");
}

//
// 'where' against the entity as it is then: normalized, keyValues, made by the event; a type only the event gives
//
COR_TEST(theState)
{
  #define OPEN(at, id, value) "{\"at\":" at ",\"entity\":\"" id "\",\"attribute\":\"open\",\"value\":" value "}"
  COR_CHECK_STR(fires("{\"rules\":[" RULE("r", "\"open\"", "", SET) "]," START ",\"entities\":["
                      "{\"id\":\"d1\",\"type\":\"Door\",\"@context\":\"x\",\"open\":{\"type\":\"Property\",\"value\":0},\"floor\":{\"type\":\"Attic\"},\"room\":{\"type\":7}}],"
                      "\"events\":[" OPEN("1", "d1", "0") "," OPEN("2", "d1", "{\"type\":\"Property\",\"value\":2.5}") "," OPEN("3", "w1", "1") "]}"),
                "[" FIRE("2", "18:00:00.002", L1) "]");
  COR_CHECK_STR(fires("{\"rules\":[" RULE("r", "\"open\"", "", SET) "]," START ",\"events\":[" OPEN("1", "d1", "1") ","
                      "{\"at\":2,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":{\"type\":\"Relationship\",\"object\":\"urn:x\"}}]}"),
                "[" FIRE("2", "18:00:00.002", L1) "]");
}

COR_TEST(conditions)
{
  #define HQ   "{\"id\":\"urn:ngsi-ld:Building:hq\",\"type\":\"Building\",\"a\":1,\"b\":2}"
  #define WITH(cond, state) fires("{\"rules\":[" RULE("r", "\"open\"", ",\"if\":" cond, SET) "]," START ",\"entities\":[" state "]," \
                                  "\"events\":[{\"at\":0,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":1}]}")
  #define NOT(why) "[" FIRE("0", "18:00:00.000", ",\"fired\":false,\"why\":\"'if' " why " does not hold\"") "]"
  #define ISSO     "[" FIRE("0", "18:00:00.000", L1) "]"
  #define Q(q)     "{\"type\":\"Building\",\"q\":\"" q "\"}"

  COR_CHECK_STR(WITH(Q("a==1"), HQ), ISSO);
  COR_CHECK_STR(WITH(Q("a==2"), HQ), NOT("a==2"));
  COR_CHECK_STR(WITH(Q("a==1"), ""), NOT("a==1"));
  COR_CHECK_STR(WITH("{\"entity\":\"urn:ngsi-ld:Building:hq\",\"q\":\"b==2\"}", HQ), ISSO);
  COR_CHECK_STR(WITH("{\"entity\":\"urn:ngsi-ld:Building:other\",\"q\":\"b==2\"}", HQ), NOT("b==2"));
  COR_CHECK_STR(WITH("{\"any\":[" Q("a==2") "," Q("b==2") "]}", HQ), ISSO);
  COR_CHECK_STR(WITH("{\"any\":[" Q("a==2") "," Q("b==1") "]}", HQ), NOT("any(a==2 | b==1)"));
  COR_CHECK_STR(WITH("{\"any\":[" Q("a==2") ",[" Q("a==1") "," Q("b==2") "]]}", HQ), ISSO);
  COR_CHECK_STR(WITH("{\"any\":[" Q("a==2") ",[" Q("a==1") "," Q("b==3") "]]}", HQ), NOT("any(a==2 | all(a==1; b==3))"));
}

COR_TEST(actions)
{
  #define DO(then) fires("{\"rules\":[" RULE("r", "{\"any\":[\"open\",\"shut\"]}", "", then) "]," START ",\"entities\":[{\"id\":\"l1\",\"type\":\"Light\",\"on\":true}," \
                         "{\"id\":\"l2\",\"type\":\"Light\",\"on\":false}],\"events\":[{\"at\":0,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":3}]}")
  #define DID(what) "[" FIRE("0", "18:00:00.000", ",\"fired\":true,\"actions\":[" what "]") "]"

  COR_CHECK_STR(DO("{\"type\":\"Light\",\"q\":\"on==true\",\"toggle\":\"on\"}"),
                DID("{\"toggle\":\"on\",\"type\":\"Light\",\"q\":\"on==true\",\"entities\":[\"l1\"]}"));
  COR_CHECK_STR(DO("{\"type\":\"Light\",\"delete\":true}"), DID("{\"delete\":true,\"type\":\"Light\",\"entities\":[\"l1\",\"l2\"]}"));
  COR_CHECK_STR(DO("{\"entity\":\"l1\",\"step\":{\"attribute\":\"level\",\"by\":1.5,\"every\":\"PT1S\"}}"),
                DID("{\"step\":{\"attribute\":\"level\",\"by\":1.5},\"entities\":[\"l1\"]}"));
  COR_CHECK_STR(DO("{\"create\":{\"type\":\"Alarm\",\"n\":\"${open.value}\"}},{\"create\":{\"id\":\"urn:a\",\"type\":\"Alarm\"}}"),
                DID("{\"create\":{\"type\":\"Alarm\",\"n\":3},\"entities\":[]},{\"create\":{\"id\":\"urn:a\",\"type\":\"Alarm\"},\"entities\":[\"urn:a\"]}"));
  COR_CHECK(strstr(DO("{\"entity\":\"l${shut.value}\",\"toggle\":\"on\"}," SET), "\"fired\":true,\"actions\":[{\"failed\":\"") != NULL);
}

COR_TEST(otherwise)
{
  #define ELSE "{\"rules\":[{\"id\":\"r\",\"when\":{\"json\":{\"pattern\":{\"cron\":\"0 * * * * *\"},\"if\":" Q("a==2") "}}," \
               "\"then\":{\"json\":[" SET "]},\"else\":{\"json\":[{\"entity\":\"l2\",\"delete\":true}]}}]," START ",\"entities\":[" HQ "],\"for\":\"PT90S\"}"
  COR_CHECK_STR(fires(ELSE), "[{\"at\":60000,\"time\":\"2026-11-17T18:01:00.000Z\",\"rule\":\"r\",\"entity\":null,\"else\":true,"
                "\"why\":\"'if' a==2 does not hold\",\"fired\":true,\"actions\":[{\"delete\":true,\"entities\":[\"l2\"]}]}]");
}

COR_TEST(noMoreThan1000Fires)
{
  char* list = "";
  for (int ix = 0; ix < 1002; ix++)
    list = format("%s%s{\"at\":%d,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":1}", list, (ix == 0) ? "" : ",", ix);
  const char* out = run(format("{\"rules\":[" RULE("r", "\"open\"", "", SET) "]," START ",\"events\":[%s]}", list));

  COR_CHECK(strstr(out, "\"at\":999,") != NULL);
  COR_CHECK(strstr(out, "\"at\":1000,") == NULL);
  COR_CHECK(strstr(out, "\"truncated\":true") != NULL);
}

COR_TEST(startNow)
{
  long long before = (long long) time(NULL) * 1000;
  long long start  = 0;

  CorNode* outP = tree(run("{\"rules\":[" RULE("r", "\"open\"", "", SET) "]}"));
  COR_CHECK(isoParse(corTreeLookup(outP, "start")->value.s, &start));
  COR_CHECK((start >= before) && (start < before + 20000));
  COR_CHECK_INT(corTreeLookup(outP, "end")->value.i, 3600000);
}

static int   allocsLeft;
static void* callocFails(size_t n, size_t size) { return (allocsLeft-- > 0) ? __real_calloc(n, size) : NULL; }

COR_TEST(noMemory)
{
  allocsLeft = 0;
  callocMock = callocFails;
  const char* out = run("{\"rules\":[" RULE("r", "\"open\"", "", SET) "]}");
  callocMock = NULL;
  COR_CHECK_STR(out, "why: out of memory");
}



// -----------------------------------------------------------------------------
//
// The token
//
static const char* authorization;

static const char* header(CorHttpConn* connP, const char* name)
{
  (void) connP;
  return (strcmp(name, "Authorization") == 0) ? authorization : NULL;
}

static int may(const char* token, char* detail, int detailLen)
{
  static CorHttpConn conn;

  corAllocBufferInit(&conn.alloc, NULL, 0, 4096, NULL, "dry-run test");
  authorization = token;
  detail[0]     = 0;
  int status = tokenCheck(&conn, detail, detailLen);
  corAllocBufferReset(&conn.alloc, false);
  return status;
}

#define TOKEN(claims) format("bearer   %s", jwsSign("k1", "{\"exp\":4000000000" claims "}"))

COR_TEST(whoMay)
{
  char  why[600];
  char* keys = tmpPath("jwks");

  corHttpHeaderMock = header;
  logCatch();
  fileSet(keys, jwkSet("k1"));
  COR_CHECK(keysInit(keys, NULL, 1000, why, sizeof(why)));
  COR_CHECK(dryRunInit(keys, "", "", "", "editor", why, sizeof(why)) == false);
  COR_CHECK(dryRunInit(keys, "", "", "roles", "", why, sizeof(why)) == false);
  COR_CHECK_STR(why, "--roles-claim and --editor-role: neither may be empty");
  COR_CHECK(dryRunInit(keys, "", "", "realm.roles", "editor", why, sizeof(why)));
  COR_CHECK(logHas(format("/dry-run on: 1 key from %s, role 'editor' in 'realm.roles'", keys)));

  COR_CHECK_INT(may(NULL, why, sizeof(why)), 401);
  COR_CHECK_INT(may("Basic eDp5", why, sizeof(why)), 401);
  COR_CHECK_STR(why, "no bearer token - Authorization: Bearer <token>");
  COR_CHECK_INT(may("Bearer x", why, sizeof(why)), 401);
  COR_CHECK_INT(may(TOKEN(",\"realm\":{\"roles\":[1,\"viewer\",\"editor\"]}"), why, sizeof(why)), 0);
  COR_CHECK_INT(may(TOKEN(",\"realm\":{\"roles\":\"viewer  editor\"}"), why, sizeof(why)), 0);
  COR_CHECK_INT(may(TOKEN(",\"realm\":{\"roles\":\"viewer editors\"}"), why, sizeof(why)), 403);
  COR_CHECK_STR(why, "the token has no role 'editor' (in 'realm.roles')");
  COR_CHECK_INT(may(TOKEN(",\"realm\":{\"roles\":[\"viewer\"]}"), why, sizeof(why)), 403);
  COR_CHECK_INT(may(TOKEN(",\"realm\":{\"roles\":7}"), why, sizeof(why)), 403);
  COR_CHECK_INT(may(TOKEN(",\"realm\":\"editor\""), why, sizeof(why)), 403);
  COR_CHECK_INT(may(TOKEN(""), why, sizeof(why)), 403);
  COR_CHECK_INT(may(TOKEN(",\"rule\":\"r\",\"realm\":{\"roles\":\"editor\"}"), why, sizeof(why)), 401);
  COR_CHECK_STR(why, "the token: a rule's signature, not an access token");

  keysStop();
}

COR_TEST(keyNotKnown)                            // the set fetched again at once
{
  char  why[600];
  char* keys = tmpPath("jwks");

  corHttpHeaderMock = header;
  fileSet(keys, jwkSet("k1"));
  COR_CHECK(keysInit(keys, NULL, 1000, why, sizeof(why)));
  COR_CHECK(dryRunInit(keys, "", "", "realm.roles", "editor", why, sizeof(why)));
  fileSet(keys, jwkSet("k2"));
  COR_CHECK_INT(may(format("Bearer %s", jwsSign("k2", "{\"exp\":4000000000,\"realm\":{\"roles\":\"editor\"}}")), why, sizeof(why)), 401);
  for (int ix = 0; (ix < 100) && (may(authorization, why, sizeof(why)) != 0); ix++)
    nanosleep(&(struct timespec) { 0, 50000000 }, NULL);
  COR_CHECK_INT(may(authorization, why, sizeof(why)), 0);
  keysStop();
}



// -----------------------------------------------------------------------------
//
// A request made to take the replay down
//
static int      qParses = 0;
static LdQNode* qCounted(const char* q, CorAlloc* aP)
{
  ++qParses;
  return __real_ldQParse(q, aP);
}

COR_TEST(qParsedOnce)
{
  char* list = "";
  for (int ix = 0; ix < 500; ix++)
    list = format("%s%s{\"at\":%d,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":0}", list, (ix == 0) ? "" : ",", ix);
  ldQParseMock = qCounted;
  COR_CHECK_STR(fires(format("{\"rules\":[" RULE("r", "\"open\"", "", SET) "]," START ",\"events\":[%s]}", list)), "[]");
  COR_CHECK_INT(qParses, 1);
}

COR_TEST(nestedParentheses)
{
  char* deep = format("%sa==1%s", repeat("(", 200000), repeat(")", 200000));

  COR_CHECK_STR(fires(format("{\"rules\":[{\"id\":\"r\",\"when\":{\"json\":{\"type\":\"Door\",\"attribute\":\"open\",\"where\":\"%s\"}},"
                             "\"then\":{\"json\":[" SET "]}}]," START ",\"events\":[" AT0("open") "]}", deep)), "[]");
}

COR_TEST(largeAnswer)
{
  char* mb   = repeat("0123456789abcdef", 64 * 1024);
  char* list = "";
  for (int ix = 0; ix < 40; ix++)
    list = format("%s%s{\"at\":%d,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":1}", list, (ix == 0) ? "" : ",", ix);
  const char* out = run(format("{\"rules\":[" RULE("r", "\"open\"", "", "{\"entity\":\"l1\",\"set\":{\"a\":\"%s\"}}") "]," START ",\"events\":[%s]}", mb, list));

  COR_CHECK(strlen(out) < 20 * 1024 * 1024);
  COR_CHECK(strstr(&out[strlen(out) - 40], "\"truncated\":true}") != NULL);

  out = run(format("{\"rules\":[" RULE("r", "\"open\"", "", "%s{\"entity\":\"l1\",\"set\":{\"a\":\"${open.value}\"}}") "]," START ",\"events\":["
                   "{\"at\":1,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"open\",\"value\":\"%s\"}]}",
                   repeat("{\"entity\":\"l1\",\"set\":{\"a\":\"${open.value}\"}},", 39), mb));
  COR_CHECK(strlen(out) < 20 * 1024 * 1024);     // one fire of 40 actions
  COR_CHECK(strstr(&out[strlen(out) - 40], "\"truncated\":true}") != NULL);
}

COR_TEST(startOffsetsCut)
{
  static const char* const badV[] = { "2026-11-17T18:00:00+1:2", "2026-11-17T18:00:00+01:3", "2026-11-17T18:00:00+01", "2026-11-17T18:00:00+",
                                      "2026-11-17T18:00:00+-1:-2", "2026-11-17T18:00:00+01:300" };
  long long                ms;

  for (int ix = 0; ix < 6; ix++)
  {
    char* s = strdup(badV[ix]);                  // the heap's end right after it
    corUnitTestCheck(isoParse(s, &ms) == false, badV[ix], __FILE__, __LINE__);
    free(s);
  }
}

//
// Entities and events that are no NGSI-LD: an attribute "id" or "type", one without its value - against each kind of q
//
COR_TEST(oddEntities)
{
  static const char* const qV[]     = { "open", "!open", "open==1", "open!=1", "open==\\\"x\\\"", "open~=\\\"x\\\"", "open==1..2", "open.unit==1", "open[a]==1", "id==\\\"d1\\\"", "type==\\\"Door\\\"", "open==1,2" };
  static const char* const valueV[] = { "null", "[]", "{}", "[1,[2]]", "{\"type\":\"Property\"}", "{\"type\":\"Relationship\"}", "{\"type\":\"LanguageProperty\"}",
                                        "{\"type\":\"LanguageProperty\",\"languageMap\":1}", "{\"type\":\"ListProperty\"}", "{\"type\":\"GeoProperty\",\"value\":{}}",
                                        "{\"type\":\"Property\",\"value\":null}", "{\"type\":\"VocabProperty\"}", "{\"type\":\"JsonProperty\"}", "{\"type\":\"ListRelationship\",\"objectList\":1}" };
  static const char* const attrV[]  = { "open", "id", "type", "" };

  for (int qx = 0; qx < 12; qx++)
    for (int vx = 0; vx < 14; vx++)
      for (int ax = 0; ax < 4; ax++)
      {
        const char* out = run(format("{\"rules\":[{\"id\":\"r\",\"when\":{\"json\":{\"type\":\"Door\",\"attribute\":\"%s\",\"where\":\"%s\"}},\"then\":{\"json\":[" SET "]}}],"
                                     START ",\"entities\":[{\"id\":\"d2\",\"type\":\"Door\",\"%s\":%s}],"
                                     "\"events\":[{\"at\":0,\"entity\":\"d1\",\"type\":\"Door\",\"attribute\":\"%s\",\"value\":%s},"
                                     "{\"at\":1,\"entity\":\"d2\",\"attribute\":\"%s\",\"value\":%s}]}", attrV[ax], qV[qx], attrV[ax], valueV[vx], attrV[ax], valueV[vx], attrV[ax], valueV[vx]));
        COR_CHECK(strncmp(out, "{\"start\"", 8) == 0);
      }
}
