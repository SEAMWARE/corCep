//
// FILE            brokerTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// A request to the broker, against a server of the test's own: what is sent, what is read of the answer
//
#include <string.h>                              // strstr, strncmp

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



static int         status;
static const char* body;

static const char* answer(const char* request, int* statusP)
{
  *statusP = status;
  if ((status == 401) && (strstr(request, "Bearer t2") != NULL))
    *statusP = 200;
  return body;
}

COR_TEST(requestSent)
{
  CepResponse resp;

  cep.broker = httpStart(answer);
  status     = 201;
  body       = "{\"a\":1}";
  tenantUse("north");
  COR_CHECK(brokerRequest(testAlloc(), CorVerbPost, "/entities", "options=x", tree("{\"id\":\"e1\"}"), &resp));
  COR_CHECK(strncmp(httpRequest(0), "POST /ngsi-ld/v1/entities?options=x north - {", 44) == 0);
  COR_CHECK_INT(resp.status, 201);
  COR_CHECK_STR(resp.text, "{\"a\":1}");
  COR_CHECK_STR(text(resp.body), "{\"a\":1}");

  tenantUse("");
  body   = NULL;
  status = 204;
  COR_CHECK(brokerRequestText(testAlloc(), CorVerbDelete, "/entities/e1", "", NULL, &resp));
  COR_CHECK_STR(httpRequest(1), "DELETE /ngsi-ld/v1/entities/e1 - - ");
  COR_CHECK_INT(resp.status, 204);
  COR_CHECK(resp.body == NULL);
  COR_CHECK_STR(resp.text, NULL);

  body   = "not json";
  status = 500;
  tenantUse("north");
  COR_CHECK(brokerAdminGet(testAlloc(), "/admin/tenants", &resp));
  COR_CHECK_STR(httpRequest(2), "GET /admin/tenants - - ");
  COR_CHECK_STR(resp.text, "not json");
  COR_CHECK(resp.body == NULL);
  httpStop();
}

COR_TEST(tokenRenewed)
{
  CepResponse resp;
  char        why[200];

  logCatch();
  cep.broker = httpStart(answer);
  status     = 401;
  body       = "[]";
  char* n    = tmpPath("n");
  COR_CHECK(tokenInit(NULL, format("echo x >> %s; echo t$(wc -l < %s)", n, n), why, sizeof(why)));

  COR_CHECK(brokerRequest(testAlloc(), CorVerbGet, "/entities", NULL, NULL, &resp));
  COR_CHECK_INT(resp.status, 200);
  COR_CHECK_STR(httpRequest(0), "GET /ngsi-ld/v1/entities - Bearer t1 ");
  COR_CHECK_STR(httpRequest(1), "GET /ngsi-ld/v1/entities - Bearer t2 ");
  COR_CHECK(logHas("the broker refused the token (401) - a new one, the request again"));

  tokenRefused();                                // t3: refused, and t4 too - not a third time
  COR_CHECK(brokerAdminGet(testAlloc(), "/admin/tenants", &resp));
  COR_CHECK_INT(resp.status, 401);
  COR_CHECK_INT(httpRequests(), 4);
  httpStop();
}

COR_TEST(notAnswered)
{
  CepResponse resp;

  cep.broker = format("http://127.0.0.1:%d", freePort());
  COR_CHECK(brokerRequest(testAlloc(), CorVerbGet, "/entities", NULL, NULL, &resp) == false);
  COR_CHECK_INT(resp.status, 0);
  COR_CHECK(resp.error[0] != 0);

  cep.broker = "no url";
  COR_CHECK(brokerRequest(testAlloc(), CorVerbGet, "/entities", NULL, NULL, &resp) == false);
  COR_CHECK_STR(resp.error, "Malformed URL");
}

static void* noCalloc(size_t n, size_t size) { (void) n; (void) size; return NULL; }

COR_TEST(noMemoryToAsk)
{
  CepResponse resp;

  cep.broker = "http://127.0.0.1:1";
  callocMock = noCalloc;
  COR_CHECK(brokerRequest(testAlloc(), CorVerbGet, "/entities", NULL, NULL, &resp) == false);
  COR_CHECK_STR(resp.error, "out of memory");
}
