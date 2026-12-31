// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests for the compiled script parser (ParseBCS.cpp).
// They rely on the demo's trigger.ids, action.ids and script.2da, so these parts are not covered:
// - the object rectangle (pst, iwd, how, iwd2), the ids after the object name (iwd2) and
//   the trigger point (pst), which its script.2da turns off
// - the int parameter reset for AF_SCRIPTLEVEL, since it has no such action
#include "../../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "../../../core/Game.h"
	#include "../../../core/GameScript/GameScript.h"
	#include "../../../core/Streams/MemoryStream.h"
	#include "../LiveGameFixture.h"

	#include <cstdlib>
	#include <cstring>
	#include <gtest/gtest.h>
	#include <memory>
	#include <string>

namespace GemRB {

class ParseBCSTest : public LiveGameTest {
protected:
	static void SetUpTestSuite()
	{
		LiveGameTest::SetUpTestSuite();
		ASSERT_TRUE(gamedata->AddSource(PathJoin("tests", "resources", "BCS"), "Test scripts", PLUGIN_RESOURCE_DIRECTORY));
	}

	static std::unique_ptr<DataStream> Open(const std::string& text)
	{
		// freed by the stream
		void* data = malloc(text.size());
		memcpy(data, text.data(), text.size());
		return std::make_unique<MemoryStream>("", data, text.size());
	}

	// the parsing functions are private and the friendship does not extend to the tests themselves
	static Holder<Object> ReadObject(const std::string& line) { return GameScript::DecodeObject(line); }
	static Holder<Trigger> ReadTrigger(const std::string& text) { return GameScript::ReadTrigger(Open(text).get()); }
	static Holder<Condition> ReadCondition(const std::string& text) { return GameScript::ReadCondition(Open(text).get()); }
	static Holder<Response> ReadResponse(const std::string& text) { return GameScript::ReadResponse(Open(text).get()); }
	static Holder<ResponseSet> ReadResponseSet(const std::string& text) { return GameScript::ReadResponseSet(Open(text).get()); }
	static Holder<ResponseBlock> ReadResponseBlock(DataStream* stream) { return GameScript::ReadResponseBlock(stream); }
};

// ids from the demo's object.ids
static constexpr int MYSELF = 1;
static constexpr int PLAYER1 = 21;

// one block: if True(), then Wait(<time>)
static std::string WaitBlock(const std::string& time)
{
	return R"(CR
CO
TR
16419 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
CO
RS
RE
100AC
63OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
)" + time + R"( 0 0 0 0"" "" AC
RE
RS
CR
)";
}

TEST_F(ParseBCSTest, ObjectFieldsThenFilters)
{
	auto object = ReadObject(R"(1 2 3 4 5 6 7 8 9 10 11 12 ""OB)");
	ASSERT_NE(object, nullptr);
	for (int i = 0; i < 7; i++) {
		EXPECT_EQ(object->objectFields[i], i + 1);
	}
	for (int i = 0; i < 5; i++) {
		EXPECT_EQ(object->objectFilters[i], i + 8);
	}
	EXPECT_TRUE(object->objectName.IsEmpty());
}

TEST_F(ParseBCSTest, ObjectByScriptName)
{
	auto object = ReadObject(R"(0 0 0 0 0 0 0 0 0 0 0 0 "imoen"OB)");
	ASSERT_NE(object, nullptr);
	EXPECT_STREQ(object->objectName.c_str(), "imoen");
}

TEST_F(ParseBCSTest, EmptyObject)
{
	EXPECT_EQ(ReadObject(R"(0 0 0 0 0 0 0 0 0 0 0 0 ""OB)"), nullptr);
	// iwd2 has this name in AddExperiencePartyCR
	EXPECT_EQ(ReadObject(R"(0 0 0 0 0 0 0 0 0 0 0 0 "0.0.0.0 "OB)"), nullptr);
}

TEST_F(ParseBCSTest, TriggerParameters)
{
	// !Global("Foo","GLOBAL",-3), with the unused parameters filled in as well
	auto trigger = ReadTrigger(R"(TR
16399 -3 1 4 5 "GLOBALFoo" "Bar" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x0F);
	EXPECT_EQ(trigger->int0Parameter, -3);
	EXPECT_EQ(trigger->flags, TF_NEGATE | TF_PRECOMPILED);
	EXPECT_EQ(trigger->int1Parameter, 4);
	EXPECT_EQ(trigger->int2Parameter, 5);
	EXPECT_STREQ(trigger->string0Parameter.c_str(), "globalfoo");
	EXPECT_STREQ(trigger->string1Parameter.c_str(), "bar");
	EXPECT_EQ(trigger->objectParameter, nullptr);
}

TEST_F(ParseBCSTest, TriggerObject)
{
	// See(Player1)
	auto trigger = ReadTrigger(R"(TR
16412 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 21 0 0 0 0 ""OB
TR
)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->triggerID, 0x1C);
	EXPECT_EQ(trigger->flags, TF_PRECOMPILED);
	ASSERT_NE(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->objectParameter->objectFilters[0], PLAYER1);
}

TEST_F(ParseBCSTest, TriggerMissingObject)
{
	// See([ANYONE])
	auto trigger = ReadTrigger(R"(TR
16412 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
)");
	ASSERT_NE(trigger, nullptr);
	EXPECT_EQ(trigger->objectParameter, nullptr);
	EXPECT_EQ(trigger->flags, TF_MISSING_OBJECT | TF_PRECOMPILED);
}

TEST_F(ParseBCSTest, InvalidTrigger)
{
	const std::string rest = R"( 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
)";
	EXPECT_NE(ReadTrigger("TR\n" + std::to_string(MAX_TRIGGERS - 1) + rest), nullptr);
	EXPECT_EQ(ReadTrigger("TR\n" + std::to_string(MAX_TRIGGERS) + rest), nullptr);
	// the end of the condition
	EXPECT_EQ(ReadTrigger("CO\n"), nullptr);
}

TEST_F(ParseBCSTest, ConditionTriggersInOrder)
{
	auto condition = ReadCondition(R"(TR
16419 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
TR
16441 2 0 0 0 "" "" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
CO
)");
	ASSERT_NE(condition, nullptr);
	ASSERT_EQ(condition->triggers.size(), 2U);
	EXPECT_EQ(condition->triggers[0]->triggerID, 0x23);
	EXPECT_EQ(condition->triggers[1]->triggerID, 0x39);
	EXPECT_EQ(condition->triggers[1]->int0Parameter, 2);
}

TEST_F(ParseBCSTest, ConditionNextTriggerObject)
{
	// NextTriggerObject(Player1) only sets the sender of the next trigger
	auto condition = ReadCondition(R"(TR
16608 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 21 0 0 0 0 ""OB
TR
TR
16412 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 1 0 0 0 0 ""OB
TR
TR
16419 0 0 0 0 "" "" OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
TR
CO
)");
	ASSERT_NE(condition, nullptr);
	ASSERT_EQ(condition->triggers.size(), 2U);
	const auto& see = condition->triggers[0];
	EXPECT_EQ(see->triggerID, 0x1C);
	ASSERT_NE(see->objectParameter, nullptr);
	EXPECT_EQ(see->objectParameter->objectFilters[0], MYSELF);
	ASSERT_NE(see->senderObject, nullptr);
	EXPECT_EQ(see->senderObject->objectFilters[0], PLAYER1);
	EXPECT_EQ(condition->triggers[1]->senderObject, nullptr);
}

TEST_F(ParseBCSTest, EmptyCondition)
{
	EXPECT_EQ(ReadCondition("CO\n"), nullptr);
}

TEST_F(ParseBCSTest, ResponseActionParameters)
{
	// LeaveArea("AR1000",[10.20],2), with the unused parameters filled in as well
	auto response = ReadResponse(R"(RE
70AC
91OB
0 0 0 0 0 0 0 21 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 "imoen"OB
OB
2 0 0 0 0 0 0 0 0 0 0 0 ""OB
2 10 20 3 4"AR1000" "Bar" AC
RE
)");
	ASSERT_NE(response, nullptr);
	EXPECT_EQ(response->weight, 70);
	ASSERT_EQ(response->actions.size(), 1U);
	const auto& action = response->actions[0];
	EXPECT_EQ(action->actionID, 91);
	EXPECT_EQ(action->int0Parameter, 2);
	EXPECT_EQ(action->pointParameter, Point(10, 20));
	EXPECT_EQ(action->int1Parameter, 3);
	EXPECT_EQ(action->int2Parameter, 4);
	EXPECT_STREQ(action->string0Parameter.c_str(), "ar1000");
	EXPECT_STREQ(action->string1Parameter.c_str(), "bar");
	EXPECT_EQ(action->flags, uint32_t(ACF_PRECOMPILED));
	ASSERT_NE(action->objects[0], nullptr);
	EXPECT_EQ(action->objects[0]->objectFilters[0], PLAYER1);
	ASSERT_NE(action->objects[1], nullptr);
	EXPECT_STREQ(action->objects[1]->objectName.c_str(), "imoen");
	ASSERT_NE(action->objects[2], nullptr);
	EXPECT_EQ(action->objects[2]->objectFields[0], 2);
}

TEST_F(ParseBCSTest, ResponseActionsInOrder)
{
	// OpenDoor([ANYONE]), OpenDoor(Player1) and Wait(5)
	auto response = ReadResponse(R"(RE
100AC
143OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
0 0 0 0 0"" "" AC
AC
143OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 21 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
0 0 0 0 0"" "" AC
AC
63OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
5 0 0 0 0"" "" AC
RE
)");
	ASSERT_NE(response, nullptr);
	ASSERT_EQ(response->actions.size(), 3U);
	EXPECT_EQ(response->actions[0]->actionID, 143);
	EXPECT_EQ(response->actions[0]->flags, uint32_t(ACF_MISSING_OBJECT | ACF_PRECOMPILED));
	EXPECT_EQ(response->actions[1]->actionID, 143);
	EXPECT_EQ(response->actions[1]->flags, uint32_t(ACF_PRECOMPILED));
	EXPECT_EQ(response->actions[2]->actionID, 63);
	EXPECT_EQ(response->actions[2]->int0Parameter, 5);
	EXPECT_EQ(response->actions[2]->flags, uint32_t(ACF_PRECOMPILED));
}

TEST_F(ParseBCSTest, InvalidAction)
{
	const std::string rest = R"(OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
0 0 0 0 0"" "" AC
RE
)";
	auto response = ReadResponse("RE\n100AC\n" + std::to_string(MAX_ACTIONS - 1) + rest);
	ASSERT_NE(response, nullptr);
	ASSERT_EQ(response->actions.size(), 1U);
	EXPECT_EQ(response->actions[0]->actionID, MAX_ACTIONS - 1);

	// replaced by NoAction
	response = ReadResponse("RE\n100AC\n" + std::to_string(MAX_ACTIONS) + rest);
	ASSERT_NE(response, nullptr);
	ASSERT_EQ(response->actions.size(), 1U);
	EXPECT_EQ(response->actions[0]->actionID, 0);
}

TEST_F(ParseBCSTest, ResponseSetWeights)
{
	// the first response has no actions
	auto responseSet = ReadResponseSet(R"(RE
25RE
RE
75AC
63OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
OB
0 0 0 0 0 0 0 0 0 0 0 0 ""OB
5 0 0 0 0"" "" AC
RE
RS
)");
	ASSERT_NE(responseSet, nullptr);
	ASSERT_EQ(responseSet->responses.size(), 2U);
	EXPECT_EQ(responseSet->responses[0]->weight, 25);
	EXPECT_TRUE(responseSet->responses[0]->actions.empty());
	EXPECT_EQ(responseSet->responses[1]->weight, 75);
	EXPECT_EQ(responseSet->responses[1]->actions.size(), 1U);
}

TEST_F(ParseBCSTest, EmptyResponseSet)
{
	EXPECT_EQ(ReadResponseSet("RS\n"), nullptr);
}

TEST_F(ParseBCSTest, BlocksEndAtClosingSC)
{
	// a block after the closing SC is not part of the script
	auto stream = Open(WaitBlock("5") + WaitBlock("6") + "SC\n" + WaitBlock("7"));
	for (int time : { 5, 6 }) {
		auto block = ReadResponseBlock(stream.get());
		ASSERT_NE(block, nullptr);
		ASSERT_EQ(block->condition->triggers.size(), 1U);
		EXPECT_EQ(block->condition->triggers[0]->triggerID, 0x23);
		ASSERT_EQ(block->responseSet->responses.size(), 1U);
		ASSERT_EQ(block->responseSet->responses[0]->actions.size(), 1U);
		EXPECT_EQ(block->responseSet->responses[0]->actions[0]->int0Parameter, time);
	}
	EXPECT_EQ(ReadResponseBlock(stream.get()), nullptr);
}

TEST_F(ParseBCSTest, BlockWithoutTriggers)
{
	auto block = ReadResponseBlock(Open("CR\nCO\nCO\nRS\nRE\n100RE\nRS\nCR\n").get());
	ASSERT_NE(block, nullptr);
	EXPECT_EQ(block->condition, nullptr);
	EXPECT_NE(block->responseSet, nullptr);
}

TEST_F(ParseBCSTest, BlockWithoutResponses)
{
	auto block = ReadResponseBlock(Open("CR\nCO\nCO\nRS\nRS\nCR\n").get());
	ASSERT_NE(block, nullptr);
	EXPECT_EQ(block->responseSet, nullptr);
}

TEST_F(ParseBCSTest, IncompleteBlock)
{
	const std::string responses = "RS\nRE\n100RE\nRS\n";
	// no condition, no response set
	EXPECT_EQ(ReadResponseBlock(Open("CR\n" + responses + "CR\n").get()), nullptr);
	EXPECT_EQ(ReadResponseBlock(Open("CR\nXX\n" + responses + "CR\n").get()), nullptr);
	EXPECT_EQ(ReadResponseBlock(Open("CR\nCO\nCO\nCR\n").get()), nullptr);
	EXPECT_EQ(ReadResponseBlock(Open("CR\nCO\nCO\nXX\nCR\n").get()), nullptr);
	// only the opening line is wrong; the rest is fine, so nothing else can reject the block
	EXPECT_EQ(ReadResponseBlock(Open("CR\nXX\nCO\n" + responses + "CR\n").get()), nullptr);
	EXPECT_EQ(ReadResponseBlock(Open("CR\nCO\nCO\nXX\nRE\n100RE\nRS\nCR\n").get()), nullptr);
	// an invalid trigger is not the same as no triggers
	const std::string invalid = "TR\n" + std::to_string(MAX_TRIGGERS) + " 0 0 0 0 \"\" \"\" OB\n0 0 0 0 0 0 0 0 0 0 0 0 \"\"OB\nTR\n";
	EXPECT_EQ(ReadResponseBlock(Open("CR\nCO\n" + invalid + "CO\n" + responses + "CR\n").get()), nullptr);
	// not closed
	EXPECT_EQ(ReadResponseBlock(Open("CR\nCO\nCO\n" + responses).get()), nullptr);
	EXPECT_EQ(ReadResponseBlock(Open("CR\nCO\nCO\n" + responses + "SC\n").get()), nullptr);
}

TEST_F(ParseBCSTest, RunsBlocksWithoutTriggers)
{
	Game* game = core->GetGame();
	GameScript script("nocond", game);
	EXPECT_TRUE(script.Update());
	EXPECT_NE(game->GetNextAction(), nullptr);
	game->ClearActions();

	script.EvaluateAllBlocks(true);
	EXPECT_NE(game->GetNextAction(), nullptr);
	game->ClearActions();
}

TEST_F(ParseBCSTest, RunsBlocksWithoutResponses)
{
	Game* game = core->GetGame();
	GameScript script("noresp", game);
	// the block does nothing, but its condition is met, so later blocks would not be reached
	bool done = false;
	EXPECT_TRUE(script.Update(nullptr, &done));
	EXPECT_TRUE(done);
	script.EvaluateAllBlocks(true);
	script.EvaluateAllBlocks(false);
	EXPECT_EQ(game->GetNextAction(), nullptr);
}

TEST_F(ParseBCSTest, ChecksConditionsWithoutResponses)
{
	// the first two blocks check the same timer, which only works once; the first has no responses,
	// so only the third one, which has no condition, can do anything
	Game* game = core->GetGame();
	GameScript script("timer", game);
	game->StartTimer(7, 0);
	script.EvaluateAllBlocks(true);
	const auto action = game->GetNextAction();
	ASSERT_NE(action, nullptr);
	EXPECT_EQ(action->int0Parameter, 6);
	game->ClearActions();
}

TEST_F(ParseBCSTest, SkipsBlankLinesBeforeBlocks)
{
	// blank lines before both blocks and at the end, which has no closing SC;
	// only the second block has a true condition
	GameScript script("blanks", core->GetGame());
	EXPECT_TRUE(script.Update());
	core->GetGame()->ClearActions();
}
}

#endif
