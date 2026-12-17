// Byte and halfword accesses to the VME's buffers, from the Media Engine, one per ME run since a
// stalled access never returns. Base 0 words 4 and 5 hold 00ABCDEF and 00123456 before each.
#include "harness.h"

#define MARK 0xC0DE0001

#define ACCESS_FUNC(name, access) \
	static void name(volatile u32 *r) { \
		PROGRESS(10); \
		MeVmeClocks(); \
		volatile u32 *base0 = BASE_BUF(0); \
		base0[4] = 0x00ABCDEF; \
		base0[5] = 0x00123456; \
		asm volatile("sync"); \
		access; \
		asm volatile("sync"); \
		r[2] = MARK; \
		r[3] = base0[4]; \
		r[4] = base0[5]; \
		PROGRESS(ME_DONE); \
		while (1) { \
			continue; \
		} \
	}

ACCESS_FUNC(Lbu, r[1] = ((volatile u8 *)base0)[16])
ACCESS_FUNC(Lhu, r[1] = ((volatile u16 *)base0)[10])
ACCESS_FUNC(Sh, ((volatile u16 *)base0)[8] = 0x7788)
ACCESS_FUNC(Sb, ((volatile u8 *)base0)[20] = 0x99)
ACCESS_FUNC(Lw, r[1] = base0[4])

static void Test(const char *title, MeFunc func) {
	static u32 r[RESULT_WORDS];
	int reached = RunOnMe(func, r, 500);
	if (!reached) {
		printf("%s: the ME didn't start\n", title);
	} else if (r[2] != MARK) {
		printf("%s: stalled\n", title);
	} else {
		printf("%s: done, read %08x, words 4 and 5 then %08x %08x\n", title, (unsigned)r[1], (unsigned)r[3], (unsigned)r[4]);
	}
}

int main(int argc, char **argv) {
	Test("lw of word 4", &Lw);
	Test("lbu of byte 16", &Lbu);
	Test("lhu of half 10", &Lhu);
	Test("sh 7788 to half 8", &Sh);
	Test("sb 99 to byte 20", &Sb);
	Test("lw of word 4 again", &Lw);
	return 0;
}
