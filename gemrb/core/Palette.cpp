// SPDX-FileCopyrightText: 2006 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Palette.h"

#include "Interface.h"

#include <cmath>

namespace GemRB {

Palette::Palette(bool named) noexcept
	: named(named) {}

Palette::Palette(const Color& color, const Color& back) noexcept
	: Palette()
{
	colors[0] = Color(0, 0xff, 0, 0);
	for (size_t i = 1; i < colors.size(); i++) {
		float_t p = i / 255.0f;
		colors[i].r = std::min<int>(back.r * (1 - p) + color.r * p, 255);
		colors[i].g = std::min<int>(back.g * (1 - p) + color.g * p, 255);
		colors[i].b = std::min<int>(back.b * (1 - p) + color.b * p, 255);
		// FIXME: alpha value changed to opaque to fix these palettes on SDL 2
		// I'm not sure if the previous implementation had a purpose, but historically the alpha is ignored in IE
		colors[i].a = 0xff;
	}

	updateVersion();
}

bool Palette::operator==(const Palette& other) const noexcept
{
	return version == other.version;
}

bool Palette::operator!=(const Palette& other) const noexcept
{
	return !(*this == other);
}

Palette::Colors::const_iterator Palette::cbegin() const noexcept
{
	return colors.cbegin();
}

Palette::Colors::const_iterator Palette::cend() const noexcept
{
	return colors.cend();
}

Palette::Colors::const_reference Palette::operator[](size_t pos) const
{
	return GetColorAt(pos);
}

void Palette::SetColor(size_t index, const Color& c)
{
	colors[index] = c;
	updateVersion();
}

void Palette::CopyColors(const Colors& newColors)
{
	std::copy_n(newColors.cbegin(), newColors.size(), colors.begin());
	updateVersion();
}

const Color* Palette::ColorData() const
{
	return colors.data();
}

Palette::Colors::const_reference Palette::GetColorAt(size_t pos) const
{
	return colors[pos];
}

void Palette::SetOpacity(int opacity)
{
	// the first one is never drawn
	for (size_t i = 1; i < colors.size(); ++i) {
		colors[i].a = opacity;
	}
	updateVersion();
}

// This is how the iwds draw magic: each colour is as opaque as it is bright,
// the darkest ones are left out and in iwd2 the brightest ones are solid
void Palette::SetBrightnessAsOpacity()
{
	const bool iwd2 = core->HasFeature(GFFlags::RULES_3ED);
	const int darkest = iwd2 ? 133 : 111;
	const int brightest = iwd2 ? 654 : 765;

	for (size_t i = 1; i < colors.size(); ++i) {
		Color& c = colors[i];
		int brightness = c.r + c.g + c.b;
		if (brightness < darkest) {
			c.a = 0;
		} else if (brightness > brightest) {
			c.a = 255;
		} else {
			c.a = brightness / 3;
		}
	}
	updateVersion();
}

void Palette::TranslucentShadowColor(bool enable)
{
	auto shadowColor = colors[1];
	shadowColor.a = enable ? 128 : 255;
	SetColor(1, shadowColor);
}

Hash Palette::GetVersion() const
{
	return version;
}

bool Palette::IsNamed() const
{
	return named;
}

void Palette::updateVersion()
{
	Hasher hasher;

	for (size_t i = 0; i < colors.size(); ++i) {
		const auto& color = colors[i];
		hasher.Feed(color.Packed());
	}

	version = hasher.GetHash();
}

}
