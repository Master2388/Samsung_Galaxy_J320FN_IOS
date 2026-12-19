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
	CROSS=$(CROSS) python3 tools/mkxnu_j3.py --emmc-root --emmc-var
	CROSS=$(CROSS) python3 tools/mkxnu_j3_loader.py
