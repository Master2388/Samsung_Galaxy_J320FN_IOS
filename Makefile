# Convenience wrapper around src/Makefile.
# Usage: make CROSS=/path/to/arm-none-eabi- [all|check|clean]
CROSS ?= arm-none-eabi-

.PHONY: all check clean xnu
all:
	$(MAKE) -C src CROSS=$(CROSS) all
check:
	$(MAKE) -C src CROSS=$(CROSS) check
clean:
	$(MAKE) -C src CROSS=$(CROSS) clean
xnu:
	CROSS=$(CROSS) python3 tools/mkxnu_j3.py --emmc-root --emmc-var $(if $(wildcard out/iosbin/HorizonSetup.cdhash),--trust-cache out/iosbin/HorizonSetup.cdhash $(if $(wildcard tools/iosbin/compat-trust-cache.txt),--trust-cache tools/iosbin/compat-trust-cache.txt) $(if $(wildcard tools/iosbin/probe-trust-cache.txt),--trust-cache tools/iosbin/probe-trust-cache.txt),)
	CROSS=$(CROSS) python3 tools/mkxnu_j3_loader.py
