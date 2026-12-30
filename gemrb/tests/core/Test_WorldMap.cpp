// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "LiveGameFixture.h"

	#include "../../core/WorldMap.h"

	#include <gtest/gtest.h>

namespace GemRB {

class WorldMapTest : public LiveGameTest {
public:
	WorldMap map;

	void AddArea(const ResRef& name, ieDword firstLink, ieDword linkCount)
	{
		WMPAreaEntry ae;
		ae.AreaName = name;
		ae.AreaResRef = name;
		ae.SetAreaStatus(WMP_ENTRY_VISIBLE | WMP_ENTRY_ACCESSIBLE, BitOp::SET);
		for (WMPDirection dir : EnumIterator<WMPDirection>()) {
			ae.AreaLinksIndex[dir] = firstLink;
			ae.AreaLinksCount[dir] = linkCount;
		}
		map.AddAreaEntry(std::move(ae));
	}

	void AddLink(ieDword to, const ieVariable& entrance, ieDword distance)
	{
		WMPAreaLink al {};
		al.AreaIndex = to;
		al.DestEntryPoint = entrance;
		al.DistanceScale = distance;
		al.EncounterChance = 20;
		map.AddAreaLink(std::move(al));
	}

	// get ambushed between the first two areas and look around
	void Ambush()
	{
		map.SetEncounterArea("ar9900", map.GetLink("ar0001", "ar0002"));
		ASSERT_NE(map.GetArea("ar9900"), nullptr);
		map.CalculateDistances("ar9900", WMPDirection::NORTH);
	}

	void ExpectTravel(const ResRef& to, const ieVariable& entrance, int distance)
	{
		bool encounter = true;
		const WMPAreaLink* link = map.GetEncounterLink(to, encounter);
		ASSERT_NE(link, nullptr);
		EXPECT_EQ(link->DestEntryPoint, entrance);
		EXPECT_EQ(map.GetDistance(to), distance);
		EXPECT_FALSE(encounter);
	}
};

TEST_F(WorldMapTest, NoEncounterLinkFromUnmappedArea)
{
	AddArea("ar0001", 0, 0);
	ASSERT_EQ(map.CalculateDistances("ar9999", WMPDirection::EAST), -1);

	bool encounter = false;
	EXPECT_EQ(map.GetEncounterLink("ar0001", encounter), nullptr);
}

TEST_F(WorldMapTest, EncounterAreaLeadsBothWays)
{
	AddArea("ar0001", 0, 1);
	AddArea("ar0002", 1, 1);
	AddLink(1, "onward", 4);
	AddLink(0, "back", 6);

	ASSERT_NO_FATAL_FAILURE(Ambush());
	ExpectTravel("ar0002", "onward", 8);
	ExpectTravel("ar0001", "back", 12);

	map.ClearEncounterArea();
	EXPECT_EQ(map.GetArea("ar9900"), nullptr);
	EXPECT_EQ(map.GetLinkCount(), 2);
}

TEST_F(WorldMapTest, EncounterAreaOnOneWayRoute)
{
	AddArea("ar0001", 0, 1);
	AddArea("ar0002", 1, 0);
	AddLink(1, "onward", 4);

	ASSERT_NO_FATAL_FAILURE(Ambush());
	ExpectTravel("ar0002", "onward", 8);
	EXPECT_EQ(map.GetDistance("ar0001"), -1);

	map.ClearEncounterArea();
	EXPECT_EQ(map.GetArea("ar9900"), nullptr);
	EXPECT_EQ(map.GetLinkCount(), 1);
}

}

#endif
