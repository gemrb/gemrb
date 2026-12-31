// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DLGImporter.h"

#include "Interface.h"

#include "GameScript/GameScript.h"
#include "Streams/DataStream.h"

using namespace GemRB;

bool DLGImporter::Import(DataStream* str)
{
	char Signature[8];
	str->Read(Signature, 8);
	if (strnicmp(Signature, "DLG V1.0", 8) != 0) {
		Log(ERROR, "DLGImporter", "Not a valid DLG File...");
		Version = 0;
		return false;
	}
	str->ReadDword(StatesCount);
	str->ReadDword(StatesOffset);
	// bg2
	if (StatesOffset == 0x34) {
		Version = 104;
	} else {
		Version = 100;
	}
	str->ReadDword(TransitionsCount);
	str->ReadDword(TransitionsOffset);
	str->ReadDword(StateTriggersOffset);
	str->ReadDword(StateTriggersCount);
	str->ReadDword(TransitionTriggersOffset);
	str->ReadDword(TransitionTriggersCount);
	str->ReadDword(ActionsOffset);
	str->ReadDword(ActionsCount);
	if (Version == 104) {
		str->ReadDword(Flags);
	} else {
		// only bg2 has the Flags field in the disk format
		// some games default to unpaused, while others don't
		// iwd/how relies on this for ar2112 dialog with arundel
		//  after returning from dragon's eye (double dialog break)
		Flags = !core->HasFeature(GFFlags::FORCE_DIALOGPAUSE);
	}
	return true;
}

Holder<Dialog> DLGImporter::GetDialog() const
{
	if (!Version) {
		return nullptr;
	}
	Dialog d;
	d.Flags = Flags;
	d.TopLevelCount = StatesCount;
	d.Order.resize(StatesCount);
	d.initialStates.resize(StatesCount);
	for (unsigned int i = 0; i < StatesCount; i++) {
		Holder<DialogState> ds = GetDialogState(d, i);
		d.initialStates[i] = std::move(ds);
	}
	return MakeHolder<Dialog>(std::move(d));
}

Holder<DialogState> DLGImporter::GetDialogState(Dialog& dlg, unsigned int index) const
{
	DialogState ds;
	//16 = sizeof(State)
	str->Seek(StatesOffset + (index * 16), GEM_STREAM_START);
	ieDword FirstTransitionIndex;
	ieDword TriggerIndex;
	str->ReadStrRef(ds.StrRef);
	str->ReadDword(FirstTransitionIndex);
	str->ReadDword(ds.transitionsCount);
	str->ReadDword(TriggerIndex);
	ds.condition = GetStateTrigger(TriggerIndex);
	ds.transitions = GetTransitions(FirstTransitionIndex, ds.transitionsCount);
	if (TriggerIndex < StatesCount)
		dlg.Order[TriggerIndex] = index;
	return MakeHolder<DialogState>(std::move(ds));
}

std::vector<Holder<DialogTransition>> DLGImporter::GetTransitions(unsigned int firstIndex, unsigned int count) const
{
	std::vector<Holder<DialogTransition>> trans(count);
	for (unsigned int i = 0; i < count; i++) {
		trans[i] = GetTransition(firstIndex + i);
	}
	return trans;
}

Holder<DialogTransition> DLGImporter::GetTransition(unsigned int index) const
{
	if (index >= TransitionsCount) {
		return nullptr;
	}
	//32 = sizeof(Transition)
	str->Seek(TransitionsOffset + (index * 32), GEM_STREAM_START);
	DialogTransition dt;
	str->ReadDword(dt.Flags);
	str->ReadStrRef(dt.textStrRef);
	if (!(dt.Flags & IE_DLG_TR_TEXT)) {
		dt.textStrRef = ieStrRef::INVALID;
	}
	str->ReadStrRef(dt.journalStrRef);
	if (!(dt.Flags & IE_DLG_TR_JOURNAL)) {
		dt.journalStrRef = ieStrRef::INVALID;
	}
	ieDword TriggerIndex;
	ieDword ActionIndex;
	str->ReadDword(TriggerIndex);
	str->ReadDword(ActionIndex);
	str->ReadResRef(dt.Dialog);
	str->ReadDword(dt.stateIndex);
	if (dt.Flags & IE_DLG_TR_TRIGGER) {
		dt.condition = GetTransitionTrigger(TriggerIndex);
	} else {
		dt.condition = nullptr;
	}
	if (dt.Flags & IE_DLG_TR_ACTION) {
		dt.actions = GetAction(ActionIndex);
	}
	return MakeHolder<DialogTransition>(std::move(dt));
}

Holder<Condition> DLGImporter::GetStateTrigger(unsigned int index) const
{
	if ((signed) index == -1) index = 0;
	if (index >= StateTriggersCount) {
		return nullptr;
	}
	//8 = sizeof(VarOffset)
	str->Seek(StateTriggersOffset + (index * 8), GEM_STREAM_START);
	ieDword Offset;
	ieDword Length;
	str->ReadDword(Offset);
	str->ReadDword(Length);
	//a zero length trigger counts as no trigger
	//a // comment counts as true(), so we simply ignore zero
	//length trigger text like it isn't there
	if (!Length) {
		return nullptr;
	}
	str->Seek(Offset, GEM_STREAM_START);
	char* string = (char*) malloc(Length + 1);
	str->Read(string, Length);
	string[Length] = 0;
	auto condition = GenerateCondition(string);
	free(string);
	return condition;
}

Holder<Condition> DLGImporter::GetTransitionTrigger(unsigned int index) const
{
	if (index >= TransitionTriggersCount) {
		return nullptr;
	}
	str->Seek(TransitionTriggersOffset + (index * 8), GEM_STREAM_START);
	ieDword Offset;
	ieDword Length;
	str->ReadDword(Offset);
	str->ReadDword(Length);
	str->Seek(Offset, GEM_STREAM_START);
	char* string = (char*) malloc(Length + 1);
	str->Read(string, Length);
	string[Length] = 0;
	auto condition = GenerateCondition(string);
	free(string);
	return condition;
}

std::vector<Holder<Action>> DLGImporter::GetAction(unsigned int index) const
{
	if (index >= ActionsCount) {
		return {};
	}
	str->Seek(ActionsOffset + (index * 8), GEM_STREAM_START);
	ieDword Offset;
	ieDword Length;
	str->ReadDword(Offset);
	str->ReadDword(Length);
	str->Seek(Offset, GEM_STREAM_START);
	char* string = (char*) malloc(Length + 1);
	str->Read(string, Length);
	string[Length] = 0;
	auto actions = GenerateActions(string);
	free(string);
	return actions;
}

#include "plugindef.h"

GEMRB_PLUGIN(0x1970D894, "DLG File Importer")
PLUGIN_CLASS(IE_DLG_CLASS_ID, ImporterPlugin<DLGImporter>)
END_PLUGIN()
