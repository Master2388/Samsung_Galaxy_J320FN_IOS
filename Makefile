# Convenience wrapper around src/Makefile.
# Usage: make CROSS=/path/to/arm-none-eabi- [all|check|clean]
CROSS ?= arm-none-eabi-

.PHONY: all check clean xnu j3blk
all:
	$(MAKE) -C src CROSS=$(CROSS) all
check:
	$(MAKE) -C src CROSS=$(CROSS) check
clean:
	$(MAKE) -C src CROSS=$(CROSS) clean
xnu:
	CROSS=$(CROSS) python3 tools/mkxnu_j3.py --emmc-root --emmc-var $(if $(wildcard out/iosbin/HorizonSetup.cdhash),--trust-cache out/iosbin/HorizonSetup.cdhash $(if $(wildcard tools/iosbin/compat-trust-cache.txt),--trust-cache tools/iosbin/compat-trust-cache.txt) $(if $(wildcard tools/iosbin/probe-trust-cache.txt),--trust-cache tools/iosbin/probe-trust-cache.txt),)
	CROSS=$(CROSS) python3 tools/mkxnu_j3_loader.py

# block copy for TWRP, for positions past 4 GiB (used by tools/pull_var.py)
j3blk:
	mkdir -p out
	$(CROSS)gcc -Wall -Wextra -O2 -marm -march=armv7-a -mfloat-abi=soft -ffreestanding -nostdlib -static -Wl,-Ttext=0x10000 -Wl,--build-id=none -Wl,-z,max-page-size=4096 -o out/j3blk tools/j3blk.c
