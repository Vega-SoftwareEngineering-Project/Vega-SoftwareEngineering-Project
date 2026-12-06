#pragma once

#include <cstddef>
#include <string>

namespace arbitrage {

inline constexpr std::size_t maximum_response_bytes = 1024 * 1024;
std::string http_get(const std::string& url);

}
