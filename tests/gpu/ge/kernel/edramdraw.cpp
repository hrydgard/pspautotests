#include <common.h>
#include <pspthreadman.h>

// Where the GE draws a framebuffer at a VRAM offset past 2MB, with 2MB and with 4MB of EDRAM. A PSP-1000
// refuses the switch to 4MB.
//
// Each draw is a clear-mode sprite filling a 64x16 8888 buffer with one color. The CPU then counts
// that color at the buffer's offset in each 2MB half, through the uncached linear view.

extern "C" {
int sceGeEdramGetSize();
int sceGeEdramSetSize(int size);
int sceGeListEnQueue(const void *list, void *stall, int cbid, void *arg);
int sceGeListSync(int qid, int mode);
int sceGeBreak(int mode, void *param);
}

static const u32 FB_WIDTH = 64;
static const u32 FB_HEIGHT = 16;
static const u32 FB_WORDS = FB_WIDTH * FB_HEIGHT;

// In VRAM, where no case draws. A list in this module's own memory (the kernel partition, below
// 0x08400000) ended in an unhandled interrupt on a PSP-2000, even one with just FINISH and END.
static const u32 LIST_ADDR = 0x04100000;
static const u32 VERTEX_ADDR = 0x04100100;
// Written through the uncached view.
static volatile u32 *const listBuffer = (volatile u32 *)(LIST_ADDR | 0x40000000);
static volatile u32 *const vertexBuffer = (volatile u32 *)(VERTEX_ADDR | 0x40000000);

// offset is within each 2MB half.
static volatile u32 *Half(int h, u32 offset) {
	return (volatile u32 *)(0x44000000 + h * 0x00200000 + offset);
}

static void ClearHalves(int halves, u32 offset) {
	for (int h = 0; h < halves; ++h) {
		volatile u32 *p = Half(h, offset);
		for (u32 i = 0; i < FB_WORDS; ++i) {
			p[i] = 0;
		}
	}
}

static int Count(int h, u32 offset, u32 color) {
	volatile u32 *p = Half(h, offset);
	int n = 0;
	for (u32 i = 0; i < FB_WORDS; ++i) {
		if (p[i] == color) {
			n++;
		}
	}
	return n;
}

static int Draw(u32 fbp, u32 color) {
	volatile u32 *verts = vertexBuffer;
	// Through mode, 8888 color then 16-bit x, y, z: 12 bytes a vertex.
	verts[0] = color;
	verts[1] = 0;
	verts[2] = 0;
	verts[3] = color;
	verts[4] = FB_WIDTH | (FB_HEIGHT << 16);
	verts[5] = 0;

	volatile u32 *list = listBuffer;
	const u32 vaddr = VERTEX_ADDR;
	int n = 0;
	list[n++] = (0x9C << 24) | (fbp & 0x00FFFFFF);
	list[n++] = (0x9D << 24) | FB_WIDTH;
	list[n++] = (0xD2 << 24) | 3;
	list[n++] = (0x15 << 24) | 0;
	list[n++] = (0x16 << 24) | 479 | (271 << 10);
	list[n++] = (0xD6 << 24) | 0;
	list[n++] = (0xD7 << 24) | 0xFFFF;
	list[n++] = (0xD4 << 24) | 0;
	list[n++] = (0xD5 << 24) | (FB_WIDTH - 1) | ((FB_HEIGHT - 1) << 10);
	list[n++] = (0x1E << 24) | 0;
	list[n++] = (0x22 << 24) | 0;
	list[n++] = (0xE8 << 24) | 0;
	list[n++] = (0xE9 << 24) | 0;
	list[n++] = (0x12 << 24) | 0x800000 | (7 << 2) | (2 << 7);
	list[n++] = (0x10 << 24) | ((vaddr >> 8) & 0x000F0000);
	list[n++] = (0x01 << 24) | (vaddr & 0x00FFFFFF);
	list[n++] = (0xD3 << 24) | 0x301;
	list[n++] = (0x04 << 24) | (6 << 16) | 2;
	list[n++] = (0xD3 << 24) | 0;
	list[n++] = (0x0F << 24) | 0;
	list[n++] = (0x0C << 24) | 0;

	const int qid = sceGeListEnQueue((void *)LIST_ADDR, NULL, -1, NULL);
	if (qid < 0) {
		return qid;
	}
	// Polled, so a draw the GE doesn't finish is reported instead of hanging the test.
	for (int i = 0; i < 100; ++i) {
		const int state = sceGeListSync(qid, 1);
		if (state == 0) {
			return 0;
		}
		sceKernelDelayThread(1000);
	}
	sceGeBreak(1, NULL);
	return -1;
}

static void Test(const char *title, u32 fbp, u32 color) {
	const int halves = sceGeEdramGetSize() == 0x400000 ? 2 : 1;
	const u32 offset = fbp & 0x001FFFFF;
	ClearHalves(halves, offset);
	const int result = Draw(fbp, color);
	checkpointNext(title);
	checkpoint("  sceGeEdramGetSize: %08x, draw: %08x", sceGeEdramGetSize(), result);
	for (int h = 0; h < halves; ++h) {
		checkpoint("  %08x: %d of %d pixels", (unsigned)(0x04000000 + h * 0x00200000 + offset), Count(h, offset, color), (int)FB_WORDS);
	}
}

extern "C" int main(int argc, char *argv[]) {
	Test("2MB, fbp 000000:", 0x000000, 0xFF0000FF);
	Test("2MB, fbp 200000:", 0x200000, 0xFF00FF00);

	checkpointNext("Switch to 4MB:");
	checkpoint("  sceGeEdramSetSize: %08x", sceGeEdramSetSize(0x400000));

	Test("4MB, fbp 000000:", 0x000000, 0xFFFF0000);
	Test("4MB, fbp 200000:", 0x200000, 0xFF00FFFF);
	Test("4MB, fbp 3FF000:", 0x3FF000, 0xFFFFFF00);

	if (sceGeEdramGetSize() == 0x400000) {
		ClearHalves(2, 0);
		ClearHalves(2, 0x1FF000);
	}
	checkpointNext("Back to 2MB:");
	checkpoint("  sceGeEdramSetSize: %08x", sceGeEdramSetSize(0x200000));
	ClearHalves(1, 0);
	ClearHalves(1, LIST_ADDR & 0x001FFFFF);
	return 0;
}
