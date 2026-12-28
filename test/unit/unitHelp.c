//
// FILE            unitHelp.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <arpa/inet.h>                           // htonl
#include <dirent.h>                              // opendir, readdir
#include <netinet/in.h>                          // sockaddr_in
#include <pthread.h>                             // pthread_mutex_lock
#include <stdarg.h>                              // va_list
#include <stdio.h>                               // snprintf, vsnprintf
#include <stdlib.h>                              // mkdtemp, atexit
#include <string.h>                              // strlen, strstr
#include <sys/socket.h>                          // socket, bind, getsockname
#include <time.h>                                // nanosleep
#include <unistd.h>                              // unlink, rmdir, close

#include <openssl/bn.h>                          // BN_*
#include <openssl/evp.h>                         // EVP_*
#include <openssl/rsa.h>                         // EVP_RSA_gen

#include "corAlloc/corAlloc.h"                   // corAlloc
#include "corAlloc/corAllocBufferInit.h"         // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h"        // corAllocBufferReset
#include "corAlloc/corAllocStrdup.h"             // corAllocStrdup
#include "corHttp/CorHttp.h"                     // corHttp*
#include "corJson/CorJson.h"                     // CorJson
#include "corJson/corJsonCreate.h"               // corJsonCreate
#include "corJson/corJsonParse.h"                // corJsonParse
#include "corJson/corJsonRender.h"               // corJsonRender
#include "corJson/corJsonRenderSize.h"           // corJsonRenderSize
#include "corRest/corRestClient.h"               // corRestClient*

#include "unitHelp.h"



const char* leftOutWhy = NULL;
int         leftOuts   = 0;



// -----------------------------------------------------------------------------
//
// testAlloc - freed when the test's process ends: valgrind and the sanitizer see corCep's leaks, not the test's
//
static CorAlloc alloc;
static bool     allocReady = false;

static void allocFree(void)
{
  corAllocBufferReset(&alloc, false);
}

CorAlloc* testAlloc(void)
{
  if (allocReady == false)
  {
    corAllocBufferInit(&alloc, NULL, 0, 64 * 1024, NULL, "unit test");
    allocReady = true;
    atexit(allocFree);
  }

  return &alloc;
}



// -----------------------------------------------------------------------------
//
// tree, text -
//
CorNode* tree(const char* json)
{
  CorJson j;

  corJsonCreate(&j, testAlloc());
  return corJsonParse(&j, corAllocStrdup(testAlloc(), json));
}

const char* text(CorNode* nodeP)
{
  CorJson j;

  if (nodeP == NULL)
    return NULL;

  corJsonCreate(&j, testAlloc());
  j.spacesPerIndent = 0;                         // on one line, without a space
  j.nlString        = "";
  j.stringBeforeColon = "";
  j.stringAfterColon  = "";
  char* out = corAlloc(testAlloc(), corJsonRenderSize(&j, nodeP) + 1);
  corJsonRender(&j, nodeP, out);
  return out;
}



// -----------------------------------------------------------------------------
//
// rulesOf -
//
static void leftOut(const char* id, const char* why, void* ctx)
{
  (void) id;
  (void) ctx;
  leftOutWhy = corAllocStrdup(testAlloc(), why);
  ++leftOuts;
}

CepRules* rulesOf(const char* json)
{
  leftOutWhy = NULL;
  leftOuts   = 0;
  return rulesParse(tree(json), 1767225600, leftOut, NULL);   // now: 2026-01-01T00:00:00Z
}



// -----------------------------------------------------------------------------
//
// logCatch, logHas, logClear -
//
static pthread_mutex_t logMutex = PTHREAD_MUTEX_INITIALIZER;
static char            logText[256 * 1024];
static int             logLen = 0;

void logTake(const char* line)
{
  pthread_mutex_lock(&logMutex);
  int n = snprintf(&logText[logLen], sizeof(logText) - logLen, "%s\n", line);
  if (logLen + n < (int) sizeof(logText))
    logLen += n;
  pthread_mutex_unlock(&logMutex);
}

void logCatch(void)
{
  cepLogHook = logTake;
}

bool logHas(const char* s)
{
  pthread_mutex_lock(&logMutex);
  bool has = (strstr(logText, s) != NULL);
  pthread_mutex_unlock(&logMutex);
  return has;
}

void logClear(void)
{
  pthread_mutex_lock(&logMutex);
  logLen     = 0;
  logText[0] = 0;
  pthread_mutex_unlock(&logMutex);
}



// -----------------------------------------------------------------------------
//
// tmpPath -
//
static char tmpDir[64] = "";

static void tmpRemove(void)
{
  DIR* dP = opendir(tmpDir);

  if (dP != NULL)
  {
    for (struct dirent* eP = readdir(dP); eP != NULL; eP = readdir(dP))
    {
      char path[400];
      snprintf(path, sizeof(path), "%s/%s", tmpDir, eP->d_name);
      if ((strcmp(eP->d_name, ".") != 0) && (strcmp(eP->d_name, "..") != 0))
        unlink(path);
    }
    closedir(dP);
  }
  rmdir(tmpDir);
}

char* tmpPath(const char* name)
{
  if (tmpDir[0] == 0)
  {
    strcpy(tmpDir, "/tmp/corCepUnit.XXXXXX");
    if (mkdtemp(tmpDir) == NULL)
      abort();
    atexit(tmpRemove);
  }

  return format("%s/%s", tmpDir, name);
}



// -----------------------------------------------------------------------------
//
// repeat, format -
//
char* repeat(const char* s, int n)
{
  int   len = strlen(s);
  char* out = corAlloc(testAlloc(), len * n + 1);

  for (int ix = 0; ix < n; ix++)
    memcpy(&out[ix * len], s, len);
  out[len * n] = 0;

  return out;
}

char* format(const char* fmt, ...)
{
  va_list args;

  va_start(args, fmt);
  int n = vsnprintf(NULL, 0, fmt, args);
  va_end(args);

  char* out = corAlloc(testAlloc(), n + 1);
  va_start(args, fmt);
  vsnprintf(out, n + 1, fmt, args);
  va_end(args);

  return out;
}



// -----------------------------------------------------------------------------
//
// httpStart, httpRequest, httpRequests, httpStop -
//
static CorHttpServer   httpServer;
static pthread_t       httpTid;
static HttpAnswer      httpAnswer;
static pthread_mutex_t httpMutex = PTHREAD_MUTEX_INITIALIZER;
static char*           requestV[1000];
static int             requests = 0;

static void httpCb(CorHttpConn* connP)
{
  const char* tenant = corHttpHeader(connP, "NGSILD-Tenant");
  const char* auth   = corHttpHeader(connP, "Authorization");
  int         size   = connP->method.len + connP->path.len + connP->query.len + connP->body.len + ((tenant != NULL) ? strlen(tenant) : 1) + ((auth != NULL) ? strlen(auth) : 1) + 6;
  char*       line   = malloc(size);
  int         status = 200;

  snprintf(line, size, "%.*s %.*s%s%.*s %s %s %.*s", connP->method.len, connP->method.s, connP->path.len, connP->path.s, (connP->query.len > 0) ? "?" : "",
           connP->query.len, connP->query.s, (tenant != NULL) ? tenant : "-", (auth != NULL) ? auth : "-", connP->body.len, (connP->body.len > 0) ? connP->body.s : "");

  pthread_mutex_lock(&httpMutex);
  if (requests < 1000)
    requestV[requests++] = line;
  pthread_mutex_unlock(&httpMutex);

  const char* answer = httpAnswer(line, &status);
  corHttpResponseStatus(connP, status);
  if (answer != NULL)
    corHttpResponseBody(connP, (char*) answer, strlen(answer));
}

static void* httpServe(void* arg)
{
  corHttpServe(&httpServer);
  return arg;
}

static int portOf(int fd)
{
  struct sockaddr_in sa;
  socklen_t          len = sizeof(sa);

  getsockname(fd, (struct sockaddr*) &sa, &len);
  return ntohs(sa.sin_port);
}

char* httpStart(HttpAnswer answer)
{
  httpAnswer = answer;
  if ((corHttpInit(&httpServer, 0, 16, httpCb) != CorHttpOk) || (pthread_create(&httpTid, NULL, httpServe, NULL) != 0))
    abort();
  return format("http://127.0.0.1:%d", portOf(httpServer.listenFd));
}

const char* httpRequest(int ix)
{
  pthread_mutex_lock(&httpMutex);
  const char* line = (ix < requests) ? requestV[ix] : NULL;
  pthread_mutex_unlock(&httpMutex);
  return line;
}

int httpRequests(void)
{
  pthread_mutex_lock(&httpMutex);
  int n = requests;
  pthread_mutex_unlock(&httpMutex);
  return n;
}

void httpStop(void)
{
  corHttpStop(&httpServer);
  pthread_join(httpTid, NULL);
  corHttpRelease(&httpServer);
  for (int ix = 0; ix < requests; ix++)
    free(requestV[ix]);
  requests = 0;
}



// -----------------------------------------------------------------------------
//
// httpPost, freePort, await -
//
int httpPost(int port, const char* path, const char* body)
{
  CorRestKeyValue     header = { (char*) "Content-Type", (char*) "application/json" };
  CorRestClientMulti* multiP = corRestClientMultiCreate(1);

  corRestClientMultiAdd(multiP, CorVerbPost, format("http://127.0.0.1:%d%s", port, path), &header, 1, (char*) body, strlen(body), NULL, NULL);
  corRestClientMultiPerform(multiP, 5000);
  CorRestClientResponse* rP     = corRestClientMultiResponse(multiP, 0);
  int                    status = (rP != NULL) ? rP->statusCode : 0;
  corRestClientMultiDestroy(multiP);
  return status;
}

int freePort(void)
{
  int                fd = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in sa;

  memset(&sa, 0, sizeof(sa));
  sa.sin_family      = AF_INET;
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(fd, (struct sockaddr*) &sa, sizeof(sa)) != 0)
    abort();
  int port = portOf(fd);
  close(fd);
  return port;
}

bool await(bool (*fn)(void))
{
  struct timespec ms10 = { 0, 10000000 };

  for (int ix = 0; ix < 500; ix++)
  {
    if (fn() == true)
      return true;
    nanosleep(&ms10, NULL);
  }
  return false;
}



// -----------------------------------------------------------------------------
//
// jwkSet, jwsSign, fileSet -
//
static EVP_PKEY* rsaKeyP = NULL;

static void rsaKeyFree(void)
{
  EVP_PKEY_free(rsaKeyP);
}

__attribute__((constructor)) static void rsaKeyMake(void)   // before the first test, for all: seconds under valgrind
{
  rsaKeyP = EVP_RSA_gen(2048);
  atexit(rsaKeyFree);
}

static char* base64url(const unsigned char* bytes, int len)
{
  static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  char*             out   = corAlloc(testAlloc(), len * 2 + 4);
  char*             p     = out;

  for (int ix = 0; ix < len; ix += 3)
  {
    unsigned v = bytes[ix] << 16;
    if (ix + 1 < len) v |= bytes[ix + 1] << 8;
    if (ix + 2 < len) v |= bytes[ix + 2];
    *p++ = b64[v >> 18];
    *p++ = b64[(v >> 12) & 63];
    if (ix + 1 < len) *p++ = b64[(v >> 6) & 63];
    if (ix + 2 < len) *p++ = b64[v & 63];
  }
  *p = 0;
  return out;
}

char* jwkSet(const char* kid)
{
  BIGNUM*       nP = NULL;
  unsigned char n[256];

  EVP_PKEY_get_bn_param(rsaKeyP, "n", &nP);
  int len = BN_bn2bin(nP, n);
  BN_free(nP);
  return format("{\"keys\":[{\"kty\":\"RSA\",\"use\":\"sig\",\"alg\":\"RS256\",\"kid\":\"%s\",\"n\":\"%s\",\"e\":\"AQAB\"}]}", kid, base64url(n, len));
}

char* jwsSign(const char* kid, const char* claims)
{
  char*         header = format("{\"alg\":\"RS256\",\"kid\":\"%s\"}", kid);
  char*         input  = format("%s.%s", base64url((unsigned char*) header, strlen(header)), base64url((const unsigned char*) claims, strlen(claims)));
  unsigned char sig[256];
  size_t        sigLen = sizeof(sig);
  EVP_MD_CTX*   ctxP   = EVP_MD_CTX_new();

  EVP_DigestSignInit(ctxP, NULL, EVP_sha256(), NULL, rsaKeyP);
  EVP_DigestSign(ctxP, sig, &sigLen, (unsigned char*) input, strlen(input));
  EVP_MD_CTX_free(ctxP);
  return format("%s.%s", input, base64url(sig, sigLen));
}

void fileSet(const char* path, const char* content)
{
  FILE* fP = fopen(path, "w");
  fputs(content, fP);
  fclose(fP);
}
