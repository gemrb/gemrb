// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "GUI/Button.h"

#include "defsounds.h"

#include "Interface.h"

#include "GUI/EventMgr.h"
#include "GUI/Window.h"

#include <algorithm>
#include <utility>

namespace GemRB {

Button::Button(const Region& frame)
	: Control(frame)
{
	ControlType = IE_GUI_BUTTON;

	SetFont(core->GetButtonFont());
	SetFlags(IE_GUI_BUTTON_NORMAL, BitOp::OR);
}

Button::~Button()
{
	SetAnimation(nullptr);
	SetImage(ButtonImage::None, nullptr);
	ClearPictureList();

	if (hotKey.global) {
		UnregisterHotKey();
	}
	UnregisterAltHotKey();
}

void Button::UnregisterAltHotKey()
{
	if (altHotKey) {
		EventMgr::UnRegisterHotKeyCallback(altHotKey.id, altHotKey.key, altHotKey.mod);
		altHotKey = HotKey();
	}
}

bool Button::SetAltHotKey(KeyboardKey key)
{
	UnregisterAltHotKey();

	if (key == 0) {
		return true;
	}

	const auto callback = METHOD_CALLBACK(&Button::HandleHotKey, this);
	altHotKey.id = EventMgr::RegisterHotKeyCallback(callback, key, 0);
	if (!altHotKey.id) {
		return false;
	}
	altHotKey.key = key;
	altHotKey.global = true;
	return true;
}

void Button::UnregisterHotKey()
{
	if (hotKey) {
		if (hotKey.global) {
			EventMgr::UnRegisterHotKeyCallback(hotKey.id, hotKey.key, hotKey.mod);
		} else {
			window->UnRegisterHotKeyCallback(hotKey.id, hotKey.key);
		}
		hotKey = HotKey();
	}
}

/** Sets the 'type' Image of the Button to 'img'.
 see 'BUTTON_IMAGE_TYPE' */
void Button::SetImage(ButtonImage type, Holder<Sprite2D> img)
{
	if (type == ButtonImage::None) {
		for (auto& buttonImage : buttonImages) {
			buttonImage = nullptr;
		}
		flags &= IE_GUI_BUTTON_NO_IMAGE;
	} else {
		buttonImages[type] = std::move(img);
		/*
		 currently IE_GUI_BUTTON_NO_IMAGE cannot be inferred from the presence or lack of images
		 leaving this here commented out in case it may be useful in the future.

		if (img) {
			Flags &= ~IE_GUI_BUTTON_NO_IMAGE;
		} else {
			// check if we should set IE_GUI_BUTTON_NO_IMAGE

			int i=0;
			for (; i < BUTTON_IMAGE_TYPE::None; i++) {
				if (buttonImages[i] != NULL) {
					break;
				}
			}
			if (i == BUTTON_IMAGE_TYPE::None) {
				// we made it to the end of the list without breaking so we have no images
				Flags &= IE_GUI_BUTTON_NO_IMAGE;
			}
		}*/
	}
	MarkDirty();
}

void Button::WillDraw(const Region& /*drawFrame*/, const Region& /*clip*/)
{
	if (animation && animation->HasEnded()) {
		auto sprite = animation->Current();
		SetAnimation(nullptr);
		SetPicture(std::move(sprite));
		PerformAction(Action::EndReached);
	}
}

void Button::DidDraw(const Region& /*drawFrame*/, const Region& /*clip*/)
{
	tick_t time = GetMilliseconds();
	if (overlayAnim) {
		overlayAnim.Next(time);
	}
	if (animation) {
		animation->Next(time);
	}
}

/** Draws the Control on the Output Display */
void Button::DrawSelf(const Region& rgn, const Region& /*clip*/)
{
	// base blit flags
	BlitFlags bf = BlitFlags::NONE;
	bool sepiaPic = false;
	if (IsDisabled()) {
		if (core->HasFeature(GFFlags::GREY_DISABLED_CONTROLS)) {
			bf |= BlitFlags::GREY;
		} else {
			sepiaPic = true;
		}
	}

	// Button image
	if (!(flags & IE_GUI_BUTTON_NO_IMAGE)) {
		Holder<Sprite2D> Image;

		switch (ButtonState) {
			case State::FAKEPRESSED:
			case State::PRESSED:
				Image = buttonImages[ButtonImage::Pressed];
				break;
			case State::SELECTED:
				Image = buttonImages[ButtonImage::Selected];
				break;
			case State::DISABLED:
			case State::FAKEDISABLED:
				Image = buttonImages[ButtonImage::Disabled];
				break;
			default:
				Image = buttonImages[ButtonImage::Unpressed];
				break;
		}
		BlitFlags bf2 = flags & IE_GUI_BUTTON_SHADE_BASE ? BlitFlags::HALFTRANS : BlitFlags::NONE;
		if (Image) {
			VideoDriver->BlitSprite(Image, rgn.origin, nullptr, bf | bf2);
		}
	}

	if (ButtonState == State::PRESSED) {
		//shift the writing/border a bit
		rgn.x += PushOffset.x;
		rgn.y += PushOffset.y;
	}

	// Button picture
	Point picPos;
	if (Picture && (flags & IE_GUI_BUTTON_PICTURE)) {
		// Picture is drawn centered
		picPos.x = (rgn.w / 2) - (Picture->Frame.w / 2) + rgn.x;
		picPos.y = (rgn.h / 2) - (Picture->Frame.h / 2) + rgn.y;
		if (flags & IE_GUI_BUTTON_HORIZONTAL) {
			picPos += Picture->Frame.origin;

			// Clipping: 0 = overlay over full button, 1 = no overlay
			int overlayHeight = Picture->Frame.h * (1.0 - Clipping);
			if (overlayHeight < 0)
				overlayHeight = 0;
			if (overlayHeight >= Picture->Frame.h)
				overlayHeight = Picture->Frame.h;
			int buttonHeight = Picture->Frame.h - overlayHeight;

			if (overlayHeight) {
				// TODO: Add an option to add BlitFlags::GREY to the flags
				const Color& col = overlayAnim.Current();
				VideoDriver->BlitGameSprite(Picture, picPos, BlitFlags::COLOR_MOD, col);
			}

			Region rb = Region(picPos.x, picPos.y, Picture->Frame.w, buttonHeight);
			VideoDriver->BlitSprite(Picture, rb.origin, &rb, bf);
		} else {
			Region r(picPos.x, picPos.y, (Picture->Frame.w * Clipping), Picture->Frame.h);
			if (sepiaPic) bf |= BlitFlags::SEPIA;
			VideoDriver->BlitSprite(Picture, Picture->Frame.origin + r.origin, &r, bf);
		}
	}

	// Button animation
	if (animation) {
		auto AnimPicture = animation->Current();
		int xOffs = (frame.w / 2) - (AnimPicture->Frame.w / 2);
		int yOffs = (frame.h / 2) - (AnimPicture->Frame.h / 2);
		Region r(rgn.x + xOffs, rgn.y + yOffs, int(AnimPicture->Frame.w * Clipping), AnimPicture->Frame.h);

		BlitFlags bf2 = bool(animation->flags & Animation::Flags::BlendBlack) ? BlitFlags::ONE_MINUS_DST : BlitFlags::BLENDED;
		if (flags & IE_GUI_BUTTON_CENTER_PICTURES) {
			VideoDriver->BlitSprite(AnimPicture, r.origin + AnimPicture->Frame.origin, &r, bf2);
		} else {
			VideoDriver->BlitSprite(AnimPicture, r.origin, &r, bf2);
		}
	}

	// Composite pictures (paperdolls/description icons)
	if (!PictureList.empty() && (flags & IE_GUI_BUTTON_PICTURE)) {
		auto iter = PictureList.begin();
		Point offset;
		if (flags & IE_GUI_BUTTON_CENTER_PICTURES) {
			// Center the hotspots of all pictures
			offset.x = frame.w / 2;
			offset.y = frame.h / 2;
		} else if (flags & IE_GUI_BUTTON_BG1_PAPERDOLL) {
			// Display as-is
		} else {
			// Center the first picture, and align the rest to that
			offset.x = frame.w / 2 - (*iter)->Frame.w / 2 + (*iter)->Frame.x;
			offset.y = frame.h / 2 - (*iter)->Frame.h / 2 + (*iter)->Frame.y;
		}

		BlitFlags blitFlags = BlitFlags::NONE;
		if (flags & IE_GUI_BUTTON_HORIZONTAL) {
			blitFlags = BlitFlags::HALFTRANS;
		}
		for (; iter != PictureList.end(); ++iter) {
			VideoDriver->BlitSprite(*iter, rgn.origin + offset, nullptr, blitFlags);
		}
	}

	// Button label
	DrawLabel(rgn);

	if (!(flags & IE_GUI_BUTTON_NO_IMAGE)) {
		for (const ButtonBorder& border : borders) {
			if (!border.enabled) continue;

			const Region& frRect = border.rect;
			Region r = Region(rgn.origin + frRect.origin, frRect.size);
			if (pulseBorder && !border.filled) {
				Color mix = GlobalColorCycle.Blend(ColorWhite, border.color);
				VideoDriver->DrawRect(r, mix, border.filled, BlitFlags::BLENDED);
			} else {
				VideoDriver->DrawRect(r, border.color, border.filled, BlitFlags::BLENDED);
			}
		}
	}
}

void Button::DrawLabel(const Region& rgn) const
{
	if (!hasText) {
		return;
	}

	// luckily there's no button which sinks when selected AND has a text label
	ieByte align = 0;
	if (flags & IE_GUI_BUTTON_ALIGN_LEFT) {
		align |= IE_FONT_ALIGN_LEFT;
	} else if (flags & IE_GUI_BUTTON_ALIGN_RIGHT) {
		align |= IE_FONT_ALIGN_RIGHT;
	} else {
		align |= IE_FONT_ALIGN_CENTER;
	}

	if (flags & IE_GUI_BUTTON_ALIGN_TOP) {
		align |= IE_FONT_ALIGN_TOP;
	} else if (flags & IE_GUI_BUTTON_ALIGN_BOTTOM) {
		align |= IE_FONT_ALIGN_BOTTOM;
	} else {
		align |= IE_FONT_ALIGN_MIDDLE;
	}

	Region r = rgn;
	if ((flags & (IE_GUI_BUTTON_PICTURE | IE_GUI_BUTTON_ANCHOR)) == (IE_GUI_BUTTON_PICTURE | IE_GUI_BUTTON_ANCHOR)) {
		// reuse mostly unused Anchor system to finetune label placement per-game via python
		// unlike the original anchors, these are used as offsets from the aligned-to side (relative anchors)
		// values are set only in an unused file and bg2 journal, where it is not used with a picture
		// nobody sets the anchor flags bit, so it doesn't come into play
		if (flags & IE_GUI_BUTTON_ALIGN_LEFT) {
			r.x += Anchor.x;
			r.w -= Anchor.x;
		} else if (align & IE_FONT_ALIGN_RIGHT) {
			r.w -= Anchor.x;
		}
		if (align & IE_FONT_ALIGN_TOP) {
			r.y += Anchor.y;
			r.h -= Anchor.y;
		} else if (align & IE_FONT_ALIGN_BOTTOM) {
			r.h -= Anchor.y;
		}
	} else if (flags & IE_GUI_BUTTON_ANCHOR) {
		r.x += Anchor.x;
		r.y += Anchor.y;
		r.w -= Anchor.x;
		r.h -= Anchor.y;
	} else {
		Font::StringSizeMetrics metrics { r.size, 0, 0, false };
		font->StringSize(Text, &metrics);

		if (metrics.numLines == 1 && (IE_GUI_BUTTON_ALIGNMENT_FLAGS & flags)) {
			// FIXME: I'm unsure when exactly this adjustment applies...
			// we do know that if a button is multiline it should not have margins
			// I'm actually wondering if we need this at all anymore
			// I suspect its origins predate the fixing of font baseline alignment
			r.ExpandAllSides(-5);
		}
	}

	Color c = textColor;
	if (ButtonState == State::DISABLED || IsDisabled()) {
		c.r *= 0.66;
		c.g *= 0.66;
		c.b *= 0.66;
	}

	Font::PrintColors colors { c, textBGColor };
	font->Print(r, Text, align, colors);
}

/** Sets the Button State */
void Button::SetState(State state, bool setval)
{
	if (state > State::LOCKED_PRESSED) { // If wrong value inserted
		return;
	}

	// FIXME: we should properly consolidate IE_GUI_BUTTON_DISABLED with the view Disabled flag
	SetDisabled(state == State::DISABLED);

	if (ButtonState != state) {
		MarkDirty();
		ButtonState = state;
		if (setval && ButtonState == State::SELECTED) {
			UpdateDictValue();
		}
	}
}

void Button::SetState(State state)
{
	return SetState(state, true);
}

bool Button::IsAnimated() const
{
	if (animation && animation->IsActive()) {
		return true;
	}

	if (overlayAnim) {
		return true;
	}

	if (pulseBorder) {
		return true;
	}

	return false;
}

bool Button::IsOpaque() const
{
	bool opaque = Control::IsOpaque();
	if (!opaque && animation && animation->Current()) {
		auto AnimPicture = animation->Current();
		opaque = !AnimPicture->HasTransparency();
	}
	if (!opaque && Picture && !(flags & IE_GUI_BUTTON_NO_IMAGE)) {
		opaque = !Picture->HasTransparency();
	}

	return opaque;
}

void Button::SetBorder(int index, const Region& rgn, const Color& color, bool enabled, bool filled)
{
	if (index >= MAX_NUM_BORDERS)
		return;

	ButtonBorder fr = { rgn, color, filled, enabled };
	borders[index] = std::move(fr);

	MarkDirty();
}

void Button::EnableBorder(int index, bool enabled)
{
	if (index >= MAX_NUM_BORDERS)
		return;

	if (borders[index].enabled != enabled) {
		borders[index].enabled = enabled;
		MarkDirty();
	}
}

void Button::SetFont(Holder<Font> newfont)
{
	font = std::move(newfont);
}

String Button::TooltipText() const
{
	if (IsDisabled() || flags & IE_GUI_BUTTON_NO_TOOLTIP) {
		return u"";
	}

	ieDword showHotkeys = core->GetDictionary().Get("Hotkeys On Tooltips", 0);
	if (showHotkeys && hotKey) {
		String s;
		switch (hotKey.key) {
			// FIXME: these arent localized...
			case GEM_ESCAPE:
				s += u"Esc";
				break;
			case GEM_RETURN:
				s += u"Enter";
				break;
			case GEM_PGUP:
				s += u"PgUp";
				break;
			case GEM_PGDOWN:
				s += u"PgDn";
				break;
			default:
				if (hotKey.key >= GEM_FUNCTIONX(1) && hotKey.key <= GEM_FUNCTIONX(16)) {
					s.push_back(u'F');
					int offset = hotKey.key - GEM_FUNCTIONX(0);
					if (hotKey.key > GEM_FUNCTIONX(9)) {
						s.push_back(u'1');
						offset -= 10;
					}
					s.push_back(u'0' + offset);
				} else {
					s.push_back(towupper(hotKey.key));
				}
				break;
		}
		String tt = ((tooltip.length()) ? tooltip : QueryText());
		tt = (tt.length()) ? std::move(s) + u": " + tt : std::move(s);
		return tt;
	}
	return Control::TooltipText();
}

void Button::CompleteDragOperation(const DragOp& dop)
{
	if (dop.dragView == this) {
		// this was the dragged view
		EnableBorder(1, false);
	}

	Control::CompleteDragOperation(dop);
}

Holder<Sprite2D> Button::DragCursor() const
{
	if (Picture) {
		return Picture;
	}

	return Control::DragCursor();
}

/** Mouse Button Down */
bool Button::OnMouseDown(const MouseEvent& me, unsigned short mod)
{
	ActionKey key(Control::Action::DragDropDest);
	if (core->GetDraggedItem() && !SupportsAction(key)) {
		return true;
	}

	if (me.button == GEM_MB_ACTION) {
		if (ButtonState == State::LOCKED) {
			SetState(State::LOCKED_PRESSED);
			return true;
		}
		SetState(State::PRESSED);
		if (flags & IE_GUI_BUTTON_SOUND) {
			core->GetAudioPlayback().PlayDefaultSound(DS_BUTTON_PRESSED, SFXChannel::GUI);
		}
	}
	return Control::OnMouseDown(me, mod);
}

/** Mouse Button Up */
bool Button::OnMouseUp(const MouseEvent& me, unsigned short mod)
{
	bool drag = core->GetDraggedItem() != NULL;

	if (drag && me.repeats == 1) {
		ActionKey key(Control::Action::DragDropDest);
		if (SupportsAction(key)) {
			return PerformAction(key);
		} else {
			//if something was dropped, but it isn't handled here: it didn't happen
			return false;
		}
	}

	if (ButtonState == State::LOCKED_PRESSED) {
		SetState(State::LOCKED);
	} else if (ButtonState != State::LOCKED) {
		SetState(State::UNPRESSED);
	}

	// not sure why we limit this on checkboxes and radios - perhaps to match the originals?
	if (me.button == GEM_MB_ACTION || !(flags & (IE_GUI_BUTTON_CHECKBOX | IE_GUI_BUTTON_RADIOBUTTON))) {
		DoToggle();
	}
	return Control::OnMouseUp(me, mod);
}

bool Button::OnMouseOver(const MouseEvent& me)
{
	if (ButtonState == State::LOCKED) {
		return true;
	}

	return Control::OnMouseOver(me);
}

void Button::OnMouseEnter(const MouseEvent& me, const DragOp* dop)
{
	Control::OnMouseEnter(me, dop);

	if (IsFocused() && me.ButtonState(GEM_MB_ACTION)) {
		SetState(State::PRESSED);
	}

	for (const ButtonBorder& border : borders) {
		if (border.enabled) {
			pulseBorder = !border.filled;
			MarkDirty();
			break;
		}
	}
}

void Button::OnMouseLeave(const MouseEvent& me, const DragOp* dop)
{
	Control::OnMouseLeave(me, dop);

	if (ButtonState == State::PRESSED && (dop == nullptr || dop->dragView == this)) {
		SetState(State::UNPRESSED);
	}

	if (pulseBorder) {
		pulseBorder = false;
		MarkDirty();
	}
}

/** Sets the Text of the current control */
void Button::SetText(String string)
{
	Text = std::move(string);
	if (Text.length()) {
		if (flags & IE_GUI_BUTTON_LOWERCASE)
			StringToLower(Text);
		else if (flags & IE_GUI_BUTTON_CAPS)
			StringToUpper(Text);
		hasText = true;
	} else {
		hasText = false;
	}
	MarkDirty();
}

BitOp Button::GetDictOp() const noexcept
{
	if (flags & IE_GUI_BUTTON_CHECKBOX) {
		return BitOp::XOR;
	}

	return BitOp::SET;
}

/** Refresh a button from a given radio button group */
void Button::UpdateState(value_t Sum)
{
	if (IsDisabled()) {
		// FIXME: buttons should be able to both be disabled and reflect their state
		return;
	}

	if (flags & IE_GUI_BUTTON_RADIOBUTTON) {
		//radio button, exact value
		State state = Sum == GetValue() ? State::SELECTED : State::UNPRESSED;
		SetState(state);
	} else if (flags & IE_GUI_BUTTON_CHECKBOX) {
		//checkbox, bitvalue
		State state = bool(Sum & GetValue()) ? State::SELECTED : State::UNPRESSED;
		SetState(state, false);
	}
}

void Button::DoToggle()
{
	UpdateDictValue();
}

/** Sets the Picture */
void Button::SetPicture(Holder<Sprite2D> newpic)
{
	ClearPictureList();
	Picture = std::move(newpic);
	if (Picture) {
		// try fitting to width if rescaling is possible, otherwise we automatically crop
		// but don't halve pictures that barely stick out, eg. 32px spell icons in the few 31px wide spellbook slots of bg2
		int minWidth = std::max(1, Picture->Frame.w - frame.w / 10);
		unsigned int ratio = CeilDiv(minWidth, frame.w);
		if (ratio > 1) {
			Holder<Sprite2D> img = VideoDriver->SpriteScaleDown(Picture, ratio);
			Picture = std::move(img);
		}
		flags |= IE_GUI_BUTTON_PICTURE;
	} else {
		flags &= ~IE_GUI_BUTTON_PICTURE;
	}
	MarkDirty();
}

void Button::SetAnimation(Holder<SpriteAnimation> anim)
{
	animation = std::move(anim);

	const auto& key = fmt::format("{}_ANIM", ControlID);
	if (animation) {
		core->GetDictionary().Set(key, true);
	} else {
		core->GetDictionary().Erase(key);
	}

	MarkDirty();
}

/** Clears the list of Pictures */
void Button::ClearPictureList()
{
	PictureList.clear();
	MarkDirty();
}

/** Add picture to the end of the list of Pictures */
void Button::StackPicture(const Holder<Sprite2D>& newPicture)
{
	PictureList.push_back(newPicture);
	MarkDirty();
	flags |= IE_GUI_BUTTON_PICTURE;
}

bool Button::HitTest(const Point& p) const
{
	bool hit = Control::HitTest(p);
	if (hit) {
		// some buttons have hollow Image frame filled w/ Picture
		// some buttons in BG2 are text only (if BAM == 'GUICTRL')
		Holder<Sprite2D> Unpressed = buttonImages[ButtonImage::Unpressed];
		if (Picture || !PictureList.empty() || !Unpressed) return true;
		hit = !Unpressed->IsPixelTransparent(p);
	}
	return hit;
}

// Set palette used for drawing button label in normal state
void Button::SetTextColor(const Color& color, bool bg)
{
	if (bg) {
		textBGColor = color;
	} else {
		textColor = color;
	}
	MarkDirty();
}

void Button::SetHorizontalOverlay(double clip, const Color& src, const Color& dest)
{
	if ((Clipping > clip) || !(flags & IE_GUI_BUTTON_HORIZONTAL)) {
		flags |= IE_GUI_BUTTON_HORIZONTAL;

		overlayAnim = ColorAnimation(src, dest, false);
	}
	Clipping = clip;
	MarkDirty();
}

void Button::SetAnchor(int x, int y)
{
	Anchor = Point(x, y);
}

void Button::SetPushOffset(int x, int y)
{
	PushOffset = Point(x, y);
}

bool Button::SetHotKey(KeyboardKey key, short mod, bool global)
{
	UnregisterHotKey();

	if (key == 0) {
		return true;
	}

	const auto callback = METHOD_CALLBACK(&Button::HandleHotKey, this);
	if (global) {
		hotKey.id = EventMgr::RegisterHotKeyCallback(callback, key, mod);
		if (hotKey.id) {
			hotKey.key = key;
			hotKey.mod = mod;
			hotKey.global = true;
			return true;
		}
	} else {
		hotKey.id = window->RegisterHotKeyCallback(callback, key); // FIXME: this doesn't respect mod param
		if (hotKey.id) {
			hotKey.key = key;
			hotKey.mod = mod;
			return true;
		}
	}
	return false;
}

bool Button::HandleHotKey(const Event& e)
{
	if (IsReceivingEvents() && e.type == Event::KeyDown) {
		// only run once on keypress (or should it be KeyRelease?)
		// we could support both; key down = left mouse down, key up = left mouse up
		DoToggle();
		return PerformAction();
	}
	return false;
}

}
