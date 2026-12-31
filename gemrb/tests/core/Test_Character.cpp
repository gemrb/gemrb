// SPDX-FileCopyrightText: 2027 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "LiveGameFixture.h"

	#include "../../core/ActorMgr.h"
	#include "../../core/Scriptable/PCStatStruct.h"
	#include "../../core/Scriptable/SoundFolder.h"
	#include "Streams/TestMemoryStream.h"

	#include <gtest/gtest.h>

namespace GemRB {

class CharacterTest : public LiveGameTest {};

TEST_F(CharacterTest, IWD2CharacterHeader)
{
	// Opening a CHR only reads through the embedded CRE signature.
	constexpr size_t size = 0x224 + 8;
	TestMemoryStream chr("test.chr", size);
	chr.Write("CHR V2.2", 8);
	chr.Seek(0x28, GEM_STREAM_START);
	chr.WriteDword(0x224);
	chr.Seek(0x224, GEM_STREAM_START);
	chr.Write("CRE V2.2", 8);

	auto importer = GetImporter<ActorMgr>(IE_CRE_CLASS_ID);
	ASSERT_NE(importer, nullptr);
	EXPECT_TRUE(importer->Open(chr.Clone()));

	// A partial embedded signature must fail even after a successful import.
	TestMemoryStream truncated("short.chr", size - 1);
	truncated.Write("CHR V2.2", 8);
	truncated.Seek(0x28, GEM_STREAM_START);
	truncated.WriteDword(0x224);
	truncated.Seek(0x224, GEM_STREAM_START);
	truncated.Write("CRE V2.", 7);
	EXPECT_FALSE(importer->Open(truncated.Clone()));

	// Older GemRB exports point to the last eight bytes of padding.
	chr.Seek(0x28, GEM_STREAM_START);
	chr.WriteDword(0x21c);
	EXPECT_TRUE(importer->Open(chr.Clone()));

	chr.Seek(0x21c, GEM_STREAM_START);
	chr.Write("x", 1);
	EXPECT_FALSE(importer->Open(chr.Clone()));
	chr.Seek(0x21c, GEM_STREAM_START);
	chr.WriteFilling(8);
	chr.Rewind();
	chr.Write("CHR V2.0", 8);
	EXPECT_FALSE(importer->Open(chr.Clone()));
}

TEST_F(CharacterTest, ResolveLocalizedVoices)
{
	const auto path = core->config.GamePath;
	core->config.GamePath = PathJoin("tests", "resources");
	PCStatsStruct pc;
	pc.SoundFolder = u"Missing";
	pc.SoundSet = "hero";
	ResolveSoundFolder(pc);
	EXPECT_EQ(pc.SoundFolder, u"Missing");

	core->SetFeature(GFFlags::RULES_3ED);
	core->SetFeature(GFFlags::SOUNDFOLDERS);
	ResolveSoundFolder(pc);
	EXPECT_EQ(pc.SoundFolder, u"Local");
	pc.SoundSet = "typo";
	ResolveSoundFolder(pc);
	EXPECT_EQ(pc.SoundSet, ResRef("hero"));

	pc.SoundFolder = u"Missing";
	pc.SoundSet = "copy";
	ResolveSoundFolder(pc);
	EXPECT_EQ(pc.SoundFolder, u"Missing");
	pc.SoundFolder = u"Mixed";
	ResolveSoundFolder(pc);
	EXPECT_EQ(pc.SoundSet, ResRef("copy"));

	core->ClearFeature(GFFlags::SOUNDFOLDERS);
	core->ClearFeature(GFFlags::RULES_3ED);
	core->config.GamePath = path;
}

}

#endif
