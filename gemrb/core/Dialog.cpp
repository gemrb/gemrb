// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Dialog.h"

#include "ie_stats.h"

#include "Interface.h"
#include "RNG.h"

#include "GameScript/GameScript.h"
#include "Scriptable/Actor.h"
#include "Scriptable/Scriptable.h"

namespace GemRB {

enum BlitFlags : uint32_t;

ieStrRef DialogTransition::GetReplyStrRef(const Actor& speaker) const
{
	// Custom strings and biographies belong to the main table's override.
	if (textStrRef >= ieStrRef::OVERRIDE_START || (textStrRef >= ieStrRef::BIO_START && textStrRef <= ieStrRef::BIO_END)) {
		return textStrRef;
	}
	if (core->strings2 && core->HasFeature(GFFlags::RULES_3ED) && speaker.GetStat(IE_SEX) == SEX_FEMALE) {
		return textStrRef | ieStrRef::ALTREF;
	}
	return textStrRef;
}

Holder<DialogState> Dialog::GetState(unsigned int index) const
{
	if (index >= TopLevelCount) {
		return nullptr;
	}
	return initialStates[index];
}

int Dialog::FindFirstState(Scriptable* target) const
{
	for (unsigned int i = 0; i < TopLevelCount; i++) {
		const Holder<Condition> cond = GetState(Order[i])->condition;
		if (cond && cond->Evaluate(target)) {
			return Order[i];
		}
	}
	return -1;
}

int Dialog::FindRandomState(Scriptable* target) const
{
	unsigned int max = TopLevelCount;
	if (!max) return -1;
	unsigned int pick = RAND(0u, max - 1);
	for (unsigned int i = pick; i < max; i++) {
		const Holder<Condition> cond = GetState(i)->condition;
		if (cond && cond->Evaluate(target)) {
			return i;
		}
	}
	for (unsigned int i = 0; i < pick; i++) {
		const Holder<Condition> cond = GetState(i)->condition;
		if (cond && cond->Evaluate(target)) {
			return i;
		}
	}
	return -1;
}

}
