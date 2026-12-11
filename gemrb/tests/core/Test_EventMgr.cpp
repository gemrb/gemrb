// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../core/GUI/EventMgr.h"

#include <gtest/gtest.h>

namespace GemRB {

TEST(EventMgrTest, UnRegisterHotKeyCallbackKeepsOthersOnTheKey)
{
	int firstCalls = 0;
	int secondCalls = 0;
	const auto first = [&firstCalls](const Event&) {
		++firstCalls;
		return false;
	};
	const auto second = [&secondCalls](const Event&) {
		++secondCalls;
		return false;
	};

	EventMgr::HotKeyId firstId = EventMgr::RegisterHotKeyCallback(first, 'q');
	EventMgr::HotKeyId secondId = EventMgr::RegisterHotKeyCallback(second, 'q');
	EXPECT_NE(firstId, 0U);
	EXPECT_NE(secondId, 0U);
	EXPECT_NE(firstId, secondId);

	EventMgr::UnRegisterHotKeyCallback(firstId, 'q');
	EventMgr eventMgr;
	eventMgr.DispatchEvent(EventMgr::CreateKeyEvent('q', true));
	EXPECT_EQ(firstCalls, 0);
	EXPECT_EQ(secondCalls, 1);

	EventMgr::UnRegisterHotKeyCallback(secondId, 'q');
	eventMgr.DispatchEvent(EventMgr::CreateKeyEvent('q', true));
	EXPECT_EQ(secondCalls, 1);
}

TEST(EventMgrTest, RegisterHotKeyCallbackRejectsControlKeys)
{
	EXPECT_EQ(EventMgr::RegisterHotKeyCallback([](const Event&) { return true; }, '\t'), 0U);
}

}
