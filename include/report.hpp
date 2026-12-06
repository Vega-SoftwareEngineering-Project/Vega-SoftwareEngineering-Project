#pragma once

#include "profit.hpp"
#include "live_data.hpp"
#include <ostream>

namespace arbitrage {

void print_report(std::ostream& output, const MarketGraph& market,
                  const std::vector<RouteResult>& routes, long double minimum_percent);
void print_live_snapshot(std::ostream& output, const LiveSnapshot& snapshot,
                         const LiveConfig& config);

}
