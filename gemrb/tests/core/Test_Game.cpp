// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "LiveGameFixture.h"

	#include "../../core/Dialog.h"
	#include "../../core/Game.h"
	#include "../../core/Scriptable/Actor.h"
	#include "../../includes/ie_stats.h"
	#include "Streams/TestMemoryStream.h"

	#include <gtest/gtest.h>
	#include <string>
	#include <vector>

namespace GemRB {

class GameTest : public LiveGameTest {};

TEST_F(GameTest, GetPCOnlyAliveSkipsDeadPCs)
{
	Game* game = core->GetGame();
	ASSERT_NE(game, nullptr);

	std::vector<Actor*> joined;
	for (int i = 0; i < 3; ++i) {
		Actor* actor = gamedata->GetCreature(ResRef("protagon"));
		ASSERT_NE(actor, nullptr);
		game->JoinParty(actor, JP_JOIN);
		joined.push_back(actor);
	}
	// a dead PC between living ones
	joined[1]->SetBaseBit(IE_STATE_ID, STATE_DEAD, true);

	std::vector<const Actor*> alive;
	for (size_t i = 0; i < static_cast<size_t>(game->GetPartySize(false)); ++i) {
		const Actor* pc = game->GetPC(i, false);
		if (!(pc->GetStat(IE_STATE_ID) & STATE_DEAD)) {
			alive.push_back(pc);
		}
	}
	ASSERT_EQ(game->GetPartySize(true), static_cast<int>(alive.size()));

	for (size_t i = 0; i < alive.size(); ++i) {
		EXPECT_EQ(game->GetPC(i, true), alive[i]) << "living PC " << i;
	}
	EXPECT_EQ(game->GetPC(alive.size(), true), nullptr);
}

TEST_F(GameTest, TLKNewlineDetection)
{
	auto tlk = MakePluginHolder<StringMgr>(IE_TLK_CLASS_ID);
	ASSERT_NE(tlk, nullptr);

	// A TLK has an 18-byte header and a 26-byte record per string.
	auto makeTable = [](const std::vector<std::string>& entries) {
		const ieDword offset = 18 + 26 * entries.size();
		size_t size = offset;
		for (const auto& entry : entries) size += entry.size();
		TestMemoryStream stream("dialog.tlk", size);
		stream.Write("TLK V1  ", 8);
		stream.WriteWord(0);
		stream.WriteDword(entries.size());
		stream.WriteDword(offset);
		ieDword pos = 0;
		for (const auto& entry : entries) {
			stream.WriteWord(1); // text only
			stream.WriteFilling(16); // sound, volume and pitch
			stream.WriteDword(pos);
			stream.WriteDword(entry.size());
			pos += entry.size();
		}
		for (const auto& entry : entries) stream.Write(entry.data(), entry.size());
		return stream.Clone();
	};

	TestMemoryStream truncated("dialog.tlk", 18);
	truncated.Write("TLK V1  ", 8);
	truncated.WriteWord(0);
	truncated.WriteDword(2);
	truncated.WriteDword(70);
	EXPECT_FALSE(tlk->Open(truncated.Clone()));

	for (auto entryCount : { 0u, 1u }) {
		auto* stream = makeTable(std::vector<std::string>(entryCount));
		ASSERT_TRUE(tlk->Open(stream));
		EXPECT_EQ(stream->GetPos(), 18u); // no probe for missing strref 1
	}

	ASSERT_TRUE(tlk->Open(makeTable({ "", "line\n" })));
	EXPECT_EQ(tlk->GetString(ieStrRef(1)), u"line");
	// The previous table's trimming must not affect the new sample.
	ASSERT_TRUE(tlk->Open(makeTable({ "", "sample\n", "line\n" })));
	EXPECT_EQ(tlk->GetString(ieStrRef(2)), u"line");

	// An empty or plain sample leaves other entries' newlines intact.
	ASSERT_TRUE(tlk->Open(makeTable({ "", "", "line\n" })));
	EXPECT_EQ(tlk->GetString(ieStrRef(2)), u"line\n");
	ASSERT_TRUE(tlk->Open(makeTable({ "", "sample", "line\n" })));
	EXPECT_EQ(tlk->GetString(ieStrRef(2)), u"line\n");
}

TEST_F(GameTest, AlternateReplyTable)
{
	std::unique_ptr<Actor> speaker(gamedata->GetCreature("protagon"));
	ASSERT_NE(speaker, nullptr);
	DialogTransition reply {};
	const auto ref = ieStrRef(1);
	reply.textStrRef = ref;
	speaker->SetBase(IE_SEX, SEX_FEMALE);
	const auto previous = core->strings2;
	core->strings2 = core->strings;
	EXPECT_EQ(reply.GetReplyStrRef(*speaker), ref);

	core->SetFeature(GFFlags::RULES_3ED);
	const auto female = reply.GetReplyStrRef(*speaker);
	EXPECT_EQ(female, ref | ieStrRef::ALTREF);
	EXPECT_EQ(reply.textStrRef, ref);
	// Even when falling back to the main TLK, strip the selector before lookup.
	EXPECT_FALSE(core->GetString(ref).empty());
	EXPECT_EQ(core->GetString(female), core->GetString(ref));

	for (auto custom : { ieStrRef::BIO_START, ieStrRef::BIO_END, ieStrRef::OVERRIDE_START, ieStrRef::INVALID }) {
		reply.textStrRef = custom;
		EXPECT_EQ(reply.GetReplyStrRef(*speaker), custom);
	}
	reply.textStrRef = ref;
	speaker->SetBase(IE_SEX, SEX_MALE);
	EXPECT_EQ(reply.GetReplyStrRef(*speaker), ref);
	speaker->SetBase(IE_SEX, SEX_FEMALE);
	core->strings2.reset();
	EXPECT_EQ(reply.GetReplyStrRef(*speaker), ref);
	core->strings2 = previous;
	core->ClearFeature(GFFlags::RULES_3ED);
}

}

#endif
