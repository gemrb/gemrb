// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// FIXME: remove once fixed, this is excluding non-linux build bots
#if defined(USE_OPENGL_BACKEND) || (!defined(__APPLE__) && !defined(WIN32))

	#include "LiveGameFixture.h"

	#include "../../core/CharAnimations.h"

	#include <gtest/gtest.h>

namespace GemRB {

class CharAnimationsTest : public LiveGameTest {
};

// each colour stat holds the body gradient in its lowest byte and the weapon,
// offhand and helmet gradients in the next three (see Actor::SetColor)
TEST_F(CharAnimationsTest, GearPartsUseTheirOwnColorBytes)
{
	CharAnimations anims(0xc800, 0); // CHMB1, recoloured from the colour stats
	for (auto type : { PaletteType::MAIN, PaletteType::MAIN_2, PaletteType::WEAPON, PaletteType::OFFHAND, PaletteType::HELMET }) {
		anims.PartPalettes[type] = MakeHolder<Palette>();
	}

	ieDword colors[7];
	for (auto& color : colors) {
		color = 0x04030201;
	}
	anims.SetColors(colors);

	EXPECT_EQ(*anims.PartPalettes[PaletteType::MAIN], SetupPaperdollColours(colors, 0));
	EXPECT_EQ(*anims.PartPalettes[PaletteType::MAIN_2], SetupPaperdollColours(colors, 0));
	EXPECT_EQ(*anims.PartPalettes[PaletteType::WEAPON], SetupPaperdollColours(colors, 1));
	EXPECT_EQ(*anims.PartPalettes[PaletteType::OFFHAND], SetupPaperdollColours(colors, 2));
	EXPECT_EQ(*anims.PartPalettes[PaletteType::HELMET], SetupPaperdollColours(colors, 3));
	EXPECT_NE(*anims.PartPalettes[PaletteType::WEAPON], *anims.PartPalettes[PaletteType::MAIN]);
}

// a colour modification at location 0x1_ (see Actor::SetColorMod) changes only the weapon
TEST_F(CharAnimationsTest, GearColorModsChangeTheirOwnPart)
{
	CharAnimations anims(0xc800, 0);
	for (auto type : { PaletteType::MAIN, PaletteType::MAIN_2, PaletteType::WEAPON, PaletteType::OFFHAND }) {
		anims.PartPalettes[type] = MakeHolder<Palette>();
	}

	RGBModifier& weaponMod = anims.ColorMods[8];
	weaponMod.type = RGBModifier::TINT;
	weaponMod.rgb = Color(0xff, 0, 0, 0xff);
	weaponMod.phase = 1;
	ieDword colors[7] {};
	anims.SetColors(colors);

	EXPECT_TRUE(anims.ModPartPalettes[PaletteType::WEAPON]);
	EXPECT_FALSE(anims.ModPartPalettes[PaletteType::MAIN]);
	EXPECT_FALSE(anims.ModPartPalettes[PaletteType::MAIN_2]);
	EXPECT_FALSE(anims.ModPartPalettes[PaletteType::OFFHAND]);

	// once it expires, the weapon palette is the one to refresh
	for (bool& change : anims.change) {
		change = false;
	}
	weaponMod.phase = 0;
	anims.CheckColorMod();
	EXPECT_TRUE(anims.change[PaletteType::WEAPON]);
	EXPECT_FALSE(anims.change[PaletteType::MAIN]);
	EXPECT_FALSE(anims.change[PaletteType::MAIN_2]);
	EXPECT_FALSE(anims.change[PaletteType::OFFHAND]);
}

// a pulsing modification at location 0x1_ updates the weapon palette, so it is gone once the pulse ends
TEST_F(CharAnimationsTest, GearColorModPulseUpdatesItsOwnPart)
{
	CharAnimations anims(0xc800, 0);
	for (auto type : { PaletteType::MAIN, PaletteType::MAIN_2, PaletteType::WEAPON }) {
		anims.PartPalettes[type] = MakeHolder<Palette>();
	}

	RGBModifier& weaponMod = anims.ColorMods[8];
	weaponMod.type = RGBModifier::ADD;
	weaponMod.rgb = Color(0xff, 0, 0, 0);
	weaponMod.speed = 1;
	weaponMod.phase = 2;
	ieDword colors[7] {};
	anims.SetColors(colors);
	ASSERT_TRUE(anims.ModPartPalettes[PaletteType::WEAPON]);

	for (bool& change : anims.change) {
		change = false;
	}
	anims.lastModUpdate = 0;
	anims.PulseRGBModifiers();
	EXPECT_EQ(weaponMod.type, RGBModifier::NONE);
	EXPECT_FALSE(anims.ModPartPalettes[PaletteType::WEAPON]);
}
}
#endif
