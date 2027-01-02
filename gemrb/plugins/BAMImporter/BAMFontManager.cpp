// SPDX-FileCopyrightText: 2011 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "BAMFontManager.h"

#include "BAMImporter.h"
#include "Interface.h"
#include "Sprite2D.h"

#include <algorithm>
#include <cstring>

using namespace GemRB;

BAMFontManager::~BAMFontManager(void)
{
	delete bamImp;
}

BAMFontManager::BAMFontManager(void)
{
	bamImp = new BAMImporter();
}

bool BAMFontManager::Import(DataStream* stream)
{
	resRef = stream->filename;
	// compare only first 6 chars so we can match states2 or others
	if (resRef.BeginsWith("STATES")) {
		isStateFont = true;
	}

	str = nullptr; // hand ownership over to bamImp
	return bamImp->Open(stream);
}

enum class GlyphMapping {
	Indexed,
	Numeric,
	Windows1250
};

static GlyphMapping GetGlyphMapping(const AnimationFactory& af, bool stateFont)
{
	if (af.GetCycleCount() <= 1) return GlyphMapping::Numeric;
	if (stateFont) return GlyphMapping::Indexed;

	const char* encoding = core->TLKEncoding.encoding.c_str();
	if (stricmp(encoding, "CP1250") == 0 || stricmp(encoding, "WINDOWS-1250") == 0) {
		return GlyphMapping::Windows1250;
	}
	return GlyphMapping::Indexed;
}

static ieWord GlyphCharacter(GlyphMapping mapping, ieWord cycle, ieWord frame)
{
	if (mapping == GlyphMapping::Numeric) return frame + '0';
	const ieWord chr = ((frame << 8) | (cycle & 0x00ff)) + 1;
	if (mapping != GlyphMapping::Windows1250 || chr < 0x80) return chr;

	// Skip the five undefined bytes in Windows-1250.
	const char byte = static_cast<char>(chr);
	if (std::strchr("\x81\x83\x88\x90\x98", byte)) return 0;
	const String decoded = StringFromTLK(StringView(&byte, 1));
	return decoded.empty() ? 0 : decoded.front();
}

static void AddGlyphs(const AnimationFactory& af, Font& font, GlyphMapping mapping)
{
	// A single-byte font uses only frame zero of cycles 0 through 254.
	const bool singleByte = mapping == GlyphMapping::Windows1250;
	const auto cycles = singleByte ? std::min<ieWord>(af.GetCycleCount(), 255) : af.GetCycleCount();
	std::map<const Sprite2D*, ieWord> glyphs;
	for (ieWord cycle = 0; cycle < cycles; ++cycle) {
		const auto frames = singleByte ? std::min<ieWord>(af.GetCycleSize(cycle), 1) : af.GetCycleSize(cycle);
		for (ieWord frame = 0; frame < frames; ++frame) {
			const auto chr = GlyphCharacter(mapping, cycle, frame);
			if (singleByte && !chr) continue;
			auto sprite = af.GetFrame(frame, cycle);
			assert(sprite);

			// Different cycles can share the same glyph.
			const auto entry = glyphs.emplace(sprite.get(), chr);
			if (entry.second) {
				font.CreateGlyphForCharSprite(chr, sprite);
			} else {
				font.CreateAliasForChar(entry.first->second, chr);
			}
		}
	}
}

Holder<Font> BAMFontManager::GetFont(unsigned short /*ptSize*/, FontStyle /*style*/, bool background)
{
	auto af = bamImp->GetAnimationFactory(resRef, false); // released by BAMFont
	if (!af || !af->GetFrame(0)) return nullptr;

	const auto mapping = GetGlyphMapping(*af, isStateFont);

	if (isStateFont) {
		// Hack to work around original data where the "top row icons" have inverted x and y positions (ie level up icon)
		// isStateFont is set in Open() and simply compares the first 6 characters of the file with "STATES"
		// since state icons should all be the same size/position we can just take the position of the first one
		static const ieWord topIconCycles[] = { 254 /* level up icon */, 153 /* dialog icon */, 154 /* store icon */, 37 /* separator glyph (like '-')*/ };
		for (size_t i = 0; i < 3; i++) {
			Holder<Sprite2D> spr = af->GetFrame(0, topIconCycles[i]);
			if (spr->Frame.x > 0) // not all datasets are messed up here
				spr->Frame.y = spr->Frame.x;
		}
	}

	// Cycles 0 and 1 of a BAM appear to be "magic" glyphs
	// I think cycle 1 is for determining line height (it appears to be a cursor)
	// this is important because iterating the initials font would give an incorrect LineHeight
	// initials should still have 13 for the line height because they have a descent that covers
	// multiple lines (2 in BG2). Numeric and state fonts don't possess these magic glyphs,
	// but it is harmless to use them the same way
	ieWord baseLine = 0;
	ieWord lineHeight = 0;
	if (mapping == GlyphMapping::Numeric) {
		baseLine = 0;
		lineHeight = af->GetFrame(0)->Frame.h;
	} else {
		baseLine = af->GetFrame(0, 0)->Frame.h;
		lineHeight = af->GetFrame(0, 1)->Frame.h;
	}

	auto pal = af->GetFrameWithoutCycle(0)->GetPalette();
	auto fnt = MakeHolder<Font>(std::move(pal), lineHeight, baseLine, background);

	AddGlyphs(*af, *fnt, mapping);

	return fnt;
}
