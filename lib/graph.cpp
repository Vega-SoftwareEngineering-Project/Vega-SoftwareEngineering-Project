#include "graph.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace arbitrage {
namespace {

bool uppercase(char c) { return c >= 'A' && c <= 'Z'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

void validate_vertex(const Vertex& vertex)
{
    const auto& c = vertex.currency;
    if (c.size() < 3 || c.size() > 10 || !uppercase(c.front()) ||
        !std::all_of(c.begin(), c.end(), [](char ch) { return uppercase(ch) || digit(ch); })) {
        throw std::invalid_argument("Currency must match [A-Z][A-Z0-9]{2,9}");
    }
    const auto& e = vertex.exchange;
    if (e.empty() || e.size() > 32 || !std::all_of(e.begin(), e.end(), [](char ch) {
        return uppercase(ch) || (ch >= 'a' && ch <= 'z') || digit(ch) || ch == '_' || ch == '-';
    })) {
        throw std::invalid_argument("Exchange must contain 1..32 ASCII letters, digits, _ or -");
    }
}

}

void validate_operation(const Operation& operation)
{
    validate_vertex(operation.from);
    validate_vertex(operation.to);
    if (!std::isnormal(operation.rate) || operation.rate <= 0) {
        throw std::invalid_argument("Rate must be positive and within the normal long double range");
    }
    if ((operation.fee != 0 && !std::isnormal(operation.fee)) ||
        operation.fee < 0 || operation.fee >= 1) {
        throw std::invalid_argument("Fee must be in [0, 1) and zero or a normal long double");
    }
    if (operation.kind == OperationKind::Exchange) {
        if (operation.from.exchange != operation.to.exchange ||
            operation.from.currency == operation.to.currency) {
            throw std::invalid_argument("Exchange requires different currencies on the same venue");
        }
    } else if (operation.kind == OperationKind::Transfer) {
        if (operation.from.exchange == operation.to.exchange ||
            operation.from.currency != operation.to.currency || operation.rate != 1) {
            throw std::invalid_argument("Transfer requires the same currency, different venues and rate=1");
        }
    } else {
        throw std::invalid_argument("Unknown operation kind");
    }
    const auto rate = effective_rate(operation);
    if (!std::isnormal(rate) || rate <= 0) {
        throw std::invalid_argument("Effective rate is outside the supported range");
    }
}

long double effective_rate(const Operation& operation)
{
    return operation.rate * (1 - operation.fee);
}

MarketGraph build_market_graph(const std::vector<Operation>& operations)
{
    MarketGraph market;
    market.graph.edges.reserve(operations.size());
    market.operations.reserve(operations.size());
    std::map<std::pair<std::string, std::string>, std::size_t> ids;
    std::set<std::pair<std::size_t, std::size_t>> directions;
    const auto vertex_id = [&](const Vertex& vertex) {
        const auto key = std::make_pair(vertex.exchange, vertex.currency);
        const auto inserted = ids.emplace(key, market.vertices.size());
        if (inserted.second) {
            market.vertices.push_back(vertex);
        }
        return inserted.first->second;
    };
    for (const auto& operation : operations) {
        validate_operation(operation);
        const auto from = vertex_id(operation.from);
        const auto to = vertex_id(operation.to);
        if (!directions.emplace(from, to).second) {
            throw std::invalid_argument("Duplicate or contradictory directed operation");
        }
        const auto weight = -std::log(operation.rate) - std::log1p(-operation.fee);
        market.graph.edges.push_back({from, to, weight});
        market.operations.push_back(operation);
    }
    market.graph.vertex_count = market.vertices.size();
    return market;
}

}
