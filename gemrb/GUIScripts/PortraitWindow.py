# SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
#
# SPDX-License-Identifier: GPL-2.0-or-later

import GemRB
import GameCheck
import GUICommon
import GUICommonWindows
import LUCommon
import MenuWindow

from GameCheck import MAX_PARTY_SIZE
from GUIDefines import *
from ie_stats import *

FRAME_PC_SELECTED = 0
FRAME_PC_TARGET   = 1

StatesFont = "STATES2"
if GameCheck.IsIWD1() or GameCheck.IsIWD2():
	StatesFont = "STATES"

ScreenHeight = GemRB.GetSystemVariable (SV_HEIGHT)

def SetupDamageInfo (Button):
	pc = Button.Value
	hp = GemRB.GetPlayerStat (pc, IE_HITPOINTS)
	hp_max = GemRB.GetPlayerStat (pc, IE_MAXHITPOINTS)
	state = GemRB.GetPlayerStat (pc, IE_STATE_ID)

	if hp_max < 1 or hp == "?":
		ratio = 0.0
	else:
		ratio = hp / float(hp_max)

	if hp < 1 or (state & STATE_DEAD):
		c = {'r' : 64, 'g' : 64, 'b' : 64, 'a' : 255}
		Button.SetOverlay (0, c, c)
	else:
		# disable the overlay, needed for resurrected pcs
		trans = {'r' : 0, 'g' : 0, 'b' : 0, 'a' : 0}
		Button.SetOverlay (1, trans, trans)

	if ratio == 1.0:
		band = 0
		color = {'r' : 255, 'g' : 255, 'b' : 255}  # white
	elif ratio >= 0.75:
		band = 1
		color = {'r' : 0, 'g' : 255, 'b' : 0}  # green
	elif ratio >= 0.50:
		band = 2
		color = {'r' : 255, 'g' : 255, 'b' : 0}  # yellow
	elif ratio >= 0.25:
		band = 3
		color = {'r' : 255, 'g' : 128, 'b' : 0}  # orange
	else:
		band = 4
		color = {'r' : 255, 'g' : 0, 'b' : 0}  # red

	if GemRB.GetVar("Old Portrait Health") or not GameCheck.IsIWD2():
		# draw the blood overlay
		if hp >= 1 and not (state & STATE_DEAD):
			c1 = {'r' : 0x70, 'g' : 0, 'b' : 0, 'a' : 0xff}
			c2 = {'r' : 0xf7, 'g' : 0, 'b' : 0, 'a' : 0xff}
			Button.SetOverlay (ratio, c1, c2)
	else:
		# scale the hp bar under the portraits and recolor it
		# GUIHITPT has 5 frames with different severity colors
		# luckily their ids follow a nice pattern
		hpBar = Button.Window.GetControl (pc - 1 + 50)
		hpBar.SetBAM ("GUIHITPT", band, 0)
		hpBar.SetPictureClipping (ratio)
		hpBar.SetFlags (IE_GUI_BUTTON_NO_IMAGE, OP_OR)
		hpBar.SetState (IE_GUI_BUTTON_LOCKED)

	ratio_str = ""
	if hp != "?":
		ratio_str = "%d/%d" % (hp, hp_max)
	Button.SetTooltip (GemRB.GetPlayerName (pc, 1) + "\n" + ratio_str)

	if GameCheck.IsIWD1() or GameCheck.IsIWD2():
		HPLabel = Button.Window.GetControl(99 + pc)
		HPLabel.SetColor (color, TA_COLOR_NORMAL)
		HPLabel.SetText (ratio_str)

# returns buttons and a numerical index
# does nothing new in iwd2 due to layout
# in the rest, it will enable extra button generation for higher resolutions
# Mode determines arrangement direction, horizontal being for party reform and potentially save/load
def GetPortraitButtons (Window, ExtraSlots=0, Mode="vertical"):
	portraitList = []

	oldSlotCount = 6 + ExtraSlots

	for i in range(min(oldSlotCount, MAX_PARTY_SIZE + ExtraSlots)): # the default chu/game limit or less
		btn = Window.GetControl(i)
		btn.SetHotKey(chr(ord('1') + i), 0, True)
		btn.SetVarAssoc("portrait", i + 1)
		portraitList.append(btn)

	# nothing left to do
	PartySize = GemRB.GetPartySize ()
	if PartySize <= oldSlotCount:
		return portraitList

	if GameCheck.IsIWD2():
		# set Mode = "horizontal" once we can create enough space
		GemRB.Log(LOG_ERROR, "GetPortraitButtons", "Parties larger than 6 are currently not supported in IWD2! Using 6 ...")
		return portraitList

	# an overflowing party is about to be reformed, so only the reform window needs to show everyone
	if PartySize > MAX_PARTY_SIZE and Mode != "horizontal":
		return portraitList

	# generate new buttons by copying from existing ones
	firstButton = portraitList[0]
	firstRect = firstButton.GetFrame ()
	buttonHeight = firstRect["h"]
	buttonWidth = firstRect["w"]
	xOffset = firstRect["x"]
	yOffset = firstRect["y"]
	windowRect = Window.GetFrame()
	windowHeight = windowRect["h"]
	limit = limitStep = 0
	scale = 0
	if Mode ==  "horizontal":
		# narrow the slots if the row would otherwise run into the other controls in party reform (done, remove)
		maxWidth = min(Window.GetControl (8).GetFrame ()["x"], Window.GetControl (15).GetFrame ()["x"]) - xOffset
		slotWidth = min(portraitList[1].GetFrame ()["x"] - xOffset, maxWidth // PartySize)
		buttonWidth = min(buttonWidth, slotWidth)
	else:
		# reduce it by existing slots + 0 slots in framed views (eg. inventory) and
		# 1 in main game control (for spacing and any other controls below (ai/select all in bg2))
		maxHeight = windowHeight - buttonHeight * PartySize - buttonHeight // 2
		if windowHeight != ScreenHeight:
			maxHeight += buttonHeight // 2
		# maxHeight already excludes the buttons created below
		limit = maxHeight + buttonHeight * (PartySize - len(portraitList))
		# for framed views, limited to 6, we downscale the buttons to fit, clipping their portraits
		if maxHeight < buttonHeight:
			scale = 1
			unused = -40 # space for the controls below the portraits
			buttonHeight = min(buttonHeight, (windowHeight + unused) // PartySize - 2) # 2 for a quasi border
			limit = windowHeight - buttonHeight * 6 + unused
		limitStep = buttonHeight

	for i in range(len(portraitList), PartySize):
		if limitStep > limit:
			raise SystemExit("Not enough window space for so many party members (portraits), bailing out! %d vs width/height of %d/%d" %(limit, buttonWidth, buttonHeight))
		nextID = 1000 + i
		control = Window.GetControl (nextID)
		if control:
			portraitList.append(control)
			continue
		if Mode ==  "horizontal":
			button = Window.CreateButton (nextID, xOffset+i*slotWidth, yOffset, buttonWidth, buttonHeight)
		else:
			# vertical
			button = Window.CreateButton (nextID, xOffset, i*buttonHeight+yOffset+i*2*scale, buttonWidth, buttonHeight)

		SetupPortraitButton (button, i + 1)
		button.SetSprites ("GUIRSPOR", 0, 0, 1, 0, 0)

		portraitList.append(button)
		limit -= limitStep

	# resize and reposition all the buttons, to combine the freed space
	if scale:
		for i, button in enumerate(portraitList):
			button.SetSize (buttonWidth, buttonHeight)
			button.SetPos (xOffset, yOffset + i * (buttonHeight + 2))
			SetupButtonBorders (button)
	elif Mode == "horizontal":
		for i, button in enumerate(portraitList):
			button.SetSize (buttonWidth, buttonHeight)
			button.SetPos (xOffset + i * slotWidth, yOffset)

	return portraitList

def SetupPortraitButton (Button, pcID, needControls = 0):
	Button.SetVarAssoc ("portrait", pcID)
	Button.SetFont (StatesFont)
	Button.SetFlags (IE_GUI_BUTTON_PICTURE | IE_GUI_BUTTON_HORIZONTAL | IE_GUI_BUTTON_ALIGN_LEFT | IE_GUI_BUTTON_ALIGN_BOTTOM, OP_SET)
	Button.SetState (IE_GUI_BUTTON_LOCKED)
	xAnchor, yAnchor = 7, 7
	if GameCheck.IsIWD1 ():
		xAnchor, yAnchor = 5, 5
	elif GameCheck.IsIWD2 ():
		xAnchor, yAnchor = 2, 2
	GUICommon.SetButtonAnchor (Button, xAnchor, yAnchor)

	if needControls or GameCheck.IsIWD2 ():
		Button.OnRightPress (GUICommonWindows.OpenInventoryWindowClick)
	else:
		Button.OnRightPress (GUICommonWindows.PortraitButtonOnPress)

	Button.OnPress (GUICommonWindows.PortraitButtonOnPress)
	Button.OnShiftPress (GUICommonWindows.PortraitButtonOnShiftPress)
	Button.SetAction (GUICommonWindows.PortraitButtonOnShiftPress, IE_ACT_MOUSE_PRESS, GEM_MB_ACTION, GEM_MOD_CTRL, 1)
	Button.SetAction (GUICommonWindows.ButtonDragSourceHandler, IE_ACT_DRAG_DROP_SRC)
	Button.SetAction (GUICommonWindows.ButtonDragDestHandler, IE_ACT_DRAG_DROP_DST)
	Button.SetAction (lambda btn: GemRB.GameControlLocateActor(btn.Value), IE_ACT_MOUSE_ENTER);
	Button.SetAction (lambda: GemRB.GameControlLocateActor(-1), IE_ACT_MOUSE_LEAVE)

	SetupButtonBorders (Button)
	# extra portraits (7+) get set up twice when the window opens
	if not Button.Window.GetControl (199 + pcID):
		AddStatusFlagLabel (Button, pcID)
		if GameCheck.IsIWD1 () or GameCheck.IsIWD2 ():
			AddHPLabel (Button, pcID)

	# if you're using bigger parties, you probably don't care about the
	# pairwise hotkeys and would prefer the individual ones — so override
	if pcID == 10:
		Button.SetHotKey('0', 0, True)
	elif pcID < 10:
		Button.SetHotKey(chr(ord('0') + pcID), 0, True)

def AddStatusFlagLabel (Button, i):
	# label for status flags (dialog, store, level up)
	align = IE_FONT_ALIGN_TOP | IE_FONT_ALIGN_RIGHT | IE_FONT_SINGLE_LINE
	if GameCheck.IsBG2OrEE ():
		align = IE_FONT_ALIGN_TOP | IE_FONT_ALIGN_CENTER | IE_FONT_SINGLE_LINE
	label = Button.CreateLabel (199 + i, StatesFont, "", align) #level up icon is on the right
	label.SetFrame (Button.GetInsetFrame (4))
	return label

# overlay a label, so we can display the hp with the correct font. Regular button label
#   is used by effect icons
def AddHPLabel (Button, i):
	iwd1 = GameCheck.IsIWD1 ()
	frame = Button.GetInsetFrame (3 + iwd1 * 3, 2, 2, 1 + iwd1);
	label = Button.CreateTextArea (99 + i, frame["x"], frame["y"], frame["w"], 10, "NUMFONT")
	label.SetColor (ColorBlackish, TA_COLOR_BACKGROUND)
	label.SetFlags (IE_GUI_VIEW_IGNORE_EVENTS, OP_OR)
	return label

def SetupButtonBorders (Button):
	# unlike other buttons, this one lacks extra frames for a selection effect
	# so we create it and shift it to cover the grooves of the image
	# except iwd2's second frame already has it incorporated (but we miscolor it)
	yellow = {'r' : 255, 'g' : 255, 'b' : 0, 'a' : 255}
	green = {'r' : 0, 'g' : 255, 'b' : 0, 'a' : 255}
	if GameCheck.IsIWD2 ():
		Button.SetBorder (FRAME_PC_SELECTED, green)
		Button.SetBorder (FRAME_PC_TARGET, yellow, 0, 0, Button.GetInsetFrame (2, 2, 3, 3))
	else:
		Button.SetBorder (FRAME_PC_SELECTED, green, 0, 0, Button.GetInsetFrame (4, 3, 4, 3))
		Button.SetBorder (FRAME_PC_TARGET, yellow, 0, 0, Button.GetInsetFrame (2, 2, 3, 3))

def MinimizePortraits(): #bg2
	GemRB.GameSetScreenFlags(GS_PORTRAITPANE, OP_OR)

def OpenPortraitWindow (needcontrols=0, pos=WINDOW_RIGHT|WINDOW_VCENTER):
	#take care, this window is different in how/iwd
	if GameCheck.HasHOW() and needcontrols:
		Window = GemRB.LoadWindow (26, GUICommon.GetWindowPack(), pos)
	else:
		Window = GemRB.LoadWindow (1, GUICommon.GetWindowPack(), pos)

	Window.AddAlias("PORTWIN")
	Window.SetFlags(WF_BORDERLESS|IE_GUI_VIEW_IGNORE_EVENTS, OP_OR)

	if needcontrols:
		# 1280 and higher don't have this control
		Button = Window.GetControl (8)
		if Button:
			if GameCheck.IsIWD():
				# Rest (iwd)
				Button.SetTooltip (11942)
				Button.OnPress (MenuWindow.RestPress)
			else:
				Button.OnPress (MinimizePortraits)
		else:
			if GameCheck.HasHOW():
				# Rest (how)
				pos = Window.GetFrame()["h"] - 37
				Button = Window.CreateButton (8, 6, pos, 55, 37)
				Button.SetSprites ("GUIRSBUT", 0,0,1,0,0)
				Button.SetTooltip (11942)
				Button.OnPress (MenuWindow.RestPress)

				pos = pos - 37
				Window.CreateButton (6, 6, pos, 27, 36)

		# AI
		Button = Window.GetControl (6)
		#fixing a gui bug, and while we are at it, hacking it to be easier
		Button.SetSprites ("GUIBTACT", 0, 46, 47, 48, 49)
		MenuWindow.InitOptionButton (Window, 'Toggle_AI', MenuWindow.AIPress)
		MenuWindow.AIPress (0) # this initialises the state and tooltip

		#Select All
		if GameCheck.HasHOW():
			Button = Window.CreateButton (7, 33, pos, 27, 36)
			Button.SetSprites ("GUIBTACT", 0, 50, 51, 50, 51)
		else:
			Button = Window.GetControl (7)
		Button.SetTooltip (10485)
		Button.OnPress (GUICommon.SelectAllOnPress)
	elif not GameCheck.IsIWD2(): # Rest
		Button = Window.GetControl (6)
		if Button:
			Button.SetTooltip (11942)
			Button.OnPress (MenuWindow.RestPress)

	PortraitButtons = GetPortraitButtons (Window)
	for Button in PortraitButtons:
		pcID = Button.Value
		SetupPortraitButton (Button, pcID, needcontrols)

	UpdatePortraitWindow()
	return Window

def UpdatePortraitWindow ():
	"""Updates all of the portraits."""

	Window = GemRB.GetView("PORTWIN")
	if not Window:
		return

	pc = GemRB.GameGetSelectedPCSingle ()

	def SetIcons(Button):
		pcID = Button.Value
		# character - 1 == bam cycle
		flag = blank = bytearray([32])
		if GameCheck.IsBG2OrEE ():
			flag = blank = bytearray([238])

			# as far as I can tell only BG2 has icons for talk or store
			if pcID == GemRB.GetVar("DLG_SPEAKER"):
				flag = bytearray([154]) # dialog icon
			elif pcID == GemRB.GetVar("BARTER_PC") and not GemRB.GetView("WIN_INV"): # don't show in bags
				flag = bytearray([155]) # shopping icon

		if LUCommon.CanLevelUp (pcID):
			if GameCheck.IsBG2OrEE ():
				flag = flag + blank + bytearray([255])
			else:
				flag = bytearray([255])
		else:
			if GameCheck.IsBG2OrEE ():
				flag = flag + blank + blank
			else:
				flag = ""

		FlagLabel = Window.GetControl (199 + pcID)
		FlagLabel.SetText(flag)

		#add effects on the portrait
		effects = GemRB.GetPlayerStates (pcID)

		numCols = 4 if (GameCheck.IsIWD2 () or GameCheck.IsBG2EE ()) else 3
		numEffects = len(effects)

		# calculate the partial row
		idx = numEffects % numCols
		states = bytearray(effects[0:idx])
		# now do any rows that are full
		for x in range(idx, numEffects):
			if (x - idx) % numCols == 0:
				states.append(ord('\n'))
			states.append(effects[x])

		Button.SetText(states)

	def EnablePortrait(Button):
		Button.SetVisible(True)

		pcID = Button.Value
		Portrait = GemRB.GetPlayerPortrait (pcID, 1)

		pic = Portrait["Sprite"] if Portrait else ""
		Button.SetPicture (pic, "NOPORTSM")
		SetIcons(Button)
		SetupDamageInfo(Button)

		if GUICommonWindows.SelectionChangeHandler:
			Button.EnableBorder(FRAME_PC_SELECTED, pc == pcID)
		else:
			Button.EnableBorder(FRAME_PC_SELECTED, GemRB.GameIsPCSelected(pcID))

	for Button in GetPortraitButtons(Window):
		pcID = Button.Value
		if pcID > GemRB.GetPartySize():
			Button.SetVisible(False)
		elif pc and pcID != pc and GemRB.GetView("WIN_STORE") and GemRB.GetView("WIN_INV"):
			# opened a bag in inventory
			Button.SetVisible(False)
		elif GemRB.GetPlayerStat(pcID, IE_STATE_ID) & STATE_DEAD and GemRB.GetView("WIN_STORE") and not GemRB.GetView("WINHEAL"):
			# dead pcs are hidden in all stores but temples
			Button.SetVisible(False)
		else:
			EnablePortrait(Button)

	# hide the extra portraits (7+) of members that left
	for i in range(max(6, GemRB.GetPartySize()), MAX_PARTY_SIZE):
		Button = Window.GetControl (1000 + i)
		if Button:
			Button.SetVisible(False)

	return

def SnapPortraitWindow (snap):
	"""Moves the window close to the "top window"."""

	global OriginalH

	Window = GemRB.GetView ("PORTWIN")
	if not Window:
		return

	screenW = GemRB.GetSystemVariable (SV_WIDTH)
	screenH = GemRB.GetSystemVariable (SV_HEIGHT)

	# snap or unsnap, so the portraits are closer to original positions
	portWinFrame = Window.GetFrame ()
	if snap:
		# make adjacent, vertically center if needed; resize first if there's space?
		topWin = GemRB.GetView ("WIN_TOP")
		if not topWin:
			return

		topWinFrame = topWin.GetFrame ()
		newX = topWinFrame["x"] + topWinFrame["w"]
		newY = portWinFrame["y"]
		newH = portWinFrame["h"]
		OriginalH = portWinFrame["h"]

		# is there empty space on the portrait window? Just ignore the potential bottom buttons
		portButton = Window.GetControl (0)
		pbFrame = portButton.GetFrame ()
		space = portWinFrame["h"] - 10 - (pbFrame["h"] + 5) * max(6, GemRB.GetPartySize ())
		if space > portWinFrame["y"] - topWinFrame["y"]:
			# don't push the last portraits of bigger parties off the screen
			newY = min(topWinFrame["y"], screenH - (portWinFrame["h"] - space))
		# to resize instead:
		# FIXME: shrinking the height cuts the window from the top, not the bottom
		# 	newH = portWinFrame["h"] - space
		# 	newY = (screenH - newH) // 2
		Window.SetFrame ({ 'x': newX, 'y': newY, 'h': newH, 'w': portWinFrame["w"] })
	else:
		# restore to right border
		try:
			Window.SetFrame ({ 'x': 0, 'y': 0, 'h': OriginalH, 'w': portWinFrame["w"] })
			Window.SetPos (screenW - portWinFrame["w"], (screenH - OriginalH) // 2)
		except NameError:
			pass # somehow we unsnapped without first snapping
