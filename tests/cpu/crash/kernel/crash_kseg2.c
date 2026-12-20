#include <common.h>

// A kernel module reading the same RAM and scratchpad word through each segment. Every read but the
// last works. The last, through 0xC0000000, is a bus error (data) on a PSP-2000 with 6.61, as is
// 0xC0010000 for the scratchpad.
//
// Also a bus error, seen while writing this: reading RAM in the kernel partition (0x08000000-0x083FFFFF)
// through 0x08000000 or 0x48000000, even from kernel mode. The GE uses those addresses, so a display
// list there doesn't run either (see tests/gpu/ge/kernel/edramdraw.cpp).

static void Probe(const char *name, u32 address) {
	checkpoint("%s %08x:", name, (unsigned)address);
	flushschedf();
	checkpoint("  %08x", (unsigned)*(volatile u32 *)address);
	flushschedf();
}

int main(int argc, char *argv[]) {
	// Only reads: the RAM word is the start of the user partition, whatever is there.
	Probe("scratchpad, user cached", 0x00010000);
	Probe("scratchpad, user uncached", 0x40010000);
	Probe("scratchpad, kernel cached", 0x80010000);
	Probe("scratchpad, kernel uncached", 0xA0010000);
	Probe("RAM, user cached", 0x08800000);
	Probe("RAM, user uncached", 0x48800000);
	Probe("RAM, kernel cached", 0x88800000);
	Probe("RAM, kernel uncached", 0xA8800000);
	Probe("RAM, 0xC0000000", 0xC8800000);
	return 0;
}
