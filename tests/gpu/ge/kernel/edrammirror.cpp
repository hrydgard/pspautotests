#include <common.h>

// How VRAM's mirrors up to 0x04FFFFFF behave with 2MB and with 4MB of EDRAM enabled. Only a
// PSP-2000 or later can switch to 4MB; a PSP-1000 refuses the switch, and prints the 2MB layout
// throughout.
//
// Every word is written with a tag and its own offset, so a word read back says where it was
// written. All accesses go through the uncached 0x44000000 view.

extern "C" {
int sceGeEdramGetSize();
int sceGeEdramGetHwSize();
int sceGeEdramSetSize(int size);
}

static const u32 REGION_SIZE = 0x00200000;
static const u32 REGION_WORDS = REGION_SIZE / 4;

static volatile u32 *Region(int r) {
	return (volatile u32 *)(0x44000000 + r * REGION_SIZE);
}

static void Fill(int r, u32 tag) {
	volatile u32 *p = Region(r);
	for (u32 i = 0; i < REGION_WORDS; ++i) {
		p[i] = tag | (i * 4);
	}
}

static const char *TagName(u32 v) {
	switch (v & 0xF0000000) {
	case 0x10000000: return "A";
	case 0x20000000: return "B";
	default: return "?";
	}
}

static void Describe(const char *title) {
	checkpointNext(title);
	const int size = sceGeEdramGetSize();
	checkpoint("  sceGeEdramGetSize: %08x", size);

	// With 2MB, reading 0x04800000 hung a PSP-2000, so only the 4MB layout is read that far.
	const int regions = size == 0x400000 ? 8 : 4;
	static const u32 probes[] = { 0, 4, 0x10, 0x40, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x10000, 0x100000, 0x1FFFFC };
	for (int r = 0; r < regions; ++r) {
		volatile u32 *p = Region(r);
		u32 countA = 0, countB = 0, countOther = 0, identity = 0;
		for (u32 i = 0; i < REGION_WORDS; ++i) {
			const u32 v = p[i];
			switch (v & 0xF0000000) {
			case 0x10000000: countA++; break;
			case 0x20000000: countB++; break;
			default: countOther++; break;
			}
			if ((v & 0x0FFFFFFF) == i * 4) {
				identity++;
			}
		}
		// A new checkpoint block for each region: eight don't fit in the checkpoint buffer, and the long
		// loop above lets other threads run, which isn't what's being tested.
		char header[128];
		snprintf(header, sizeof(header), "  %08x: A=%d B=%d other=%d, at own offset=%d", (unsigned)(0x04000000 + r * REGION_SIZE), (int)countA, (int)countB, (int)countOther, (int)identity);
		checkpointNext(header);
		for (size_t j = 0; j < ARRAY_SIZE(probes); ++j) {
			const u32 v = p[probes[j] / 4];
			checkpoint("    +%06x: %s %06x", probes[j], TagName(v), v & 0x0FFFFFFF);
		}
	}
}

// A is written through 0x04000000, then B through 0x04200000. Where the two are the same memory,
// B overwrites A.
static void FillAndDescribe(const char *title) {
	Fill(0, 0x10000000);
	Fill(1, 0x20000000);
	Describe(title);
}

static void Clear(int r) {
	volatile u32 *p = Region(r);
	for (u32 i = 0; i < REGION_WORDS; ++i) {
		p[i] = 0;
	}
}

// The upper 2MB keeps its contents through 2MB mode, so whatever a previous run left there would show.
static void ClearUpper() {
	if (sceGeEdramSetSize(0x400000) == 0) {
		Clear(1);
		sceGeEdramSetSize(0x200000);
	}
}

extern "C" int main(int argc, char *argv[]) {
	checkpointNext("Sizes:");
	checkpoint("  sceGeEdramGetSize: %08x", sceGeEdramGetSize());
	checkpoint("  sceGeEdramGetHwSize: %08x", sceGeEdramGetHwSize());

	ClearUpper();

	FillAndDescribe("2MB:");

	checkpointNext("Switch to 4MB:");
	checkpoint("  sceGeEdramSetSize: %08x", sceGeEdramSetSize(0x400000));
	Describe("4MB, contents from 2MB:");
	FillAndDescribe("4MB:");

	checkpointNext("Back to 2MB:");
	checkpoint("  sceGeEdramSetSize: %08x", sceGeEdramSetSize(0x200000));
	Describe("2MB, contents from 4MB:");

	checkpointNext("4MB again:");
	checkpoint("  sceGeEdramSetSize: %08x", sceGeEdramSetSize(0x400000));
	Describe("4MB, contents from 4MB through 2MB:");

	// Leave it as the firmware had it, and clear the screen.
	sceGeEdramSetSize(0x200000);
	ClearUpper();
	Clear(0);
	return 0;
}
