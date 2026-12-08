#include "live_data.hpp"
#include "data_loader.hpp"
#include "http_client.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>
#include <utility>

namespace arbitrage {
namespace {

using Json = nlohmann::json;

bool supported_currency(const std::string& currency)
{
    return currency.size() >= 3 && currency.size() <= 10 && currency.front() >= 'A' && currency.front() <= 'Z' &&
        std::all_of(currency.begin(), currency.end(), [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        });
}

Json parse_json(const std::string& response)
{
    if (response.empty() || response.size() > maximum_response_bytes) {
        throw std::runtime_error("JSON response is empty or exceeds 1 MiB");
    }
    std::vector<std::set<std::string>> keys;
    return Json::parse(response, [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 32) {
            throw std::runtime_error("JSON nesting exceeds 32 levels");
        }
        if (event == Json::parse_event_t::object_start) {
            keys.emplace_back();
        } else if (event == Json::parse_event_t::key) {
            if (!keys.back().insert(value.get<std::string>()).second) {
                throw std::runtime_error("Duplicate JSON field");
            }
        } else if (event == Json::parse_event_t::object_end) {
            keys.pop_back();
        }
        return true;
    });
}

long double number(const Json& value)
{
    if (!value.is_string()) {
        throw std::invalid_argument("Prices and fees must be decimal strings");
    }
    return parse_number(value.get<std::string>());
}

MarketQuote make_quote(const std::string& exchange, const std::string& base,
                       const std::string& quote, const Json& bid, const Json& ask)
{
    MarketQuote result{exchange, base, quote, number(bid), number(ask)};
    if (!supported_currency(base) || !supported_currency(quote) || base == quote ||
        result.bid <= 0 || result.ask <= 0 || result.bid > result.ask) {
        throw std::runtime_error("Invalid or crossed bid/ask market: " + exchange + " " + base + "/" + quote);
    }
    return result;
}

void validate_config(const LiveConfig& config)
{
    if (config.exchanges.empty()) {
        throw std::invalid_argument("At least one exchange fee must be configured");
    }
    std::set<std::string> exchanges;
    for (const auto& entry : config.exchanges) {
        if (!exchanges.insert(entry.exchange).second || entry.markets.empty()) {
            throw std::invalid_argument("Exchange names must be unique and each exchange needs markets");
        }
        validate_operation({OperationKind::Exchange, {entry.exchange, "USD"},
                            {entry.exchange, "BTC"}, 1, entry.fee});
    }
    for (const auto& entry : config.exchanges) {
        std::set<std::pair<std::string, std::string>> pairs;
        for (const auto& market : entry.markets) {
            if (!supported_currency(market.base) || !supported_currency(market.quote) || market.base == market.quote ||
                market.url.rfind("https://", 0) != 0 || market.url.find_first_of("\r\n") != std::string::npos ||
                market.bid_path.empty() || market.ask_path.empty() ||
                !pairs.emplace(market.base, market.quote).second) {
                throw std::invalid_argument("Invalid or duplicate market configuration for " + entry.exchange);
            }
        }
    }
    for (const auto& transfer : config.transfers) {
        validate_operation(transfer);
        if (transfer.kind != OperationKind::Transfer ||
            exchanges.count(transfer.from.exchange) == 0 || exchanges.count(transfer.to.exchange) == 0 ||
            !supported_currency(transfer.from.currency)) {
            throw std::invalid_argument("Transfers must connect configured exchanges and supported currencies");
        }
    }
    build_market_graph(config.transfers);
}

void append_quote(LiveSnapshot& snapshot, const MarketQuote& quote, long double fee)
{
    Operation buy{OperationKind::Exchange, {quote.exchange, quote.quote},
                  {quote.exchange, quote.base}, 1 / quote.ask, fee};
    Operation sell{OperationKind::Exchange, {quote.exchange, quote.base},
                   {quote.exchange, quote.quote}, quote.bid, fee};
    validate_operation(buy);
    validate_operation(sell);
    snapshot.operations.push_back(buy);
    snapshot.operations.push_back(sell);
    snapshot.quotes.push_back(quote);
}

void check_keys(const Json& object, const std::set<std::string>& allowed)
{
    if (!object.is_object()) {
        throw std::invalid_argument("Expected a JSON object");
    }
    for (const auto& entry : object.items()) {
        if (allowed.count(entry.key()) == 0) {
            throw std::invalid_argument("Unknown configuration field: " + entry.key());
        }
    }
}

}

LiveConfig read_live_config(std::istream& input)
{
    std::string content;
    std::array<char, 4096> buffer{};
    while (input.read(buffer.data(), buffer.size()) || input.gcount() > 0) {
        content.append(buffer.data(), static_cast<std::size_t>(input.gcount()));
        if (content.size() > maximum_response_bytes) {
            throw std::runtime_error("Live configuration exceeds 1 MiB");
        }
    }
    if (input.bad() || !input.eof()) {
        throw std::runtime_error("Cannot read live configuration");
    }
    const auto document = parse_json(content);
    check_keys(document, {"exchanges", "fees", "transfers"});
    LiveConfig config;
    if (document.contains("exchanges")) {
        if (document.contains("fees")) {
            throw std::invalid_argument("Use exchanges entries with their fees; do not combine fees and exchanges");
        }
        const auto& entries = document.at("exchanges");
        if (!entries.is_array()) {
            throw std::invalid_argument("exchanges must be an array");
        }
        for (const auto& entry : entries) {
            check_keys(entry, {"name", "fee", "markets"});
            ExchangeFee exchange{entry.at("name").get<std::string>(), number(entry.at("fee")), {}};
            if (!entry.at("markets").is_array()) {
                throw std::invalid_argument("markets must be an array");
            }
            for (const auto& item : entry.at("markets")) {
                check_keys(item, {"base", "quote", "url", "bid_path", "ask_path"});
                exchange.markets.push_back({item.at("base").get<std::string>(), item.at("quote").get<std::string>(),
                    item.at("url").get<std::string>(), item.at("bid_path").get<std::string>(),
                    item.at("ask_path").get<std::string>()});
            }
            config.exchanges.push_back(std::move(exchange));
        }
    } else if (document.contains("fees")) {
        const auto& fees = document.at("fees");
        check_keys(fees, {"Kraken", "Coinbase"});
        const std::array<ExchangeFee::Market, 3> kraken{{
            {"BTC", "USD", "https://api.kraken.com/0/public/Ticker?pair=XBTUSD", "/result/XXBTZUSD/b/0", "/result/XXBTZUSD/a/0"},
            {"ETH", "USD", "https://api.kraken.com/0/public/Ticker?pair=ETHUSD", "/result/XETHZUSD/b/0", "/result/XETHZUSD/a/0"},
            {"ETH", "BTC", "https://api.kraken.com/0/public/Ticker?pair=ETHXBT", "/result/XETHXXBT/b/0", "/result/XETHXXBT/a/0"}}};
        const std::array<ExchangeFee::Market, 3> coinbase{{
            {"BTC", "USD", "https://api.exchange.coinbase.com/products/BTC-USD/ticker", "/bid", "/ask"},
            {"ETH", "USD", "https://api.exchange.coinbase.com/products/ETH-USD/ticker", "/bid", "/ask"},
            {"ETH", "BTC", "https://api.exchange.coinbase.com/products/ETH-BTC/ticker", "/bid", "/ask"}}};
        for (const auto* name : {"Kraken", "Coinbase"}) {
            if (fees.contains(name)) {
                config.exchanges.push_back({name, number(fees.at(name)),
                    name == std::string("Kraken") ? std::vector<ExchangeFee::Market>(kraken.begin(), kraken.end()) :
                    std::vector<ExchangeFee::Market>(coinbase.begin(), coinbase.end())});
            }
        }
    } else {
        throw std::invalid_argument("Missing exchanges configuration");
    }
    if (document.contains("transfers")) {
        const auto& transfers = document.at("transfers");
        if (!transfers.is_array()) {
            throw std::invalid_argument("transfers must be an array");
        }
        for (const auto& transfer : transfers) {
            check_keys(transfer, {"from_exchange", "to_exchange", "currency", "fee"});
            const auto currency = transfer.at("currency").get<std::string>();
            config.transfers.push_back({OperationKind::Transfer,
                {transfer.at("from_exchange").get<std::string>(), currency},
                {transfer.at("to_exchange").get<std::string>(), currency}, 1,
                number(transfer.at("fee"))});
        }
    }
    validate_config(config);
    return config;
}

LiveConfig load_live_config(const std::string& path)
{
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Cannot open live configuration: " + path);
    }
    return read_live_config(input);
}

std::vector<MarketQuote> parse_kraken_quotes(const std::string& response)
{
    const auto document = parse_json(response);
    const auto& errors = document.at("error");
    if (!errors.is_array() || !errors.empty()) {
        throw std::runtime_error("Kraken API error: " + errors.dump().substr(0, 300));
    }
    const auto& result = document.at("result");
    std::vector<MarketQuote> quotes;
    const std::array<std::array<std::string, 3>, 3> markets{{
        {{"XXBTZUSD", "BTC", "USD"}}, {{"XETHZUSD", "ETH", "USD"}}, {{"XETHXXBT", "ETH", "BTC"}}
    }};
    for (const auto& market : markets) {
        const auto& ticker = result.at(market[0]);
        quotes.push_back(make_quote("Kraken", market[1], market[2], ticker.at("b").at(0), ticker.at("a").at(0)));
    }
    return quotes;
}

MarketQuote parse_coinbase_quote(const std::string& response, const std::string& base,
                                 const std::string& quote)
{
    const auto document = parse_json(response);
    if (document.contains("message")) {
        throw std::runtime_error("Coinbase API error: " + document.at("message").dump().substr(0, 300));
    }
    return make_quote("Coinbase", base, quote, document.at("bid"), document.at("ask"));
}

LiveSnapshot fetch_live_snapshot(const LiveConfig& config, const HttpGet& get)
{
    validate_config(config);
    LiveSnapshot snapshot{{}, {}, std::time(nullptr), 0};
    const auto started = std::chrono::steady_clock::now();
    for (const auto& exchange : config.exchanges) {
        try {
            for (const auto& market : exchange.markets) {
                const auto document = parse_json(get(market.url));
                const auto bid = document.at(Json::json_pointer(market.bid_path));
                const auto ask = document.at(Json::json_pointer(market.ask_path));
                append_quote(snapshot, make_quote(exchange.exchange, market.base, market.quote, bid, ask), exchange.fee);
            }
        } catch (const std::exception& error) {
            throw std::runtime_error(exchange.exchange + ": " + error.what());
        }
        if (std::chrono::steady_clock::now() - started > std::chrono::seconds(120)) {
            throw std::runtime_error("Quote collection exceeded 120 seconds; discard this snapshot and retry");
        }
    }
    snapshot.operations.insert(snapshot.operations.end(), config.transfers.begin(), config.transfers.end());
    snapshot.completed_at = std::time(nullptr);
    return snapshot;
}

}
