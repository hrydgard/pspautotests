// What __sceSasInit leaves of the voice settings made before it. Each voice that plays after the
// init sets only what the case says, so the rest has to come from the init.
#include <common.h>
#include <psputility.h>
#include <psputils.h>
#include "sascore.h"

static const int GRAIN = 64;

__attribute__((aligned(64))) static SasCore first;
__attribute__((aligned(64))) static SasCore second;
__attribute__((aligned(64))) static short out[GRAIN * 4];
__attribute__((aligned(64))) static short pcm[1024];

static void setADSR(SasCore *core) {
	__sceSasSetADSR(core, 0, 15, 0x40000000, 0, 0, 0x40000000);
}

// Plays a voice with every setting changed. It ends, or stays keyed on and paused.
static void changeVoice(SasCore *core, bool pause) {
	__sceSasInit(core, GRAIN, PSP_SAS_VOICES_MAX, PSP_SAS_OUTPUTMODE_MULTICHANNEL, 44100);
	__sceSasSetVoicePCM(core, 0, pcm, ARRAY_SIZE(pcm), 0);
	__sceSasSetPitch(core, 0, 0x800);
	__sceSasSetVolume(core, 0, 0x400, 0x500, 0x600, 0x700);
	setADSR(core);
	__sceSasSetKeyOn(core, 0);
	__sceSasCore(core, out);
	if (pause) {
		__sceSasSetPause(core, 1, 1);
	} else {
		__sceSasSetKeyOff(core, 0);
		__sceSasCore(core, out);
	}
}

static void initAndPlay(const char *title, SasCore *core, bool adsr) {
	printf("%s:\n", title);
	printf("  init: %08x\n", __sceSasInit(core, GRAIN, PSP_SAS_VOICES_MAX, PSP_SAS_OUTPUTMODE_MULTICHANNEL, 44100));
	printf("  paused: %08x, ended: %08x\n", __sceSasGetPauseFlag(core), __sceSasGetEndFlag(core));
	__sceSasSetVoicePCM(core, 0, pcm, ARRAY_SIZE(pcm), 0);
	if (adsr) {
		setADSR(core);
	}
	printf("  key on: %08x\n", __sceSasSetKeyOn(core, 0));
	__sceSasCore(core, out);
	__sceSasCore(core, out);
	for (int i = 0; i < GRAIN; i += 16) {
		printf("  [%02x] %04x %04x %04x %04x\n", i, (u16)out[i], (u16)out[GRAIN + i], (u16)out[GRAIN * 2 + i], (u16)out[GRAIN * 3 + i]);
	}
	printf("  height: %08x\n", __sceSasGetEnvelopeHeight(core, 0));
}

extern "C" int main(int argc, char *argv[]) {
	sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
	sceUtilityLoadModule(PSP_MODULE_AV_SASCORE);

	for (int i = 0; i < (int)ARRAY_SIZE(pcm); ++i) {
		pcm[i] = (short)(i * 16);
	}
	sceKernelDcacheWritebackAll();

	changeVoice(&first, false);
	initAndPlay("Another core, after the voice ended", &second, true);
	changeVoice(&first, false);
	initAndPlay("Same core, after the voice ended", &first, true);
	changeVoice(&first, true);
	initAndPlay("Same core, with the voice paused", &first, true);
	changeVoice(&first, false);
	initAndPlay("Same core, no ADSR set", &first, false);
	return 0;
}
