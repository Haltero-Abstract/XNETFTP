/*
 * XNETFTP - settings file XNETFTP.INF: "KEY=value" lines, # for comments.
 * Copyright (c) 2026 Haltero / Abstract.  MIT licence, see LICENSE.
 */
#include <stdio.h>
#include <string.h>
#include <osbind.h>
#include "config.h"

static char text[2048];

void config_defaults(struct settings *s)
{
  memset(s, 0, sizeof(*s));
  s->net.dhcp = 1;
  s->net.ip   = IP4(192, 168, 1, 50);
  s->net.mask = IP4(255, 255, 255, 0);
  s->net.gw   = IP4(192, 168, 1, 1);
  strcpy(s->net.hostname, "FALCON");
  s->ftp.port = 21;
  strcpy(s->ntp.server, "pool.ntp.org");
  s->ntp.tz = 60;
  s->ntp.dst = DST_EU;
}

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static unsigned long num(const char **p)
{
  unsigned long v = 0;
  while (**p >= '0' && **p <= '9') v = v * 10 + (unsigned long)(*(*p)++ - '0');
  return v;
}

static void read_ip(const char *v, ip4_t *ip)
{
  ip4_t r = 0;
  int i;
  for (i = 0; i < 4; i++) {
    unsigned long n;
    if (*v < '0' || *v > '9') return;
    n = num(&v);
    if (n > 255) return;
    r = (r << 8) | n;
    if (i < 3 && *v++ != '.') return;
  }
  *ip = r;
}

static void copy(char *d, const char *v, size_t n) { strncpy(d, v, n - 1); d[n - 1] = 0; }

static int hex(int c)
{
  c = up(c);
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static void set(struct settings *s, const char *k, const char *v)
{
  const char *p = v;
  if      (!strcmp(k, "ON"))       s->on = *v == '1';
  else if (!strcmp(k, "KEEP"))     s->keep = *v == '1';
  else if (!strcmp(k, "NUMBER"))   s->ftp.number = *v == '1';
  else if (!strcmp(k, "DHCP"))     s->net.dhcp = *v != '0';
  else if (!strcmp(k, "IP"))       read_ip(v, &s->net.ip);
  else if (!strcmp(k, "MASK"))     read_ip(v, &s->net.mask);
  else if (!strcmp(k, "GATEWAY"))  read_ip(v, &s->net.gw);
  else if (!strcmp(k, "NAME"))     copy(s->net.hostname, v, sizeof(s->net.hostname));
  else if (!strcmp(k, "USER"))     copy(s->ftp.user, v, sizeof(s->ftp.user));
  else if (!strcmp(k, "PASS"))     copy(s->ftp.pass, v, sizeof(s->ftp.pass));
  else if (!strcmp(k, "FLOPPIES")) s->ftp.floppies = *v == '1';
  else if (!strcmp(k, "NTP"))      s->ntp.on = *v == '1';
  else if (!strcmp(k, "NTPSERVER")) copy(s->ntp.server, v, sizeof(s->ntp.server));
  else if (!strcmp(k, "TZ")) {
    int neg = *p == '-';
    unsigned long n;
    if (*p == '-' || *p == '+') p++;
    n = num(&p);
    if (n <= 14 * 60) s->ntp.tz = neg ? -(int)n : (int)n;
  } else if (!strcmp(k, "DST")) {
    if (up(*v) == 'E') s->ntp.dst = DST_EU;
    else if (up(*v) == 'U') s->ntp.dst = DST_US;
    else s->ntp.dst = DST_NONE;
  }
  else if (!strcmp(k, "PORT")) {
    unsigned long n = num(&p);
    if (n > 0 && n < 50000) s->ftp.port = (uint16_t)n;
  } else if (!strcmp(k, "MAC")) {
    uint8_t m[6];
    int i;
    for (i = 0; i < 6; i++) {
      int a = hex(p[0]), b = a < 0 ? -1 : hex(p[1]);
      if (b < 0 || (i < 5 && p[2] != ':')) return;
      m[i] = (uint8_t)(a * 16 + b);
      p += 3;
    }
    if (m[0] & 1) return;                  /* not a station address */
    memcpy(s->net.mac, m, 6);
    s->have_mac = 1;
  }
}

int config_load(struct settings *s, const char *path)
{
  char *p, *line, *eq, *end;
  long n, h = Fopen(path, 0);
  config_defaults(s);
  if (h < 0) return -1;
  n = Fread((short)h, (long)sizeof(text) - 1, text);
  Fclose((short)h);
  if (n < 0) return -1;
  text[n] = 0;
  for (p = text; *p; ) {
    line = p;
    while (*p && *p != '\n') p++;
    if (*p) *p++ = 0;
    while (*line == ' ' || *line == '\t') line++;
    end = line + strlen(line);
    while (end > line && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    if (*line == '#' || !(eq = strchr(line, '='))) continue;
    *eq = 0;
    for (end = line; *end; end++) *end = (char)up(*end);
    while (end > line && end[-1] == ' ') *--end = 0;
    for (eq++; *eq == ' '; ) eq++;
    set(s, line, eq);
  }
  return 0;
}

static char *put_ip(char *o, const char *k, ip4_t a)
{
  return o + sprintf(o, "%s=%u.%u.%u.%u\r\n", k, (unsigned)(a >> 24), (unsigned)(a >> 16) & 255,
                     (unsigned)(a >> 8) & 255, (unsigned)a & 255);
}

int config_save(const struct settings *s, const char *path)
{
  char *o = text;
  long h, n;
  const uint8_t *m = s->net.mac;
  o += sprintf(o, "# XNETFTP - settings (edit with any text editor)\r\n");
  o += sprintf(o, "# ON=1: the network starts with the Atari\r\nON=%d\r\n", s->on);
  o += sprintf(o, "# KEEP=1: the network stays on when a program starts\r\nKEEP=%d\r\n", s->keep);
  o += sprintf(o, "# NUMBER=1: a long name that exists once cut gets ~1, 0: it is replaced\r\nNUMBER=%d\r\n", s->ftp.number);
  o += sprintf(o, "# DHCP=1: address from the router; DHCP=0: static address\r\nDHCP=%d\r\n", s->net.dhcp);
  o = put_ip(o, "IP", s->net.ip);
  o = put_ip(o, "MASK", s->net.mask);
  o = put_ip(o, "GATEWAY", s->net.gw);
  o += sprintf(o, "NAME=%s\r\n", s->net.hostname);
  o += sprintf(o, "# FTP account. Empty USER = free access\r\nUSER=%s\r\nPASS=%s\r\n",
               s->ftp.user, s->ftp.pass);
  o += sprintf(o, "PORT=%u\r\n", (unsigned)s->ftp.port);
  o += sprintf(o, "# FLOPPIES=1: show A: and B: too\r\nFLOPPIES=%d\r\n", s->ftp.floppies);
  o += sprintf(o, "# NTP=1: set the clock from the network. TZ: local time - UTC in minutes\r\n"
                  "# DST: summer time rule, EU, US or NONE\r\nNTP=%d\r\nNTPSERVER=%s\r\nTZ=%d\r\nDST=%s\r\n",
               s->ntp.on, s->ntp.server, s->ntp.tz,
               s->ntp.dst == DST_EU ? "EU" : s->ntp.dst == DST_US ? "US" : "NONE");
  if (s->have_mac)
    o += sprintf(o, "MAC=%02x:%02x:%02x:%02x:%02x:%02x\r\n", m[0], m[1], m[2], m[3], m[4], m[5]);
  n = (long)(o - text);
  h = Fcreate(path, 0);
  if (h < 0) return -1;
  if (Fwrite((short)h, n, text) != n) n = -1;
  Fclose((short)h);
  return n < 0 ? -1 : 0;
}
