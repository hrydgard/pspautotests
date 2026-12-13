// Every internal font (jpn0, ltn0-ltn15, kr0): font info, then per character the char and shadow
// info and a hash of the rendered glyph, in several pixel formats and subpixel positions.
//
// Needs the firmware's own fonts in flash0:/font, so it isn't in PPSSPP's test.py, whose memstick has
// only PPSSPP's stand-ins. Run it with --memstick pointing at a firmware dump. With a disc's
// libfont.prx in this directory and --disable-hle=1, PPSSPP runs the real library instead.
#include <common.h>
#include <pspmodulemgr.h>
#include <malloc.h>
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

// host0:/libfont.prx if it's there (a disc's copy). On PPSSPP, without one and --disable-hle, our
// HLE answers.
static bool loadFontModule() {
	SceUID mod = sceKernelLoadModule("libfont.prx", 0, NULL);
	if (mod <= 0) {
		if (RUNNING_ON_EMULATOR) {
			return true;
		}
		printf("TEST ERROR: Unable to load libfont.prx\n");
		return false;
	}
	int status = -1;
	int result = sceKernelStartModule(mod, 0, NULL, &status, NULL);
	if (result != mod || status != 0) {
		printf("TEST ERROR: libfont.prx startup failed (%08x, %08x)\n", result, status);
		return false;
	}
	return true;
}

static unsigned int hashBytes(const u8 *p, int len) {
	unsigned int h = 2166136261U;
	for (int i = 0; i < len; ++i) {
		h = (h ^ p[i]) * 16777619U;
	}
	return h;
}

static u8 buffer[96 * 96 * 4];

// Draws into a cleared 64x64 (or so) buffer and returns its hash.
static unsigned int drawHash(FontHandle font, u16 c, int format, int x, int y, bool shadow) {
	static const int bpp4[] = { 4, 4, 8, 24, 32 };
	GlyphImage image;
	memset(&image, 0, sizeof(image));
	image.pixelFormat = format;
	image.positionX_F26_6 = x;
	image.positionY_F26_6 = y;
	image.bufferWidth = 64;
	image.bufferHeight = 64;
	image.bytesPerLine = (64 * bpp4[format]) / 8;
	image.buffer = buffer;
	memset(buffer, 0, sizeof(buffer));
	int result = shadow ? sceFontGetShadowGlyphImage(font, c, &image) : sceFontGetCharGlyphImage(font, c, &image);
	if (result != 0) {
		return result;
	}
	return hashBytes(buffer, image.bytesPerLine * 64);
}

static void printCharInfo(const char *prefix, const FontCharInfo &info) {
	printf("%s %dx%d @%d,%d m=%dx%d a=%d d=%d bh=%d,%d bv=%d,%d adv=%d,%d sf=%04x sid=%d\n", prefix,
		(int)info.bitmapWidth, (int)info.bitmapHeight, (int)info.bitmapLeft, (int)info.bitmapTop, (int)info.sfp26Width, (int)info.sfp26Height,
		info.sfp26Ascender, info.sfp26Descender, info.sfp26BearingHX, info.sfp26BearingHY, info.sfp26BearingVX,
		info.sfp26BearingVY, info.sfp26AdvanceH, info.sfp26AdvanceV, info.shadowFlags & 0xFFFF, info.shadowId);
}

static void printFontInfo(FontHandle font) {
	FontInfo info;
	memset(&info, 0xCC, sizeof(info));
	int result = sceFontGetFontInfo(font, &info);
	printf("  info %08x: max %dx%d bpp=%d charmap=%d shadowmap=%d\n", result, info.maxGlyphWidth, info.maxGlyphHeight,
		info.BPP, (int)info.charMapLength, (int)info.shadowMapLength);
	printf("    I: w=%d h=%d a=%d d=%d lx=%d by=%d cx=%d ty=%d ax=%d ay=%d\n", (int)info.maxGlyphWidthI, (int)info.maxGlyphHeightI,
		(int)info.maxGlyphAscenderI, (int)info.maxGlyphDescenderI, (int)info.maxGlyphLeftXI, (int)info.maxGlyphBaseYI,
		(int)info.minGlyphCenterXI, (int)info.maxGlyphTopYI, (int)info.maxGlyphAdvanceXI, (int)info.maxGlyphAdvanceYI);
	// As 1/64ths, so float formatting doesn't get in the way.
	printf("    F*64: w=%d h=%d a=%d d=%d lx=%d by=%d cx=%d ty=%d ax=%d ay=%d\n", (int)(info.maxGlyphWidthF * 64.0f),
		(int)(info.maxGlyphHeightF * 64.0f), (int)(info.maxGlyphAscenderF * 64.0f), (int)(info.maxGlyphDescenderF * 64.0f),
		(int)(info.maxGlyphLeftXF * 64.0f), (int)(info.maxGlyphBaseYF * 64.0f), (int)(info.minGlyphCenterXF * 64.0f),
		(int)(info.maxGlyphTopYF * 64.0f), (int)(info.maxGlyphAdvanceXF * 64.0f), (int)(info.maxGlyphAdvanceYF * 64.0f));
	const FontStyle &s = info.fontStyle;
	printf("    style: H*64=%d V*64=%d res*64=%d,%d fam=%d style=%d sub=%d lang=%d region=%d country=%d '%s' '%s' attr=%d expire=%d\n",
		(int)(s.fontH * 64.0f), (int)(s.fontV * 64.0f), (int)(s.fontHRes * 64.0f), (int)(s.fontVRes * 64.0f), s.fontFamily,
		s.fontStyle, s.fontStyleSub, s.fontLanguage, s.fontRegion, s.fontCountry, s.fontName, s.fontFileName,
		(int)s.fontAttributes, (int)s.fontExpire);
}

static void testChar(FontHandle font, u16 c) {
	char prefix[32];
	FontCharInfo info;
	memset(&info, 0, sizeof(info));
	int result = sceFontGetCharInfo(font, c, &info);
	snprintf(prefix, sizeof(prefix), "  %04x:", c);
	if (result != 0) {
		printf("%s charinfo failed %08x\n", prefix, result);
		return;
	}
	printCharInfo(prefix, info);

	printf("        img 4=%08x 4r=%08x 8=%08x 24=%08x 32=%08x sub=%08x,%08x,%08x\n",
		drawHash(font, c, 0, 0, 0, false), drawHash(font, c, 1, 0, 0, false), drawHash(font, c, 2, 0, 0, false),
		drawHash(font, c, 3, 0, 0, false), drawHash(font, c, 4, 0, 0, false),
		drawHash(font, c, 2, 8 * 64 + 17, 20 * 64 + 40, false), drawHash(font, c, 2, 32, 32, false),
		drawHash(font, c, 2, 63, 1, false));

	FontCharInfo shadow;
	memset(&shadow, 0, sizeof(shadow));
	result = sceFontGetShadowInfo(font, c, &shadow);
	if (result != 0) {
		printf("        shadow failed %08x\n", result);
		return;
	}
	printCharInfo("        shadow", shadow);
	printf("        shadow img 8=%08x 4=%08x sub=%08x\n", drawHash(font, c, 2, 0, 0, true), drawHash(font, c, 0, 0, 0, true),
		drawHash(font, c, 2, 8 * 64 + 17, 20 * 64 + 40, true));
}

static const u16 latinChars[] = {
	0x0020, 0x0021, 0x0030, 0x0041, 0x0057, 0x0061, 0x0067, 0x006A, 0x0071, 0x0079, 0x007E,
	0x00A9, 0x00C5, 0x00E9, 0x00FF, 0x0152, 0x2026, 0x20AC,
	// Not in the Latin fonts.
	0x3042, 0xAC00, 0x0000, 0xFFFF,
};
static const u16 jpnChars[] = {
	0x0020, 0x0041, 0x0067, 0x3000, 0x3042, 0x3093, 0x30A2, 0x30F3, 0x4E00, 0x65E5, 0x6F22, 0x9F8D,
	0xFF01, 0xFF21, 0x2605, 0x00E9, 0xAC00, 0x0000, 0xFFFF,
};
static const u16 korChars[] = {
	0x0020, 0x0041, 0x0067, 0x1100, 0x3131, 0xAC00, 0xAC01, 0xB098, 0xD55C, 0xD7A3, 0x4E00, 0x3042, 0x0000, 0xFFFF,
};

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
	int count = sceFontGetNumFontList(fontLib, &error);
	printf("Fonts: %d\n", count);

	for (int i = 0; i < count; ++i) {
		FontHandle font = sceFontOpen(fontLib, i, 0, &error);
		if (error != 0) {
			printf("Font %d: open failed %08x\n", i, error);
			continue;
		}
		printf("Font %d:\n", i);
		printFontInfo(font);

		const u16 *chars = latinChars;
		size_t n = ARRAY_SIZE(latinChars);
		if (i == 0) {
			chars = jpnChars;
			n = ARRAY_SIZE(jpnChars);
		} else if (i == 17) {
			chars = korChars;
			n = ARRAY_SIZE(korChars);
		}
		for (size_t c = 0; c < n; ++c) {
			testChar(font, chars[c]);
		}
		sceFontClose(font);
	}

	sceFontDoneLib(fontLib);
	return 0;
}
