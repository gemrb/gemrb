// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// FIXME: remove once fixed, this is excluding non-linux build bots
#if defined(USE_OPENGL_BACKEND) || (!defined(__APPLE__) && !defined(WIN32))

	#include "LiveGameFixture.h"

	#include "../../core/Spellbook.h"

	#include <gtest/gtest.h>

namespace GemRB {

class SpellbookTest : public LiveGameTest {
protected:
	// one memorized, castable (Flags = 1) spell at the given book type and level
	static void AddMemorized(Spellbook& book, int type, unsigned int level, const char* spell)
	{
		CRESpellMemorization* sm = book.GetSpellMemorization(type, level); // creates the level if needed
		ASSERT_NE(sm, nullptr);
		sm->SlotCount = sm->SlotCountWithBonus = 1;
		auto ms = MakeHolder<CREMemorizedSpell>();
		ms->SpellResRef = ResRef(spell);
		ms->Flags = 1;
		sm->memorizedSpells.push_back(std::move(ms));
	}
};

// DepleteSpell(type, page, slot) must deplete the spell at that book type and level,
// not the one at the swapped indices (type = page, level = type)
TEST_F(SpellbookTest, DepleteSpellByTypePageSlotUsesThatTypeAndLevel)
{
	Spellbook book;
	// a wizard spell at level 1 (page 0) and a priest spell at level 2 (page 1):
	// swapped indices for (wizard, page 0) would land on (priest, page 1)
	AddMemorized(book, IE_SPELL_TYPE_PRIEST, 0, "SPPR101");
	AddMemorized(book, IE_SPELL_TYPE_PRIEST, 1, "SPPR201");
	AddMemorized(book, IE_SPELL_TYPE_WIZARD, 0, "SPWI101");

	EXPECT_TRUE(book.DepleteSpell(IE_SPELL_TYPE_WIZARD, 0, 0));

	const CREMemorizedSpell* wizard = book.GetMemorizedSpell(IE_SPELL_TYPE_WIZARD, 0, 0);
	const CREMemorizedSpell* priest = book.GetMemorizedSpell(IE_SPELL_TYPE_PRIEST, 1, 0);
	ASSERT_NE(wizard, nullptr);
	ASSERT_NE(priest, nullptr);
	EXPECT_EQ(wizard->Flags, 0u) << "the wizard spell should be depleted";
	EXPECT_EQ(priest->Flags, 1u) << "the priest spell should be untouched";
}

TEST_F(SpellbookTest, DepleteSpellByTypePageSlotRejectsMissingPageAndSlot)
{
	Spellbook book;
	AddMemorized(book, IE_SPELL_TYPE_WIZARD, 0, "SPWI101");

	EXPECT_FALSE(book.DepleteSpell(IE_SPELL_TYPE_WIZARD, 1, 0)); // no level 2 wizard spells
	EXPECT_FALSE(book.DepleteSpell(IE_SPELL_TYPE_WIZARD, 0, 1)); // only one memorized spell
	EXPECT_EQ(book.GetMemorizedSpell(IE_SPELL_TYPE_WIZARD, 0, 0)->Flags, 1u);
}

}

#endif
