//
// FILE            mocks.h
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The functions a unit test can replace (corUnitTest.h, COR_MOCK) - the system's, for the failures that do not come by
// themselves, and corCep's own requests to the broker, answered by the test, and the events and reports it queues.
// One line each: the makefile reads the names.
//
#ifndef CORCEP_UNIT_MOCKS_H_
#define CORCEP_UNIT_MOCKS_H_

#include <pthread.h>                             // pthread_t
#include <stddef.h>                              // size_t
#include <stdio.h>                               // FILE
#include <sys/types.h>                           // ssize_t

#include "corBase/corUnitTest.h"                 // COR_MOCK
#include "corHttp/CorHttp.h"                     // CorHttpConn
#include "corNgsild/ldQParse.h"                  // LdQNode

#include "corCep.h"

COR_MOCK(void*, malloc, (size_t size), (size))
COR_MOCK(void*, calloc, (size_t n, size_t size), (n, size))
COR_MOCK(void*, realloc, (void* p, size_t size), (p, size))
COR_MOCK(char*, strdup, (const char* s), (s))
COR_MOCK(int, pthread_create, (pthread_t* tP, const pthread_attr_t* aP, void* (*fn)(void*), void* arg), (tP, aP, fn, arg))
COR_MOCK(int, pthread_cond_timedwait, (pthread_cond_t* cP, pthread_mutex_t* mP, const struct timespec* tP), (cP, mP, tP))
COR_MOCK(ssize_t, getrandom, (void* buf, size_t len, unsigned flags), (buf, len, flags))
COR_MOCK(ssize_t, write, (int fd, const void* buf, size_t len), (fd, buf, len))
COR_MOCK(FILE*, popen, (const char* command, const char* mode), (command, mode))
COR_MOCK(int, fsync, (int fd), (fd))
COR_MOCK(int, rename, (const char* from, const char* to), (from, to))
COR_MOCK(void*, dlsym, (void* handle, const char* name), (handle, name))
COR_MOCK(bool, brokerRequest, (CorAlloc* aP, CorRestVerb verb, const char* path, const char* query, CorNode* bodyP, CepResponse* rP), (aP, verb, path, query, bodyP, rP))
COR_MOCK(bool, brokerRequestText, (CorAlloc* aP, CorRestVerb verb, const char* path, const char* query, const char* body, CepResponse* rP), (aP, verb, path, query, body, rP))
COR_MOCK(bool, brokerAdminGet, (CorAlloc* aP, const char* path, CepResponse* rP), (aP, path, rP))
COR_MOCK(void, engineQueue, (const char* which, const char* body, int bodyLen), (which, body, bodyLen))
COR_MOCK(long long, nowMs, (void), ())
COR_MOCK(LdQNode*, ldQParse, (const char* q, CorAlloc* aP), (q, aP))
COR_MOCK(const char*, corHttpHeader, (CorHttpConn* connP, const char* name), (connP, name))
COR_MOCK(bool, authorVerify, (CorAlloc* aP, const char* jws, CorNode* whenP, CorNode* thenP, CorNode* elseP, char** tokenP, char* why, int whyLen), (aP, jws, whenP, thenP, elseP, tokenP, why, whyLen))
COR_MOCK(int, authorMay, (CorAlloc* aP, const char* token, const char* method, const char* path, const char* body, char* why, int whyLen), (aP, token, method, path, body, why, whyLen))

#endif  // CORCEP_UNIT_MOCKS_H_
