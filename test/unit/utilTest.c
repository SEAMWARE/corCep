//
// FILE            utilTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The small ones: a path's encoding, strings joined, a list read page by page, a log line
//
#include <stdio.h>                               // freopen, fread
#include <stdlib.h>                              // atoi
#include <string.h>                              // strcmp, strstr

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corTree/corTreeLookup.h"               // corTreeLookup

#include "corCep.h"
#include "unitHelp.h"



COR_TEST(encoded)
{
  COR_CHECK_STR(urlEncode(testAlloc(), "aZ09-._~"), "aZ09-._~");
  COR_CHECK_STR(urlEncode(testAlloc(), "urn:a b/\"\xc3\xb1%"), "urn%3Aa%20b%2F%22%C3%B1%25");
  COR_CHECK_STR(urlEncode(testAlloc(), ""), "");
}

COR_TEST(joined)
{
  COR_CHECK_STR(strJoin(testAlloc(), "a", "", "bc", NULL), "abc");
  COR_CHECK_STR(strJoin(testAlloc(), NULL), "");
}

COR_TEST(noSuchTenant)
{
  CepResponse resp = { 0 };

  COR_CHECK(nonexistentTenant(&resp) == false);
  resp.status = 404;
  COR_CHECK(nonexistentTenant(&resp) == false);
  resp.body = tree("{\"type\":\"https://uri.etsi.org/ngsi-ld/errors/ResourceNotFound\"}");
  COR_CHECK(nonexistentTenant(&resp) == false);
  resp.body = tree("{\"type\":\"https://uri.etsi.org/ngsi-ld/errors/NonexistentTenant\"}");
  COR_CHECK(nonexistentTenant(&resp));
}



// -----------------------------------------------------------------------------
//
// getAll - a broker with <total> items; what it does wrong
//
static int         total;
static int         gets;
static bool        offsetIgnored;
static const char* secondPage;                   // what offset 1000 gives; NULL: as it should
static int         secondStatus;
static const char* idName;
static char        lastQuery[200];

static bool pageGet(CorAlloc* allocP, const char* path, const char* query, CepResponse* respP)
{
  int offset = atoi(strstr(query, "offset=") + 7);

  (void) path;
  ++gets;
  snprintf(lastQuery, sizeof(lastQuery), "%s", query);
  respP->status = 200;
  respP->text   = NULL;

  if ((offset == 1000) && (secondPage != NULL))
  {
    respP->status = secondStatus;
    respP->body   = tree(secondPage);
    return secondStatus != 0;
  }

  if (offsetIgnored)
    offset = 0;
  char* items = "";
  int   n     = 0;
  for (int ix = offset; (ix < total) && (n < 1000); ix += 100, n += 100)
  {
    char* hundred = "";
    for (int jx = ix; jx < ix + 100; jx++)
      hundred = format("%s%s{\"%s\":\"e%d\"}", hundred, ((jx == offset) ? "" : ","), idName, jx);
    items = format("%s%s", items, hundred);
  }
  respP->body = corTreeLookup(tree(format("{\"a\":[%s]}", items)), "a");
  return true;
}

static int all(const char* query, int items)
{
  CepResponse resp;
  int         n = 0;

  gets   = 0;
  total  = items;
  idName = "id";
  if (getAll(testAlloc(), pageGet, "/entities", query, &resp) == false)
    return -1;
  if ((resp.status != 200) || (resp.body == NULL) || (resp.body->type != CorArray))
    return -2;
  for (CorNode* nP = resp.body->value.head; nP != NULL; nP = nP->next)
    ++n;
  return n;
}

COR_TEST(everyPage)
{
  COR_CHECK_INT(all("type=Rule", 0), 0);
  COR_CHECK_STR(lastQuery, "type=Rule&limit=1000&offset=0");
  COR_CHECK_INT(all(NULL, 200), 200);
  COR_CHECK_STR(lastQuery, "limit=1000&offset=0");
  COR_CHECK_INT(gets, 1);
  COR_CHECK_INT(all("", 2300), 2300);
  COR_CHECK_INT(gets, 3);
  COR_CHECK_INT(all("", 2000), 2000);            // the last page full: one more, empty
  COR_CHECK_INT(gets, 3);
  COR_CHECK_INT(all(repeat("q", 5000), 100), 100);   // a query of any length
}

COR_TEST(pagesGoneWrong)
{
  offsetIgnored = true;
  COR_CHECK_INT(all("", 2300), 1000);
  COR_CHECK_INT(gets, 2);
  offsetIgnored = false;

  secondPage   = "{}";
  secondStatus = 200;
  COR_CHECK_INT(all("", 2300), -1);
  secondStatus = 500;
  COR_CHECK_INT(all("", 2300), -2);
  secondStatus = 0;
  COR_CHECK_INT(all("", 2300), -1);
}



// -----------------------------------------------------------------------------
//
// logLine - stderr with a timestamp, or the host's log
//
COR_TEST(logged)
{
  char  line[200] = "";
  char* path      = tmpPath("log");

  COR_CHECK(freopen(path, "w", stderr) != NULL);
  logLine("rule %d", 7);
  fflush(stderr);
  FILE* fP = fopen(path, "r");
  COR_CHECK(fgets(line, sizeof(line), fP) != NULL);
  fclose(fP);
  COR_CHECK_INT(strlen(line), sizeof("2026-01-01 00:00:00.000 rule 7\n") - 1);
  COR_CHECK_STR(&line[23], " rule 7\n");

  logCatch();
  logLine("rule %d", 8);
  COR_CHECK(logHas("rule 8\n"));
}
