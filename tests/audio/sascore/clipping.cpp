#include <common.h>
#include <psputility.h>
#include <psputils.h>
#include "sascore.h"

// What happens when the voices add up to more than 16 bits: where the sum is clamped, and to what.
// Each voice plays a constant, so one output sample shows the whole sum.

static const int GRAIN = 256;
static const int SAMPLE_POS = 100;

__attribute__((aligned(64))) SasCore sasCore;
__attribute__((aligned(64))) short pcm[6][GRAIN];
__attribute__((aligned(64))) short samples[GRAIN * 4];

enum { POS_HALF, NEG_HALF, POS_FULL, NEG_FULL, POS_ONE, NEG_ONE };
static const int values[6] = { 0x4000, -0x4000, 0x7FFF, -0x8000, 1, -1 };

static void startVoices(int first, int count, int value, int vol, int fxVol) {
	for (int v = first; v < first + count; ++v) {
		__sceSasSetVoicePCM(&sasCore, v, pcm[value], GRAIN, 0);
		__sceSasSetPitch(&sasCore, v, PSP_SAS_PITCH_BASE);
		__sceSasSetVolume(&sasCore, v, vol, vol / 2, fxVol, fxVol / 2);
		__sceSasSetADSRmode(&sasCore, v, 15, PSP_SAS_ADSR_CURVE_MODE_LINEAR_INCREASE, PSP_SAS_ADSR_CURVE_MODE_DIRECT, PSP_SAS_ADSR_CURVE_MODE_DIRECT, PSP_SAS_ADSR_CURVE_MODE_DIRECT);
		__sceSasSetADSR(&sasCore, v, 15, 0x40000000, 0x40000000, 0x40000000, 0x40000000);
		__sceSasSetSL(&sasCore, v, 0x40000000);
		__sceSasSetKeyOn(&sasCore, v);
	}
}

static void reset(int outputMode) {
	__sceSasInit(&sasCore, GRAIN, 32, outputMode, 44100);
}

// The first grain has the key on delay and the attack in it, so print from the second.
static void printMixed(const char *title) {
	__sceSasCore(&sasCore, samples);
	__sceSasCore(&sasCore, samples);
	printf("  %s: %d %d\n", title, samples[SAMPLE_POS * 2], samples[SAMPLE_POS * 2 + 1]);
}

static void testCounts(int value, int vol) {
	static const int counts[] = { 1, 2, 3, 4, 5, 8, 16, 32 };
	printf("Voices at %d, volume %04x:\n", values[value], vol);
	for (size_t i = 0; i < ARRAY_SIZE(counts); ++i) {
		char temp[64];
		snprintf(temp, sizeof(temp), "%d", counts[i]);
		reset(PSP_SAS_OUTPUTMODE_STEREO);
		startVoices(0, counts[i], value, vol, 0);
		printMixed(temp);
	}
}

// If each voice was clamped as it's added, the order would matter.
static void testOrder(const char *title, int count1, int value1, int count2, int value2) {
	reset(PSP_SAS_OUTPUTMODE_STEREO);
	startVoices(0, count1, value1, 0x1000, 0);
	startVoices(count1, count2, value2, 0x1000, 0);
	printMixed(title);
}

static void testRaw(const char *title, int count, int value) {
	reset(PSP_SAS_OUTPUTMODE_MULTICHANNEL);
	startVoices(0, count, value, 0x1000, 0x1000);
	__sceSasCore(&sasCore, samples);
	__sceSasCore(&sasCore, samples);
	printf("  %s: dry %d %d send %d %d\n", title, samples[SAMPLE_POS], samples[GRAIN + SAMPLE_POS], samples[GRAIN * 2 + SAMPLE_POS], samples[GRAIN * 3 + SAMPLE_POS]);
}

// Two voices of 1 (or -1) whose volumes add up to 0x1000. The sum only comes out as 1 if no bits
// were lost when each voice was multiplied by its volume, so this shows how many are kept.
static void testPrecision(int value, int vol1, int vol2) {
	reset(PSP_SAS_OUTPUTMODE_MULTICHANNEL);
	startVoices(0, 1, value, vol1, vol1);
	startVoices(1, 1, value, vol2, vol2);
	__sceSasCore(&sasCore, samples);
	__sceSasCore(&sasCore, samples);
	printf("  %d at %04x and %04x: dry %d send %d\n", values[value], vol1, vol2, samples[SAMPLE_POS], samples[GRAIN * 2 + SAMPLE_POS]);
}

// With no effect selected, the send goes straight to the output. Whether the two are clamped before they're added.
static void testWet(const char *title, int count, int value, int vol, int count2, int value2, int fxVol2, int evol = 0x1000) {
	reset(PSP_SAS_OUTPUTMODE_STEREO);
	__sceSasRevType(&sasCore, PSP_SAS_EFFECT_TYPE_OFF);
	__sceSasRevEVOL(&sasCore, evol, evol);
	__sceSasRevVON(&sasCore, 1, 1);
	startVoices(0, count, value, vol, 0);
	startVoices(count, count2, value2, 0, fxVol2);
	printMixed(title);
}

extern "C" int main(int argc, char *argv[]) {
	sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
	sceUtilityLoadModule(PSP_MODULE_AV_SASCORE);

	for (int v = 0; v < 6; ++v) {
		for (int i = 0; i < GRAIN; ++i) {
			pcm[v][i] = values[v];
		}
	}
	sceKernelDcacheWritebackInvalidateAll();

	testCounts(POS_HALF, 0x1000);
	testCounts(NEG_HALF, 0x1000);
	testCounts(POS_FULL, 0x1000);
	testCounts(NEG_FULL, 0x1000);
	testCounts(POS_FULL, 0x0600);

	printf("Order:\n");
	testOrder("4 positive, 4 negative", 4, POS_HALF, 4, NEG_HALF);
	testOrder("4 negative, 4 positive", 4, NEG_HALF, 4, POS_HALF);
	testOrder("4 positive, 3 negative", 4, POS_HALF, 3, NEG_HALF);
	testOrder("3 negative, 4 positive", 3, NEG_HALF, 4, POS_HALF);
	testOrder("16 full positive, 16 full negative", 16, POS_FULL, 16, NEG_FULL);

	printf("Raw output:\n");
	testRaw("1", 1, POS_HALF);
	testRaw("4", 4, POS_HALF);
	testRaw("4 negative", 4, NEG_HALF);

	static const int offsets[] = { 0x400, 0x100, 0x40, 0x20, 0x10, 8, 4, 2, 1 };
	printf("Precision:\n");
	for (size_t i = 0; i < ARRAY_SIZE(offsets); ++i) {
		testPrecision(POS_ONE, 0x800 - offsets[i], 0x800 + offsets[i]);
		testPrecision(NEG_ONE, 0x800 - offsets[i], 0x800 + offsets[i]);
	}

	printf("Dry and wet:\n");
	testWet("1 dry, 1 wet", 1, POS_HALF, 0x1000, 1, POS_HALF, 0x1000);
	testWet("3 dry, 1 negative wet", 3, POS_HALF, 0x1000, 1, NEG_HALF, 0x1000);
	testWet("1 negative dry, 3 wet", 1, NEG_HALF, 0x1000, 3, POS_HALF, 0x1000);
	testWet("1 negative dry, 3 wet at half volume", 1, NEG_HALF, 0x1000, 3, POS_HALF, 0x1000, 0x800);
	testWet("3 wet at half volume", 0, POS_HALF, 0x1000, 3, POS_HALF, 0x1000, 0x800);
	testWet("2 negative dry, 32 - 2 wet", 2, NEG_FULL, 0x1000, 30, POS_FULL, 0x1000);

	return 0;
}
