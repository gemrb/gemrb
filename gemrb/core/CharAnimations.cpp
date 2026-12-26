// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "CharAnimations.h"

#include "AnimationFactory.h"
#include "DataFileMgr.h"
#include "Game.h"
#include "GameData.h"
#include "Interface.h"
#include "Palette.h"
#include "RNG.h"

#include "Logging/Logging.h"

namespace GemRB {

static const int zOrder_TwoPiece[2] = { 1, 0 };

static const int zOrder_Mirror16[16][4] = {
	{ 0, 3, 2, 1 },
	{ 0, 3, 2, 1 },
	{ 0, 3, 1, 2 },
	{ 0, 3, 1, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 0, 3, 1, 2 },
	{ 0, 3, 1, 2 },
	{ 0, 3, 2, 1 }
};

static const int zOrder_8[8][4] = {
	{ 0, 3, 2, 1 },
	{ 0, 3, 1, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 2, 0, 3 },
	{ 1, 2, 0, 3 },
	{ 2, 0, 3, 1 },
	{ 2, 0, 3, 1 },
	{ 2, 0, 3, 1 }
};

// for weapons that are held in the left hand (bows)
static const int zOrder_8Left[8][4] = {
	{ 0, 3, 2, 1 },
	{ 0, 3, 2, 1 },
	{ 0, 3, 2, 1 },
	{ 0, 3, 2, 1 },
	{ 1, 2, 0, 3 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 },
	{ 1, 0, 3, 2 }
};

struct EquipResRefData {
	ResRef Suffix;
	unsigned char Cycle;
};

CharAnimations::AvatarTableLoader::AvatarTableLoader() noexcept
{
	AutoTable Avatars = gamedata->LoadTable("avatars");
	if (!Avatars) {
		error("CharAnimations", "A critical animation file is missing!");
	}
	TableMgr::index_t AvatarsCount = Avatars->GetRowCount();
	table.resize(AvatarsCount);
	const DataFileMgr* resdata = core->GetResDataINI();
	for (TableMgr::index_t i = 0; i < AvatarsCount; ++i) {
		table[i].AnimID = strtounsigned<unsigned int>(Avatars->GetRowName(i).c_str());
		table[i].Prefixes[0] = Avatars->QueryField(i, AV_PREFIX1);
		table[i].Prefixes[1] = Avatars->QueryField(i, AV_PREFIX2);
		table[i].Prefixes[2] = Avatars->QueryField(i, AV_PREFIX3);
		table[i].Prefixes[3] = Avatars->QueryField(i, AV_PREFIX4);
		table[i].AnimationType = Avatars->QueryFieldUnsigned<ieByte>(i, AV_ANIMTYPE);
		table[i].CircleSize = Avatars->QueryFieldUnsigned<ieByte>(i, AV_CIRCLESIZE);
		table[i].PaletteType = Avatars->QueryField(i, AV_USE_PALETTE);

		char size = Avatars->QueryField(i, AV_SIZE)[0];
		if (size == '*') {
			size = 0;
		}
		table[i].Size = size;

		for (unsigned char j = 0; j < MAX_ANIMS; j++) {
			table[i].StanceOverride[j] = j;
		}

		if (resdata) {
			std::string section = fmt::to_string(i);
			auto lookup = resdata->find(section);
			if (lookup == resdata->end() || lookup->size() == 0) continue;

			float walkscale = resdata->GetKeyAsFloat(section, "walkscale", 0.0f);
			if (walkscale != 0.0f) table[i].WalkScale = (int) (1000.0f / walkscale);
			float runscale = resdata->GetKeyAsFloat(section, "runscale", 0.0f);
			if (runscale != 0.0f) table[i].RunScale = (int) (1000.0f / runscale);
			table[i].Bestiary = resdata->GetKeyAsInt(section, "bestiary", -1);
		}
	}

	std::sort(table.begin(), table.end(), [](const AvatarStruct& a, const AvatarStruct& b) {
		return a.AnimID < b.AnimID;
	});

	// Not all monsters in the style of iwd have pictures of casting, shooting and more than one attack.
	// In the iwds the last digit of their id tells (1: sp and ca, 2: a4, 4: a3, 8: a2), but not in bg2, so look for the files.
	// The few exceptions are in stances.2da.
	const bool iwd = core->HasFeature(GFFlags::IWD_REST_SPAWNS) || core->HasFeature(GFFlags::RULES_3ED);
	for (auto& row : table) {
		if (row.AnimationType != IE_ANI_TWO_FILES_3 && row.AnimationType != IE_ANI_TWO_FILES_3B && row.AnimationType != IE_ANI_TWO_FILES_3C) continue;

		const auto missing = [&row](StringView suffix) {
			return !gamedata->Exists(fmt::format("{}{}", row.Prefixes[0], suffix), IE_BAM_CLASS_ID, true);
		};
		const unsigned char casting = iwd ? IE_ANI_AWAKE : IE_ANI_READY;
		if (missing("sp")) row.StanceOverride[IE_ANI_CAST] = casting;
		if (missing("ca")) row.StanceOverride[IE_ANI_CONJURE] = casting;
		if (missing("a4")) row.StanceOverride[IE_ANI_SHOOT] = IE_ANI_READY;
		// the second and the third attack are the other way round in the iwds
		if (missing(StringView(iwd ? "a3" : "a2"))) row.StanceOverride[IE_ANI_ATTACK_BACKSLASH] = IE_ANI_ATTACK_SLASH;
		if (missing(StringView(iwd ? "a2" : "a3"))) {
			row.StanceOverride[IE_ANI_ATTACK_JAB] = IE_ANI_ATTACK_SLASH;
			if (!iwd) row.StanceAlternative[IE_ANI_ATTACK_JAB] = IE_ANI_ATTACK_BACKSLASH;
		}
	}

	AutoTable blood = gamedata->LoadTable("bloodclr");
	if (blood) {
		TableMgr::index_t rows = blood->GetRowCount();
		for (TableMgr::index_t i = 0; i < rows; ++i) {
			char value = 0;
			unsigned int flags = 0;
			unsigned int rmin = 0;
			unsigned int rmax = 0xffff;

			valid_signednumber(blood->QueryField(i, 0).c_str(), value);
			valid_unsignednumber(blood->QueryField(i, 1).c_str(), rmin);
			valid_unsignednumber(blood->QueryField(i, 2).c_str(), rmax);
			valid_unsignednumber(blood->QueryField(i, 3).c_str(), flags);
			if (rmin > rmax || rmax > 0xffff) {
				Log(ERROR, "CharAnimations", "Invalid bloodclr entry: {:#x} {:#x}-{:#x} ", value, rmin, rmax);
				continue;
			}
			for (auto& row : table) {
				if (rmax < row.AnimID) break;
				if (rmin > row.AnimID) continue;
				row.BloodColor = value;
				row.Flags = flags;
			}
		}
	}

	AutoTable walk = gamedata->LoadTable("walksnd");
	if (walk) {
		TableMgr::index_t rows = walk->GetRowCount();
		for (TableMgr::index_t i = 0; i < rows; ++i) {
			ResRef value;
			unsigned int rmin = 0;
			unsigned int rmax = 0xffff;
			ieByte range = 0;

			value = walk->QueryField(i, 0);
			valid_unsignednumber(walk->QueryField(i, 1).c_str(), rmin);
			valid_unsignednumber(walk->QueryField(i, 2).c_str(), rmax);
			valid_unsignednumber(walk->QueryField(i, 3).c_str(), range);
			if (IsStar(value)) {
				value.Reset();
				range = 0;
			}
			if (rmin > rmax || rmax > 0xffff) {
				Log(ERROR, "CharAnimations", "Invalid walksnd entry: {:#x} {:#x}-{:#x} ", range, rmin, rmax);
				continue;
			}
			for (auto& row : table) {
				if (rmax < row.AnimID) break;
				if (rmin > row.AnimID) continue;
				row.WalkSound = value;
				row.WalkSoundCount = range;
			}
		}
	}

	AutoTable stances = gamedata->LoadTable("stances", true);
	if (stances) {
		TableMgr::index_t rows = stances->GetRowCount();
		for (TableMgr::index_t i = 0; i < rows; i++) {
			unsigned int id = 0;
			unsigned int s1 = 0;
			unsigned int s2 = 0;
			unsigned int s3 = 0; // optional
			valid_unsignednumber(stances->GetRowName(i).c_str(), id);
			valid_unsignednumber(stances->QueryField(i, 0).c_str(), s1);
			valid_unsignednumber(stances->QueryField(i, 1).c_str(), s2);
			valid_unsignednumber(stances->QueryField(i, 2).c_str(), s3);

			if (s1 >= MAX_ANIMS || s2 >= MAX_ANIMS || s3 >= MAX_ANIMS) {
				Log(ERROR, "CharAnimations", "Invalid stances entry: {:#x} {} {} {}", id, s1, s2, s3);
				continue;
			}

			for (auto& row : table) {
				if (id < row.AnimID) break;
				if (id == row.AnimID) {
					row.StanceOverride[s1] = static_cast<unsigned char>(s2);
					row.StanceAlternative[s1] = static_cast<unsigned char>(s3);
					break;
				}
			}
		}
	}

	AutoTable avatarShadows = gamedata->LoadTable("shadows");
	if (avatarShadows) {
		TableMgr::index_t rows = avatarShadows->GetRowCount();
		for (TableMgr::index_t i = 0; i < rows; ++i) {
			unsigned int id = 0;
			valid_unsignednumber(avatarShadows->GetRowName(i).c_str(), id);

			for (auto& row : table) {
				if (id < row.AnimID) break;
				if (id == row.AnimID) {
					row.ShadowAnimation = avatarShadows->QueryField(i, 0);
					break;
				}
			}
		}
	}

	AutoTable wingBuffet = gamedata->LoadTable("wingbuff");
	if (wingBuffet) {
		TableMgr::index_t rows = wingBuffet->GetRowCount();
		for (TableMgr::index_t i = 0; i < rows; ++i) {
			unsigned int id = 0;
			unsigned int flags = wingBuffet->QueryFieldUnsigned<unsigned int>(i, 0);
			valid_unsignednumber(wingBuffet->GetRowName(i).c_str(), id);

			for (auto& row : table) {
				if (id < row.AnimID) break;
				if (id == row.AnimID) {
					row.Flags |= flags;
					break;
				}
			}
		}
	}
}

size_t CharAnimations::GetAvatarsCount()
{
	return AvatarTableLoader::Get().size();
}

const AvatarStruct& CharAnimations::GetAvatarStruct(size_t RowNum)
{
	return AvatarTableLoader::Get()[RowNum];
}

unsigned int CharAnimations::GetAnimationID() const
{
	if (AvatarsRowNum == ~0u) return 0;
	return AvatarTable[AvatarsRowNum].AnimID;
}

int CharAnimations::GetCircleSize() const
{
	if (AvatarsRowNum == ~0u) return -1;
	return AvatarTable[AvatarsRowNum].CircleSize;
}

static const ResRef EmptyRef;
const ResRef& CharAnimations::GetPaletteType() const
{
	if (AvatarsRowNum == ~0U) return EmptyRef;
	return AvatarTable[AvatarsRowNum].PaletteType;
}

int CharAnimations::GetAnimType() const
{
	if (AvatarsRowNum == ~0u) return -1;
	return AvatarTable[AvatarsRowNum].AnimationType;
}

char CharAnimations::GetSize() const
{
	if (AvatarsRowNum == ~0u) return 0;
	return AvatarTable[AvatarsRowNum].Size;
}

int CharAnimations::GetBloodColor() const
{
	if (AvatarsRowNum == ~0u) return 0;
	return AvatarTable[AvatarsRowNum].BloodColor;
}

unsigned int CharAnimations::GetFlags() const
{
	if (AvatarsRowNum == ~0u) return 0;
	return AvatarTable[AvatarsRowNum].Flags;
}

unsigned char CharAnimations::MaybeOverrideStance(unsigned char stance) const
{
	if (AvatarsRowNum == ~0u) return stance;
	const AvatarStruct& row = AvatarTable[AvatarsRowNum];
	const unsigned char alternative = useAlternative ? row.StanceAlternative[stance] : 0;
	return row.StanceOverride[alternative ? alternative : stance];
}
/*
 * For some actors (Arundel, FFG, fire giants) a new stance requires a
 * different palette to use. The same goes for the weapons they hold, if these have colors of their own.
 */
void CharAnimations::MaybeUpdatePalette(PaletteType type, const Animation& anim)
{
	if (previousStanceID != stanceID && GetAnimType() != IE_ANI_TWO_PIECE) {
		// Test if the palette in question is actually different to the one loaded.
		Holder<Palette> palette = anim.GetFrame(0)->GetPalette();
		if (!PartPalettes[type] || *PartPalettes[type] != *palette) {
			PaletteResRef[UnderType(type)].Reset();

			if (palette) PartPalettes[type] = MakeHolder<Palette>(*palette);
			SetupColors(type);
		}
	}
}

// the weapons of some monsters have pictures of their own, which are not dyed
bool CharAnimations::HasOwnWeapons() const
{
	switch (GetAnimType()) {
		case IE_ANI_CODE_MIRROR_2:
		case IE_ANI_CODE_MIRROR_3:
		case IE_ANI_TWO_FILES_3:
		case IE_ANI_TWO_FILES_3B:
			return true;
		default:
			return false;
	}
}

// do they have pictures of getting up or do they play their fall backwards?
bool CharAnimations::HasGetUpAnimation() const
{
	switch (GetAnimType()) {
		case IE_ANI_TWO_FILES_3:
		case IE_ANI_TWO_FILES_3B:
		case IE_ANI_TWO_FILES_3C:
		case IE_ANI_TWO_FILES_5:
		case IE_ANI_TWO_PIECE:
			return true;
		default:
			return GetAnimType() >= IE_ANI_PST_ANIMATION_1;
	}
}

const ResRef& CharAnimations::GetWalkSound() const
{
	if (AvatarsRowNum == ~0U) return EmptyRef;
	return AvatarTable[AvatarsRowNum].WalkSound;
}

int CharAnimations::GetWalkSoundCount() const
{
	if (AvatarsRowNum == ~0u) return 0;
	return AvatarTable[AvatarsRowNum].WalkSoundCount;
}

int CharAnimations::GetActorPartCount() const
{
	if (AvatarsRowNum == ~0u) return -1;
	switch (AvatarTable[AvatarsRowNum].AnimationType) {
		case IE_ANI_NINE_FRAMES: //dragon animations
			return 9;
		case IE_ANI_FOUR_FRAMES: //wyvern animations
		case IE_ANI_FOUR_FRAMES_2: //demogorgon animations
			return 4;
		case IE_ANI_TWO_PIECE: //ankheg animations
			return 2;
		case IE_ANI_PST_GHOST: //special pst anims
			if (IsStar(AvatarTable[AvatarsRowNum].Prefixes[1])) {
				return 1;
			}
			if (IsStar(AvatarTable[AvatarsRowNum].Prefixes[2])) {
				return 2;
			}
			if (IsStar(AvatarTable[AvatarsRowNum].Prefixes[3])) {
				return 3;
			}
			return 4;
		default:
			return HasGlowLayer() ? 2 : 1;
	}
}

// the light of some glowing creatures has pictures of its own, which are drawn over the body
bool CharAnimations::HasGlowLayer() const
{
	return GetFlags() & AV_GLOW && AvatarTable[AvatarsRowNum].Prefixes[1] != AvatarTable[AvatarsRowNum].Prefixes[0];
}

int CharAnimations::GetTotalPartCount() const
{
	if (AvatarsRowNum == ~0u) return -1;
	switch (AvatarTable[AvatarsRowNum].AnimationType) {
		case IE_ANI_FOUR_FILES:
		case IE_ANI_FOUR_FILES_2:
		case IE_ANI_CODE_MIRROR_2:
		case IE_ANI_CODE_MIRROR_3:
		case IE_ANI_TWO_FILES_3:
		case IE_ANI_TWO_FILES_3B:
			return GetActorPartCount() + 1; // only weapon
		case IE_ANI_CODE_MIRROR:
			return GetActorPartCount() + 3; // equipment
		case IE_ANI_TWENTYTWO:
			return GetActorPartCount() + 3; // equipment
		default:
			return GetActorPartCount();
	}
}

const ResRef& CharAnimations::GetArmourLevel(int ArmourLevel) const
{
	//ignore ArmourLevel for the static pst anims (all sprites are displayed)
	if (AvatarTable[AvatarsRowNum].AnimationType == IE_ANI_PST_GHOST || HasGlowLayer()) {
		ArmourLevel = 0;
	}
	return AvatarTable[AvatarsRowNum].Prefixes[ArmourLevel];
}

void CharAnimations::SetArmourLevel(int ArmourLevel)
{
	if (AvatarsRowNum == ~0u) return;
	//ignore ArmourLevel for the static pst anims (all sprites are displayed)
	if (AvatarTable[AvatarsRowNum].AnimationType == IE_ANI_PST_GHOST || HasGlowLayer()) {
		ArmourLevel = 0;
	}
	ResRefBase = AvatarTable[AvatarsRowNum].Prefixes[ArmourLevel];
	DropAnims();
}

//RangedType could be weird, reducing its value to 0,1,2
void CharAnimations::SetRangedType(int rt)
{
	RangedType = Clamp<ieByte>(rt, 0, 2);
}

// Attack
// 1h, 2h, 2w
//static const char *SlashPrefix[]={"a1","a4","a7"};
//static const char *BackPrefix[]={"a2","a5","a8"};
//static const char *JabPrefix[]={"a3","a6","a9"};
using prefix_t = char[3];
static const prefix_t SlashPrefix[] = { "a1", "a2", "a7" };
static const prefix_t BackPrefix[] = { "a3", "a4", "a8" };
static const prefix_t JabPrefix[] = { "a5", "a6", "a9" };
static const prefix_t RangedPrefix[] = { "sa", "sx", "ss" };
static const prefix_t RangedPrefixOld[] = { "sa", "sx", "a1" };

void CharAnimations::SetWeaponType(unsigned char wt)
{
	if (wt == IE_ANI_WEAPON_INVALID) return;

	// add more sanity checks here
	if (GetAnimType() == IE_ANI_TWENTYTWO) {
		ResRef test = ResRefBase;
		test.Append(SlashPrefix[wt]);
		if (!gamedata->Exists(test, IE_BAM_CLASS_ID, true)) {
			wt = 0;
		}
	}

	if (wt != WeaponType) {
		WeaponType = wt;
		DropAnims();
	}
}

void CharAnimations::SetHelmetRef(AnimRef ref)
{
	// iwd1 items still number the helmets like in bg1, but the newer avatars have other pictures
	// of them, eg. H4 with a plume instead of wings. The original shows the most similar one.
	static const AnimRef similarHelmets[] = { "H1", "H1", "H2", "H4", "H2", "H2", "H1", "H3" };
	if (core->HasFeature(GFFlags::IWD_REST_SPAWNS) && GetAnimType() == IE_ANI_CODE_MIRROR) {
		if (toupper(ref[0]) == 'H' && ref[1] >= '0' && ref[1] <= '7') {
			ref = similarHelmets[ref[1] - '0'];
		}
	}
	HelmetRef = ref;

	// Only drop helmet anims?
	// Note: this doesn't happen "often", so this isn't a performance
	//       bottleneck. (wjp)
	DropAnims();
	PartPalettes[PaletteType::HELMET] = nullptr;
	ModPartPalettes[PaletteType::HELMET] = nullptr;
}

void CharAnimations::SetWeaponRef(AnimRef ref, bool leftHanded)
{
	WeaponRef = ref;
	leftHandedWeapon = leftHanded;

	// TODO: Only drop weapon anims?
	DropAnims();
	PartPalettes[PaletteType::WEAPON] = nullptr;
	ModPartPalettes[PaletteType::WEAPON] = nullptr;
}

void CharAnimations::SetOffhandRef(AnimRef ref)
{
	OffhandRef = ref;

	// TODO: Only drop shield/offhand anims?
	DropAnims();
	PartPalettes[PaletteType::OFFHAND] = nullptr;
	ModPartPalettes[PaletteType::OFFHAND] = nullptr;
}

// lasts until the next ai cycle, then CheckColorMod releases it
void CharAnimations::LockPalette(const ieDword* gradients, bool equipment)
{
	if (lockPalette) return;
	//cannot lock colors for PST animations
	if (GetAnimType() >= IE_ANI_PST_ANIMATION_1) {
		return;
	}
	lockPalette = true;
	lockEquipment = equipment;
	lockedColors = gradients;
	for (bool& c : change) {
		c = true;
	}
}

// NOTE: change if MAX_ANIMS is increased
//                                          0   1   2   3   4   5   6   7   8   9  10  11  12  13  14  15  16  17  18
static const char StancePrefix[] = { '3', '2', '5', '5', '4', '4', '2', '2', '5', '4', '1', '3', '3', '3', '4', '1', '4', '4', '4' };
static const char CyclePrefix[] = { '0', '0', '1', '1', '1', '1', '0', '0', '1', '1', '0', '0', '0', '0', '1', '1', '1', '1', '1' };
static const unsigned int CycleOffset[] = { 0, 0, 0, 0, 0, 9, 0, 0, 0, 18, 0, 0, 9, 18, 9, 0, 9, 9, 0 };

#define NINE_FRAMES_PALETTE(stance) ((PaletteType) (StancePrefix[stance] - '1'))

void CharAnimations::SetColors(const ieDword* arg)
{
	Colors = arg;
	SetupColors(PaletteType::MAIN);
	SetupColors(PaletteType::MAIN_2);
	SetupColors(PaletteType::MAIN_3);
	SetupColors(PaletteType::MAIN_4);
	SetupColors(PaletteType::MAIN_5);
	SetupColors(PaletteType::WEAPON);
	SetupColors(PaletteType::OFFHAND);
	SetupColors(PaletteType::HELMET);
}

// the colour location of a palette: 0 for the body, 1 weapon, 2 offhand, 3 helmet
// (the byte of the colour stats and the high nibble of the effect location)
static unsigned int ColorLocation(PaletteType type)
{
	if (type < PaletteType::WEAPON) {
		return 0;
	}
	return UnderType(type) - UnderType(PaletteType::WEAPON) + 1;
}

static void MarkLocationChanged(EnumArray<PaletteType, bool>& change, size_t location)
{
	for (PaletteType type : EnumIterator<PaletteType>()) {
		if (ColorLocation(type) == location) {
			change[type] = true;
		}
	}
}

void CharAnimations::CheckColorMod()
{
	for (unsigned int location = 0; location < UnderType(PaletteType::MAX) * 8; ++location) {
		for (RGBModifier& mod : ColorMods[location]) {
			if (mod.phase || mod.type == RGBModifier::NONE) continue;
			mod.type = RGBModifier::NONE;
			mod.speed = 0;
			MarkLocationChanged(change, location >> 3);
		}
	}
	//this is set by sanctuary and stoneskin (override global colors)
	if (lockPalette) {
		lockPalette = false;
		for (bool& c : change) {
			c = true;
		}
	}
}

static inline void applyMod(const Color& src, Color& dest, const RGBModifier& mod) noexcept;

// Gradient palettes have 12 shades for each of 7 materials, starting at 0x04. The rest is for pixels
// that show two materials at once: 8 shades for each of the 21 pairs, half of either material.
static void MixMaterials(Palette& pal) noexcept
{
	constexpr size_t numMaterials = 7;
	constexpr size_t numCols = 12;
	std::array<Color, 21 * 8> mixed;

	size_t pos = 0;
	for (size_t i = 0; i < numMaterials; ++i) {
		for (size_t j = i + 1; j < numMaterials; ++j) {
			// skip the two brightest and the two darkest shades
			for (size_t shade = 2; shade < numCols - 2; ++shade) {
				const Color& a = pal[0x04 + i * numCols + shade];
				const Color& b = pal[0x04 + j * numCols + shade];
				mixed[pos++] = Color((a.r + b.r) / 2, (a.g + b.g) / 2, (a.b + b.b) / 2, a.a);
			}
		}
	}
	pal.CopyColors(0x58, mixed.cbegin(), mixed.cend());
}

// how strong it is at the moment, from 0 to 256
static int GetStrength(const RGBModifier& mod) noexcept
{
	if (mod.speed <= 0) return mod.speed ? 256 : 0;

	int phase = mod.phase % (2 * mod.speed);
	if (phase > mod.speed) return 512 - (256 * phase) / mod.speed;
	return (256 * phase) / mod.speed;
}

// how much it outshines the light around the creature, from 0 to 256
static int GetBrightness(const RGBModifier& mod) noexcept
{
	if (mod.type == RGBModifier::BRIGHTEN) return 256;
	if (mod.type != RGBModifier::ADD || mod.speed == -2) return 0;
	return GetStrength(mod);
}

void CharAnimations::SetupColors(PaletteType type)
{
	Holder<Palette> pal = PartPalettes[type];

	if (!pal) {
		return;
	}

	if (!Colors) {
		return;
	}

	const ResRef& paletteType = GetPaletteType();
	const unsigned int location = ColorLocation(type);
	bool gradients = false;

	if (GetAnimType() >= IE_ANI_PST_ANIMATION_1) {
		// Only do main palette
		if (type != PaletteType::MAIN) {
			return;
		}

		// Colors[6] is the COLORCOUNT stat in PST.
		// It tells how many customisable color slots we have.
		// The color slots start from the end of the palette and go
		// backwards. There are 6 available slots with a size of 32 each.
		// Actually, the slots seem to be written in the cre file
		// but we ignore them, i'm not sure this is correct
		int colorcount = Colors[6];
		constexpr int size = 32;
		//the color count shouldn't be more than 6!
		if (colorcount > 6) colorcount = 6;
		int dest = 256 - colorcount * size;

		for (int i = 0; i < colorcount; i++) {
			const auto& pal32 = core->GetPalette32(static_cast<uint8_t>(Colors[i]));
			PartPalettes[PaletteType::MAIN]->CopyColors(dest, pal32.cbegin(), pal32.cend());
			dest += size;
		}
	} else if ((type <= PaletteType::MAIN_5 || HasOwnWeapons()) && paletteType != "0" && !paletteType.IsEmpty()) {
		//handling special palettes like MBER_BL (black bear)
		if (type <= PaletteType::MAIN_5 && paletteType != "1") {
			if (GetAnimType() == IE_ANI_NINE_FRAMES) {
				PaletteResRef[type].Format("{:.4}_{:.2}{:c}", ResRefBase, paletteType, '1' + UnderType(type));
			} else if (ResRefBase == "MFIE") { // hack for magic golems
				PaletteResRef[type].Format("{:.4}{:.2}B", ResRefBase, paletteType);
			} else {
				PaletteResRef[type].Format("{:.4}_{:.2}", ResRefBase, paletteType);
			}
			Holder<Palette> tmppal = gamedata->GetPalette(PaletteResRef[type]);
			if (tmppal) {
				PartPalettes[type] = std::move(tmppal);
			} else {
				PaletteResRef[type].Reset();
			}
		}
	} else {
		if (lockPalette && lockedColors && (location == 0 || lockEquipment)) {
			*pal = SetupPaperdollColours(lockedColors, 0);
		} else {
			*pal = SetupPaperdollColours(Colors, location);
		}
		gradients = true;
	}

	// handle color mods
	const auto getMod = [&](unsigned int material, RGBModifier::Type kind) -> const RGBModifier& {
		return kind == RGBModifier::ADD && flash.type != RGBModifier::NONE ? flash : ColorMods[8 * location + material][kind];
	};

	Palette::Colors colors;
	std::copy(pal->cbegin(), pal->cend(), colors.begin());
	bool modified = false;
	const auto modify = [&](size_t first, size_t last, const RGBModifier& mod) {
		for (size_t i = first; i < last; ++i) {
			applyMod(colors[i], colors[i], mod);
		}
		modified = true;
	};

	const auto darken = [&](size_t first, size_t last, int brightness) {
		if (!darkenedPalettes || brightness == 256) return;
		RGBModifier mod;
		mod.type = RGBModifier::TINT;
		mod.speed = -1;
		mod.rgb.r = light.r + ((255 - light.r) * brightness) / 256;
		mod.rgb.g = light.g + ((255 - light.g) * brightness) / 256;
		mod.rgb.b = light.b + ((255 - light.b) * brightness) / 256;
		modify(first, last, mod);
	};

	if (gradients) {
		// a dark tint, a light one and a glow add up
		constexpr unsigned int numMaterials = 7;
		constexpr size_t numCols = 12;
		for (unsigned int material = 0; material < numMaterials; ++material) {
			const size_t first = 0x04 + material * numCols;
			int brightness = 0;
			for (auto kind : { RGBModifier::TINT, RGBModifier::BRIGHTEN, RGBModifier::ADD }) {
				const RGBModifier& mod = getMod(material, kind);
				if (mod.type == RGBModifier::NONE) continue;
				modify(first, first + numCols, mod);
				brightness = std::max(brightness, GetBrightness(mod));
			}
			darken(first, first + numCols, brightness);
		}
	} else {
		// palettes that aren't made of the creature's colours have no materials, so they are changed as a whole,
		// no matter which location the effects ask for; a glow hides the tints and a light tint a dark one
		RGBModifier shown;
		for (auto kind : { RGBModifier::ADD, RGBModifier::BRIGHTEN, RGBModifier::TINT }) {
			shown = getMod(lastColorMods[location][kind], kind);
			if (shown.type != RGBModifier::NONE) break;
		}
		darken(2, colors.size(), GetBrightness(shown));
		if (shown.type != RGBModifier::NONE) modify(2, colors.size(), shown);
	}

	if (!modified) {
		ModPartPalettes[type] = nullptr;
		return;
	}

	if (!ModPartPalettes[type]) {
		ModPartPalettes[type] = MakeHolder<Palette>();
	}
	ModPartPalettes[type]->CopyColors(colors);
	if (gradients) {
		// the materials are modified first and mixed last
		MixMaterials(*ModPartPalettes[type]);
	}
}

Holder<Palette> CharAnimations::GetPartPalette(int part) const
{
	int actorPartCount = GetActorPartCount();
	PaletteType type = PaletteType::MAIN;
	if (GetAnimType() == IE_ANI_NINE_FRAMES) {
		//these animations use several palettes
		type = NINE_FRAMES_PALETTE(stanceID);
	}
	// always use unmodified BAM palette for the supporting part
	else if (GetAnimType() == IE_ANI_TWO_PIECE && part == 1)
		return nullptr;
	else if (HasGlowLayer() && part == 1)
		return nullptr;
	else if (part == actorPartCount)
		type = PaletteType::WEAPON;
	else if (part == actorPartCount + 1)
		type = PaletteType::OFFHAND;
	else if (part == actorPartCount + 2)
		type = PaletteType::HELMET;

	if (ModPartPalettes[type])
		return ModPartPalettes[type];

	return PartPalettes[type];
}

Holder<Palette> CharAnimations::GetShadowPalette() const
{
	return shadowPalette;
}

CharAnimations::CharAnimations(unsigned int AnimID, ieDword ArmourLevel)
{
	for (bool& c : change) {
		c = true;
	}

	for (size_t i = 0; i < UnderType(PaletteType::MAX) * 8; ++i) {
		// make initial phase depend on location to make the pulse appear
		// less even
		ColorMods[i][RGBModifier::ADD].phase = (1 << (i % 8)) - 1;
	}

	AvatarsRowNum = GetAvatarsCount();
	if (core->HasFeature(GFFlags::ONE_BYTE_ANIMID)) {
		ieDword tmp = AnimID & 0xf000;
		if (tmp == 0x6000 || tmp == 0xe000) {
			AnimID &= 0xff;
		}
	}

	while (AvatarsRowNum--) {
		if (AvatarTable[AvatarsRowNum].AnimID <= AnimID) {
			SetArmourLevel(ArmourLevel);
			return;
		}
	}
	Log(ERROR, "CharAnimations", "Invalid or nonexistent avatar entry: {:#x}", AnimID);
}

//we have to drop them when armourlevel changes
void CharAnimations::DropAnims()
{
	Anims.fill({});
}

CharAnimations::~CharAnimations(void)
{
	PartPalettes.fill(nullptr);
	ModPartPalettes.fill(nullptr);

	if (shadowPalette) {
		shadowPalette = nullptr;
	}
}
/*
This is a simple Idea of how the animation are coded

There are the following animation types:

IE_ANI_CODE_MIRROR: The code automatically mirrors the needed frames
			(as in the example above)

			These Animations are stores using the following template:
			[NAME][ARMORTYPE][ACTIONCODE]

			Each BAM File contains only 9 Orientations, the missing 7 Animations
			are created by Horizontally Mirroring the 1-7 Orientations.

IE_ANI_CODE_MIRROR_2: another mirroring type with more animations
			[NAME]g[1,11-15,2,21-26]

IE_ANI_CODE_MIRROR_3: Almost identical to IE_ANI_CODE_MIRROR_2, but with fewer cycles in g26

IE_ANI_ONE_FILE:	The whole animation is in one file, no mirroring needed.
			Each animation group is 16 Cycles.

IE_ANI_TWO_FILES:	The whole animation is in 2 files. The East and West part are in 2 BAM Files.
			Example:
			ACHKg1
			ACHKg1E

			Each BAM File contains many animation groups, each animation group
			stores 5 Orientations, the missing 3 are stored in East BAM Files.


IE_ANI_FOUR_FILES:	The Animation is coded in Four Files. Probably it is an old Two File animation with
			additional frames added in a second time.

IE_ANI_FOUR_FILES_2:	Like IE_ANI_FOUR_FILES but with only 16 cycles per frame.

IE_ANI_FOUR_FILES_3: A variation of the four files animation without equipment, and
			with even and odd orientations split across two files, plus the standard
			separate eastern parts, so the layout is
			[NAME][H|L]G1[/E]

IE_ANI_TWENTYTWO:	This Animation Type stores the Animation in the following format
			[NAME][ACTIONCODE][/E]
			ACTIONCODE=A1-6, CA, SX, SA (sling is A1)
			The g1 file contains several animation states. See MHR
			Probably it could use A7-9 files too, bringing the file numbers to 28.
			This is the original bg1 format.

IE_ANI_SIX_FILES:	The layout for these files is:
			[NAME][g1-3][/E]
			Each state contains 16 Orientations, but the last 6 are stored in the East file.
			g1 contains only the walking animation.
			G2 contains stand, ready, get hit, die and twitch.
			g3 contains 3 attacks.

IE_ANI_SIX_FILES_2:     Similar to SIX_FILES, but the orientation numbers are reduced like in FOUR_FILES. Only one animation uses it: MOGR

IE_ANI_TWO_FILES_2:	Animations using this type are stored using the following template:
			[NAME]g1[/E]
			Each state contains 8 Orientations, but the second 4 are stored in the East file.
			From the standard animations, only AHRS and ACOW belong to this type.

IE_ANI_TWO_FILES_3:	Animations using this type are stored using the following template:
			[NAME][ACTIONTYPE][/E]

			Example:
			MBFI*
			MBFI*E

			Each BAM File contains one animation group, each animation group
			stores 5 Orientations though the files contain all 8 Cycles, the missing 3 are stored in East BAM Files in Cycle: Stance*8+ (5,6,7).
			This is the standard IWD animation, but BG2 also has it.
			See MMR

IE_ANI_TWO_FILES_3B:	Animations using this type are stored using the following template:
			[NAME][ACTIONTYPE][/E]

			Example:
			MBFI*
			MBFI*E

			This is a cut down version of IE_ANI_TWO_FILES_3. A2, CA and SP suffixes are missing.
			This is the standard IWD animation, but BG2 also has it.
			See MOR2

IE_ANI_TWO_FILES_3C:	Animations using this type are stored using the following template:
			[NAME][ACTIONTYPE]

			Example:
			MWDR*

			This is a cut down version of IE_ANI_TWO_FILES_3. E(ast) files are missing.
			See MWOR (missing de and gu suffixes)

IE_ANI_TWO_FILES_4: This type stores animations in two files (G1 and G2) which each having only
			one cycle. And both of those seem to be identical.

IE_ANI_TWO_FILES_5: Also uses G1 and G2 only but contains various cycles, including some special moves,
			with 9 orientations each. Only used by MMEL.

IE_ANI_TWO_PIECE: This is a modified IE_ANI_SIX_FILES with supporting still frames (using a
			different palette) stored in a second set of files. Currently only used by MAKH

IE_ANI_FOUR_FRAMES:	These animations are large, four bams make a frame.

IE_ANI_FOUR_FRAMES_2:	Another variation of the four frames format with more files.

IE_ANI_NINE_FRAMES:     These animations are huge, nine bams make a frame.


IE_ANI_FRAGMENT:        These animations are used for projectile graphics.
			A single file contains 5 cycles (code mirror for east animation)

IE_ANI_PST_ANIMATION_1:
IE_ANI_PST_ANIMATION_2:
IE_ANI_PST_ANIMATION_3:
			Planescape: Torment Animations are stored in a different
			way than the other games. This format uses the following template:
			[C/D][ACTIONTYPE][NAME][B]

			Example:
			CAT1MRTB

			Each Animation stores 5 Orientations, which are automatically mirrored
			to form an 8 Orientation Animation. PST Animations have a different Palette
			format. This Animation Type handles the PST Palette format too.

			NOTE: Walking/Running animations store 9 Orientations.
			The second variation is missing the resting stance (STD) and the transitions.
			These creatures are always in combat stance (don't rest).
			Animation_3 is without STC (combat stance), they are always standing

IE_ANI_PST_STAND:	This is a modified PST animation, it contains only a
			Standing image for every orientations, it follows the
			[C/D]STD[NAME][B] standard.

IE_ANI_PST_GHOST:	This is a special static animation with no standard
			All armourlevels are drawn simultaneously. There is no orientation or stance.


  WEST PART  |  EAST PART
             |
    NW  NNW  N  NNE  NE
 NW 006 007 008 009 010 NE
WNW 005      |      011 ENE
  W 004     xxx     012 E
WSW 003      |      013 ESE
 SW 002 001 000 015 014 SE
    SW  SSW  S  SSE  SE
             |
             |

*/

// Sleepers in bg1 twitch a few times and then lie still on the first picture of it. How often and when is random, measured with 91 of them
void CharAnimations::Twitch(const PartAnim& anims)
{
	const ieDword now = core->GetGame()->GameTime;
	const auto restart = [&anims]() {
		for (const auto& part : anims) {
			if (part) part->SetFrame(0);
		}
	};

	if (twitches < 0) {
		// they have just hit the ground
		twitches = core->Roll(3, 3, -3);
		restart();
	} else if (!twitches) {
		restart();
	} else if (!anims.empty() && anims[0]->endReached && now != lastTwitchRoll) {
		// in every tick the next one starts with a chance of 10%
		lastTwitchRoll = now;
		if (RAND(1, 10) == 1) {
			twitches--;
			restart();
		}
	}
}

const CharAnimations::PartAnim* CharAnimations::GetAnimation(unsigned char stance, orient_t Orient)
{
	if (stance >= MAX_ANIMS) {
		error("CharAnimation", "Illegal stance ID");
	}

	//for paletted dragon animations, we need the stance id
	stanceID = nextStanceID = stance;
	if (stance != requestedStanceID) {
		// eg. a new blow
		requestedStanceID = stance;
		useAlternative = RAND(0, 1) == 1;
	}
	int AnimType = GetAnimType();

	//alter stance here if it is missing and you know a substitute
	//probably we should feed this result back to the actor?
	switch (AnimType) {
		case -1: //invalid animation
			return nullptr;

		case IE_ANI_PST_STAND:
			stanceID = IE_ANI_AWAKE;
			break;
		case IE_ANI_PST_GHOST:
			stanceID = IE_ANI_AWAKE;
			Orient = S;
			break;
		case IE_ANI_PST_ANIMATION_3: //stc->std
			if (stanceID == IE_ANI_READY) {
				stanceID = IE_ANI_AWAKE;
			}
			break;
		case IE_ANI_PST_ANIMATION_2: //std->stc
			if (stanceID == IE_ANI_AWAKE) {
				stanceID = IE_ANI_READY;
			}
			break;
	}

	//TODO: Implement Auto Resource Loading
	//setting up the sequencing of animation cycles
	autoSwitchOnEnd = false;
	switch (stanceID) {
		case IE_ANI_DIE: //going to die
			nextStanceID = IE_ANI_TWITCH;
			autoSwitchOnEnd = true;
			break;
		case IE_ANI_WALK:
		case IE_ANI_RUN:
		case IE_ANI_CAST: // looping
		case IE_ANI_READY:
		case IE_ANI_AWAKE:
		case IE_ANI_SLEEP:
		case IE_ANI_TWITCH: //dead, sleeping
			break;
		case IE_ANI_EMERGE:
		case IE_ANI_GET_UP:
		case IE_ANI_HEAD_TURN:
		case IE_ANI_PST_START:
			nextStanceID = IE_ANI_AWAKE;
			autoSwitchOnEnd = true;
			break;
		case IE_ANI_DAMAGE:
		case IE_ANI_CONJURE: //ending
		case IE_ANI_SHOOT:
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_JAB:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_BACKSLASH:
			nextStanceID = IE_ANI_READY;
			autoSwitchOnEnd = true;
			break;
		default:
			Log(MESSAGE, "CharAnimation", "Invalid Stance: {}", stanceID);
			break;
	}

	// IE_ANI_RUN == IE_ANI_HIDE, so either exclude pst or limit to anim types where it matters
	if (AnimType == IE_ANI_TWO_PIECE && stanceID == IE_ANI_HIDE) {
		nextStanceID = IE_ANI_AWAKE;
		autoSwitchOnEnd = true;
	}

	stanceID = MaybeOverrideStance(stanceID);

	bool lastFrameOnly = false;
	//pst (and some other) animations don't have separate animations for sleep/die
	if (stance == IE_ANI_TWITCH &&
	    (AnimType >= IE_ANI_PST_ANIMATION_1 || MaybeOverrideStance(IE_ANI_DIE) == stanceID)) {
		lastFrameOnly = true;
	}

	// first they fall, but once asleep they stay down, even when turning
	const bool wasAsleep = asleep;
	asleep = stance == IE_ANI_SLEEP;
	bool lying = asleep && wasAsleep;
	if (lying && core->HasFeature(GFFlags::SLEEPERS_TWITCH)) {
		const PartAnim& fall = Anims[stanceID][Orient];
		if (fall.empty() || fall[0]->endReached) {
			stanceID = MaybeOverrideStance(IE_ANI_TWITCH);
			lying = false;
		}
	} else if (!asleep) {
		twitches = -1;
	}

	PartAnim& anims = Anims[stanceID][Orient];
	if (asleep && !lying && wasAsleep) Twitch(anims);
	if (!anims.empty()) {
		const auto& anim = anims[0];
		MaybeUpdatePalette(PaletteType::MAIN, *anim);
		if (HasOwnWeapons() && anims.back()) {
			MaybeUpdatePalette(PaletteType::WEAPON, *anims.back());
		}
		previousStanceID = stanceID;

		if (lastFrameOnly) {
			anim->SetFrame(anim->GetFrameCount() - 1);
		} else if (asleep && !wasAsleep) {
			for (const auto& part : anims) {
				if (part) part->SetFrame(0);
			}
		}

		return &anims;
	}

	int partCount = GetTotalPartCount();
	int actorPartCount = GetActorPartCount();
	if (partCount <= 0) return nullptr;

	PartAnim newparts(partCount);

	EquipResRefData equipment;
	for (int part = 0; part < partCount; ++part) {
		// NewResRef is based on the prefix ResRef and various suffixes
		ResRef NewResRef;
		unsigned char Cycle = 0;
		if (part < actorPartCount) {
			// Character animation parts

			equipment = EquipResRefData();

			//we need this long for special anims
			NewResRef = part && HasGlowLayer() ? AvatarTable[AvatarsRowNum].Prefixes[part] : ResRefBase;
			GetAnimResRef(stanceID, Orient, NewResRef, Cycle, part, equipment);
		} else {
			// Equipment animation parts

			if (GetSize() == 0) continue;

			if (part == actorPartCount) {
				if (WeaponRef[0] == 0) continue;
				// weapon
				GetEquipmentResRef(WeaponRef, false, NewResRef, Cycle, equipment);
			} else if (part == actorPartCount + 1) {
				if (OffhandRef[0] == 0) continue;
				if (WeaponType == IE_ANI_WEAPON_2H) continue;
				// off-hand
				if (WeaponType == IE_ANI_WEAPON_1H) {
					GetEquipmentResRef(OffhandRef, false, NewResRef, Cycle, equipment);
				} else { // IE_ANI_WEAPON_2W
					GetEquipmentResRef(OffhandRef, true, NewResRef, Cycle, equipment);
				}
			} else if (part == actorPartCount + 2) {
				if (HelmetRef[0] == 0 || GetFlags() & AV_NO_HELMET) continue;
				// helmet
				GetEquipmentResRef(HelmetRef, false, NewResRef, Cycle, equipment);
			}
		}

		auto af = gamedata->GetFactoryResourceAs<const AnimationFactory>(NewResRef, IE_BAM_CLASS_ID, true);

		if (!af) {
			if (part < actorPartCount) {
				Log(ERROR, "CharAnimations", "Couldn't create animationfactory: {} ({:#x})",
				    NewResRef, GetAnimationID());
				return nullptr;
			} else {
				// not fatal if animation for equipment is missing
				continue;
			}
		}

		auto newanim = af->GetCycle(Cycle);

		if (!newanim) {
			if (part < actorPartCount) {
				Log(ERROR, "CharAnimations", "Couldn't load animation: {}, cycle {}", NewResRef, Cycle);
				return nullptr;
			} else {
				// not fatal if animation for equipment is missing
				continue;
			}
		}

		if (part < actorPartCount) {
			PaletteType ptype = PaletteType::MAIN;
			if (AnimType == IE_ANI_NINE_FRAMES) {
				//these animations use several palettes
				ptype = NINE_FRAMES_PALETTE(stanceID);
			}

			//if you need to revert this change, consider true paletted
			//animations which need a GlobalColorMod (mgir for example)

			//if (!palette[PAL_MAIN] && ((GlobalColorMod.type!=RGBModifier::NONE) || (NoPalette()!=1)) ) {
			if (!PartPalettes[ptype]) {
				// This is the first time we're loading an Animation.
				// We copy the palette of its first frame into our own palette
				Holder<Palette> palette = newanim->GetFrame(0)->GetPalette();
				if (palette) PartPalettes[ptype] = MakeHolder<Palette>(*palette);
				// ...and setup the colours properly
				SetupColors(ptype);
			} else if (ptype == PaletteType::MAIN && !(part && HasGlowLayer())) {
				MaybeUpdatePalette(PaletteType::MAIN, *newanim);
			}
		} else if (part == actorPartCount) {
			if (!PartPalettes[PaletteType::WEAPON]) {
				PartPalettes[PaletteType::WEAPON] = MakeHolder<Palette>(*newanim->GetFrame(0)->GetPalette());
				SetupColors(PaletteType::WEAPON);
			} else if (HasOwnWeapons()) {
				MaybeUpdatePalette(PaletteType::WEAPON, *newanim);
			}
		} else if (part == actorPartCount + 1) {
			if (!PartPalettes[PaletteType::OFFHAND]) {
				PartPalettes[PaletteType::OFFHAND] = MakeHolder<Palette>(*newanim->GetFrame(0)->GetPalette());
				SetupColors(PaletteType::OFFHAND);
			}
		} else if (part == actorPartCount + 2) {
			if (!PartPalettes[PaletteType::HELMET]) {
				PartPalettes[PaletteType::HELMET] = MakeHolder<Palette>(*newanim->GetFrame(0)->GetPalette());
				SetupColors(PaletteType::HELMET);
			}
		}

		//animation is affected by game flags
		newanim->gameAnimation = true;
		if (GetFlags() & AV_GLOW && part >= actorPartCount - 1) {
			newanim->flags |= Animation::Flags::BlendBlack;
		}
		if (lastFrameOnly || lying) {
			newanim->SetFrame(newanim->GetFrameCount() - 1);
		} else {
			newanim->SetFrame(0);
		}

		//setting up the sequencing of animation cycles
		switch (stanceID) {
			case IE_ANI_DAMAGE:
			case IE_ANI_SLEEP:
			case IE_ANI_TWITCH:
			case IE_ANI_DIE:
			case IE_ANI_PST_START:
			case IE_ANI_HEAD_TURN:
			case IE_ANI_CONJURE:
			case IE_ANI_SHOOT:
			case IE_ANI_ATTACK:
			case IE_ANI_ATTACK_JAB:
			case IE_ANI_ATTACK_SLASH:
			case IE_ANI_ATTACK_BACKSLASH:
				newanim->flags |= Animation::Flags::Once;
				break;
			case IE_ANI_EMERGE:
			case IE_ANI_GET_UP:
				newanim->playReversed = !HasGetUpAnimation();
				newanim->flags |= Animation::Flags::Once;
				break;
		}
		switch (AnimType) {
			case IE_ANI_NINE_FRAMES: //dragon animations
			case IE_ANI_FOUR_FRAMES: //wyvern animations
			case IE_ANI_FOUR_FRAMES_2:
			case IE_ANI_BIRD:
			case IE_ANI_CODE_MIRROR:
			case IE_ANI_CODE_MIRROR_2: //9 orientations
			case IE_ANI_CODE_MIRROR_3:
			case IE_ANI_PST_ANIMATION_3: //no stc just std
			case IE_ANI_PST_ANIMATION_2: //no std just stc
			case IE_ANI_PST_ANIMATION_1:
			case IE_ANI_FRAGMENT:
			case IE_ANI_TWO_FILES_3C:
			case IE_ANI_TWO_FILES_5:
				if (Orient > 8) {
					newanim->MirrorAnimation(BlitFlags::MIRRORX);
				}
				break;
			case IE_ANI_TWO_PIECE:
				if (stanceID == IE_ANI_HIDE) {
					newanim->flags |= Animation::Flags::Once;
				}
				break;
			default:
				break;
		}

		newparts[part] = newanim;

		// make animarea of part 0 encompass the animarea of the other parts
		if (part > 0)
			newparts[0]->AddAnimArea(newanim.get());
	}

	switch (AnimType) {
		case IE_ANI_NINE_FRAMES: //dragon animations
		case IE_ANI_FOUR_FRAMES: //wyvern animations
		case IE_ANI_FOUR_FRAMES_2:
		case IE_ANI_BIRD:
		case IE_ANI_CODE_MIRROR:
		case IE_ANI_SIX_FILES: //16 anims some are stored elsewhere
		case IE_ANI_ONE_FILE: //16 orientations
		case IE_ANI_TWO_FILES_5: // 9 orientations
		case IE_ANI_CODE_MIRROR_2: //9 orientations
		case IE_ANI_CODE_MIRROR_3:
		case IE_ANI_PST_GHOST:
			Anims[stanceID][Orient].swap(newparts);
			break;
		case IE_ANI_TWO_FILES:
		case IE_ANI_TWENTYTWO:
		case IE_ANI_TWO_FILES_2:
		case IE_ANI_TWO_FILES_3:
		case IE_ANI_TWO_FILES_3B:
		case IE_ANI_TWO_FILES_3C:
		case IE_ANI_FOUR_FILES:
		case IE_ANI_FOUR_FILES_2:
		case IE_ANI_SIX_FILES_2:
		case IE_ANI_TWO_PIECE:
		case IE_ANI_FRAGMENT:
		case IE_ANI_PST_STAND:
			Orient = ReduceToHalf(Orient);
			Anims[stanceID][Orient] = newparts;
			Anims[stanceID][NextOrientation(Orient)].swap(newparts);
			break;
		case IE_ANI_FOUR_FILES_3:
			//only 8 orientations for WALK
			if (stanceID == IE_ANI_WALK) {
				Orient = ReduceToHalf(Orient);
				Anims[stanceID][Orient] = newparts;
				Anims[stanceID][NextOrientation(Orient)].swap(newparts);
			} else {
				Anims[stanceID][Orient].swap(newparts);
			}
			break;
		case IE_ANI_TWO_FILES_4:
			for (auto& anim : Anims) {
				for (auto& orient : anim) {
					orient = newparts;
				}
			}
			break;

		case IE_ANI_PST_ANIMATION_3: //no stc just std
		case IE_ANI_PST_ANIMATION_2: //no std just stc
		case IE_ANI_PST_ANIMATION_1:
			switch (stanceID) {
				case IE_ANI_WALK:
				case IE_ANI_RUN:
				case IE_ANI_PST_START:
					Anims[stanceID][Orient].swap(newparts);
					break;
				default:
					Orient = ReduceToHalf(Orient);
					Anims[stanceID][Orient] = newparts;
					Anims[stanceID][NextOrientation(Orient)].swap(newparts);
					break;
			}
			break;
		default:
			error("CharAnimations", "Unknown animation type");
	}
	previousStanceID = stanceID;

	return &Anims[stanceID][Orient];
}

const CharAnimations::PartAnim* CharAnimations::GetShadowAnimation(unsigned char stance, orient_t orientation)
{
	if (GetTotalPartCount() <= 0 || IE_ANI_TWENTYTWO != GetAnimType()) {
		return nullptr;
	}

	// sleepers may be twitching already
	unsigned char newStanceID = asleep ? stanceID : MaybeOverrideStance(stance);

	switch (newStanceID) {
		case IE_ANI_WALK:
		case IE_ANI_RUN:
		case IE_ANI_CAST:
		case IE_ANI_SHOOT:
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_JAB:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_BACKSLASH:
		case IE_ANI_AWAKE:
		case IE_ANI_HEAD_TURN:
		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_READY:
		case IE_ANI_CONJURE:
		case IE_ANI_DAMAGE:
		case IE_ANI_TWITCH:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			break;
		default:
			return nullptr;
	}

	if (!shadowAnimations[newStanceID][orientation].empty()) {
		return &shadowAnimations[newStanceID][orientation];
	}

	if (AvatarTable[AvatarsRowNum].ShadowAnimation.IsEmpty()) {
		return nullptr;
	}

	int partCount = GetTotalPartCount();
	PartAnim newparts(partCount);

	ResRef shadowName = AvatarTable[AvatarsRowNum].ShadowAnimation;

	EquipResRefData dummy;
	unsigned char cycle = 0;
	AddMHRSuffix(shadowName, newStanceID, cycle, orientation, dummy);

	auto af = gamedata->GetFactoryResourceAs<const AnimationFactory>(shadowName, IE_BAM_CLASS_ID);
	if (!af) {
		return nullptr;
	}

	auto animation = af->GetCycle(cycle);
	if (!animation) {
		return nullptr;
	}

	newparts[0] = animation;

	if (!shadowPalette) {
		shadowPalette = MakeHolder<Palette>(*animation->GetFrame(0)->GetPalette());
	}

	switch (newStanceID) {
		case IE_ANI_DAMAGE:
		case IE_ANI_TWITCH:
		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_HEAD_TURN:
		case IE_ANI_CONJURE:
		case IE_ANI_SHOOT:
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_JAB:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_BACKSLASH:
			animation->flags |= Animation::Flags::Once;
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			animation->playReversed = true;
			animation->flags |= Animation::Flags::Once;
			break;
		default:
			break;
	}

	animation->gameAnimation = true;
	animation->SetFrame(0);
	newparts[0]->AddAnimArea(animation.get());

	orientation = ReduceToHalf(orientation);
	shadowAnimations[newStanceID][orientation] = newparts;
	shadowAnimations[newStanceID][orientation + 1].swap(newparts);

	return &shadowAnimations[newStanceID][orientation];
}

static const int one_file[MAX_ANIMS] = { 2, 1, 0, 0, 2, 3, 0, 1, 0, 4, 1, 0, 0, 0, 3, 1, 3, 3, 4 };

void CharAnimations::GetAnimResRef(unsigned char stance,
				   orient_t Orient, ResRef& NewResRef, unsigned char& Cycle,
				   int Part, EquipResRefData& EquipData) const
{
	switch (GetAnimType()) {
		case IE_ANI_FOUR_FRAMES:
			AddFFSuffix(NewResRef, stance, Cycle, Orient, Part);
			break;

		case IE_ANI_FOUR_FRAMES_2:
			AddFF2Suffix(NewResRef, stance, Cycle, Orient, Part);
			break;

		case IE_ANI_NINE_FRAMES:
			AddNFSuffix(NewResRef, stance, Cycle, Orient, Part);
			break;

		case IE_ANI_CODE_MIRROR:
			AddVHRSuffix(NewResRef, stance, Cycle, Orient, EquipData);
			break;

		case IE_ANI_BIRD:
			// TODO: use 0-8 for gliding; those only have a single frame
			Cycle = 9 + SixteenToNine[Orient];
			break;

		case IE_ANI_FRAGMENT:
			if ((GetAnimationID() & 0xf200) == 0x0200) {
				Cycle = (GetAnimationID() - 0x200) / 0x10;
			} else if (GetAnimationID() == 0x0100) {
				Cycle = RAND(0, 8);
			} else {
				Cycle = SixteenToFive[Orient];
			}
			break;

		case IE_ANI_ONE_FILE:
			Cycle = (ieByte) (one_file[stance] * 16 + Orient);
			break;

		case IE_ANI_SIX_FILES:
			AddSixSuffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_TWENTYTWO: //5+3 animations
			AddMHRSuffix(NewResRef, stance, Cycle, Orient, EquipData);
			break;

		case IE_ANI_TWO_FILES_2: //4+4 animations
			AddLR2Suffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_TWO_FILES_3: //IWD style anims
		case IE_ANI_TWO_FILES_3B:
			AddMMRSuffix(NewResRef, stance, Cycle, Orient, false);
			EquipData.Suffix = SubStr(NewResRef, ResRefBase.length());
			EquipData.Cycle = Cycle;
			break;

		case IE_ANI_TWO_FILES_3C: //IWD style anims
			AddMMRSuffix(NewResRef, stance, Cycle, Orient, true);
			break;

		case IE_ANI_TWO_FILES_4:
			NewResRef.Append("g1");
			Cycle = 0;
			break;

		case IE_ANI_TWO_FILES_5:
			AddTwoFiles5Suffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_TWO_FILES:
			AddTwoFileSuffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_FOUR_FILES:
			AddLRSuffix(NewResRef, stance, Cycle, Orient, EquipData);
			break;

		case IE_ANI_FOUR_FILES_2:
			AddLRSuffix2(NewResRef, stance, Cycle, Orient, EquipData);
			break;

		case IE_ANI_FOUR_FILES_3:
			AddHLSuffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_SIX_FILES_2: //MOGR (variant of FOUR_FILES)
			AddLR3Suffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_TWO_PIECE: //MAKH
			AddTwoPieceSuffix(NewResRef, stance, Cycle, Orient, Part);
			break;

		case IE_ANI_CODE_MIRROR_2: //9 orientations
			AddVHR2Suffix(NewResRef, stance, Cycle, Orient);
			EquipData.Suffix = SubStr(NewResRef, ResRefBase.length(), 2);
			EquipData.Cycle = Cycle;
			break;

		case IE_ANI_CODE_MIRROR_3: // like IE_ANI_CODE_MIRROR_2 but with fewer cycles in g26
			AddVHR3Suffix(NewResRef, stance, Cycle, Orient);
			EquipData.Suffix = SubStr(NewResRef, ResRefBase.length(), 2);
			EquipData.Cycle = Cycle;
			break;

		case IE_ANI_PST_ANIMATION_1:
		case IE_ANI_PST_ANIMATION_2:
		case IE_ANI_PST_ANIMATION_3:
			AddPSTSuffix(NewResRef, stance, Cycle, Orient);
			break;

		case IE_ANI_PST_STAND:
			NewResRef.Format("{}STD{}{}{}{}", ResRefBase[0], ResRefBase[1], ResRefBase[2], ResRefBase[3], ResRefBase[4]);
			Cycle = SixteenToFive[Orient];
			break;
		case IE_ANI_PST_GHOST: // pst static animations
			//still doesn't handle the second cycle of the golem anim
			Cycle = 0;
			NewResRef = AvatarTable[AvatarsRowNum].Prefixes[Part];
			break;
		default:
			error("CharAnimations", "Unknown animation type in avatars.2da row: {}", AvatarsRowNum);
	}
}

void CharAnimations::GetEquipmentResRef(AnimRef equipRef, bool offhand,
					ResRef& dest, unsigned char& Cycle,
					const EquipResRefData& equip) const
{
	switch (GetAnimType()) {
		case IE_ANI_FOUR_FILES:
		case IE_ANI_FOUR_FILES_2:
			GetLREquipmentRef(dest, Cycle, equipRef, offhand, equip);
			break;
		case IE_ANI_CODE_MIRROR:
			GetVHREquipmentRef(dest, Cycle, equipRef, offhand, equip);
			break;
		case IE_ANI_CODE_MIRROR_2:
		case IE_ANI_CODE_MIRROR_3:
			// the weapon keeps the cycles of a whole group in one file, eg. msahg1sp for a spear
			dest.Format("{}{}{}", ResRefBase, equip.Suffix, equipRef);
			Cycle = equip.Cycle;
			break;
		case IE_ANI_TWO_FILES_3:
		case IE_ANI_TWO_FILES_3B:
			// only the first letter of the look is part of the name, eg. mskassd for a sword (S1)
			dest.Format("{}{}{}", ResRefBase, equipRef[0], equip.Suffix);
			Cycle = equip.Cycle;
			break;
		case IE_ANI_TWENTYTWO:
			GetMHREquipmentRef(dest, Cycle, equipRef, offhand, equip);
			break;
		default:
			error("CharAnimations", "Unsupported animation type for equipment animation.");
	}
}

const int* CharAnimations::GetZOrder(unsigned char Orient) const
{
	switch (GetAnimType()) {
		case IE_ANI_CODE_MIRROR:
			// the eastern orientations are mirrored, so the left hand is always the near one
			if (leftHandedWeapon && Orient != 8) return zOrder_Mirror16[0];
			return zOrder_Mirror16[Orient];
		case IE_ANI_TWENTYTWO:
			if (leftHandedWeapon) return zOrder_8Left[Orient / 2];
			return zOrder_8[Orient / 2];
		case IE_ANI_FOUR_FILES:
		case IE_ANI_FOUR_FILES_2:
			// there are pictures of only 8 directions
			Orient &= ~1;
			// the weapon is behind the body when it is in the far hand or when the actor is seen from behind;
			// bows are held in the left hand, everything else in the right one
			if (Orient == 8 || (toupper(WeaponRef[0]) == 'B' ? Orient > 8 : Orient > 2 && Orient < 8)) {
				return zOrder_TwoPiece;
			}
			return nullptr;
		case IE_ANI_TWO_PIECE:
			return zOrder_TwoPiece;
		case IE_ANI_TWO_FILES_3:
		case IE_ANI_TWO_FILES_3B:
			// bg2 draws the weapon behind the body when it is in the far hand or when the actor is seen from behind,
			// the iwds always draw it on top; there are pictures of only 8 directions
			if (core->HasFeature(GFFlags::IWD_REST_SPAWNS) || core->HasFeature(GFFlags::RULES_3ED)) return nullptr;
			Orient &= ~1;
			return Orient > 2 && Orient < 10 ? zOrder_TwoPiece : nullptr;
		default:
			return nullptr;
	}
}


void CharAnimations::AddPSTSuffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient) const
{
	const char* Prefix;
	static const char prefixes[2][4] = { "sf2", "sf1" };
	int flip = RandomFlip();
	if (stance == IE_ANI_RUN && !AvatarTable[AvatarsRowNum].RunScale) {
		stance = IE_ANI_WALK;
	}

	switch (stance) {
		case IE_ANI_ATTACK_JAB: //there is no third attack animation
		case IE_ANI_ATTACK_BACKSLASH:
			Cycle = SixteenToFive[Orient];
			dest.Format("{}at2{}", ResRefBase[0], ResRefBase.begin() + 1);
			if (gamedata->Exists(dest, IE_BAM_CLASS_ID, true)) {
				return;
			}
			Prefix = "at1";
			break;
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			Cycle = SixteenToFive[Orient];
			Prefix = "at1";
			break;
		case IE_ANI_DAMAGE:
			Cycle = SixteenToFive[Orient];
			Prefix = "hit";
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			Cycle = SixteenToFive[Orient];
			Prefix = "gup";
			break;
		case IE_ANI_AWAKE:
			Cycle = SixteenToFive[Orient];
			Prefix = "std";
			break;
		case IE_ANI_READY:
			Cycle = SixteenToFive[Orient];
			Prefix = "stc";
			break;
		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_TWITCH:
			Cycle = SixteenToFive[Orient];
			Prefix = "dfb";
			break;
		case IE_ANI_RUN:
			Cycle = SixteenToNine[Orient];
			Prefix = "run";
			break;
		case IE_ANI_WALK:
			Cycle = SixteenToNine[Orient];
			Prefix = "wlk";
			break;
		case IE_ANI_CAST:
			Cycle = SixteenToFive[Orient];
			Prefix = "sp1";
			break;
		case IE_ANI_CONJURE:
			Cycle = SixteenToFive[Orient];
			Prefix = "sp2";
			break;
		case IE_ANI_HEAD_TURN:
			Cycle = SixteenToFive[Orient];

			for (int i = flip; i < 2 + flip; ++i) {
				dest.Format("{}{}{}", ResRefBase[0], prefixes[i % 2], ResRefBase.begin() + 1);
				if (gamedata->Exists(dest, IE_BAM_CLASS_ID, true)) {
					return;
				}
			}

			// nothing was found, try with IE_ANI_READY
			stance = MaybeOverrideStance(IE_ANI_READY);
			AddPSTSuffix(dest, stance, Cycle, Orient);
			return;
		case IE_ANI_PST_START:
			Cycle = 0;
			Prefix = "ms1";
			break;
		default: //just in case
			Cycle = SixteenToFive[Orient];
			Prefix = "stc";
			Log(DEBUG, "CharAnimation", "Unhandled pst stance: {}", stance);
			break;
	}
	dest.Format("{}{}{}", ResRefBase[0], Prefix, ResRefBase.begin() + 1);
}

void CharAnimations::AddVHR2Suffix(ResRef& dest, unsigned char stance,
				   unsigned char& Cycle, orient_t Orient) const
{
	Cycle = SixteenToNine[Orient];

	switch (stance) {
		case IE_ANI_ATTACK: //temporarily
		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g21");
			Cycle += 9;
			break;

		case IE_ANI_ATTACK_SLASH:
			dest.Append("g2");
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append("g22");
			Cycle += 18;
			break;

		case IE_ANI_CAST: //looping
			dest.Append("g25");
			Cycle += 45;
			break;

		case IE_ANI_CONJURE: //ending
			dest.Append("g26");
			Cycle += 54;
			break;

		case IE_ANI_SHOOT:
			dest.Append("g23");
			Cycle += 27;
			break;

		case IE_ANI_HEAD_TURN:
		case IE_ANI_AWAKE:
			dest.Append("g12");
			Cycle += 18;
			break;

		case IE_ANI_TWITCH:
			dest.Append("g15");
			Cycle += 45;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_EMERGE:
		case IE_ANI_GET_UP:
		case IE_ANI_PST_START:
			dest.Append("g14");
			Cycle += 36;
			break;

		case IE_ANI_DAMAGE:
			dest.Append("g13");
			Cycle += 27;
			break;

		case IE_ANI_READY:
			dest.Append("g1");
			Cycle += 9;
			break;

		case IE_ANI_WALK:
			dest.Append("g11");
			break;

		case IE_ANI_HIDE:
			dest.Append("g22");
			break;
		default:
			error("CharAnimation", "VHR2 Animation: unhandled stance: {} {}", dest, stance);
	}
}

void CharAnimations::AddVHR3Suffix(ResRef& dest, unsigned char stance,
				   unsigned char& Cycle, orient_t Orient) const
{
	Cycle = SixteenToNine[Orient];

	switch (stance) {
		case IE_ANI_ATTACK: //temporarily
		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g21");
			Cycle += 9;
			break;

		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_CONJURE:
			dest.Append("g2");
			break;

		case IE_ANI_CAST: // only the elementals have a picture for it
			dest.Append("g2");
			if (ResRefBase == "MEAE") Cycle += 45;
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append("g22");
			Cycle += 18;
			break;

		case IE_ANI_SHOOT:
			dest.Append("g23");
			Cycle += 27;
			break;

		case IE_ANI_HEAD_TURN:
		case IE_ANI_AWAKE:
		case IE_ANI_HIDE:
			dest.Append("g12");
			Cycle += 18;
			break;

		case IE_ANI_TWITCH:
			dest.Append("g15");
			Cycle += 45;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_EMERGE:
		case IE_ANI_GET_UP:
		case IE_ANI_PST_START:
			dest.Append("g14");
			Cycle += 36;
			break;

		case IE_ANI_DAMAGE:
			dest.Append("g13");
			Cycle += 27;
			break;

		case IE_ANI_READY:
			dest.Append("g1");
			Cycle += 9;
			break;

		case IE_ANI_WALK:
			dest.Append("g11");
			break;
		default:
			error("CharAnimation", "VHR3 Animation: unhandled stance: {} {}", dest, stance);
	}
}

// Note: almost like SixSuffix
void CharAnimations::AddFFSuffix(ResRef& dest, unsigned char stance,
				 unsigned char& Cycle, orient_t Orient, int Part) const
{
	Cycle = SixteenToNine[Orient];
	switch (stance) {
		case IE_ANI_WALK:
			dest.Append("g1");
			break;

		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_SHOOT:
			dest.Append("g3");
			break;

		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g3");
			Cycle += 16;
			break;

		case IE_ANI_ATTACK_JAB:
		case IE_ANI_CAST:
		case IE_ANI_CONJURE:
			dest.Append("g3");
			Cycle += 32;
			break;

		case IE_ANI_HEAD_TURN: //could be wrong
		case IE_ANI_HIDE: //could be wrong
		case IE_ANI_AWAKE:
			dest.Append("g2");
			break;

		case IE_ANI_READY:
			dest.Append("g2");
			Cycle += 16;
			break;

		case IE_ANI_DAMAGE:
			dest.Append("g2");
			Cycle += 32;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
			dest.Append("g2");
			Cycle += 48;
			break;

		case IE_ANI_TWITCH:
			dest.Append("g2");
			Cycle += 64;
			break;

		default:
			error("CharAnimation", "Four frames Animation: unhandled stance: {} {}", dest, stance);
	}
	dest[dest.length()] = static_cast<char>(Part + '1');
}

// demigorgon's 4-part animation
void CharAnimations::AddFF2Suffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient, int Part) const
{
	Cycle = SixteenToNine[Orient];
	switch (stance) {
		case IE_ANI_HEAD_TURN:
			dest.Append("g101");
			break;

		case IE_ANI_READY:
		case IE_ANI_AWAKE:
		case IE_ANI_SHOOT: // no pictures
			dest.Append("g102");
			Cycle += 9;
			break;

		case IE_ANI_WALK:
			dest.Append("g101");
			break;

		case IE_ANI_CAST:
		case IE_ANI_CONJURE:
			dest.Append("g205");
			Cycle += 45;
			break;

		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			dest.Append("g206");
			Cycle += 54;
			break;

		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g202");
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append("g203");
			Cycle += 18;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			dest.Append("g104");
			Cycle += 36;
			break;

		case IE_ANI_TWITCH:
		case IE_ANI_DAMAGE:
			dest.Append("g103");
			Cycle += 27;
			break;

		default:
			error("CharAnimation", "Four frames 2 Animation: unhandled stance: {} {}", dest, stance);
	}

	// change the placeholder 0 to a part number
	dest[dest.length() - 2] = static_cast<char>(Part + '1');
}

void CharAnimations::AddNFSuffix(ResRef& dest, unsigned char stance,
				 unsigned char& Cycle, orient_t Orient, int Part) const
{
	Cycle = SixteenToNine[Orient];

	std::string prefix = fmt::format("{}{}{}{}{}", dest, StancePrefix[stance], (Part + 1) % 100, CyclePrefix[stance], Cycle);
	if (prefix.length() > 8) {
		prefix.resize(8);
	}
	StringToLower(prefix.begin(), prefix.end(), dest.begin());
	Cycle = (ieByte) (Cycle + CycleOffset[stance]);
}

void CharAnimations::AddVHRSuffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient, EquipResRefData& EquipData) const
{
	Cycle = SixteenToNine[Orient];
	switch (stance) {
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			dest.Append(SlashPrefix[WeaponType]);
			EquipData.Suffix = SlashPrefix[WeaponType];
			break;

		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append(BackPrefix[WeaponType]);
			EquipData.Suffix = BackPrefix[WeaponType];
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append(JabPrefix[WeaponType]);
			EquipData.Suffix = JabPrefix[WeaponType];
			break;

		case IE_ANI_AWAKE:
			dest.Append("g17");
			EquipData.Suffix = "g1";
			Cycle += 63;
			break;

		case IE_ANI_CAST: //looping
			dest.Append("ca");
			EquipData.Suffix = "ca";
			break;

		case IE_ANI_CONJURE: //ending
			dest.Append("ca");
			EquipData.Suffix = "ca";
			Cycle += 9;
			break;

		case IE_ANI_DAMAGE:
			dest.Append("g14");
			EquipData.Suffix = "g1";
			Cycle += 36;
			break;

		case IE_ANI_DIE:
			dest.Append("g15");
			EquipData.Suffix = "g1";
			Cycle += 45;
			break;
			//I cannot find an emerge animation...
			//Maybe is Die reversed
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_SLEEP:
		case IE_ANI_PST_START:
			dest.Append("g19");
			EquipData.Suffix = "g1";
			Cycle += 81;
			break;

		case IE_ANI_HEAD_TURN:
			if (RandomFlip()) {
				dest.Append("g12");
				Cycle += 18;
			} else {
				dest.Append("g18");
				Cycle += 72;
			}
			EquipData.Suffix = "g1";
			break;

			//Unknown... maybe only a transparency effect apply
		case IE_ANI_HIDE:
			break;

		case IE_ANI_READY:
			if (WeaponType == IE_ANI_WEAPON_2H) {
				dest.Append("g13");
				Cycle += 27;
			} else {
				dest.Append("g1");
				Cycle += 9;
			}
			EquipData.Suffix = "g1";
			break;
			//This depends on the ranged weapon equipped
		case IE_ANI_SHOOT:
			dest.Append(RangedPrefix[RangedType]);
			EquipData.Suffix = RangedPrefix[RangedType];
			break;

		case IE_ANI_TWITCH:
			dest.Append("g16");
			EquipData.Suffix = "g1";
			Cycle += 54;
			break;

		case IE_ANI_WALK:
			dest.Append("g11");
			EquipData.Suffix = "g1";
			break;

		default:
			error("CharAnimation", "VHR Animation: unhandled stance: {} {}", dest, stance);
	}
	EquipData.Cycle = Cycle;
}

void CharAnimations::GetVHREquipmentRef(ResRef& dest, unsigned char& Cycle,
					AnimRef equipRef, bool offhand,
					const EquipResRefData& equip) const
{
	Cycle = equip.Cycle;

	dest.Format("wq{}{}", GetSize(), equipRef);
	if (offhand) {
		dest.Append("o");
	}
	dest.Append(equip.Suffix);
}

void CharAnimations::AddSixSuffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient) const
{
	switch (stance) {
		case IE_ANI_WALK:
			dest.Append("g1");
			Cycle = Orient;
			break;

		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			dest.Append("g3");
			Cycle = Orient;
			break;

		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g3");
			Cycle = 16 + Orient;
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append("g3");
			Cycle = 32 + Orient;
			break;

		case IE_ANI_HEAD_TURN: //could be wrong
		case IE_ANI_AWAKE:
		case IE_ANI_CAST: //could be wrong
		case IE_ANI_CONJURE:
			dest.Append("g2");
			Cycle = 0 + Orient;
			break;

		case IE_ANI_READY:
		case IE_ANI_SHOOT: // no pictures
		case IE_ANI_HIDE: //could be wrong
			dest.Append("g2");
			Cycle = 16 + Orient;
			break;

		case IE_ANI_DAMAGE:
			dest.Append("g2");
			Cycle = 32 + Orient;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
			dest.Append("g2");
			Cycle = 48 + Orient;
			break;

		case IE_ANI_TWITCH:
			dest.Append("g2");
			Cycle = 64 + Orient;
			break;

		default:
			error("CharAnimation", "Six Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient > 9) {
		dest.Append("e");
	}
}

void CharAnimations::AddLR2Suffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient) const
{
	Orient = orient_t(Orient / 2);

	switch (stance) {
		case IE_ANI_READY:
		case IE_ANI_CAST: //looping
		case IE_ANI_CONJURE: //ending
		case IE_ANI_HIDE:
		case IE_ANI_WALK:
		case IE_ANI_AWAKE:
			Cycle = 0 + Orient;
			break;

		case IE_ANI_SHOOT:
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_BACKSLASH:
		case IE_ANI_ATTACK_JAB:
		case IE_ANI_HEAD_TURN:
			Cycle = 8 + Orient;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
			Cycle = 24 + Orient;
			break;

		case IE_ANI_DAMAGE:
			Cycle = 16 + Orient;
			break;

		case IE_ANI_TWITCH:
			Cycle = 32 + Orient;
			break;
		default:
			error("CharAnimation", "LR2 Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient >= 4) {
		dest.Append("g1e");
	} else {
		dest.Append("g1");
	}
}

void CharAnimations::AddMHRSuffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient, EquipResRefData& EquipData) const
{
	Orient = orient_t(Orient / 2);

	switch (stance) {
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			dest.Append(SlashPrefix[WeaponType]);
			EquipData.Suffix = SlashPrefix[WeaponType];
			Cycle = Orient;
			break;

		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append(BackPrefix[WeaponType]);
			EquipData.Suffix = BackPrefix[WeaponType];
			Cycle = Orient;
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append(JabPrefix[WeaponType]);
			EquipData.Suffix = JabPrefix[WeaponType];
			Cycle = Orient;
			break;

		case IE_ANI_READY:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			if (WeaponType == IE_ANI_WEAPON_2W) {
				Cycle = 24 + Orient;
			} else {
				Cycle = 8 + Orient;
			}
			break;

		case IE_ANI_CAST: //looping
			dest.Append("ca");
			EquipData.Suffix = "ca";
			Cycle = Orient;
			break;

		case IE_ANI_CONJURE: //ending
			dest.Append("ca");
			EquipData.Suffix = "ca";
			Cycle = 8 + Orient;
			break;

		case IE_ANI_DAMAGE:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 40 + Orient;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_GET_UP:
		case IE_ANI_PST_START:
		case IE_ANI_EMERGE: // I cannot find an emerge animation... Maybe it is Die reversed
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 48 + Orient;
			break;
		case IE_ANI_HEAD_TURN:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 32 + Orient;
			break;

			//Unknown... maybe only a transparency effect apply
		case IE_ANI_HIDE:
			break;

		case IE_ANI_AWAKE:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 16 + Orient;
			break;

			//This depends on the ranged weapon equipped
		case IE_ANI_SHOOT:
			dest.Append(RangedPrefixOld[RangedType]);
			EquipData.Suffix = RangedPrefixOld[RangedType];
			Cycle = Orient;
			break;

		case IE_ANI_TWITCH:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 56 + Orient;
			break;

		case IE_ANI_WALK:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = Orient;
			break;
		default:
			error("CharAnimation", "MHR Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient >= 5) {
		dest.Append("e");
		EquipData.Suffix.Append("e");
	}
	// NOTE: the two shadow animations (cshd, sshd) also have x-suffixed files,
	// but those are used (instead of the eastern ones) only if sprite
	// mirroring is on. "Mirror sprites" in bgee.lua, probably what was
	// SoftMirrorBlt in the original ini. Pretty useless.
	EquipData.Cycle = Cycle;
}

void CharAnimations::GetMHREquipmentRef(ResRef& dest, unsigned char& Cycle,
					AnimRef equipRef, bool offhand,
					const EquipResRefData& equip) const
{
	Cycle = equip.Cycle;
	if (offhand) {
		//i think there is no offhand stuff for bg1, lets use the bg2 equivalent here?
		dest.Format("wq{}{}o{}", GetSize(), equipRef, equip.Suffix);
	} else {
		dest.Format("wp{}{}{}", GetSize(), equipRef, equip.Suffix);
	}
}

void CharAnimations::AddTwoFileSuffix(ResRef& dest, unsigned char stance,
				      unsigned char& Cycle, orient_t Orient) const
{
	switch (stance) {
		case IE_ANI_HEAD_TURN:
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_DAMAGE:
			Cycle = 24 + Orient / 2;
			break;
		case IE_ANI_TWITCH:
			Cycle = 40 + Orient / 2;
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_PST_START:
			Cycle = 32 + Orient / 2;
			break;
		case IE_ANI_WALK:
			Cycle = Orient / 2;
			break;
		default:
			Cycle = 8 + Orient / 2;
			break;
	}
	dest.Append("g1");
	if (Orient > 9) {
		dest.Append("e");
	}
}

void CharAnimations::AddTwoFiles5Suffix(ResRef& dest, unsigned char stance,
					unsigned char& Cycle, orient_t Orient) const
{
	Cycle = SixteenToNine[Orient];

	switch (stance) {
		case IE_ANI_WALK:
			dest.Append("g1");
			break;
		case IE_ANI_READY:
			Cycle += 9;
			dest.Append("g1");
			break;
		case IE_ANI_DAMAGE:
			Cycle += 27;
			dest.Append("g1");
			break;
		case IE_ANI_TWITCH:
			Cycle += 45;
			dest.Append("g1");
			break;
		case IE_ANI_DIE: // 36 is kneeling, not used in the original
		case IE_ANI_SLEEP: // dead but not quite dead...
			Cycle += 54;
			dest.Append("g1");
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			Cycle += 63;
			dest.Append("g1");
			break;
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			dest.Append("g2");
			break;
		case IE_ANI_ATTACK_BACKSLASH:
			Cycle += 9;
			dest.Append("g2");
			break;
		case IE_ANI_ATTACK_JAB:
			Cycle += 18;
			dest.Append("g2");
			break;
		case IE_ANI_SHOOT:
			Cycle += 27;
			dest.Append("g2");
			break;
		// yet another attack
		//	Cycle += 36;
		//	suffix = "g2";
		//	break;
		case IE_ANI_CAST: //looping
			Cycle += 45;
			dest.Append("g2");
			break;
		case IE_ANI_CONJURE: //ending
			Cycle += 54;
			dest.Append("g2");
			break;
		case IE_ANI_HEAD_TURN:
		default:
			Cycle += 18;
			dest.Append("g1");
	}
}

void CharAnimations::AddLRSuffix2(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient, EquipResRefData& EquipData) const
{
	switch (stance) {
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_JAB: //there is no third attack animation
			dest.Append("g2");
			EquipData.Suffix = "g2";
			Cycle = Orient / 2;
			break;
		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g2");
			EquipData.Suffix = "g2";
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_SHOOT:
			dest.Append("g2");
			EquipData.Suffix = "g2";
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_WALK:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = Orient / 2;
			break;
		case IE_ANI_READY:
		case IE_ANI_CAST: // no pictures
		case IE_ANI_CONJURE:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_HEAD_TURN: //could be wrong
		case IE_ANI_AWAKE:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_DAMAGE:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 24 + Orient / 2;
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 32 + Orient / 2;
			break;
		case IE_ANI_HIDE:
		case IE_ANI_TWITCH:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 40 + Orient / 2;
			break;
		default:
			error("CharAnimation", "LRSuffix2 Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient > 9) {
		dest.Append("e");
		EquipData.Suffix.Append("e");
	}
	// only slimes, basilisks and a few others have pictures of spitting
	if (stance == IE_ANI_SHOOT) {
		auto af = gamedata->GetFactoryResourceAs<const AnimationFactory>(dest, IE_BAM_CLASS_ID, true);
		if (af && af->GetCycleCount() <= Cycle) Cycle -= 16;
	}
	EquipData.Cycle = Cycle;
}

void CharAnimations::AddTwoPieceSuffix(ResRef& dest, unsigned char stance,
				       unsigned char& Cycle, orient_t Orient, int Part) const
{
	if (Part == 1) {
		dest.Append("d");
	}

	switch (stance) {
		case IE_ANI_DIE:
			dest.Append("g1");
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_TWITCH:
		case IE_ANI_SLEEP:
			dest.Append("g1");
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_READY:
		case IE_ANI_DAMAGE:
			dest.Append("g1");
			Cycle = 24 + Orient / 2;
			break;
		case IE_ANI_WALK: // underground
		case IE_ANI_HEAD_TURN:
		case IE_ANI_AWAKE:
			dest.Append("g2");
			Cycle = Orient / 2;
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			dest.Append("g2");
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_HIDE:
			dest.Append("g2");
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_BACKSLASH:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_JAB:
			dest.Append("g3");
			Cycle = Orient / 2;
			break;
		case IE_ANI_CAST:
		case IE_ANI_CONJURE:
		case IE_ANI_SHOOT:
			dest.Append("g3");
			Cycle = 8 + Orient / 2;
			break;
		default:
			error("CharAnimation", "Two-piece Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient > 9) {
		dest.Append("e");
	}
}

void CharAnimations::AddLRSuffix(ResRef& dest, unsigned char stance,
				 unsigned char& Cycle, orient_t Orient, EquipResRefData& EquipData) const
{
	switch (stance) {
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_JAB: //there is no third attack animation
			dest.Append("g2");
			EquipData.Suffix = "g2";
			Cycle = Orient / 2;
			break;
		case IE_ANI_ATTACK_BACKSLASH:
		case IE_ANI_CONJURE:
			dest.Append("g2");
			EquipData.Suffix = "g2";
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_SHOOT:
			dest.Append("g2");
			EquipData.Suffix = "g2";
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_WALK:
		case IE_ANI_HIDE: // unknown, just a guess
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = Orient / 2;
			break;
		case IE_ANI_READY:
		case IE_ANI_CAST: // they only move once they release the spell
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_AWAKE:
		case IE_ANI_HEAD_TURN: //could be wrong
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_DAMAGE:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 24 + Orient / 2;
			break;
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 32 + Orient / 2;
			break;
		case IE_ANI_TWITCH:
			dest.Append("g1");
			EquipData.Suffix = "g1";
			Cycle = 40 + Orient / 2;
			break;
		default:
			error("CharAnimation", "LR Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient > 9) {
		dest.Append("e");
		EquipData.Suffix.Append("e");
	}
	EquipData.Cycle = Cycle;
}

void CharAnimations::GetLREquipmentRef(ResRef& dest, unsigned char& Cycle,
				       AnimRef equipRef, bool /*offhand*/,
				       const EquipResRefData& equip) const
{
	// the only swords are long ones (S1) and, in the hands of kobolds, short ones (SS)
	// there are no pictures for anything else with that letter, eg. slings (SL) or spears (SP)
	if (equipRef[0] == 'S' && equipRef[1] != (ResRefBase == "MKOB" ? 'S' : '1')) return;
	// claws and fists (H6) aren't halberds (HB)
	if (equipRef[0] == 'H' && equipRef[1] != 'B') return;

	Cycle = equip.Cycle;
	// only the first letter of the look is part of the name, eg. mhobbg1 for a bow (BW)
	dest.Format("{}{}{}", ResRefBase, equipRef[0], equip.Suffix);
}

//Only for the ogre animation (MOGR)
void CharAnimations::AddLR3Suffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient) const
{
	switch (stance) {
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_JAB: //there is no third attack animation
			dest.Append("g2");
			Cycle = Orient / 2;
			break;
		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append("g2");
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_CONJURE:
			dest.Append("g3");
			Cycle = Orient / 2;
			break;
		case IE_ANI_WALK:
			dest.Append("g1");
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_READY:
		case IE_ANI_CAST: // they only move once they release the spell
		case IE_ANI_SHOOT: // no pictures
			dest.Append("g1");
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_HEAD_TURN: //could be wrong
		case IE_ANI_AWAKE:
		case IE_ANI_HIDE:
			dest.Append("g1");
			Cycle = Orient / 2;
			break;
		case IE_ANI_DAMAGE:
			dest.Append("g3");
			Cycle = 8 + Orient / 2;
			break;
		case IE_ANI_DIE:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
		case IE_ANI_SLEEP:
			dest.Append("g3");
			Cycle = 16 + Orient / 2;
			break;
		case IE_ANI_TWITCH:
			dest.Append("g3");
			Cycle = 24 + Orient / 2;
			break;
		default:
			error("CharAnimation", "LR3 Animation: unhandled stance: {} {}", dest, stance);
	}
	if (Orient > 9) {
		dest.Append("e");
	}
}

void CharAnimations::AddMMRSuffix(ResRef& dest, unsigned char stance,
				  unsigned char& Cycle, orient_t Orient, bool mirror) const
{
	if (mirror) {
		Cycle = SixteenToFive[Orient];
	} else {
		Cycle = Orient / 2;
	}

	// the second and the third attack are the other way round in the iwds
	const bool iwd = core->HasFeature(GFFlags::IWD_REST_SPAWNS) || core->HasFeature(GFFlags::RULES_3ED);

	switch (stance) {
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
			dest.Append("a1");
			break;

		case IE_ANI_ATTACK_BACKSLASH:
			dest.Append(StringView(iwd ? "a3" : "a2"));
			break;

		case IE_ANI_ATTACK_JAB:
			dest.Append(StringView(iwd ? "a2" : "a3"));
			break;

		case IE_ANI_SHOOT:
			dest.Append("a4");
			break;

		case IE_ANI_AWAKE:
		case IE_ANI_HEAD_TURN:
			dest.Append("sd");
			break;

		case IE_ANI_READY:
			dest.Append("sc");
			break;

		case IE_ANI_CONJURE:
			dest.Append("ca");
			break;

		case IE_ANI_CAST:
			dest.Append("sp");
			break;

		case IE_ANI_DAMAGE:
			dest.Append("gh");
			break;

		case IE_ANI_DIE:
			dest.Append("de");
			break;

		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
		case IE_ANI_PST_START:
			dest.Append("gu");
			break;

			//Unknown... maybe only a transparency effect apply
		case IE_ANI_HIDE:
			break;

		case IE_ANI_SLEEP:
			dest.Append("sl");
			break;

		case IE_ANI_TWITCH:
			dest.Append("tw");
			break;

		case IE_ANI_WALK:
			dest.Append("wk");
			break;
		default:
			error("CharAnimation", "MMR Animation: unhandled stance: {} {}", dest, stance);
	}
	if (!mirror && Orient > 9) {
		dest.Append("e");
	}
}

void CharAnimations::AddHLSuffix(ResRef& dest, unsigned char stance,
				 unsigned char& Cycle, orient_t Orient) const
{
	//even orientations in 'h', odd in 'l', and since the WALK animation
	//with fewer orientations is first in h, all other stances in that
	//file need to be offset by those cycles
	unsigned char offset = ((Orient % 2) ^ 1) * 8;

	switch (stance) {
		case IE_ANI_WALK:
			//only available in 8 orientations instead of the usual 16
			Cycle = 0 + Orient / 2;
			offset = 1;
			break;

		case IE_ANI_HEAD_TURN:
			Cycle = offset + Orient / 2;
			break;

		case IE_ANI_AWAKE:
		case IE_ANI_READY:
		//the following are not available
		case IE_ANI_CAST:
		case IE_ANI_CONJURE:
		case IE_ANI_HIDE:
		case IE_ANI_SHOOT:
		case IE_ANI_ATTACK:
		case IE_ANI_ATTACK_SLASH:
		case IE_ANI_ATTACK_BACKSLASH:
		case IE_ANI_ATTACK_JAB:
			Cycle = 8 + offset + Orient / 2;
			break;

		case IE_ANI_DAMAGE:
			Cycle = 16 + offset + Orient / 2;
			break;

		case IE_ANI_DIE:
		case IE_ANI_SLEEP:
		case IE_ANI_GET_UP:
		case IE_ANI_EMERGE:
			Cycle = 24 + offset + Orient / 2;
			break;

		case IE_ANI_TWITCH:
			Cycle = 32 + offset + Orient / 2;
			break;

		default:
			error("CharAnimation", "HL Animation: unhandled stance: {} {}", dest, stance);
	}
	if (offset) {
		dest.Append("hg1");
	} else {
		dest.Append("lg1");
	}
	if (Orient > 9) {
		dest.Append("e");
	}
}

void CharAnimations::PulseRGBModifiers()
{
	tick_t time = GetMilliseconds();

	// 30 steps per second
	constexpr tick_t step = 33;
	if (time - lastModUpdate <= step)
		return;

	if (time - lastModUpdate > 10 * step) lastModUpdate = time - step;

	tick_t inc = (time - lastModUpdate) / step;

	const auto advance = [inc](RGBModifier& mod) {
		if (mod.type == RGBModifier::NONE || mod.speed <= 0) return false;

		mod.phase += inc;
		// reset if done
		if (mod.phase > 2 * mod.speed) {
			mod.type = RGBModifier::NONE;
			mod.phase = 0;
			mod.speed = 0;
		}
		return true;
	};

	if (advance(flash)) {
		for (bool& c : change) {
			c = true;
		}
	}

	// only glows pulse
	for (size_t i = 0; i < UnderType(PaletteType::MAX) * 8; ++i) {
		if (advance(ColorMods[i][RGBModifier::ADD])) {
			MarkLocationChanged(change, i >> 3);
		}
	}

	const auto shines = [](const RGBModifier& mod) {
		return mod.type == RGBModifier::BRIGHTEN || mod.type == RGBModifier::ADD;
	};
	bool bright = shines(flash);
	for (const auto& mods : ColorMods) {
		bright = bright || std::any_of(std::begin(mods), std::end(mods), shines);
	}
	if (bright != darkenedPalettes) {
		darkenedPalettes = bright;
		std::fill(change.begin(), change.end(), true);
	}

	for (const PaletteType i : EnumIterator<PaletteType>()) {
		if (change[i]) {
			change[i] = false;
			SetupColors(i);
		}
	}

	lastModUpdate += inc * step;
}

// returns true if the palettes take care of it, so there's no need to do that when drawing
bool CharAnimations::SetLight(const Color& color)
{
	if (darkenedPalettes && color != light) {
		std::fill(change.begin(), change.end(), true);
	}
	light = color;
	return darkenedPalettes;
}

// lightens towards white, so bright colours change less than dark ones
static inline uint8_t AddGlow(uint8_t src, unsigned int glow) noexcept
{
	return 255 - (((255 - src) * (255 - glow)) >> 8);
}

static inline void applyMod(const Color& src, Color& dest, const RGBModifier& mod) noexcept
{
	dest.a = src.a;

	if (mod.speed < 0) {
		if (mod.type == RGBModifier::TINT) {
			dest.r = ((unsigned int) src.r * mod.rgb.r) >> 8;
			dest.g = ((unsigned int) src.g * mod.rgb.g) >> 8;
			dest.b = ((unsigned int) src.b * mod.rgb.b) >> 8;
		} else if (mod.type == RGBModifier::BRIGHTEN) {
			unsigned int r = (unsigned int) src.r * mod.rgb.r;
			if (r & (~0x7FF)) r = 0x7FF;
			dest.r = r >> 3;

			unsigned int g = (unsigned int) src.g * mod.rgb.g;
			if (g & (~0x7FF)) g = 0x7FF;
			dest.g = g >> 3;

			unsigned int b = (unsigned int) src.b * mod.rgb.b;
			if (b & (~0x7FF)) b = 0x7FF;
			dest.b = b >> 3;
		} else if (mod.type == RGBModifier::ADD) {
			dest.r = AddGlow(src.r, mod.rgb.r);
			dest.g = AddGlow(src.g, mod.rgb.g);
			dest.b = AddGlow(src.b, mod.rgb.b);
		} else {
			dest = src;
		}
	} else if (mod.speed > 0) {
		// TODO: a sinewave will probably look better
		int phase = GetStrength(mod);

		if (mod.type == RGBModifier::TINT) {
			dest.r = ((unsigned int) src.r * (256 * 256 + phase * mod.rgb.r - 256 * phase)) >> 16;
			dest.g = ((unsigned int) src.g * (256 * 256 + phase * mod.rgb.g - 256 * phase)) >> 16;
			dest.b = ((unsigned int) src.b * (256 * 256 + phase * mod.rgb.b - 256 * phase)) >> 16;
		} else if (mod.type == RGBModifier::BRIGHTEN) {
			unsigned int r = src.r + (256 * 256 + phase * mod.rgb.r - 256 * phase);
			if (r & (~0x7FFFF)) r = 0x7FFFF;
			dest.r = r >> 11;

			unsigned int g = src.g * (256 * 256 + phase * mod.rgb.g - 256 * phase);
			if (g & (~0x7FFFF)) g = 0x7FFFF;
			dest.g = g >> 11;

			unsigned int b = src.b * (256 * 256 + phase * mod.rgb.b - 256 * phase);
			if (b & (~0x7FFFF)) b = 0x7FFFF;
			dest.b = b >> 11;
		} else if (mod.type == RGBModifier::ADD) {
			dest.r = AddGlow(src.r, (phase * mod.rgb.r) >> 8);
			dest.g = AddGlow(src.g, (phase * mod.rgb.g) >> 8);
			dest.b = AddGlow(src.b, (phase * mod.rgb.b) >> 8);
		} else {
			dest = src;
		}
	} else {
		dest = src;
	}
}

Palette SetupGlobalRGBModification(const Holder<Palette>& src, const RGBModifier& mod) noexcept
{
	Palette pal;
	Palette::Colors buffer;

	auto srcData = src->ColorData();
	// don't modify the transparency and shadow colour
	for (int i = 0; i < 2; ++i) {
		buffer[i] = srcData[i];
	}

	for (int i = 2; i < 256; ++i) {
		applyMod(srcData[i], buffer[i], mod);
	}

	pal.CopyColors(buffer);

	return pal;
}

Palette SetupPaperdollColours(const ieDword* colors, unsigned int type) noexcept
{
	unsigned int s = Clamp<ieDword>(8 * type, 0, 8 * sizeof(ieDword) - 1);
	constexpr uint8_t numCols = 12;
	Palette pal;
	Palette::Colors buffer;

	enum class PALETTES : uint8_t {
		METAL = 0,
		MINOR,
		MAJOR,
		SKIN,
		LEATHER,
		ARMOR,
		HAIR,
		END
	};

	for (uint8_t idx = 0; idx < UnderType(PALETTES::END); ++idx) {
		const auto& pal12 = core->GetPalette12(colors[idx] >> s);
		std::copy(pal12.begin(), pal12.end(), buffer.begin() + 0x04 + (idx * numCols));
	}

	buffer[1] = Color(0, 0, 0, 255); // shadows, will be half-trans'ed when required
	// just black, but in use: eg. at the knees of CEFC4 in bg2
	buffer[2] = Color(0, 0, 0, 255);
	buffer[3] = Color(0, 0, 0, 255);

	pal.CopyColors(buffer);
	MixMaterials(pal);
	return pal;
}

Holder<Sprite2D> GetPaperdollImage(const ResRef& resref, const ieDword* colors, Holder<Sprite2D>& picture2, unsigned int type)
{
	auto af = gamedata->GetFactoryResourceAs<const AnimationFactory>(resref, IE_BAM_CLASS_ID);
	if (!af) {
		Log(WARNING, "GetPaperdollImage", "BAM/PLT not found for ref: {}", resref);
		return nullptr;
	}

	if (af->GetFrameCount() < 2) {
		return nullptr;
	}

	// mod paperdolls can be unsorted (Longer Road Irenicus cycle: 1 1 0)
	Holder<Sprite2D> first;
	Holder<Sprite2D> second;
	for (AnimationFactory::index_t i = 0; i < af->GetCycleSize(0); ++i) {
		auto spr = af->GetFrame(i, 0);
		if (first == nullptr) {
			first = std::move(spr);
		} else if (second == nullptr && spr != first) {
			second = std::move(spr);
			break;
		}
	}
	assert(first && second);
	picture2 = second->copy();
	picture2->Frame.y -= 80;

	Holder<Sprite2D> spr = first->copy();

	if (colors) {
		Holder<Palette> pal = MakeHolder<Palette>(*spr->GetPalette());
		*pal = SetupPaperdollColours(colors, type);
		pal->TranslucentShadowColor(core->GetDictionary().Get("Translucent Shadows", 0));
		spr->SetPalette(pal);
		picture2->SetPalette(pal);
	}

	return spr;
}

}
