// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Scriptable/PCStatStruct.h"

#include "Logging/Logging.h"

#include <algorithm>
#include <limits>
#include <string>

namespace GemRB {

void PCStatsStruct::IncrementChapter()
{
	KillsChapterXP = 0;
	KillsChapterCount = 0;
}

void PCStatsStruct::NotifyKill(ieDword xp, ieStrRef name)
{
	if (BestKilledXP <= xp) {
		BestKilledXP = xp;
		BestKilledName = name;
	}

	KillsTotalXP += xp;
	KillsChapterXP += xp;
	KillsTotalCount++;
	KillsChapterCount++;
}

//init quick weapon/item slots
void PCStatsStruct::SetQuickItemSlot(int idx, int slot, int headerindex)
{
	if (slot >= 0) {
		QuickItemSlots[idx] = (ieWord) slot;
	}
	QuickItemHeaders[idx] = (ieWord) headerindex;
}

void PCStatsStruct::InitQuickSlot(unsigned int which, ieWord slot, ieWord headerIndex)
{
	if (!which) {
		for (int i = 0; i < MAX_QUICKITEMSLOT; i++) {
			if (slot == QuickItemSlots[i]) {
				QuickItemHeaders[i] = headerIndex;
				return;
			}
		}

		for (int i = 0; i < MAX_QUICKWEAPONSLOT; i++) {
			if (slot == QuickWeaponSlots[i]) {
				QuickWeaponHeaders[i] = headerIndex;
				return;
			}
		}
		return;
	}

	//precalculate field values. Empty slots will get their ability header
	//initialized to the invalid value of 0xffff to stay binary compatible
	//with original
	ieWord slot2;
	ieWord header;

	if (slot == 0xffff) {
		slot2 = 0xffff;
		header = 0xffff;
	} else {
		slot2 = slot + 1;
		header = 0;
	}
	switch (which) {
		case ACT_QSLOT1:
			SetQuickItemSlot(0, slot, headerIndex);
			break;
		case ACT_QSLOT2:
			SetQuickItemSlot(1, slot, headerIndex);
			break;
		case ACT_QSLOT3:
			SetQuickItemSlot(2, slot, headerIndex);
			break;
		case ACT_QSLOT4:
			SetQuickItemSlot(3, slot, headerIndex);
			break;
		case ACT_QSLOT5:
			SetQuickItemSlot(4, slot, headerIndex);
			break;
		case ACT_IWDQITEM:
		case ACT_IWDQITEM + 1:
		case ACT_IWDQITEM + 2:
		case ACT_IWDQITEM + 3:
		case ACT_IWDQITEM + 4:
			/*	case ACT_IWDQITEM+5: // crashy from here on until we do do/use 9 quickslots
	case ACT_IWDQITEM+6:
	case ACT_IWDQITEM+7:
	case ACT_IWDQITEM+8:
	case ACT_IWDQITEM+9:*/
			SetQuickItemSlot(which - ACT_IWDQITEM, slot, headerIndex);
			break;
		case ACT_WEAPON1:
			QuickWeaponSlots[0] = slot;
			QuickWeaponHeaders[0] = header;
			QuickWeaponSlots[4] = slot2;
			QuickWeaponHeaders[4] = header;
			break;
		case ACT_WEAPON2:
			QuickWeaponSlots[1] = slot;
			QuickWeaponHeaders[1] = header;
			QuickWeaponSlots[5] = slot2;
			QuickWeaponHeaders[5] = header;
			break;
		case ACT_WEAPON3:
			QuickWeaponSlots[2] = slot;
			QuickWeaponHeaders[2] = header;
			QuickWeaponSlots[6] = slot2;
			QuickWeaponHeaders[6] = header;
			break;
		case ACT_WEAPON4:
			QuickWeaponSlots[3] = slot;
			QuickWeaponHeaders[3] = header;
			QuickWeaponSlots[7] = slot2;
			QuickWeaponHeaders[7] = header;
			break;
		default:
			Log(DEBUG, "PCSS", "InitQuickSlot: unknown which/slot {}/{}", which, slot);
	}
}

//returns both the inventory slot and the header index associated to a quickslot
void PCStatsStruct::GetSlotAndIndex(unsigned int which, ieWord& slot, ieWord& headerindex) const
{
	int idx;

	switch (which) {
		case ACT_QSLOT1:
			idx = 0;
			break;
		case ACT_QSLOT2:
			idx = 1;
			break;
		case ACT_QSLOT3:
			idx = 2;
			break;
		case ACT_QSLOT4:
			idx = 3;
			break;
		case ACT_QSLOT5:
			idx = 4;
			break;
		case ACT_IWDQITEM:
		case ACT_IWDQITEM + 1:
		case ACT_IWDQITEM + 2:
		case ACT_IWDQITEM + 3:
		case ACT_IWDQITEM + 4:
			/*	case ACT_IWDQITEM+5: // crashy from here on until we do do/use 9 quickslots
	case ACT_IWDQITEM+6:
	case ACT_IWDQITEM+7:
	case ACT_IWDQITEM+8:
	case ACT_IWDQITEM+9:*/
			idx = which - ACT_IWDQITEM;
			break;
		default:
			error("Core", "Unknown Quickslot accessed '{}'.", which);
	}
	slot = QuickItemSlots[idx];
	headerindex = QuickItemHeaders[idx];
}

//return the item extended header assigned to an inventory slot (the ability to use)
//only quickslots have this assignment, equipment items got all abilities available
int PCStatsStruct::GetHeaderForSlot(int slot) const
{
	for (int i = 0; i < MAX_QUICKITEMSLOT; i++) {
		if (QuickItemSlots[i] == slot) return (ieWordSigned) QuickItemHeaders[i];
	}

	for (int i = 0; i < MAX_QUICKWEAPONSLOT; i++) {
		if (QuickWeaponSlots[i] == slot) return (ieWordSigned) QuickWeaponHeaders[i];
	}
	return -1;
}

//register favourite weapon or spell
//method:
//there are MAX_FAVOURITES slots, each with a resref and an usage count
//the currently registered resref will always be stored somewhere, the question is just where
//if it is already known, just increase the usage count
//otherwise it replaces the least used entry (or fills an empty slot) with 1 usage
static void RegisterFavorite(PCStatsStruct::FavoriteList& favorites, const ResRef& fav) noexcept
{
	for (auto& pair : favorites) {
		if (fav != pair.first) continue;

		if (pair.second < std::numeric_limits<ieWord>::max()) {
			++pair.second;
		}
		return;
	}

	auto least = std::min_element(favorites.begin(), favorites.end(), [](const auto& lhs, const auto& rhs) {
		return lhs.second < rhs.second;
	});
	*least = std::make_pair(fav, 1);
}

void PCStatsStruct::RegisterFavourite(const ResRef& fav, Favourite what)
{
	switch (what) {
		case Favourite::Spell:
			return RegisterFavorite(FavouriteSpells, fav);
		case Favourite::Weapon:
			return RegisterFavorite(FavouriteWeapons, fav);
		default:
			Log(ERROR, "PCStatsStruct", "Illegal RegisterFavourite call: {}", what);
			return;
	}
}

std::string PCStatsStruct::GetStateString() const
{
	std::string str;
	str.reserve(MAX_PORTRAIT_ICONS);
	for (const auto& state : States) {
		if (state.enabled) {
			str.push_back(state.state + 66);
		}
	}
	return str;
}

void PCStatsStruct::EnableState(state_t icon)
{
	for (auto& state : States) {
		if (state.state == InvalidState) {
			state.state = icon;
			state.enabled = true;
			return;
		} else if (state.state == icon) {
			state.enabled = true;
			return;
		}
	}
}

void PCStatsStruct::DisableState(state_t icon)
{
	for (auto& state : States) {
		if (state.state == icon) {
			state.enabled = false;
			return;
		}
	}
}

}
