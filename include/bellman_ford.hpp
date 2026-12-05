#pragma once

#include "graph.hpp"

namespace arbitrage {

inline constexpr long double numerical_epsilon = 1e-15L;
using Cycle = std::vector<std::size_t>;

std::vector<Cycle> find_negative_cycles(const Graph& graph);
long double cycle_weight(const Graph& graph, const Cycle& cycle);

}
