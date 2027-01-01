// SPDX-FileCopyrightText: 2022 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef LIGHT_H
#define LIGHT_H

#include "Sprite2D.h"

namespace GemRB {

// brightest in the middle; draw it with BlitFlags::DST, so it lights up what lies below
GEM_EXPORT Holder<Sprite2D> CreateLight(const Size& radii, uint8_t intensity) noexcept;
}

#endif /* LIGHT_H */
