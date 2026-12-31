// SPDX-FileCopyrightText: 2024 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Parser of plain text scripts as found in dialogs or used internally

#include "globals.h"

#include "GSUtils.h"
#include "GameScript.h"
#include "Interface.h"

#include <cctype>
#include <cstring>

namespace GemRB {


// we need this because some special characters like _ or * are also accepted
inline bool IsMySymbol(const char letter)
{
	if (letter == ']') return false;
	if (letter == '[') return false;
	if (letter == ')') return false;
	if (letter == '(') return false;
	if (letter == '.') return false;
	if (letter == ',') return false;
	return true;
}

// this function returns a value, symbol could be a numeric string or
// a symbol from idsname
static int GetIdsValue(const char*& symbol, const ResRef& idsName)
{
	char* newsymbol;
	int value = strtosigned<int>(symbol, &newsymbol);
	if (symbol != newsymbol) {
		symbol = newsymbol;
		return value;
	}

	int idsFile = core->LoadSymbol(idsName);
	auto valHook = core->GetSymbol(idsFile);
	if (!valHook) {
		Log(ERROR, "GameScript", "Missing IDS file {} for symbol {}!", idsName, symbol);
		return -1;
	}

	std::string symbolName(64, '\0');
	for (int x = 0; IsMySymbol(*symbol) && x < 63; x++) {
		symbolName[x] = *symbol;
		symbol++;
	}
	if (symbolName.substr(0, 6) == "anyone") return 0;
	return valHook->GetValue(symbolName);
}

static int ParseIntParam(const char*& src, const char*& str)
{
	// going to the variable name
	while (*str != '*' && *str != ',' && *str != ')') {
		str++;
	}
	if (*str == '*') { // there may be an IDS table
		str++;
		ResRef idsTabName;
		auto cur = idsTabName.begin();
		const char* end = idsTabName.bufend();
		while (cur != end && *str != ',' && *str != ')') {
			*cur = *str;
			++cur;
			++str;
		}

		if (idsTabName[0]) {
			return GetIdsValue(src, idsTabName);
		}
	}
	// no IDS table
	return strtosigned<int>(src, const_cast<char**>(&src));
}

static void ParseIdsTarget(const char*& src, Holder<Object> object)
{
	for (int i = 0; i < DialogObjectIDSCount; i++) {
		int fieldIndex = DialogObjectIDSOrder[i];
		object->objectFields[fieldIndex] = GetIdsValue(src, DialogObjectIDSTableNames[i]);
		if (*src != '.') {
			break;
		}
		src++;
	}
	src++; // skipping ]
}

// this will skip to the next element in the prototype of an action/trigger
#define SKIP_ARGUMENT() \
	while (*str && (*str != ',') && (*str != ')')) str++

static Holder<Object> ParseObject(const char*& str, const char*& src)
{
	SKIP_ARGUMENT();
	auto object = MakeHolder<Object>();
	switch (*src) {
		case ')':
			// missing parameter
			// (for example, StartDialogueNoSet() in aerie.d)
			Log(WARNING, "GSUtils", "ParseObject expected an object when parsing dialog");
			// replace with Myself
			object->objectFilters[0] = 1;
			break;
		case '"':
			// Scriptable name
			src++;
			uint8_t i;
			for (i = 0; i < static_cast<uint8_t>(sizeof(object->objectName) - 1) && *src && *src != '"'; i++) {
				object->objectName[i] = *src;
				src++;
			}
			object->objectName[i] = 0;
			src++;
			break;
		case '[':
			src++; // skipping [
			ParseIdsTarget(src, object);
			break;
		default: // nested object filters
			int Nesting = 0;

			while (Nesting < MaxObjectNesting) {
				memmove(object->objectFilters + 1, object->objectFilters, (int) sizeof(int) * (MaxObjectNesting - 1));
				object->objectFilters[0] = GetIdsValue(src, "object");
				if (*src != '(') {
					break;
				}
				src++; // skipping (
				if (*src == ')') {
					src++;
					break;
				}
				Nesting++;
			}
			if (*src == '[') {
				ParseIdsTarget(src, object);
			}
			src += Nesting; // skipping )
	}
	return object;
}

// some iwd2 dialogs use # instead of " for delimiting parameters (11phaen, 30gobpon, 11oswald)
// BUT at the same time, some bg2 mod prefixes use it too (eg. Tashia)
inline bool IsParamDelimiter(const char* src)
{
	if (*src == '"') return true;

	if (*src != '#') return false;
	return *(src - 1) == '(' || *(src - 1) == ',' || *(src + 1) == ')';
}

// end of an action parameter: a top-level ',' or ')', or the end of the string
static const char* FindActionParamEnd(const char* src)
{
	int openParenthesisCount = 0;
	for (; *src; src++) {
		if (*src == '(') {
			openParenthesisCount++;
		} else if (*src == ')') {
			if (!openParenthesisCount) break;
			openParenthesisCount--;
		} else if (*src == ',' && !openParenthesisCount) {
			break;
		}
	}
	return src;
}

// this function was lifted from GenerateAction, to make it clearer
Holder<Action> GenerateActionCore(const char* src, const char* str, unsigned short actionID)
{
	auto newAction = Action::MakeAction();
	newAction->actionID = actionID;
	// this flag tells us to merge 2 consecutive strings together to get
	// a variable (context+variablename)
	int mergeStrings = actionflags[newAction->actionID] & AF_MERGESTRINGS;
	int objectCount = (newAction->actionID == 1) ? 0 : 1; // only object 2 and 3 are used by actions, 1 being reserved for ActionOverride
	int stringsCount = 0;
	int intCount = 0;
	if (actionflags[newAction->actionID] & AF_DIRECT) {
		auto tmp = MakeHolder<Object>();
		tmp->objectFields[0] = -1;
		newAction->objects[objectCount++] = std::move(tmp);
	}
	// here is the Action; now we need to evaluate the parameters, if any
	if (*str != ')')
		while (*str) {
			if (*(str + 1) != ':') {
				Log(WARNING, "GSUtils", "parser was sidetracked: {}", str);
			}
			switch (*str) {
				default:
					Log(WARNING, "GSUtils", "Invalid type: {}", str);
					return nullptr;

				case 'p': // Point
					SKIP_ARGUMENT();
					src++; // skip [
					newAction->pointParameter.x = strtosigned<int>(src, const_cast<char**>(&src), 10);
					src++; // skip .
					newAction->pointParameter.y = strtosigned<int>(src, const_cast<char**>(&src), 10);
					src++; // skip ]
					break;

				case 'i': // Integer
					{
						int value = ParseIntParam(src, str);
						if (intCount == 0) {
							newAction->int0Parameter = value;
						} else if (intCount == 1) {
							newAction->int1Parameter = value;
						} else {
							newAction->int2Parameter = value;
						}
						intCount++;
					}
					break;

				case 'a':
					// Action - only ActionOverride takes such a parameter
					{
						SKIP_ARGUMENT();
						const char* actionStart = src;
						src = FindActionParamEnd(src);
						Holder<Action> act = GenerateAction(std::string(actionStart, src));
						if (!act) {
							return nullptr;
						}
						act->objects[0] = std::move(newAction->objects[0]);
						newAction = std::move(act);
					}
					break;

				case 'o': // Object
					if (objectCount == 3) {
						Log(ERROR, "GSUtils", "Invalid object count!");
						return nullptr;
					}
					newAction->objects[objectCount++] = ParseObject(str, src);
					break;

				case 's': // String
					{
						SKIP_ARGUMENT();
						src++;
						int i;
						char* dst;
						if (!stringsCount) {
							dst = newAction->string0Parameter.begin();
						} else {
							dst = newAction->string1Parameter.begin();
						}
						// if there are 3 strings, the first 2 will be merged,
						// the last one will be left alone
						if (*str == ')') {
							mergeStrings = 0;
						}
						// skipping the context part, which
						// is to be readded later
						if (mergeStrings) {
							for (i = 0; i < 6; i++) {
								*dst++ = '*';
							}
						} else {
							i = 0;
						}
						// breaking on ',' in case of a monkey attack
						// fixes bg1:melicamp.dlg, bg1:sharte.dlg, bg2:udvith.dlg
						// NOTE: if strings ever need a ',' inside, this is will need to change
						while (*src != ',' && !IsParamDelimiter(src)) {
							if (*src == 0) {
								return nullptr;
							}
							// sizeof(context+name) = 40
							if (i < 40) {
								*dst++ = (char) tolower(*src);
								i++;
							}
							src++;
						}
						if (*src == '"' || *src == '#') {
							src++;
						}
						*dst = 0;
						// reading the context part
						if (mergeStrings) {
							str++;
							if (*str != 's') {
								Log(ERROR, "GSUtils", "Invalid mergestrings: {}", str);
								return nullptr;
							}
							SKIP_ARGUMENT();
							if (!stringsCount) {
								dst = newAction->string0Parameter.begin();
							} else {
								dst = newAction->string1Parameter.begin();
							}

							// this works only if there are no spaces
							if (*src++ != ',') break;
							if (*src++ != '"') break;

							// reading the context string
							i = 0;
							while (*src != '"') {
								if (*src == 0) {
									return nullptr;
								}
								if (i++ < 6) {
									*dst++ = (char) tolower(*src);
								}
								src++;
							}
							src++; // skipping "
						}
						stringsCount++;
					}
					break;
			}
			str++;
			if (*src == ',' || *src == ')') {
				src++;
			}
		}
	return newAction;
}


Holder<Trigger> GenerateTriggerCore(const char* src, const char* str, int trIndex, int negate)
{
	Holder<Trigger> newTrigger = MakeHolder<Trigger>();
	newTrigger->triggerID = (unsigned short) triggersTable->GetValueIndex(trIndex) & 0x3fff;
	newTrigger->flags = (unsigned short) negate;
	int mergeStrings = triggerflags[newTrigger->triggerID] & TF_MERGESTRINGS;
	int stringsCount = 0;
	int intCount = 0;
	// here is the Trigger; now we need to evaluate the parameters
	if (*str != ')')
		while (*str) {
			if (*(str + 1) != ':') {
				Log(WARNING, "GSUtils", "parser was sidetracked: {}", str);
			}
			switch (*str) {
				default:
					Log(ERROR, "GSUtils", "Invalid type: {}", str);
					return nullptr;

				case 'p': // Point
					SKIP_ARGUMENT();
					src++; // skip [
					newTrigger->pointParameter.x = strtosigned<int>(src, const_cast<char**>(&src), 10);
					src++; // skip .
					newTrigger->pointParameter.y = strtosigned<int>(src, const_cast<char**>(&src), 10);
					src++; // skip ]
					break;

				case 'i': // Integer
					{
						int value = ParseIntParam(src, str);
						if (intCount == 0) {
							newTrigger->int0Parameter = value;
						} else if (intCount == 1) {
							newTrigger->int1Parameter = value;
						} else {
							newTrigger->int2Parameter = value;
						}
						intCount++;
					}
					break;

				case 'o': // Object
					newTrigger->objectParameter = ParseObject(str, src);
					break;

				case 's': // String
					{
						SKIP_ARGUMENT();
						src++;
						int i;
						char* dst;
						if (!stringsCount) {
							dst = newTrigger->string0Parameter.begin();
						} else {
							dst = newTrigger->string1Parameter.begin();
						}
						// skipping the context part, which
						// is to be readded later
						if (mergeStrings) {
							for (i = 0; i < 6; i++) {
								*dst++ = '*';
							}
						} else {
							i = 0;
						}
						// some iwd2 dialogs use # instead of " for delimiting parameters (11phaen)
						// BUT at the same time, some bg2 mod prefixes use it too (eg. Tashia)
						while (!IsParamDelimiter(src)) {
							if (*src == 0) {
								return nullptr;
							}

							// sizeof(context+name) = 40
							if (i < 40) {
								*dst++ = (char) tolower(*src);
								i++;
							}
							src++;
						}
						*dst = 0;
						// reading the context part
						if (mergeStrings) {
							str++;
							if (*str != 's') {
								Log(ERROR, "GSUtils", "Invalid mergestrings 2: {}", str);
								return nullptr;
							}
							SKIP_ARGUMENT();
							if (!stringsCount) {
								dst = newTrigger->string0Parameter.begin();
							} else {
								dst = newTrigger->string1Parameter.begin();
							}

							// this works only if there are no spaces
							if (*src++ != '"') break;
							if (*src++ != ',') break;
							if (*src++ != '"') break;

							// reading the context string
							i = 0;
							while (*src != '"' && (*src != '#' || (*(src - 1) != '(' && *(src - 1) != ','))) {
								if (*src == 0) {
									return nullptr;
								}

								if (i++ < 6) {
									*dst++ = (char) tolower(*src);
								}
								src++;
							}
						}
						src++; // skipping "
						stringsCount++;
					}
					break;
			}
			str++;
			if (*src == ',' || *src == ')') {
				src++;
			}
		}
	return newTrigger;
}

Holder<Trigger> GenerateTrigger(std::string string)
{
	StringToLower(string);
	ScriptDebugLog(DebugMode::TRIGGERS, "Compiling: '{}'", string);

	int negate = 0;
	strpos_t start = 0;
	if (string[start] == '!') {
		++start;
		negate = TF_NEGATE;
	}
	strpos_t paren = string.find_first_of('(', start);
	strpos_t len = paren + 1 - start; // including (
	int i = paren == std::string::npos ? -1 : triggersTable->FindString(StringView(string.c_str() + start, len));
	if (i < 0) {
		Log(ERROR, "GameScript", "Invalid scripting trigger: '{}'", string);
		return nullptr;
	}
	// InitializeIEScript skipped too high ids, but they are still in the table
	if ((triggersTable->GetValueIndex(i) & 0x3fff) >= MAX_TRIGGERS) {
		Log(ERROR, "GameScript", "Unsupported (too high) scripting trigger: '{}'", string);
		return nullptr;
	}
	const char* src = string.c_str() + start + len;
	const char* str = triggersTable->GetStringIndex(i).c_str() + len;
	Holder<Trigger> trigger = GenerateTriggerCore(src, str, i, negate);
	if (!trigger) {
		Log(ERROR, "GameScript", "Malformed scripting trigger: '{}'", string);
		return nullptr;
	}
	if (triggerflags[trigger->triggerID] & TF_HAS_OBJECT && !trigger->objectParameter) trigger->flags |= TF_MISSING_OBJECT;
	return trigger;
}

Holder<Action> GenerateAction(std::string actionString)
{
	Holder<Action> action = nullptr;

	StringToLower(actionString);
	ScriptDebugLog(DebugMode::ACTIONS, "Compiling: '{}'", actionString);

	auto paren = actionString.find_first_of('(');
	if (paren == std::string::npos) {
		Log(ERROR, "GameScript", "Invalid scripting action: '{}'; actions require parentheses after the name", actionString);
		return action;
	}
	auto len = paren + 1; //including (
	const char* src = &actionString[len];
	int i = -1;
	const char* str;
	unsigned short actionID;
	StringView key(actionString.data(), len);
	if (overrideActionsTable) {
		i = overrideActionsTable->FindString(key);
		if (i >= 0) {
			str = overrideActionsTable->GetStringIndex(i).c_str() + len;
			actionID = static_cast<unsigned short>(overrideActionsTable->GetValueIndex(i));
		}
	}
	if (i < 0) {
		i = actionsTable->FindString(key);
		if (i < 0) {
			Log(ERROR, "GameScript", "Invalid scripting action: '{}'", actionString);
			return action;
		}
		str = actionsTable->GetStringIndex(i).c_str() + len;
		actionID = static_cast<unsigned short>(actionsTable->GetValueIndex(i));
	}
	action = GenerateActionCore(src, str, actionID);
	if (!action) {
		Log(ERROR, "GameScript", "Malformed scripting action: '{}'", actionString);
		return nullptr;
	}
	if (actionflags[action->actionID] & AF_HAS_OBJECT && !action->objects[0] && !action->objects[1]) {
		action->flags |= ACF_MISSING_OBJECT;
	}

	return action;
}

Holder<Action> GenerateActionDirect(std::string string, const Scriptable* object)
{
	Holder<Action> action = GenerateAction(std::move(string));
	if (!action) return nullptr;
	Holder<Object> tmp = action->objects[1];
	if (tmp && tmp->objectFields[0] == -1) {
		tmp->objectFields[1] = object->GetGlobalID();
	}
	action->pointParameter.Invalidate();
	return action;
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

// comments run to the end of their line, unless they are in quotes
static std::string RemoveComments(const char* text)
{
	std::string result;
	bool quoted = false;
	for (const char* c = text; *c; c++) {
		if (*c == '\r' || *c == '\n') {
			// a missing quote only affects its line, same as in GetStrings
			quoted = false;
		} else if (*c == '"') {
			quoted = !quoted;
		} else if (!quoted && c[0] == '/' && c[1] == '/') {
			c += strcspn(c, "\r\n");
			if (!*c) break;
		}
		result += *c;
	}
	return result;
}

/* this function will break up faulty script strings that lack the CRLF
   between commands, common in PST dialog */
/* misc test cases (just examples, there are more):
     pst's FORGE.DLG (trigger split across two lines),
     bg2's SAHIMP02.DLG (missing quotemark in string),
     bg2's QUAYLE.DLG (missing closing bracket) */
static std::vector<std::string> GetStrings(const char* text, unsigned int& count)
{
	const std::string script = RemoveComments(text);
	const char* string = script.c_str();
	int level = 0;
	bool quotes = true;
	const char* poi = string;

	count = 0;
	while (*poi) {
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
						count++;
					}
				}
				break;
			case '\r':
			case '\n':
				// force reset on newline if quotes are open
				if (!quotes) {
					level = 0;
					quotes = true;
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

Holder<Condition> GenerateCondition(const char* text)
{
	unsigned int count;
	auto lines = GetStrings(text, count);
	Condition condition;
	Holder<Object> nextTriggerObject;
	for (size_t i = 0; i < count; ++i) {
		Holder<Trigger> trigger = GenerateTrigger(lines[i]);
		if (!trigger) {
			Log(WARNING, "GameScript", "Can't compile trigger: {}", lines[i]);
			// a pending NextTriggerObject belonged to the dropped trigger
			nextTriggerObject = nullptr;
		} else {
			condition.AddTrigger(std::move(trigger), nextTriggerObject);
		}
	}
	if (nextTriggerObject) {
		Log(WARNING, "GameScript", "Condition ends with NextTriggerObject, ignoring it.");
	}
	return MakeHolder<Condition>(std::move(condition));
}

std::vector<Holder<Action>> GenerateActions(const char* text)
{
	unsigned int count;
	auto lines = GetStrings(text, count);
	std::vector<Holder<Action>> actions;
	for (size_t i = 0; i < count; ++i) {
		auto action = GenerateAction(lines[i]);
		if (!action) {
			Log(WARNING, "GameScript", "Can't compile action: {}", lines[i]);
		} else {
			actions.push_back(std::move(action));
		}
	}
	return actions;
}
}
