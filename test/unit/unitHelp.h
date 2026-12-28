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
extern bool        logHas(const char* s);                               // ... one of them has <s>
extern void        logClear(void);
extern char*       tmpPath(const char* name);                           // a path in a directory made for the test, removed at its end
extern char*       repeat(const char* s, int n);                        // s, n times, in testAlloc
extern char*       format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));   // in testAlloc

#endif  // CORCEP_UNIT_UNITHELP_H_
