// SPDX-FileCopyrightText: 2027 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../core/Scriptable/PCStatStruct.h"

#include <gtest/gtest.h>

namespace GemRB {

static int UsageCount(const PCStatsStruct& stats, const ResRef& ref)
{
	for (const auto& pair : stats.FavouriteWeapons) {
		if (pair.first == ref) return pair.second;
	}
	return 0;
}

static void Use(PCStatsStruct& stats, const ResRef& ref, int times)
{
	for (int i = 0; i < times; i++) {
		stats.RegisterFavourite(ref, Favourite::Weapon);
	}
}

TEST(PCStatStruct_Test, RunnerUpSurvivesOtherWeapons)
{
	PCStatsStruct stats;
	Use(stats, "MACE", 50);
	Use(stats, "FLAIL", 40);
	Use(stats, "SLING", 1);
	Use(stats, "CLUB", 1);
	// the list is full now, so this can only replace one of the least used
	Use(stats, "STAFF", 1);
	EXPECT_EQ(UsageCount(stats, "FLAIL"), 40);

	Use(stats, "FLAIL", 20);
	EXPECT_EQ(UsageCount(stats, "FLAIL"), 60);
	EXPECT_EQ(UsageCount(stats, "MACE"), 50);
	EXPECT_EQ(UsageCount(stats, "STAFF"), 1);
}

}
