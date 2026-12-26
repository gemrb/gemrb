// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests for the plain text script parser (ParseText.cpp), as used by dialogs.
// They rely on the demo's trigger.ids, action.ids, object.ids and boolean.ids.
#include "../../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "../LiveGameFixture.h"

	#include "../../../core/GameScript/GameScript.h"

	#include <gtest/gtest.h>
	#include <string>

namespace GemRB {

class ParseTextTest : public LiveGameTest {};

// ids from the demo's object.ids
static constexpr int MYSELF = 1;
static constexpr int NEAREST_ENEMY_OF = 12;
static constexpr int PLAYER1 = 21;
static constexpr int SECOND_NEAREST_ENEMY_OF = 29;

TEST_F(ParseTextTest, TriggerWithoutParameters)
{
	auto trigger = GenerateTrigger("True()");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x23);
	EXPECT_EQ(trigger->flags, 0);
}

TEST_F(ParseTextTest, TriggerIsCaseInsensitive)
{
	auto trigger = GenerateTrigger("tRUe()");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x23);
}

TEST_F(ParseTextTest, NegatedTrigger)
{
	auto trigger = GenerateTrigger("!True()");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x23);
	EXPECT_EQ(trigger->flags & TF_NEGATE, TF_NEGATE);
}

TEST_F(ParseTextTest, TriggerIntegerParameter)
{
	auto trigger = GenerateTrigger("NumTimesTalkedTo(3)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x39);
	EXPECT_EQ(trigger->int0Parameter, 3);

	trigger = GenerateTrigger("NumTimesTalkedTo(-2)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->int0Parameter, -2);
}

TEST_F(ParseTextTest, TriggerMergesVariableContextAndName)
{
	// Global has TF_MERGESTRINGS: the context goes in front of the name
	auto trigger = GenerateTrigger(R"(Global("Foo","GLOBAL",1))");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x0F);
	EXPECT_STREQ(trigger->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(trigger->int0Parameter, 1);

	trigger = GenerateTrigger(R"(Global("Some_Var","AR1000",0))");
	ASSERT_NE(trigger, nullptr);
	EXPECT_STREQ(trigger->string0Parameter.c_str(), "ar1000some_var");
	EXPECT_EQ(trigger->int0Parameter, 0);
}

TEST_F(ParseTextTest, MergedVariableIsCutAt40Characters)
{
	// the context takes 6 of the 40 characters
	const std::string name(40, 'x');
	auto trigger = GenerateTrigger(R"(Global(")" + name + R"(","GLOBAL",1))");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(std::string(trigger->string0Parameter.c_str()), "global" + std::string(34, 'x'));
	EXPECT_EQ(trigger->int0Parameter, 1);
}

TEST_F(ParseTextTest, ObjectByIds)
{
	auto trigger = GenerateTrigger("See(Player1)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x1C);
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], PLAYER1);
	EXPECT_EQ(trigger->objectParameter->objectFilters[1], 0);
}

TEST_F(ParseTextTest, NestedObjectFilters)
{
	// the innermost filter comes first
	auto trigger = GenerateTrigger("See(SecondNearestEnemyOf(NearestEnemyOf(Myself)))");
	ASSERT_NE(trigger, nullptr);
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], MYSELF);
	EXPECT_EQ(trigger->objectParameter->objectFilters[1], NEAREST_ENEMY_OF);
	EXPECT_EQ(trigger->objectParameter->objectFilters[2], SECOND_NEAREST_ENEMY_OF);
	EXPECT_EQ(trigger->objectParameter->objectFilters[3], 0);
}

TEST_F(ParseTextTest, ObjectByScriptName)
{
	auto trigger = GenerateTrigger(R"(See("Imoen"))");
	ASSERT_NE(trigger, nullptr);
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_STREQ(trigger->objectParameter->objectName.c_str(), "imoen");
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], 0);
}

TEST_F(ParseTextTest, ObjectByIdsTarget)
{
	// [EA.GENERAL.RACE.CLASS...], in the demo's dialog order
	auto trigger = GenerateTrigger("See([2.0.0.4])");
	ASSERT_NE(trigger, nullptr);
	ASSERT_NE(trigger->objectParameter, nullptr);
	const auto& fields = trigger->objectParameter->objectFields;
	EXPECT_EQ(fields[0], 2);
	EXPECT_EQ(fields[1], 0);
	EXPECT_EQ(fields[2], 0);
	EXPECT_EQ(fields[3], 4);
	EXPECT_EQ(fields[4], 0);
}

TEST_F(ParseTextTest, TriggerPointParameter)
{
	auto trigger = GenerateTrigger("PCCanSeePoint([100.200])");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x7D);
	EXPECT_EQ(trigger->pointParameter, Point(100, 200));
}

TEST_F(ParseTextTest, TriggerObjectPointAndInteger)
{
	auto trigger = GenerateTrigger("NearLocation(Player1,[10.20],5)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x75);
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], PLAYER1);
	EXPECT_EQ(trigger->pointParameter, Point(10, 20));
	EXPECT_EQ(trigger->int0Parameter, 5);
}

TEST_F(ParseTextTest, MissingObjectBecomesMyself)
{
	// for example StartDialogueNoSet() in aerie.d
	auto trigger = GenerateTrigger("See()");
	ASSERT_NE(trigger, nullptr);
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], MYSELF);
}

TEST_F(ParseTextTest, UnknownTrigger)
{
	EXPECT_EQ(GenerateTrigger("NoSuchTrigger()"), nullptr);
	EXPECT_EQ(GenerateTrigger("True"), nullptr);
}

TEST_F(ParseTextTest, ActionIntegerParameter)
{
	auto action = GenerateAction("Wait(5)");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 63);
	EXPECT_EQ(action->int0Parameter, 5);
}

TEST_F(ParseTextTest, ActionIntegerFromIds)
{
	// SetInterrupt(I:State*Boolean) reads boolean.ids
	auto action = GenerateAction("SetInterrupt(TRUE)");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 86);
	EXPECT_EQ(action->int0Parameter, 1);

	action = GenerateAction("SetInterrupt(FALSE)");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->int0Parameter, 0);

	// a number is taken as is
	action = GenerateAction("SetInterrupt(1)");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->int0Parameter, 1);
}

TEST_F(ParseTextTest, ActionPointParameter)
{
	auto action = GenerateAction("MoveToPoint([100.200])");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 23);
	EXPECT_EQ(action->pointParameter, Point(100, 200));
}

TEST_F(ParseTextTest, ActionMixedParameters)
{
	auto action = GenerateAction(R"(LeaveArea("AR1000",[10.20],2))");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 91);
	EXPECT_STREQ(action->string0Parameter.c_str(), "ar1000");
	EXPECT_EQ(action->pointParameter, Point(10, 20));
	EXPECT_EQ(action->int0Parameter, 2);
}

TEST_F(ParseTextTest, ActionMergesVariableContextAndName)
{
	auto action = GenerateAction(R"(SetGlobal("Foo","GLOBAL",3))");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 30);
	EXPECT_STREQ(action->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(action->int0Parameter, 3);
}

TEST_F(ParseTextTest, ActionStringMissingClosingQuote)
{
	// the string ends at a comma, as in these lines from bg1's melicamp.dlg and sharte.dlg and bg2's udvith.dlg:
	// GiveItemCreate("MISC49,LastTalkedToBy,0,0,0)
	// ChangeAIScript("SHARTEEL,OVERRIDE)
	// SetGlobalTimer("dwVith,"GLOBAL",20)
	auto action = GenerateAction(R"(SetGlobal("Foo,"GLOBAL",3))");
	ASSERT_NE(action, nullptr);
	EXPECT_STREQ(action->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(action->int0Parameter, 3);
}

TEST_F(ParseTextTest, ActionStringWithHashDelimiters)
{
	// some iwd2 dialogs use # instead of " (11phaen, 30gobpon, 11oswald)
	auto action = GenerateAction("StartCutScene(#Cut01#)");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 120);
	EXPECT_STREQ(action->string0Parameter.c_str(), "cut01");
}

TEST_F(ParseTextTest, ActionHashInsideString)
{
	// bg2 mod prefixes can contain # (eg. Tashia)
	auto action = GenerateAction(R"(StartCutScene("C#Cut01"))");
	ASSERT_NE(action, nullptr);
	EXPECT_STREQ(action->string0Parameter.c_str(), "c#cut01");
}

TEST_F(ParseTextTest, ActionObjectGoesToSecondSlot)
{
	// the first object slot is kept for ActionOverride
	auto action = GenerateAction("CutSceneId(Player1)");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 127);
	EXPECT_EQ(action->objects[0], nullptr);
	ASSERT_NE(action->objects[1], nullptr);
	EXPECT_EQ(action->objects[1]->objectFilters[0], PLAYER1);
}

TEST_F(ParseTextTest, ActionOverrideReturnsTheInnerAction)
{
	auto action = GenerateAction("ActionOverride(Player1,MoveToPoint([10.20]))");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 23);
	EXPECT_EQ(action->pointParameter, Point(10, 20));
	ASSERT_NE(action->objects[0], nullptr);
	EXPECT_EQ(action->objects[0]->objectFilters[0], PLAYER1);
}

TEST_F(ParseTextTest, ActionOverrideInnerActionWithSeveralParameters)
{
	// the commas inside the inner action don't end it
	auto action = GenerateAction(R"(ActionOverride("Imoen",SetGlobal("Foo","GLOBAL",2)))");
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->actionID, 30);
	EXPECT_STREQ(action->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(action->int0Parameter, 2);
	ASSERT_NE(action->objects[0], nullptr);
	EXPECT_STREQ(action->objects[0]->objectName.c_str(), "imoen");
}

TEST_F(ParseTextTest, UnknownAction)
{
	EXPECT_EQ(GenerateAction("NoSuchAction()"), nullptr);
	// actions need parentheses
	EXPECT_EQ(GenerateAction("Wait"), nullptr);
}

}

#endif
