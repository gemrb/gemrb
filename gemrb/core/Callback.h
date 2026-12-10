// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef CALLBACK_H
#define CALLBACK_H

#include <functional>

#define METHOD_CALLBACK(func_ptr, obj_ptr) std::bind(func_ptr, obj_ptr, std::placeholders::_1)

namespace GemRB {

template<typename R, typename... ARGS>
using Callback = std::function<R(ARGS...)>;

using EventHandler = std::function<void()>;

}

#endif
