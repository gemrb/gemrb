// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "PLTImporter.h"

#include "RGBAColor.h"

#include "Interface.h"

#include "Video/Video.h"

using namespace GemRB;

PLTImporter::~PLTImporter(void)
{
	free(pixels);
}

bool PLTImporter::Import(DataStream* str)
{
	char Signature[8];
	unsigned short unknown[4];

	str->Read(Signature, 8);
	if (strncmp(Signature, "PLT V1  ", 8) != 0) {
		return false;
	}

	str->Read(unknown, 8);
	str->ReadDword(Width);
	str->ReadDword(Height);

	pixels = malloc(Width * Height * 2);
	str->Read(pixels, Width * Height * 2);
	return true;
}

Holder<Sprite2D> PLTImporter::GetSprite2D(unsigned int type, ieDword paletteIndex[8])
{
	static int pperm[8] = { 3, 6, 0, 5, 4, 1, 2, 7 };
	ColorPal<256> Palettes[8];
	for (int i = 0; i < 8; i++) {
		Palettes[i] = core->GetPalette256(paletteIndex[pperm[i]] >> (8 * type));
	}
	constexpr unsigned char shadow = 7;
	Palettes[shadow].fill(Color(0, 0, 0, 255));
	const unsigned char shadowAlpha = core->GetDictionary().Get("Translucent Shadows", 0) ? 128 : 255;

	unsigned char* p = (unsigned char*) malloc(Width * Height * 4);
	unsigned char* dest = p;
	const unsigned char* src = nullptr;
	for (int y = Height - 1; y >= 0; y--) {
		src = (unsigned char*) pixels + (y * Width * 2);
		for (unsigned int x = 0; x < Width; x++) {
			unsigned char intensity = *src++;
			unsigned char palindex = *src++;
			*dest++ = Palettes[palindex][intensity].b;
			*dest++ = Palettes[palindex][intensity].g;
			*dest++ = Palettes[palindex][intensity].r;
			if (intensity == 0xff)
				*dest++ = 0x00;
			else if (palindex == shadow)
				*dest++ = shadowAlpha;
			else
				*dest++ = 0xff;
		}
	}
	constexpr uint32_t red_mask = 0x00ff0000;
	constexpr uint32_t green_mask = 0x0000ff00;
	constexpr uint32_t blue_mask = 0x000000ff;
	constexpr uint32_t alpha_mask = 0xff000000;
	PixelFormat fmt(4, red_mask, green_mask, blue_mask, alpha_mask);

	Holder<Sprite2D> spr = VideoDriver->CreateSprite(Region(0, 0, Width, Height), p, fmt);
	spr->Frame.x = 0;
	spr->Frame.y = 0;
	return spr;
}

#include "plugindef.h"

GEMRB_PLUGIN(0x8D0C64F, "PLT File Importer")
PLUGIN_IE_RESOURCE(PLTImporter, "plt", (ieWord) IE_PLT_CLASS_ID)
END_PLUGIN()
