#include <common.h>
#include <malloc.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <pspthreadman.h>

extern "C" int sceDmacMemcpy(void *dest, const void *source, unsigned int size);

extern int HAS_DISPLAY;

// TEXMODE says there are two levels, but level 1's registers may not be set: a homebrew passed the
// number of levels to sceGuTexMode instead of the highest level, so level 1 kept what sceGuInit
// left in it (address 0, stride 0, 1x1), and that crashed the PSP (PPSSPP issue #23325).
//
// Stride 0 and a 1x1 size are harmless with a valid address. The address is what kills it: on a
// 6.61 PSP, a single 8888 draw sampling level 1 at address 0 (--level1=2) took the whole console
// down, beyond what the GE timeout below could catch, and it needed the battery out to boot again.
// So the address 0 cases only run when asked for, one per run, and aren't in the .expected.

u8 *fbp0 = 0;
u8 *dbp0 = fbp0 + 512 * 272 * sizeof(u32);

static u32 copybuf[512 * 272];
u32 *drawbuf;

unsigned int __attribute__((aligned(16))) list[262144];

static u32 __attribute__((aligned(16))) tex8888[2][16 * 16];
// DXT1, 4x4 blocks of 8 bytes. Level 0 is 16x16, level 1 8x8.
static u8 __attribute__((aligned(16))) texDXT1[2][(16 / 4) * (16 / 4) * 8];

typedef struct {
	u16 u, v;
	s16 x, y, z;
} Vertex;

// Full size, and shrunk to a quarter so that auto level selection picks a lower level.
static Vertex verticesFull[2] = {
	{ 0, 0, 0, 0, 0 },
	{ 16, 16, 16, 16, 0 },
};
static Vertex verticesSmall[2] = {
	{ 0, 0, 0, 0, 0 },
	{ 16, 16, 4, 4, 0 },
};

enum Level1 {
	LEVEL1_VALID,
	LEVEL1_UNSET,      // What sceGuInit leaves: address 0, stride 0, 1x1.
	LEVEL1_ADDR0,      // Address 0, valid stride and size.
	LEVEL1_STRIDE0,    // Valid address, stride 0.
	LEVEL1_SIZE1,      // Valid address and stride, 1x1.
};

static const char *level1Names[] = { "valid", "unset", "addr 0", "stride 0", "size 1x1" };

void displayBuffer(const char *reason, int result) {
	sceKernelDcacheWritebackInvalidateAll();
	sceDmacMemcpy(copybuf, drawbuf, sizeof(copybuf));
	sceKernelDcacheWritebackInvalidateAll();
	const u32 *buf = copybuf;

	checkpoint("%s: %08x, %08x %08x", reason, result, buf[0], buf[1 * 512 + 1]);

	// Reset.
	memset(copybuf, 0, sizeof(copybuf));
	sceKernelDcacheWritebackInvalidateAll();
	sceDmacMemcpy(drawbuf, copybuf, sizeof(copybuf));
	sceKernelDcacheWritebackInvalidateAll();
}

void init();

// Waits up to about 100 ms for the GE. Returns the last sceGeDrawSync(1) result, and resets the GE if it didn't finish.
int waitForGE() {
	int result = 0;
	for (int i = 0; i < 100; ++i) {
		result = sceGeDrawSync(1);
		if (result == 0) {
			return 0;
		}
		sceKernelDelayThread(1000);
	}
	PspGeBreakParam param;
	sceGeBreak(1, &param);
	init();
	return result;
}

int draw(bool dxt, bool constLevel1, Level1 level1) {
	sceGuStart(GU_DIRECT, list);

	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexSync();
	sceGuTexFlush();
	if (constLevel1) {
		// Level mode const, bias 1: always level 1.
		sceGuSendCommandi(200, GU_TEXTURE_CONST | (16 << 16));
	} else {
		sceGuSendCommandi(200, GU_TEXTURE_AUTO);
	}
	sceGuTexFilter(GU_LINEAR_MIPMAP_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);

	const void *level0 = dxt ? (const void *)texDXT1[0] : (const void *)tex8888[0];
	const void *level1Data = dxt ? (const void *)texDXT1[1] : (const void *)tex8888[1];
	sceGuTexMode(dxt ? GU_PSM_DXT1 : GU_PSM_8888, 1, 0, GU_FALSE);
	sceGuTexImage(0, 16, 16, 16, level0);
	switch (level1) {
	case LEVEL1_VALID: sceGuTexImage(1, 8, 8, 8, level1Data); break;
	case LEVEL1_UNSET: sceGuTexImage(1, 1, 1, 0, NULL); break;
	case LEVEL1_ADDR0: sceGuTexImage(1, 8, 8, 8, NULL); break;
	case LEVEL1_STRIDE0: sceGuTexImage(1, 8, 8, 0, level1Data); break;
	case LEVEL1_SIZE1: sceGuTexImage(1, 1, 1, 8, level1Data); break;
	}

	sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, NULL, constLevel1 ? verticesFull : verticesSmall);

	sceGuFinish();
	return waitForGE();
}

void testDraw(bool dxt, bool constLevel1, Level1 level1) {
	char title[128];
	snprintf(title, sizeof(title), "  %s, %s, level 1 %s", dxt ? "DXT1" : "8888", constLevel1 ? "const 1" : "auto", level1Names[level1]);
	int result = draw(dxt, constLevel1, level1);
	sceDisplayWaitVblankStart();
	displayBuffer(title, result);
	// If a later case takes the PSP down, this one's result is still on the host.
	fflush(stdout);
}

void init() {
	void *fbp0 = 0;

	drawbuf = (u32 *)sceGeEdramGetAddr();

	sceGuInit();
	sceGuStart(GU_DIRECT, list);
	sceGuDrawBuffer(GU_PSM_8888, fbp0, 512);
	sceGuDispBuffer(480, 272, fbp0, 512);
	sceGuDepthBuffer(dbp0, 512);
	sceGuOffset(2048 - (480 / 2), 2048 - (272 / 2));
	sceGuViewport(2048, 2048, 480, 272);
	sceGuDepthRange(65535, 65500);
	sceGuDepthMask(0);
	sceGuScissor(0, 0, 480, 272);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuFrontFace(GU_CW);
	sceGuShadeModel(GU_SMOOTH);
	sceGuFinish();
	sceGuSync(0, 0);

	sceDisplayWaitVblankStart();
	sceGuDisplay(1);

	memset(copybuf, 0, sizeof(copybuf));
	sceKernelDcacheWritebackInvalidateAll();
	sceDmacMemcpy(drawbuf, copybuf, sizeof(copybuf));
	sceKernelDcacheWritebackInvalidateAll();

	// To avoid text writes.
	HAS_DISPLAY = 0;
}

static void fillDXT1(u8 *dest, int blocks, u16 color) {
	for (int i = 0; i < blocks; ++i) {
		u8 *block = dest + i * 8;
		// Indices first, then the two colors. All texels use color 0, and color 0 > color 1 means 4-color mode.
		block[0] = 0;
		block[1] = 0;
		block[2] = 0;
		block[3] = 0;
		block[4] = color & 0xFF;
		block[5] = color >> 8;
		block[6] = 0;
		block[7] = 0;
	}
}

void setupTextures() {
	// Each level one color, different from the black framebuffer, so the level sampled shows.
	for (int i = 0; i < 16 * 16; ++i) {
		tex8888[0][i] = 0xFF0000FF;
		tex8888[1][i] = 0xFF00FF00;
	}
	// Red and green in 565.
	fillDXT1(texDXT1[0], 16, 0xF800);
	fillDXT1(texDXT1[1], 4, 0x07E0);
	sceKernelDcacheWritebackInvalidateAll();
}

extern "C" int main(int argc, char *argv[]) {
	init();
	setupTextures();

	sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512, GU_PSM_8888, PSP_DISPLAY_SETBUF_IMMEDIATE);
	sceDisplaySetMode(0, 480, 272);

	// A level 1 at address 0 (unset, addr 0) can take the PSP down, so those only run when asked
	// for, one draw at a time: --level1=N (the Level1 value), plus --dxt and --auto as needed.
	int onlyLevel1 = -1;
	bool onlyDXT = false;
	bool onlyAuto = false;
	for (int i = 1; i < argc; ++i) {
		if (!strncmp(argv[i], "--level1=", 9)) {
			onlyLevel1 = atoi(argv[i] + 9);
		} else if (!strcmp(argv[i], "--dxt")) {
			onlyDXT = true;
		} else if (!strcmp(argv[i], "--auto")) {
			onlyAuto = true;
		}
	}

	if (onlyLevel1 >= LEVEL1_VALID && onlyLevel1 <= LEVEL1_SIZE1) {
		checkpointNext("Single draw:");
		testDraw(onlyDXT, !onlyAuto, (Level1)onlyLevel1);
	} else {
		static const Level1 safeLevels[] = { LEVEL1_VALID, LEVEL1_STRIDE0, LEVEL1_SIZE1 };
		for (int dxt = 0; dxt < 2; ++dxt) {
			checkpointNext(dxt ? "DXT1:" : "8888:");
			for (Level1 level1 : safeLevels) {
				testDraw(dxt != 0, true, level1);
				testDraw(dxt != 0, false, level1);
			}
		}
	}

	sceGuTerm();
	return 0;
}
