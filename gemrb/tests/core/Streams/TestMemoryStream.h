// SPDX-FileCopyrightText: 2027 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef TESTS_TESTMEMORYSTREAM_H
#define TESTS_TESTMEMORYSTREAM_H

#include "Streams/MemoryStream.h"

#include <vector>

namespace GemRB {

// Zero-filled storage for constructing binary fixtures with the engine's stream API.
class TestMemoryStream final : public MemoryStream {
	std::vector<char> buffer;

public:
	TestMemoryStream(const path_t& name, strpos_t length)
		: MemoryStream(name, nullptr, length), buffer(length)
	{
		data = buffer.data();
	}

	~TestMemoryStream() override
	{
		// The vector owns this buffer. MemoryStream normally frees its data.
		data = nullptr;
	}
};

}

#endif
