comma := ,

# Builds one child module per set of thread parameters. The child defines its own
# module_start/module_stop, so it's linked without pspsdk's crt0_prx and without libc.
# Each entry: name, export list (none/start/stop/both), then the defines.

PSPSDK = $(shell psp-config --pspsdk-path)

CFLAGS = -G0 -O0 -Wall -I$(PSPSDK)/include
LDFLAGS = -G0 -nostartfiles -nostdlib -L$(PSPSDK)/lib -Wl,-q,-T$(PSPSDK)/lib/linkfile.prx -Wl,-zmax-page-size=128

CHILDREN =

default: all

# $(1) name, $(2) export list, $(3) START_PARAM, $(4) STOP_PARAM
define child
CHILDREN += child_$(1).prx
child_$(1).elf: child.c exports_$(2).c shared.h child.mak
	psp-gcc $$(CFLAGS) $$(LDFLAGS) $(if $(3),'-DSTART_PARAM=$(3)') $(if $(4),'-DSTOP_PARAM=$(4)') child.c exports_$(2).c -lpspmodinfo -lpspuser -o $$@
	psp-fixup-imports $$@
endef

$(eval $(call child,none,none,,))
$(eval $(call child,count0,start,0$(comma)0x30$(comma)0x100$(comma)0x4000,))
$(eval $(call child,stack0,start,3$(comma)0x20$(comma)0$(comma)0,))
$(eval $(call child,prio00,start,3$(comma)0$(comma)0x2000$(comma)0,))
$(eval $(call child,zero,start,3$(comma)0$(comma)0$(comma)0,))
$(eval $(call child,stack1,start,3$(comma)0x20$(comma)1$(comma)0,))
$(eval $(call child,stack100,start,3$(comma)0x20$(comma)0x100$(comma)0,))
$(eval $(call child,stack1ff,start,3$(comma)0x20$(comma)0x1FF$(comma)0,))
$(eval $(call child,stack200,start,3$(comma)0x20$(comma)0x200$(comma)0,))
$(eval $(call child,stack201,start,3$(comma)0x20$(comma)0x201$(comma)0,))
$(eval $(call child,stack2000,start,3$(comma)0x20$(comma)0x2000$(comma)0,))
$(eval $(call child,stackbig,start,3$(comma)0x20$(comma)0x10000000$(comma)0,))
$(eval $(call child,stack80000000,start,3$(comma)0x20$(comma)0x80000000$(comma)0,))
$(eval $(call child,stackffffff01,start,3$(comma)0x20$(comma)0xFFFFFF01$(comma)0,))
$(eval $(call child,stackmax,start,3$(comma)0x20$(comma)0xFFFFFFFF$(comma)0,))
$(eval $(call child,priomax,start,3$(comma)0xFFFFFFFF$(comma)0x2000$(comma)0,))
$(eval $(call child,attrmax,start,3$(comma)0x20$(comma)0x2000$(comma)0xFFFFFFFF,))
$(eval $(call child,prio01,start,3$(comma)0x01$(comma)0$(comma)0,))
$(eval $(call child,prio07,start,3$(comma)0x07$(comma)0$(comma)0,))
$(eval $(call child,prio08,start,3$(comma)0x08$(comma)0$(comma)0,))
$(eval $(call child,prio77,start,3$(comma)0x77$(comma)0$(comma)0,))
$(eval $(call child,prio78,start,3$(comma)0x78$(comma)0$(comma)0,))
$(eval $(call child,prio80,start,3$(comma)0x80$(comma)0$(comma)0,))
$(eval $(call child,attrvfpu,start,3$(comma)0x20$(comma)0$(comma)0x4000,))
$(eval $(call child,attruser,start,3$(comma)0x20$(comma)0$(comma)0x80000000,))
$(eval $(call child,attrkernel,start,3$(comma)0x20$(comma)0$(comma)0x1000,))
$(eval $(call child,attr1,start,3$(comma)0x20$(comma)0$(comma)1,))
$(eval $(call child,count0ok,start,0$(comma)0x30$(comma)0x2000$(comma)0x4000,))
$(eval $(call child,count1,start,1$(comma)0x30$(comma)0x2000$(comma)0x4000,))
$(eval $(call child,count2,start,2$(comma)0x30$(comma)0x2000$(comma)0x4000,))
$(eval $(call child,count4,start,4$(comma)0x30$(comma)0x2000$(comma)0x4000,))
$(eval $(call child,count1small,start,1$(comma)0x30$(comma)0x100$(comma)0,))
$(eval $(call child,stopstack100,stop,,3$(comma)0x20$(comma)0x100$(comma)0))
$(eval $(call child,stopstack2000,stop,,3$(comma)0x31$(comma)0x2000$(comma)0x4000))
$(eval $(call child,stopprio80,stop,,3$(comma)0x80$(comma)0$(comma)0))
$(eval $(call child,bothsmall,both,3$(comma)0x20$(comma)0x100$(comma)0,3$(comma)0x20$(comma)0x100$(comma)0))

all: $(CHILDREN)

exports_%.c: exports_%.exp
	psp-build-exports -b $< > $@

%.prx: %.elf
	psp-prxgen $< $@

clean:
	rm -f child_*.elf child_*.prx exports_*.c

.SECONDARY:
