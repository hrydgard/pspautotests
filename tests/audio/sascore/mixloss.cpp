#include <common.h>
#include <psputility.h>
#include <psputils.h>
#include "sascore.h"

// Where the hardware's mix loses quality, and PPSSPP doesn't copy it on purpose:
// __sceSasCoreWithMix clamps the voices before adding the input, and the wet signal is rounded.

static const int GRAIN = 256;
static const int SAMPLE_POS = 100;

__attribute__((aligned(64))) SasCore sasCore;
__attribute__((aligned(64))) short pcm[4][GRAIN];
__attribute__((aligned(64))) short samples[GRAIN * 4];

enum { POS_HALF, NEG_HALF, POS_FULL, NEG_FULL };
static const int values[4] = { 0x4000, -0x4000, 0x7FFF, -0x8000 };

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

static void fillInput(int value) {
	for (int i = 0; i < GRAIN * 2; ++i) {
		samples[i] = value;
	}
}

static void testInput(const char *title, int count, int value, int input, int inputVol) {
	reset(PSP_SAS_OUTPUTMODE_STEREO);
	startVoices(0, count, value, 0x1000, 0);
	__sceSasCore(&sasCore, samples);
	fillInput(input);
	__sceSasCoreWithMix(&sasCore, samples, inputVol, inputVol);
	printf("  %s: %d %d\n", title, samples[SAMPLE_POS * 2], samples[SAMPLE_POS * 2 + 1]);
}

// One wet voice and optionally one dry one, each playing a constant.
static void testWet(int wetValue, int evol, int dryValue, int dryVol) {
	for (int i = 0; i < GRAIN; ++i) {
		pcm[0][i] = wetValue;
		pcm[1][i] = dryValue;
	}
	sceKernelDcacheWritebackInvalidateAll();

	reset(PSP_SAS_OUTPUTMODE_STEREO);
	__sceSasRevType(&sasCore, PSP_SAS_EFFECT_TYPE_OFF);
	__sceSasRevEVOL(&sasCore, evol, evol);
	__sceSasRevVON(&sasCore, 1, 1);
	startVoices(0, 1, 0, 0, 0x1000);
	startVoices(1, 1, 1, dryVol, 0);
	__sceSasCore(&sasCore, samples);
	__sceSasCore(&sasCore, samples);
	printf("  wet %d at %04x, dry %d at %04x: %d\n", wetValue, evol, dryValue, dryVol, samples[SAMPLE_POS * 2]);
}

extern "C" int main(int argc, char *argv[]) {
	sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
	sceUtilityLoadModule(PSP_MODULE_AV_SASCORE);

	for (int v = 0; v < 4; ++v) {
		for (int i = 0; i < GRAIN; ++i) {
			pcm[v][i] = values[v];
		}
	}
	sceKernelDcacheWritebackInvalidateAll();

	printf("With input:\n");
	testInput("1 voice, same sign", 1, POS_HALF, 0x6000, 0x1000);
	testInput("3 voices, opposite sign", 3, POS_HALF, -0x6000, 0x1000);
	testInput("4 voices, opposite sign", 4, POS_HALF, -0x6000, 0x1000);
	testInput("3 negative voices, opposite sign", 3, NEG_HALF, 0x6000, 0x1000);

	static const int wetValues[] = { 1, 7, 8, 9, 15, 16, 100, 1000, 12345, -1, -7, -8, -9, -100, -12345 };
	printf("Wet:\n");
	for (size_t i = 0; i < ARRAY_SIZE(wetValues); ++i) {
		testWet(wetValues[i], 0x1000, 0, 0);
	}
	testWet(12345, 0x0800, 0, 0);
	testWet(12345, 0x0123, 0, 0);
	testWet(-12345, 0x0123, 0, 0);

	// 8 * 0x0100 is half of 1.
	printf("Dry and wet:\n");
	testWet(8, 0x0100, 0, 0);
	testWet(8, 0x0100, 1, 0x0800);
	testWet(8, 0x0100, 1, 0x07F0);
	testWet(100, 0x1000, 5, 0x1000);

	return 0;
}
