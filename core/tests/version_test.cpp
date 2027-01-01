// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/version.h"

#include "test.h"

TEST(version_is_the_cmake_version) { CHECK_EQ(std::string(openpcomm::version()), OPENPCOMM_CMAKE_VERSION); }
