// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests for the times of the attacks in a combat round. The demo doesn't have the pictures
// of the originals (RNDBASE1 to 5), so they check what happens without them.
#include "../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "LiveGameFixture.h"

	#include <gtest/gtest.h>

namespace GemRB {

class CombatRoundTest : public LiveGameTest {};

TEST_F(CombatRoundTest, AllAttacksFitIntoTheRound)
{
	for (size_t attacks = 1; attacks <= 5; attacks++) {
		for (size_t speed = 0; speed <= 10; speed++) {
			const CombatRound& round = gamedata->GetCombatRound(attacks, speed, 0x6100);
			ASSERT_EQ(round.attacks.size(), attacks);
			unsigned int last = 0;
			for (const auto& attack : round.attacks) {
				EXPECT_GE(attack.swing, last);
				EXPECT_GT(attack.roll, attack.swing);
				last = attack.roll;
			}
			EXPECT_LT(last, core->Time.attack_round_size);
		}
	}
}

TEST_F(CombatRoundTest, SlowerWeaponsStrikeLater)
{
	for (size_t attacks = 1; attacks <= 5; attacks++) {
		const CombatRound& fast = gamedata->GetCombatRound(attacks, 0, 0x6100);
		const CombatRound& slow = gamedata->GetCombatRound(attacks, 10, 0x6100);
		EXPECT_LT(fast.attacks[0].roll, slow.attacks[0].roll);
	}
}

}

#endif
