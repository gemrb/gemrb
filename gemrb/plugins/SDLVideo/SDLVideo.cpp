// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "SDLVideo.h"

#include "Interface.h"
#include "SDLSurfaceDrawing.h"

#include "GUI/GameControl.h"
#include "Video/RLE.h"

using namespace GemRB;

SDLVideoDriver::~SDLVideoDriver(void)
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_VIDEO);
#else
	SDL_QuitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_VIDEO);
#endif
}

int SDLVideoDriver::Init(void)
{
	if (SDL_InitSubSystem(SDL_INIT_VIDEO) == -1) {
		Log(ERROR, "SDLVideo", "InitSubSystem failed: {}", SDL_GetError());
		return GEM_ERROR;
	}
	SDL_ShowCursor(SDL_DISABLE);
	return GEM_OK;
}

int SDLVideoDriver::CreateDriverDisplay(const char* title, bool vsync)
{
	int ret = CreateSDLDisplay(title, vsync);
	scratchBuffer = CreateBuffer(Region(Point(), screenSize), BufferFormat::DISPLAY_ALPHA);
	scratchBuffer->Clear();
	return ret;
}

int SDLVideoDriver::PollEvents()
{
	int ret = GEM_OK;
	SDL_Event currentEvent;

	if (SDL_NumJoysticks() > 0) {
		ProcessAxisMotion();
	}

	while (ret != GEM_ERROR && SDL_PollEvent(&currentEvent)) {
		ret = ProcessEvent(currentEvent);
	}

	return ret;
}

static SDL_Keycode TranslateKeycode(SDLKey sym)
{
	switch (sym) {
		case SDLK_ESCAPE:
			return GEM_ESCAPE;
		case SDLK_END:
		case SDLK_KP1:
			return GEM_END;
		case SDLK_HOME:
		case SDLK_KP7:
			return GEM_HOME;
		case SDLK_UP:
		case SDLK_KP8:
			return GEM_UP;
		case SDLK_DOWN:
		case SDLK_KP2:
			return GEM_DOWN;
		case SDLK_LEFT:
		case SDLK_KP4:
			return GEM_LEFT;
		case SDLK_RIGHT:
		case SDLK_KP6:
			return GEM_RIGHT;
		case SDLK_DELETE:
#if TARGET_OS_IPHONE < 1
			//iOS currently doesn't have a backspace so we use delete.
			//This change should be future proof in the event apple changes the delete key to a backspace.
			return GEM_DELETE;
#endif
		case SDLK_BACKSPACE:
			return GEM_BACKSP;
		case SDLK_RETURN:
		case SDLK_KP_ENTER:
			return GEM_RETURN;
		case SDLK_LALT:
		case SDLK_RALT:
			return GEM_ALT;
		case SDLK_TAB:
			return GEM_TAB;
		case SDLK_PAGEUP:
		case SDLK_KP9:
			return GEM_PGUP;
		case SDLK_PAGEDOWN:
		case SDLK_KP3:
			return GEM_PGDOWN;
		case SDLK_SCROLLOCK:
			return GEM_GRAB;
		case SDLK_F1:
		case SDLK_F2:
		case SDLK_F3:
		case SDLK_F4:
		case SDLK_F5:
		case SDLK_F6:
		case SDLK_F7:
		case SDLK_F8:
		case SDLK_F9:
		case SDLK_F10:
		case SDLK_F11:
		case SDLK_F12:
			//assuming they come sequentially,
			//also, there is no need to ever produce more than 12
			return GEM_FUNCTIONX(1) + sym - SDLK_F1;
		default:
			break;
	}
	return sym;
}

// in cutscenes: disable everything but cursor moves, cheats and console interaction
// and make sure textscreens still work, since they're started by scripts
// mouse moves are exempted only to prevent unexpected warping
// in movies: allow everything, so they can be skipped, subtitles toggled
// also allow to always force quit the engine
static bool BlocksEvents(const SDL_Event& event, int modState)
{
	if (event.type == SDL_MOUSEMOTION || event.type == SDL_QUIT || modState != 0) return false;
	if (core->GetDictionary().Get("AskAndExit", 2) == 1) return false; // asking to quit
	if (!core->InCutSceneMode(false)) return false;
	if (core->IsConsoleWindowOpen() || core->PlayingMovie()) return false;
	// paused during a cutscene, as needed for CI exit textscreen to work
	if (core->IsFreezed()) {
		return false;
	}
	return true;
}

int SDLVideoDriver::ProcessEvent(const SDL_Event& event)
{
	if (!EvntManager)
		return GEM_ERROR;

	// FIXME: technically event.key.keysym.mod should be the mod,
	// but for the mod keys themselves this is 0 and therefore not what GemRB expects
	// int modstate = GetModState(event.key.keysym.mod);
	int modstate = GetModState(SDL_GetModState());
	SDLKey sym = event.key.keysym.sym;
	SDL_Keycode key;
	Event e;
	EventButton btn;

	// eat up events in special circumstances
	if (BlocksEvents(event, modstate)) {
		return GEM_OK;
	}

	/* Loop until there are no events left on the queue */
	switch (event.type) {
			/* Process the appropriate event type */
		case SDL_QUIT:
			/* Quit event originated from outside GemRB so ask the user if we should exit */
			core->AskAndExit();
			return GEM_OK;
		case SDL_KEYUP:
			key = TranslateKeycode(sym);
			if (key != 0) {
				e = EventMgr::CreateKeyEvent(key, false, modstate);
				EvntManager->DispatchEvent(std::move(e));
			}
			break;
		case SDL_KEYDOWN:
			// reenable special numpad keys unless numlock is off
			if (SDL_GetModState() & KMOD_NUM) {
				switch (sym) {
					case SDLK_KP1:
						sym = SDLK_1;
						break;
					case SDLK_KP2:
						sym = SDLK_2;
						break;
					case SDLK_KP3:
						sym = SDLK_3;
						break;
					case SDLK_KP4:
						sym = SDLK_4;
						break;
					case SDLK_KP5:
						sym = SDLK_5;
						break;
					case SDLK_KP6:
						sym = SDLK_6;
						break;
					case SDLK_KP7:
						sym = SDLK_7;
						break;
					case SDLK_KP8:
						sym = SDLK_8;
						break;
					case SDLK_KP9:
						sym = SDLK_9;
						break;
					default:
						break;
				}
			}
			key = TranslateKeycode(sym);

			e = EventMgr::CreateKeyEvent(key, true, modstate);
			if (e.keyboard.character) {
				if (InTextInput() && modstate == 0) {
					return GEM_OK;
				}
#if SDL_VERSION_ATLEAST(1, 3, 0)
				e.keyboard.character = sym;
#else
				e.keyboard.character = event.key.keysym.unicode;
#endif
			}

			EvntManager->DispatchEvent(std::move(e));
			break;
		case SDL_MOUSEMOTION:
			if (SDL_NumJoysticks() > 0) {
				gamepadControl.SetGamepadPosition(event.motion.x, event.motion.y);
			}
			e = EventMgr::CreateMouseMotionEvent(Point(event.motion.x, event.motion.y), modstate);
			EvntManager->DispatchEvent(std::move(e));
			break;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			btn = SDL_BUTTON(event.button.button);
			if (btn) {
				// it has been observed that multibutton mice can
				// result in 0 for some of their extra buttons
				// on at least some platforms
				bool down = (event.type == SDL_MOUSEBUTTONDOWN) ? true : false;
				Point p(event.button.x, event.button.y);
				e = EventMgr::CreateMouseBtnEvent(p, btn, down, modstate);
				EvntManager->DispatchEvent(std::move(e));
			}
			break;
		default:
			break;
	}

#if !SDL_VERSION_ATLEAST(1, 3, 0)
	if (core->config.GamepadSupport) {
		// SDL 1.x only: handle joystick events directly.
		// In SDL2, the Game Controller API events (SDL_CONTROLLERBUTTON*, SDL_CONTROLLERAXISMOTION)
		// are handled by SDL20VideoDriver::ProcessEvent, and SDL also generates duplicate
		// SDL_JOY* events that must be ignored to avoid double-dispatch.
		switch (event.type) {
			case SDL_JOYAXISMOTION:
				gamepadControl.HandleAxisEvent(event.jaxis.axis, event.jaxis.value);
				break;
			case SDL_JOYBUTTONDOWN:
			case SDL_JOYBUTTONUP:
				if (core->config.GamepadSupport == 2) break;
				btn = EventButton(event.jbutton.button);
				e = EventMgr::CreateControllerButtonEvent(btn, event.type == SDL_JOYBUTTONDOWN);
				EvntManager->DispatchEvent(std::move(e));
				break;
			default:
				break;
		}
	}
#endif

	return GEM_OK;
}

// Scroll as far as the right stick is pushed: the map, or what's under the pointer when a window has taken over
void SDLVideoDriver::ScrollWithStick(float seconds)
{
	auto deflection = [this](int16_t value) {
		const float range = 32767.f - gamepadControl.deadZoneR;
		const float pushed = Clamp((std::abs(static_cast<float>(value)) - gamepadControl.deadZoneR) / range, 0.f, 1.f);
		// gentler near the center
		return value < 0 ? -pushed * pushed : pushed * pushed;
	};
	const float x = deflection(gamepadControl.xAxisRValue);
	const float y = deflection(gamepadControl.yAxisRValue);
	if (x == 0 && y == 0) {
		gamepadControl.scrollRestX = 0;
		gamepadControl.scrollRestY = 0;
		gamepadControl.scrollRestList = 0;
		return;
	}

	GameControl* gc = core->GetGameControl();
	if (gc && gc->IsReceivingEvents()) {
		// the default of 64 crosses a 640 pixel wide view in about half a second
		const float speed = core->GetDictionary().Get("Keyboard Scroll Speed", 64) * 18.f * seconds;
		gamepadControl.scrollRestX += x * speed;
		gamepadControl.scrollRestY += y * speed;
		const Point step(static_cast<int>(gamepadControl.scrollRestX), static_cast<int>(gamepadControl.scrollRestY));
		gamepadControl.scrollRestX -= step.x;
		gamepadControl.scrollRestY -= step.y;
		if (!step.IsZero()) {
			gc->Scroll(step);
		}
		return;
	}

	gamepadControl.scrollRestList += y * 12.f * seconds;
	const int steps = static_cast<int>(gamepadControl.scrollRestList);
	gamepadControl.scrollRestList -= steps;
	for (int i = 0; i < std::abs(steps); ++i) {
		EvntManager->DispatchEvent(EventMgr::CreateMouseWheelEvent(Point(0, steps > 0 ? -1 : 1)));
	}
}

void SDLVideoDriver::ProcessAxisMotion()
{
	uint32_t currentTime = GetMilliseconds();
	uint32_t deltaTime = currentTime - gamepadControl.lastAxisMovementTime;
	gamepadControl.lastAxisMovementTime = currentTime;

	// something else (eg. gptokeyb) already turns the rest of the controller into a mouse and keyboard
	if (core->config.GamepadSupport == 2) {
		ScrollWithStick(std::min(deltaTime / 1000.f, 0.1f));
		return;
	}

	// 1) cursor movement
	const int16_t xAxisLSign = (gamepadControl.xAxisLValue > gamepadControl.deadZoneL) - (gamepadControl.xAxisLValue < gamepadControl.deadZoneL);
	const int16_t yAxisLSign = (gamepadControl.yAxisLValue > gamepadControl.deadZoneL) - (gamepadControl.yAxisLValue < gamepadControl.deadZoneL);
	if (xAxisLSign != 0 || yAxisLSign != 0) {
		const float dtSeconds = deltaTime / 1000.f;
		const auto xDelta = pow(abs(gamepadControl.xAxisLValue), gamepadControl.joyPointerAccel) * xAxisLSign * dtSeconds * gamepadControl.GetPointerSpeed();
		const auto yDelta = pow(abs(gamepadControl.yAxisLValue), gamepadControl.joyPointerAccel) * yAxisLSign * dtSeconds * gamepadControl.GetPointerSpeed();
		gamepadControl.xAxisFloatPos += xDelta;
		gamepadControl.yAxisFloatPos += yDelta;

		gamepadControl.xAxisFloatPos = Clamp(gamepadControl.xAxisFloatPos, 0.0F, static_cast<float>(GetScreenSize().w));
		gamepadControl.yAxisFloatPos = Clamp(gamepadControl.yAxisFloatPos, 0.0F, static_cast<float>(GetScreenSize().h));

		Event e = EventMgr::CreateMouseMotionEvent(Point(static_cast<int>(gamepadControl.xAxisFloatPos), static_cast<int>(gamepadControl.yAxisFloatPos)));
		EvntManager->DispatchEvent(std::move(e));
	}

	// 2) map scroll - send key down/up events for scroll keys on axis value transitions
	const bool wantRight = gamepadControl.xAxisRValue > 0;
	const bool wantLeft = gamepadControl.xAxisRValue < 0;
	const bool wantDown = gamepadControl.yAxisRValue > 0;
	const bool wantUp = gamepadControl.yAxisRValue < 0;

	if (gamepadControl.gamepadScrollRightKeyPressed && !wantRight) {
		gamepadControl.gamepadScrollRightKeyPressed = false;
		auto e = EventMgr::CreateKeyEvent(GEM_RIGHT, false, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
	if (gamepadControl.gamepadScrollLeftKeyPressed && !wantLeft) {
		gamepadControl.gamepadScrollLeftKeyPressed = false;
		auto e = EventMgr::CreateKeyEvent(GEM_LEFT, false, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
	if (gamepadControl.gamepadScrollDownKeyPressed && !wantDown) {
		gamepadControl.gamepadScrollDownKeyPressed = false;
		auto e = EventMgr::CreateKeyEvent(GEM_DOWN, false, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
	if (gamepadControl.gamepadScrollUpKeyPressed && !wantUp) {
		gamepadControl.gamepadScrollUpKeyPressed = false;
		auto e = EventMgr::CreateKeyEvent(GEM_UP, false, 0);
		EvntManager->DispatchEvent(std::move(e));
	}

	if (wantRight && !gamepadControl.gamepadScrollRightKeyPressed) {
		gamepadControl.gamepadScrollRightKeyPressed = true;
		auto e = EventMgr::CreateKeyEvent(GEM_RIGHT, true, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
	if (wantLeft && !gamepadControl.gamepadScrollLeftKeyPressed) {
		gamepadControl.gamepadScrollLeftKeyPressed = true;
		auto e = EventMgr::CreateKeyEvent(GEM_LEFT, true, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
	if (wantDown && !gamepadControl.gamepadScrollDownKeyPressed) {
		gamepadControl.gamepadScrollDownKeyPressed = true;
		auto e = EventMgr::CreateKeyEvent(GEM_DOWN, true, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
	if (wantUp && !gamepadControl.gamepadScrollUpKeyPressed) {
		gamepadControl.gamepadScrollUpKeyPressed = true;
		auto e = EventMgr::CreateKeyEvent(GEM_UP, true, 0);
		EvntManager->DispatchEvent(std::move(e));
	}
}

void SDLVideoDriver::ConfigurePointer(int pointerSpeed, int pointerAccel, int deadZoneL, int deadZoneR)
{
	gamepadControl.ConfigurePointer(pointerSpeed, pointerAccel, deadZoneL, deadZoneR);
}

Holder<Sprite2D> SDLVideoDriver::CreateSprite(const Region& rgn, void* pixels, const PixelFormat& fmt)
{
	if (fmt.RLE) {
		// Decode RLE for every backend
		void* newpixels = DecodeRLEData(static_cast<uint8_t*>(pixels), rgn.size, fmt.ColorKey);
		free(pixels);
		PixelFormat newfmt = fmt;
		newfmt.RLE = false;
		return MakeHolder<sprite_t>(rgn, newpixels, newfmt);
	}
	return MakeHolder<sprite_t>(rgn, pixels, fmt);
}

void SDLVideoDriver::BlitSprite(const Holder<Sprite2D>& spr, const Region& src, Region dst,
				BlitFlags flags, Color tint)
{
	dst.x -= spr->Frame.x;
	dst.y -= spr->Frame.y;
	BlitSpriteClipped(spr, src, dst, flags, &tint);
}

void SDLVideoDriver::BlitGameSprite(const Holder<Sprite2D>& spr, const Point& p,
				    BlitFlags flags, Color tint)
{
	Region srect(Point(0, 0), spr->Frame.size);
	Region drect = Region(p - spr->Frame.origin, spr->Frame.size);
	BlitSpriteClipped(spr, std::move(srect), drect, flags, &tint);
}

Region SDLVideoDriver::CurrentRenderClip() const
{
	Region bufferRegion(Point(), drawingBuffer->Size());
	return screenClip.Intersect(bufferRegion);
}

// TODO: obviously, DrawEllipseImp, and DrawCircleSegmentsImp are NOT SDL implementations,
// so they could simply be implemented in Video
// I've opted to keep the Imp indirection in case we wish to utilize shaders in the future

void SDLVideoDriver::DrawEllipseImp(const Region& rect, const Color& color, BlitFlags flags)
{
	const std::vector<BasePoint> points = PlotEllipse(rect);
	DrawPoints(points, color, flags);
}

void SDLVideoDriver::DrawCircleImp(const Point& origin, uint16_t r, const Color& color, BlitFlags flags)
{
	const std::vector<BasePoint> points = PlotCircle(origin, r, 0xff);
	DrawPoints(points, color, flags);
}

void SDLVideoDriver::BlitSpriteClipped(const Holder<Sprite2D>& spr, Region src, const Region& dst, BlitFlags flags, const Color* tint)
{
#if SDL_VERSION_ATLEAST(1, 3, 0)
	// in SDL2 SDL_RenderCopyEx will flip the src rect internally if BlitFlags::MIRRORX or BlitFlags::MIRRORY is set
	// instead of doing this and then reversing it in that case only for SDL to reverse it yet again
	// lets just not worry about clipping on SDL2. the backends handle all of that for us unlike with SDL 1 where we
	// might walk off a memory buffer; we have no danger of that in SDL 2.
	// This fixes bizarre clipping issues when a "flipped" sprite is partially offscreen
	// we still will clip with screenClip later so no worries there
	// we still want to do the clipping for the purposes of avoiding calls to BlitSpriteNativeClipped where
	// expensive calls to SDLSurfaceSprite2D::RenderWithFlags may take place
	Region originalSrc = src;
#endif
	// FIXME?: srect isn't verified
	Region dclipped = ClippedDrawingRect(dst);
	int trim = dst.h - dclipped.h;
	if (trim) {
		src.h -= trim;
		if (dclipped.y > dst.y) { // top clipped
			src.y += trim;
		} // already have appropriate y for bottom clip
	}
	trim = dst.w - dclipped.w;
	if (trim) {
		src.w -= trim;
		if (dclipped.x > dst.x) { // left clipped
			src.x += trim;
		}
	} // already have appropriate y for right clip

	if (dclipped.size.IsInvalid() || src.size.IsInvalid()) {
		return;
	}

	assert(dclipped.w == src.w && dclipped.h == src.h);

#if SDL_VERSION_ATLEAST(1, 3, 0)
	dclipped = dst;
	src = originalSrc;
#endif

	if (spr->renderFlags & BlitFlags::MIRRORX) {
		flags ^= BlitFlags::MIRRORX;
	}

	if (spr->renderFlags & BlitFlags::MIRRORY) {
		flags ^= BlitFlags::MIRRORY;
	}

	flags |= spr->renderFlags & BlitFlags::BLEND_MASK;

	if (!spr->HasTransparency()) {
		flags &= ~BlitFlags::BLENDED;
	}

	auto pal = spr->GetPalette();
	Color ck = ColorBlack;
	if (flags & (BlitFlags::ONE_MINUS_DST | BlitFlags::DST | BlitFlags::SRC)) {
		// FIXME: this is a hack. the video driver just needs to be able to ignore the color key during any blending
		if (pal) {
			ck = pal->GetColorAt(0);
			if (ck != ColorBlack) {
				pal->SetColor(0, ColorBlack);
			}
		}
	}

	if (spr->Format().RLE) {
		BlitSpriteRLEClipped(spr, src, dclipped, flags, tint);
	} else {
		const sprite_t* native = static_cast<const sprite_t*>(spr.get());
		BlitSpriteNativeClipped(native, src, dclipped, flags, reinterpret_cast<const SDL_Color*>(tint));
	}

	if (ck != ColorBlack) {
		pal->SetColor(0, ck);
	}
}

// static class methods

bool SDLVideoDriver::SetSurfacePalette(SDL_Surface* surf, const SDL_Color* pal, int numcolors)
{
	if (pal) {
#if SDL_VERSION_ATLEAST(1, 3, 0)
		return SDL_SetPaletteColors(surf->format->palette, pal, 0, numcolors) == 0;
#else
		// const_cast because SDL doesn't alter this and we want our interface to be const correct
		return SDL_SetPalette(surf, SDL_LOGPAL, const_cast<SDL_Color*>(pal), 0, numcolors);
#endif
	}
	return -1;
}
