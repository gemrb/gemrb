// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// FIXME: remove once fixed, this is excluding non-linux build bots
#if defined(USE_OPENGL_BACKEND) || (!defined(__APPLE__) && !defined(WIN32))

	#include "LiveGameFixture.h"

	#include "../../core/Game.h"
	#include "../../core/Scriptable/Actor.h"
	#include "../../includes/ie_stats.h"

	#include <gtest/gtest.h>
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

}

#endif
