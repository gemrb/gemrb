// SPDX-FileCopyrightText: 2021 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef PLATFORM_H
#define PLATFORM_H

#ifdef HAVE_CONFIG_H
	#include <config.h>
#endif

#ifdef WIN32
	#include "win32def.h"
#elif defined(HAVE_UNISTD_H)
	#include <unistd.h>
#endif

#ifdef USE_TRACY
	#define TRACY_ENABLE 1
	#include <tracy/Tracy.hpp>
	#define TRACY(x) x
#else
	#define TRACY(x)
#endif

// TODO: remove once fixed, this is excluding build bots that can't bring up a display
#if defined(USE_OPENGL_BACKEND) || (!defined(__APPLE__) && !defined(WIN32))
	#define CAN_RUN_FULL_TESTS 1
#endif

#include <cstddef>

#endif //! PLATFORM_H
