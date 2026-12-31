// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef SDLVIDEODRIVER_H
#define SDLVIDEODRIVER_H

#include "GamepadControl.h"
#include "SDLSurfaceSprite2D.h"

#include "GUI/EventMgr.h"
#include "Video/Video.h"

#include <vector>

namespace GemRB {

#if SDL_VERSION_ATLEAST(1, 3, 0)
	#define SDL_SRCCOLORKEY    SDL_TRUE
	#define SDL_SRCALPHA       0
	#define SDLKey             SDL_Keycode
	#define SDL_JoyAxisEvent   SDL_ControllerAxisEvent
	#define SDL_JoyButtonEvent SDL_ControllerButtonEvent
	#define SDLK_SCROLLOCK     SDLK_SCROLLLOCK
	#define SDLK_KP1           SDLK_KP_1
	#define SDLK_KP2           SDLK_KP_2
	#define SDLK_KP3           SDLK_KP_3
	#define SDLK_KP4           SDLK_KP_4
	#define SDLK_KP6           SDLK_KP_6
	#define SDLK_KP7           SDLK_KP_7
	#define SDLK_KP8           SDLK_KP_8
	#define SDLK_KP9           SDLK_KP_9
constexpr SDL_Keycode SDLK_KP5 = SDLK_KP_5;
#else
using SDL_Keycode = Sint32;
#endif

inline int GetModState(int modstate)
{
	int value = 0;
	if (modstate & KMOD_SHIFT) value |= GEM_MOD_SHIFT;
	if (modstate & KMOD_CTRL) value |= GEM_MOD_CTRL;
	if (modstate & KMOD_ALT) value |= GEM_MOD_ALT;
	return value;
}

class SDLVideoDriver : public Video {
public:
	SDLVideoDriver() noexcept = default;
	SDLVideoDriver(const SDLVideoDriver&) = delete;
	~SDLVideoDriver() override;
	SDLVideoDriver& operator=(const SDLVideoDriver&) = delete;
	int Init(void) override;

	Holder<Sprite2D> CreateSprite(const Region& rgn, void* pixels, const PixelFormat&) override;

	void BlitSprite(const Holder<Sprite2D>& spr, const Region& src, Region dst,
			BlitFlags flags, Color tint = Color()) override;
	void BlitGameSprite(const Holder<Sprite2D>& spr, const Point& p, BlitFlags flags, Color tint = Color()) override;
	int GetDisplayRefreshRate() const override { return refreshRate; }
	int GetVirtualRefreshCap() const override { return 0; }

protected:
#if SDL_VERSION_ATLEAST(1, 3, 0)
	using vid_buf_t = SDL_Texture;
	using sprite_t = SDLTextureSprite2D;
#else
	using vid_buf_t = SDL_Surface;
	using sprite_t = SDLSurfaceSprite2D;
	using SDL_Point = Point;
#endif
	VideoBufferPtr scratchBuffer; // a buffer that the driver can do with as it pleases for intermediate work
	int refreshRate = 30;
	GamepadControl gamepadControl;

	int CreateDriverDisplay(const char* title, bool vsync) override;

	virtual vid_buf_t* ScratchBuffer() const = 0;
	virtual inline vid_buf_t* CurrentRenderBuffer() const = 0;
	virtual inline vid_buf_t* CurrentStencilBuffer() const = 0;
	Region CurrentRenderClip() const;

	virtual void BlitSpriteRLEClipped(const Holder<Sprite2D>& spr, const Region& src, const Region& dst, BlitFlags flags = BlitFlags::NONE, const Color* tint = NULL) = 0;
	virtual void BlitSpriteNativeClipped(const sprite_t* spr, const Region& src, const Region& dst, BlitFlags flags = BlitFlags::NONE, const SDL_Color* tint = NULL) = 0;
	void BlitSpriteClipped(const Holder<Sprite2D>& spr, Region src, const Region& dst, BlitFlags flags = BlitFlags::NONE, const Color* tint = nullptr);

	int PollEvents() override;
	/* used to process the SDL events dequeued by PollEvents or an arbitrary event from another source.*/
	virtual int ProcessEvent(const SDL_Event& event);
	void Wait(uint32_t w) override { SDL_Delay(w); }

private:
	virtual int CreateSDLDisplay(const char* title, bool vsync) = 0;
	virtual void DrawSDLPoints(const std::vector<SDL_Point>& points, const SDL_Color& color, BlitFlags flags = BlitFlags::NONE) = 0;

	void DrawEllipseImp(const Region& rect, const Color& color, BlitFlags flags) override;
	void DrawCircleImp(const Point& origin, uint16_t r, const Color& color, BlitFlags flags) override;
	void ConfigurePointer(int pointerSpeed, int pointerAccel, int deadZoneL, int deadZoneR) override;
	void ProcessAxisMotion();
	void ScrollWithStick(float seconds);

public:
	// static functions for manipulating surfaces
	static bool SetSurfacePalette(SDL_Surface* surf, const SDL_Color* pal, int numcolors = 256);
};

}

#endif
