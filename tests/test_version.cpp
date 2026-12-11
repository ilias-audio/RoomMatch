#include <doctest.h>

#include <ostream>   // MSVC: doctest prints a failed string_view comparison through std::ostream
#include <string_view>

#include "roommatch/version.hpp"

TEST_CASE ("core reports the project version")
{
    CHECK (std::string_view (roommatch::versionString()) == RM_EXPECTED_VERSION);
}
