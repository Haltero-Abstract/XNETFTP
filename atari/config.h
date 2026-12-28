/* XNETFTP - settings file XNETFTP.INF.  MIT licence, see LICENSE. */
#ifndef XNETFTP_CONFIG_H
#define XNETFTP_CONFIG_H
#include "../src/net.h"
#include "../src/ftpd.h"
#include "../src/sntp.h"
struct settings {
  int on;                    /* the network was on: start it at boot */
  int keep;                  /* do not stop it when a program starts */
  int have_mac;
  struct net_config net;
  struct ftpd_config ftp;
  struct sntp_config ntp;
};
void config_defaults(struct settings *s);
int  config_load(struct settings *s, const char *path);   /* 0 = ok */
int  config_save(const struct settings *s, const char *path);
#endif
