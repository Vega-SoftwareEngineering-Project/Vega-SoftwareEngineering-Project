#include "profit.hpp"

#include <cmath>
#include <stdexcept>

namespace arbitrage {

RouteResult evaluate_route(const MarketGraph& market, const Cycle& cycle,
                           long double initial_amount)
{
    if (!std::isnormal(initial_amount) || initial_amount <= 0) {
        throw std::invalid_argument("Initial amount must be positive and within the normal long double range");
    }
    const auto weight = cycle_weight(market.graph, cycle);
    const auto relative_profit = std::expm1(-weight);
    const auto factor = std::exp(-weight);
    RouteResult result{cycle, initial_amount, initial_amount * factor,
                       initial_amount * relative_profit, relative_profit * 100,
                       factor, {}};
    result.amounts.reserve(cycle.size() + 1);
    result.amounts.push_back(initial_amount);
    for (const auto id : cycle) {
        const auto amount = result.amounts.back() * effective_rate(market.operations.at(id));
        if (!std::isfinite(amount)) {
            throw std::overflow_error("Intermediate amount is outside the representable range");
        }
        if (!std::isnormal(amount) || amount <= 0) {
            throw std::underflow_error("Intermediate amount is outside the supported range");
        }
        result.amounts.push_back(amount);
    }
    if (!std::isfinite(result.final_amount) || result.final_amount <= 0 ||
        !std::isfinite(result.profit) || !std::isfinite(result.profit_percent) ||
        !std::isfinite(result.factor) || result.factor <= 0) {
        throw std::overflow_error("Route result is outside the representable range");
    }
    if (!std::isnormal(result.final_amount) || !std::isnormal(result.factor) ||
        (weight != 0 && (!std::isnormal(result.profit) || !std::isnormal(result.profit_percent)))) {
        throw std::underflow_error("Route result is outside the supported range");
    }
    return result;
}

}
