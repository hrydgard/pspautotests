// Font selection: sceFontFindOptimumFont and sceFontFindFont over every style field, alone and
// combined, against the 18 fonts the registry lists (jpn0, ltn0-ltn15, kr0).
// Loads a disc's libfont.prx from this directory if there is one (needed on a PSP).
#include <common.h>
#include <pspmodulemgr.h>
#include <malloc.h>
#include <math.h>
extern "C" {
#include "libfont.h"
}

static FontLibraryHandle fontLib;

static void *allocQuiet(void *arg, u32 size) {
	return malloc(size);
}

static void freeQuiet(void *arg, void *p) {
	free(p);
}

// host0:/libfont.prx if it's there (a disc's copy), otherwise the firmware's own. On PPSSPP, with
// neither and no --disable-hle, our HLE answers.
static bool loadFontModule() {
	static const char *const paths[] = { "libfont.prx", "flash0:/vsh/module/libfont_hv.prx" };
	for (size_t i = 0; i < ARRAY_SIZE(paths); ++i) {
		SceUID mod = sceKernelLoadModule(paths[i], 0, NULL);
		if (mod <= 0) {
			continue;
		}
		int status = -1;
		int result = sceKernelStartModule(mod, 0, NULL, &status, NULL);
		if (result != mod || status != 0) {
			printf("TEST ERROR: %s startup failed (%08x, %08x)\n", paths[i], result, status);
			return false;
		}
		return true;
	}
	if (RUNNING_ON_EMULATOR) {
		return true;
	}
	printf("TEST ERROR: Unable to load libfont\n");
	return false;
}

static void testBoth(const char *title, const FontStyle &style) {
	FontStyle copy = style;
	uint error1 = 0x1234;
	int optimum = sceFontFindOptimumFont(fontLib, &copy, &error1);
	uint error2 = 0x1234;
	int find = sceFontFindFont(fontLib, &copy, &error2);

	printf("%-40s optimum=%d", title, optimum);
	if (error1 != 0) {
		printf(" (%08x)", error1);
	}
	printf(" find=%d", find);
	if (error2 != 0) {
		printf(" (%08x)", error2);
	}
	printf("\n");
}

static void resetStyle(FontStyle &style) {
	memset(&style, 0, sizeof(style));
}

static void testEnumFields() {
	printf("Family/style/language:\n");
	static const u16 families[] = { 0, 1, 2, 3 };
	static const u16 styles[] = { 0, 1, 2, 3, 5, 6, 7, 103, 104 };
	static const u16 languages[] = { 0, 1, 2, 3, 4 };
	FontStyle style;
	for (size_t f = 0; f < ARRAY_SIZE(families); ++f) {
		for (size_t s = 0; s < ARRAY_SIZE(styles); ++s) {
			for (size_t l = 0; l < ARRAY_SIZE(languages); ++l) {
				resetStyle(style);
				style.fontFamily = families[f];
				style.fontStyle = styles[s];
				style.fontLanguage = languages[l];
				char title[64];
				snprintf(title, sizeof(title), "  fam=%d style=%d lang=%d", families[f], styles[s], languages[l]);
				testBoth(title, style);
			}
		}
	}
}

static void testOtherFields() {
	printf("Other fields:\n");
	FontStyle style;
	static const u16 values[] = { 1, 2, 3, 0xFFFF };
	for (size_t i = 0; i < ARRAY_SIZE(values); ++i) {
		char title[64];
		resetStyle(style);
		style.fontStyleSub = values[i];
		snprintf(title, sizeof(title), "  styleSub=%d", values[i]);
		testBoth(title, style);
		resetStyle(style);
		style.fontRegion = values[i];
		snprintf(title, sizeof(title), "  region=%d", values[i]);
		testBoth(title, style);
		resetStyle(style);
		style.fontCountry = values[i];
		snprintf(title, sizeof(title), "  country=%d", values[i]);
		testBoth(title, style);
		resetStyle(style);
		style.fontCountry = values[i];
		style.fontLanguage = 2;
		snprintf(title, sizeof(title), "  country=%d lang=2", values[i]);
		testBoth(title, style);
	}

	static const float weights[] = { -1.0f, 0.5f, 1.0f, 5.0f };
	for (size_t i = 0; i < ARRAY_SIZE(weights); ++i) {
		char title[64];
		resetStyle(style);
		style.fontWeight = weights[i];
		snprintf(title, sizeof(title), "  weight=%f", weights[i]);
		testBoth(title, style);
	}

	resetStyle(style);
	style.fontAttributes = 1;
	testBoth("  attributes=1", style);
	resetStyle(style);
	style.fontExpire = 1;
	testBoth("  expire=1", style);
	resetStyle(style);
	style.fontAttributes = 1;
	style.fontFamily = 2;
	testBoth("  attributes=1 fam=2", style);
}

static void testNames() {
	printf("Names:\n");
	static const char *const names[] = {
		"FTT-NewRodin Pro DB", "FTT-NewRodin Pro Latin", "FTT-Matisse Pro Latin", "AsiaNHH(512Johab)",
		"FTT-NewRodin Pro", "ftt-matisse pro latin", "FTT-Matisse Pro Latin ", "Nonexistent",
	};
	static const char *const files[] = {
		"jpn0.pgf", "ltn0.pgf", "ltn5.pgf", "ltn15.pgf", "kr0.pgf", "LTN5.PGF", "ltn5", "ltn5.pgf ", "flash0:/font/ltn5.pgf", "zh_gb.pgf",
	};
	FontStyle style;
	for (size_t i = 0; i < ARRAY_SIZE(names); ++i) {
		resetStyle(style);
		strcpy(style.fontName, names[i]);
		char title[96];
		snprintf(title, sizeof(title), "  name='%s'", names[i]);
		testBoth(title, style);
	}
	for (size_t i = 0; i < ARRAY_SIZE(files); ++i) {
		resetStyle(style);
		strcpy(style.fontFileName, files[i]);
		char title[96];
		snprintf(title, sizeof(title), "  file='%s'", files[i]);
		testBoth(title, style);
	}

	resetStyle(style);
	strcpy(style.fontName, "FTT-Matisse Pro Latin");
	style.fontStyle = 5;
	testBoth("  Matisse + style=5", style);
	resetStyle(style);
	strcpy(style.fontName, "FTT-Matisse Pro Latin");
	style.fontFamily = 1;
	testBoth("  Matisse + fam=1", style);
	resetStyle(style);
	strcpy(style.fontFileName, "ltn5.pgf");
	style.fontStyle = 1;
	testBoth("  ltn5.pgf + style=1", style);
	resetStyle(style);
	strcpy(style.fontFileName, "ltn5.pgf");
	style.fontH = 7.0f;
	testBoth("  ltn5.pgf + H=7", style);
	resetStyle(style);
	strcpy(style.fontName, "FTT-NewRodin Pro Latin");
	style.fontH = 7.0f;
	testBoth("  NewRodin Latin + H=7", style);
	resetStyle(style);
	strcpy(style.fontName, "FTT-NewRodin Pro Latin");
	strcpy(style.fontFileName, "ltn9.pgf");
	testBoth("  NewRodin Latin + ltn9.pgf", style);
}

static void testSizes() {
	printf("Sizes with family/style/language:\n");
	static const float sizes[] = { 0.0f, 5.0f, 7.0f, 8.0f, 8.5624f, 8.5625f, 9.0f, 10.0f, 10.125f, 12.0f, 20.0f };
	static const u16 combos[][3] = {
		{ 0, 0, 0 }, { 2, 5, 2 }, { 1, 1, 2 }, { 2, 6, 0 }, { 1, 0, 1 }, { 1, 0, 3 }, { 0, 2, 0 },
	};
	FontStyle style;
	for (size_t c = 0; c < ARRAY_SIZE(combos); ++c) {
		for (size_t i = 0; i < ARRAY_SIZE(sizes); ++i) {
			char title[80];
			resetStyle(style);
			style.fontFamily = combos[c][0];
			style.fontStyle = combos[c][1];
			style.fontLanguage = combos[c][2];
			style.fontH = sizes[i];
			snprintf(title, sizeof(title), "  %d/%d/%d H=%g", combos[c][0], combos[c][1], combos[c][2], sizes[i]);
			testBoth(title, style);

			resetStyle(style);
			style.fontFamily = combos[c][0];
			style.fontStyle = combos[c][1];
			style.fontLanguage = combos[c][2];
			style.fontV = sizes[i];
			snprintf(title, sizeof(title), "  %d/%d/%d V=%g", combos[c][0], combos[c][1], combos[c][2], sizes[i]);
			testBoth(title, style);

			resetStyle(style);
			style.fontFamily = combos[c][0];
			style.fontStyle = combos[c][1];
			style.fontLanguage = combos[c][2];
			style.fontH = sizes[i];
			style.fontV = sizes[i];
			snprintf(title, sizeof(title), "  %d/%d/%d HV=%g", combos[c][0], combos[c][1], combos[c][2], sizes[i]);
			testBoth(title, style);
		}
	}

	printf("Sizes with resolutions:\n");
	static const float res[] = { 0.0f, 64.0f, 72.0f, 128.0f, 256.0f };
	for (size_t r = 0; r < ARRAY_SIZE(res); ++r) {
		for (size_t i = 0; i < ARRAY_SIZE(sizes); ++i) {
			char title[80];
			resetStyle(style);
			style.fontH = sizes[i];
			style.fontHRes = res[r];
			snprintf(title, sizeof(title), "  H=%g HRes=%g", sizes[i], res[r]);
			testBoth(title, style);

			resetStyle(style);
			style.fontV = sizes[i];
			style.fontVRes = res[r];
			snprintf(title, sizeof(title), "  V=%g VRes=%g", sizes[i], res[r]);
			testBoth(title, style);

			resetStyle(style);
			style.fontH = sizes[i];
			style.fontVRes = res[r];
			snprintf(title, sizeof(title), "  H=%g VRes=%g", sizes[i], res[r]);
			testBoth(title, style);
		}
	}

	printf("Sizes with library resolution:\n");
	static const float libRes[][2] = { { 64.0f, 64.0f }, { 256.0f, 128.0f }, { 128.0f, 256.0f }, { 72.0f, 72.0f } };
	for (size_t r = 0; r < ARRAY_SIZE(libRes); ++r) {
		sceFontSetResolution(fontLib, libRes[r][0], libRes[r][1]);
		for (size_t i = 0; i < ARRAY_SIZE(sizes); ++i) {
			char title[80];
			resetStyle(style);
			style.fontH = sizes[i];
			snprintf(title, sizeof(title), "  lib %g/%g H=%g", libRes[r][0], libRes[r][1], sizes[i]);
			testBoth(title, style);
			resetStyle(style);
			style.fontV = sizes[i];
			snprintf(title, sizeof(title), "  lib %g/%g V=%g", libRes[r][0], libRes[r][1], sizes[i]);
			testBoth(title, style);
		}
	}
	sceFontSetResolution(fontLib, 128.0f, 128.0f);

	printf("Mixed H/V:\n");
	static const float mixed[][4] = {
		// H, V, HRes, VRes
		{ 7.0f, 10.125f, 0.0f, 0.0f }, { 10.125f, 7.0f, 0.0f, 0.0f }, { 20.0f, 7.0f, 0.0f, 0.0f },
		{ 5.0f, 10.125f, 0.0f, 0.0f }, { 10.0f, 10.0f, 128.0f, 64.0f }, { 10.0f, 10.0f, 64.0f, 128.0f },
		{ 10.0f, 10.0f, 0.0f, 64.0f }, { 10.0f, 10.0f, 64.0f, 0.0f }, { 7.0f, 7.0f, 0.0f, 256.0f },
		{ 14.0f, 20.0f, 64.0f, 32.0f }, { 3.5f, 7.0f, 256.0f, 0.0f }, { 0.0f, 7.0f, 128.0f, 128.0f },
	};
	for (size_t i = 0; i < ARRAY_SIZE(mixed); ++i) {
		char title[80];
		resetStyle(style);
		style.fontH = mixed[i][0];
		style.fontV = mixed[i][1];
		style.fontHRes = mixed[i][2];
		style.fontVRes = mixed[i][3];
		snprintf(title, sizeof(title), "  H=%g V=%g HRes=%g VRes=%g", mixed[i][0], mixed[i][1], mixed[i][2], mixed[i][3]);
		testBoth(title, style);
		style.fontLanguage = 2;
		snprintf(title, sizeof(title), "  H=%g V=%g HRes=%g VRes=%g lang=2", mixed[i][0], mixed[i][1], mixed[i][2], mixed[i][3]);
		testBoth(title, style);
	}
	sceFontSetResolution(fontLib, 128.0f, 64.0f);
	resetStyle(style);
	style.fontH = 10.0f;
	style.fontV = 10.0f;
	testBoth("  lib 128/64 HV=10", style);
	resetStyle(style);
	style.fontH = 20.0f;
	style.fontV = 20.0f;
	testBoth("  lib 128/64 HV=20", style);
	sceFontSetResolution(fontLib, 128.0f, 128.0f);

	printf("Near sizes:\n");
	static const float near[] = { 10.115f, 10.116f, 10.134f, 10.136f, 6.993f, 6.994f, 7.006f, 7.008f };
	for (size_t i = 0; i < ARRAY_SIZE(near); ++i) {
		char title[80];
		resetStyle(style);
		style.fontH = near[i];
		style.fontFamily = 2;
		snprintf(title, sizeof(title), "  fam=2 H=%g", near[i]);
		testBoth(title, style);
	}

	printf("Odd sizes:\n");
	// NaN hangs the PSP.
	static const float odd[] = { -10.0f, -0.0f, INFINITY, -INFINITY, 1e-30f, 1e30f };
	for (size_t i = 0; i < ARRAY_SIZE(odd); ++i) {
		char title[80];
		resetStyle(style);
		style.fontH = odd[i];
		snprintf(title, sizeof(title), "  H=%g", odd[i]);
		testBoth(title, style);
		resetStyle(style);
		style.fontV = odd[i];
		snprintf(title, sizeof(title), "  V=%g", odd[i]);
		testBoth(title, style);
		resetStyle(style);
		style.fontH = 10.0f;
		style.fontHRes = odd[i];
		snprintf(title, sizeof(title), "  H=10 HRes=%g", odd[i]);
		testBoth(title, style);
	}
}

extern "C" int main(int argc, char *argv[]) {
	if (!loadFontModule()) {
		return 1;
	}

	FontNewLibParams libParams;
	memset(&libParams, 0, sizeof(libParams));
	libParams.allocFuncAddr = allocQuiet;
	libParams.freeFuncAddr = freeQuiet;
	libParams.numFonts = 4;

	uint error = -1;
	fontLib = sceFontNewLib(&libParams, &error);
	printf("Fonts: %d\n", sceFontGetNumFontList(fontLib, &error));

	testEnumFields();
	testOtherFields();
	testNames();
	testSizes();

	sceFontDoneLib(fontLib);
	return 0;
}
