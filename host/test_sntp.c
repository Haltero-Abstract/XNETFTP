/*
 * XNETFTP - tests of the clock setting (src/sntp.c) on a PC, without a
 * network: summer time rules, then a DNS and an SNTP exchange with
 * answers built here.   make -f Makefile.host test_sntp && ./test_sntp
 *
 * Copyright (c) 2026 Haltero / Abstract.  MIT licence, see LICENSE.
 */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "../src/sntp.h"

struct net_state net;
static uint32_t now_ms = 1000;
static uint8_t txbuf[ETH_FRAME_MAX], sent[ETH_FRAME_MAX];
static unsigned sent_len, sent_count;
static ip4_t sent_dst;
static uint16_t sent_sport, sent_dport;
static udp_handler handlers[65536];
static struct sntp_tm set_tm;
static int set_count, fails;

uint32_t sys_ms(void) { return now_ms; }
void sys_log(const char *fmt, ...) { (void)fmt; }
uint8_t *net_txbuf(void) { return txbuf; }
void udp_bind(uint16_t port, udp_handler h) { handlers[port] = h; }
int udp_send(ip4_t dst, uint16_t sport, uint16_t dport, uint8_t *frame, unsigned len)
{
  memcpy(sent, frame + ETH_HDR + IP_HDR + UDP_HDR, len);
  sent_len = len; sent_dst = dst; sent_sport = sport; sent_dport = dport; sent_count++;
  return 0;
}
void sys_set_clock(const struct sntp_tm *tm) { set_tm = *tm; set_count++; }

static void check(int ok, const char *what)
{
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) fails++;
}

static void local_is(uint32_t utc, int tz, int dst, int y, int mo, int d, int h, int mi, int s, const char *what)
{
  struct sntp_tm t;
  sntp_local(utc, tz, dst, &t);
  check(t.year == y && t.mon == mo && t.day == d && t.hour == h && t.min == mi && t.sec == s, what);
  if (!(t.year == y && t.mon == mo && t.day == d && t.hour == h && t.min == mi && t.sec == s))
    printf("     got %04d-%02d-%02d %02d:%02d:%02d\n", t.year, t.mon, t.day, t.hour, t.min, t.sec);
}

static void run(uint32_t ms)          /* let time pass, calling the timers */
{
  uint32_t end = now_ms + ms;
  while (now_ms < end) { now_ms += 10; sntp_timers(); }
}

static void feed(uint16_t port, ip4_t src, uint16_t sport, const uint8_t *d, unsigned len)
{
  if (handlers[port]) handlers[port](src, sport, d, len);
}

int main(void)
{
  struct sntp_config c;
  struct sntp_status st;
  uint8_t r[512], *o;
  ip4_t ntp_ip = IP4(162, 159, 200, 1);

  /* 2026-03-29 01:00 UTC: Europe moves to summer time */
  local_is(1774745999UL, 60, DST_EU, 2026, 3, 29, 1, 59, 59, "EU: 00:59:59 UTC = 01:59:59 winter");
  local_is(1774746000UL, 60, DST_EU, 2026, 3, 29, 3, 0, 0, "EU: 01:00:00 UTC = 03:00:00 summer");
  /* 2026-10-25 01:00 UTC: back to winter time */
  local_is(1792889999UL, 60, DST_EU, 2026, 10, 25, 2, 59, 59, "EU: 00:59:59 UTC = 02:59:59 summer");
  local_is(1792890000UL, 60, DST_EU, 2026, 10, 25, 2, 0, 0, "EU: 01:00:00 UTC = 02:00:00 winter");
  local_is(1766880000UL, 60, DST_NONE, 2025, 12, 28, 1, 0, 0, "no summer time: UTC+1");
  local_is(1782864000UL, 0, DST_NONE, 2026, 7, 1, 0, 0, 0, "UTC, July");
  /* New York, UTC-5: 2026-03-08 and 2026-11-01 */
  local_is(1772953199UL, -300, DST_US, 2026, 3, 8, 1, 59, 59, "US: 01:59:59 EST");
  local_is(1772953200UL, -300, DST_US, 2026, 3, 8, 3, 0, 0, "US: 03:00:00 EDT");
  local_is(1793512799UL, -300, DST_US, 2026, 11, 1, 1, 59, 59, "US: 01:59:59 EDT");
  local_is(1793512800UL, -300, DST_US, 2026, 11, 1, 1, 0, 0, "US: 01:00:00 EST");
  local_is(951782400UL, 0, DST_NONE, 2000, 2, 29, 0, 0, 0, "2000-02-29 (leap year)");
  local_is(4102444800UL, 0, DST_NONE, 2100, 1, 1, 0, 0, 0, "2100-01-01");

  /* ---- a full exchange: DNS (CNAME + A, compressed names), then SNTP */
  memset(&net, 0, sizeof(net));
  net.up = 1; net.ip = IP4(192, 168, 0, 108); net.mask = 0xffffff00UL;
  net.gw = IP4(192, 168, 0, 254); net.dns = IP4(192, 168, 0, 1);
  memset(&c, 0, sizeof(c));
  c.on = 1; strcpy(c.server, "pool.ntp.org"); c.tz = 60; c.dst = DST_EU;
  sntp_start(&c);
  run(9000);
  check(sent_count == 0, "nothing sent before 10 s");
  run(1100);
  check(sent_count == 1 && sent_dst == net.dns && sent_dport == 53, "DNS question sent to the DHCP DNS server");
  check(sent_len == 12 + 14 + 4 && !memcmp(sent + 12, "\4pool\3ntp\3org\0", 14), "question: pool.ntp.org, type A");

  memcpy(r, sent, sent_len);
  r[2] = 0x81; r[3] = 0x80; put16(r + 6, 2);             /* answer, 2 records */
  o = r + sent_len;
  *o++ = 0xc0; *o++ = 12; put16(o, 5); put16(o + 2, 1); put32(o + 4, 60); put16(o + 8, 6); o += 10;
  memcpy(o, "\3ntp\2fr", 6); o += 6;                         /* CNAME data, skipped */
  *o++ = 0xc0; *o++ = 12; put16(o, 1); put16(o + 2, 1); put32(o + 4, 60); put16(o + 8, 4); o += 10;
  put32(o, ntp_ip); o += 4;
  sent_count = 0;
  feed(1053, net.dns, 53, r, (unsigned)(o - r));
  check(sent_count == 1 && sent_dst == ntp_ip && sent_dport == 123 && sent_len == 48 && sent[0] == 0x23,
        "SNTP request sent to the address from the A record");

  /* an answer that does not echo our timestamp is ignored */
  memset(r, 0, 48);
  r[0] = 0x24; r[1] = 2;
  put32(r + 40, 3975868800UL);                              /* 2025-12-28 00:00:00 UTC */
  feed(1123, ntp_ip, 123, r, 48);
  check(set_count == 0, "answer to another question: ignored");
  memcpy(r + 24, sent + 40, 8);
  put32(r + 40, 3975868800UL + 365UL * 86400);              /* 2026-12-28 00:00:00 UTC */
  put32(r + 44, 0x80000000UL);                              /* + 0.5 s: rounds up */
  feed(1123, ntp_ip, 123, r, 48);
  check(set_count == 1 && set_tm.year == 2026 && set_tm.mon == 12 && set_tm.day == 28 &&
        set_tm.hour == 1 && set_tm.min == 0 && set_tm.sec == 1, "clock set to 2026-12-28 01:00:01 (Paris)");
  sntp_status(&st);
  check(st.state == SNTP_OK && st.hour == 1 && st.min == 0, "status: set at 01:00");

  /* next one 6 hours later */
  sent_count = 0;
  run(6UL * 3600 * 1000 - 1000);
  check(sent_count == 0, "quiet for 6 hours");
  run(2000);
  check(sent_count == 1 && sent_dport == 53, "new setting after 6 hours");

  /* no answer: 3 tries 3 s apart, then failed, again 10 minutes later */
  sent_count = 0;
  run(9500);
  sntp_status(&st);
  check(sent_count == 2 && st.state == SNTP_FAILED, "no answer: 3 tries, then failed");
  sent_count = 0;
  run(10UL * 60 * 1000);
  check(sent_count == 1, "tries again 10 minutes later");

  /* a dotted address needs no DNS; a DNS error gives up at once */
  c.on = 1; strcpy(c.server, "192.168.0.1");
  sntp_stop(); sntp_start(&c); sent_count = 0;
  run(10100);
  check(sent_count == 1 && sent_dport == 123 && sent_dst == IP4(192, 168, 0, 1), "dotted address: SNTP at once");
  strcpy(c.server, "no.such.name");
  sntp_stop(); sntp_start(&c); sent_count = 0;
  run(10100);
  memcpy(r, sent, sent_len); r[2] = 0x81; r[3] = 0x83;      /* NXDOMAIN */
  feed(1053, net.dns, 53, r, sent_len);
  run(20);
  sntp_status(&st);
  check(st.state == SNTP_FAILED, "unknown name: failed without waiting");
  sntp_stop();
  sntp_status(&st);
  check(st.state == SNTP_OFF && handlers[1053] == NULL && handlers[1123] == NULL, "stop: ports released");

  printf(fails ? "%d FAILED\n" : "all good\n", fails);
  return fails != 0;
}
