// Where sceMpegBaseCscAvc's output lands when the destination is in one of VRAM's mirrors, which
// the CPU sees with the depth buffer's address permutation (gpu/ge/edramswizzle). Tengai Makyou:
// Daiyon no Mokushiroku converts its movies to 0x04374000 and draws them from there.
//
// A 64x64 frame of random YCbCr is converted to RAM as the reference, then to the same VRAM offset
// through each mirror. Each 32-byte run of the result is looked up in the reference, read both
// linearly (0x44000000) and back through the mirror it was written through, and the test prints
// how far the runs moved: as XOR distances, with how many runs moved by each. A CPU copy and a
// DMAC copy of the reference to the same place are the controls. All three write through the
// mirrors' mapping, so what is written through a mirror reads back intact through it.
#include "shared.h"

extern int sceMpegBaseCscInit(int bufferWidth);
extern int sceMpegBaseCscAvc(void *bufferRGB, void *unknown, int bufferWidth, void *csc);
extern int sceMpegBaseCscSetPixelMode(int pixelMode);
extern int sceDmacMemcpy(void *dst, const void *src, int size);
extern int sceGeEdramSetAddrTranslation(int value);

typedef struct {
	int height;  // macroblocks
	int width;
	int unk08;
	int unk0c;
	void *buffer[8];
} CscStruct;

#define FRAME 64
#define STRIDE 64
#define MAX_BYTES (STRIDE * FRAME * 4)
#define RUN 32
#define VRAM_OFFSET 0x00100000
// The layouts move a run by up to 0x3FE0 at translation 0x400, so a 16-bit frame can land past its own size.
#define SCAN_BYTES 0x4000

static u8 *g_ref;
static CscStruct g_csc;

static u32 g_rand = 1;
static u8 nextRandom() {
	g_rand = g_rand * 1103515245 + 12345;
	return (u8)(g_rand >> 16);
}

static void makeFrame() {
	// The sizes of a 64x64 frame's buffers: four luma, then four chroma.
	static const int sizes[8] = {1024, 1024, 1024, 1024, 512, 512, 512, 512};
	memset(&g_csc, 0, sizeof(g_csc));
	g_csc.height = FRAME / 16;
	g_csc.width = FRAME / 16;
	int i, j;
	for (i = 0; i < 8; ++i) {
		u8 *p = (u8 *)memalign(64, sizes[i]);
		for (j = 0; j < sizes[i]; ++j) {
			p[j] = nextRandom();
		}
		sceKernelDcacheWritebackRange(p, sizes[i]);
		g_csc.buffer[i] = p;
	}
	sceKernelDcacheWritebackRange(&g_csc, sizeof(g_csc));
}

static void freeFrame() {
	int i;
	for (i = 0; i < 8; ++i) {
		free(g_csc.buffer[i]);
	}
}

// Prints where the runs of what's at `read` came from in g_ref, as XOR distances.
static void reportRuns(const char *what, const u8 *read, int scanBytes, int bytes) {
	int dists[16];
	int counts[16];
	int numDists = 0;
	int missing = 0, untouched = 0;
	int run, k;
	for (run = 0; run < scanBytes / RUN; ++run) {
		const u8 *p = read + run * RUN;
		int allCC = 1;
		for (k = 0; k < RUN; ++k) {
			if (p[k] != 0xCC) {
				allCC = 0;
				break;
			}
		}
		if (allCC) {
			untouched++;
			continue;
		}
		int found = -1;
		for (k = 0; k < bytes / RUN; ++k) {
			if (memcmp(g_ref + k * RUN, p, RUN) == 0) {
				found = k;
				break;
			}
		}
		if (found < 0) {
			missing++;
			continue;
		}
		int dist = (run * RUN) ^ (found * RUN);
		for (k = 0; k < numDists; ++k) {
			if (dists[k] == dist) {
				counts[k]++;
				break;
			}
		}
		if (k == numDists && numDists < 16) {
			dists[numDists] = dist;
			counts[numDists] = 1;
			numDists++;
		}
	}
	printf("    %s:", what);
	for (k = 0; k < numDists; ++k) {
		printf(" ^%04x x%d", dists[k], counts[k]);
	}
	if (untouched) {
		printf(" untouched x%d", untouched);
	}
	if (missing) {
		printf(" not in the reference x%d", missing);
	}
	printf("\n");
}

static u8 *vramAt(u32 mirror) {
	return (u8 *)((u32)sceGeEdramGetAddr() + mirror + VRAM_OFFSET);
}

static void clearDest(int bytes) {
	// Through the linear view, so the whole range is cleared whatever the mapping.
	memset((u8 *)((u32)vramAt(0) | 0x40000000), 0xCC, SCAN_BYTES);
	sceKernelDcacheWritebackInvalidateAll();
}

// The CPU goes through the mirrors 16 bits at a time here. Any access size gets the same mapping
// (gpu/ge/edramswizzle uses bytes), but 16-bit ones are what PPSSPP models: games access depth no
// other way.
static void copy16(void *dst, const void *src, int bytes) {
	volatile u16 *d = (volatile u16 *)dst;
	const volatile u16 *s = (const volatile u16 *)src;
	int i;
	for (i = 0; i < bytes / 2; ++i) {
		d[i] = s[i];
	}
}

static u8 *g_readback;

static void reportDest(u32 mirror, int bytes) {
	sceKernelDcacheWritebackInvalidateAll();
	reportRuns("read linearly", (const u8 *)((u32)vramAt(0) | 0x40000000), SCAN_BYTES, bytes);
	if (mirror != 0) {
		copy16(g_readback, (const u8 *)((u32)vramAt(mirror) | 0x40000000), bytes);
		reportRuns("read through the mirror", g_readback, bytes, bytes);
	}
}

static void testMirror(u32 mirror, int bytes) {
	u8 *dest = vramAt(mirror);
	int result;

	printf("  Mirror %08x:\n", (unsigned int)mirror);

	clearDest(bytes);
	result = sceMpegBaseCscAvc(dest, NULL, STRIDE, &g_csc);
	printf("   sceMpegBaseCscAvc: %08x\n", result);
	reportDest(mirror, bytes);

	clearDest(bytes);
	copy16((u8 *)((u32)dest | 0x40000000), g_ref, bytes);
	printf("   CPU copy:\n");
	reportDest(mirror, bytes);

	clearDest(bytes);
	result = sceDmacMemcpy(dest, g_ref, bytes);
	printf("   sceDmacMemcpy: %08x\n", result);
	reportDest(mirror, bytes);
}

static void testMode(int pixelMode, int bpp) {
	printf("Pixel mode %d:\n", pixelMode);
	sceMpegBaseCscSetPixelMode(pixelMode);
	const int bytes = STRIDE * FRAME * bpp;

	memset(g_ref, 0xCC, MAX_BYTES);
	sceKernelDcacheWritebackInvalidateAll();
	int result = sceMpegBaseCscAvc(g_ref, NULL, STRIDE, &g_csc);
	sceKernelDcacheWritebackInvalidateAll();
	printf("  Reference: %08x\n", result);

	// Every run must be told apart from the others.
	int a, b, dupes = 0;
	for (a = 0; a < bytes / RUN; ++a) {
		for (b = a + 1; b < bytes / RUN; ++b) {
			if (memcmp(g_ref + a * RUN, g_ref + b * RUN, RUN) == 0) {
				dupes++;
			}
		}
	}
	if (dupes) {
		printf("  Reference has %d repeated runs\n", dupes);
	}

	testMirror(0x00000000, bytes);
	testMirror(0x00200000, bytes);
	testMirror(0x00400000, bytes);
	testMirror(0x00600000, bytes);
}

int main(int argc, char *argv[]) {
	if (loadVideoModules() < 0) {
		return 1;
	}
	g_ref = (u8 *)memalign(64, MAX_BYTES);
	g_readback = (u8 *)memalign(64, MAX_BYTES);

	sceMpegInit();
	int ringbufSize = sceMpegRingbufferQueryMemSize(64);
	int bufSize = sceMpegQueryMemSize(0);
	g_ringbufferData = malloc(ringbufSize);
	g_mpegData = malloc(bufSize);
	int result = sceMpegRingbufferConstruct((SceMpegRingbuffer *)&g_ringbuffer, 64, g_ringbufferData, ringbufSize, NULL, NULL);
	if (result == 0) {
		result = sceMpegCreate(&g_mpeg, g_mpegData, bufSize, (SceMpegRingbuffer *)&g_ringbuffer, 512, 0, 0);
	}
	printf("setup %08x\n", result);
	sceMpegBaseCscInit(STRIDE);

	// sceGeEdramSetAddrTranslation returns the previous value: show it, and put it back.
	int translation = sceGeEdramSetAddrTranslation(0x400);
	sceGeEdramSetAddrTranslation(translation);
	printf("Translation %04x\n", translation);

	makeFrame();
	testMode(0, 4);
	testMode(1, 2);
	freeFrame();

	sceMpegBaseCscSetPixelMode(0);
	sceMpegDelete(&g_mpeg);
	sceMpegRingbufferDestruct((SceMpegRingbuffer *)&g_ringbuffer);
	free(g_ringbufferData);
	free(g_mpegData);
	free(g_ref);
	free(g_readback);
	unloadVideoModules();
	return 0;
}
