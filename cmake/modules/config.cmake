# SPDX-FileCopyrightText: 2014 Contributors to the GemRB project <https://gemrb.org>
#
# SPDX-License-Identifier: GPL-2.0-or-later

# - Build a config.h file
# 

ADD_DEFINITIONS("-DHAVE_CONFIG_H")

#Platform checks
INCLUDE (CheckTypeSize)
CHECK_TYPE_SIZE("uint64_t" HAVE_UINT64_T)

INCLUDE (CheckFunctionExists)
CHECK_FUNCTION_EXISTS("setenv" HAVE_SETENV)
CHECK_FUNCTION_EXISTS("realpath" HAVE_REALPATH)
CHECK_FUNCTION_EXISTS("mmap" HAVE_MMAP)
CHECK_FUNCTION_EXISTS("_aligned_malloc" HAVE_ALIGNED_MALLOC)
CHECK_FUNCTION_EXISTS("memalign" HAVE_MEMALIGN)
CHECK_FUNCTION_EXISTS("posix_memalign" HAVE_POSIX_MEMALIGN)

# MSVC defines ldexpf inline in math.h, so a plain link check can't find it
# FreeBSD has it only in libm, which a C test program is not linked with by default
INCLUDE (CheckSymbolExists)
INCLUDE (CMakePushCheckState)
CMAKE_PUSH_CHECK_STATE()
FIND_LIBRARY(MATH_LIBRARY m)
IF(MATH_LIBRARY)
	LIST(APPEND CMAKE_REQUIRED_LIBRARIES ${MATH_LIBRARY})
ENDIF()
CHECK_SYMBOL_EXISTS("ldexpf" "math.h" HAVE_LDEXPF)
CMAKE_POP_CHECK_STATE()

INCLUDE(CheckIncludeFiles)
CHECK_INCLUDE_FILES("unistd.h" HAVE_UNISTD_H)
CHECK_INCLUDE_FILES("langinfo.h" HAVE_LANGINFO_H)

IF(HAVE_MMAP OR WIN32)
	SET(SUPPORTS_MEMSTREAM 1)
ENDIF()

INCLUDE(CMakePushCheckState)
CMAKE_PUSH_CHECK_STATE()
IF(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	# CONFIGURE_COMPILER adds -Werror, which would fail a check on a mere warning
	STRING(APPEND CMAKE_REQUIRED_FLAGS " -Wno-error")
ENDIF()

INCLUDE(CheckCXXSourceCompiles)
IS_ATTRIBUTE_SUPPORTED(unused)
IS_ATTRIBUTE_SUPPORTED(warn_unused_result)
IS_ATTRIBUTE_SUPPORTED(flag_enum)

#Unneeded on windows
IF(NOT WIN32)
	CHECK_CXX_SOURCE_COMPILES("typedef void *(* voidvoid)(void);

		void *object = 0;
		voidvoid function;
		function = (voidvoid) object;
		" PERMITS_OBJECT_TO_FUNCTION_CAST)

	IF( NOT PERMITS_OBJECT_TO_FUNCTION_CAST )
		SET(HAVE_FORBIDDEN_OBJECT_TO_FUNCTION_CAST 1)
	ENDIF( NOT PERMITS_OBJECT_TO_FUNCTION_CAST )
ENDIF(NOT WIN32)

CMAKE_POP_CHECK_STATE()

IF(OPENAL_INCLUDE_DIR AND EXISTS "${OPENAL_INCLUDE_DIR}/efx.h")
	SET(HAVE_OPENAL_EFX_H 1)
ENDIF()

CONFIGURE_FILE(${CMAKE_CURRENT_SOURCE_DIR}/cmake/cmake_config.h.in
	${CMAKE_CURRENT_BINARY_DIR}/config.h ESCAPE_QUOTES)
