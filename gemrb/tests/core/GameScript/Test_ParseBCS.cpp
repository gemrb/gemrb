// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests for the compiled script parser (ParseBCS.cpp).
// They rely on the demo's trigger.ids and action.ids.
#include "../../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "../../../core/Game.h"
	#include "../../../core/GameScript/GameScript.h"
	#include "../LiveGameFixture.h"

	#include <gtest/gtest.h>

namespace GemRB {

class ParseBCSTest : public LiveGameTest {};

TEST_F(ParseBCSTest, SkipsBlankLinesBeforeBlocks)
{
	ASSERT_TRUE(gamedata->AddSource(PathJoin("tests", "resources", "BCS"), "Test scripts", PLUGIN_RESOURCE_DIRECTORY));

	// blank lines before both blocks and at the end, which has no closing SC;
	// only the second block has a true condition
	GameScript script("blanks", core->GetGame());
	EXPECT_TRUE(script.Update());
	core->GetGame()->ClearActions();
}

}

#endif
