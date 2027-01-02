// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "GAMImporter.h"

#include "globals.h"
#include "ie_stats.h"

#include "GameData.h"
#include "Interface.h"
#include "GUI/GameControl.h"
#include "PluginMgr.h"
#include "TableMgr.h"

#include "Logging/Logging.h"
#include "Scriptable/Actor.h"
#include "Scriptable/PCStatStruct.h"
#include "Scriptable/SoundFolder.h"
#include "Streams/SlicedStream.h"

#include <cassert>

namespace GemRB {

bool GAMImporter::Import(DataStream* stream)
{
	char Signature[8];
	stream->Read(Signature, 8);
	if (strncmp(Signature, "GAMEV0.0", 8) == 0) {
		version = GAMVersion::GemRB;
		PCSize = 0x160;
	} else if (strncmp(Signature, "GAMEV2.0", 8) == 0) {
		//soa (soa part of tob)
		version = GAMVersion::BG2;
		PCSize = 0x160;
	} else if (strncmp(Signature, "GAMEV2.1", 8) == 0) {
		//tob
		version = GAMVersion::TOB;
		PCSize = 0x160;
	} else if (strncmp(Signature, "GAMEV1.0", 8) == 0) {
		//bg1?
		version = GAMVersion::BG;
		PCSize = 0x160;
	} else if (strncmp(Signature, "GAMEV2.2", 8) == 0) {
		//iwd2
		version = GAMVersion::IWD2;
		PCSize = 0x340;
	} else if (strncmp(Signature, "GAMEV1.1", 8) == 0) {
		//iwd, torment, totsc
		if (core->HasFeature(GFFlags::HAS_KAPUTZ)) { //pst
			PCSize = 0x168;
			version = GAMVersion::PST;
			//sound folder name takes up this space,
			//so it is handy to make this check
		} else if (core->HasFeature(GFFlags::SOUNDFOLDERS)) {
			PCSize = 0x180;
			version = GAMVersion::IWD;
		} else {
			PCSize = 0x160;
			version = GAMVersion::BG;
		}
	} else {
		Log(ERROR, "GAMImporter", "This file is not a valid GAM File! Actual signature: {}", Signature);
		return false;
	}

	return true;
}

// Party members that died instantly used to be mistaken for kicked out ones, leaving them
// with the wrong dialog and no default script. That breaks any dialog they interject into,
// so undo it for existing saves.
static void RepairPartyDialog(Actor* actor, ieDword expansion)
{
	if (!core->HasFeature(GFFlags::HAS_DPLAYER)) return;

	AutoTable pdtable = gamedata->LoadTable("pdialog", true);
	if (!pdtable) return;

	const ieVariable& scriptName = actor->GetScriptName();
	if (pdtable->GetRowIndex(scriptName) == TableMgr::npos) return;

	bool tob = expansion == GAME_TOB;
	ResRef postDialog = pdtable->QueryField(scriptName, StringView(tob ? "25POST_DIALOG_FILE" : "POST_DIALOG_FILE"));
	ResRef joinDialog = pdtable->QueryField(scriptName, StringView(tob ? "25JOIN_DIALOG_FILE" : "JOIN_DIALOG_FILE"));
	if (IsStar(postDialog) || IsStar(joinDialog) || actor->GetDialog() != postDialog) return;

	Log(MESSAGE, "GAMImporter", "Restoring the party dialog of {}: {} -> {}", scriptName, postDialog, joinDialog);
	actor->SetDialog(joinDialog);
	if (actor->GetScript(SCR_DEFAULT, true).IsEmpty()) {
		actor->SetScript("DPLAYER2", SCR_DEFAULT, false);
	}
}

std::unique_ptr<Game> GAMImporter::LoadGame(std::unique_ptr<Game> newGame, GAMVersion forceVersion)
{
	// saving in original version requires the original version
	// otherwise it is set to 0 at construction time
	if (core->config.SaveAsOriginal) {
		// HACK: default icewind2.gam is 2.0! handled by script
		if (forceVersion != GAMVersion::GemRB) {
			newGame->version = forceVersion;
		} else {
			newGame->version = version;
		}
	}

	ieDword GameTime;
	str->ReadDword(GameTime);
	newGame->GameTime = GameTime * core->Time.defaultTicksPerSec;

	str->ReadWord(newGame->WhichFormation);
	for (unsigned short& formation : newGame->Formations) {
		str->ReadWord(formation);
	}
	//hack for PST
	if (version == GAMVersion::PST) {
		newGame->Formations[0] = newGame->WhichFormation;
		newGame->WhichFormation = 0;
	}
	str->ReadDword(newGame->PartyGold);
	str->ReadWord(newGame->NPCAreaViewed); // area of selected PC (overrides stored CurrentArea); in ToB this is named 'nPCAreaViewed'
	str->ReadWord(newGame->WeatherBits);
	str->ReadDword(PCOffset);
	str->ReadDword(PCCount);
	// these fields are not really used by any engine, and never saved
	// two dwords: supposedly offset to party inventory and count
	str->Seek(8, GEM_CURRENT_POS);
	str->ReadDword(NPCOffset);
	str->ReadDword(NPCCount);
	str->ReadDword(GlobalOffset);
	str->ReadDword(GlobalCount);
	str->ReadResRef(newGame->WorldMapArea); // WMP icon area
	str->ReadDword(newGame->CurrentLink); //in ToB this is named 'currentLink'
	str->ReadDword(JournalCount);
	str->ReadDword(JournalOffset);

	if (version == GAMVersion::PST) {
		str->ReadDword(MazeOffset);
		str->ReadDword(newGame->Reputation);
		str->ReadResRef(newGame->AnotherArea);
		str->ReadDword(KillVarsOffset);
		str->ReadDword(KillVarsCount);
		str->ReadDword(FamiliarsOffset); //bestiary
		str->ReadResRef(newGame->AnotherArea); //yet another area
		SavedLocOffset = 0;
		SavedLocCount = 0;
		PPLocOffset = 0;
		PPLocCount = 0;
		str->Seek(64, GEM_CURRENT_POS);
	} else {
		MazeOffset = 0;
		str->ReadDword(newGame->Reputation);
		str->ReadResRef(newGame->LastMasterArea);
		newGame->AnotherArea = newGame->LastMasterArea;
		str->ReadDword(newGame->ControlStatus);
		str->ReadDword(newGame->Expansion);
		str->ReadDword(FamiliarsOffset);
		str->ReadDword(SavedLocOffset);
		str->ReadDword(SavedLocCount);

		// iwd2 HoF mode was stored at the bg2 location of SavedLocOffset
		if (version == GAMVersion::IWD2) {
			newGame->HOFMode = SavedLocOffset == 1;
		}

		str->ReadDword(newGame->RealTime);
		str->ReadDword(PPLocOffset);
		str->ReadDword(PPLocCount);
		// EE-only from here on
		if (core->HasFeature(GFFlags::HAS_EE_EFFECTS)) {
			str->ReadDword(newGame->zoomLevel);
			// reset to default if needed
			if (newGame->zoomLevel == 0) newGame->zoomLevel = 100;
			str->ReadResRef(newGame->RandomEncounterArea);
			str->ReadResRef(newGame->CurrentWorldMap);
			str->ReadResRef(newGame->CurrentCampaign);
			str->ReadDword(newGame->FamiliarOwner);
			str->ReadRTrimString(newGame->RandomEncounterEntry, 20); // ran out of space for a proper ieVariable
		}
	}

	if (newGame->CurrentArea.IsEmpty()) {
		// 0 - normal, 1 - tutorial, 2 - extension
		AutoTable tm = gamedata->LoadTable("STARTARE");
		assert(tm);
		ieDword playmode = 0;
		//only bg2 has 9 rows (iwd's have 6 rows - normal+extension)
		if (tm->GetRowCount() == 9) {
			playmode = core->GetDictionary().Get("PlayMode", 0);
			playmode *= 3;
		}

		newGame->CurrentArea = tm->QueryField(playmode, 0);
	}

	//Loading PCs
	auto aM = GetImporter<ActorMgr>(IE_CRE_CLASS_ID);
	for (unsigned int i = 0; i < PCCount; i++) {
		str->Seek(PCOffset + (i * PCSize), GEM_STREAM_START);
		Actor* actor = GetActor(aM, true);
		RepairPartyDialog(actor, newGame->Expansion);
		newGame->JoinParty(actor, actor->Selected ? JP_SELECT : 0);
		// potentially override the current area, now that the pcs are loaded
		if (newGame->version != GAMVersion::PST && static_cast<ieWord>(actor->InParty - 1) == newGame->NPCAreaViewed) {
			newGame->CurrentArea = actor->AreaName;
			newGame->AnotherArea = newGame->CurrentArea;
		}
		// pst will reset CurrentArea after QF_ENTERGAME / GameControl::ChangeMap
		// the whole NPCAreaViewed spiel would be redundant (if IESDP conflict is wrong), since it forces party travel

		if (newGame->version == GAMVersion::PST && actor->GetStat(IE_SPECIFIC) == 2) {
			Scriptable::VOODOO_VISUAL_RANGE = (14 + actor->GetStat(IE_LEVELFIGHTER)) * 2;
		}
	}

	//Loading NPCs
	for (unsigned int i = 0; i < NPCCount; i++) {
		str->Seek(NPCOffset + (i * PCSize), GEM_STREAM_START);
		Actor* actor = GetActor(aM, false);
		newGame->AddNPC(actor);
	}

	// the actors above were read while this Game wasn't installed yet, so their items
	// couldn't have their expiration delays converted to absolute time
	newGame->ResolveItemExpiry();

	// load initial values from var.var, but only for new games,
	// since we need to maintain the order
	if (GlobalCount == 0) {
		core->LoadInitialValues("GLOBAL", newGame->locals);
	}

	//Loading Global Variables
	ieVariable Name;
	str->Seek(GlobalOffset, GEM_STREAM_START);
	for (unsigned int i = 0; i < GlobalCount; i++) {
		ieDword Value;
		str->ReadVariable(Name);
		str->Seek(8, GEM_CURRENT_POS);
		str->ReadDword(Value);
		str->Seek(40, GEM_CURRENT_POS);
		newGame->locals[Name] = Value;
	}
	if (core->HasFeature(GFFlags::HAS_KAPUTZ)) {
		// load initial values from var.var
		if (KillVarsCount == 0) {
			core->LoadInitialValues("KAPUTZ", newGame->kaputz);
		}
		str->Seek(KillVarsOffset, GEM_STREAM_START);
		for (unsigned int i = 0; i < KillVarsCount; i++) {
			ieDword Value;
			str->ReadVariable(Name);
			str->Seek(8, GEM_CURRENT_POS);
			str->ReadDword(Value);
			str->Seek(40, GEM_CURRENT_POS);
			newGame->kaputz[Name] = Value;
		}
	}

	//apparently BG1/IWD2 relies on this, if chapter is unset, it is
	//set to -1, hopefully it won't break anything
	//PST has no chapter variable by default, and would crash on one
	if (!core->HasFeature(GFFlags::NO_NEW_VARIABLES)) {
		newGame->locals.CreateIfNew("CHAPTER", -1);
	}

	//Loading Journal entries
	str->Seek(JournalOffset, GEM_STREAM_START);
	for (unsigned int i = 0; i < JournalCount; i++) {
		auto je = GetJournalEntry();
		newGame->AddJournalEntry(std::move(je));
	}

	if (version == GAMVersion::PST) {
		//loading maze
		if (MazeOffset) {
			//Don't allocate memory in plugins (MSVC chokes on this)
			newGame->AllocateMazeData();
			str->Seek(MazeOffset, GEM_STREAM_START);
			for (unsigned int i = 0; i < MAZE_ENTRY_COUNT; i++) {
				GetMazeEntry(newGame->mazedata + i * MAZE_ENTRY_SIZE);
			}
			GetMazeHeader(newGame->mazedata + MAZE_ENTRY_COUNT * MAZE_ENTRY_SIZE);
		}
		str->Seek(FamiliarsOffset, GEM_STREAM_START);
	} else {
		if (FamiliarsOffset) {
			str->Seek(FamiliarsOffset, GEM_STREAM_START);
			for (unsigned int i = 0; i < 9; i++) {
				ResRef tmp;
				str->ReadResRef(tmp);
				newGame->SetFamiliar(tmp, i);
			}
		} else {
			// guesswork for bgee table (not present in bg2ee)
			AutoTable famTable = gamedata->LoadTable("familiar", true);
			if (famTable) {
				ResRef fam;
				for (unsigned int i = 0; i < 9; i++) {
					fam = famTable->QueryField(i, 0);
					newGame->SetFamiliar(fam, i);
				}
			}
		}
	}
	// Loading known creatures array (beasts)
	if (core->GetBeastsINI()) {
		int beasts_count = BESTIARY_SIZE;
		if (FamiliarsOffset) {
			str->Read(newGame->beasts.data(), beasts_count);
		}
	}

	if (SavedLocCount && SavedLocOffset && (version == GAMVersion::BG2 || version == GAMVersion::TOB)) {
		str->Seek(SavedLocOffset, GEM_STREAM_START);
		for (unsigned int i = 0; i < SavedLocCount; i++) {
			GAMLocationEntry* gle = newGame->GetSavedLocationEntry(i);
			str->ReadResRef(gle->AreaResRef);
			str->ReadPoint(gle->Pos);
		}
	}

	if (PPLocCount && PPLocOffset) {
		str->Seek(PPLocOffset, GEM_STREAM_START);
		for (unsigned int i = 0; i < PPLocCount; i++) {
			GAMLocationEntry* gle = newGame->GetPlaneLocationEntry(i);
			str->ReadResRef(gle->AreaResRef);
			str->ReadPoint(gle->Pos);
		}
	}
	return newGame;
}

static void SanityCheck(ieWord a, ieWord& b, const char* message)
{
	if (a == 0xffff) {
		b = 0xffff;
		return;
	}
	if (b == 0xffff) {
		Log(ERROR, "GAMImporter", "Invalid Slot Enabler caught: {}!", message);
		b = 0;
	}
}

struct PCStruct {
	ieWord Selected;
	ieWord PartyOrder;
	ieDword OffsetToCRE;
	ieDword CRESize;
	ResRef CREResRef;
	ieDword Orientation;
	ResRef Area;
	Point Pos;
	Point ViewPos;
	Modal ModalState;
	ieVariable Name;
	ieDword TalkCount;
};

Actor* GAMImporter::GetActor(const std::shared_ptr<ActorMgr>& aM, bool is_in_party)
{
	PCStruct pcInfo {};

	str->ReadWord(pcInfo.Selected);
	str->ReadWord(pcInfo.PartyOrder);
	str->ReadDword(pcInfo.OffsetToCRE);
	str->ReadDword(pcInfo.CRESize);
	str->ReadResRef(pcInfo.CREResRef);
	str->ReadDword(pcInfo.Orientation);
	str->ReadResRef(pcInfo.Area);
	str->ReadPoint(pcInfo.Pos);
	str->ReadPoint(pcInfo.ViewPos);
	str->ReadEnum<Modal>(pcInfo.ModalState); //see Modal.ids

	PCStatsStruct ps;
	str->ReadScalar<ieWordSigned>(ps.Happiness);

	for (ieDword& interact : ps.Interact) {
		str->ReadDword(interact); //interact counters
	}

	bool extended = version == GAMVersion::GemRB || version == GAMVersion::IWD2;
	if (extended) {
		for (unsigned int i = 0; i < 4; i++) {
			str->ReadWord(ps.QuickWeaponSlots[i]);
			str->ReadWord(ps.QuickWeaponSlots[i + 4]);
		}
		for (unsigned int i = 0; i < 4; i++) {
			str->ReadWord(ps.QuickWeaponHeaders[i]);
			SanityCheck(ps.QuickWeaponSlots[i], ps.QuickWeaponHeaders[i], "weapon");
			str->ReadWord(ps.QuickWeaponHeaders[i + 4]);
			SanityCheck(ps.QuickWeaponSlots[i + 4], ps.QuickWeaponHeaders[i + 4], "weapon");
		}
		for (auto& spell : ps.QuickSpells) {
			str->ReadResRef(spell);
		}
		str->Read(&ps.QuickSpellBookType, MAX_QSLOTS); //9 bytes

		str->Seek(1, GEM_CURRENT_POS); //skipping a padding byte
		for (unsigned int i = 0; i < 3; i++) {
			str->ReadWord(ps.QuickItemSlots[i]);
		}
		for (unsigned int i = 0; i < 3; i++) {
			str->ReadWord(ps.QuickItemHeaders[i]);
			SanityCheck(ps.QuickItemSlots[i], ps.QuickItemHeaders[i], "item");
		}
		ps.QuickItemHeaders[3] = 0xffff;
		ps.QuickItemHeaders[4] = 0xffff;
		if (version == GAMVersion::IWD2) {
			//quick innates
			//we spare some memory and time by storing them in the same place
			//this may be slightly buggy because IWD2 doesn't clear the
			//fields, but QuickSpellBookType is set correctly
			ResRef tmp;
			for (unsigned int i = 0; i < MAX_QSLOTS; i++) {
				str->ReadResRef(tmp);
				if (!tmp.IsEmpty() && ps.QuickSpells[i].IsEmpty()) {
					ps.QuickSpells[i] = tmp;
					//innates
					ps.QuickSpellBookType[i] = 0xff;
				}
			}
			// quick/bard songs
			for (unsigned int i = 0; i < MAX_QSLOTS; i++) {
				str->ReadResRef(tmp);
				if (!tmp.IsEmpty() && ps.QuickSpells[i].IsEmpty()) {
					ps.QuickSpells[i] = tmp;
					//bardsongs
					ps.QuickSpellBookType[i] = 0xfe;
				}
			}
		}
		//QuickSlots are customisable in iwd2 and GemRB
		//thus we adopt the iwd2 style actor info
		//the first 3 slots are hardcoded anyway
		// in iwd2 0 is guard, bg2 talk
		// in iwd1 and bg1 0 is guard, 1 talk, everything shifted one further
		ps.QSlots[0] = ACT_DEFEND;
		ps.QSlots[1] = ACT_WEAPON1;
		ps.QSlots[2] = ACT_WEAPON2;
		for (unsigned int i = 0; i < MAX_QSLOTS; i++) {
			ieDword tmp;
			str->ReadDword(tmp);
			ps.QSlots[i + 3] = static_cast<ieByte>(tmp);
		}
	} else {
		for (unsigned int i = 0; i < 4; i++) {
			str->ReadWord(ps.QuickWeaponSlots[i]);
		}
		for (unsigned int i = 0; i < 4; i++) {
			str->ReadWord(ps.QuickWeaponHeaders[i]);
			SanityCheck(ps.QuickWeaponSlots[i], ps.QuickWeaponHeaders[i], "weapon");
		}
		for (unsigned int i = 0; i < 3; i++) {
			str->ReadResRef(ps.QuickSpells[i]);
		}
		if (version == GAMVersion::PST) { //Torment
			for (unsigned short& slot : ps.QuickItemSlots) {
				str->ReadWord(slot);
			}
			for (unsigned int i = 0; i < 5; i++) {
				str->ReadWord(ps.QuickItemHeaders[i]);
				SanityCheck(ps.QuickItemSlots[i], ps.QuickItemHeaders[i], "item");
			}
			//str->Seek( 10, GEM_CURRENT_POS ); //enabler fields
		} else {
			for (unsigned int i = 0; i < 3; i++) {
				str->ReadWord(ps.QuickItemSlots[i]);
			}
			for (unsigned int i = 0; i < 3; i++) {
				str->ReadWord(ps.QuickItemHeaders[i]);
				SanityCheck(ps.QuickItemSlots[i], ps.QuickItemHeaders[i], "item");
			}
			//str->Seek( 6, GEM_CURRENT_POS ); //enabler fields
		}
		ps.QSlots[0] = 0xff; //(invalid, will be regenerated)
	}
	str->ReadVariable(pcInfo.Name);
	str->ReadDword(pcInfo.TalkCount);

	size_t pos = str->GetPos();

	Actor* actor = nullptr;
	int slot = is_in_party ? (pcInfo.PartyOrder + 1) : 0;

	if (pcInfo.OffsetToCRE) {
		DataStream* ms = SliceStream(str, pcInfo.OffsetToCRE, pcInfo.CRESize);
		if (ms) {
			aM->Open(ms);
			actor = aM->GetActor(slot);
		}

		//torment has them as 0 or -1
		if (pcInfo.Name[0] != 0) {
			actor->SetName(StringFromTLK(pcInfo.Name), 0);
		}
		actor->TalkCount = pcInfo.TalkCount;
	} else {
		DataStream* ds = gamedata->GetResourceStream(pcInfo.CREResRef, IE_CRE_CLASS_ID);
		//another plugin cannot free memory stream from this plugin
		//so auto free is a no-no
		if (ds) {
			aM->Open(ds);
			actor = aM->GetActor(pcInfo.PartyOrder);
		}
	}
	if (!actor) {
		return actor;
	}

	str->Seek(pos, GEM_STREAM_START);

	GetPCStats(ps, extended);

	actor->ReinitQuickSlots();
	actor->Destination = pcInfo.Pos;
	actor->SetPos(pcInfo.Pos);
	actor->AreaName = pcInfo.Area;
	actor->SetOrientation(ClampToOrientation(pcInfo.Orientation), false);
	actor->TalkCount = pcInfo.TalkCount;
	actor->ignoredFields.viewPos = pcInfo.ViewPos;
	actor->ignoredFields.CREResRef = pcInfo.CREResRef;
	actor->Modal.State = pcInfo.ModalState;
	actor->SetModalSpell(actor->Modal.State, {});

	actor->PCStats = std::make_unique<PCStatsStruct>(std::move(ps));
	actor->SetPersistent(slot);
	actor->Selected = pcInfo.Selected;

	return actor;
}

void GAMImporter::GetPCStats(PCStatsStruct& ps, bool extended)
{
	str->ReadStrRef(ps.BestKilledName);
	str->ReadDword(ps.BestKilledXP);
	str->ReadDword(ps.AwayTime);
	str->ReadDword(ps.JoinDate);
	str->ReadDword(ps.unknown10);
	str->ReadDword(ps.KillsChapterXP);
	str->ReadDword(ps.KillsChapterCount);
	str->ReadDword(ps.KillsTotalXP);
	str->ReadDword(ps.KillsTotalCount);
	for (int i = 0; i <= 3; i++) {
		str->ReadResRef(ps.FavouriteSpells[i].first);
	}
	for (int i = 0; i <= 3; i++)
		str->ReadWord(ps.FavouriteSpells[i].second);

	for (int i = 0; i <= 3; i++) {
		str->ReadResRef(ps.FavouriteWeapons[i].first);
	}
	for (int i = 0; i <= 3; i++)
		str->ReadWord(ps.FavouriteWeapons[i].second);

	str->ReadResRef(ps.SoundSet);

	if (core->HasFeature(GFFlags::SOUNDFOLDERS)) {
		ieVariable soundFolder;
		str->ReadVariable(soundFolder);
		ps.SoundFolder = StringFromTLK(soundFolder);
		ResolveSoundFolder(ps);
	}

	//iwd2 has some PC only stats that the player can set (this can be done via a guiscript interface)
	if (extended) {
		//3 - expertise
		//4 - power attack
		//5 - arterial strike
		//6 - hamstring
		//7 - rapid shot
		for (unsigned int& extraSetting : ps.ExtraSettings) {
			str->ReadDword(extraSetting);
		}
	}
}

std::unique_ptr<GAMJournalEntry> GAMImporter::GetJournalEntry()
{
	auto j = std::make_unique<GAMJournalEntry>();

	str->ReadStrRef(j->Text);
	str->ReadDword(j->GameTime);
	//this could be wrong, most likely these are 2 words, or a dword
	str->Read(&j->Chapter, 1);
	str->Read(&j->unknown09, 1);
	str->Read(&j->Section, 1);
	str->Read(&j->Group, 1); // this is a GemRB extension

	return j;
}

int GAMImporter::GetStoredFileSize(const Game* game)
{
	int headersize;

	//moved this here, so one can disable killvars in a pst style game
	//or enable them in gemrb
	if (core->HasFeature(GFFlags::HAS_KAPUTZ)) {
		KillVarsCount = static_cast<ieDword>(game->kaputz.size());
	} else {
		KillVarsCount = 0;
	}
	switch (game->version) {
		case GAMVersion::IWD:
			headersize = 0xb4;
			PCSize = 0x180;
			break;
		case GAMVersion::BG:
		case GAMVersion::BG2:
		case GAMVersion::TOB:
		case GAMVersion::GemRB:
			headersize = 0xb4;
			PCSize = 0x160;
			break;
		case GAMVersion::IWD2:
			headersize = 0xb4;
			PCSize = 0x340;
			break;
		case GAMVersion::PST:
			headersize = 0xb8;
			PCSize = 0x168;
			break;
		default:
			return -1;
	}
	PCOffset = headersize;

	auto am = GetImporter<ActorMgr>(IE_CRE_CLASS_ID);
	PCCount = game->GetPartySize(false);
	headersize += PCCount * PCSize;
	for (unsigned int i = 0; i < PCCount; i++) {
		const Actor* ac = game->GetPC(i, false);
		headersize += am->GetStoredFileSize(ac);
	}
	NPCOffset = headersize;

	NPCCount = game->GetNPCCount();
	headersize += NPCCount * PCSize;
	for (unsigned int i = 0; i < NPCCount; i++) {
		const Actor* ac = game->GetNPC(i);
		headersize += am->GetStoredFileSize(ac);
	}

	if (game->version == GAMVersion::PST) {
		MazeOffset = headersize;
		//due to alignment the internal size is not the same as the external size
		headersize += MAZE_DATA_SIZE_HARDCODED;
	} else {
		MazeOffset = 0;
	}

	GlobalOffset = headersize;

	GlobalCount = static_cast<ieDword>(game->locals.size());
	headersize += GlobalCount * 84;

	KillVarsOffset = headersize;
	if (KillVarsCount) {
		headersize += KillVarsCount * 84;
	}

	JournalOffset = headersize;
	JournalCount = game->GetJournalCount();
	headersize += JournalCount * 12;

	if (game->version == GAMVersion::BG) {
		FamiliarsOffset = 0;
	} else {
		FamiliarsOffset = headersize;
		if (core->GetBeastsINI()) {
			headersize += BESTIARY_SIZE;
		}
		if (game->version != GAMVersion::PST) {
			headersize += 9 * 8 + 82 * 4;
		}
	}

	FamiliarsOffset2 = headersize;
	if (game->version == GAMVersion::IWD2) {
		SavedLocOffset = game->HOFMode;
		SavedLocCount = 0;
		// there is an unknown dword at the end of iwd2 savegames (see PutSavedLocations)
		headersize += 4;
	} else if (game->version == GAMVersion::BG2 || game->version == GAMVersion::TOB || game->version == GAMVersion::IWD) {
		SavedLocOffset = headersize;
		SavedLocCount = game->GetSavedLocationCount();
	} else {
		FamiliarsOffset2 = 0;
		SavedLocCount = 0;
	}
	headersize += SavedLocCount * 12;

	PPLocCount = game->GetPlaneLocationCount();
	if (PPLocCount && (game->version == GAMVersion::BG2 || game->version == GAMVersion::TOB)) {
		PPLocOffset = headersize;
	} else {
		PPLocOffset = 0;
	}

	return headersize + PPLocCount * 12;
}

int GAMImporter::PutJournals(DataStream* stream, const Game* game) const
{
	for (unsigned int i = 0; i < JournalCount; i++) {
		const GAMJournalEntry* j = game->GetJournalEntry(i);

		stream->WriteStrRef(j->Text);
		stream->WriteDword(j->GameTime);
		//this could be wrong, most likely these are 2 words, or a dword
		stream->Write(&j->Chapter, 1);
		stream->Write(&j->unknown09, 1);
		stream->Write(&j->Section, 1);
		stream->Write(&j->Group, 1); // this is a GemRB extension
	}

	return 0;
}

//only in ToB (and iwd2)
int GAMImporter::PutSavedLocations(DataStream* stream, Game* game) const
{
	//iwd2 has a single 0 dword here (at the end of the file)
	//it could be a hacked out saved location list (inherited from SoA)
	//if the field is missing, original engine cannot load this saved game
	if (game->version == GAMVersion::IWD2) {
		stream->WriteDword(0);
		return 0;
	}

	for (unsigned int i = 0; i < SavedLocCount; i++) {
		const GAMLocationEntry* j = game->GetSavedLocationEntry(i);

		stream->WriteResRef(j->AreaResRef);
		stream->WritePoint(j->Pos);
	}
	return 0;
}

int GAMImporter::PutPlaneLocations(DataStream* stream, Game* game) const
{
	for (unsigned int i = 0; i < PPLocCount; i++) {
		const GAMLocationEntry* j = game->GetPlaneLocationEntry(i);

		stream->WriteResRef(j->AreaResRef);
		stream->WritePoint(j->Pos);
	}
	return 0;
}

//only in PST
int GAMImporter::PutKillVars(DataStream* stream, const Game* game) const
{
	for (const auto& key : game->kaputz.keys()) {
		//global variables are locals for game, that's why the local/global confusion
		auto entry = *game->kaputz.find(key);
		stream->WriteVariableUC(entry.first);
		stream->WriteFilling(8);
		stream->WriteDword(entry.second);
		//40 bytes of empty crap
		stream->WriteFilling(40);
	}
	return 0;
}

int GAMImporter::PutVariables(DataStream* stream, const Game* game) const
{
	ieVariable tmpname;

	for (const auto& key : game->locals.keys()) {
		//global variables are locals for game, that's why the local/global confusion
		auto entry = *game->locals.find(key);
		tmpname = MakeVariable(entry.first);
		/* This is one anomaly that must have a space injected (PST crashes otherwise). */
		if (tmpname == "dictionary_githzerai_hjacknir") {
			tmpname = "DICTIONARY_GITHZERAI_ HJACKNIR";
		}

		/* PST hates to have some variables lowercased. */
		stream->WriteVariableUC(tmpname);
		stream->WriteFilling(8);
		stream->WriteDword(entry.second);
		//40 bytes of empty crap
		stream->WriteFilling(40);
	}
	return 0;
}

int GAMImporter::PutHeader(DataStream* stream, const Game* game) const
{
	ResRef signature = "GAMEV0.0";
	signature[5] += static_cast<int>(game->version) / 10;
	if (game->version == GAMVersion::PST || game->version == GAMVersion::BG) { //pst/bg1 saved version
		signature[7] += 1;
	} else {
		signature[7] += static_cast<int>(game->version) % 10;
	}
	stream->WriteResRef(signature);

	ieDword gameSeconds = game->GameTime / core->Time.defaultTicksPerSec;
	stream->WriteDword(gameSeconds);
	//pst has a single preset of formations
	if (game->version == GAMVersion::PST) {
		stream->WriteWord(game->Formations[0]);
		stream->WriteFilling(10);
	} else {
		stream->WriteWord(game->WhichFormation);
		for (const unsigned short& formation : game->Formations) {
			stream->WriteWord(formation);
		}
	}
	stream->WriteDword(game->PartyGold);
	stream->WriteWord(game->NPCAreaViewed);
	stream->WriteWord(game->WeatherBits);
	stream->WriteDword(PCOffset);
	stream->WriteDword(PCCount);
	// these two fields are zeroed in any original savegame
	stream->WriteFilling(8);
	stream->WriteDword(NPCOffset);
	stream->WriteDword(NPCCount);
	stream->WriteDword(GlobalOffset);
	stream->WriteDword(GlobalCount);
	stream->WriteResRefUC(game->WorldMapArea);
	stream->WriteDword(game->CurrentLink);
	stream->WriteDword(JournalCount);
	stream->WriteDword(JournalOffset);

	switch (game->version) {
		case GAMVersion::GemRB:
		case GAMVersion::BG:
		case GAMVersion::IWD:
		case GAMVersion::BG2:
		case GAMVersion::TOB:
		case GAMVersion::IWD2:
			stream->WriteDword(game->Reputation);
			stream->WriteResRefUC(game->LastMasterArea);
			stream->WriteDword(game->ControlStatus);
			stream->WriteDword(game->Expansion);
			stream->WriteDword(FamiliarsOffset);
			if (SavedLocCount || game->version == GAMVersion::BG2 || game->version == GAMVersion::TOB) {
				stream->WriteDword(SavedLocOffset);
			} else {
				stream->WriteDword(0);
			}
			stream->WriteDword(SavedLocCount);
			break;
		case GAMVersion::PST:
			stream->WriteDword(MazeOffset);
			stream->WriteDword(game->Reputation);
			stream->WriteResRefUC(game->CurrentArea);
			stream->WriteDword(KillVarsOffset);
			stream->WriteDword(KillVarsCount);
			stream->WriteDword(FamiliarsOffset);
			stream->WriteResRefUC(game->CurrentArea); // again
			break;
	}
	stream->WriteDword(game->RealTime);
	stream->WriteDword(PPLocOffset);
	stream->WriteDword(PPLocCount);

	if (core->HasFeature(GFFlags::HAS_EE_EFFECTS)) {
		auto gc = core->GetGameControl();
		stream->WriteDword(gc->GetScalePercent());
		stream->WriteResRef(game->RandomEncounterArea);
		stream->WriteResRef(game->CurrentWorldMap);
		stream->WriteResRef(game->CurrentCampaign);
		stream->WriteDword(game->FamiliarOwner);
		stream->WriteString(game->RandomEncounterEntry, game->RandomEncounterEntry.Size);
	} else {
		stream->WriteFilling(52); // unused
	}

	//save failed, but it is not our fault, returning now before the asserts kill us
	if (stream->GetPos() == 0) {
		return -1;
	}
	return 0;
}

int GAMImporter::PutActor(DataStream* stream, const Actor* ac, ieDword CRESize, ieDword CREOffset, GAMVersion newVersion) const
{
	if (ac->Selected) {
		stream->WriteWord(1);
	} else {
		stream->WriteWord(0);
	}

	stream->WriteWord(ac->InParty - 1);

	stream->WriteDword(CREOffset);
	stream->WriteDword(CRESize);
	stream->WriteResRef(ac->ignoredFields.CREResRef);
	stream->WriteDword(ac->GetOrientation());
	stream->WriteResRefUC(ac->AreaName);
	stream->WritePoint(ac->Pos);
	if (core->config.UseAsLibrary) {
		stream->WritePoint(ac->ignoredFields.viewPos);
	} else {
		// better for higher resolutions, I guess?
		stream->WriteWord(ac->Pos.x - core->config.Width / 2);
		stream->WriteWord(ac->Pos.y - core->config.Height / 2);
	}
	stream->WriteEnum(ac->Modal.State);
	stream->WriteWord(ac->PCStats->Happiness);
	//interact counters
	for (const unsigned int& interact : ac->PCStats->Interact) {
		stream->WriteDword(interact);
	}

	//quickweapons
	if (newVersion == GAMVersion::IWD2 || newVersion == GAMVersion::GemRB) {
		for (int i = 0; i < 4; i++) {
			stream->WriteWord(ac->PCStats->QuickWeaponSlots[i]);
			stream->WriteWord(ac->PCStats->QuickWeaponSlots[4 + i]);
		}
		for (int i = 0; i < 4; i++) {
			stream->WriteWord(ac->PCStats->QuickWeaponHeaders[i]);
			stream->WriteWord(ac->PCStats->QuickWeaponHeaders[4 + i]);
		}
	} else {
		for (int i = 0; i < 4; i++) {
			stream->WriteWord(ac->PCStats->QuickWeaponSlots[i]);
		}
		for (int i = 0; i < 4; i++) {
			stream->WriteWord(ac->PCStats->QuickWeaponHeaders[i]);
		}
	}

	//quickspells
	if (newVersion == GAMVersion::IWD2 || newVersion == GAMVersion::GemRB) {
		for (int i = 0; i < MAX_QSLOTS; i++) {
			if (ac->PCStats->QuickSpellBookType[i] >= 0xfe) {
				stream->WriteFilling(8);
			} else {
				stream->WriteResRef(ac->PCStats->QuickSpells[i]);
			}
		}

		if (newVersion == GAMVersion::IWD2) {
			//quick spell classes, clear the field for iwd2 if it is
			//a bard song/innate slot (0xfe or 0xff)
			for (ieByte qbyte : ac->PCStats->QuickSpellBookType) {
				if (qbyte >= 0xfe) {
					stream->WriteScalar<ieByte>(0);
				} else {
					stream->WriteScalar(qbyte);
				}
			}
			stream->WriteScalar<ieByte>(0); // null terminator
		} else {
			stream->WriteFilling(10);
		}
	} else {
		for (int i = 0; i < 3; i++) {
			stream->WriteResRef(ac->PCStats->QuickSpells[i]);
		}
	}

	//quick items
	switch (newVersion) {
		case GAMVersion::PST:
		case GAMVersion::GemRB:
			for (const unsigned short& quickItemSlot : ac->PCStats->QuickItemSlots) {
				stream->WriteWord(quickItemSlot);
			}
			for (const unsigned short& quickItemHeader : ac->PCStats->QuickItemHeaders) {
				stream->WriteWord(quickItemHeader);
			}
			break;
		default:
			for (int i = 0; i < 3; i++) {
				stream->WriteWord(ac->PCStats->QuickItemSlots[i]);
			}
			for (int i = 0; i < 3; i++) {
				stream->WriteWord(ac->PCStats->QuickItemHeaders[i]);
			}
			break;
	}

	//innates, bard songs and quick slots are saved only in iwd2
	if (newVersion == GAMVersion::IWD2 || newVersion == GAMVersion::GemRB) {
		for (int i = 0; i < MAX_QSLOTS; i++) {
			if (ac->PCStats->QuickSpellBookType[i] == 0xff) {
				stream->WriteResRef(ac->PCStats->QuickSpells[i]);
			} else {
				stream->WriteFilling(8);
			}
		}
		for (int i = 0; i < MAX_QSLOTS; i++) {
			if (ac->PCStats->QuickSpellBookType[i] == 0xfe) {
				stream->WriteResRef(ac->PCStats->QuickSpells[i]);
			} else {
				stream->WriteFilling(8);
			}
		}
		for (int i = 0; i < MAX_QSLOTS; i++) {
			stream->WriteDword(ac->PCStats->QSlots[i + 3]);
		}
	}

	if (ac->LongStrRef == ieStrRef::INVALID) {
		std::string tmpstr = TLKStringFromString(ac->GetLongName());
		stream->WriteVariable(ieVariable(tmpstr));
	} else if (newVersion != GAMVersion::IWD && newVersion != GAMVersion::IWD2) {
		// at least bg1, if not more, only saved it for the protagonist
		stream->WriteFilling(32);
	} else {
		std::string tmpstr = core->GetMBString(ac->LongStrRef, STRING_FLAGS::STRREFOFF);
		stream->WriteVariable(ieVariable(tmpstr));
	}
	stream->WriteDword(ac->TalkCount);
	stream->WriteStrRef(ac->PCStats->BestKilledName);
	stream->WriteDword(ac->PCStats->BestKilledXP);
	stream->WriteDword(ac->PCStats->AwayTime);
	stream->WriteDword(ac->PCStats->JoinDate);
	stream->WriteDword(ac->PCStats->unknown10);
	stream->WriteDword(ac->PCStats->KillsChapterXP);
	stream->WriteDword(ac->PCStats->KillsChapterCount);
	stream->WriteDword(ac->PCStats->KillsTotalXP);
	stream->WriteDword(ac->PCStats->KillsTotalCount);
	for (const auto& favourite : ac->PCStats->FavouriteSpells) {
		stream->WriteResRefUC(favourite.first);
	}
	for (const auto& favourite : ac->PCStats->FavouriteSpells) {
		stream->WriteWord(favourite.second);
	}
	for (const auto& favourite : ac->PCStats->FavouriteWeapons) {
		stream->WriteResRefUC(favourite.first);
	}
	for (const auto& favourite : ac->PCStats->FavouriteWeapons) {
		stream->WriteWord(favourite.second);
	}
	stream->WriteResRefUC(ac->PCStats->SoundSet);
	if (core->HasFeature(GFFlags::SOUNDFOLDERS)) {
		std::string soundFolder = TLKStringFromString(ac->PCStats->SoundFolder);
		soundFolder.resize(ieVariable::Size);
		stream->WriteStringUC(std::move(soundFolder), ieVariable::Size);
	}
	if (newVersion == GAMVersion::IWD2 || newVersion == GAMVersion::GemRB) {
		//I don't know how many fields are actually used in IWD2 saved game
		//but we got at least 8 (and only 5 of those are actually used)
		for (const unsigned int& extraSetting : ac->PCStats->ExtraSettings) {
			stream->WriteDword(extraSetting);
		}
		stream->WriteFilling(130);
	}

	return 0;
}

int GAMImporter::PutPCs(DataStream* stream, const Game* game) const
{
	auto am = GetImporter<ActorMgr>(IE_CRE_CLASS_ID);
	ieDword CREOffset = PCOffset + PCCount * PCSize;

	for (unsigned int i = 0; i < PCCount; i++) {
		assert(stream->GetPos() == PCOffset + i * PCSize);
		const Actor* ac = game->GetPC(i, false);
		ieDword CRESize = am->GetStoredFileSize(ac);
		PutActor(stream, ac, CRESize, CREOffset, game->version);
		CREOffset += CRESize;
	}

	CREOffset = PCOffset + PCCount * PCSize; // just for the asserts..
	assert(stream->GetPos() == CREOffset);

	for (unsigned int i = 0; i < PCCount; i++) {
		assert(stream->GetPos() == CREOffset);
		const Actor* ac = game->GetPC(i, false);
		//reconstructing offsets again
		CREOffset += am->GetStoredFileSize(ac);
		am->PutActor(stream, ac);
	}
	assert(stream->GetPos() == CREOffset);
	return 0;
}

int GAMImporter::PutNPCs(DataStream* stream, const Game* game) const
{
	if (core->HasFeature(GFFlags::RULES_3ED) && core->config.SaveAsOriginal) {
		return 0; // the original iwd2 can't cope with this section in saves
	}

	auto am = GetImporter<ActorMgr>(IE_CRE_CLASS_ID);
	ieDword CREOffset = NPCOffset + NPCCount * PCSize;

	for (unsigned int i = 0; i < NPCCount; i++) {
		assert(stream->GetPos() == NPCOffset + i * PCSize);
		const Actor* ac = game->GetNPC(i);
		ieDword CRESize = am->GetStoredFileSize(ac);
		PutActor(stream, ac, CRESize, CREOffset, game->version);
		CREOffset += CRESize;
	}
	CREOffset = NPCOffset + NPCCount * PCSize; // just for the asserts..
	assert(stream->GetPos() == CREOffset);

	for (unsigned int i = 0; i < NPCCount; i++) {
		assert(stream->GetPos() == CREOffset);
		const Actor* ac = game->GetNPC(i);
		//reconstructing offsets again
		CREOffset += am->GetStoredFileSize(ac);
		am->PutActor(stream, ac);
	}
	assert(stream->GetPos() == CREOffset);
	return 0;
}

void GAMImporter::GetMazeHeader(void* memory) const
{
	maze_header* m = (maze_header*) memory;
	str->ReadDword(m->maze_sizex);
	str->ReadDword(m->maze_sizey);
	str->ReadDword(m->pos1x);
	str->ReadDword(m->pos1y);
	str->ReadDword(m->pos2x);
	str->ReadDword(m->pos2y);
	str->ReadDword(m->pos3x);
	str->ReadDword(m->pos3y);
	str->ReadDword(m->pos4x);
	str->ReadDword(m->pos4y);
	str->ReadDword(m->trapcount);
	str->ReadDword(m->initialized);
	str->ReadDword(m->unknown2c);
	str->ReadDword(m->unknown30);
}

void GAMImporter::GetMazeEntry(void* memory) const
{
	maze_entry* h = (maze_entry*) memory;

	str->ReadDword(h->me_override);
	str->ReadDword(h->valid);
	str->ReadDword(h->accessible);
	str->ReadDword(h->trapped);
	str->ReadDword(h->traptype);
	str->ReadWord(h->walls);
	str->ReadDword(h->visited);
}

void GAMImporter::PutMazeHeader(DataStream* stream, void* memory) const
{
	const maze_header* m = (maze_header*) memory;
	stream->WriteDword(m->maze_sizex);
	stream->WriteDword(m->maze_sizey);
	stream->WriteDword(m->pos1x);
	stream->WriteDword(m->pos1y);
	stream->WriteDword(m->pos2x);
	stream->WriteDword(m->pos2y);
	stream->WriteDword(m->pos3x);
	stream->WriteDword(m->pos3y);
	stream->WriteDword(m->pos4x);
	stream->WriteDword(m->pos4y);
	stream->WriteDword(m->trapcount);
	stream->WriteDword(m->initialized);
	stream->WriteDword(m->unknown2c);
	stream->WriteDword(m->unknown30);
}

void GAMImporter::PutMazeEntry(DataStream* stream, void* memory) const
{
	const maze_entry* h = (maze_entry*) memory;
	stream->WriteDword(h->me_override);
	stream->WriteDword(h->valid);
	stream->WriteDword(h->accessible);
	stream->WriteDword(h->trapped);
	stream->WriteDword(h->traptype);
	stream->WriteWord(h->walls);
	stream->WriteDword(h->visited);
}

int GAMImporter::PutMaze(DataStream* stream, const Game* game) const
{
	if (game->mazedata) {
		for (int i = 0; i < MAZE_ENTRY_COUNT; i++) {
			PutMazeEntry(stream, game->mazedata + i * MAZE_ENTRY_SIZE);
		}
		PutMazeHeader(stream, game->mazedata + MAZE_ENTRY_COUNT * MAZE_ENTRY_SIZE);
	} else {
		stream->WriteFilling(MAZE_DATA_SIZE_HARDCODED);
	}

	return 0;
}

int GAMImporter::PutFamiliars(DataStream* stream, const Game* game) const
{
	int len = 0;
	if (core->GetBeastsINI()) {
		len = BESTIARY_SIZE;
		if (game->version == GAMVersion::PST) {
			//only GemRB version can have all features, return when it is PST
			//gemrb version will have the beasts after the familiars
			stream->Write(game->beasts.data(), len);
			return 0;
		}
	}

	for (unsigned int i = 0; i < 9; i++) {
		stream->WriteResRef(game->GetFamiliar(i));
	}
	stream->WriteDword(FamiliarsOffset2);
	if (len) {
		stream->Write(game->beasts.data(), len);
	}
	constexpr int FAMILIAR_FILL_SIZE = 324;
	stream->WriteFilling(FAMILIAR_FILL_SIZE - len);
	return 0;
}

int GAMImporter::PutGame(DataStream* stream, Game* game) const
{
	int ret;

	if (!stream || !game) {
		return -1;
	}

	ret = PutHeader(stream, game);
	if (ret) {
		return ret;
	}

	ret = PutPCs(stream, game);
	if (ret) {
		return ret;
	}

	ret = PutNPCs(stream, game);
	if (ret) {
		return ret;
	}

	if (game->version == GAMVersion::PST) {
		ret = PutMaze(stream, game);
		if (ret) {
			return ret;
		}
	}

	ret = PutVariables(stream, game);
	if (ret) {
		return ret;
	}

	if (core->HasFeature(GFFlags::HAS_KAPUTZ)) {
		ret = PutKillVars(stream, game);
		if (ret) {
			return ret;
		}
	}

	ret = PutJournals(stream, game);
	if (ret) {
		return ret;
	}

	if (FamiliarsOffset) {
		ret = PutFamiliars(stream, game);
		if (ret) {
			return ret;
		}
	}
	if (SavedLocOffset || game->version == GAMVersion::IWD2) {
		ret = PutSavedLocations(stream, game);
		if (ret) {
			return ret;
		}
	}
	if (PPLocOffset) {
		ret = PutPlaneLocations(stream, game);
		if (ret) {
			return ret;
		}
	}

	return 0;
}

} // namespace GemRB

#include "plugindef.h"

GEMRB_PLUGIN(0xD7F7040, "GAM File Importer")
PLUGIN_CLASS(IE_GAM_CLASS_ID, ImporterPlugin<GAMImporter>)
END_PLUGIN()
