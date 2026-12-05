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

}
#endif
