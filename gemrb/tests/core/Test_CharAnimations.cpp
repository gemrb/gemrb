// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../includes/Platform.h"

#ifdef CAN_RUN_FULL_TESTS

	#include "LiveGameFixture.h"

	#include "../../core/CharAnimations.h"

	#include <gtest/gtest.h>

namespace GemRB {

class CharAnimationsTest : public LiveGameTest {
protected:
	ieDword gradients[7] { 1, 2, 3, 4, 5, 6, 7 };

	static Color Half(const Color& a, const Color& b)
	{
		return Color((a.r + b.r) / 2, (a.g + b.g) / 2, (a.b + b.b) / 2, 0xff);
	}
};

// bows are held in the left hand, all the other weapons in the right one
TEST_F(CharAnimationsTest, BowsAreDrawnInFrontOfTheBody)
{
	// is the weapon (1) drawn after the body (0)?
	auto isInFront = [](const CharAnimations& anims, unsigned char orient) {
		const int* order = anims.GetZOrder(orient);
		for (int i = 0; i < 4; i++) {
			if (order[i] == 0) return true;
			if (order[i] == 1) return false;
		}
		return false;
	};

	CharAnimations anims(0xc800, 0); // the eastern orientations are the mirrored western ones
	for (unsigned char orient = 0; orient < MAX_ORIENT; orient++) {
		anims.SetWeaponRef(AnimRef("S1"), false);
		bool side = orient > 3 && orient < 13;
		EXPECT_EQ(isInFront(anims, orient), !side) << int(orient);

		anims.SetWeaponRef(AnimRef("BW"), true);
		EXPECT_EQ(isInFront(anims, orient), orient != N) << int(orient);
	}
}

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

	RGBModifier& weaponMod = anims.ColorMods[8][RGBModifier::TINT];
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

	RGBModifier& weaponMod = anims.ColorMods[8][RGBModifier::ADD];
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

// pixels showing two materials at once have colours of their own: 8 for each pair, starting at 0x58
TEST_F(CharAnimationsTest, GradientPalettesMixPairsOfMaterials)
{
	const Palette pal = SetupPaperdollColours(gradients, 0);
	struct {
		size_t mixed, first, second;
	} pairs[] {
		{ 0x58, 0x04, 0x10 }, // metal and minor cloth, the first pair
		{ 0xa8, 0x10, 0x4c }, // minor cloth and hair
		{ 0xb0, 0x1c, 0x28 }, // major cloth and skin
		{ 0xf8, 0x40, 0x4c } // armor and hair, the last pair
	};

	for (const auto& pair : pairs) {
		for (size_t shade = 0; shade < 8; ++shade) {
			EXPECT_EQ(pal[pair.mixed + shade], Half(pal[pair.first + 2 + shade], pal[pair.second + 2 + shade]));
		}
	}

	// only the first one is transparent
	for (size_t i = 1; i < 256; ++i) {
		EXPECT_EQ(pal[i].a, 0xff) << "colour " << i;
	}
}

// a modification of one material changes its half of the mixed colours, but not the other
TEST_F(CharAnimationsTest, ColorModsApplyBeforeMixing)
{
	CharAnimations anims(0xc800, 0);
	anims.PartPalettes[PaletteType::MAIN] = MakeHolder<Palette>();

	RGBModifier& hairMod = anims.ColorMods[6][RGBModifier::TINT];
	hairMod.type = RGBModifier::TINT;
	hairMod.rgb = Color(0xff, 0, 0, 0xff);
	hairMod.speed = -1;
	anims.SetColors(gradients);
	ASSERT_TRUE(anims.ModPartPalettes[PaletteType::MAIN]);

	const Palette& plain = *anims.PartPalettes[PaletteType::MAIN];
	const Palette& pal = *anims.ModPartPalettes[PaletteType::MAIN];
	for (size_t shade = 0; shade < 8; ++shade) {
		const Color& hair = pal[0x4c + 2 + shade];
		EXPECT_EQ(hair.g, 0);
		EXPECT_EQ(pal[0xa8 + shade], Half(plain[0x10 + 2 + shade], hair)); // minor cloth and hair
		EXPECT_EQ(pal[0x58 + shade], plain[0x58 + shade]); // metal and minor cloth
	}
}

// a dark tint, a light one and a glow add up
TEST_F(CharAnimationsTest, ColorModsOfDifferentTypesAddUp)
{
	CharAnimations anims(0xc800, 0);
	anims.PartPalettes[PaletteType::MAIN] = MakeHolder<Palette>();

	const auto setMod = [&anims](unsigned int material, RGBModifier::Type type, uint8_t value) {
		RGBModifier& mod = anims.ColorMods[material][type];
		mod.type = type;
		mod.rgb = Color(value, value, value, 0xff);
		mod.speed = -1;
	};
	setMod(3, RGBModifier::ADD, 0x40); // skin
	setMod(3, RGBModifier::BRIGHTEN, 0x10); // twice as bright
	setMod(3, RGBModifier::TINT, 0x80);
	setMod(6, RGBModifier::TINT, 0x80); // hair
	anims.SetColors(gradients);
	ASSERT_TRUE(anims.ModPartPalettes[PaletteType::MAIN]);

	const Palette& plain = *anims.PartPalettes[PaletteType::MAIN];
	const Palette& pal = *anims.ModPartPalettes[PaletteType::MAIN];
	for (size_t shade = 0; shade < 12; ++shade) {
		int skin = plain[0x28 + shade].r / 2 * 2;
		EXPECT_EQ(pal[0x28 + shade].r, 255 - (((255 - skin) * (255 - 0x40)) >> 8));
		EXPECT_EQ(pal[0x4c + shade].r, plain[0x4c + shade].r / 2);
	}
}

// the light around the creature reaches everything but the glowing skin
TEST_F(CharAnimationsTest, GlowsStayBrightInTheDark)
{
	CharAnimations anims(0xc800, 0);
	anims.PartPalettes[PaletteType::MAIN] = MakeHolder<Palette>();
	RGBModifier& mod = anims.ColorMods[3][RGBModifier::ADD];
	mod.type = RGBModifier::ADD;
	mod.rgb = Color(0x40, 0x40, 0x40, 0xff);
	mod.speed = -1;
	anims.SetColors(gradients);

	const Color dark(0x80, 0x80, 0x80, 0xff);
	EXPECT_FALSE(anims.SetLight(dark));
	anims.lastModUpdate = GetMilliseconds() - 100;
	anims.PulseRGBModifiers();
	EXPECT_TRUE(anims.SetLight(dark));
	ASSERT_TRUE(anims.ModPartPalettes[PaletteType::MAIN]);

	const Palette& plain = *anims.PartPalettes[PaletteType::MAIN];
	const Palette& pal = *anims.ModPartPalettes[PaletteType::MAIN];
	for (size_t shade = 0; shade < 12; ++shade) {
		EXPECT_EQ(pal[0x28 + shade].r, 255 - (((255 - plain[0x28 + shade].r) * (255 - 0x40)) >> 8));
		EXPECT_EQ(pal[0x4c + shade].r, plain[0x4c + shade].r / 2);
	}
}
}
#endif
