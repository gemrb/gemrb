// SPDX-FileCopyrightText: 2022 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Light.h"

#include "Video/Video.h"

#include <cmath>

namespace GemRB {

Holder<Sprite2D> CreateLight(const Size& radii, uint8_t intensity) noexcept
{
	if (radii.IsInvalid()) return nullptr;

	const Size size(radii.w * 2 - 1, radii.h * 2 - 1);
	const Point center = size.Center();
	uint32_t* px = (uint32_t*) calloc(size.w * size.h, sizeof(uint32_t));

	for (int y = 0; y < size.h; ++y) {
		for (int x = 0; x < size.w; ++x) {
			// by the power of Pythagoras
			float_t distance = std::hypot(float_t(x - center.x) / radii.w, float_t(y - center.y) / radii.h);
			if (distance < 1) {
				px[y * size.w + x] = uint32_t((1 - distance) * intensity) * 0x01010101;
			}
		}
	}

	PixelFormat fmt = PixelFormat::ARGB32Bit();
	return VideoDriver->CreateSprite(Region(center, size), px, fmt);
}

}
