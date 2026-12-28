# XNETFTP - desk accessory for the Atari ST / STE / TT / Falcon
# Toolchain: m68k-atari-mintelf-gcc 13 + libcmini 0.54 built with
# -fleading-underscore, and a libgcc with prefixed symbols in ULIB:
#   m68k-atari-mintelf-objcopy --prefix-symbols=_ libgcc.a $(ULIB)/libgcc.a
CC       = m68k-atari-mintelf-gcc
LIBCMINI ?= /opt/src/libcmini
ULIB     ?= /opt/cross/ulib
CFLAGS = -m68000 -O2 -std=gnu99 -fomit-frame-pointer -fno-builtin \
         -fleading-underscore -Wa,--register-prefix-optional \
         -Wall -Wextra -Wno-unused-parameter -nostdlib -I$(LIBCMINI)/include
OBJS = $(addprefix build/, acc.o accgem.o config.o nic_ne.o fs_tos.o crit.o ne_io.o fast.o \
         net.o tcp.o dhcp.o ftpd.o sntp.o)
TEXTS = atari/help_en.h atari/license_text.h

build/XNETFTP.ACC: $(OBJS)
	$(CC) -m68000 -nostdlib -s -Wl,-e,__start $(LIBCMINI)/build/crt0.o $(OBJS) \
	  -L$(LIBCMINI)/build -L$(ULIB) -lcmini -lgcc -o $@
build/%.o: atari/%.c atari/*.h src/*.h $(TEXTS)
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@
build/%.o: src/%.c src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@
build/%.o: atari/%.s
	@mkdir -p build
	$(CC) -m68000 -Wa,--register-prefix-optional -c $< -o $@
atari/help_en.h: doc/HELP_EN.TXT gen_text.py
	python3 gen_text.py $< $@ help_en
atari/license_text.h: LICENSE gen_text.py
	python3 gen_text.py $< $@ license_text
clean:
	rm -rf build

# self test for the Atari, no network needed (XTEST.TOS)
build/XTEST.TOS: host/test_loop.c build/net.o build/tcp.o build/dhcp.o build/ftpd.o build/fs_tos.o build/fast.o
	$(CC) $(CFLAGS) -D__atarist__ -c host/test_loop.c -o build/test_loop.o
	$(CC) -m68000 -nostdlib -s -Wl,-e,__start $(LIBCMINI)/build/crt0.o build/test_loop.o \
	  $(filter build/%.o,$^) -L$(LIBCMINI)/build -L$(ULIB) -lcmini -lgcc -o $@

# accessory with a simulated card, to try the windows in an emulator
build/XNETSIM.ACC: host/nic_fake.c $(OBJS)
	$(CC) $(CFLAGS) -c host/nic_fake.c -o build/nic_fake.o
	$(CC) -m68000 -nostdlib -s -Wl,-e,__start $(LIBCMINI)/build/crt0.o $(filter-out build/nic_ne.o,$(OBJS)) \
	  build/nic_fake.o -L$(LIBCMINI)/build -L$(ULIB) -lcmini -lgcc -o $@
