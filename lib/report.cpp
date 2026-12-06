#include "report.hpp"

#include <iomanip>
#include <stdexcept>

namespace arbitrage {

void print_live_snapshot(std::ostream& output, const LiveSnapshot& snapshot,
                         const LiveConfig& config)
{
    const auto write_time = [&](std::time_t value) {
        const auto* utc = std::gmtime(&value);
        if (utc == nullptr) {
            throw std::runtime_error("Cannot format collection time");
        }
        output << std::put_time(utc, "%Y-%m-%d %H:%M:%S UTC");
    };
    output << "Live bid/ask snapshot. Collection: ";
    write_time(snapshot.started_at);
    output << " -> ";
    write_time(snapshot.completed_at);
    output << "\nFees below are configured assumptions, not account fees obtained from an API.\n";
    for (const auto& exchange : config.exchanges) {
        output << exchange.exchange << " fee: " << exchange.fee * 100 << "%\n";
    }
    output << "Configured transfer edges: " << config.transfers.size()
           << "\nQuotes are collected sequentially; quote age and executable volume are not verified.\n"
           << std::left << std::setw(12) << "Exchange" << std::setw(12) << "Pair"
           << std::setw(22) << "Bid (sell base)" << "Ask (buy base)\n" << std::setprecision(12);
    for (const auto& quote : snapshot.quotes) {
        output << std::setw(12) << quote.exchange << std::setw(12) << (quote.base + "/" + quote.quote)
               << std::setw(22) << quote.bid << quote.ask << '\n';
    }
    output.flush();
    if (!output) {
        throw std::runtime_error("Cannot write output");
    }
}

void print_report(std::ostream& output, const MarketGraph& market,
                  const std::vector<RouteResult>& routes, long double minimum_percent)
{
    output << std::setprecision(12)
           << "Vertices: " << market.graph.vertex_count << ", edges: " << market.graph.edges.size()
           << "\nMinimum profit: " << minimum_percent << "%\n"
           << "Theoretical model only; execution and liquidity are not guaranteed.\n";
    if (routes.empty()) {
        output << "No qualifying arbitrage routes found. This is not exhaustive cycle enumeration.\n";
    }
    std::size_t number = 0;
    for (const auto& route : routes) {
        const auto& start = market.vertices.at(market.graph.edges.at(route.cycle.front()).from);
        output << "\nRoute " << ++number << ": " << start.currency << '@' << start.exchange;
        for (const auto id : route.cycle) {
            const auto& target = market.vertices.at(market.graph.edges.at(id).to);
            output << " -> " << target.currency << '@' << target.exchange;
        }
        output << "\n" << std::left << std::setw(11) << "Operation" << std::setw(46) << "From -> To"
               << std::setw(18) << "Rate" << std::setw(16) << "Fee" << "Amount after\n";
        for (std::size_t i = 0; i < route.cycle.size(); ++i) {
            const auto& op = market.operations.at(route.cycle[i]);
            const auto direction = op.from.currency + "@" + op.from.exchange + " -> " +
                                   op.to.currency + "@" + op.to.exchange;
            output << std::setw(11) << (op.kind == OperationKind::Exchange ? "exchange" : "transfer")
                   << std::setw(46) << direction << std::setw(18) << op.rate << std::setw(16) << op.fee
                   << route.amounts.at(i + 1) << ' ' << op.to.currency << '\n';
        }
        output << "Initial: " << route.initial_amount << ' ' << start.currency
               << "; final: " << route.final_amount << ' ' << start.currency
               << "\nProfit: " << route.profit << ' ' << start.currency
               << " (" << route.profit_percent << "%)" << "; factor: " << route.factor << '\n';
    }
    output.flush();
    if (!output) {
        throw std::runtime_error("Cannot write output");
    }
}

}
