//
// FILE            stateTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// --state: the file written and read back, one that is not a state, a disk that does not take it
//
#include <errno.h>                               // errno, ENOSPC
#include <stdio.h>                               // fopen
#include <stdlib.h>                              // free
#include <string.h>                              // memcmp
#include <sys/stat.h>                            // stat, mkdir
#include <unistd.h>                              // access

#include "corAlloc/corAlloc.h"                   // corAlloc
#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*
#include "corTree/corTreeBin.h"                  // corTreeBinEncode

#include "corCep.h"
#include "mocks.h"
#include "unitHelp.h"



#define RULES "[{\"id\":\"r\",\"when\":{\"json\":{\"events\":[{\"event\":\"a\",\"type\":\"Door\",\"attribute\":\"open\"}]," \
              "\"pattern\":{\"seq\":[\"a\",\"a\"],\"within\":\"PT1H\"}}},\"then\":{\"json\":[{\"type\":\"Light\",\"set\":{\"on\":true}}]}}]"

static int fires = 0;

static void fire(CepRule* ruleP, const char* entity, void* ctx)
{
  (void) ruleP;
  (void) entity;
  (void) ctx;
  ++fires;
}

static void fileWrite(const char* path, const char* bytes, int len)
{
  FILE* fP = fopen(path, "w");
  fwrite(bytes, 1, len, fP);
  fclose(fP);
}

//
// eventIn - the first press, in <tenant>
//
static int eventIn(CepRules* rP, const char* tenant)
{
  fires = 0;
  patternsEvent(tenantOf(tenant)->patterns, rP, 0, "d1", NULL, nowMs(), fire, NULL);
  return fires;
}



// -----------------------------------------------------------------------------
//
// Written and read: each tenant's matches in its own
//
COR_TEST(writtenAndRead)
{
  CepRules* rP = rulesOf(RULES);

  logCatch();
  cep.rulesTenant = "cep";
  cep.tenants     = ",north";
  COR_CHECK(stateSave());                        // no --state: nothing to do
  stateLoad();
  COR_CHECK_INT(stateLoadTenant(NULL, ""), 0);

  stateFile = tmpPath("state");
  stateLoad();
  COR_CHECK(logHas("none yet, starting empty"));
  tenantsRefresh(rP, nowMs());
  COR_CHECK_INT(eventIn(rP, "north"), 0);
  COR_CHECK(stateSave());
  tenantsFree();

  struct stat st;
  COR_CHECK_INT(stat(stateFile, &st), 0);
  COR_CHECK_INT(st.st_mode & 0777, 0600);

  stateLoad();
  COR_CHECK(logHas(" - read, 0 steps"));
  tenantsRefresh(rP, nowMs());
  COR_CHECK(logHas("state: tenant north - 1 rule's matches and deadlines read"));
  COR_CHECK_INT(eventIn(rP, "north"), 1);        // the second press: done
  COR_CHECK_INT(eventIn(rP, ""), 0);
  stateRelease();
  tenantsFree();
  rulesFree(rP);
}

COR_TEST(oneTenant)
{
  CepRules* rP = rulesOf(RULES);

  logCatch();
  cep.single = true;
  cep.rulesTenant = cep.tenants = "north";
  COR_CHECK_STR(stateLegacyTenant(), "north");
  stateFile = tmpPath("state");
  tenantsRefresh(rP, nowMs());
  COR_CHECK(stateSave());
  tenantsFree();

  stateLoad();
  tenantsRefresh(rP, nowMs());
  COR_CHECK(logHas("- 1 rule's matches and deadlines, 0 steps read"));
  stateRelease();
  tenantsFree();
  rulesFree(rP);
}



// -----------------------------------------------------------------------------
//
// Not a state
//
static bool startsEmpty(const char* why)
{
  logClear();
  logCatch();
  stateLoad();
  return logHas(why) && (stateLoadTenant(NULL, "") == 0);
}

COR_TEST(notAState)
{
  stateFile = tmpPath("state");
  fileWrite(stateFile, "", 0);
  COR_CHECK(startsEmpty("not read, starting empty"));
  fileWrite(stateFile, "hello, this is no state", 23);
  COR_CHECK(startsEmpty("not a corCep state (version 1 or 2), starting empty"));
  fileWrite(stateFile, "corCepS\0garbage", 15);
  COR_CHECK(startsEmpty("not a corCep state (version 1 or 2): "));

  mkdir(tmpPath("dir"), 0700);
  stateFile = tmpPath("dir");
  COR_CHECK(startsEmpty("not read, starting empty"));
  rmdir(stateFile);

  stateFile = format("%s/below", tmpPath("state"));   // a file, not a directory
  COR_CHECK(startsEmpty("Not a directory, starting empty"));
}

COR_TEST(damagedInside)                          // a state, its tenant's not one
{
  CorBinTables tables;
  CorBinBuffer out = { NULL, 0, 0 };

  corTreeBinTablesInit(&tables, 4096, 4096);
  corTreeBinEncode(tree("{\"version\":2,\"tenants\":[7,{\"tenant\":7},{\"tenant\":\"cep\",\"version\":1,\"rules\":7}],\"steps\":7}"), NULL, &tables, &out);
  corTreeBinTablesRelease(&tables);

  char* bytes = corAlloc(testAlloc(), 8 + out.len);
  memcpy(bytes, "corCepS", 8);
  memcpy(&bytes[8], out.buf, out.len);
  stateFile = tmpPath("state");
  fileWrite(stateFile, bytes, 8 + out.len);
  free(out.buf);

  logCatch();
  cep.single      = true;
  cep.rulesTenant = cep.tenants = "cep";
  stateLoad();
  tenantsRefresh(NULL, 0);
  COR_CHECK(logHas("- 0 rules' matches and deadlines, 0 steps read"));
  stateRelease();
  tenantsFree();
}

static void* noMalloc(size_t size) { (void) size; return NULL; }
static void* noCalloc(size_t n, size_t size) { (void) n; (void) size; return NULL; }

COR_TEST(noMemoryToRead)
{
  stateFile = tmpPath("state");
  fileWrite(stateFile, "corCepS\0garbage", 15);
  mallocMock = noMalloc;
  COR_CHECK(startsEmpty("not read, starting empty"));
}



// -----------------------------------------------------------------------------
//
// Not written: told once, the last state left as it was, written again when it can be
//
static ssize_t diskFull(int fd, const void* buf, size_t len)
{
  if (len == 8)                                  // the first bytes go
    return __real_write(fd, buf, len);
  errno = ENOSPC;
  return -1;
}
static ssize_t diskFullAtOnce(int fd, const void* buf, size_t len) { (void) fd; (void) buf; (void) len; errno = ENOSPC; return -1; }
static ssize_t aByteAtATime(int fd, const void* buf, size_t len)   { return __real_write(fd, buf, (len == 8) ? 8 : 1); }
static int     fsyncFails(int fd)                                  { (void) fd; errno = EIO; return -1; }
static int     renameFails(const char* from, const char* to)       { (void) from; (void) to; errno = EACCES; return -1; }

static bool sizeIs(long size)
{
  struct stat st;
  return (stat(stateFile, &st) == 0) && (st.st_size == size);
}

COR_TEST(notWritten)
{
  struct stat st;

  logCatch();
  cep.tenants = "";
  stateFile   = tmpPath("state");
  COR_CHECK(stateSave());
  stat(stateFile, &st);
  tenantsRefresh(NULL, 0);                       // from here on, another state

  callocMock = noCalloc;                         // the bytes first
  COR_CHECK(stateSave() == false);
  COR_CHECK(stateSave() == false);
  callocMock = NULL;
  COR_CHECK(logHas("- not written: out of memory"));
  COR_CHECK(sizeIs(st.st_size));
  COR_CHECK(stateSave());
  stat(stateFile, &st);
  tenantsFree();
  cep.tenants = "north";
  tenantsRefresh(NULL, 0);

  writeMock = diskFullAtOnce;
  COR_CHECK(stateSave() == false);
  COR_CHECK(logHas("- not written: No space left on device"));
  COR_CHECK(sizeIs(st.st_size));

  logClear();
  writeMock = diskFull;
  COR_CHECK(stateSave() == false);
  COR_CHECK(logHas("not written") == false);     // told already
  COR_CHECK(sizeIs(st.st_size));

  writeMock = aByteAtATime;
  COR_CHECK(stateSave());
  COR_CHECK(logHas("- written again"));
  COR_CHECK(sizeIs(st.st_size) == false);
  writeMock = NULL;

  fsyncMock = fsyncFails;
  COR_CHECK(stateSave() == false);
  COR_CHECK(logHas("- not written: Input/output error"));
  fsyncMock = NULL;
  COR_CHECK(stateSave());

  renameMock = renameFails;
  COR_CHECK(stateSave() == false);
  COR_CHECK(logHas("- not written: Permission denied"));
  renameMock = NULL;

  stateFile = format("%s/below", stateFile);
  COR_CHECK(stateSave() == false);
  tenantsFree();
}

//
// A path of 1100 characters: the temporary file is beside it, not at the first 1023 of them
//
COR_TEST(longPath)
{
  char* dir   = tmpPath("");
  char* path  = format("%s%sstate", dir, repeat("./", 550));

  logCatch();
  stateFile = path;
  COR_CHECK(stateSave());
  COR_CHECK_INT(access(tmpPath("state"), R_OK), 0);
}
