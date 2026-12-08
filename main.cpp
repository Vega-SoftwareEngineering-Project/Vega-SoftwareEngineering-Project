#include "data_loader.hpp"
#include "http_client.hpp"
#include "report.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

int main(int argc, char* argv[])
{
    try {
        if (argc == 2 && std::string(argv[1]) == "--help") {
            std::cout << "Usage: main FILE.csv [INITIAL_AMOUNT=1000] [MIN_PROFIT_PERCENT=0.01]\n"
                      << "       main --live CONFIG.json [INITIAL_AMOUNT=1000] [MIN_PROFIT_PERCENT=0.01]\n"
                      << "Amount is in the starting currency of each recovered route.\n" << std::flush;
            if (!std::cout) {
                throw std::runtime_error("Cannot write output");
            }
            return 0;
        }
        const bool live = argc >= 2 && std::string(argv[1]) == "--live";
        const int file_index = live ? 2 : 1;
        if (argc <= file_index || argc > file_index + 3) {
            std::cerr << "Usage: main [--live] FILE [INITIAL_AMOUNT=1000] [MIN_PROFIT_PERCENT=0.01]\n";
            return 1;
        }
        const auto initial = argc > file_index + 1 ? arbitrage::parse_number(argv[file_index + 1]) : 1000.0L;
        const auto minimum = argc > file_index + 2 ? arbitrage::parse_number(argv[file_index + 2]) : 0.01L;
        if (initial <= 0 || minimum < 0) {
            throw std::invalid_argument("Amount must be positive; minimum profit must be nonnegative");
        }
        std::vector<arbitrage::Operation> operations;
        if (live) {
            const auto config = arbitrage::load_live_config(argv[file_index]);
            const auto snapshot = arbitrage::fetch_live_snapshot(config, arbitrage::http_get);
            arbitrage::print_live_snapshot(std::cout, snapshot, config);
            operations = snapshot.operations;
        } else {
            operations = arbitrage::load_csv(argv[file_index]);
        }
        const auto market = arbitrage::build_market_graph(operations);
        std::vector<arbitrage::RouteResult> routes;
        for (const auto& cycle : arbitrage::find_negative_cycles(market.graph)) {
            auto result = arbitrage::evaluate_route(market, cycle, initial);
            if (result.profit_percent >= minimum) {
                routes.push_back(std::move(result));
            }
        }
        arbitrage::print_report(std::cout, market, routes, minimum);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
