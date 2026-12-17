# Kernel-mode modules that run code on the Media Engine and probe its VME.
TARGETS = basic subword opcodes opcodes_slim
COMMON_KERNEL = 1
EXTRA_OBJS = harness.o

COMMON_DIR = ../../../common
include $(COMMON_DIR)/common.mk

# The ME code and the harness share its layout.
$(addsuffix .o,$(TARGETS)) harness.o: harness.h
