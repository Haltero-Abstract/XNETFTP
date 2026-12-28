/*
 * XNETFTP - small TCP/IP stack and FTP server for the Atari NetUSBee /
 * EtherNEC cartridge.
 *
 * Copyright (c) 2026 Haltero / Abstract.  MIT licence, see LICENSE.
 *
 * net.h - common definitions: configuration, byte helpers, stack API.
 *
 * All protocol code reads and writes packet fields byte by byte through
 * the get16/put16/get32/put32 helpers: no packed structures, no
 * unaligned word access (the 68000 would raise an address error), and
 * the same code works on a big-endian Atari and a little-endian PC.
 */
#ifndef XNETFTP_NET_H
#define XNETFTP_NET_H

#include <stdint.h>
#include <stddef.h>

/* ---------------------------------------------------------------- sizes */
#define ETH_MTU        1500
#define ETH_FRAME_MAX  1518          /* with header, without the CRC      */
#define ETH_HDR        14
#define IP_HDR         20
#define TCP_HDR        20
#define UDP_HDR        8
#define TCP_MSS        (ETH_MTU - IP_HDR - TCP_HDR)    /* 1460 */

#define ARP_ENTRIES    8
#define TCP_CONNS      24            /* control + data connections        */
#define TCP_LISTENERS  8

/* ---------------------------------------------------------- byte access */
static inline uint16_t get16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t get32(const uint8_t *p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void put32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

/* IPv4 addresses are kept as host integers: 10.0.2.15 = 0x0A00020F */
typedef uint32_t ip4_t;
#define IP4(a,b,c,d) (((ip4_t)(a) << 24) | ((ip4_t)(b) << 16) | ((ip4_t)(c) << 8) | (ip4_t)(d))

/* ------------------------------------------------------- system services */
/* Provided by the platform (atari/ or host/). */
uint32_t sys_ms(void);                       /* milliseconds, wraps        */
void     sys_log(const char *fmt, ...);      /* one status line            */

/* Network card, see nic.h */
int  nic_send(const uint8_t *frame, unsigned len);
int  nic_recv(uint8_t *frame, unsigned max);  /* 0: nothing waiting        */
unsigned nic_rx_frames(void);                 /* full frames the card buffers */

/* -------------------------------------------------------------- stack */
struct net_config {
  uint8_t  mac[6];
  int      dhcp;          /* 1: get the address from a DHCP server         */
  ip4_t    ip, mask, gw;  /* static address (or the one DHCP gave)         */
  char     hostname[16];
};

struct net_state {
  struct net_config cfg;
  ip4_t    ip, mask, gw;  /* the address in use (0 while DHCP works)       */
  ip4_t    dns;           /* DNS server given by DHCP (0: none)            */
  int      up;            /* 1 once an address is set                      */
  uint32_t rx_frames, tx_frames, rx_dropped;
};
extern struct net_state net;

void net_init(const struct net_config *cfg);
void net_poll(void);               /* handle one received frame, if any   */
int  net_input(uint8_t *frame, unsigned len);
void net_timers(void);             /* call often (every few ms)           */

/* Ethernet / IP output used by the protocols.  The buffer passed to
 * ip_send must hold ETH_HDR + IP_HDR bytes of room before the payload. */
uint8_t *net_txbuf(void);          /* the shared transmit frame buffer    */
int  ip_send(ip4_t dst, uint8_t proto, uint8_t *frame, unsigned payload_len);
int  ip_send_bcast(uint8_t proto, uint8_t *frame, unsigned payload_len, ip4_t src);
uint16_t net_csum(uint32_t sum, const uint8_t *p, unsigned len);
uint32_t net_csum_add(uint32_t sum, const uint8_t *p, unsigned len);

/* UDP: one handler per local port */
typedef void (*udp_handler)(ip4_t src, uint16_t sport, const uint8_t *data, unsigned len);
void udp_bind(uint16_t port, udp_handler h);
int  udp_send(ip4_t dst, uint16_t sport, uint16_t dport, uint8_t *frame, unsigned len);

/* DHCP client (dhcp.c) */
void dhcp_start(void);
void dhcp_stop(void);
void dhcp_timers(void);
const char *dhcp_state_name(void);

#define IP_PROTO_ICMP 1
#define IP_PROTO_TCP  6
#define IP_PROTO_UDP  17

#endif
