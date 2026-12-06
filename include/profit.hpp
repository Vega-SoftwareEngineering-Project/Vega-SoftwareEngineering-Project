#pragma once

#include "bellman_ford.hpp"

namespace arbitrage {

struct RouteResult {
    Cycle cycle;
    long double initial_amount;
    long double final_amount;
    long double profit;
    long double profit_percent;
    long double factor;
    std::vector<long double> amounts;
};

RouteResult evaluate_route(const MarketGraph& market, const Cycle& cycle,
                           long double initial_amount);

}
