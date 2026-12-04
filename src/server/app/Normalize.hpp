#pragma once

#include <string>
#include <string_view>

namespace bc::app {

std::string normalize(std::string_view s);

std::string_view trim_ascii(std::string_view s);

}  // namespace bc::app
