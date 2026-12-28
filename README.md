# XNETFTP — FTP server for the Atari NetUSBee, in the background of GEM

`XNETFTP.ACC` is a desk accessory for the Atari ST / STE / TT / Falcon with a
NetUSBee (or EtherNEC) cartridge. FileZilla, or any FTP client in passive
mode, can read and write the Atari's drives **while the GEM desktop stays
usable**.

![XNETFTP window](docs/xnetftp_window.png)

> **Status: first version, running on a real Falcon 030** (68882, 14 MB, TOS
> 4.04, CompactFlash with HDDriver 12, NetUSBee): DHCP, FileZilla login,
> browsing the drives, downloads, and uploads at up to 240 KB/s. Lost packets
> were tested on a PC, the ST version in an emulator only. Not tried yet on a
> real ST or TT.

## Install
1. Copy `bin/XNETFTP.ACC` to the root of the boot drive (`C:\`) and reboot.
   Remove other programs that use the card (STinG, uIPtool / `UIP.ACC`).
2. *Desk* menu → **XNETFTP (network)** → **[ Activate ]**.
3. FileZilla: host = the address shown in the window, port 21, encryption
   *Only use plain FTP (insecure)*, one simultaneous transfer.

When you start a program, a game for example, the connections are closed and the
card is stopped; the network starts again back on the desktop. (With EmuTOS it may
start again inside a GEM program.)

Tick **[X] Keep network on in programs** to stop nothing: the server goes on
working inside GEM programs. A game or a TOS program gives no time to desk
accessories, so the server waits until it ends; FileZilla is then still connected,
unless it asked something meanwhile.

Drives appear as folders (`/C`, `/D`…). The user guide is built in: **[?]**.

## Long names
The Atari keeps 8 + 3 characters: `Rick Dangerous 1.zip` and `Rick Dangerous 2.zip`
both become `RICK_DAN.ZIP`, and the second one replaces the first. Tick **[X] Long
names: add ~1 if existing** to keep both: the next ones become `RICK_D~1.ZIP`,
`RICK_D~2.ZIP`... A name that already fits in 8 + 3 is never numbered, and folders
are not either.

## Settings
`C:\XNETFTP.INF`, a text file created at the first start: `ON`, `KEEP`, `NUMBER`, `DHCP`, `IP`,
`MASK`, `GATEWAY`, `NAME`, `USER`, `PASS`, `PORT`, `FLOPPIES`, `MAC`, `NTP`,
`NTPSERVER`, `TZ`, `DST`. With an
empty `USER`, anyone on the network can log in; the username and the password can
also be typed in the window. FTP sends the password in clear
text: keep it inside your home network.

With `NTP=1` (or the box in the window) the Atari clock is set from a time
server some seconds after the network is up, then every 6 hours. `TZ` is the
local time minus UTC in minutes (60 for Paris), `DST` the summer time rule
(`EU`, `US` or `NONE`).

## What is inside
- `src/` — portable code: Ethernet, ARP, IPv4, ICMP echo, UDP, DHCP client,
  TCP (servers only), FTP server (PASV/EPSV, LIST/MLSD, REST, APPE, RNFR/RNTO…).
  Written from the RFCs.
- `atari/` — RTL8019AS driver, GEMDOS files, GEM accessory.
- `host/` — tests.

It is not based on uIP or uIPtool.

## Build
`m68k-atari-mintelf-gcc` 13 and [libcmini](https://github.com/freemint/libcmini)
0.54 built with `-fleading-underscore`; see the head of the `Makefile`.

```sh
make LIBCMINI=/path/to/libcmini ULIB=/path/to/prefixed/libgcc
make build/XTEST.TOS        # self test for the Atari, no card needed
make -f Makefile.host test  # driver model and memory tests on a PC
```

`XTEST.TOS` works in `C:\XTST`, removes it, and writes `C:\RESULT.TXT`.

## Licence
MIT, © 2026 Haltero / Abstract — see [`LICENSE`](LICENSE). The binary is linked
with libcmini (LGPL). Written with the help of an AI assistant (Claude).
