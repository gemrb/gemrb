// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests for the plain text script parser (ParseText.cpp), as used by dialogs.
// They rely on the demo's trigger.ids, action.ids, object.ids and boolean.ids.
#include "../../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "../../../core/GameScript/GameScript.h"
	#include "../LiveGameFixture.h"

	#include <gtest/gtest.h>
	#include <string>
	#include <vector>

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

// The rest is for whole dialog scripts, which are split into single triggers or actions first

using IDs = std::vector<int>;

static IDs TriggerIDs(const char* text)
{
	IDs ids;
	auto condition = GenerateCondition(text);
	for (const auto& trigger : condition->triggers) {
		ids.push_back(trigger->triggerID);
	}
	return ids;
}

static IDs ActionIDs(const char* text)
{
	IDs ids;
	for (const auto& action : GenerateActions(text)) {
		ids.push_back(action->actionID);
	}
	return ids;
}

TEST_F(ParseTextTest, ConditionKeepsTheOrderOfTriggers)
{
	auto condition = GenerateCondition("True()\r\n!NumTimesTalkedTo(3)\r\nOnCreation()");
	ASSERT_NE(condition, nullptr);
	ASSERT_EQ(condition->triggers.size(), 3U);
	EXPECT_EQ(condition->triggers[0]->triggerID, 0x23);
	EXPECT_EQ(condition->triggers[0]->flags & TF_NEGATE, 0);
	EXPECT_EQ(condition->triggers[1]->triggerID, 0x39);
	EXPECT_EQ(condition->triggers[1]->flags & TF_NEGATE, TF_NEGATE);
	EXPECT_EQ(condition->triggers[1]->int0Parameter, 3);
	EXPECT_EQ(condition->triggers[2]->triggerID, 0x36);
}

TEST_F(ParseTextTest, ConditionWithoutTriggers)
{
	// not null, so it counts as true, as a lone // does in the originals
	for (const char* text : { "", "\r\n", "//", "//True()" }) {
		auto condition = GenerateCondition(text);
		ASSERT_NE(condition, nullptr) << text;
		EXPECT_TRUE(condition->triggers.empty()) << text;
	}
}

TEST_F(ParseTextTest, ConditionSkipsInvalidTriggers)
{
	EXPECT_EQ(TriggerIDs("True()\r\nNoSuchTrigger()\r\nOnCreation()"), IDs({ 0x23, 0x36 }));
}

TEST_F(ParseTextTest, ConditionAppliesNextTriggerObject)
{
	auto condition = GenerateCondition("NextTriggerObject(Player1)\r\nTrue()\r\nOnCreation()");
	ASSERT_EQ(condition->triggers.size(), 2U);
	ASSERT_NE(condition->triggers[0]->senderObject, nullptr);
	EXPECT_EQ(condition->triggers[0]->senderObject->objectFilters[0], PLAYER1);
	EXPECT_EQ(condition->triggers[1]->senderObject, nullptr);

	// it is dropped together with an invalid trigger
	condition = GenerateCondition("NextTriggerObject(Player1)\r\nNoSuchTrigger()\r\nTrue()");
	ASSERT_EQ(condition->triggers.size(), 1U);
	EXPECT_EQ(condition->triggers[0]->senderObject, nullptr);
}

TEST_F(ParseTextTest, ActionsKeepTheirOrder)
{
	auto actions = GenerateActions("Wait(3)\r\nRandomWalk()\r\nWait(5)");
	ASSERT_EQ(actions.size(), 3U);
	EXPECT_EQ(actions[0]->actionID, 63);
	EXPECT_EQ(actions[0]->int0Parameter, 3);
	EXPECT_EQ(actions[1]->actionID, 85);
	EXPECT_EQ(actions[2]->actionID, 63);
	EXPECT_EQ(actions[2]->int0Parameter, 5);
}

TEST_F(ParseTextTest, ActionsSkipInvalidOnes)
{
	EXPECT_EQ(ActionIDs("Wait(3)\r\nNoSuchAction()\r\nRandomWalk()"), IDs({ 63, 85 }));
	EXPECT_EQ(ActionIDs(""), IDs());
}

TEST_F(ParseTextTest, SplitsCommandsWithoutLineBreaks)
{
	// common in pst
	EXPECT_EQ(TriggerIDs("True()OnCreation() !True()"), IDs({ 0x23, 0x36, 0x23 }));
	EXPECT_EQ(ActionIDs(R"(ActionOverride("Imoen",Wait(3))RandomWalk())"), IDs({ 63, 85 }));
}

TEST_F(ParseTextTest, JoinsCommandsSplitAcrossLines)
{
	// as in pst's forge.dlg
	auto condition = GenerateCondition("Global(\"Foo\",\r\n\"GLOBAL\",2)\r\nTrue()");
	ASSERT_EQ(condition->triggers.size(), 2U);
	EXPECT_EQ(condition->triggers[0]->triggerID, 0xF);
	EXPECT_STREQ(condition->triggers[0]->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(condition->triggers[0]->int0Parameter, 2);
	EXPECT_EQ(condition->triggers[1]->triggerID, 0x23);
}

TEST_F(ParseTextTest, IgnoresSpacesInCommands)
{
	auto actions = GenerateActions(R"(  SetGlobal ( "Foo" , "GLOBAL" , 2 ) )");
	ASSERT_EQ(actions.size(), 1U);
	EXPECT_STREQ(actions[0]->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(actions[0]->int0Parameter, 2);
}

TEST_F(ParseTextTest, BracketsInStringsDontSplit)
{
	auto actions = GenerateActions("SetGlobal(\"F)o(o\",\"GLOBAL\",2)\r\nRandomWalk()");
	ASSERT_EQ(actions.size(), 2U);
	EXPECT_STREQ(actions[0]->string0Parameter.c_str(), "globalf)o(o");
	EXPECT_EQ(actions[1]->actionID, 85);
}

TEST_F(ParseTextTest, MissingQuoteOnlyAffectsItsLine)
{
	// as in bg2's sahimp02.dlg: CreateVisualEffectObject("SPSTRENH,"CHEST6")
	auto ids = ActionIDs("Wait(3)\r\nStartCutScene(\"Foo)\r\nRandomWalk()\r\nWait(5)");
	ASSERT_GE(ids.size(), 3U);
	EXPECT_EQ(ids.front(), 63);
	EXPECT_EQ(IDs(ids.end() - 2, ids.end()), IDs({ 85, 63 }));
}

TEST_F(ParseTextTest, MissingLastBracketKeepsEarlierCommands)
{
	// as in bg2's quayle.dlg: SetGlobalTimer("CircusEnded","GLOBAL",ONE_DAY
	auto ids = ActionIDs("Wait(3)\r\nRandomWalk()\r\nSetGlobal(\"Foo\",\"GLOBAL\",2");
	ASSERT_GE(ids.size(), 2U);
	EXPECT_EQ(ids[0], 63);
	EXPECT_EQ(ids[1], 85);
}

TEST_F(ParseTextTest, IgnoresDotBeforeComma)
{
	// as in pst's dmebbeth.dlg: CheckStatGT (Protagonist, 13., INT)
	auto condition = GenerateCondition("NearLocation(Player1.,[10.20],3)");
	ASSERT_EQ(condition->triggers.size(), 1U);
	const auto& trigger = condition->triggers[0];
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], PLAYER1);
	EXPECT_EQ(trigger->pointParameter, Point(10, 20));
	EXPECT_EQ(trigger->int0Parameter, 3);
}

TEST_F(ParseTextTest, IgnoresSemicolonBeforeSetGlobal)
{
	// as in pst's d300mer8.dlg
	auto actions = GenerateActions("Wait(3);\r\nSetGlobal(\"Foo\",\"GLOBAL\",10)");
	ASSERT_EQ(actions.size(), 2U);
	EXPECT_EQ(actions[0]->actionID, 63);
	EXPECT_EQ(actions[1]->actionID, 30);
	EXPECT_EQ(actions[1]->int0Parameter, 10);
}

TEST_F(ParseTextTest, SkipsCommentedOutCommands)
{
	// as in bg2's idryad1.dlg
	EXPECT_EQ(TriggerIDs("True()\r\n//NumTimesTalkedTo(3)\r\nOnCreation()"), IDs({ 0x23, 0x36 }));
	EXPECT_EQ(ActionIDs("//ActionOverride(\"Imoen\",Wait(3))\r\n//Wait(3)\r\nRandomWalk()"), IDs({ 85 }));
}

TEST_F(ParseTextTest, CommentsEndWithTheirLine)
{
	const IDs both { 0x23, 0x36 };
	for (const char* comment : { "//", "// foo", "// foo (bar", "// foo) bar", "// foo \"bar", "// foo \"bar\"", "// see (1) and (2)",
				     "\t// foo", "//NumTimesTalkedTo(3) foo", "//NumTimesTalkedTo(3) (foo", "//NumTimesTalkedTo(3) NumTimesTalkedTo(5)" }) {
		const std::string text = comment;
		EXPECT_EQ(TriggerIDs((text + "\r\nTrue()\r\nOnCreation()").c_str()), both) << text;
		EXPECT_EQ(TriggerIDs(("True()\r\n" + text + "\r\nOnCreation()").c_str()), both) << text;
		EXPECT_EQ(TriggerIDs(("True() " + text + "\r\nOnCreation()").c_str()), both) << text;
		EXPECT_EQ(TriggerIDs(("True()\r\nOnCreation()" + text).c_str()), both) << text;
	}
}

TEST_F(ParseTextTest, CommentsAfterMissingQuote)
{
	// bg2's sahimp02.dlg has both
	auto ids = ActionIDs("StartCutScene(\"Foo)\r\n// foo\r\nRandomWalk()\r\nWait(5)");
	ASSERT_GE(ids.size(), 2U);
	EXPECT_EQ(IDs(ids.end() - 2, ids.end()), IDs({ 85, 63 }));
}

TEST_F(ParseTextTest, CommentsInsideCommands)
{
	auto condition = GenerateCondition("Global(\"Foo\", // (note\r\n\"GLOBAL\",2) // \"\r\nTrue()");
	ASSERT_EQ(condition->triggers.size(), 2U);
	EXPECT_STREQ(condition->triggers[0]->string0Parameter.c_str(), "globalfoo");
	EXPECT_EQ(condition->triggers[0]->int0Parameter, 2);
	EXPECT_EQ(condition->triggers[1]->triggerID, 0x23);
}

TEST_F(ParseTextTest, CommentsKeepNextTriggerObject)
{
	auto condition = GenerateCondition("NextTriggerObject(Player1)\r\n// see (1) and (2)\r\nTrue()");
	ASSERT_EQ(condition->triggers.size(), 1U);
	ASSERT_NE(condition->triggers[0]->senderObject, nullptr);
	EXPECT_EQ(condition->triggers[0]->senderObject->objectFilters[0], PLAYER1);
}

TEST_F(ParseTextTest, SlashesInStringsAreNotComments)
{
	auto actions = GenerateActions("SetGlobal(\"Foo//\",\"GLOBAL\",2)\r\nRandomWalk()");
	ASSERT_EQ(actions.size(), 2U);
	EXPECT_STREQ(actions[0]->string0Parameter.c_str(), "globalfoo//");
	EXPECT_EQ(actions[1]->actionID, 85);
}
}

#endif
