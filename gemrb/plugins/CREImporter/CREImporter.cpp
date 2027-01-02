// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "CREImporter.h"

#include "ie_stats.h"
#include "voodooconst.h"

#include "EffectMgr.h"
#include "GameData.h"
#include "Interface.h"
#include "PluginMgr.h"
#include "RNG.h"
#include "TableMgr.h"

#include "Logging/Logging.h"
#include "Scriptable/Actor.h"
#include "Scriptable/SoundFolder.h"

#include <array>
#include <cassert>

using namespace GemRB;

std::map<ieDword, std::vector<unsigned char>> randcolors;

//one column, these don't have a level
static std::vector<ResRef> innlist; //IE_IWD2_SPELL_INNATE
static std::vector<ResRef> snglist; //IE_IWD2_SPELL_SONG
static std::vector<ResRef> shplist; //IE_IWD2_SPELL_SHAPE
static const ResRef EmptyResRef;
static std::set<ieDword> modalFeats;

constexpr ieDword FAKE_VARIABLE_OPCODE = 187;

class SpellEntry {
public:
	const ResRef& GetSpell() const;
	const ResRef& FindSpell(unsigned int level, unsigned int kit) const;
	int FindSpell(unsigned int kit) const;
	bool Equals(const ResRef& spl) const;
	void SetSpell(const ResRef& spl);
	void AddLevel(unsigned int level, unsigned int kit);

private:
	ResRef spell;
	std::unordered_map<unsigned int, unsigned int> kitAndLevel;
};

const ResRef& SpellEntry::GetSpell() const
{
	return spell;
}

const ResRef& SpellEntry::FindSpell(unsigned int level, unsigned int kit) const
{
	const auto it = kitAndLevel.find(kit);
	if (it == kitAndLevel.cend()) {
		return EmptyResRef;
	}

	return it->second == level ? spell : EmptyResRef;
}

int SpellEntry::FindSpell(unsigned int kit) const
{
	const auto it = kitAndLevel.find(kit);
	if (it == kitAndLevel.cend()) {
		return -1;
	}

	return it->second;
}

static int FindSpell(const ResRef& spellref, std::vector<std::unique_ptr<SpellEntry>>& list)
{
	size_t i = list.size();
	while (i--) {
		if (list[i] && list[i]->Equals(spellref)) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

bool SpellEntry::Equals(const ResRef& spl) const
{
	return spell == spl;
}

void SpellEntry::SetSpell(const ResRef& spl)
{
	spell = spl;
}

void SpellEntry::AddLevel(unsigned int level, unsigned int kit)
{
	if (!level) {
		return;
	}

	level--; // convert to 0-based for internal use
	kitAndLevel[kit] = level;
}

static int IsInnate(const ResRef& name)
{
	size_t innateCount = innlist.size();
	for (size_t i = 0; i < innateCount; i++) {
		if (name == innlist[i]) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

static int IsSong(const ResRef& name)
{
	size_t sngCount = snglist.size();
	for (size_t i = 0; i < sngCount; i++) {
		if (name == snglist[i]) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

static int IsShape(const ResRef& name)
{
	size_t shpCount = shplist.size();
	for (size_t i = 0; i < shpCount; i++) {
		if (name == shplist[i]) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

static std::vector<std::unique_ptr<SpellEntry>> splList;
static std::vector<std::unique_ptr<SpellEntry>> domList;
static std::vector<std::unique_ptr<SpellEntry>> magList;

static int IsDomain(const ResRef& name, unsigned short level, unsigned int kit)
{
	size_t splCount = splList.size();
	for (size_t i = 0; i < splCount; i++) {
		if (domList[i] && domList[i]->Equals(name)) {
			int lev = domList[i]->FindSpell(kit);
			if (lev == -1 || lev != level) return -1;
			return static_cast<int>(i);
		}
	}
	return -1;
}

/*static int IsSpecial(ResRef name, unsigned short &level, unsigned int kit)
{
	for(int i=0;i<magcount;i++) {
		if (maglist[i].Equals(name) ) {
			level = maglist[i].FindSpell(kit);
				return i;
		}
	}
	return -1;
}*/

ieWord CREImporter::FindSpellType(const ResRef& name, unsigned short& level, unsigned int clsMask, unsigned int kit) const
{
	if (IsSong(name) >= 0) return IE_IWD2_SPELL_SONG;
	if (IsShape(name) >= 0) return IE_IWD2_SPELL_SHAPE;
	if (IsInnate(name) >= 0) return IE_IWD2_SPELL_INNATE;
	// there is no gui page for specialists spells, so let's skip them here
	// otherwise their overlap causes bards and sorcerers to have their spells
	// on the wizard page
	//	if (IsSpecial(name, level, kit)>=0) return IE_IWD2_SPELL_WIZARD;

	// strict domain spell check, so we don't steal the spells from other books
	// still needs to happen first or the laxer check below can misclassify
	// first translate the actual kit to a column index to make them comparable
	// luckily they are in order
	int kit2 = static_cast<int>(std::log2(kit / 0x8000)); // 0x8000 is the first cleric kit
	if (IsDomain(name, level, kit2) >= 0) return IE_IWD2_SPELL_DOMAIN;

	// try harder for the rest
	level = 0;
	for (const auto& spell : splList) {
		if (!spell || !spell->Equals(name)) {
			continue;
		}

		// iterate over table columns ("kits" - book types)
		for (ieWord type = IE_IWD2_SPELL_BARD; type < IE_IWD2_SPELL_DOMAIN; type++) {
			if (!(clsMask & (1 << type))) continue;

			int level2 = spell->FindSpell(type);
			if (level2 == -1) {
				Log(ERROR, "CREImporter", "Spell ({} of type {}) found without a level set! Using 1!", name, type);
				level2 = 0; // internal 0-indexed level
			}
			level = static_cast<unsigned short>(level2);
			// FIXME: returning the first will misplace spells for multiclasses
			return type;
		}
	}

	Log(ERROR, "CREImporter", "Could not find spell ({}) booktype! {}, {}!", name, clsMask, kit);
	// pseudorandom fallback
	return IE_IWD2_SPELL_WIZARD;
}

static int ResolveSpellName(const ResRef& name, int level, ieIWD2SpellType type)
{
	if (level >= MAX_SPELL_LEVEL) {
		return -1;
	}

	int ret;
	size_t splCount = splList.size();
	switch (type) {
		case IE_IWD2_SPELL_INNATE:
			ret = IsInnate(name);
			if (ret != -1) return ret;
			break;
		case IE_IWD2_SPELL_SONG:
			ret = IsSong(name);
			if (ret != -1) return ret;
			break;
		case IE_IWD2_SPELL_SHAPE:
			ret = IsShape(name);
			if (ret != -1) return ret;
			break;
		case IE_IWD2_SPELL_DOMAIN:
		default:
			for (size_t i = 0; i < splCount; i++) {
				if (splList[i] && splList[i]->Equals(name)) return static_cast<int>(i);
			}
	}
	return -1;
}

//input: index, level, type, kit
static const ResRef& ResolveSpellIndex(int index, int level, ieIWD2SpellType type, int kit)
{
	size_t limit = 1000000;
	switch (type) {
		case IE_IWD2_SPELL_INNATE:
			limit = innlist.size();
			break;
		case IE_IWD2_SPELL_SONG:
			limit = snglist.size();
			break;
		case IE_IWD2_SPELL_SHAPE:
			limit = shplist.size();
			break;
		case IE_IWD2_SPELL_DOMAIN:
			limit = splList.size();
			break;
		default:
			break;
	}

	if (level >= MAX_SPELL_LEVEL || index >= static_cast<int>(limit)) {
		return EmptyResRef;
	}

	switch (type) {
		case IE_IWD2_SPELL_INNATE:
			return innlist[index];
		case IE_IWD2_SPELL_SONG:
			return snglist[index];
		case IE_IWD2_SPELL_SHAPE:
			return shplist[index];
		case IE_IWD2_SPELL_DOMAIN:
			// translate the actual kit to a column index to make them comparable
			// luckily they are in order
			kit = static_cast<int>(std::log2(kit / 0x8000)); // 0x8000 is the first cleric kit
			if (domList[index]) {
				const ResRef& ret = domList[index]->FindSpell(level, kit);
				if (!ret.IsEmpty()) {
					return ret;
				}
			}
			// sigh, retry with wizard spells, since the table does not cover everything npcs have
			kit = -1;
			type = IE_IWD2_SPELL_WIZARD;
			break;
		case IE_IWD2_SPELL_WIZARD:
			if (index >= static_cast<int>(splList.size())) {
				break;
			}
			// translate the actual kit to a column index to make them comparable
			kit = static_cast<int>(std::log2(kit / 0x40)); // 0x40 is the first mage kit
			//if it is a specialist spell, return it now
			if (magList[index]) {
				const ResRef& ret = magList[index]->FindSpell(level, kit);
				if (!ret.IsEmpty()) {
					return ret;
				}
			}
			//fall through
		default:
			kit = -1;
			//comes later
			break;
	}

	// type matches the table columns (0-bard to 6-wizard)
	const ResRef& ret = splList[index]->FindSpell(level, type);
	if (ret.IsEmpty()) {
		// some npcs have spells at odd levels, so the lookup just failed
		// eg. slayer knights of xvim with sppr325 at level 2 instead of 3
		Log(ERROR, "CREImporter", "Spell ({} of type {}) found at unexpected level ({})!", index, type, level);
		int level2 = splList[index]->FindSpell(type);
		// grrr, some rows have no levels set - they're all 0, but with a valid resref, so just return that
		if (level2 == -1) {
			Log(DEBUG, "CREImporter", "Spell entry ({}) without any levels set!", index);
			return splList[index]->GetSpell();
		}
		const ResRef& ret2 = splList[index]->FindSpell(level2, type);
		if (!ret2.IsEmpty()) {
			Log(DEBUG, "CREImporter", "The spell was found at level {}!", level2);
			return ret2;
		}
	}
	if (!ret.IsEmpty() || kit == -1) {
		return ret;
	}

	error("CREImporter", "Doing extra mage spell lookups!");
}

static void ReleaseMemoryCRE()
{
	randcolors.clear();
	splList.clear();
	domList.clear();
	magList.clear();
	innlist.clear();
	snglist.clear();
	shplist.clear();
}

static void GetSpellTable(const ResRef& tableRef, std::vector<ResRef>& list)
{
	AutoTable tab = gamedata->LoadTable(tableRef);
	if (!tab) return;

	TableMgr::index_t column = tab->GetColumnCount() - 1;
	if (column == TableMgr::npos) return;

	TableMgr::index_t count = tab->GetRowCount();
	list.resize(count);
	for (TableMgr::index_t i = 0; i < count; ++i) {
		list[i] = tab->QueryField(i, column);
	}
}

// different tables, but all use listspll.2da for the spell indices
static void GetKitSpell(const ResRef& tableRef, std::vector<std::unique_ptr<SpellEntry>>& list)
{
	AutoTable tab = gamedata->LoadTable(tableRef);
	if (!tab) return;

	TableMgr::index_t lastCol = tab->GetColumnCount() - 1; // the last column is not numeric, so we'll skip it
	if (lastCol < 1) {
		return;
	}

	TableMgr::index_t count = tab->GetRowCount();
	bool indexlist = false;
	if (tableRef == "listspll") {
		indexlist = true;
		list.resize(count);
	} else {
		list.resize(splList.size()); // needs to be the same size for the simple index lookup we do!
	}
	TableMgr::index_t index;
	for (TableMgr::index_t i = 0; i < count; ++i) {
		ResRef spellRef = tab->QueryField(i, lastCol);

		if (indexlist) {
			index = i;
		} else {
			// the table has disabled spells in it and they all have the first two chars replaced by '*'
			if (IsStar(spellRef)) {
				continue;
			}
			// find the correct index in listspll.2da
			index = FindSpell(spellRef, splList);
			assert(index != TableMgr::npos);
		}

		// IWD2 listdomn has SPWI903 twice
		auto&& listItem = list[index];
		if (listItem == nullptr) {
			listItem = std::make_unique<SpellEntry>();
			listItem->SetSpell(spellRef);
		}

		for (TableMgr::index_t col = 0; col < lastCol; ++col) {
			auto level = tab->QueryFieldSigned<int>(i, col);
			listItem->AddLevel(level, col);
		}
	}
}

static void InitSpellbook()
{
	if (!splList.empty()) {
		return;
	}

	if (core->HasFeature(GFFlags::HAS_SPELLLIST)) {
		GetSpellTable("listinnt", innlist);
		GetSpellTable("listsong", snglist);
		GetSpellTable("listshap", shplist);
		GetKitSpell("listspll", splList); // need to init this one first, since the other two rely on it
		GetKitSpell("listmage", magList);
		GetKitSpell("listdomn", domList);
	}
}

CREImporter::CREImporter(void)
{
	InitSpellbook();
	if (version != CREVersion::V2_2) return;

	std::array<EffectRef, 5> featRefs { { { "PowerAttack", -1 },
					      { "Expertise", -1 },
					      { "ArterialStrike", -1 },
					      { "HamString", -1 },
					      { "RapidShot", -1 } } };
	for (auto& featRef : featRefs) {
		EffectQueue::ResolveEffect(featRef);
		modalFeats.insert(featRef.opcode);
	}
}

bool CREImporter::Import(DataStream* stream)
{
	std::array<char, 9> signature {};
	if (stream->Read(signature.data(), 8) != 8) return false;
	IsCharacter = false;
	if (strncmp(signature.data(), "CHR ", 4) == 0) {
		IsCharacter = true;
		//skips chr signature, reads cre signature
		if (!SeekCreHeader(signature.data())) {
			return false;
		}
	} else {
		CREOffset = 0;
	}
	if (strncmp(signature.data(), "CRE V1.0", 8) == 0) {
		version = CREVersion::V1_0;
		return true;
	}
	if (strncmp(signature.data(), "CRE V1.2", 8) == 0) {
		version = CREVersion::V1_2;
		return true;
	}
	if (strncmp(signature.data(), "CRE V2.2", 8) == 0) {
		version = CREVersion::V2_2;
		return true;
	}
	if (strncmp(signature.data(), "CRE V9.0", 8) == 0) {
		version = CREVersion::V9_0;
		return true;
	}
	if (strncmp(signature.data(), "CRE V0.0", 8) == 0) {
		version = CREVersion::GemRB;
		return true;
	}

	Log(ERROR, "CREImporter", "Not a CRE File or File Version not supported: {}", signature.data());
	return false;
}

void CREImporter::SetupSlotCounts()
{
	switch (version) {
		case CREVersion::V1_2: // pst
			QWPCount = 4;
			QSPCount = 3;
			QITCount = 5;
			break;
		case CREVersion::GemRB: // own
			QWPCount = 8;
			QSPCount = 9;
			QITCount = 5;
			break;
		case CREVersion::V2_2: // iwd2
			QWPCount = 8;
			QSPCount = 9;
			QITCount = 3;
			break;
		default: //others
			QWPCount = 4;
			QSPCount = 3;
			QITCount = 3;
			break;
	}
}

static constexpr ieDword IWD2ChrHeaderSize = 0x224;

void CREImporter::WriteChrHeader(DataStream* stream, const Actor* act)
{
	char Signature[8];
	ieDword CRESize;
	ieDword hdrSize = 0;

	CRESize = GetStoredFileSize(act);
	switch (version) {
		case CREVersion::V9_0: // iwd/HoW
			memcpy(Signature, "CHR V1.0", 8);
			hdrSize = 0x64; //headersize
			TotSCEFF = 1;
			break;
		case CREVersion::V1_0: // bg1
			memcpy(Signature, "CHR V1.0", 8);
			hdrSize = 0x64; //headersize
			TotSCEFF = 0;
			break;
		case CREVersion::V1_1: // bg2 (fake)
			memcpy(Signature, "CHR V2.0", 8);
			hdrSize = 0x64; //headersize
			TotSCEFF = 1;
			break;
		case CREVersion::V1_2: // pst
			memcpy(Signature, "CHR V1.2", 8);
			hdrSize = 0x68; //headersize
			TotSCEFF = 0;
			break;
		case CREVersion::V2_2: // iwd2
			memcpy(Signature, "CHR V2.2", 8);
			hdrSize = IWD2ChrHeaderSize;
			TotSCEFF = 1;
			break;
		case CREVersion::GemRB: // own format
			memcpy(Signature, "CHR V0.0", 8);
			hdrSize = 0x1dc; //headersize (iwd2-9x8+8)
			TotSCEFF = 1;
			break;
		default:
			Log(ERROR, "CREImporter", "Unknown CHR version!");
			return;
	}
	stream->Write(Signature, 8);
	std::string tmpstr = TLKStringFromString(act->GetShortName());
	stream->WriteVariable(ieVariable(tmpstr));
	stream->WriteDword(hdrSize); //cre offset (chr header size)
	stream->WriteDword(CRESize); //cre size

	SetupSlotCounts();
	for (int i = 0; i < QWPCount; i++) {
		stream->WriteWord(act->PCStats->QuickWeaponSlots[i]);
	}
	for (int i = 0; i < QWPCount; i++) {
		stream->WriteWord(act->PCStats->QuickWeaponHeaders[i]);
	}
	for (int i = 0; i < QSPCount; i++) {
		stream->WriteResRef(act->PCStats->QuickSpells[i]);
	}
	//This is 9 for IWD2 and GemRB
	if (QSPCount == 9) {
		//NOTE: the gemrb internal format stores
		//0xff or 0xfe in case of innates and bardsongs
		for (ieByte qbyte : act->PCStats->QuickSpellBookType) {
			if (qbyte >= 0xfe) {
				stream->WriteScalar<ieByte>(0);
			} else {
				stream->WriteScalar(qbyte);
			}
		}
		stream->WriteScalar<ieByte>(0); // null terminator
	}
	for (int i = 0; i < QITCount; i++) {
		stream->WriteWord(act->PCStats->QuickItemSlots[i]);
	}
	for (int i = 0; i < QITCount; i++) {
		stream->WriteWord(act->PCStats->QuickItemHeaders[i]);
	}
	switch (version) {
		case CREVersion::V2_2:
			//gemrb format doesn't save these redundantly
			for (int i = 0; i < QSPCount; i++) {
				if (act->PCStats->QuickSpellBookType[i] == 0xff) {
					stream->WriteResRef(act->PCStats->QuickSpells[i]);
				} else {
					stream->WriteFilling(8);
				}
			}
			for (int i = 0; i < QSPCount; i++) {
				if (act->PCStats->QuickSpellBookType[i] == 0xfe) {
					stream->WriteResRef(act->PCStats->QuickSpells[i]);
				} else {
					stream->WriteFilling(8);
				}
			}
			//fallthrough
		case CREVersion::GemRB:
			for (int i = 0; i < QSPCount; i++) {
				stream->WriteDword(act->PCStats->QSlots[i + 3]);
			}
			stream->WriteFilling(26);
			if (version == CREVersion::V2_2) {
				stream->WriteResRef(act->PCStats->SoundSet);
			}
			{
				const ieVariable soundFolder(TLKStringFromString(act->PCStats->SoundFolder));
				stream->WriteVariableLC(soundFolder);
			}
			if (version == CREVersion::GemRB) {
				stream->WriteResRef(act->PCStats->SoundSet);
			}
			for (const auto& setting : act->PCStats->ExtraSettings) {
				stream->WriteDword(setting);
			}
			//Reserved
			stream->WriteFilling(64);
			break;
		default:
			break;
	}
}

static void ReadChrSounds(DataStream& stream, PCStatsStruct& stats, CREVersion version, bool legacyHeader)
{
	// Original IWD2 characters store the sound set before the folder.
	// GemRB's own format and older GemRB exports store the folder first.
	const bool setFirst = version == CREVersion::V2_2 && !legacyHeader;
	if (setFirst) stream.ReadResRef(stats.SoundSet);

	ieVariable folder;
	stream.ReadVariable(folder);
	stats.SoundFolder = StringFromTLK(folder);
	if (!setFirst) stream.ReadResRef(stats.SoundSet);
	if (version == CREVersion::V2_2) ResolveSoundFolder(stats);
}

void CREImporter::ReadChrHeader(Actor* act)
{
	ieVariable name;
	char Signature[8];
	ieDword offset;
	ieDword size;

	act->CreateStats();
	str->Rewind();
	str->Read(Signature, 8);
	str->ReadVariable(name);
	if (name) {
		act->SetName(StringFromTLK(name), 0); //setting longname
	}
	str->ReadDword(offset);
	str->ReadDword(size);
	SetupSlotCounts();
	for (int i = 0; i < QWPCount; i++) {
		str->ReadScalar(act->PCStats->QuickWeaponSlots[i]);
	}
	for (int i = 0; i < QWPCount; i++) {
		str->ReadScalar(act->PCStats->QuickWeaponHeaders[i]);
	}
	for (int i = 0; i < QSPCount; i++) {
		str->ReadResRef(act->PCStats->QuickSpells[i]);
	}
	if (QSPCount == 9) {
		str->ReadArray(act->PCStats->QuickSpellBookType);
		str->Seek(1, GEM_CURRENT_POS); // null terminator
	}
	for (int i = 0; i < QITCount; i++) {
		str->ReadScalar(act->PCStats->QuickItemSlots[i]);
	}
	for (int i = 0; i < QITCount; i++) {
		str->ReadScalar(act->PCStats->QuickItemHeaders[i]);
	}

	ResRef spell;
	//here comes the version specific read
	switch (version) {
		case CREVersion::V2_2:
			//gemrb format doesn't save these redundantly
			// quick innates and quick songs
			for (int i = 0; i < QSPCount; i++) {
				str->ReadResRef(spell);
				// there's a fixed number of buttons, so we can save some space by storing both types in the same field
				if (!spell.IsEmpty()) {
					act->PCStats->QuickSpellBookType[i] = 0xff;
					act->PCStats->QuickSpells[i] = spell;
				}
			}
			for (int i = 0; i < QSPCount; i++) {
				str->ReadResRef(spell);
				if (!spell.IsEmpty()) {
					act->PCStats->QuickSpellBookType[i] = 0xfe;
					act->PCStats->QuickSpells[i] = spell;
				}
			}
			//fallthrough
		case CREVersion::GemRB:
			for (int i = 0; i < QSPCount; i++) {
				ieDword tmpDword;
				str->ReadDword(tmpDword);
				act->PCStats->QSlots[i + 3] = (ieByte) tmpDword;
			}
			str->Seek(26, GEM_CURRENT_POS);
			ReadChrSounds(*str, *act->PCStats, version, offset != CREOffset);
			for (auto& setting : act->PCStats->ExtraSettings) {
				str->ReadDword(setting);
			}
			//Reserved
			str->Seek(64, GEM_CURRENT_POS);
			break;
		default:
			break;
	}
}

bool CREImporter::SeekCreHeader(char* Signature)
{
	if (str->Seek(32, GEM_CURRENT_POS) != 0 || str->ReadDword(CREOffset) != sizeof(CREOffset)) return false;
	if (str->Seek(CREOffset, GEM_STREAM_START) != 0) return false;

	// Older GemRB IWD2 exports point at the last eight reserved bytes.
	// Only skip them when followed by the expected CRE signature.
	if (CREOffset == IWD2ChrHeaderSize - 8 && memcmp(Signature, "CHR V2.2", 8) == 0) {
		std::array<char, 16> tail {};
		if (str->ReadArray(tail) == static_cast<strret_t>(tail.size()) && memcmp(tail.data(), "\0\0\0\0\0\0\0\0CRE V2.2", tail.size()) == 0) {
			CREOffset = IWD2ChrHeaderSize;
		}
		if (str->Seek(CREOffset, GEM_STREAM_START) != 0) return false;
	}
	return str->Read(Signature, 8) == 8;
}

Holder<CREMemorizedSpell> CREImporter::GetMemorizedSpell()
{
	auto spl = MakeHolder<CREMemorizedSpell>();

	str->ReadResRef(spl->SpellResRef);
	str->ReadDword(spl->Flags); // was split into flags word and two alignment bytes

	return spl;
}

Holder<CREKnownSpell> CREImporter::GetKnownSpell()
{
	auto spl = MakeHolder<CREKnownSpell>();

	str->ReadResRef(spl->SpellResRef);
	str->ReadWord(spl->Level);
	str->ReadWord(spl->Type);

	return spl;
}

void CREImporter::ReadScript(Actor* act, int ScriptLevel)
{
	ResRef aScript;
	str->ReadResRef(aScript);
	act->SetScript(aScript, ScriptLevel, act->InParty != 0);
}

CRESpellMemorization* CREImporter::GetSpellMemorization(Actor* act)
{
	ieWord Level;
	ieWord Type;
	ieWord Number;
	ieWord Number2;

	str->ReadWord(Level);
	str->ReadWord(Number);
	str->ReadWord(Number2);
	str->ReadWord(Type);
	str->ReadDword(MemorizedIndex);
	str->ReadDword(MemorizedCount);

	CRESpellMemorization* spl = act->spellbook.GetSpellMemorization(Type, Level);
	assert(spl && spl->SlotCount == 0 && spl->SlotCountWithBonus == 0); // unused
	spl->SlotCount = Number;
	spl->SlotCountWithBonus = Number; // Number2? Doesn't look like it's different in the data

	return spl;
}

void CREImporter::SetupColor(ieDword& stat) const
{
	static TableMgr::index_t RandColor = 1;
	if (RandColor == 0) return;

	TableMgr::index_t RandRows = 0;
	if (randcolors.empty()) {
		AutoTable rndcol = gamedata->LoadTable("randcolr", true);
		if (rndcol) {
			RandColor = rndcol->GetColumnCount();
			RandRows = rndcol->GetRowCount();
		}
		if (RandRows <= 1 || RandColor == 0) {
			RandColor = 0;
			return;
		}

		for (TableMgr::index_t cols = RandColor - 1; cols != 0; cols--) {
			int color = rndcol->QueryFieldSigned<int>(0, cols);
			randcolors[color] = std::vector<unsigned char>(RandRows - 1);
			for (TableMgr::index_t i = 1; i < RandRows; i++) {
				randcolors[color][i - 1] = rndcol->QueryFieldUnsigned<unsigned char>(i, cols);
			}
		}
	}

	// random indices start at 200
	if (stat < randcolors.begin()->first) return;
	RandRows = ieDword(randcolors.begin()->second.size());

	auto colors = randcolors.find(stat);
	if (colors == randcolors.end()) {
		Log(ERROR, "CREImporter", "Missing random color index in randcolr.2da: {}", stat);
		// fall back to browns
		stat = randcolors.begin()->second[RAND<TableMgr::index_t>(0, RandRows - 1)];
		return;
	}

	stat = colors->second[RAND<ieDword>(ieDword(0), RandRows - 1)];
}

void CREImporter::ReadDialog(Actor* act)
{
	ResRef Dialog;
	str->ReadResRef(Dialog);
	// avoiding a literal NONE to not error, since the file doesn't exist
	if (Dialog == "NONE" && !core->config.UseAsLibrary) {
		Dialog.Reset();
	}
	act->SetDialog(Dialog);
}

Actor* CREImporter::GetActor(unsigned char is_in_party)
{
	Actor* act = new Actor();
	act->InParty = is_in_party;
	str->ReadStrRef(act->LongStrRef);
	//Beetle name in IWD needs the allow zero flag
	String poi = core->GetString(act->LongStrRef, STRING_FLAGS::ALLOW_ZERO);
	act->SetName(std::move(poi), 1); //setting longname
	str->ReadStrRef(act->ShortStrRef);
	if (act->ShortStrRef == (ieStrRef) -1) {
		act->ShortStrRef = act->LongStrRef;
	}
	poi = core->GetString(act->ShortStrRef);
	act->SetName(std::move(poi), 2); //setting shortname (for tooltips)
	act->BaseStats[IE_VISUALRANGE] = Scriptable::VOODOO_VISUAL_RANGE; // not stored anywhere
	act->BaseStats[IE_DIALOGRANGE] = VOODOO_DIALOG_RANGE;
	str->ReadDword(act->BaseStats[IE_MC_FLAGS]);
	if (version == CREVersion::V2_2) {
		// save the value for minimising resaving difference
		// it's not really used, so we replace it with the IE_CR stat
		str->ReadDword(act->ignoredFields.iwd2XPValue);
	} else {
		str->ReadDword(act->BaseStats[IE_XPVALUE]);
	}
	str->ReadDword(act->BaseStats[IE_XP]);
	str->ReadDword(act->BaseStats[IE_GOLD]);
	str->ReadDword(act->BaseStats[IE_STATE_ID]);
	if (!core->HasFeature(GFFlags::PST_STATE_FLAGS)) {
		// only effects make invisible, the originals ignore this flag
		act->BaseStats[IE_STATE_ID] &= ~STATE_INVISIBLE;
	}
	ieWordSigned tmps;
	str->ReadScalar(tmps);
	act->BaseStats[IE_HITPOINTS] = (ieDwordSigned) tmps;
	if (tmps <= 0 && ((ieDwordSigned) act->BaseStats[IE_XPVALUE]) < 0) {
		act->BaseStats[IE_STATE_ID] |= STATE_DEAD;
	}
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_MAXHITPOINTS]);
	str->ReadDword(act->BaseStats[IE_ANIMATION_ID]); //animID is a dword

	str->ReadArray(act->ignoredFields.pstBG1colors);
	if (act->creVersion != CREVersion::V1_2) {
		for (size_t i = 0; i < act->ignoredFields.pstBG1colors.size(); i++) {
			ieDword t = act->ignoredFields.pstBG1colors[i];
			// apply RANDCOLR.2DA transformation
			SetupColor(t);
			t |= t << 8;
			t |= t << 16;
			act->BaseStats[IE_COLORS + i] = t;
		}
	}

	str->Read(&TotSCEFF, 1);
	if (version == CREVersion::V1_0 && TotSCEFF) {
		version = CREVersion::V1_1;
	}
	// saving in original version requires the original version
	// otherwise it is set to 0 at construction time
	if (core->config.SaveAsOriginal) {
		act->creVersion = version;
	}
	str->ReadResRef(act->SmallPortrait);
	str->ReadResRef(act->LargePortrait);
	if (core->HasFeature(GFFlags::HAS_EE_EFFECTS)) {
		if (!act->SmallPortrait.IsEmpty() && act->SmallPortrait != "NONE") {
			// bg2ee typically stores the M and L, but not S
			// gimp it for now, since we want the small portrait to be small
			*act->SmallPortrait.rbegin() = 'S';
		}
	} else {
		if (act->SmallPortrait.IsEmpty() && version != CREVersion::V2_2) {
			act->SmallPortrait = "NONE";
		}
		if (act->LargePortrait.IsEmpty() && version != CREVersion::V2_2) {
			act->LargePortrait = "NONE";
		}
	}

	size_t inventorySize;
	switch (version) {
		case CREVersion::GemRB:
			inventorySize = GetActorGemRB(act);
			break;
		case CREVersion::V1_2:
			inventorySize = 46;
			GetActorPST(act);
			break;
		case CREVersion::V1_1: // bg2 (fake version)
		case CREVersion::V1_0: // bg1 too
			inventorySize = 38;
			GetActorBG(act);
			break;
		case CREVersion::V2_2:
			inventorySize = 50;
			GetActorIWD2(act);
			break;
		case CREVersion::V9_0:
			inventorySize = 38;
			GetActorIWD1(act);
			break;
		default:
			Log(ERROR, "CREImporter", "Unknown creature signature: {}\n", static_cast<int>(version));
			delete act;
			return nullptr;
	}

	// Read saved effects
	if (core->IsAvailable(IE_EFF_CLASS_ID)) {
		ReadEffects(act);
	} else {
		Log(ERROR, "CREImporter", "Effect importer is unavailable!");
	}
	// Reading inventory, spellbook, etc
	ReadInventory(act, inventorySize);
	ReadSpellbook(act);

	if (IsCharacter) {
		ReadChrHeader(act);
	}

	act->InitStatsOnLoad();

	return act;
}

void CREImporter::GetActorPST(Actor* act)
{
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_REPUTATION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HIDEINSHADOWS]);
	str->Seek(2, GEM_CURRENT_POS); // skipping a word
	ieWordSigned tmpWord;
	str->ReadScalar(tmpWord);
	act->AC.SetNatural(tmpWord);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACCRUSHINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACMISSILEMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACPIERCINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACSLASHINGMOD]);
	ieByteSigned tmpByte;
	str->Read(&tmpByte, 1);
	act->ToHit.SetBase(tmpByte);
	str->Read(&tmpByte, 1);
	tmpByte = tmpByte * 2;
	if (tmpByte > 10) tmpByte -= 11;
	act->BaseStats[IE_NUMBEROFATTACKS] = tmpByte;
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSDEATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSWANDS]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSPOLY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSBREATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSSPELL]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTELECTRICITY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTACID]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGIC]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTSLASHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCRUSHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTPIERCING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMISSILE]);
	// this is used for unused prof points count
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FREESLOTS]); //using another field than usually
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SETTRAPS]); //this is unused in pst
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LORE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LOCKPICKING]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STEALTH]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PICKPOCKET]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FATIGUE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INTOXICATION]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_LUCK]);
	// last byte is actually an undead level (according to IE dev info) - IE_UNDEADLEVEL
	for (int i = 0; i < 21; i++) {
		str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PROFICIENCYBASTARDSWORD + i]);
	}
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRACKING]);
	//scriptname of tracked creature (according to IE dev info)
	str->Seek(32, GEM_CURRENT_POS);
	for (auto& ref : act->StrRefs) {
		str->ReadStrRef(ref);
	}
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL2]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL3]);
	str->Read(&act->ignoredFields.IgnoredGender, 1);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STREXTRA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INT]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_WIS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DEX]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CON]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CHR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALEBREAK]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HATEDRACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALERECOVERYTIME]);
	//skipping a byte
	str->Seek(1, GEM_CURRENT_POS);
	str->ReadDword(act->BaseStats[IE_KIT]);
	ReadScript(act, SCR_OVERRIDE);
	ReadScript(act, SCR_CLASS);
	ReadScript(act, SCR_RACE);
	ReadScript(act, SCR_GENERAL);
	ReadScript(act, SCR_DEFAULT);

	str->ReadArray(act->ignoredFields.pstDwords);
	//the overlays are not fully decoded yet
	//they are a kind of effect block (like our vvclist)
	// NOTE: rendered obsolete by our implementation of pst fx_overlay
	// no creature comes with this preset
	str->ReadDword(act->ignoredFields.pstOverlayOffset);
	str->ReadDword(OverlayMemorySize);
	str->ReadDword(act->BaseStats[IE_XP_MAGE]); // Exp for secondary class
	str->ReadDword(act->BaseStats[IE_XP_THIEF]); // Exp for tertiary class
	for (int i = 0; i < 10; i++) {
		str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_INTERNAL_0 + i]);
	}
	//good, law, lady, murder
	for (auto& counter : act->DeathCounters) {
		str->ReadScalar(counter);
	}
	ieVariable KillVar; //use this as needed
	str->ReadVariable(KillVar);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DIALOGRANGE]);
	// circle size is only here (not in resdata.ini), but we have it in our own avatars.2da
	str->Read(&act->ignoredFields.pstPersonalSpace, 1);
	str->Seek(1, GEM_CURRENT_POS); // unknown

	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_COLORCOUNT]);
	str->ReadDword(act->AppearanceFlags);

	// just overwrite the bg1 color stat range, since it's not used in pst
	// however there are 7 fields, so make sure not to overwrite IE_COLORCOUNT (same as IE_HAIR_COLOR)
	Actor::stat_t colorCount = act->BaseStats[IE_COLORCOUNT];
	for (int i = 0; i < 7; i++) {
		str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_COLORS + i]);
	}
	act->BaseStats[IE_COLORCOUNT] = colorCount;
	str->Read(act->ignoredFields.pstColorBytes, 10); // color location in IESDP, sort of a palette index and flags
	str->Seek(16, GEM_CURRENT_POS);
	str->ReadWord(act->ignoredFields.pstWord1);
	str->ReadWord(act->ignoredFields.pstWord2);
	str->Seek(1, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPECIES]); // offset: 0x311
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TEAM]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FACTION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_EA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_GENERAL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_RACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CLASS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPECIFIC]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SEX]);
	str->Seek(5, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_ALIGNMENT]);
	str->ReadScalar(act->ignoredFields.saveGlobalID);
	str->ReadScalar(act->ignoredFields.savelocalID);
	ieVariable scriptname;
	str->ReadVariable(scriptname);
	act->ignoredFields.origScriptName = scriptname;
	act->SetScriptName(scriptname);
	act->KillVar = MakeVariable(KillVar);
	act->IncKillVar.Reset();

	str->ReadDword(KnownSpellsOffset);
	str->ReadDword(KnownSpellsCount);
	str->ReadDword(SpellMemorizationOffset);
	str->ReadDword(SpellMemorizationCount);
	str->ReadDword(MemorizedSpellsOffset);
	str->ReadDword(MemorizedSpellsCount);

	str->ReadDword(ItemSlotsOffset);
	str->ReadDword(ItemsOffset);
	str->ReadDword(ItemsCount);
	str->ReadDword(EffectsOffset);
	str->ReadDword(EffectsCount); //also variables

	ReadDialog(act);
}

void CREImporter::ReadInventory(Actor* act, size_t slotCount)
{
	act->inventory.SetSlotCount(slotCount + 1);
	str->Seek(ItemSlotsOffset + CREOffset, GEM_STREAM_START);

	//first read the indices
	std::vector<ieWord> indices(slotCount);
	for (auto& idx : indices) {
		str->ReadWord(idx);
	}

	ieWordSigned eqslot;
	ieWord eqheader;
	//this word contains the equipping info (which slot is selected)
	// 0,1,2,3 - weapon slots
	// 1000 - fist
	// -24,-23,-22,-21 - quiver
	// -1 is one of the plain inventory slots, but creatures like belhif.cre have it set as the equipped slot; see below
	//the equipping effects are delayed until the actor gets an area
	str->ReadScalar(eqslot);
	//the equipped slot's selected ability is stored here
	str->ReadWord(eqheader);
	if (act->creVersion == CREVersion::V2_2 && eqslot > 0 && eqslot <= 6) {
		// translate weapon sets back to base index
		eqslot /= 2;
	}
	act->inventory.SetEquipped(eqslot, eqheader);

	//read the item entries based on the previously read indices
	//an item entry may be read multiple times if the indices are repeating
	for (size_t i = 0; i < slotCount; ++i) {
		ieWord index = indices[i];
		if (index != 0xffff) {
			if (index >= ItemsCount) {
				Log(ERROR, "CREImporter", "Invalid item index ({}) in creature!", index);
				continue;
			}
			//20 is the size of CREItem on disc (8+2+3x2+4)
			str->Seek(ItemsOffset + index * 20 + CREOffset, GEM_STREAM_START);
			//the core allocates this item data
			CREItem* item = core->ReadItem(str);
			int Slot = core->QuerySlot((unsigned int) i + 1); // the fist slot isn't saved
			if (item) {
				act->inventory.SetSlotItem(item, Slot);
			} else {
				Log(ERROR, "CREImporter", "Invalid item index ({}) in creature!", index);
			}
		}
	}

	// now that we have all items, check if we need to jump through hoops to get a proper equipped slot
	// only iwd2 then picks a weapon, elsewhere creatures stay barehanded until a script equips something
	if (eqslot == -1 && act->creVersion == CREVersion::V2_2) {
		act->inventory.SetEquipped(0, eqheader); // just reset Equipped, so EquipBestWeapon does its job
		// some equipping effects require everything to be set up, which may not be the case on first load
		if (core->GetGame()) act->inventory.EquipBestWeapon(EQUIP_MELEE);
	} else if (eqslot == -1) {
		act->inventory.SetEquipped(IW_NO_EQUIPPED, 0);
	}
}

void CREImporter::ReadSpellbook(Actor* act)
{
	// Reading spellbook
	std::vector<Holder<CREKnownSpell>> knownSpells;
	std::vector<Holder<CREMemorizedSpell>> memorizedSpells;
	knownSpells.resize(KnownSpellsCount);
	memorizedSpells.resize(MemorizedSpellsCount);

	str->Seek(KnownSpellsOffset + CREOffset, GEM_STREAM_START);
	for (auto& knownSpell : knownSpells) {
		knownSpell = GetKnownSpell();
	}

	str->Seek(MemorizedSpellsOffset + CREOffset, GEM_STREAM_START);
	for (auto& memorizedSpell : memorizedSpells) {
		memorizedSpell = GetMemorizedSpell();
	}

	str->Seek(SpellMemorizationOffset + CREOffset, GEM_STREAM_START);
	for (unsigned int i = 0; i < SpellMemorizationCount; i++) {
		CRESpellMemorization* sm = GetSpellMemorization(act);

		unsigned int j = KnownSpellsCount;
		while (j--) {
			auto spl = knownSpells[j];
			if (!spl) {
				continue;
			}
			if (spl->Type == sm->Type && spl->Level == sm->Level) {
				sm->knownSpells.push_back(std::move(spl));
				knownSpells[j] = nullptr;
			}
		}
		for (unsigned int idx = 0; idx < MemorizedCount; idx++) {
			unsigned int k = MemorizedIndex + idx;
			assert(k < MemorizedSpellsCount);
			if (memorizedSpells[k]) {
				sm->memorizedSpells.push_back(memorizedSpells[k]);
				memorizedSpells[k] = nullptr;
				continue;
			}
			Log(WARNING, "CREImporter", "Duplicate memorized spell({}) in creature!", k);
		}
	}

	for (auto knownSpell : knownSpells) {
		if (knownSpell) {
			Log(WARNING, "CREImporter", "Dangling known spell in creature: {}!",
			    knownSpell->SpellResRef);
		}
	}
	knownSpells.clear();

	for (auto memorizedSpell : memorizedSpells) {
		if (memorizedSpell) {
			Log(WARNING, "CREImporter", "Dangling spell in creature: {}!",
			    memorizedSpell->SpellResRef);
		}
	}
	memorizedSpells.clear();
}

void CREImporter::ReadEffects(Actor* act)
{
	str->Seek(EffectsOffset + CREOffset, GEM_STREAM_START);

	for (unsigned int i = 0; i < EffectsCount; i++) {
		std::unique_ptr<Effect> fx = GetEffect();
		// skip iwd2 modal feat effects, since they will be added through ApplyExtraSettings
		if (act->creVersion != CREVersion::V2_2 || modalFeats.count(fx->Opcode) == 0) {
			act->fxqueue.AddEffect(std::move(fx));
		}
	}
}

std::unique_ptr<Effect> CREImporter::GetEffect()
{
	PluginHolder<EffectMgr> eM = MakePluginHolder<EffectMgr>(IE_EFF_CLASS_ID);

	eM->Open(str, false);
	if (TotSCEFF) {
		return eM->GetEffectV20();
	} else {
		return eM->GetEffectV1();
	}
}

size_t CREImporter::GetActorGemRB(Actor* act)
{
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_REPUTATION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HIDEINSHADOWS]);
	//skipping a word( useful for something)
	str->Seek(2, GEM_CURRENT_POS);
	ieWordSigned tmpWord;
	str->ReadScalar(tmpWord);
	act->AC.SetNatural(tmpWord);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACCRUSHINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACMISSILEMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACPIERCINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACSLASHINGMOD]);
	ieByteSigned tmpByte;
	str->ReadScalar(tmpByte);
	act->ToHit.SetBase(tmpByte);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_NUMBEROFATTACKS]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSDEATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSWANDS]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSPOLY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSBREATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSSPELL]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTELECTRICITY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTACID]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGIC]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTSLASHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCRUSHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTPIERCING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMISSILE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DETECTILLUSIONS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SETTRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LORE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LOCKPICKING]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STEALTH]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PICKPOCKET]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FATIGUE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INTOXICATION]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_LUCK]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRACKING]);
	//these could be used to save iwd2 skills
	//TODO: gemrb format
	for (ieStrRef& StrRef : act->StrRefs) {
		str->ReadStrRef(StrRef);
	}
	return 0;
}

void CREImporter::GetActorBG(Actor* act)
{
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_REPUTATION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HIDEINSHADOWS]);
	ieWordSigned tmpWord;
	str->ReadScalar(tmpWord);
	//skipping a word, labeled ArmorClass vs ArmorClassBase, so probably just the last computed value and thus useless
	str->ReadScalar(tmpWord);
	act->AC.SetNatural(tmpWord);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACCRUSHINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACMISSILEMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACPIERCINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACSLASHINGMOD]);
	ieByteSigned tmpByte;
	str->Read(&tmpByte, 1);
	act->ToHit.SetBase(tmpByte);
	str->Read(&tmpByte, 1);
	tmpWord = tmpByte * 2;
	if (tmpWord > 10) tmpWord -= 11;
	act->BaseStats[IE_NUMBEROFATTACKS] = (ieByte) tmpWord;
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSDEATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSWANDS]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSPOLY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSBREATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSSPELL]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTELECTRICITY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTACID]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGIC]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTSLASHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCRUSHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTPIERCING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMISSILE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DETECTILLUSIONS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SETTRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LORE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LOCKPICKING]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STEALTH]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PICKPOCKET]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FATIGUE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INTOXICATION]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_LUCK]);
	for (int i = 0; i < 21; i++) {
		str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PROFICIENCYBASTARDSWORD + i]);
	}

	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRACKING]);
	str->Seek(32, GEM_CURRENT_POS);
	for (auto& ref : act->StrRefs) {
		str->ReadStrRef(ref);
	}
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL2]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL3]);
	//this is IE_SEX, but we use the gender field for this
	str->Read(&act->ignoredFields.IgnoredGender, 1);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STREXTRA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INT]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_WIS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DEX]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CON]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CHR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALEBREAK]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HATEDRACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALERECOVERYTIME]);
	//skipping a byte, labeled MageSpecUpperWorld, while kit was MageSpecialization
	str->ReadScalar(tmpByte);
	str->ReadScalar<Actor::stat_t, ieDword>(act->BaseStats[IE_KIT]);
	act->BaseStats[IE_KIT] = ((act->BaseStats[IE_KIT] & 0xffff) << 16) +
		((act->BaseStats[IE_KIT] & 0xffff0000) >> 16);
	ReadScript(act, SCR_OVERRIDE);
	ReadScript(act, SCR_CLASS);
	ReadScript(act, SCR_RACE);
	ReadScript(act, SCR_GENERAL);
	ReadScript(act, SCR_DEFAULT);

	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_EA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_GENERAL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_RACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CLASS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPECIFIC]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SEX]);
	str->Seek(5, GEM_CURRENT_POS); // 5x SpecialCase in bg2/ee
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_ALIGNMENT]);
	str->ReadScalar(act->ignoredFields.saveGlobalID);
	str->ReadScalar(act->ignoredFields.savelocalID);
	ieVariable scriptname;
	str->ReadVariable(scriptname);
	act->ignoredFields.origScriptName = scriptname;
	act->SetScriptName(scriptname);
	act->KillVar.Reset();
	act->IncKillVar.Reset();

	str->ReadDword(KnownSpellsOffset);
	str->ReadDword(KnownSpellsCount);
	str->ReadDword(SpellMemorizationOffset);
	str->ReadDword(SpellMemorizationCount);
	str->ReadDword(MemorizedSpellsOffset);
	str->ReadDword(MemorizedSpellsCount);

	str->ReadDword(ItemSlotsOffset);
	str->ReadDword(ItemsOffset);
	str->ReadDword(ItemsCount);
	str->ReadDword(EffectsOffset);
	str->ReadDword(EffectsCount);

	ReadDialog(act);
}

void CREImporter::GetIWD2Spellpage(Actor* act, ieIWD2SpellType type, int level, int maxCount)
{
	ieDword spellindex;
	ieDword totalcount;
	ieDword memocount;

	int i = maxCount;
	CRESpellMemorization* sm = act->spellbook.GetSpellMemorization(type, level);
	assert(sm && sm->SlotCount == 0 && sm->SlotCountWithBonus == 0); // unused
	while (i--) {
		str->ReadDword(spellindex);
		str->ReadDword(totalcount);
		str->ReadDword(memocount);
		str->Seek(4, GEM_CURRENT_POS);
		const ResRef& tmp = ResolveSpellIndex(spellindex, level, type, act->BaseStats[IE_KIT]);
		if (tmp.IsEmpty()) {
			Log(ERROR, "CREImporter", "Unresolved spell index: {} level:{}, type: {}",
			    spellindex, level + 1, type);
			continue;
		}

		auto known = MakeHolder<CREKnownSpell>();
		known->Level = static_cast<ieWord>(level);
		known->Type = type;
		known->SpellResRef = tmp;
		sm->knownSpells.push_back(std::move(known));
		while (memocount--) {
			if (totalcount) {
				totalcount--;
			} else {
				Log(ERROR, "CREImporter", "More spells still known than memorised.");
				break;
			}
			auto memory = MakeHolder<CREMemorizedSpell>();
			memory->Flags = 1;
			memory->SpellResRef = tmp;
			sm->memorizedSpells.push_back(std::move(memory));
		}
		while (totalcount--) {
			auto memory = MakeHolder<CREMemorizedSpell>();
			memory->Flags = 0;
			memory->SpellResRef = tmp;
			sm->memorizedSpells.push_back(std::move(memory));
		}
	}
	// hacks for domain spells, since their count is not stored and also always 1
	// NOTE: luckily this does not cause save game incompatibility
	ieDword tmpDword;
	str->ReadDword(tmpDword);
	if (type == IE_IWD2_SPELL_DOMAIN && maxCount > 0) {
		sm->SlotCount = 1;
	} else {
		sm->SlotCount = (ieWord) tmpDword;
	}
	str->ReadDword(tmpDword);
	if (type == IE_IWD2_SPELL_DOMAIN && maxCount > 0) {
		sm->SlotCountWithBonus = 1;
	} else {
		sm->SlotCountWithBonus = (ieWord) tmpDword;
	}
}

void CREImporter::GetActorIWD2(Actor* act)
{
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_REPUTATION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HIDEINSHADOWS]);

	ieWordSigned tmpWord;
	str->ReadScalar(tmpWord);
	act->AC.SetNatural(tmpWord);

	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACCRUSHINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACMISSILEMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACPIERCINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACSLASHINGMOD]);

	ieByteSigned tmpByte;
	str->ReadScalar(tmpByte);
	act->ToHit.SetBase(tmpByte);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_NUMBEROFATTACKS]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSDEATH]); //Fortitude Save in V2.2
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSWANDS]); //Reflex Save in V2.2
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSPOLY]); // will Save in V2.2
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTELECTRICITY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTACID]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGIC]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTSLASHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCRUSHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTPIERCING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMISSILE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_MAGICDAMAGERESISTANCE]);
	str->Seek(4, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FATIGUE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INTOXICATION]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_LUCK]);
	// 1 byte turn undead — we recalculate anyway
	str->Seek(34, GEM_CURRENT_POS); //unknowns
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CLASSLEVELSUM]); //total levels
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELBARBARIAN]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELBARD]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELCLERIC]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELDRUID]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELFIGHTER]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELMONK]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELPALADIN]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELRANGER]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELTHIEF]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELSORCERER]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVELMAGE]);
	str->Seek(22, GEM_CURRENT_POS); //levels for classes
	for (int i = 0; i < 64; i++) {
		str->ReadStrRef(act->StrRefs[i]);
	}
	ReadScript(act, SCR_SPECIFICS);
	ReadScript(act, SCR_AREA);
	str->Read(&act->ignoredFields.iwd2DRLevel, 1);
	str->Seek(3, GEM_CURRENT_POS);
	str->ReadDword(act->BaseStats[IE_FEATS1]);
	str->ReadDword(act->BaseStats[IE_FEATS2]);
	str->ReadDword(act->BaseStats[IE_FEATS3]);
	str->Seek(12, GEM_CURRENT_POS);
	//proficiencies
	for (int i = 0; i < 26; i++) {
		str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PROFICIENCYBASTARDSWORD + i]);
	}
	//skills
	str->Seek(38, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_ALCHEMY]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_ANIMALS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_BLUFF]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CONCENTRATION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DIPLOMACY]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HIDEINSHADOWS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INTIMIDATE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LORE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STEALTH]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LOCKPICKING]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PICKPOCKET]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SEARCH]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPELLCRAFT]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MAGICDEVICE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRACKING]);
	str->Seek(50, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HATEDRACE]);
	//we got 7 more hated races
	for (int i = 0; i < 7; i++) {
		str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HATEDRACE2 + i]);
	}
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SUBRACE]);
	// skipping byte
	str->ReadScalar(tmpByte);
	str->Read(&act->ignoredFields.IgnoredGender, 1);

	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INT]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_WIS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DEX]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CON]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CHR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALEBREAK]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALERECOVERYTIME]);
	act->BaseStats[IE_MORALERECOVERYTIME] *= 60; // guess since IWD2 uses 1 here
	str->Seek(1, GEM_CURRENT_POS);
	//No KIT word order magic for IWD2
	str->ReadDword(act->BaseStats[IE_KIT]);
	ReadScript(act, SCR_OVERRIDE);
	ReadScript(act, SCR_CLASS);
	ReadScript(act, SCR_RACE);
	ReadScript(act, SCR_GENERAL);
	ReadScript(act, SCR_DEFAULT);
	//new scripting flags, one on each byte
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_AVATARREMOVAL]); //hidden
	str->Read(&act->SetDeathVar, 1); //set death variable
	str->Read(&act->IncKillCount, 1); //increase kill count
	str->Read(&act->ignoredFields.unknownIWDByte1, 1);
	for (int i = 0; i < 5; i++) {
		str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_INTERNAL_0 + i]);
	}
	ieVariable KillVar;
	str->ReadVariable(KillVar);
	act->KillVar = MakeVariable(KillVar);
	str->ReadVariable(KillVar);
	act->IncKillVar = MakeVariable(KillVar);
	str->ReadWord(act->ignoredFields.IWDAutoSaveLoc);
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_SAVEDXPOS]);
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_SAVEDYPOS]);
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_SAVEDFACE]);
	str->ReadArray(act->ignoredFields.IWDUnknowns);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRANSLUCENT]);
	str->ReadScalar(tmpByte); //fade speed
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPECFLAGS]); //spec. flags
	str->ReadScalar(tmpByte); //invisible
	str->ReadScalar(tmpWord); //unknown
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_UNUSED_SKILLPTS]); //unused skill points
	str->Seek(124, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_EA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_GENERAL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_RACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CLASS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPECIFIC]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SEX]);
	str->Seek(5, GEM_CURRENT_POS); // object.ids references that we don't save
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_ALIGNMENT]);
	str->ReadScalar(act->ignoredFields.saveGlobalID);
	str->ReadScalar(act->ignoredFields.savelocalID);
	ieVariable scriptname;
	str->ReadVariable(scriptname);
	act->ignoredFields.origScriptName = scriptname;
	act->SetScriptName(scriptname);

	KnownSpellsOffset = 0;
	KnownSpellsCount = 0;
	SpellMemorizationOffset = 0;
	SpellMemorizationCount = 0;
	MemorizedSpellsOffset = 0;
	MemorizedSpellsCount = 0;
	// skipping class (probably redundant), class mask (calculated)
	str->Seek(6, GEM_CURRENT_POS);
	ieDword ClassSpellOffsets[8 * 9];

	//spellbook spells
	for (int i = 0; i < 7 * 9; i++) {
		str->ReadDword(ClassSpellOffsets[i]);
	}
	ieDword ClassSpellCounts[8 * 9];
	for (int i = 0; i < 7 * 9; i++) {
		str->ReadDword(ClassSpellCounts[i]);
	}

	//domain spells
	for (int i = 7 * 9; i < 8 * 9; i++) {
		str->ReadDword(ClassSpellOffsets[i]);
	}
	for (int i = 7 * 9; i < 8 * 9; i++) {
		str->ReadDword(ClassSpellCounts[i]);
	}

	ieDword InnateOffset;
	ieDword InnateCount;
	ieDword SongOffset;
	ieDword SongCount;
	ieDword ShapeOffset;
	ieDword ShapeCount;
	str->ReadDword(InnateOffset);
	str->ReadDword(InnateCount);
	str->ReadDword(SongOffset);
	str->ReadDword(SongCount);
	str->ReadDword(ShapeOffset);
	str->ReadDword(ShapeCount);

	str->ReadDword(ItemSlotsOffset);
	str->ReadDword(ItemsOffset);
	str->ReadDword(ItemsCount);
	str->ReadDword(EffectsOffset);
	str->ReadDword(EffectsCount);

	ReadDialog(act);

	for (int i = 0; i < 8; i++) {
		for (int lev = 0; lev < 9; lev++) {
			//if everything is alright, then seeking is not needed
			assert(str->GetPos() == CREOffset + ClassSpellOffsets[i * 9 + lev]);
			GetIWD2Spellpage(act, (ieIWD2SpellType) i, lev, ClassSpellCounts[i * 9 + lev]);
		}
	}
	str->Seek(CREOffset + InnateOffset, GEM_STREAM_START);
	GetIWD2Spellpage(act, IE_IWD2_SPELL_INNATE, 0, InnateCount);

	str->Seek(CREOffset + SongOffset, GEM_STREAM_START);
	GetIWD2Spellpage(act, IE_IWD2_SPELL_SONG, 0, SongCount);

	str->Seek(CREOffset + ShapeOffset, GEM_STREAM_START);
	GetIWD2Spellpage(act, IE_IWD2_SPELL_SHAPE, 0, ShapeCount);
}

void CREImporter::GetActorIWD1(Actor* act) //9.0
{
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_REPUTATION]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HIDEINSHADOWS]);
	//skipping a word
	str->Seek(2, GEM_CURRENT_POS);
	ieWordSigned tmpWord;
	str->ReadScalar(tmpWord);
	act->AC.SetNatural(tmpWord);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACCRUSHINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACMISSILEMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACPIERCINGMOD]);
	str->ReadScalar<Actor::stat_t, ieWordSigned>(act->BaseStats[IE_ACSLASHINGMOD]);

	ieByteSigned tmpByte;
	str->Read(&tmpByte, 1);
	act->ToHit.SetBase(tmpByte);
	str->Read(&tmpByte, 1);
	tmpByte = tmpByte * 2;
	if (tmpByte > 10) tmpByte -= 11;
	act->BaseStats[IE_NUMBEROFATTACKS] = tmpByte;
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSDEATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSWANDS]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSPOLY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSBREATH]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_SAVEVSSPELL]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTELECTRICITY]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTACID]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGIC]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICFIRE]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMAGICCOLD]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTSLASHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTCRUSHING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTPIERCING]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_RESISTMISSILE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DETECTILLUSIONS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SETTRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LORE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LOCKPICKING]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STEALTH]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRAPS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PICKPOCKET]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_FATIGUE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INTOXICATION]);
	str->ReadScalar<Actor::stat_t, ieByteSigned>(act->BaseStats[IE_LUCK]);
	for (int i = 0; i < 21; i++) {
		str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_PROFICIENCYBASTARDSWORD + i]);
	}
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_TRACKING]);
	// unused, supposedly tracking target scriptname, which is pointless with how tracking works in iwd
	str->Seek(32, GEM_CURRENT_POS);
	for (auto& ref : act->StrRefs) {
		str->ReadStrRef(ref);
	}
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL2]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_LEVEL3]);
	//this is rumoured to be IE_SEX, but we use the gender field for this
	str->Read(&act->ignoredFields.IgnoredGender, 1);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_STREXTRA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_INT]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_WIS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_DEX]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CON]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CHR]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALEBREAK]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_HATEDRACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_MORALERECOVERYTIME]);
	str->ReadScalar(tmpByte); //skipping a byte
	str->ReadDword(act->BaseStats[IE_KIT]);
	act->BaseStats[IE_KIT] = ((act->BaseStats[IE_KIT] & 0xffff) << 16) +
		((act->BaseStats[IE_KIT] & 0xffff0000) >> 16);
	ReadScript(act, SCR_OVERRIDE);
	ReadScript(act, SCR_CLASS);
	ReadScript(act, SCR_RACE);
	ReadScript(act, SCR_GENERAL);
	ReadScript(act, SCR_DEFAULT);
	//new scripting flags, one on each byte
	str->Read(&tmpByte, 1); //hidden
	if (tmpByte) {
		act->BaseStats[IE_AVATARREMOVAL] = tmpByte;
	}
	str->Read(&act->SetDeathVar, 1); //set death variable
	str->Read(&act->IncKillCount, 1); //increase kill count
	str->Read(&act->ignoredFields.unknownIWDByte1, 1);
	for (int i = 0; i < 5; i++) {
		str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_INTERNAL_0 + i]);
	}
	ieVariable KillVar;
	str->ReadVariable(KillVar); // use these as needed
	act->KillVar = MakeVariable(KillVar);
	str->ReadVariable(KillVar);
	act->IncKillVar = MakeVariable(KillVar);
	str->ReadWord(act->ignoredFields.IWDAutoSaveLoc);
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_SAVEDXPOS]);
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_SAVEDYPOS]);
	str->ReadScalar<Actor::stat_t, ieWord>(act->BaseStats[IE_SAVEDFACE]);
	str->ReadArray(act->ignoredFields.IWDUnknowns);
	str->ReadArray(act->ignoredFields.IWDUnknowns2);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_EA]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_GENERAL]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_RACE]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_CLASS]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SPECIFIC]);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_SEX]);
	str->Seek(5, GEM_CURRENT_POS);
	str->ReadScalar<Actor::stat_t, ieByte>(act->BaseStats[IE_ALIGNMENT]);
	str->ReadScalar(act->ignoredFields.saveGlobalID);
	str->ReadScalar(act->ignoredFields.savelocalID);
	ieVariable scriptname;
	str->ReadVariable(scriptname);
	act->ignoredFields.origScriptName = scriptname;
	act->SetScriptName(scriptname);

	str->ReadDword(KnownSpellsOffset);
	str->ReadDword(KnownSpellsCount);
	str->ReadDword(SpellMemorizationOffset);
	str->ReadDword(SpellMemorizationCount);
	str->ReadDword(MemorizedSpellsOffset);
	str->ReadDword(MemorizedSpellsCount);

	str->ReadDword(ItemSlotsOffset);
	str->ReadDword(ItemsOffset);
	str->ReadDword(ItemsCount);
	str->ReadDword(EffectsOffset);
	str->ReadDword(EffectsCount);

	ReadDialog(act);
}

int CREImporter::GetStoredFileSize(const Actor* actor)
{
	int headersize;
	unsigned int Inventory_Size;

	version = actor->creVersion;
	switch (version) {
		case CREVersion::GemRB:
			headersize = 0x2d4;
			//minus fist
			Inventory_Size = actor->inventory.GetSlotCount() - 1;
			TotSCEFF = 1;
			break;
		case CREVersion::V1_1: // totsc/bg2/tob (still V1.0, but large effects)
		case CREVersion::V1_0: // bg1
			headersize = 0x2d4;
			Inventory_Size = 38;
			//we should know it is bg1
			if (actor->creVersion == CREVersion::V1_1) {
				TotSCEFF = 1;
			} else {
				TotSCEFF = 0;
			}
			break;
		case CREVersion::V1_2: // pst
			headersize = 0x378;
			Inventory_Size = 46;
			TotSCEFF = 0;
			break;
		case CREVersion::V2_2: // iwd2
			headersize = 0x62e; // with offsets
			Inventory_Size = 50;
			TotSCEFF = 1;
			break;
		case CREVersion::V9_0: // iwd
			headersize = 0x33c;
			Inventory_Size = 38;
			TotSCEFF = 1;
			break;
		default:
			return -1;
	}
	KnownSpellsOffset = headersize;

	if (actor->creVersion == CREVersion::V2_2) { // iwd2
		for (int type = IE_IWD2_SPELL_BARD; type < IE_IWD2_SPELL_DOMAIN; type++) {
			for (int level = 0; level < 9; level++) {
				headersize += GetIWD2SpellpageSize(actor, (ieIWD2SpellType) type, level) * 16 + 8;
			}
		}
		for (int level = 0; level < 9; level++) {
			headersize += GetIWD2SpellpageSize(actor, IE_IWD2_SPELL_DOMAIN, level) * 16 + 8;
		}
		for (int type = IE_IWD2_SPELL_INNATE; type < NUM_IWD2_SPELLTYPES; type++) {
			headersize += GetIWD2SpellpageSize(actor, (ieIWD2SpellType) type, 0) * 16 + 8;
		}
	} else { //others
		//adding known spells
		KnownSpellsCount = actor->spellbook.GetTotalKnownSpellsCount();
		headersize += KnownSpellsCount * 12;
		SpellMemorizationOffset = headersize;

		//adding spell pages
		SpellMemorizationCount = actor->spellbook.GetTotalPageCount();
		headersize += SpellMemorizationCount * 16;
		MemorizedSpellsOffset = headersize;

		MemorizedSpellsCount = actor->spellbook.GetTotalMemorizedSpellsCount();
		headersize += MemorizedSpellsCount * 12;
	}
	ItemSlotsOffset = headersize;

	//adding itemslot table size and equipped slot fields
	headersize += Inventory_Size * sizeof(ieWord) + sizeof(ieWord) * 2;
	ItemsOffset = headersize;

	//counting items (calculating item storage)
	ItemsCount = 0;
	for (unsigned int i = 0; i < Inventory_Size; i++) {
		unsigned int j = core->QuerySlot(i + 1);
		const CREItem* it = actor->inventory.GetSlotItem(j);
		if (it) {
			ItemsCount++;
		}
	}
	headersize += ItemsCount * 20;

	auto CountVarEffects = [&actor]() {
		ieDword count = 0;
		auto iter = actor->fxqueue.GetFirstEffect();
		const Effect* fx = actor->fxqueue.GetNextEffect(iter);
		while (fx) {
			if (fx->Opcode == FAKE_VARIABLE_OPCODE) {
				count++;
			}
			fx = actor->fxqueue.GetNextEffect(iter);
		}
		return count;
	};

	EffectsOffset = headersize;
	//adding effects
	EffectsCount = actor->fxqueue.GetSavedEffectsCount();
	ieDword varEffectsCount = CountVarEffects();
	VariablesCount = static_cast<ieDword>(actor->locals.size());
	// dead actors will have the effect, but since it was never executed, no var in locals
	// Yoshimo in the bg2 test save is an example with 10 vs 0
	if (VariablesCount > 0) {
		// safer decrease for older saves
		VariablesCount -= std::min(varEffectsCount, VariablesCount);
	}
	if (VariablesCount || varEffectsCount) {
		TotSCEFF = 1;
	}
	if (TotSCEFF) {
		headersize += (VariablesCount + EffectsCount) * 264;
	} else {
		//if there are variables, then TotSCEFF is set
		headersize += EffectsCount * 48;
	}

	return headersize;
}

int CREImporter::PutInventory(DataStream* stream, const Actor* actor, unsigned int size) const
{
	ieWord ItemCount = 0;
	std::vector<ieWord> indices(size, -1);
	AutoTable slotTypeTable = gamedata->LoadTable("slottype", true);
	assert(slotTypeTable);

	// the cloak slot ruins the otherwise predictable order
	for (unsigned int i = 0; i < size; i++) {
		// skipping fists is embedded in the table values and is the reason for the -1 below
		TableMgr::index_t row = slotTypeTable->FindTableValue("SAVEORDER", i);
		if (row == TableMgr::npos) {
			continue;
		}
		unsigned int j = core->QuerySlot(row);
		const CREItem* it = actor->inventory.GetSlotItem(j);
		if (it) {
			indices[row - 1] = ItemCount++;
		}
	}
	for (unsigned int i = 0; i < size; i++) {
		stream->WriteWord(indices[i]);
	}

	ieWord equipped = actor->inventory.GetEquipped();
	// translate index back to weapon set stored format
	if (actor->creVersion == CREVersion::V2_2 && equipped > 0 && equipped <= 3) {
		equipped *= 2;
	}
	stream->WriteScalar<int, ieWord>(equipped);
	stream->WriteScalar<int, ieWord>(actor->inventory.GetEquippedHeader());

	for (unsigned int i = 0; i < size; i++) {
		//ignore first element, getinventorysize makes space for fist
		TableMgr::index_t row = slotTypeTable->FindTableValue("SAVEORDER", i);
		if (row == TableMgr::npos) {
			continue;
		}
		unsigned int j = core->QuerySlot(row);
		const CREItem* it = actor->inventory.GetSlotItem(j);
		if (!it) {
			continue;
		}
		stream->WriteResRef(it->ItemResRef);
		stream->WriteWord(it->Expired);
		stream->WriteWord(it->Usages[0]);
		stream->WriteWord(it->Usages[1]);
		stream->WriteWord(it->Usages[2]);
		ieDword tmpDword = it->Flags;
		//IWD uses this bit differently
		if (core->HasFeature(GFFlags::MAGICBIT)) {
			if (it->Flags & IE_INV_ITEM_MAGICBIT) {
				tmpDword |= IE_INV_ITEM_UNDROPPABLE;
			} else {
				tmpDword &= ~IE_INV_ITEM_UNDROPPABLE;
			}
		}
		// bg1 saved only the first 3 bits!?
		// it's more complicated, but too complicated right now, bg2ee test save shows both behaviours
		bool force = actor->GetLongName() != u"Cespenar"; // HACK
		if (force && (actor->creVersion == CREVersion::V1_0 || actor->creVersion == CREVersion::V1_1 || actor->creVersion == CREVersion::V1_2)) {
			stream->WriteDword(tmpDword & (IE_INV_ITEM_UNDROPPABLE - 1));
		} else if (!force || actor->creVersion == CREVersion::V9_0 || actor->creVersion == CREVersion::V2_2) {
			stream->WriteDword(tmpDword & (IE_INV_ITEM_ACQUIRED - 1));
		} else {
			stream->WriteDword(tmpDword);
		}
	}
	return 0;
}

int CREImporter::PutHeader(DataStream* stream, const Actor* actor) const
{
	char Signature[8];

	memcpy(Signature, "CRE V0.0", 8);
	Signature[5] += static_cast<int>(version) / 10;
	if (actor->creVersion != CREVersion::V1_1) {
		Signature[7] += static_cast<int>(version) % 10;
	}
	stream->Write(Signature, 8);
	stream->WriteStrRef(actor->LongStrRef);
	stream->WriteStrRef(actor->ShortStrRef);
	stream->WriteDword(actor->BaseStats[IE_MC_FLAGS]);
	if (version == CREVersion::V2_2) {
		stream->WriteDword(actor->ignoredFields.iwd2XPValue);
	} else {
		stream->WriteDword(actor->BaseStats[IE_XPVALUE]);
	}
	stream->WriteDword(actor->BaseStats[IE_XP]);
	stream->WriteDword(actor->BaseStats[IE_GOLD]);
	stream->WriteDword(actor->BaseStats[IE_STATE_ID]);
	ieWord tmpWord = static_cast<ieWord>(actor->BaseStats[IE_HITPOINTS]);
	//decrease the hp back to the one without constitution bonus
	// (but only player classes can have it)
	tmpWord = (ieWord) (tmpWord - actor->GetHpAdjustment(actor->GetXPLevel(false), false));
	stream->WriteWord(tmpWord);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_MAXHITPOINTS]);
	stream->WriteDword(actor->BaseStats[IE_ANIMATION_ID]);
	for (int i = 0; i < 7; i++) {
		if (actor->creVersion == CREVersion::V1_2) {
			Signature[i] = actor->ignoredFields.pstBG1colors[i];
		} else {
			Signature[i] = (char) actor->BaseStats[IE_COLORS + i];
		}
	}

	//old effect type
	Signature[7] = TotSCEFF;
	stream->Write(Signature, 8);

	// see the read above, this just ensures save compatibility
	ResRef smallPortrait = actor->SmallPortrait;
	if (core->HasFeature(GFFlags::HAS_EE_EFFECTS) && *actor->LargePortrait.rbegin() != 'M' && actor->SmallPortrait != "NONE") {
		*smallPortrait.rbegin() = 'M';
	}
	stream->WriteResRef(smallPortrait);
	stream->WriteResRef(actor->LargePortrait);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_REPUTATION]);
	if (actor->creVersion == CREVersion::V2_2) {
		stream->WriteFilling(1);
	} else {
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_HIDEINSHADOWS]);
	}
	//from here it differs, slightly
	stream->WriteScalar<int, ieWord>(actor->AC.GetNatural());
	//iwd2 doesn't store this a second time,
	//probably gemrb format shouldn't either?
	if (actor->creVersion != CREVersion::V2_2) {
		stream->WriteScalar<int, ieWord>(actor->AC.GetNatural());
	}
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_ACCRUSHINGMOD]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_ACMISSILEMOD]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_ACPIERCINGMOD]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_ACSLASHINGMOD]);
	stream->WriteScalar<int, ieByte>(actor->ToHit.GetBase());

	ieByte tmpByte = static_cast<ieByte>(actor->BaseStats[IE_NUMBEROFATTACKS]);
	if (actor->creVersion != CREVersion::V2_2 && actor->InParty && actor->HasPlayerClass()) {
		// not setting to 2 just in case they got a permanent APR change applied
		bool eligible;
		int extra = actor->GetStyleExtraAPR(eligible);
		tmpByte -= 2 * actor->IsDualWielding() + extra;
		if (tmpByte != 2) {
			Log(DEBUG, "CREImporter", "Detected creature '{}' with uncommon APR: {}", fmt::WideToChar { actor->GetName() }, tmpByte / 2);
		}
	}

	if (actor->creVersion == CREVersion::V2_2) {
		stream->Write(&tmpByte, 1);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEFORTITUDE]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEREFLEX]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEWILL]);
	} else {
		if (actor->creVersion != CREVersion::GemRB) {
			if (tmpByte & 1)
				tmpByte = tmpByte / 2 + 6;
			else
				tmpByte /= 2;
		}
		stream->Write(&tmpByte, 1);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEVSDEATH]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEVSWANDS]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEVSPOLY]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEVSBREATH]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SAVEVSSPELL]);
	}
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTFIRE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTCOLD]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTELECTRICITY]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTACID]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTMAGIC]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTMAGICFIRE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTMAGICCOLD]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTSLASHING]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTCRUSHING]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTPIERCING]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RESISTMISSILE]);
	if (actor->creVersion == CREVersion::V2_2) {
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MAGICDAMAGERESISTANCE]);
		stream->WriteFilling(4);
	} else {
		if (actor->creVersion == CREVersion::V1_2) {
			stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_FREESLOTS]);
		} else {
			stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_DETECTILLUSIONS]);
		}
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SETTRAPS]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LORE]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LOCKPICKING]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_STEALTH]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_TRAPS]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_PICKPOCKET]);
	}
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_FATIGUE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_INTOXICATION]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LUCK]);

	if (actor->creVersion == CREVersion::V2_2) {
		//this is rather fuzzy
		//turnundead level, + 33 bytes of zero
		stream->WriteFilling(34);
		//total levels
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASSLEVELSUM]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELBARBARIAN]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELBARD]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELCLERIC]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELDRUID]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELFIGHTER]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELMONK]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELPALADIN]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELRANGER]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELTHIEF]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELSORCERER]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVELMAGE]);
		//some stuffing
		stream->WriteFilling(22);
		//string references
		for (int i = 0; i < 64; i++) {
			stream->WriteStrRef(actor->StrRefs[i]);
		}
		stream->WriteResRef(actor->GetScript(SCR_SPECIFICS));
		stream->WriteResRef(actor->GetScript(SCR_AREA));
		stream->Write(&actor->ignoredFields.iwd2DRLevel, 1);
		//unknowns before feats
		stream->WriteFilling(3);
		//feats
		stream->WriteDword(actor->BaseStats[IE_FEATS1]);
		stream->WriteDword(actor->BaseStats[IE_FEATS2]);
		stream->WriteDword(actor->BaseStats[IE_FEATS3]);
		stream->WriteFilling(12);
		//proficiencies
		for (int i = 0; i < 26; i++) {
			stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_PROFICIENCYBASTARDSWORD + i]);
		}
		stream->WriteFilling(38);
		//alchemy
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ALCHEMY]);
		//animals
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ANIMALS]);
		//bluff
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_BLUFF]);
		//concentration
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CONCENTRATION]);
		//diplomacy
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_DIPLOMACY]);
		//disarm trap
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_TRAPS]);
		//hide
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_HIDEINSHADOWS]);
		//intimidate
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_INTIMIDATE]);
		//lore
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LORE]);
		//move silently
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_STEALTH]);
		//open lock
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LOCKPICKING]);
		//pickpocket
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_PICKPOCKET]);
		//search
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SEARCH]);
		//spellcraft
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPELLCRAFT]);
		//use magic device
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MAGICDEVICE]);
		//tracking
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_TRACKING]);
		stream->WriteFilling(50);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CR]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_HATEDRACE]);
		for (int i = 0; i < 7; i++) {
			stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_HATEDRACE2 + i]);
		}
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SUBRACE]);
		stream->WriteFilling(1); //unknown
		stream->Write(&actor->ignoredFields.IgnoredGender, 1);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_STR]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_INT]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_WIS]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_DEX]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CON]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CHR]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MORALE]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MORALEBREAK]);
		tmpByte = actor->BaseStats[IE_MORALERECOVERYTIME];
		tmpByte /= 60;
		stream->WriteScalar<Actor::stat_t, ieByte>(tmpByte);
		// unknown byte
		stream->WriteFilling(1);
		// no kit word order magic for iwd2
		stream->WriteDword(actor->BaseStats[IE_KIT]);
		stream->WriteResRef(actor->GetScript(SCR_OVERRIDE, true));
		stream->WriteResRef(actor->GetScript(SCR_CLASS, true));
		stream->WriteResRef(actor->GetScript(SCR_RACE, true));
		stream->WriteResRef(actor->GetScript(SCR_GENERAL, true));
		stream->WriteResRef(actor->GetScript(SCR_DEFAULT, true));
	} else {
		for (int i = 0; i < 21; i++) {
			stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_PROFICIENCYBASTARDSWORD + i]);
		}
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_TRACKING]);
		stream->WriteFilling(32);
		for (const auto& ref : actor->StrRefs) {
			stream->WriteStrRef(ref);
		}
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVEL]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVEL2]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_LEVEL3]);
		stream->Write(&actor->ignoredFields.IgnoredGender, 1);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_STR]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_STREXTRA]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_INT]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_WIS]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_DEX]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CON]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CHR]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MORALE]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MORALEBREAK]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_HATEDRACE]);
		stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_MORALERECOVERYTIME]);
		// unknown byte
		stream->WriteFilling(1);
		if (actor->creVersion == CREVersion::V1_2) {
			// no reordering in pst
			stream->WriteDword(actor->BaseStats[IE_KIT]);
		} else {
			ieDword tmpDword = ((actor->BaseStats[IE_KIT] & 0xffff) << 16) +
				((actor->BaseStats[IE_KIT] & 0xffff0000) >> 16);
			stream->WriteDword(tmpDword);
		}
		stream->WriteResRef(actor->GetScript(SCR_OVERRIDE, true));
		stream->WriteResRef(actor->GetScript(SCR_CLASS, true));
		stream->WriteResRef(actor->GetScript(SCR_RACE, true));
		stream->WriteResRef(actor->GetScript(SCR_GENERAL, true));
		stream->WriteResRef(actor->GetScript(SCR_DEFAULT, true));
	}
	//now follows the fuzzy part in separate putactor... functions
	return 0;
}

int CREImporter::PutActorGemRB(DataStream* stream, const Actor* actor, ieDword InvSize) const
{
	//similar in all engines
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_EA]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_GENERAL]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RACE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASS]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECIFIC]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SEX]);
	stream->WriteFilling(5); //unknown bytes
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ALIGNMENT]);
	stream->WriteDword(InvSize); //saving the inventory size to this unused part
	stream->WriteVariable(actor->GetScriptName());
	return 0;
}

int CREImporter::PutActorBG(DataStream* stream, const Actor* actor) const
{
	//similar in all engines
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_EA]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_GENERAL]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RACE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASS]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECIFIC]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SEX]);
	stream->WriteFilling(5); //unknown bytes
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ALIGNMENT]);
	stream->WriteScalar(actor->ignoredFields.saveGlobalID);
	stream->WriteScalar(actor->ignoredFields.savelocalID);
	stream->WriteVariable(actor->ignoredFields.origScriptName);
	return 0;
}

int CREImporter::PutActorPST(DataStream* stream, const Actor* actor) const
{
	stream->WriteArray(actor->ignoredFields.pstDwords);
	stream->WriteDword(actor->ignoredFields.pstOverlayOffset);
	stream->WriteDword(OverlayMemorySize);
	stream->WriteDword(actor->BaseStats[IE_XP_MAGE]);
	stream->WriteDword(actor->BaseStats[IE_XP_THIEF]);
	for (int i = 0; i < 10; i++) {
		stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_INTERNAL_0 + i]);
	}
	for (const auto& counter : actor->DeathCounters) {
		stream->WriteScalar(counter);
	}
	stream->WriteVariable(actor->KillVar);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_DIALOGRANGE]);
	stream->Write(&actor->ignoredFields.pstPersonalSpace, 1);
	stream->WriteFilling(1); //unknown
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_COLORCOUNT]);
	stream->WriteDword(actor->AppearanceFlags);

	for (int i = 0; i < 7; i++) {
		// ignore IE_COLORCOUNT conflict with IE_HAIR_COLOR by ignoring the latter, just like on load
		stream->WriteScalar<Actor::stat_t, ieWord>(i < 6 ? actor->BaseStats[IE_COLORS + i] : 0);
	}
	stream->Write(actor->ignoredFields.pstColorBytes, 10);
	stream->WriteFilling(16);
	stream->WriteWord(actor->ignoredFields.pstWord1);
	stream->WriteWord(actor->ignoredFields.pstWord2);
	stream->WriteFilling(1);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECIES]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_TEAM]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_FACTION]);
	//similar in all engines
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_EA]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_GENERAL]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RACE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASS]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECIFIC]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SEX]);
	stream->WriteFilling(5); //unknown bytes
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ALIGNMENT]);
	stream->WriteScalar(actor->ignoredFields.saveGlobalID);
	stream->WriteScalar(actor->ignoredFields.savelocalID);
	stream->WriteVariable(actor->ignoredFields.origScriptName);
	return 0;
}

int CREImporter::PutActorIWD1(DataStream* stream, const Actor* actor) const
{
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_AVATARREMOVAL]);
	stream->Write(&actor->SetDeathVar, 1);
	stream->Write(&actor->IncKillCount, 1);
	stream->Write(&actor->ignoredFields.unknownIWDByte1, 1);
	for (int i = 0; i < 5; i++) {
		stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_INTERNAL_0 + i]);
	}
	stream->WriteVariable(actor->KillVar); // some variable names in iwd
	stream->WriteVariable(actor->IncKillVar); // some variable names in iwd
	stream->WriteWord(actor->ignoredFields.IWDAutoSaveLoc);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_SAVEDXPOS]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_SAVEDYPOS]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_SAVEDFACE]);
	stream->WriteArray(actor->ignoredFields.IWDUnknowns);
	stream->WriteArray(actor->ignoredFields.IWDUnknowns2);
	//similar in all engines
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_EA]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_GENERAL]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RACE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASS]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECIFIC]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SEX]);
	stream->WriteFilling(5); //unknown bytes
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ALIGNMENT]);
	stream->WriteScalar(actor->ignoredFields.saveGlobalID);
	stream->WriteScalar(actor->ignoredFields.savelocalID);
	stream->WriteVariable(actor->ignoredFields.origScriptName);
	return 0;
}

int CREImporter::PutActorIWD2(DataStream* stream, const Actor* actor) const
{
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_AVATARREMOVAL]);
	stream->WriteScalar(actor->SetDeathVar);
	stream->WriteScalar(actor->IncKillCount);
	stream->WriteScalar(actor->ignoredFields.unknownIWDByte1);
	for (int i = 0; i < 5; i++) {
		stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_INTERNAL_0 + i]);
	}
	stream->WriteVariable(actor->KillVar); // some variable names in iwd
	stream->WriteVariable(actor->IncKillVar); // some variable names in iwd
	stream->WriteWord(actor->ignoredFields.IWDAutoSaveLoc);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_SAVEDXPOS]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_SAVEDYPOS]);
	stream->WriteScalar<Actor::stat_t, ieWord>(actor->BaseStats[IE_SAVEDFACE]);
	stream->WriteArray(actor->ignoredFields.IWDUnknowns);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_TRANSLUCENT]);
	stream->WriteFilling(1); //fade speed
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECFLAGS]);
	stream->WriteFilling(3); //invisible, 2 unknowns
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_UNUSED_SKILLPTS]);
	stream->WriteFilling(124);
	//similar in all engines
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_EA]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_GENERAL]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_RACE]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASS]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SPECIFIC]);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_SEX]);
	stream->WriteFilling(5); //unknown bytes
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_ALIGNMENT]);
	stream->WriteScalar(actor->ignoredFields.saveGlobalID);
	stream->WriteScalar(actor->ignoredFields.savelocalID);
	stream->WriteVariable(actor->ignoredFields.origScriptName);
	stream->WriteScalar<Actor::stat_t, ieByte>(actor->BaseStats[IE_CLASS]);
	stream->WriteFilling(1);
	stream->WriteScalar<int, ieDword>(actor->GetClassMask());
	return 0;
}

int CREImporter::PutKnownSpells(DataStream* stream, const Actor* actor) const
{
	int type = actor->spellbook.GetTypes();
	for (int i = 0; i < type; i++) {
		unsigned int level = actor->spellbook.GetSpellLevelCount(i);
		for (unsigned int j = 0; j < level; j++) {
			unsigned int knownCount = actor->spellbook.GetKnownSpellsCount(i, j);
			if (!knownCount) continue;
			for (int k = knownCount - 1; k >= 0; k--) {
				auto ck = actor->spellbook.GetKnownSpell(i, j, k);
				assert(ck);
				stream->WriteResRef(ck->SpellResRef);
				stream->WriteWord(ck->Level);
				stream->WriteWord(ck->Type);
			}
		}
	}
	return 0;
}

int CREImporter::PutSpellPages(DataStream* stream, const Actor* actor) const
{
	ieDword SpellIndex = 0;
	const auto& bonuses = gamedata->GetBonusSpells(actor->GetStat(IE_WIS));

	int type = actor->spellbook.GetTypes();
	for (int i = 0; i < type; i++) {
		unsigned int level = actor->spellbook.GetSpellLevelCount(i);
		for (ieWord j = 0; j < level; ++j) {
			stream->WriteScalar(j);
			ieDword tmpDword = actor->spellbook.GetMemorizedSpellsCount(i, j, false);
			int tmp = actor->spellbook.GetMemorizableSpellsCount(i, j, false);
			stream->WriteScalar<int, ieWord>(tmp);
			// bg1 apparently counted only the wisdom bonus, not anything extra from effects (Edwin or the ring of holiness)
			// we always reconstruct it on load, so it doesn't matter to us
			if (actor->creVersion == CREVersion::V1_1 || actor->creVersion == CREVersion::V1_2 || (actor->creVersion == CREVersion::V9_0 && core->config.GameType == "how")) {
				// pst didn't use the table, even though it kept a copy from bg1
				// iwd1:how didn't store the bonus, iwd1 did??
				// bg2ee also appears to skip the wisdom bonus
			} else if (tmp && i == IE_SPELL_TYPE_PRIEST && !bonuses.empty() && (actor->GetClericLevel() || actor->GetDruidLevel())) {
				tmp += bonuses[j];
			}
			stream->WriteScalar<int, ieWord>(tmp);
			stream->WriteScalar<int, ieWord>(i);
			stream->WriteDword(SpellIndex);
			stream->WriteDword(tmpDword);
			SpellIndex += tmpDword;
		}
	}
	return 0;
}

int CREImporter::PutMemorizedSpells(DataStream* stream, const Actor* actor) const
{
	int type = actor->spellbook.GetTypes();
	for (int i = 0; i < type; i++) {
		unsigned int level = actor->spellbook.GetSpellLevelCount(i);
		for (unsigned int j = 0; j < level; j++) {
			unsigned int memoCount = actor->spellbook.GetMemorizedSpellsCount(i, j, false);
			for (unsigned int k = 0; k < memoCount; k++) {
				const CREMemorizedSpell* cm = actor->spellbook.GetMemorizedSpell(i, j, k);
				assert(cm);
				stream->WriteResRef(cm->SpellResRef);
				stream->WriteDword(cm->Flags);
			}
		}
	}
	return 0;
}

int CREImporter::PutEffects(DataStream* stream, const Actor* actor) const
{
	PluginHolder<EffectMgr> eM = MakePluginHolder<EffectMgr>(IE_EFF_CLASS_ID);
	assert(eM != nullptr);

	auto f = actor->fxqueue.GetFirstEffect();
	for (unsigned int i = 0; i < EffectsCount; i++) {
		const Effect* fx = actor->fxqueue.GetNextSavedEffect(f);

		assert(fx != nullptr);

		if (TotSCEFF) {
			eM->PutEffectV2(stream, fx);
		} else {
			stream->WriteScalar<ieDword, ieWord>(fx->Opcode);
			stream->WriteScalar<ieDword, ieByte>(fx->Target);
			stream->WriteScalar<ieDword, ieByte>(fx->Power);
			stream->WriteDword(fx->Parameter1);
			stream->WriteDword(fx->Parameter2);
			stream->WriteScalar<ieDword, ieByte>(fx->TimingMode);
			stream->WriteScalar<ieDword, ieByte>(fx->Resistance);
			stream->WriteDword(fx->Duration);
			stream->WriteScalar<ieDword, ieByte>(fx->ProbabilityRangeMax);
			stream->WriteScalar<ieDword, ieByte>(fx->ProbabilityRangeMin);
			stream->WriteResRef(fx->Resource);
			stream->WriteDword(fx->DiceThrown);
			stream->WriteDword(fx->DiceSides);
			stream->WriteDword(fx->SavingThrowType);
			stream->WriteDword(fx->SavingThrowBonus);
			//isvariable
			stream->WriteFilling(4);
		}
	}
	return 0;
}

// there is actually no variable section
// local variables are all stored as effects, so we add them as such
int CREImporter::PutVariables(DataStream* stream, const Actor* actor) const
{
	constexpr ieDword FAKE_VARIABLE_MARKER = 1;
	ieDword value;
	ieDword tmpDword;

	auto HasVarEffect = [&actor](const ieVariable& var, ieDword value) {
		auto iter = actor->fxqueue.GetFirstEffect();
		const Effect* fx = actor->fxqueue.GetNextEffect(iter);
		while (fx) {
			if (fx->Opcode == FAKE_VARIABLE_OPCODE && fx->Parameter1 == value && fx->VariableName == var) {
				return true;
			}
			fx = actor->fxqueue.GetNextEffect(iter);
		}
		return false;
	};

	for (const auto& entry : actor->locals) {
		value = entry.second;
		// make sure such an effect doesn't already exist - currently we duplicate them
		if (HasVarEffect(entry.first, value)) continue;

		stream->WriteFilling(8);
		tmpDword = FAKE_VARIABLE_OPCODE;
		stream->WriteDword(tmpDword);
		stream->WriteFilling(8); //type, power
		stream->WriteDword(value); //param #1
		stream->WriteFilling(4); //param #2
		//HoW has an assertion to ensure timing is nonzero (even for variables)
		value = 1;
		stream->WriteDword(value); //timing
		//duration, chance, resource, dices, saves
		stream->WriteFilling(32);
		tmpDword = FAKE_VARIABLE_MARKER;
		stream->WriteDword(tmpDword); //variable marker
		stream->WriteFilling(92); //23 * 4
		stream->WriteVariableUC(entry.first);
		stream->WriteFilling(72); //32 + 72
	}
	return 0;
}

//Don't forget to add 8 for the totals/bonus fields
ieDword CREImporter::GetIWD2SpellpageSize(const Actor* actor, ieIWD2SpellType type, int level) const
{
	return actor->spellbook.GetKnownSpellsCount(type, level);
}

int CREImporter::PutIWD2Spellpage(DataStream* stream, const Actor* actor, ieIWD2SpellType type, int level) const
{
	ieDword max;
	ieDword known;

	int knownCount = actor->spellbook.GetKnownSpellsCount(type, level);
	for (int i = 0; i < knownCount; i++) {
		auto knownSpell = actor->spellbook.GetKnownSpell(type, level, i);
		ieDword ID = ResolveSpellName(knownSpell->SpellResRef, level, type);
		stream->WriteDword(ID);
		max = actor->spellbook.CountSpells(knownSpell->SpellResRef, type, 1);
		known = actor->spellbook.CountSpells(knownSpell->SpellResRef, type, 0);
		stream->WriteDword(max);
		stream->WriteDword(known);
		//unknown field (always 0)
		known = 0;
		stream->WriteDword(known);
	}

	max = actor->spellbook.GetMemorizableSpellsCount(type, level, false);
	known = actor->spellbook.GetMemorizableSpellsCount(type, level, true);
	known = std::min(known, max); // looks like we're double counting the stat bonus
	if (type == IE_IWD2_SPELL_DOMAIN) { // these don't get stored
		max = 0;
		known = 0;
	} else if (type != IE_IWD2_SPELL_SORCERER && type != IE_IWD2_SPELL_BARD && type != IE_IWD2_SPELL_SHAPE) {
		// the whole field has to do with sorcerer-style books
		known = 0;
	}
	stream->WriteDword(max);
	stream->WriteDword(known);
	return 0;
}

/* this function expects GetStoredFileSize to be called before */
int CREImporter::PutActor(DataStream* stream, const Actor* actor, bool chr)
{
	int ret;

	if (!stream || !actor) {
		return -1;
	}

	IsCharacter = chr;
	if (chr) {
		WriteChrHeader(stream, actor);
	}
	assert(TotSCEFF == 0 || TotSCEFF == 1);

	CREOffset = static_cast<ieDword>(stream->GetPos()); // for asserts

	ret = PutHeader(stream, actor);
	if (ret) {
		return ret;
	}
	//here comes the fuzzy part
	ieDword Inventory_Size;

	switch (version) {
		case CREVersion::GemRB:
			//don't add fist
			Inventory_Size = (ieDword) actor->inventory.GetSlotCount() - 1;
			ret = PutActorGemRB(stream, actor, Inventory_Size);
			break;
		case CREVersion::V1_2:
			Inventory_Size = 46;
			ret = PutActorPST(stream, actor);
			break;
		case CREVersion::V1_1:
		case CREVersion::V1_0: // bg1/bg2
			Inventory_Size = 38;
			ret = PutActorBG(stream, actor);
			break;
		case CREVersion::V2_2:
			Inventory_Size = 50;
			ret = PutActorIWD2(stream, actor);
			break;
		case CREVersion::V9_0:
			Inventory_Size = 38;
			ret = PutActorIWD1(stream, actor);
			break;
		default:
			return -1;
	}
	if (ret) {
		return ret;
	}

	//writing offsets and counts
	if (actor->creVersion == CREVersion::V2_2) {
		ieDword tmpDword = 0;
		//class spells
		for (int type = IE_IWD2_SPELL_BARD; type < IE_IWD2_SPELL_DOMAIN; type++)
			for (int level = 0; level < 9; level++) {
				tmpDword = GetIWD2SpellpageSize(actor, (ieIWD2SpellType) type, level);
				stream->WriteDword(KnownSpellsOffset);
				KnownSpellsOffset += tmpDword * 16 + 8;
			}
		for (int type = IE_IWD2_SPELL_BARD; type < IE_IWD2_SPELL_DOMAIN; type++)
			for (int level = 0; level < 9; level++) {
				tmpDword = GetIWD2SpellpageSize(actor, (ieIWD2SpellType) type, level);
				stream->WriteDword(tmpDword);
			}
		//domain spells
		for (int level = 0; level < 9; level++) {
			tmpDword = GetIWD2SpellpageSize(actor, IE_IWD2_SPELL_DOMAIN, level);
			stream->WriteDword(KnownSpellsOffset);
			KnownSpellsOffset += tmpDword * 16 + 8;
		}
		for (int level = 0; level < 9; level++) {
			tmpDword = GetIWD2SpellpageSize(actor, IE_IWD2_SPELL_DOMAIN, level);
			stream->WriteDword(tmpDword);
		}
		//innates, shapes, songs
		for (int type = IE_IWD2_SPELL_INNATE; type < NUM_IWD2_SPELLTYPES; type++) {
			tmpDword = GetIWD2SpellpageSize(actor, (ieIWD2SpellType) type, 0);
			stream->WriteDword(KnownSpellsOffset);
			KnownSpellsOffset += tmpDword * 16 + 8;
			stream->WriteDword(tmpDword);
		}
	} else {
		stream->WriteDword(KnownSpellsCount ? KnownSpellsOffset : 0);
		stream->WriteDword(KnownSpellsCount);
		stream->WriteDword(SpellMemorizationCount ? SpellMemorizationOffset : 0);
		stream->WriteDword(SpellMemorizationCount);
		stream->WriteDword(MemorizedSpellsCount ? MemorizedSpellsOffset : 0);
		stream->WriteDword(MemorizedSpellsCount);
	}
	stream->WriteDword(ItemSlotsOffset);
	stream->WriteDword(ItemsCount ? ItemsOffset : 0);
	stream->WriteDword(ItemsCount);
	stream->WriteDword((EffectsCount + VariablesCount) ? EffectsOffset : 0);
	stream->WriteDword(EffectsCount + VariablesCount);
	const ResRef dialog = actor->GetDialog(false);
	static const ResRef noneDialog { "NONE" };
	if (dialog.IsEmpty() && actor->creVersion == CREVersion::V1_0) {
		stream->WriteResRef(noneDialog);
	} else {
		stream->WriteResRef(dialog);
	}

	// spells, spellbook etc
	if (actor->creVersion == CREVersion::V2_2) {
		//writing out spell page headers
		for (int type = IE_IWD2_SPELL_BARD; type < IE_IWD2_SPELL_DOMAIN; type++) {
			for (int level = 0; level < 9; level++) {
				PutIWD2Spellpage(stream, actor, (ieIWD2SpellType) type, level);
			}
		}

		//writing out domain page headers
		for (int level = 0; level < 9; level++) {
			PutIWD2Spellpage(stream, actor, IE_IWD2_SPELL_DOMAIN, level);
		}

		//innates, shapes, songs
		for (int type = IE_IWD2_SPELL_INNATE; type < NUM_IWD2_SPELLTYPES; type++) {
			PutIWD2Spellpage(stream, actor, (ieIWD2SpellType) type, 0);
		}
	} else {
		assert(stream->GetPos() == CREOffset + KnownSpellsOffset);
		ret = PutKnownSpells(stream, actor);
		if (ret) {
			return ret;
		}
		assert(stream->GetPos() == CREOffset + SpellMemorizationOffset);
		ret = PutSpellPages(stream, actor);
		if (ret) {
			return ret;
		}
		assert(stream->GetPos() == CREOffset + MemorizedSpellsOffset);
		ret = PutMemorizedSpells(stream, actor);
		if (ret) {
			return ret;
		}
	}

	//items and inventory slots
	assert(stream->GetPos() == CREOffset + ItemSlotsOffset);
	ret = PutInventory(stream, actor, Inventory_Size);
	if (ret) {
		return ret;
	}

	assert(stream->GetPos() == CREOffset + EffectsOffset);
	ret = PutEffects(stream, actor);
	if (ret) {
		return ret;
	}
	//effects and variables
	ret = PutVariables(stream, actor);
	if (ret) {
		return ret;
	}

	return 0;
}

#include "plugindef.h"

GEMRB_PLUGIN(0xE507B60, "CRE File Importer")
PLUGIN_CLASS(IE_CRE_CLASS_ID, ImporterPlugin<CREImporter>)
PLUGIN_CLEANUP(ReleaseMemoryCRE)
END_PLUGIN()
