// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// FIXME: remove once fixed, this is excluding non-linux build bots
#if defined(USE_OPENGL_BACKEND) || (!defined(__APPLE__) && !defined(WIN32))

	#include "LiveGameFixture.h"

	#include "../../core/GUI/GameControl.h"
	#include "../../core/Game.h"
	#include "../../core/GlobalTimer.h"
	#include "../../core/Map.h"

	#include <chrono>
	#include <gtest/gtest.h>
	#include <thread>

namespace GemRB {

// GlobalTimer runs on the wall clock, so these tests update a timer the way the main loop
// does and check the lengths against the time that really passed. A step never covers more
// ticks than have elapsed, so a fade or shake of n ticks can't end before about n tick lengths.
class GlobalTimerTest : public LiveGameTest {
protected:
	GlobalTimer timer;
	tick_t interval = 0;

	static constexpr tick_t timeLimit = 5000;

	static void SetUpTestSuite()
	{
		LiveGameTest::SetUpTestSuite();

		// the timer only fades and shakes with an area loaded
		Game* game = core->GetGame();
		game->GetMap(game->CurrentArea, true);
		// start of an hour, so the few ticks these tests advance never reach the hourly
		// clock update, which needs the GUI script engine
		game->GameTime = core->Time.hour_size;
	}

	void SetUp() override
	{
		ASSERT_NE(core->GetGame()->GetCurrentArea(), nullptr);
		interval = 1000 / core->Time.ticksPerSec;
		// the first update only records the start time
		timer.Update();
	}

	static void Wait(tick_t ms)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(ms));
	}

	// update several times per tick until the fade and the shake are over; returns the time it took
	tick_t RunUntilIdle()
	{
		tick_t start = GetMilliseconds();
		tick_t elapsed = 0;
		while ((timer.IsFading() || timer.ViewportIsMoving()) && elapsed < timeLimit) {
			Wait(interval / 4);
			timer.Update();
			elapsed = GetMilliseconds() - start;
		}
		return elapsed;
	}

	// without a WindowManager there is no fade alpha to read, so the fallback's countdown is
	// read directly; it counts fade steps, not ticks, so it is stepped by hand
	tick_t FadeOutFallback() const { return timer.fadeOutFallback; }
	void FadeStep(ieDword count) { timer.DoFadeStep(count); }
};

TEST_F(GlobalTimerTest, FadeToColorLastsItsLength)
{
	constexpr tick_t length = 12;
	timer.SetFadeToColor(length);
	EXPECT_TRUE(timer.IsFading());

	tick_t elapsed = RunUntilIdle();
	EXPECT_FALSE(timer.IsFading());
	EXPECT_GE(elapsed, (length - 1) * interval);
}

TEST_F(GlobalTimerTest, FadeFromColorLastsItsLength)
{
	constexpr tick_t length = 12;
	timer.SetFadeFromColor(length);
	EXPECT_TRUE(timer.IsFading());

	tick_t elapsed = RunUntilIdle();
	EXPECT_FALSE(timer.IsFading());
	EXPECT_GE(elapsed, (length - 1) * interval);
}

TEST_F(GlobalTimerTest, FadeToThenFromColor)
{
	timer.SetFadeToColor(6);
	RunUntilIdle();
	EXPECT_FALSE(timer.IsFading());

	timer.SetFadeFromColor(6);
	EXPECT_TRUE(timer.IsFading());
	RunUntilIdle();
	EXPECT_FALSE(timer.IsFading());
}

// frame hitches longer than the whole fade must end it, not leave it running forever;
// the second one is longer than the first, as the one that used to wrap the counter around
TEST_F(GlobalTimerTest, FadeFromColorSurvivesHitches)
{
	constexpr tick_t length = 3;
	timer.SetFadeFromColor(length);

	Wait((length + 2) * interval);
	timer.Update();
	Wait(2 * (length + 2) * interval);
	timer.Update();

	RunUntilIdle();
	EXPECT_FALSE(timer.IsFading());
}

// the same for a fade to color
TEST_F(GlobalTimerTest, FadeToColorSurvivesHitches)
{
	constexpr tick_t length = 3;
	timer.SetFadeToColor(length);

	Wait((length + 2) * interval);
	timer.Update();
	EXPECT_FALSE(timer.IsFading());
}

// a fade to color with no fade from color after it is undone after FADE_RESET steps
TEST_F(GlobalTimerTest, FadeToColorFallback)
{
	const tick_t reset = core->Time.fade_reset;
	ASSERT_GT(reset, 1);

	constexpr tick_t length = 3;
	timer.SetFadeToColor(length);
	EXPECT_EQ(FadeOutFallback(), reset);

	// the fallback doesn't run down while the fade to color is going
	for (tick_t i = 0; i < length; ++i) {
		FadeStep(1);
		EXPECT_EQ(FadeOutFallback(), reset);
	}
	EXPECT_FALSE(timer.IsFading());

	// then it counts down once per step and fires at 0
	for (tick_t i = 1; i < reset; ++i) {
		FadeStep(1);
	}
	EXPECT_EQ(FadeOutFallback(), 1);
	FadeStep(1);
	EXPECT_EQ(FadeOutFallback(), 0);

	// a fade from color cancels it
	timer.SetFadeToColor(length);
	timer.SetFadeFromColor(length);
	EXPECT_EQ(FadeOutFallback(), 0);
}

TEST_F(GlobalTimerTest, ScreenShakeLastsItsLength)
{
	const GameControl* gc = core->GetGameControl();
	ASSERT_NE(gc, nullptr);
	Point origin = gc->Viewport().origin;

	constexpr int length = 12;
	timer.SetScreenShake(Point(8, 8), length);
	EXPECT_TRUE(timer.ViewportIsMoving());

	tick_t elapsed = RunUntilIdle();
	EXPECT_FALSE(timer.ViewportIsMoving());
	EXPECT_GE(elapsed, (length - 1) * interval);
	// the shake is relative to where the viewport was, so it ends back there
	EXPECT_EQ(gc->Viewport().origin, origin);
}

// scripts and game time stop while fading and go on once the fade is over
TEST_F(GlobalTimerTest, GameTimeStopsWhileFading)
{
	const Game* game = core->GetGame();
	// long enough that a slow sleep below doesn't end it already
	timer.SetFadeFromColor(30);

	Wait(2 * interval);
	EXPECT_FALSE(timer.Update());
	EXPECT_TRUE(timer.IsFading());
	ieDword gameTime = game->GameTime;

	RunUntilIdle();
	EXPECT_EQ(game->GameTime, gameTime + 1);

	Wait(2 * interval);
	EXPECT_TRUE(timer.Update());
	EXPECT_EQ(game->GameTime, gameTime + 2);
}

}

#endif
