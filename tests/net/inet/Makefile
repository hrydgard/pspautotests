TARGETS = blocking bind poll errors options addr udp tcp stats offline msg polledge states reuse limits errnothread timing sizes calls apscan apscan2 socktypes
EXTRA_OBJS = ../net-imports.o

COMMON_DIR = ../../../common
include $(COMMON_DIR)/common.mk

# The new tests include inet.h, and make doesn't know that by itself.
errors.o options.o addr.o udp.o tcp.o stats.o offline.o msg.o polledge.o states.o reuse.o limits.o errnothread.o timing.o sizes.o calls.o apscan.o apscan2.o socktypes.o: inet.h
