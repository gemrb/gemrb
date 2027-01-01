// SPDX-FileCopyrightText: 2027 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "LiveGameFixture.h"

	#include "../../core/FontManager.h"
	#include "Streams/TestMemoryStream.h"

	#include <gtest/gtest.h>

namespace GemRB {

class FontTest : public LiveGameTest {
	EncodingStruct original;

	void SetUp() override { original = core->TLKEncoding; }
	void TearDown() override { core->TLKEncoding = original; }
};

// Distinct widths identify the fallback, extended characters and the 0xb3
// glyph. The second frame of 'A' would collide with U+0141 in a text font.
static Holder<Font> LoadBitmapFont(const path_t& name = "normal.bam", ieByte cycles = 255)
{
	constexpr ieDword frames = 24;
	const ieDword palette = frames + 3 * 12 + cycles * 4;
	const ieDword lookup = palette + 256 * 4;
	const ieDword pixels = lookup + 3 * 2;
	TestMemoryStream bam(name, pixels + 6);
	bam.Write("BAM V1  ", 8);
	bam.WriteWord(3);
	bam.WriteScalar(cycles);
	bam.WriteScalar<ieByte>(0);
	bam.WriteDword(frames);
	bam.WriteDword(palette);
	bam.WriteDword(lookup);
	ieDword offset = pixels;
	for (ieWord width : { 1, 2, 3 }) {
		bam.WriteWord(width);
		bam.WriteWord(1);
		bam.WriteFilling(4);
		bam.WriteDword(0x80000000u | offset);
		offset += width;
	}
	for (int byte = 1; byte <= cycles; ++byte) {
		ieWord framesInCycle = byte == 'A' ? 2 : 1;
		if (cycles == 1) framesInCycle = 3; // digits share one cycle
		bam.WriteWord(framesInCycle);
		ieWord index = byte >= 0x80 ? 1 : 0;
		if (byte == 0xb3) index = 2;
		bam.WriteWord(index);
	}
	bam.Seek(lookup, GEM_STREAM_START);
	bam.WriteWord(0);
	bam.WriteWord(1);
	bam.WriteWord(2);
	bam.Write("\1\1\1\1\1\1", 6);
	for (const auto& desc : PluginMgr::Get()->GetResourceDesc(&FontManager::ID)) {
		if (desc.GetKeyType() != IE_BAM_CLASS_ID) continue;
		auto manager = std::static_pointer_cast<FontManager>(desc.Create(bam.Clone()));
		if (manager) return manager->GetFont(14, NORMAL, true);
	}
	return nullptr;
}

TEST_F(FontTest, Windows1250BitmapGlyphs)
{
	for (const char* name : { "CP1250", "cp1250", "WINDOWS-1250", "windows-1250" }) {
		SCOPED_TRACE(name);
		core->TLKEncoding = { name, false, false, false };
		auto font = LoadBitmapFont();
		ASSERT_NE(font, nullptr);
		EXPECT_EQ(font->GetGlyph(u'A').advance, 1);
		const auto text = StringFromTLK("\xa3\xb3");
		ASSERT_EQ(text, u"Łł");
		EXPECT_EQ(font->GetGlyph(text[0]).advance, 2);
		EXPECT_EQ(font->GetGlyph(text[1]).advance, 3);
		for (char16_t ch : String { u"ĄĆĘŃÓŚŹŻąćęńóśźż" }) {
			EXPECT_EQ(font->GetGlyph(ch).advance, 2);
		}
		EXPECT_EQ(font->GetGlyph(0x81).advance, 1); // unassigned
		EXPECT_EQ(font->GetGlyph(0xa3).advance, 1); // mapped to Ł
		EXPECT_EQ(font->GetGlyph(0xb3).advance, 1); // mapped to ł
	}
}

TEST_F(FontTest, Latin1BitmapIndices)
{
	// With the BG1/BG2 default encoding, localized fonts use the TLK bytes directly.
	core->TLKEncoding = {};
	auto font = LoadBitmapFont();
	ASSERT_NE(font, nullptr);
	const auto text = StringFromTLK("\xa3\xb3");
	ASSERT_EQ(text, u"£³");
	EXPECT_EQ(font->GetGlyph(text[0]).advance, 2);
	EXPECT_EQ(font->GetGlyph(text[1]).advance, 3);
	EXPECT_EQ(font->GetGlyph(0x81).advance, 2);
}

TEST_F(FontTest, Windows1250PreservesIconsAndDigits)
{
	core->TLKEncoding = { "CP1250", false, false, false };
	for (const char* name : { "states.bam", "states2.bam" }) {
		auto icons = LoadBitmapFont(name);
		ASSERT_NE(icons, nullptr);
		EXPECT_EQ(icons->GetGlyph(0xa3).advance, 2);
		EXPECT_EQ(icons->GetGlyph(0xb3).advance, 3);
	}

	auto digits = LoadBitmapFont("number.bam", 1);
	ASSERT_NE(digits, nullptr);
	EXPECT_EQ(digits->GetGlyph(u'0').advance, 1);
	EXPECT_EQ(digits->GetGlyph(u'1').advance, 2);
	EXPECT_EQ(digits->GetGlyph(u'2').advance, 3);
}

TEST_F(FontTest, TrueTypeUsesDecodedCharacters)
{
	auto manager = gamedata->GetResourceHolder<FontManager>("Lato-Bold", true, IE_TTF_CLASS_ID);
	if (!manager) {
		GTEST_SKIP() << "Demo TrueType font unavailable";
	}
	auto font = manager->GetFont(18, NORMAL, true);
	ASSERT_NE(font, nullptr);

	core->TLKEncoding = { "CP1250", false, false, false };
	const auto text = StringFromTLK("\xa3\xb3");
	ASSERT_EQ(text, u"Łł");
	// Decoding the low bytes of U+0141 and U+0142 again gives A and B.
	const auto& upper = font->GetGlyph(text[0]);
	const auto& lower = font->GetGlyph(text[1]);
	EXPECT_NE(&upper, &font->GetGlyph(u'A'));
	EXPECT_NE(&lower, &font->GetGlyph(u'B'));
	EXPECT_NE(&upper, &font->GetGlyph(u' '));
	EXPECT_NE(&lower, &font->GetGlyph(u' '));
	core->TLKEncoding = { "UTF-8", false, true, false };
	EXPECT_EQ(&upper, &font->GetGlyph(u'Ł'));
	EXPECT_EQ(&lower, &font->GetGlyph(u'ł'));
}

}

#endif
