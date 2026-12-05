#pragma once

#include "graph.hpp"
#include <istream>

namespace arbitrage {

long double parse_number(const std::string& value);
std::vector<Operation> read_csv(std::istream& input);
std::vector<Operation> load_csv(const std::string& path);

}
