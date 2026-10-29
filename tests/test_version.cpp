#include <doctest.h>

#include <string_view>

#include "roommatch/version.hpp"

TEST_CASE ("core reports the project version")
{
    CHECK (std::string_view (roommatch::versionString()) == RM_EXPECTED_VERSION);
}
