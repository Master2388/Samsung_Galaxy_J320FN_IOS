# Convenience wrapper around src/Makefile.
# Usage: make CROSS=/path/to/arm-none-eabi- [all|check|clean]
CROSS ?= arm-none-eabi-

.PHONY: all check clean
all:
	$(MAKE) -C src CROSS=$(CROSS) all
check:
	$(MAKE) -C src CROSS=$(CROSS) check
clean:
	$(MAKE) -C src CROSS=$(CROSS) clean
