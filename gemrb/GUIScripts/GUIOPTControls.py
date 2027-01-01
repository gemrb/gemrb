# SPDX-FileCopyrightText: 2012 Contributors to the GemRB project <https://gemrb.org>
#
# SPDX-License-Identifier: GPL-2.0-or-later

# GUIOPTControls.py - control functions for the GUIOPT winpack:

###################################################

import GemRB
import GameCheck
from GUIDefines import *

###################################################
# strrefs
if GameCheck.IsPST():
	STR_OPT_DONE = 1403
	STR_OPT_CANCEL = 4196
else:
	STR_OPT_DONE = 11973
	STR_OPT_CANCEL = 13727

###################################################
# These functions help to setup controls found
# in Video, Audio, Gameplay, Feedback and Autopause
# options windows

# These controls are usually made from an active
# control (button, slider ...) and a label

# NOTE: make sure handler users also set the strref in them!
def OptSlider (ctlhelp, slider_id, nameID, nameStrRef, variable, action = None, value = 1):
	"""Standard slider for option windows"""

	window = GetWindow ()
	slider = window.GetControl (slider_id)
	helpTA = GemRB.GetView ("OPTHELP")
	slider.SetVarAssoc (variable, value)
	if action:
		slider.OnChange (action)
	else:
		# create an anonymous callback, so we don't need to create a separate function for each string
		slider.OnChange (lambda: helpTA.SetText (ctlhelp))

	OptBuddyLabel (nameID, nameStrRef, ctlhelp, helpTA.Value)
	if HasMouseOver ():
		slider.OnMouseEnter (lambda: helpTA.SetText (ctlhelp))
		slider.OnMouseLeave (lambda: helpTA.SetText (helpTA.Value))

	return slider

def OptDifficultySlider (ctlhelp, slider_id, nameID, nameStrRef):
	"""The difficulty levels go from 1 to 5, but sliders start at 0"""

	GemRB.SetVar ("Difficulty Slider", GemRB.GetVar ("Difficulty Level") - 1)

	def OnChange ():
		GemRB.GetView ("OPTHELP").SetText (ctlhelp)
		GemRB.SetVar ("Difficulty Level", GemRB.GetVar ("Difficulty Slider") + 1)

	return OptSlider (ctlhelp, slider_id, nameID, nameStrRef, "Difficulty Slider", OnChange)

def OptRadio (action, button_id, nameID, variable, value, nameStrRef = None, focusedText = None, defaultText = None):
	"""Standard radio button for option windows"""

	window = GetWindow ()
	button = window.GetControl (button_id)
	button.SetFlags (IE_GUI_BUTTON_RADIOBUTTON, OP_OR)
	button.OnPress (action)
	button.SetVarAssoc (variable, value)
	if GameCheck.IsIWD2():
		button.SetSprites("GBTNOPT4", 0, 0, 1, 2, 3)
	elif GameCheck.IsIWD1() or GameCheck.IsBG1():
		button.SetSprites ("TOGGLE", 0, 0, 1, 3, 2)

	OptBuddyLabel (nameID, nameStrRef, focusedText, defaultText)

	return button

# NOTE: make sure handler users also set the strref in them!
def OptCheckbox (ctlhelp, button_id, nameID, nameStrRef, variable, handler = None, value = 1, forceBuddyText = False):
	"""Standard checkbox for option windows"""

	window = GetWindow ()
	button = window.GetControl (button_id)
	button.SetFlags (IE_GUI_BUTTON_CHECKBOX, OP_OR)
	if variable:
		button.SetVarAssoc (variable, value)

	if GameCheck.IsBG2OrEE (): # checked only in bg2 and bg2ee
		button.SetSprites ("ROUNDBUT", 0, 0, 1, 2, 3)
	elif GameCheck.IsIWD2 ():
		button.SetSprites("GBTNOPT4", 0, 0, 1, 2, 3)
	elif GameCheck.IsIWD1() or GameCheck.IsBG1():
		button.SetSprites ("GMPPARBC", 3, 1, 2, 3, 5)
	elif GameCheck.IsPST ():
		button.SetSprites ("GPERBUT4", 0, 0, 1, 2, 3)

	def callback():
		GemRB.GetView ("OPTHELP").SetText (ctlhelp)

	if handler:
		button.OnPress (handler)
	elif HasMouseOver ():
		button.OnMouseEnter (callback)
	else:
		button.OnPress (callback)

	OptBuddyLabel (nameID, nameStrRef, ctlhelp, GemRB.GetView ("OPTHELP").Value, forceBuddyText)

	return button

def OptButton (action, button_id, button_strref):
	"""Standard subwindow button for option windows"""

	window = GetWindow ()
	button = window.GetControl (button_id)
	button.OnPress (action)
	button.SetText (button_strref)

def OptDone (action, button_id):
	"""Standard `Done' button for option windows"""

	window = GetWindow ()
	button = window.GetControl (button_id)
	button.SetText (STR_OPT_DONE) # Done
	button.OnPress (action)
	button.MakeDefault()

	if GameCheck.IsPST():
		button.SetVarAssoc ("Cancel", 0)

def OptCancel (action, button_id):
	"""Standard `Cancel' button for option windows"""

	window = GetWindow ()
	button = window.GetControl (button_id)
	button.SetText (STR_OPT_CANCEL) # Cancel
	button.OnPress (action)
	button.MakeEscape()

	if GameCheck.IsPST():
		button.SetVarAssoc ("Cancel", 1)

def OptHelpText (text_id, text_strref):
	"""Standard textarea with context help for option windows"""

	window = GetWindow ()
	text = window.GetControl (text_id)
	text.SetText (text_strref)
	text.AddAlias ("OPTHELP", 0, 1)
	text.SetValue (text_strref)
	return text

def OptBuddyLabel (nameID, strRef = None, focusedText = None, defaultText = None, forceText = False):
	if nameID == None:
		return
	window = GetWindow ()
	button = window.GetControl (nameID)

	if GameCheck.IsPST ():
		# change button pictures to cover more space, since we only process mouse
		# events over parts that would have drawn something
		# otherwise only a short part of the title text triggers the description
		button.SetBAM ("GPERBU10", 0, 0)

	button.SetFlags (IE_GUI_BUTTON_NO_IMAGE, OP_SET)
	button.SetState (IE_GUI_BUTTON_LOCKED)
	if strRef and (GameCheck.IsPST () or forceText):
		button.SetText (strRef)
		if GameCheck.IsPST ():
			button.SetFlags (IE_GUI_BUTTON_ALIGN_LEFT, OP_OR)
		else:
			button.SetFlags (IE_GUI_BUTTON_ALIGN_RIGHT, OP_OR)
	help_ta = GemRB.GetView ("OPTHELP")
	if help_ta and HasMouseOver ():
		button.OnMouseEnter (lambda: help_ta.SetText (focusedText))
		button.OnMouseLeave (lambda: help_ta.SetText (defaultText))
	else:
		button.OnPress (lambda: help_ta.SetText (focusedText))

def GetWindow ():
	win = GemRB.GetView ("SUB_WIN", 1)
	return win if win else GemRB.GetView ("SUB_WIN", 0)

def HasMouseOver ():
	return GameCheck.IsPST () or GameCheck.IsIWD2 ()

###################################################
# End of file GUIOPTControls.py
