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

static std::vector<std::string> GetStrings(const char* string, unsigned int& count);

Holder<Condition> DLGImporter::GetCondition(const char* string) const
{
	unsigned int count;
	auto lines = GetStrings(string, count);
	Condition condition;
	Holder<Object> nextTriggerObject;
	for (size_t i = 0; i < count; ++i) {
		Holder<Trigger> trigger = GenerateTrigger(lines[i]);
		if (!trigger) {
			Log(WARNING, "DLGImporter", "Can't compile trigger: {}", lines[i]);
			// a pending NextTriggerObject belonged to the dropped trigger
			nextTriggerObject = nullptr;
		} else {
			condition.AddTrigger(std::move(trigger), nextTriggerObject);
		}
	}
	if (nextTriggerObject) {
		Log(WARNING, "DLGImporter", "Condition ends with NextTriggerObject, ignoring it.");
	}
	return MakeHolder<Condition>(std::move(condition));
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
	auto condition = GetCondition(string);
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
	auto condition = GetCondition(string);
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
	unsigned int count;
	auto lines = GetStrings(string, count);
	std::vector<Holder<Action>> actions;
	for (size_t i = 0; i < count; ++i) {
		auto action = GenerateAction(lines[i]);
		if (!action) {
			Log(WARNING, "DLGImporter", "Can't compile action: {}", lines[i]);
		} else {
			actions.push_back(std::move(action));
		}
	}
	free(string);
	return actions;
}

static int GetActionLength(const char* string)
{
	int i;
	int level = 0;
	bool quotes = true;
	const char* poi = string;

	for (i = 0; *poi; i++) {
		switch (*poi++) {
			case '"':
				quotes = !quotes;
				break;
			case '(':
				if (quotes) {
					level++;
				}
				break;
			case ')':
				if (quotes && level) {
					level--;
					if (level == 0) {
						return i + 1;
					}
				}
				break;
			case '\r':
			case '\n':
				// force reset on newline if quotes are open
				if (!quotes) return i;
				break;
			default:
				break;
		}
	}
	return i;
}

#define MyIsSpace(c) (((c) == ' ') || ((c) == '\n') || ((c) == '\r'))

/* this function will break up faulty script strings that lack the CRLF
   between commands, common in PST dialog */
/* misc test cases (just examples, there are more):
     pst's FORGE.DLG (trigger split across two lines),
     bg2's SAHIMP02.DLG (missing quotemark in string),
     bg2's QUAYLE.DLG (missing closing bracket) */
static std::vector<std::string> GetStrings(const char* string, unsigned int& count)
{
	int level = 0;
	bool quotes = true;
	bool ignore = false;
	const char* poi = string;

	count = 0;
	while (*poi) {
		switch (*poi++) {
			case '/':
				if (*poi == '/') {
					poi++;
					ignore = true;
				}
				break;
			case '"':
				quotes = !quotes;
				break;
			case '(':
				if (quotes) {
					level++;
				}
				break;
			case ')':
				if (quotes && level) {
					level--;
					if (level == 0) {
						if (!ignore) {
							count++;
						}
						ignore = false;
					}
				}
				break;
			case '\r':
			case '\n':
				// force reset on newline if quotes are open, or we had a comment
				if (!quotes || ignore) {
					level = 0;
					quotes = true;
					ignore = false;
					count++;
				}
				break;
			default:
				break;
		}
	}
	if (!count) {
		return {};
	}

	std::vector<std::string> strings;
	strings.resize(count);
	if (strings.empty()) {
		count = 0;
		return strings;
	}
	poi = string;
	for (int i = 0; i < (int) count; i++) {
		while (MyIsSpace(*poi))
			poi++;
		// pst/dmebbeth.dlg: CheckStatGT (Protagonist, 13., INT)
		if (*poi == '.' && *(poi + 1) == ',') {
			poi++;
		}
		// pst/d300mer8.dlg: TransformPartyItem("Tankard", "TankardF",1,0,0);\r\nSetGlobal("Mebbeth_Quest","GLOBAL",10)
		if (!strncmp(poi, ";\r\nSetGlobal", 12)) {
			poi++;
		}
		int len = GetActionLength(poi);
		if ((*poi == '/') && (*(poi + 1) == '/')) {
			poi += len;
			i--;
			continue;
		}
		strings[i].resize(len + 1);
		int j;
		for (j = 0; len; poi++, len--) {
			if (isspace(*poi))
				continue;
			if (*poi == '.' && *(poi + 1) == ',')
				continue;
			strings[i][j++] = *poi;
		}
		strings[i][j] = 0;
	}
	return strings;
}

#include "plugindef.h"

GEMRB_PLUGIN(0x1970D894, "DLG File Importer")
PLUGIN_CLASS(IE_DLG_CLASS_ID, ImporterPlugin<DLGImporter>)
END_PLUGIN()
