//
// FILE            util.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Helpers of the engine and the transports alike: a URL-encoded value, a tree as JSON text, NGSI-LD's
// "tenant not there yet"
//
#include <stdarg.h>                              // va_list
#include <stdio.h>                               // fprintf, vsnprintf
#include <string.h>                              // strlen, strstr
#include <time.h>                                // clock_gettime, localtime_r, strftime

#include "corAlloc/corAlloc.h"                   // corAlloc
#include "corJson/CorJson.h"                     // CorJson
#include "corJson/corJsonCreate.h"               // corJsonCreate
#include "corJson/corJsonRender.h"               // corJsonRender
#include "corJson/corJsonRenderSize.h"           // corJsonRenderSize
#include "corTree/corTreeLookup.h"               // corTreeLookup

#include "corCep.h"



// -----------------------------------------------------------------------------
//
// The session and the stop - set by the host: corCep.c's main, or the plugin
//
CepSession            cep;
volatile sig_atomic_t cepStopping = 0;
bool                  cepExitOnStop = true;                     // the standalone: exit(0) once stopped; a plugin: engineRun returns
void                  (*cepLogHook)(const char* line) = NULL;   // NULL: stderr, a timestamp first (corCep.h)



// -----------------------------------------------------------------------------
//
// urlEncode - a path segment or a query value: everything but RFC 3986's unreserved characters escaped
//
char* urlEncode(CorAlloc* allocP, const char* s)
{
  static const char hex[] = "0123456789ABCDEF";
  int   len  = strlen(s);
  char* out  = corAlloc(allocP, len * 3 + 1);
  char* p    = out;

  for (const unsigned char* c = (const unsigned char*) s; *c != 0; c++)
  {
    if (((*c >= 'a') && (*c <= 'z')) || ((*c >= 'A') && (*c <= 'Z')) || ((*c >= '0') && (*c <= '9')) ||
        (*c == '-') || (*c == '.') || (*c == '_') || (*c == '~'))
      *p++ = *c;
    else
    {
      *p++ = '%';
      *p++ = hex[*c >> 4];
      *p++ = hex[*c & 0xF];
    }
  }
  *p = 0;

  return out;
}



// -----------------------------------------------------------------------------
//
// qNestedOk - a q's parentheses, those in its strings left out, at most 64 deep: ldQParse, here and in the broker,
// takes a stack frame for each
//
bool qNestedOk(const char* q)
{
  int  depth  = 0;
  bool string = false;

  for (; *q != 0; q++)
  {
    if (string && (*q == '\\') && (q[1] != 0))
      ++q;
    else if (*q == '"')
      string = !string;
    else if ((string == false) && (*q == '(') && (++depth > 64))
      return false;
    else if ((string == false) && (*q == ')'))
      --depth;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// strJoin - the strings one after the other, in allocP: a path or a query of any length. The last argument is NULL
//
char* strJoin(CorAlloc* allocP, ...)
{
  va_list args;
  size_t  len = 0;

  va_start(args, allocP);
  for (const char* s = va_arg(args, const char*); s != NULL; s = va_arg(args, const char*))
    len += strlen(s);
  va_end(args);

  char* out = corAlloc(allocP, len + 1);
  char* p   = out;

  va_start(args, allocP);
  for (const char* s = va_arg(args, const char*); s != NULL; s = va_arg(args, const char*))
  {
    size_t n = strlen(s);
    memcpy(p, s, n);
    p += n;
  }
  va_end(args);
  *p = 0;

  return out;
}



// -----------------------------------------------------------------------------
//
// jsonText - a tree as JSON text, in allocP
//
char* jsonText(CorAlloc* allocP, CorNode* nodeP)
{
  CorJson json;
  corJsonCreate(&json, allocP);

  char* text = corAlloc(allocP, corJsonRenderSize(&json, nodeP) + 1);
  corJsonRender(&json, nodeP, text);
  return text;
}



// -----------------------------------------------------------------------------
//
// nonexistentTenant - the broker's answer is 404 NonexistentTenant: the tenant has nothing in it yet
//
// NGSI-LD makes a tenant when the first entity, subscription or registration is created in it; until then a
// GET in it is this error. For corCep that is "nothing there", not a failure: it starts on a fresh tenant.
//
bool nonexistentTenant(CepResponse* respP)
{
  if ((respP->status != 404) || (respP->body == NULL))
    return false;

  CorNode* typeP = corTreeLookup(respP->body, "type");

  return (typeP != NULL) && (typeP->type == CorString) && (strstr(typeP->value.s, "NonexistentTenant") != NULL);
}



// -----------------------------------------------------------------------------
//
// getAll - a GET of a list, every page of it: limit=1000 and offset till a page comes back short; respP->body the
// one array of all the pages. A page failing, or the first not an array: false or that answer, as a single GET's
// (the caller looks at the status). A broker that leaves offset out, the same page again and again: the pages stop
// at the first one that starts as the one before it - never a loop without end.
//
bool getAll(CorAlloc* allocP, CepGetFn getFn, const char* path, const char* query, CepResponse* respP)
{
  CorNode*    allP   = NULL;
  const char* firstP = NULL;                       // the id of the first item of the page before
  int         offset = 0;

  while (1)
  {
    char page[48];
    snprintf(page, sizeof(page), "limit=1000&offset=%d", offset);

    char* q   = strJoin(allocP, (query != NULL) ? query : "", ((query != NULL) && (query[0] != 0)) ? "&" : "", page, NULL);
    bool  got = getFn(allocP, path, q, respP);

    if ((got == false) || (respP->status != 200))
      return got;                                  // the caller reads the status, as of a single GET
    if ((respP->body == NULL) || (respP->body->type != CorArray))
    {
      if (allP == NULL)
        return true;                               // the first page: the caller says what is wrong with it
      respP->status = 0;                           // a later page: the list is not whole
      snprintf(respP->error, sizeof(respP->error), "page at offset %d is not an array", offset);
      return false;
    }

    CorNode*    pageP = respP->body;
    int         items = 0;
    CorNode*    idP   = (pageP->value.head != NULL) ? corTreeLookup(pageP->value.head, "id") : NULL;
    const char* id    = ((idP != NULL) && (idP->type == CorString)) ? idP->value.s : NULL;

    for (CorNode* nP = pageP->value.head; nP != NULL; nP = nP->next)
      ++items;

    if ((allP != NULL) && (id != NULL) && (firstP != NULL) && (strcmp(id, firstP) == 0))
      break;                                       // offset left out: this page again

    if (allP == NULL)
      allP = pageP;
    else if (pageP->value.head != NULL)            // the page's items after the ones before
    {
      allP->value.tail->next = pageP->value.head;
      allP->value.tail       = pageP->value.tail;
    }

    if (items < 1000)
      break;

    firstP  = id;
    offset += 1000;
  }

  respP->status = 200;
  respP->body   = allP;
  respP->text   = NULL;                            // the last page's text alone - not the list's
  return true;
}



// -----------------------------------------------------------------------------
//
// logLine - stderr, a timestamp first; or the host's log (cepLogHook - the plugin: coraine's)
//
void logLine(const char* fmt, ...)
{
  struct timespec ts;
  struct tm       tm;
  char            stamp[32];
  va_list         args;

  clock_gettime(CLOCK_REALTIME, &ts);
  localtime_r(&ts.tv_sec, &tm);
  strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm);

  if (cepLogHook != NULL)
  {
    char line[2048];

    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    cepLogHook(line);
    return;
  }

  va_start(args, fmt);
  fprintf(stderr, "%s.%03ld ", stamp, ts.tv_nsec / 1000000);
  vfprintf(stderr, fmt, args);
  fputc('\n', stderr);
  va_end(args);
}
