// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef GAMEDATA_H
#define GAMEDATA_H

#include "SClassID.h"
#include "exports.h"
#include "ie_types.h"
#include "versions.h"

#include "Cache.h"
#include "CharAnimations.h"
#include "DisplayMessage.h"
#include "Effect.h"
#include "Factory.h"
#include "Holder.h"
#include "Item.h"
#include "Palette.h"
#include "Resource.h"
#include "ResourceManager.h"
#include "Spell.h"
#include "SrcMgr.h"
#include "TableMgr.h"

#include <array>
#include <map>
#include <vector>

namespace GemRB {

static const ResRef SevenEyes[7] = { "spin126", "spin127", "spin128", "spin129", "spin130", "spin131", "spin132" };

class Actor;
class ScriptedAnimation;
class Sprite2D;
class Store;
class VEFObject;
enum class Difficulty;

struct IWDIDSEntry {
	ieDword value;
	ieWord stat = USHRT_MAX;
	DiffMode relation;
};

struct SpecialSpellType {
	ResRef resref;
	int flags;
	int amount;
	int bonus_limit;
};
enum SpecialSpell {
	Identify = 1, // any spell that cannot be cast from the menu
	Silence = 2, // any spell that can be cast in silence
	Surge = 4, // any spell that cannot be cast during a wild surge
	Rest = 8, // any spell that is cast upon rest if memorized
	HealAll = 16, // any healing spell that is cast upon rest at more than one target (healing circle, mass cure)
	AreaTarget = 32, // any spell that requires their ability header targets changed to area (knock)
	DeadTarget = 64, // any spell that can target dead actors despite its target type being 1 (pst)
	NoClone = 128, // any spell that shouldn't be copied to simulacra
};

struct SurgeSpell {
	ResRef spell;
	ieStrRef message;
};

// weapon styles and bonuses
enum class WS : uint16_t {
	None,
	TwoHanded,
	SingleWeapon,
	SwordAndShield,
	TwoWeapons,

	count
};
enum class WSB : uint16_t {
	DamageRight,
	DamageLeft,
	THAC0Right,
	THAC0Left,
	ACBase,
	ACMissile,
	Speed,
	CriticalRoll,

	count
};

// what happens when in a combat round, in ticks since its start
struct CombatRound {
	struct Attack {
		ieByte number; // which one it is, starting with 1
		ieWord swing; // the start of its animation
		ieWord roll; // the attack itself
	};
	std::vector<Attack> attacks;
	std::vector<ieWord> flourishes; // swings that are just for show
};

// item usability array
struct ItemUseType {
	ResRef table; // which table contains the stat usability flags
	ieByte stat; // which actor stat we talk about
	ieByte mcol; // which column should be matched against the stat
	ieByte vcol; // which column has the bit value for it
	ieByte which; // which item dword should be used (1 = kit)
};

struct Explore {
	int LargeFog;
	// NOTE: iwds supported also much higher values than 30, but there is no known need for that #1460
	static constexpr int MaxVisibility = 30;
	int VisibilityPerimeter = 0; // calculated from MaxVisibility
	std::array<std::vector<SearchmapPoint>, MaxVisibility> VisibilityMasks;
	bool inited = false;

	void Init() noexcept;
	const Explore* Get() // used to delay init, so GFFlags can get loaded beforehand
	{
		if (!inited) {
			Init();
			inited = true;
		}
		return this;
	}

private:
	void AddLOS(int destx, int desty, int slot);
};

class GEM_EXPORT GameData : public ResourceManager {
public:
	GameData() = default;
	GameData(const GameData&) = delete;
	GameData& operator=(const GameData&) = delete;
	~GameData();

	using index_t = uint16_t;

	/** Returns actor */
	Actor* GetCreature(const ResRef& creature, unsigned int PartySlot = 0);
	/** Returns a PC index, by loading a creature */
	int LoadCreature(const ResRef& creature, unsigned int PartySlot, bool character = false, CREVersion versionOverride = CREVersion::GemRB);


	// 2DA table functions.
	// (See also the AutoTable class)

	/** Loads a 2DA Table, returns -1 on error or the Table Index on success */
	AutoTable LoadTable(const ResRef& tableRef, bool silent = false);

	Holder<Palette> GetPalette(const ResRef& resname);

	Item* GetItem(const ResRef& resname, bool silent = false);
	void FreeItem(Item const* itm, const ResRef& name, bool free = false);
	const Spell* GetSpell(const ResRef& resname, bool silent = false);
	void FreeSpell(const Spell* spl, const ResRef& name, bool free = false);
	// returns a fresh copy of a (cached) effect
	std::unique_ptr<Effect> GetEffect(const ResRef& resname);

	/** creates a vvc/bam animation object at point */
	std::unique_ptr<ScriptedAnimation> GetScriptedAnimation(const ResRef& resRef, bool doublehint);

	/** creates a composite vef/2da animation */
	std::unique_ptr<VEFObject> GetVEFObject(const ResRef& vefRef, bool doublehint);

	/** returns a single sprite (not cached) from a BAM resource */
	Holder<Sprite2D> GetBAMSprite(const ResRef& resRef, int cycle, int frame, bool silent = false);

	/* returns a single BAM or static image sprite, checking in that order */
	Holder<Sprite2D> GetAnySprite(const ResRef& resRef, int cycle, int frame, bool silent = true);

	/** returns factory resource, currently works only with animations */
	Factory::object_t GetFactoryResource(const ResRef& resName, SClass_ID type, bool silent = false);

	template<typename T>
	std::shared_ptr<T> GetFactoryResourceAs(const ResRef& resName, SClass_ID type, bool silent = false)
	{
		static_assert(std::is_base_of<FactoryObject, T>::value, "T must be a FactoryObject.");
		return std::static_pointer_cast<T>(GetFactoryResource(resName, type, silent));
	}

	template<typename T, typename... ARGS>
	std::shared_ptr<T> AddFactoryResource(ARGS&&... args)
	{
		static_assert(std::is_base_of<FactoryObject, T>::value, "T must be a FactoryObject.");
		auto obj = std::make_shared<T>(std::forward<ARGS>(args)...);
		factory.AddFactoryObject(obj);
		return obj;
	}

	Store* GetStore(const ResRef& resRef);
	/// Saves a store to the cache and frees it.
	void SaveStore(Store* store);
	/// Saves all stores in the cache
	void SaveAllStores();

	// itemsnd.2da functions
	bool GetItemSound(ResRef& Sound, ieDword ItemType, AnimRef ID, ieDword Col);
	int GetSwingCount(ieDword ItemType);

	int GetRacialTHAC0Bonus(ieDword proficiency, const std::string& raceName);
	bool HasInfravision(const std::string& raceName);
	int GetSpellAbilityDie(const Actor* target, int which);
	int GetTrapSaveBonus(ieDword level, int cls);
	int GetTrapLimit(Scriptable* trapper);
	int GetSummoningLimit(ieDword sex);
	void PreloadColors();
	const Color& GetColor(const TableMgr::key_t& row) const;
	void ModifyColor(GUIColors idx, const Color& newColor);
	int GetWeaponStyleAPRBonus(int row, int col);
	int GetReputationMod(int column);
	/** Returns the virtual worldmap entry of a sub-area (pst-only) */
	int GetAreaAlias(const ResRef& areaName);
	int GetSpecialSpell(const ResRef& resref);
	const std::vector<SpecialSpellType>& GetSpecialSpells() const { return SpecialSpells; }
	int CheckSpecialSpell(const ResRef& resRef, const Actor* actor);
	const SurgeSpell& GetSurgeSpell(unsigned int idx);
	bool ReadResRefTable(const ResRef& tableName, std::vector<ResRef>& data);
	const IWDIDSEntry& GetSpellProt(index_t idx);
	ResRef GetFist(int cls, int level);
	int GetMonkBonus(int bonusType, int level, const Actor* actor = nullptr);
	int GetWeaponStyleBonus(WS style, int stars, WSB bonusType);
	int GetWSpecialBonus(int bonusType, int stars);
	const CombatRound& GetCombatRound(size_t attacks, size_t speed, ieDword animID);
	const std::vector<int>& GetBonusSpells(int ability);
	ieByte GetItemAnimation(const ResRef& itemRef);
	const std::vector<ItemUseType>& GetItemUse();
	int GetMiscRule(const TableMgr::key_t& rowName);
	int GetDifficultyMod(ieDword mod, Difficulty difficulty);
	int GetXPBonus(ieDword bonusType, ieDword level);
	int GetVBData(const TableMgr::key_t& rowName);

	inline int GetStepTime() const { return stepTime; }
	inline void SetStepTime(int st) { stepTime = st; }
	inline int GetTextSpeed() const { return TextScreenSpeed; }
	inline void SetTextSpeed(int speed) { TextScreenSpeed = speed; }

private:
	void ReadItemSounds();
	void ReadSpellProtTable();

private:
	ResRefRCCache<Item> ItemCache;
	ResRefRCCache<Spell> SpellCache;
	ResRefMap<std::unique_ptr<Effect>> EffectCache;
	ResRefMap<Holder<Palette>> PaletteCache;
	Factory factory;
	ResRefMap<AutoTable> tables;
	using StoreMap = ResRefMap<Store*>;
	StoreMap stores;
	std::map<size_t, std::vector<ResRef>> ItemSounds;
	ResRefMap<ieDword> AreaAliasTable;
	std::vector<int> weaponStyleAPRBonus;
	std::map<std::string, Color> colors;
	std::vector<IWDIDSEntry> spellProt;
	std::vector<SpecialSpellType> SpecialSpells;
	std::vector<SurgeSpell> SurgeSpells;
	std::vector<std::vector<int>> bonusSpells;
	int stepTime = 0;
	int TextScreenSpeed = 0;
	Size weaponStyleAPRBonusMax {};
	std::map<std::pair<ieDword, size_t>, std::vector<CombatRound>> combatRounds; // by animation and number of attacks, then by speed factor
	ResRefMap<ieByte> itemAnims;
	std::vector<ItemUseType> itemUse;

public:
	std::vector<ResRef> defaultSounds;
	std::vector<ResRef> castingGlows;
	std::vector<int> castingSounds;
	std::vector<ResRef> spellHits;
	SrcMgr SrcManager;
	Explore Visibility;
};

extern GEM_EXPORT std::unique_ptr<GameData> gamedata;

}

#endif
