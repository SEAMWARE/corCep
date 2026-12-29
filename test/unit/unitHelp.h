//
// FILE            unitHelp.h
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What the unit tests share: JSON to a tree, a rule parsed, corCep's log read, a directory of the test's own
//
#ifndef CORCEP_UNIT_UNITHELP_H_
#define CORCEP_UNIT_UNITHELP_H_

#include <stdbool.h>                             // bool

#include "corTree/CorNode.h"                     // CorNode

#include "corCep.h"

extern CorAlloc*   testAlloc(void);                                     // the test's allocator
extern CorNode*    tree(const char* json);                              // parsed, in testAlloc
extern const char* text(CorNode* nodeP);                                // rendered, in testAlloc
extern CepRules*   rulesOf(const char* json);                           // rulesParse; leftOutWhy: why the last one left out was
extern const char* leftOutWhy;
extern int         leftOuts;                                            // how many were left out by the last rulesOf
extern void        logCatch(void);                                      // logLine's lines into logText from now on
extern void        logTake(const char* line);                            // a line into it - the hook logCatch sets
extern bool        logHas(const char* s);                               // ... one of them has <s>
extern void        logClear(void);
extern char*       tmpPath(const char* name);                           // a path in a directory made for the test, removed at its end
extern char*       repeat(const char* s, int n);                        // s, n times, in testAlloc
extern char*       format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));   // in testAlloc

//
// An HTTP server of the test's own, on a free port: each request is noted - "<method> <path>[?<query>] <the NGSILD-Tenant
// or -> <the Authorization or -> <body>" - and answered by answer (its status in *statusP, 0: 200; NULL: no body)
//
typedef const char* (*HttpAnswer)(const char* request, int* statusP);
extern char*       httpStart(HttpAnswer answer);                        // its URL, http://127.0.0.1:<port>
extern const char* httpRequest(int ix);                                 // the ix:th request, NULL: not that many came
extern int         httpRequests(void);
extern void        httpStop(void);
extern int         httpPost(int port, const char* path, const char* body);   // a POST to 127.0.0.1:<port>: the answer's status, 0: none
extern int         freePort(void);                                      // a port nobody listens on
extern bool        await(bool (*fn)(void));                             // fn true within 5 s

//
// An RSA key of the test's own: its JWK Set (one key, <kid>), and a JWS (RS256) of <claims> signed with it
//
extern char*       jwkSet(const char* kid);
extern char*       jwsSign(const char* kid, const char* claims);
extern void        fileSet(const char* path, const char* content);

#endif  // CORCEP_UNIT_UNITHELP_H_
