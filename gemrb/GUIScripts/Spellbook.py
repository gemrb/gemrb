# SPDX-FileCopyrightText: 2011 Contributors to the GemRB project <https://gemrb.org>
#
# SPDX-License-Identifier: GPL-2.0-or-later

# a library of any functions for spell(book) management

import GemRB
import CommonTables
import GameCheck
from GUIDefines import *
from ie_stats import *
from ie_action import ACT_LEFT, ACT_RIGHT
from ie_spells import *
from ie_restype import RES_2DA
from ie_modal import MS_TURNUNDEAD

#################################################################
# this is in the operator module of the standard python lib
def itemgetter(*items):
	if len(items) == 1:
		item = items[0]
		def g(obj):
			return obj[item]
	else:
		def g(obj):
			return tuple(obj[item] for item in items)
	return g

#################################################################
# routines for the actionbar spell access code

def GetUsableMemorizedSpells(actor, BookType):
	memorizedSpells = []
	spellResRefs = []
	spellOrder = {}
	for level in range (20): # Saradas NPC teaches you a level 14 special ...
		spellCount = GemRB.GetMemorizedSpellsCount (actor, BookType, level, False)
		for i in range (spellCount):
			Spell0 = GemRB.GetMemorizedSpell (actor, BookType, level, i)
			resref = Spell0["SpellResRef"].lower()
			# Keep the first slot as the sort position even after that copy is depleted.
			spellOrder.setdefault(resref, len(spellOrder))
			if not Spell0["Flags"]:
				# depleted, so skip
				continue
			if resref in spellResRefs:
				# add another one, so we can get the count more cheaply later
				spellResRefs.append (resref)
				continue
			spellResRefs.append (resref)
			Spell = GemRB.GetSpell(resref)
			if not Spell:
				continue
			Spell['BookType'] = BookType # just another sorting key
			Spell['SpellResRef'] = resref # unify to lowercased key
			Spell['SpellIndex'] = GemRB.GetSpelldataIndex (actor, Spell["SpellResRef"], 1<<BookType) # crucial!
			if Spell['SpellIndex'] == -1:
				GemRB.Log (LOG_ERROR, "GetUsableMemorizedSpells", "Memorized spell not found! " + Spell["SpellResRef"] + " of type " + str(1<<BookType))
				continue
			Spell['SpellIndex'] += 1000 * 1<<BookType
			memorizedSpells.append (Spell)

	if not len(memorizedSpells):
		return []

	# count and remove the duplicates
	memorizedSpells2 = []
	for spell in memorizedSpells:
		resref = spell["SpellResRef"].lower()
		if resref in spellResRefs:
			spell['MemoCount'] = spellResRefs.count(resref)
			while resref in spellResRefs:
				spellResRefs.remove(resref)
			memorizedSpells2.append(spell)

	return sorted(memorizedSpells2, key=lambda spell: spellOrder[spell["SpellResRef"]])

def GetKnownSpells(actor, BookType):
	knownSpells = []
	spellResRefs = []
	for level in range (9):
		spellCount = GemRB.GetKnownSpellsCount (actor, BookType, level)
		for i in range (spellCount):
			Spell0 = GemRB.GetKnownSpell (actor, BookType, level, i)
			if Spell0["SpellResRef"] in spellResRefs:
				continue
			spellResRefs.append (Spell0["SpellResRef"])
			Spell = GemRB.GetSpell(Spell0["SpellResRef"])
			Spell['BookType'] = BookType # just another sorting key
			Spell['MemoCount'] = 0
			Spell['SpellIndex'] = 1000 * 1<<BookType # this gets assigned properly later
			knownSpells.append (Spell)

	return knownSpells

def GetKnownSpellsDescription(actor, BookType):
	""" Gets text to display in the chargen spell listing. """

	info = ""
	spells = GetKnownSpells (actor, BookType)
	# reverse spells order grouped by SpellLevel
	spells.reverse ()
	spells.sort (key = lambda spell: spell['SpellLevel'])
	for spell in spells:
		info += GemRB.GetString (spell['SpellName']) + "\n"
	return info

def GetKnownSpellsLevel(actor, BookType, level):
	knownSpells = []
	spellResRefs = []

	spellCount = GemRB.GetKnownSpellsCount (actor, BookType, level)
	for i in range (spellCount):
		Spell0 = GemRB.GetKnownSpell (actor, BookType, level, i)
		if Spell0["SpellResRef"] in spellResRefs:
			continue
		spellResRefs.append (Spell0["SpellResRef"])
		Spell = GemRB.GetSpell(Spell0["SpellResRef"])
		Spell['BookType'] = BookType # just another sorting key
		knownSpells.append (Spell)

	return knownSpells

def index (list, value):
	for i in range(len(list)):
		if list[i]==value:
			return i
	return -1

def GetMemorizedSpells(actor, BookType, level):
	memoSpells = []
	spellResRefs = []

	spellCount = GemRB.GetMemorizedSpellsCount (actor, BookType, level, False)
	for i in range (spellCount):
		Spell0 = GemRB.GetMemorizedSpell (actor, BookType, level, i)
		pos = index(spellResRefs,Spell0["SpellResRef"])
		if pos!=-1:
			memoSpells[pos]['KnownCount']+=1
			memoSpells[pos]['MemoCount']+=Spell0["Flags"]
			continue

		spellResRefs.append (Spell0["SpellResRef"])
		Spell = GemRB.GetSpell(Spell0["SpellResRef"])
		Spell['KnownCount'] = 1
		Spell['MemoCount'] = Spell0["Flags"]
		Spell['SpellIndex'] = i
		memoSpells.append (Spell)

	return memoSpells

# direct access to the spellinfo struct
def HasSpellinfoSpell(pc, resRef):
	spellResRefs = GemRB.GetSpelldata (pc)
	return resRef.upper() in spellResRefs

# SpellIndex is the index of the spell in the struct, but we add a thousandfold of the spell type for later use in SpellPressed
def GetSpellinfoSpells(actor, BookType):
	memorizedSpells = []
	spellResRefs = GemRB.GetSpelldata (actor)
	i = 0
	for resref in spellResRefs:
		Spell = GemRB.GetSpell(resref)
		Spell['BookType'] = BookType # just another sorting key
		Spell['SpellIndex'] = i + 1000 * 255 # spoofing the type, so any table would work
		Spell['MemoCount'] = 1
		memorizedSpells.append (Spell)
		i += 1

	return memorizedSpells

def SortUsableSpells(memorizedSpells):
	# sort it by using the spldisp.2da table
	layout = CommonTables.SpellDisplay.GetValue ("USE_ROW", "ROWS")
	layout = CommonTables.SpellDisplay.GetRowName (layout)
	order = CommonTables.SpellDisplay.GetValue ("DESCENDING", "ROWS")
	key1 = CommonTables.SpellDisplay.GetValue (layout, "KEY1")
	key2 = CommonTables.SpellDisplay.GetValue (layout, "KEY2")
	key3 = CommonTables.SpellDisplay.GetValue (layout, "KEY3")
	if key1:
		if key3 and key2:
			memorizedSpells = sorted(memorizedSpells, key=itemgetter(key1, key2, key3), reverse=order)
		elif key2:
			memorizedSpells = sorted(memorizedSpells, key=itemgetter(key1, key2), reverse=order)
		else:
			memorizedSpells = sorted(memorizedSpells, key=itemgetter(key1), reverse=order)

	return memorizedSpells

# Sets up all the (12) action buttons for a player character with different spell or innate icons.
# It also sets up the scroll buttons left and right if needed.
# If Start is supplied, it will skip the first few items (used when scrolling through the list)
# BookType is a spellbook type bitfield (1-mage, 2-priest, 4-innate and others in iwd2)
# Offset is a control ID offset here for iwd2 purposes
def SetupSpellIcons(Window, BookType, Start=0, Offset=0):
	import GUICommon
	actor = GemRB.GameGetFirstSelectedActor ()
	actionLevel = GemRB.GetVar ("ActionLevel")

	# prepare for iwd2 modal feats like expertise
	modalFeats = {}
	if GameCheck.IsIWD2 () and actionLevel == UAW_INNATES:
		table = GemRB.LoadTable ("mdfeats", False, True)
		for idx in range(table.GetRowCount()):
			rowName = table.GetRowName (idx)
			spellName = table.GetValue (rowName, "SPELL", GTV_STR)
			if spellName != "*":
				modalFeats[spellName] = idx

	# bardsongs weren't saved in iwd1, so learn them now if needed
	if GameCheck.IsIWD1 () and BookType == (1 << IE_SPELL_TYPE_SONG) and HasSpell (actor, IE_SPELL_TYPE_SONG, 0, "SPIN151") == -1:
		level = GemRB.GetPlayerStat (actor, IE_LEVEL)
		GUICommon.AddClassAbilities (actor, "clabbard", level, level)

	classRowName = GUICommon.GetClassRowName (actor)
	extraActionButton = not (GameCheck.IsIWD2() or GameCheck.IsPST()) and classRowName == "CLERIC_THIEF" and actionLevel == UAW_INNATES

	# check if we're dealing with a temporary spellbook
	if GemRB.GetVar("ActionLevel") == UAW_2DASPELLS:
		allSpells = GetSpellinfoSpells (actor, BookType)
	else:
		# construct the spellbook of usable (not depleted) memorized spells
		# the getters expect the BookType as: 0 priest, 1 mage, 2 innate
		if BookType == -1:
			# Nahal's reckless dweomer can use any known spell
			allSpells = GetKnownSpells (actor, IE_SPELL_TYPE_WIZARD)
		else:
			allSpells = []
			for i in range(16):
				if BookType & (1<<i):
					allSpells += GetUsableMemorizedSpells (actor, i)
			if not len(allSpells) and not extraActionButton:
				print("No usable spells or unknown BookType passed to SetupSpellIcons: %d! Bailing out!" %(BookType))
				import ActionsWindow
				ActionsWindow.SetActionLevel (UAW_STANDARD)
				ActionsWindow.UpdateActionsWindow ()
				return

	if BookType == -1:
		memorizedSpells = allSpells
		# reset Type, so we can choose the surge spell instead of just getting a redraw of the action bar
		GemRB.SetVar("Type", 3)
	else:
		memorizedSpells = SortUsableSpells(allSpells)

	# start creating the controls
	import ActionsWindow
	# TODO: ASCOL, ROWS
	#AsCol = CommonTables.SpellDisplay.GetValue (layout, "AS_COL")
	#Rows = CommonTables.SpellDisplay.GetValue (layout, "ROWS")
	More = len(memorizedSpells) > 12 or Start > 0

	# scroll left button
	if More:
		Button = Window.GetControl (Offset)
		Button.SetText ("")
		if Start:
			ActionsWindow.SetActionIconWorkaround (Button, ACT_LEFT, 0)
			Button.SetState (IE_GUI_BUTTON_UNPRESSED)
			Button.SetHotKey (GEM_LEFT, 0, True)
		else:
			Button.SetFlags (IE_GUI_BUTTON_NO_IMAGE, OP_SET)
			Button.SetState (IE_GUI_BUTTON_DISABLED)

	# disable all spells if fx_disable_spellcasting was run with the same type
	# but only if there are any spells of that type to disable
	disabled_spellcasting = GemRB.GetPlayerStat(actor, IE_CASTING, 0)

	# spellType will have IE_SPL_ITEM (...) not IE_SPELL_TYPE_PRIEST (...)!
	# IE_CASTING order is: item, cleric, mage, innate, class, song
	# bg2 spellType order: special, mage, priest, psionic, innate, song
	spellSections = [1, 4, 2, 1, 8, 1]

	# create the spell icon buttons
	buttonCount = 12 - More * 2 # GUIBT_COUNT in PCStatsStruct
	for i in range (buttonCount):
		Button = Window.GetControl (i+Offset+More)
		Button.OnRightPress (None)

		# yuck, handle offloaded cleric/thief icon
		# original did picking, we do turning, since it is used less often
		extraOffset = 0
		if i + Start == 0 and extraActionButton:
			Button.SetActionIcon (globals(), 6, 1)
			Button.OnPress (ActionsWindow.ActionTurnPressed)
			if GemRB.GetModalState (actor) == MS_TURNUNDEAD:
				Button.SetState (IE_GUI_BUTTON_SELECTED)
			else:
				Button.SetState (IE_GUI_BUTTON_ENABLED)
			Button.SetText ("")
			continue
		elif extraActionButton:
			# don't skip the first spell
			extraOffset = -1

		spellIdx = i + Start + extraOffset
		if spellIdx >= len(memorizedSpells):
			Button.SetState (IE_GUI_BUTTON_DISABLED)
			Button.SetFlags (IE_GUI_BUTTON_NO_IMAGE, OP_SET)
			Button.SetText ("")
			continue

		Spell = memorizedSpells[spellIdx]
		spellType = Spell['SpellType']
		if spellType > 4:
			spellType = 1
		else:
			spellType = spellSections[spellType]
		if BookType == -1:
			Button.SetVarAssoc ("Spell", Spell['SpellIndex'] + spellIdx)
		else:
			Button.SetVarAssoc ("Spell", Spell['SpellIndex'])

		# disable spells that should be cast from the inventory or can't be cast while silenced or ...
		# see splspec.2da for all the reasons; silence is handled elsewhere
		specialSpell = GemRB.CheckSpecialSpell(actor, Spell['SpellResRef'])
		specialSpell = (specialSpell & SP_IDENTIFY) or ((specialSpell & SP_SURGE) and actionLevel == UAW_ALLMAGE)
		if specialSpell & SP_SILENCE and Spell['HeaderFlags'] & 0x2000000: # SF_IGNORES_SILENCE
			specialSpell ^= SP_SILENCE

		disabled = disabled_spellcasting & spellType
		if disabled_spellcasting == 16: # class ("magical" spell in ee)
			disabled = not (Spell["HeaderFlags"] & 0x4000) # SF_HLA
		if specialSpell or disabled:
			Button.SetState (IE_GUI_BUTTON_DISABLED)
			Button.EnableBorder(1, 0)
		else:
			Button.SetState (IE_GUI_BUTTON_UNPRESSED)
			Button.OnPress (ActionsWindow.SpellPressed)
			Button.OnRightPress (ActionsWindow.SpellRightPressed)
			Button.OnShiftPress (ActionsWindow.SpellShiftPressed)

		if Spell['SpellResRef']:
			if not GameCheck.IsIWD2 (): # who else doesn't need it?
				Button.SetSprites ("guibtbut", 0, 0, 1, 2, 3)
			Button.SetSpellIcon (Spell['SpellResRef'], 1)
			Button.SetFlags (IE_GUI_BUTTON_PICTURE|IE_GUI_BUTTON_ALIGN_BOTTOM|IE_GUI_BUTTON_ALIGN_RIGHT, OP_SET)
			Button.SetTooltip (Spell['SpellName'])
			GUICommon.SetButtonAnchor (Button)

			if Spell['MemoCount'] > 0 and BookType != -1:
				Button.SetText (str(Spell['MemoCount']))
			else:
				Button.SetText ("")

		# handle iwd2 modal feats, presented as spells
		spellRef = Spell['SpellResRef'].upper()
		if actionLevel == UAW_INNATES and spellRef in modalFeats:
			HandleModalFeatButton (Button, actor, modalFeats[spellRef], spellRef)

	# scroll right button
	if More:
		Button = Window.GetControl (Offset+buttonCount+1)
		ActionsWindow.SetActionIconWorkaround (Button, ACT_RIGHT, buttonCount)
		Button.SetText ("")
		Button.SetHotKey (GEM_RIGHT, 0, True)
		if len(memorizedSpells) - Start > 10:
			Button.SetState (IE_GUI_BUTTON_UNPRESSED)
		else:
			Button.SetState (IE_GUI_BUTTON_DISABLED)
			Button.SetFlags (IE_GUI_BUTTON_NO_IMAGE, OP_SET)

def HandleModalFeatButton (Button, actor, modalFeat, spellRef):
	Button.SetText ("")
	Button.OnRightPress (None)
	Button.OnShiftPress (None)

	featStat = modalFeat | EXTRASETTINGS
	def onPress():
		if GemRB.GetPlayerStat (actor, featStat):
			GemRB.SetPlayerStat (actor, featStat, 0)
		elif featStat not in [ IE_EXPERTISE, IE_POWERATTACK ]:
			GemRB.SetPlayerStat (actor, featStat, 1)
			# the other two are handled below
		import ActionsWindow
		ActionsWindow.SpellPressed ()
	Button.OnPress (onPress)

	# mark as selected if enabled
	featLevel = GemRB.GetPlayerStat (actor, featStat)
	if featLevel:
		Button.SetState (IE_GUI_BUTTON_SELECTED)
	else:
		Button.SetState (IE_GUI_BUTTON_UNPRESSED)
	spell = GemRB.GetSpell (spellRef, True)
	if featLevel > 1:
		Button.SetText (str(featLevel))
		Button.SetTooltip (GemRB.GetString (spell['SpellName']) + GemRB.GetString (39831 + featLevel))
	else:
		Button.SetTooltip (GemRB.GetString (spell['SpellName']))

	# expertise and power attack have levels; 0 for disabling, 1-5 for amount
	# we need to present a subspell selection menu
	def onPress2():
		import ActionsWindow
		ActionsWindow.SetActionLevel (UAW_MODALFEATS)
		ActionsWindow.UpdateActionsWindow ()
	if featStat == IE_EXPERTISE or featStat == IE_POWERATTACK:
		GemRB.SetVar ("ModalFeatStat", featStat)
		Button.OnPress (onPress2)

# Sets up all the action buttons for a player character with a configurable modal feat.
# This is how expertise and power attack level can be configured.
def SetupModalFeats (Window, Offset = 0):
	import GUICommon
	actor = GemRB.GameGetFirstSelectedActor ()

	# which feat are we dealing with?
	featStat = GemRB.GetVar ("ModalFeatStat")
	table = GemRB.LoadTable ("mdfeats", False, True)
	spellName = table.GetValue (featStat - EXTRASETTINGS, 0, GTV_STR)
	spell = GemRB.GetSpell (spellName, True)

	# maximum level depends on base attack bonus, since it can't go below zero
	dets = GemRB.GetCombatDetails (actor, 0)
	if dets:
		maxLevel = min(5, dets["ToHitStats"]["Base"])
	else:
		maxLevel = 0

	# create the "spell" icon buttons
	for i in range (12): # GUIBT_COUNT in PCStatsStruct
		Button = Window.GetControl (i + Offset)
		Button.OnRightPress (None)
		Button.OnShiftPress (None)
		Button.SetText ("")
		Button.SetVarAssoc ("ModalFeat", i)

		# 1 button to disable plus 5 levels
		if i > maxLevel:
			Button.SetState (IE_GUI_BUTTON_DISABLED)
			Button.SetFlags (IE_GUI_BUTTON_NO_IMAGE, OP_SET)
			continue

		Button.SetSpellIcon (spell['SpellResRef'], 1)
		Button.SetFlags (IE_GUI_BUTTON_PICTURE | IE_GUI_BUTTON_ALIGN_BOTTOM | IE_GUI_BUTTON_ALIGN_RIGHT, OP_SET)
		GUICommon.SetButtonAnchor (Button)
		# power attack: off / 1-5
		Button.SetTooltip (GemRB.GetString (spell['SpellName']) + GemRB.GetString (39831 + i))
		Button.OnPress (SelectModalFeat)
		if i > 0:
			Button.SetText (str(i))
		if i > 0 and GemRB.GetPlayerStat (actor, featStat) == i:
			Button.SetState (IE_GUI_BUTTON_SELECTED)
		else:
			Button.SetState (IE_GUI_BUTTON_UNPRESSED)

def SelectModalFeat ():
	actor = GemRB.GameGetFirstSelectedActor ()
	featStat = GemRB.GetVar ("ModalFeatStat")
	featLevel = GemRB.GetVar ("ModalFeat")
	GemRB.SetPlayerStat (actor, featStat, featLevel)

	import ActionsWindow
	ActionsWindow.SetActionLevel (UAW_STANDARD)
	ActionsWindow.UpdateActionsWindow ()

#################################################################
# routines used during character generation and levelup
#################################################################

# Used for bards (level-up), sorcerers and mages (cg and level-up).
# Used for rangers and paladins (level-up) and clerics and druids (both).
# While iwd2 still has spells.2da, it is actually unused and gives
# some wrong spells. We need to iterate the whole listspll.2da,
# looking at our class column and matching on (target) level
def GetIWD2Spells (kit, usability, level, baseClass = -1):
	spells = []
	if baseClass == -1:
		print("Error, didn't pass a base class in iwd2!")
		return spells
	# to use baseClass as a column index, we first need to convert it,
	# since only casters are in the table. But only casters have spell stats too
	rowName = CommonTables.Classes.GetRowName (baseClass-1)
	baseClass = CommonTables.ClassSkills.GetValue (rowName, "SPLTYPE", GTV_INT)

	# iwd2 has only per-kit exclusion, spells can't override it
	badSchools = 0
	if rowName == "WIZARD":
		exclusionTable = GemRB.LoadTable ("magesch")
		kitRow = exclusionTable.FindValue ("KIT", kit)
		kitRow = exclusionTable.GetRowName (kitRow)
		badSchools = exclusionTable.GetValue (kitRow, "EXCLUSION", GTV_INT)
		if badSchools == -1:
			badSchools = 0
	else:
		# only wizards care about spell schools
		kit = 0

	spellsTable = GemRB.LoadTable ("listspll")
	spellCount = spellsTable.GetRowCount ()
	for i in range(spellCount):
		# at which level is the spell given to the actor?
		atLevel = spellsTable.GetValue (i, baseClass)
		if atLevel != level:
			continue

		spellRow = spellsTable.GetRowName (i)
		spellName = spellsTable.GetValue (spellRow, "SPELL_RES_REF")
		ms = GemRB.GetSpell (spellName, 1)
		if ms == None:
			continue
		# ms['SpellDivine'] is unused in iwd2, since it has separate types for all caster classes

		if usability & ms['SpellExclusion']:
			spellType = 0
		elif badSchools & (1<<ms['SpellSchool']+5):
			spellType = 0
		else:
			spellType = 1
			if kit & (1 << ms['SpellSchool']+5): # of matching specialist school
				spellType = 2

		spells.append([spellName, spellType])

	return spells

def GetMageSpells (Kit, Alignment, Level, baseClass = -1):
	MageSpells = []
	v = CommonTables.Aligns.FindValue (3, Alignment)
	Usability = Kit | CommonTables.Aligns.GetValue(v, 5)
	WildMages = True

	if GameCheck.IsIWD2():
		return GetIWD2Spells (Kit, Usability, Level, baseClass)

	SpellsTable = GemRB.LoadTable ("spells")
	# bg2 didn't use spells.2da for this, even missing 8th and 9th level columns
	# and then bgee added a table to unhardcode it instead of just fixing the data
	HideSpellTable = GemRB.LoadTable ("hidespl", True, True)
	SpellCount = SpellsTable.GetValue ("MAGE", str(Level), GTV_INT)
	if HideSpellTable:
		SpellCount = 99 # max for a two-char string
	for i in range(SpellCount):
		SpellName = "SPWI%d%02d"%(Level,i+1)
		if HideSpellTable and HideSpellTable.GetValue (SpellName, "IS_HIDDEN", GTV_INT):
			continue
		ms = GemRB.GetSpell (SpellName, 1)
		if ms == None:
			continue

		SpellType = 1
		if Usability & ms['SpellExclusion']:
			SpellType = 0
		elif Kit & (1 << ms['SpellSchool'] + 5): # of matching specialist school
			SpellType = 2
		# Wild mage spells are of normal schools, so we have to find them
		# separately. Generalists can learn any spell but the wild ones, so
		# we check if the mage is wild and if a generalist wouldn't be able
		# to learn the spell.
		elif WildMages and Kit == 0x8000 and (0x4000 & ms['SpellExclusion']):
			SpellType = 2
		MageSpells.append ([SpellName, SpellType])

	return MageSpells

def GetLearnableMageSpells (Kit, Alignment, Level):
	Learnable = []

	for Spell in GetMageSpells (Kit, Alignment, Level):
		if Spell[1]:
			Learnable.append (Spell[0])
	return Learnable

def GetKnownPriestSpells (pc, level, bookType):
	spells = GetKnownSpellsLevel(pc, bookType, level)
	outSpells = []

	# maintain output compatibility with GetMageSpells
	for spell in spells:
		outSpells.append ([spell["SpellResRef"], 0])

	return outSpells

def GetLearnableDomainSpells (pc, Level, baseClassName = -1):
	import GUICommon
	import GUICommonWindows
	Learnable =[]

	# only clerics have domains due to listdom.2da restrictions
	# no need to double check, as we only call this for IE_IWD2_SPELL_CLERIC
	if baseClassName == -1:
		baseClassName = GUICommon.GetClassRowName (pc)
	BaseClassIndex = CommonTables.Classes.GetRowIndex (baseClassName)
	# columns correspond to kits in the same order
	KitIndex = GUICommonWindows.GetKitIndex (pc, BaseClassIndex)
	if KitIndex is None:
		print("GetLearnableDomainSpells: couldn't determine the kit, bailing out!")
		return Learnable
	# calculate the offset from the first cleric kit
	KitIndex -= CommonTables.Classes.FindValue ("CLASS", BaseClassIndex+1)

	DomainSpellTable = GemRB.LoadTable ("listdomn")
	# check everything in case someone wants to mod the spell amount
	for i in range(DomainSpellTable.GetRowCount ()):
		if DomainSpellTable.GetValue (i, KitIndex) == Level:
			SpellName = DomainSpellTable.GetRowName (i)
			SpellName = DomainSpellTable.GetValue (SpellName, "DOMAIN_RESREF")
			Learnable.append (SpellName)

	return Learnable

def GetLearnablePriestSpells (Class, Alignment, Level, booktype=0):
	Learnable =[]

	v = CommonTables.Aligns.FindValue(3, Alignment)
	#usability is the bitset we look for
	Usability = CommonTables.Aligns.GetValue(v, 5)

	if GameCheck.IsIWD2():
		row = CommonTables.ClassSkills.FindValue ("SPLTYPE", booktype)
		rowName = CommonTables.ClassSkills.GetRowName (row)
		Class = CommonTables.ClassText.GetValue (rowName, "CLASSID", GTV_INT)
		spells = GetIWD2Spells (0, Usability, Level, Class)
		spells = [e[0] for e in filter(lambda s: s[1], spells)] # skip disallowed spells
		return spells

	SpellsTable = GemRB.LoadTable ("spells")
	HideSpellTable = GemRB.LoadTable ("hidespl", True, True) # see comment in GetMageSpells
	SpellCount = SpellsTable.GetValue ("PRIEST", str (Level), GTV_INT)
	if HideSpellTable:
		SpellCount = 99 # max for a two-char string
	for i in range(SpellCount):
		SpellName = "SPPR%d%02d"%(Level,i+1)
		if HideSpellTable and HideSpellTable.GetValue (SpellName, "IS_HIDDEN", GTV_INT):
			continue
		ms = GemRB.GetSpell(SpellName, 1)
		if ms == None:
			continue
		if Class & ms['SpellDivine']:
			continue
		if Usability & ms['SpellExclusion']:
			continue
		Learnable.append (SpellName)
	return Learnable

# there is no separate druid spell table in the originals
# however Tweaks Anthology adds it for all other games and EE does the same
# so we can't just change the value in the tables and be done with it
def GetPriestSpellTable(tablename):
	if GameCheck.IsIWD2():
		return tablename # no need for this folly

	if not GemRB.HasResource (tablename, RES_2DA) and tablename == "MXSPLDRU":
		return "MXSPLPRS"
	return tablename

# sets up spell slots for all spell levels available to passed character level
# returns total count of slots set
def SetupSpellLevels (pc, TableName, Type, Level):
	#don't die on a missing reference
	tmp = GetPriestSpellTable(TableName)
	if tmp != TableName:
		return SetupSpellLevels (pc, tmp, Type, Level)

	Table = GemRB.LoadTable (TableName)
	kit = GemRB.GetPlayerStat (pc, IE_KIT)
	count = 0
	for i in range(Table.GetColumnCount ()):
		# do a string lookup since some tables don't have entries for all levels
		value = Table.GetValue (str(Level), str(i+1), GTV_INT)
		# specialist mages get an extra spell if they already know that level
		# same for sorcerer kits in the ees
		# FIXME: get a general routine to find specialists
		school = GemRB.GetVar ("MAGESCHOOL") or int(IsSorcererKit (pc))
		if (Type == IE_SPELL_TYPE_WIZARD and school != 0) or \
			(GameCheck.IsIWD2() and Type == IE_IWD2_SPELL_WIZARD and not (kit&0x4000)):
			if value > 0:
				value += 1
		elif Type == IE_IWD2_SPELL_DOMAIN:
			if value > 0:
				value = 1 # since we're reusing the main cleric table
		GemRB.SetMemorizableSpellsCount (pc, value, Type, i)
		count += value
	return count

def UnsetupSpellLevels (pc, TableName, Type, Level):
	#don't die on a missing reference
	tmp = GetPriestSpellTable(TableName)
	if tmp != TableName:
		UnsetupSpellLevels (pc, tmp, Type, Level)
		return

	Table = GemRB.LoadTable (TableName)
	for i in range(Table.GetColumnCount ()):
		GemRB.SetMemorizableSpellsCount (pc, 0, Type, i)
	return

# Returns -1 if not found; otherwise, the index of the spell
def HasSpell (Actor, SpellType, Level, Ref):
	# loop through each spell in the spell level and check for a matching ref
	for i in range (GemRB.GetKnownSpellsCount (Actor, SpellType, Level)):
		Spell = GemRB.GetKnownSpell(Actor, SpellType, Level, i)
		if Spell["SpellResRef"].upper() == Ref.upper(): # ensure case is the same
			return i

	# not found
	return -1

# is this a sorcerer-style learning/memo spellbook?
def IsSorcererBook (bookmode):
	return bookmode & 2

def HasSorcererBook (pc, cls=-1):
	import GUICommon

	if isinstance(cls, str):
		ClassName = cls
	elif cls != -1:
		ClassName = GUICommon.GetClassRowName (cls, "class")
	else:
		ClassName = GUICommon.GetClassRowName (pc)

	SorcererBook = CommonTables.ClassSkills.GetValue (ClassName, "BOOKTYPE")
	if SorcererBook == "*" or ClassName == "":
		return 0
	return SorcererBook if IsSorcererBook (SorcererBook) else 0

def CannotLearnSlotSpell (slot_item, pc):
	# disqualify sorcerers immediately
	if HasSorcererBook (pc):
		return LSR_STAT

	booktype = IE_SPELL_TYPE_WIZARD
	if GameCheck.IsIWD2():
		booktype = IE_IWD2_SPELL_WIZARD

	spell_ref = GemRB.GetItem (slot_item['ItemResRef'])['Spell']
	spell = GemRB.GetSpell (spell_ref)
	level = spell['SpellLevel']

	# school conflicts are handled before this is called from inventory
	# add them here if a need arises

	# maybe she already knows this spell
	if HasSpell (pc, booktype, level-1, spell_ref) != -1:
		return LSR_KNOWN

	# level check on core+ difficulties (needs enough intelligence for this level of spell)
	dumbness = GemRB.GetPlayerStat (pc, IE_INT)
	hard = GemRB.GetVar ("Difficulty Level") >= 3
	if hard and level > GemRB.GetAbilityBonus (IE_INT, 1, dumbness):
		return LSR_LEVEL

	spell_count = GemRB.GetKnownSpellsCount (pc, booktype, level-1)
	if not GameCheck.IsIWD2 () and spell_count >= GemRB.GetAbilityBonus (IE_INT, 2, dumbness):
		return LSR_FULL

	return 0

def LearnPriestSpell (pc, spell, bookType, level):
	if GameCheck.IsIWD2():
		if bookType == IE_IWD2_SPELL_DOMAIN:
			GemRB.LearnSpell (pc, spell, 0, bookType, level)
		else:
			# perhaps forcing would be fine here too, but it's untested and
			# iwd2 cleric schools grant certain spells at different levels
			GemRB.LearnSpell (pc, spell, 0, bookType)
	else:
		GemRB.LearnSpell (pc, spell)

def LearnPriestSpells (pc, level, mask, baseClassName = -1):
	"""Learns all the priest spells through the given spell level.

	Mask distinguishes clerical and druidic spells."""

	# make sure we don't have too high a level
	booktype = IE_SPELL_TYPE_PRIEST
	if GameCheck.IsIWD2():
		level = min(9, level)
		booktype = mask
		mask = 0 # no classflags restrictions like in others (differentiating cleric/rangers)
	else:
		level = min(7, level)

	# go through each level
	alignment = GemRB.GetPlayerStat (pc, IE_ALIGNMENT)
	for i in range (level):
		if booktype == IE_IWD2_SPELL_DOMAIN:
			learnable = GetLearnableDomainSpells (pc, i+1, baseClassName)
		else:
			learnable = GetLearnablePriestSpells (mask, alignment, i+1, booktype)

		for spell in learnable:
			# if the spell isn't learned, learn it
			if HasSpell (pc, booktype, i, spell) < 0:
				LearnPriestSpell (pc, spell, booktype, i)
	return


def RemoveKnownSpells (pc, spelltype, level1=1, level2=1, noslots=0, kit=0):
	"""Removes all known spells of a given type between two spell levels.

	If noslots is true, all memorization counts are set to 0.
	Kit is used to identify the priest spell mask of the spells to be removed;
	this is only used when removing spells in a dualclass."""

	# choose the correct limit based upon class type
	if spelltype == IE_SPELL_TYPE_WIZARD or GameCheck.IsIWD2():
		limit = 9
	elif spelltype == IE_SPELL_TYPE_PRIEST:
		limit = 7

		# make sure that we get the original kit, if we have one
		if kit:
			import GUICommon
			originalkit = GUICommon.GetKitIndex (pc)

			if originalkit: # kitted; find the class value
				originalkit = CommonTables.KitList.GetValue (originalkit, 7)
			else: # just get the class value
				originalkit = GemRB.GetPlayerStat (pc, IE_CLASS)
			originalkit = GUICommon.GetClassRowName (originalkit, "class")

			# this is is specifically for dual-classes and will not work to remove only one
			# spell type from a ranger/cleric multi-class
			druidTable = CommonTables.ClassSkills.GetValue (originalkit, "DRUIDSPELL", GTV_STR)
			clericTable = CommonTables.ClassSkills.GetValue (originalkit, "CLERICSPELL", GTV_STR)
			if druidTable != "*":
				originalkit = GetClassFlag (druidTable)
			elif clericTable != "*":
				originalkit = GetClassFlag (clericTable)
			else:
				originalkit = 0
			# originalkit now holds the druid/cleric spell class mask

			# don't know how this would happen, but better to be safe
			if originalkit == kit:
				originalkit = 0
	elif spelltype == IE_SPELL_TYPE_INNATE:
		limit = 1
	else: # can't do anything if an improper spell type is sent
		return 0

	if GameCheck.IsIWD2():
		kit = 0 # just skip the dualclass logic

	# make sure we're within parameters
	if level1 < 1 or level2 > limit or level1 > level2:
		return 0

	# remove all spells for each level
	for level in range (level1-1, level2):
		# we need the count because we remove each spell in reverse order
		count = GemRB.GetKnownSpellsCount (pc, spelltype, level)
		mod = count-1

		for spell in range (count):
			# see if we need to check for kit
			if spelltype == IE_SPELL_TYPE_PRIEST and kit:
				# get the spell's ref data
				ref = GemRB.GetKnownSpell (pc, spelltype, level, mod-spell)
				ref = GemRB.GetSpell (ref['SpellResRef'], 1)

				# we have to look at the originalkit as well specifically for ranger/cleric dual-classes
				# we wouldn't want to remove all cleric spells and druid spells if we lost our cleric class
				# only the cleric ones
				if kit&ref['SpellDivine'] or (originalkit and not originalkit&ref['SpellDivine']):
					continue

			# remove the spell
			GemRB.RemoveSpell (pc, spelltype, level, mod-spell)

		# remove memorization counts if desired
		if noslots:
			GemRB.SetMemorizableSpellsCount (pc, 0, spelltype, level)

	# return success
	return 1

# learning/memorization wrapper for when you want to give more than 1 instance
# learn a spell if we don't know it yet, otherwise just increase the memo count
def LearnSpell(pc, spellref, booktype, level, count, flags=0):
	SpellIndex = HasSpell (pc, booktype, level, spellref)
	if SpellIndex < 0:
		ret = GemRB.LearnSpell (pc, spellref, flags, booktype)
		if ret != LSR_OK and ret != LSR_KNOWN:
			raise RuntimeError ("Failed ({}) learning spell: {}".format(ret, spellref))

		SpellIndex = HasSpell (pc, booktype, level, spellref)
		count -= 1

	if count <= 0:
		return

	if SpellIndex == -1:
		# should never happen
		raise RuntimeError("LearnSpell: Severe spellbook problems: " + str(spellref))

	for j in range(count):
		GemRB.MemorizeSpell (pc, booktype, level, SpellIndex, flags&LS_MEMO)

def LearnFromScroll (pc, slot):
	slot_item = GemRB.GetSlotItem (pc, slot)
	spell_ref = GemRB.GetItem (slot_item['ItemResRef'])['Spell']

	bookType = -1
	if GameCheck.IsIWD2 () and GemRB.GetPlayerStat (pc, IE_LEVELMAGE):
		bookType = IE_IWD2_SPELL_WIZARD
	ret = GemRB.LearnSpell (pc, spell_ref, LS_STATS | LS_ADDXP, bookType)

	# destroy the scroll, just one in case of a stack
	GemRB.RemoveItem (pc, slot, 1)

	# bg2 tutorial needs this
	if slot_item["ItemResRef"] == "ttscrl01":
		GemRB.SetGlobal ("TutorialLesson", "GLOBAL", 20)

	return ret

def GetClassFlag(tableName):
	if tableName in ("MXSPLPRS", "MXSPLPAL"):
		return 0x4000
	elif tableName in ("MXSPLDRU", "MXSPLRAN", "MXSPLSHM"):
		return 0x8000
	else:
		return 0

def GetSpellLearningTable (tableName):
	# bg2 had splsrckn, iwd2 also splbrdkn, ees added splshmkn, but all the others lacked the tables
	# we provide a shared splwizkn.2da and splbrdkn.2da
	# TODO: move to clskills
	if tableName == "MXSPLSOR" or tableName == "MXSPLSRC":
		tableName = "SPLSRCKN"
	elif tableName == "MXSPLBRD":
		tableName = "SPLBRDKN"
	elif tableName == "MXSPLSHM":
		tableName = "SPLSHMKN"
	# ... which is also important for mages during chargen and then never again
	elif tableName == "MXSPLWIZ":
		tableName = "SPLWIZKN"
	elif tableName == "MXSPLCLR" or tableName == "MXSPLDRD" or tableName == "MXSPLDRU" or tableName == "MXSPLPRS":
		return tableName
	else:
		print("GetSpellLearningTable: unhandled spell learning type encountered, falling back to memo table:", tableName)
	return tableName

def IsSorcererKit (pc):
	if not GameCheck.IsAnyEE ():
		return False
	import GUICommon
	ClassName = GUICommon.GetClassRowName (pc)
	return ClassName == "SORCERER" and GUICommon.GetKitIndex (pc)
