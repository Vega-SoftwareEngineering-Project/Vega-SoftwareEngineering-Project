#pragma once

#include "graph.hpp"

#include <ctime>
#include <functional>
#include <istream>
#include <vector>

namespace arbitrage {

struct ExchangeFee {
    std::string exchange;
    long double fee;
    struct Market {
        std::string base;
        std::string quote;
        std::string url;
        std::string bid_path;
        std::string ask_path;
    };
    std::vector<Market> markets;
};

struct LiveConfig {
    std::vector<ExchangeFee> exchanges;
    std::vector<Operation> transfers;
};

struct MarketQuote {
    std::string exchange;
    std::string base;
    std::string quote;
    long double bid;
    long double ask;
};

struct LiveSnapshot {
    std::vector<Operation> operations;
    std::vector<MarketQuote> quotes;
    std::time_t started_at;
    std::time_t completed_at;
};

using HttpGet = std::function<std::string(const std::string&)>;

LiveConfig read_live_config(std::istream& input);
LiveConfig load_live_config(const std::string& path);
std::vector<MarketQuote> parse_kraken_quotes(const std::string& response);
MarketQuote parse_coinbase_quote(const std::string& response, const std::string& base,
                                 const std::string& quote);
LiveSnapshot fetch_live_snapshot(const LiveConfig& config, const HttpGet& get);

}
