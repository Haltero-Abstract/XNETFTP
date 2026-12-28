/*
 * XNETFTP - DHCP client (RFC 2131, options RFC 2132).
 *
 * Copyright (c) 2026 Haltero / Abstract.  MIT licence, see LICENSE.
 */
#include <string.h>
#include "net.h"

enum { D_OFF, D_SELECTING, D_REQUESTING, D_BOUND, D_RENEWING };
static const char *const names[] = { "off", "discover", "request", "bound", "renew" };

static int state = D_OFF;
static uint32_t xid, next_at, t1_at, lease_end;
static uint32_t backoff;
static int tries;
static ip4_t offered, server;

#define CLIENT_PORT 68
#define SERVER_PORT 67
#define MAGIC       0x63825363UL

const char *dhcp_state_name(void) { return names[state]; }

static void send_msg(uint8_t type)
{
  uint8_t *f = net_txbuf();
  uint8_t *d = f + ETH_HDR + IP_HDR + UDP_HDR, *o;
  unsigned n;
  memset(d, 0, 300);
  d[0] = 1; d[1] = 1; d[2] = 6;                    /* request, Ethernet */
  put32(d + 4, xid);
  put16(d + 10, 0x8000);                           /* please broadcast the reply */
  if (state == D_RENEWING) put32(d + 12, net.ip);  /* ciaddr */
  memcpy(d + 28, net.cfg.mac, 6);
  put32(d + 236, MAGIC);
  o = d + 240;
  *o++ = 53; *o++ = 1; *o++ = type;
  *o++ = 61; *o++ = 7; *o++ = 1; memcpy(o, net.cfg.mac, 6); o += 6;
  n = (unsigned)strlen(net.cfg.hostname);
  if (n) { *o++ = 12; *o++ = (uint8_t)n; memcpy(o, net.cfg.hostname, n); o += n; }
  if (type == 3 && state == D_REQUESTING) {        /* REQUEST after an OFFER */
    *o++ = 50; *o++ = 4; put32(o, offered); o += 4;
    *o++ = 54; *o++ = 4; put32(o, server); o += 4;
  }
  *o++ = 55; *o++ = 5; *o++ = 1; *o++ = 3; *o++ = 6; *o++ = 51; *o++ = 58;
  *o++ = 255;
  n = (unsigned)(o - d);
  if (n < 300) n = 300;
  udp_send(0xffffffffUL, CLIENT_PORT, SERVER_PORT, f, n);
}

static void schedule(uint32_t ms) { next_at = sys_ms() + ms; }

static void discover(void)
{
  state = D_SELECTING;
  xid = xid * 1103515245UL + 12345 + sys_ms();
  tries = 0; backoff = 2000;
  send_msg(1);
  schedule(backoff);
}

static void input(ip4_t src, uint16_t sport, const uint8_t *d, unsigned len)
{
  const uint8_t *o, *end;
  uint8_t type = 0;
  ip4_t mask = 0, router = 0, sid = 0, dns = 0;
  uint32_t lease = 0, t1 = 0;
  (void)src;
  if (sport != SERVER_PORT || len < 240 || d[0] != 2) return;
  if (get32(d + 4) != xid || memcmp(d + 28, net.cfg.mac, 6) || get32(d + 236) != MAGIC) return;
  o = d + 240; end = d + len;
  while (o < end && *o != 255) {
    uint8_t code = *o++, l;
    if (code == 0) continue;
    if (o >= end) break;
    l = *o++;
    if (o + l > end) break;
    switch (code) {
    case 53: if (l >= 1) type = o[0]; break;
    case 1:  if (l >= 4) mask = get32(o); break;
    case 3:  if (l >= 4) router = get32(o); break;
    case 6:  if (l >= 4) dns = get32(o); break;
    case 51: if (l >= 4) lease = get32(o); break;
    case 54: if (l >= 4) sid = get32(o); break;
    case 58: if (l >= 4) t1 = get32(o); break;
    }
    o += l;
  }
  if (type == 2 && state == D_SELECTING) {          /* OFFER */
    offered = get32(d + 16);
    server = sid;
    state = D_REQUESTING;
    tries = 0; backoff = 2000;
    send_msg(3);
    schedule(backoff);
  } else if (type == 5 && (state == D_REQUESTING || state == D_RENEWING)) {   /* ACK */
    net.ip = get32(d + 16);
    net.mask = mask ? mask : 0xffffff00UL;
    net.gw = router;
    net.dns = dns;
    net.up = 1;
    if (sid) server = sid;
    if (lease == 0 || lease > 7UL * 24 * 3600) lease = 7UL * 24 * 3600;
    if (t1 == 0 || t1 >= lease) t1 = lease / 2;
    if (t1 > 12UL * 3600) t1 = 12UL * 3600;
    state = D_BOUND;
    t1_at = sys_ms() + t1 * 1000;
    lease_end = sys_ms() + lease * 1000;
    sys_log("DHCP %u.%u.%u.%u", (unsigned)(net.ip >> 24), (unsigned)(net.ip >> 16) & 255,
            (unsigned)(net.ip >> 8) & 255, (unsigned)net.ip & 255);
  } else if (type == 6 && state != D_SELECTING) {   /* NAK */
    net.up = 0; net.ip = 0;
    discover();
  }
}

void dhcp_start(void)
{
  net.up = 0; net.ip = 0;
  udp_bind(CLIENT_PORT, input);
  xid = sys_ms() * 2654435761UL;
  discover();
}

void dhcp_stop(void)
{
  udp_bind(CLIENT_PORT, NULL);
  state = D_OFF;
}

void dhcp_timers(void)
{
  uint32_t now = sys_ms();
  switch (state) {
  case D_SELECTING:
  case D_REQUESTING:
    if ((int32_t)(now - next_at) < 0) return;
    if (state == D_REQUESTING && ++tries >= 4) { discover(); return; }
    if (backoff < 16000) backoff *= 2;
    send_msg(state == D_SELECTING ? 1 : 3);
    schedule(backoff);
    break;
  case D_BOUND:
    if ((int32_t)(now - t1_at) >= 0) {
      state = D_RENEWING;
      send_msg(3);
      schedule(30000);
    }
    break;
  case D_RENEWING:
    if ((int32_t)(now - lease_end) >= 0) {        /* lease lost */
      net.up = 0; net.ip = 0;
      discover();
    } else if ((int32_t)(now - next_at) >= 0) {
      send_msg(3);
      schedule(30000);
    }
    break;
  }
}
