/*
 * XNETFTP - set the Atari clock from the network (SNTP, RFC 4330),
 * with a small DNS client (RFC 1035) to find the time server.
 *
 * Copyright (c) 2026 Haltero / Abstract.  MIT licence, see LICENSE.
 */
#ifndef XNETFTP_SNTP_H
#define XNETFTP_SNTP_H

#include "net.h"

enum { DST_NONE, DST_EU, DST_US };

struct sntp_config {
  int  on;                   /* 1: set the clock from the network          */
  char server[48];           /* name or dotted address of the time server */
  int  tz;                   /* local time - UTC, in minutes (+60: Paris)  */
  int  dst;                  /* summer time rule: DST_NONE, DST_EU, DST_US */
};

enum { SNTP_OFF, SNTP_WAIT, SNTP_OK, SNTP_FAILED };

struct sntp_status {
  int state;                 /* SNTP_OFF ... SNTP_FAILED                    */
  int hour, min;             /* local time of the last good setting         */
};

void sntp_start(const struct sntp_config *cfg);   /* after net_init        */
void sntp_stop(void);
void sntp_timers(void);                           /* call often            */
void sntp_status(struct sntp_status *st);

/* Local time of a UTC time (seconds since 1970), with the zone and the
 * summer time rule.  Exposed for the tests. */
struct sntp_tm { int year, mon, day, hour, min, sec; };
void sntp_local(uint32_t utc, int tz, int dst, struct sntp_tm *tm);

/* Provided by the platform: set the clock to this local time. */
void sys_set_clock(const struct sntp_tm *tm);

#endif
