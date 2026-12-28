/*
 * XNETFTP - set the Atari clock from the network.
 *
 * Copyright (c) 2026 Haltero / Abstract.  MIT licence, see LICENSE.
 *
 * The server name is looked up with one DNS query (the DNS server comes
 * from DHCP, the gateway otherwise), then one SNTP request is sent.  The
 * clock is set some seconds after the address is known, then every
 * 6 hours; after a failure it tries again 10 minutes later.  Seconds are
 * enough for the Atari clock: no drift correction, no averaging.
 */
#include <string.h>
#include "sntp.h"

#define DNS_PORT_LOCAL  1053
#define NTP_PORT_LOCAL  1123
#define DNS_PORT        53
#define NTP_PORT        123

#define FIRST_MS   10000UL                  /* after the address is known   */
#define EVERY_MS   (6UL * 3600 * 1000)      /* then                         */
#define RETRY_MS   (10UL * 60 * 1000)       /* after a failure              */
#define ANSWER_MS  3000UL                   /* wait for one answer          */
#define TRIES      3
#define ARP_MS     300UL                    /* wait for ARP, then send again */

#define NTP_UNIX   2208988800UL             /* 1900-01-01 to 1970-01-01, s  */

enum { N_IDLE, N_DNS, N_NTP };

static struct sntp_config cfg;
static int phase, tries, arp_waits, pending, running;
static uint32_t next_at, sent_at, cookie;
static uint16_t dns_id;
static ip4_t server_ip;
static struct sntp_status st;

static int due(uint32_t t) { return (int32_t)(sys_ms() - t) >= 0; }
static void later(uint32_t ms) { next_at = sys_ms() + ms; }

/* "192.168.0.1" -> address, 0 if it is a name */
static ip4_t dotted(const char *s)
{
  ip4_t ip = 0;
  int i;
  for (i = 0; i < 4; i++) {
    unsigned n = 0, digits = 0;
    while (*s >= '0' && *s <= '9') { n = n * 10 + (unsigned)(*s++ - '0'); digits++; }
    if (!digits || digits > 3 || n > 255) return 0;
    ip = (ip << 8) | n;
    if (i < 3 && *s++ != '.') return 0;
  }
  return *s ? 0 : ip;
}

/* --------------------------------------------------------- dates */
/* days since 1970-01-01 of a date (proleptic Gregorian calendar) */
static long days_from_civil(int y, int m, int d)
{
  long era, yoe, doy, doe;
  y -= m <= 2;
  era = (y >= 0 ? y : y - 399) / 400;
  yoe = y - era * 400;
  doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + doe - 719468L;
}

static void civil_from_days(long z, int *y, int *m, int *d)
{
  long era, doe, yoe, doy, mp;
  z += 719468L;
  era = (z >= 0 ? z : z - 146096L) / 146097L;
  doe = z - era * 146097L;
  yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  mp = (5 * doy + 2) / 153;
  *d = (int)(doy - (153 * mp + 2) / 5 + 1);
  *m = (int)(mp < 10 ? mp + 3 : mp - 9);
  *y = (int)(yoe + era * 400 + (*m <= 2));
}

static int weekday(long days) { return (int)((days % 7 + 11) % 7); }   /* 0 = Sunday */

/* the n-th Sunday of a month (n = 0: the last one), as a day number */
static long sunday(int y, int m, int n)
{
  long d;
  if (n == 0) {
    d = days_from_civil(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - 1;
    return d - weekday(d);
  }
  d = days_from_civil(y, m, 1);
  return d + (7 - weekday(d)) % 7 + 7L * (n - 1);
}

/* is summer time in force at this UTC time? */
static int summer(uint32_t utc, int tz, int dst)
{
  int y, m, d;
  long start, end, t = (long)(utc / 86400);
  civil_from_days(t, &y, &m, &d);
  if (dst == DST_EU) {           /* last Sunday of March / October, 01:00 UTC */
    start = sunday(y, 3, 0) * 86400 + 3600;
    end   = sunday(y, 10, 0) * 86400 + 3600;
  } else if (dst == DST_US) {    /* 2nd Sunday of March 02:00 / 1st of November 02:00 local */
    start = sunday(y, 3, 2) * 86400 + 7200 - tz * 60L;
    end   = sunday(y, 11, 1) * 86400 + 3600 - tz * 60L;
  } else return 0;
  return (long)utc >= start && (long)utc < end;
}

void sntp_local(uint32_t utc, int tz, int dst, struct sntp_tm *tm)
{
  uint32_t t = utc + (uint32_t)(tz * 60L) + (summer(utc, tz, dst) ? 3600UL : 0);
  uint32_t s = t % 86400UL;
  civil_from_days((long)(t / 86400UL), &tm->year, &tm->mon, &tm->day);
  tm->hour = (int)(s / 3600); tm->min = (int)(s / 60 % 60); tm->sec = (int)(s % 60);
}

/* ------------------------------------------------------------ DNS */
static void dns_send(void)
{
  uint8_t *f = net_txbuf();
  uint8_t *d = f + ETH_HDR + IP_HDR + UDP_HDR, *o = d + 12;
  const char *p = cfg.server;
  ip4_t dns = net.dns ? net.dns : net.gw;
  memset(d, 0, 12);
  put16(d, dns_id);
  put16(d + 2, 0x0100);                        /* standard query, recursion */
  put16(d + 4, 1);                             /* one question              */
  while (*p) {                                 /* "pool.ntp.org" -> labels  */
    uint8_t *len = o++;
    while (*p && *p != '.' && o - d < 12 + 255) *o++ = (uint8_t)*p++;
    *len = (uint8_t)(o - len - 1);
    if (*p == '.') p++;
  }
  *o++ = 0;
  put16(o, 1); put16(o + 2, 1); o += 4;        /* type A, class IN          */
  pending = 0;
  if (dns && udp_send(dns, DNS_PORT_LOCAL, DNS_PORT, f, (unsigned)(o - d)) < 0 && ++arp_waits < 10) {
    pending = 1; later(ARP_MS); return;        /* the gateway is being resolved */
  }
  sent_at = sys_ms();
  later(ANSWER_MS);
}

/* skip a name, compressed or not; NULL if it runs out of the packet */
static const uint8_t *skip_name(const uint8_t *p, const uint8_t *end)
{
  while (p < end) {
    if (*p == 0) return p + 1;
    if ((*p & 0xc0) == 0xc0) return p + 2 <= end ? p + 2 : NULL;
    if (*p & 0xc0) return NULL;
    p += 1 + *p;
  }
  return NULL;
}

static void ntp_send(void);

static void dns_input(ip4_t src, uint16_t sport, const uint8_t *d, unsigned len)
{
  const uint8_t *p, *end = d + len;
  unsigned q, a;
  if (phase != N_DNS || sport != DNS_PORT || len < 12 || get16(d) != dns_id) return;
  if (!(d[2] & 0x80) || (d[3] & 0x0f)) { later(0); tries = TRIES; return; }   /* error: give up */
  q = get16(d + 4); a = get16(d + 6);
  p = d + 12;
  while (q--) { p = skip_name(p, end); if (!p || p + 4 > end) return; p += 4; }
  while (a--) {
    unsigned type, rdlen;
    p = skip_name(p, end);
    if (!p || p + 10 > end) return;
    type = get16(p); rdlen = get16(p + 8);
    p += 10;
    if (p + rdlen > end) return;
    if (type == 1 && get16(p - 8) == 1 && rdlen == 4) {
      server_ip = get32(p);
      phase = N_NTP; tries = 0; arp_waits = 0;
      ntp_send();
      return;
    }
    p += rdlen;                                /* a CNAME, for example      */
  }
}

/* ------------------------------------------------------------ SNTP */
static void ntp_send(void)
{
  uint8_t *f = net_txbuf();
  uint8_t *d = f + ETH_HDR + IP_HDR + UDP_HDR;
  memset(d, 0, 48);
  d[0] = 0x23;                                 /* version 4, client         */
  cookie = cookie * 1103515245UL + 12345 + sys_ms();
  put32(d + 40, cookie);                       /* sent back as "originate"  */
  put32(d + 44, ~cookie);
  pending = 0;
  if (udp_send(server_ip, NTP_PORT_LOCAL, NTP_PORT, f, 48) < 0 && ++arp_waits < 10) {
    pending = 1; later(ARP_MS); return;
  }
  sent_at = sys_ms();
  later(ANSWER_MS);
}

static void ntp_input(ip4_t src, uint16_t sport, const uint8_t *d, unsigned len)
{
  uint32_t secs, frac, rtt, utc;
  struct sntp_tm tm;
  if (phase != N_NTP || sport != NTP_PORT || src != server_ip || len < 48) return;
  if ((d[0] & 7) != 4 || (d[0] >> 6) == 3 || d[1] == 0 || d[1] > 15) return;   /* not synchronised */
  if (get32(d + 24) != cookie || get32(d + 28) != ~cookie) return;            /* not our question */
  secs = get32(d + 40); frac = get32(d + 44);
  if (!secs) return;
  rtt = sys_ms() - sent_at;
  /* half the round trip, and round to the nearest second */
  if ((frac >> 22) + rtt / 2 >= 512) secs++;
  utc = secs - NTP_UNIX;                       /* wraps correctly after 2036 */
  sntp_local(utc, cfg.tz, cfg.dst, &tm);
  sys_set_clock(&tm);
  st.state = SNTP_OK;
  st.hour = tm.hour; st.min = tm.min;
  phase = N_IDLE;
  later(EVERY_MS);
}

/* ---------------------------------------------------------- driver */
static void begin(void)
{
  tries = 0; arp_waits = 0;
  server_ip = dotted(cfg.server);
  if (server_ip) { phase = N_NTP; ntp_send(); }
  else { phase = N_DNS; dns_id = (uint16_t)(dns_id * 31 + sys_ms()); dns_send(); }
}

static void failed(void)
{
  phase = N_IDLE;
  st.state = SNTP_FAILED;
  later(RETRY_MS);
}

void sntp_start(const struct sntp_config *c)
{
  cfg = *c;
  cfg.server[sizeof(cfg.server) - 1] = 0;
  memset(&st, 0, sizeof(st));
  phase = N_IDLE;
  running = cfg.on && cfg.server[0];
  if (!running) return;
  st.state = SNTP_WAIT;
  udp_bind(DNS_PORT_LOCAL, dns_input);
  udp_bind(NTP_PORT_LOCAL, ntp_input);
  later(FIRST_MS);
}

void sntp_stop(void)
{
  if (running) { udp_bind(DNS_PORT_LOCAL, NULL); udp_bind(NTP_PORT_LOCAL, NULL); }
  running = 0;
  phase = N_IDLE;
  st.state = SNTP_OFF;
}

void sntp_timers(void)
{
  if (!running || !net.up || !due(next_at)) return;
  if (phase == N_IDLE) { begin(); return; }
  if (!pending) {                              /* no answer in time */
    if (++tries >= TRIES) { failed(); return; }
    arp_waits = 0;
  }
  if (phase == N_DNS) dns_send(); else ntp_send();
}

void sntp_status(struct sntp_status *s) { *s = st; }
