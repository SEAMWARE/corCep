//
// FILE            scheduleTest.c
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The schedules: what a cron says, and when it and an 'at' fire next - in Madrid (daylight saving: 2026-03-29 02:00 ->
// 03:00, 2026-10-25 03:00 -> 02:00)
//
#include <pthread.h>                             // pthread_create
#include <stdio.h>                               // sscanf
#include <stdlib.h>                              // setenv
#include <string.h>                              // memset
#include <time.h>                                // mktime, tzset

#include "corBase/corUnitTest.h"                 // COR_TEST, COR_CHECK*

#include "corCep.h"
#include "unitHelp.h"



static void madrid(void)
{
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();
}

static time_t at(const char* s)                  // "2026-01-01 07:00:00", local
{
  struct tm tm;

  memset(&tm, 0, sizeof(tm));
  sscanf(s, "%d-%d-%d %d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec);
  tm.tm_year -= 1900;
  tm.tm_mon  -= 1;
  tm.tm_isdst = -1;
  return mktime(&tm);
}

static const char* cronAfter(const char* cron, const char* after)
{
  CepRule rule;
  char    why[256] = "";

  memset(&rule, 0, sizeof(rule));
  rule.kind = CepPatternCron;
  if (cronParse(cron, &rule.cron, why, sizeof(why)) == false)
    return format("refused: %s", why);

  time_t t = scheduleNext(&rule, at(after));
  return (t == 0) ? "never" : scheduleText(t, format("%40s", ""), 40);
}

static const char* atAfter(CepRule rule, const char* after)
{
  rule.kind = CepPatternAt;

  time_t t = scheduleNext(&rule, at(after));
  return (t == 0) ? "never" : scheduleText(t, format("%40s", ""), 40);
}



static const char* cronAfterUtc(const char* cron, const char* after)   // <after>: the wall clock an hour ahead of UTC
{
  setenv("TZ", "CET-1", 1);
  tzset();
  time_t t = at(after);
  madrid();

  CepRule rule;
  char    why[256] = "";

  memset(&rule, 0, sizeof(rule));
  rule.kind = CepPatternCron;
  cronParse(cron, &rule.cron, why, sizeof(why));
  return scheduleText(scheduleNext(&rule, t), format("%40s", ""), 40);
}



// -----------------------------------------------------------------------------
//
// cron - each field, the names, the ranges, the steps
//
COR_TEST(cronFields)
{
  madrid();
  COR_CHECK_STR(cronAfter("0 7 * * 1-5", "2026-01-02 07:00:00"), "2026-01-05 07:00:00 +0100");       // a Friday -> Monday
  COR_CHECK_STR(cronAfter("*/15 * * * *", "2026-01-01 10:14:59"), "2026-01-01 10:15:00 +0100");
  COR_CHECK_STR(cronAfter("*/10 * * * * *", "2026-01-01 10:14:51"), "2026-01-01 10:15:00 +0100");
  COR_CHECK_STR(cronAfter("5/20 * * * *", "2026-01-01 10:25:00"), "2026-01-01 10:45:00 +0100");      // from 5, every 20
  COR_CHECK_STR(cronAfter("0 0 1 JAN,jul *", "2026-01-01 00:00:00"), "2026-07-01 00:00:00 +0200");
  COR_CHECK_STR(cronAfter("0 0 * * SUN", "2026-01-01 00:00:00"), "2026-01-04 00:00:00 +0100");
  COR_CHECK_STR(cronAfter("0 0 * * 7", "2026-01-01 00:00:00"), "2026-01-04 00:00:00 +0100");         // 7: Sunday too
  COR_CHECK_STR(cronAfter("0 0 13 * FRI", "2026-01-01 00:00:00"), "2026-01-02 00:00:00 +0100");      // both given: either
  COR_CHECK_STR(cronAfter("0 0 29 2 *", "2026-01-01 00:00:00"), "2028-02-29 00:00:00 +0100");
  COR_CHECK_STR(cronAfter("0 0 30 2 *", "2026-01-01 00:00:00"), "never");
}

COR_TEST(cronRefused)
{
  COR_CHECK_STR(cronAfter("0 7 * *", "2026-01-01 00:00:00"),
                "refused: 'cron' - 5 fields (minute hour day month weekday), or 6 with the second first: '0 7 * *'");
  COR_CHECK_STR(cronAfter("0 0 7 * * * *", "2026-01-01 00:00:00"),
                "refused: 'cron' - 5 fields (minute hour day month weekday), or 6 with the second first: '0 0 7 * * * *'");

  static const char* bad[][2] =
  {
    { "60 0 7 * * *",    "the second field '60' - *, n, a-b, a list, /step; 0 to 59" },
    { "x * * * *",       "the minute field 'x'" },
    { "1x * * * *",      "the minute field '1x'" },
    { "5-2 * * * *",     "the minute field '5-2'" },
    { "*/0 * * * *",     "the minute field '*/0'" },
    { "*/ * * * *",      "the minute field '*/'" },
    { "*/5x * * * *",    "the minute field '*/5x'" },
    { ", * * * *",       "the minute field ','" },
    { "0 24 * * *",      "the hour field '24'" },
    { "0 0 0 * *",       "the day of month field '0'" },
    { "0 0 1 FOO *",     "the month field 'FOO'" },
    { "0 0 * * 8",       "the day of week field '8'" }
  };
  for (int ix = 0; ix < (int) (sizeof(bad) / sizeof(bad[0])); ix++)
    COR_CHECK(strstr(cronAfter(bad[ix][0], "2026-01-01 00:00:00"), bad[ix][1]) != NULL);
}

//
// Every minute of the hour but the first ten, one by one: 149 characters
//
COR_TEST(cronLongField)
{
  char list[256] = "10";

  madrid();
  for (int ix = 11; ix < 60; ix++)
    snprintf(&list[strlen(list)], sizeof(list) - strlen(list), ",%d", ix);

  COR_CHECK_STR(cronAfter(format("%s 7 * * *", list), "2026-01-01 07:58:00"), "2026-01-01 07:59:00 +0100");
  COR_CHECK_STR(cronAfter(format("0 7 * * %s", repeat("1,", 600)), "2026-01-01 00:00:00"), "refused: 'cron' - 1023 characters at most");
}

COR_TEST(cronDaylightSaving)
{
  madrid();
  COR_CHECK_STR(cronAfter("30 2 * * *", "2026-03-28 02:30:00"), "2026-03-30 02:30:00 +0200");        // 02:30 is skipped on the 29th
  COR_CHECK_STR(cronAfter("30 2 * * *", "2026-10-25 04:00:00"), "2026-10-26 02:30:00 +0100");
}



// -----------------------------------------------------------------------------
//
// at - a clock time, with an offset
//
COR_TEST(atClock)
{
  CepRule rule;

  madrid();
  memset(&rule, 0, sizeof(rule));
  rule.atSecond = 7 * 3600 + 30;

  COR_CHECK_STR(atAfter(rule, "2026-01-01 06:00:00"), "2026-01-01 07:00:30 +0100");
  COR_CHECK_STR(atAfter(rule, "2026-01-01 07:00:30"), "2026-01-02 07:00:30 +0100");
  rule.offsetS = -3600;
  COR_CHECK_STR(atAfter(rule, "2026-01-01 06:30:00"), "2026-01-02 06:00:30 +0100");
}

COR_TEST(cronInAnHourRepeated)                  // 2026-10-25: 03:00 +0200 is 02:00 +0100
{
  const char* first = cronAfterUtc("45 2 * * *", "2026-10-25 01:40:00");

  COR_CHECK(strncmp(first, "2026-10-25 02:45:00 +0", 22) == 0);                                      // the C library says which of the two
  COR_CHECK_STR(cronAfterUtc("45 2 * * *", (first[22] == '2') ? "2026-10-25 01:45:00" : "2026-10-25 02:45:00"), "2026-10-26 02:45:00 +0100");
}

COR_TEST(atOffsetOverMidnight)
{
  CepRule rule;

  madrid();
  memset(&rule, 0, sizeof(rule));
  rule.atSecond = 23 * 3600;
  rule.offsetS  = 2 * 3600;                      // 01:00, the day after
  COR_CHECK_STR(atAfter(rule, "2026-01-01 00:30:00"), "2026-01-01 01:00:00 +0100");

  rule.offsetS = 50 * 3600;                      // 01:00, two days and two hours after 23:00
  COR_CHECK_STR(atAfter(rule, "2026-01-05 00:30:00"), "2026-01-05 01:00:00 +0100");
  rule.offsetS = -96 * 3600;                     // four days before
  COR_CHECK_STR(atAfter(rule, "2026-01-05 00:30:00"), "2026-01-05 23:00:00 +0100");
}

COR_TEST(atDaylightSaving)
{
  CepRule rule;

  madrid();
  memset(&rule, 0, sizeof(rule));
  rule.atSecond = 2 * 3600 + 1800;
  COR_CHECK_STR(atAfter(rule, "2026-03-28 02:30:00"), "2026-03-30 02:30:00 +0200");                  // 02:30 is skipped on the 29th
}

COR_TEST(atSun)
{
  CepRule rule;

  madrid();
  memset(&rule, 0, sizeof(rule));
  rule.lat    = 40.4168;                         // Madrid: 2026-06-21, sunrise 06:44, sunset 21:48
  rule.lon    = -3.7038;
  rule.atKind = CepAtSunrise;
  COR_CHECK(strncmp(atAfter(rule, "2026-06-21 00:00:00"), "2026-06-21 06:4", 15) == 0);
  rule.atKind = CepAtSunset;
  COR_CHECK(strncmp(atAfter(rule, "2026-06-21 12:00:00"), "2026-06-21 21:4", 15) == 0);
  rule.offsetS = 86400 * 5;                      // five days later: every evening, not every sixth
  COR_CHECK(strncmp(atAfter(rule, "2026-06-21 12:00:00"), "2026-06-21 21:4", 15) == 0);
  rule.offsetS = 0;

  rule.lat = 78.22;                              // Svalbard: no sunset from late April to late August
  rule.lon = 15.65;
  COR_CHECK(strncmp(atAfter(rule, "2026-06-21 12:00:00"), "2026-08-2", 9) == 0);
  rule.lat = 90;                                 // the pole: none
  COR_CHECK_STR(atAfter(rule, "2026-06-21 12:00:00"), "never");
}



// -----------------------------------------------------------------------------
//
// Numbers past an int; two threads at once - the engine reads the rules, /dry-run its own
//
COR_TEST(cronLargeNumbers)
{
  madrid();
  COR_CHECK_STR(cronAfter("5/2147483647 * * * *", "2026-01-01 10:00:00"), "2026-01-01 10:05:00 +0100");
  COR_CHECK_STR(cronAfter("5/2147483647 * * * *", "2026-01-01 10:05:00"), "2026-01-01 11:05:00 +0100");
  COR_CHECK(strncmp(cronAfter("4294967301 * * * *", "2026-01-01 10:00:00"), "refused: 'cron': the minute field", 33) == 0);
  COR_CHECK(strncmp(cronAfter("99999999999999999999 * * * *", "2026-01-01 10:00:00"), "refused: 'cron': the minute field", 33) == 0);
}

static void* cronLoop(void* arg)
{
  CepCron cron;
  char    why[256];
  long    bad = 0;

  for (int ix = 0; ix < 20000; ix++)
  {
    if ((cronParse((char*) arg, &cron, why, sizeof(why)) == false) || (cron.minute != 0x2AULL))
      ++bad;
  }
  return (void*) bad;
}

COR_TEST(cronInTwoThreads)
{
  pthread_t one;
  pthread_t two;
  void*     bad[2];

  pthread_create(&one, NULL, cronLoop, (void*) "1,3,5 1,2,3,4 * * *");
  pthread_create(&two, NULL, cronLoop, (void*) "1,3,5 * 1,2,3,4,5,6 * 1-5");
  pthread_join(one, &bad[0]);
  pthread_join(two, &bad[1]);
  COR_CHECK_INT((long) bad[0] + (long) bad[1], 0);
}
