#include "http_client.hpp"
#include "live_data.hpp"
#include "report.hpp"

#include <gtest/gtest.h>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

using namespace arbitrage;

namespace {

const std::string kraken_response = R"({"error":[],"result":{
    "XXBTZUSD":{"a":["101","1","1.0"],"b":["100","1","1.0"]},
    "XETHZUSD":{"a":["11","1","1.0"],"b":["10","1","1.0"]},
    "XETHXXBT":{"a":["0.11","1","1.0"],"b":["0.10","1","1.0"]}
}})";

LiveConfig config_from(const std::string& value)
{
    std::istringstream input(value);
    return read_live_config(input);
}

std::string fake_get(const std::string& url)
{
    if (url.find("api.kraken.com") != std::string::npos) {
        return kraken_response;
    }
    if (url.find("BTC-USD") != std::string::npos) {
        return R"({"bid":"104","ask":"105","price":"999999","time":"2020-01-01T00:00:00Z"})";
    }
    if (url.find("ETH-USD") != std::string::npos) {
        return R"({"bid":"10","ask":"11"})";
    }
    if (url.find("ETH-BTC") != std::string::npos) {
        return R"({"bid":"0.09","ask":"0.10"})";
    }
    throw std::runtime_error("Unexpected URL: " + url);
}

}

TEST(LiveConfig, LoadsEnabledExchangesAndExplicitTransfers)
{
    const auto config = config_from(R"({"fees":{"Kraken":"0.004","Coinbase":"0.006"},
        "transfers":[{"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"BTC","fee":"0.001"}]})");
    ASSERT_EQ(config.exchanges.size(), 2U);
    EXPECT_EQ(config.exchanges[0].exchange, "Kraken");
    EXPECT_EQ(config.exchanges[0].fee, 0.004L);
    ASSERT_EQ(config.transfers.size(), 1U);
    EXPECT_EQ(config.transfers[0].kind, OperationKind::Transfer);
    EXPECT_EQ(config.transfers[0].rate, 1);
    EXPECT_EQ(config.transfers[0].from.currency, "BTC");
    EXPECT_TRUE(config_from(R"({"fees":{"Kraken":"0"}})").transfers.empty());
}

TEST(LiveConfig, LoadsExchangeAndJsonPathsWithoutCodeAdapter)
{
    const auto config = config_from(R"({"exchanges":[{"name":"TestVenue","fee":"0.002","markets":[
        {"base":"SOL","quote":"USD","url":"https://api.test/ticker/SOL-USD",
         "bid_path":"/data/bid","ask_path":"/data/ask"}]}]})");
    ASSERT_EQ(config.exchanges.size(), 1U);
    EXPECT_EQ(config.exchanges[0].exchange, "TestVenue");
    EXPECT_EQ(config.exchanges[0].markets.size(), 1U);
    const auto snapshot = fetch_live_snapshot(config, [](const std::string& url) {
        EXPECT_EQ(url, "https://api.test/ticker/SOL-USD");
        return R"({"data":{"bid":"140","ask":"141"}})";
    });
    ASSERT_EQ(snapshot.quotes.size(), 1U);
    EXPECT_EQ(snapshot.quotes[0].base, "SOL");
    EXPECT_EQ(snapshot.quotes[0].bid, 140);
    EXPECT_EQ(snapshot.operations[0].fee, 0.002L);
}

TEST(LiveConfig, RejectsInvalidOrAmbiguousConfiguration)
{
    for (const auto* text : {
        "", "[]", "{}", R"({"fees":{}})", R"({"fees":{"Unknown":"0"}})",
        R"({"fees":{"Kraken":0.004}})", R"({"fees":{"Kraken":"-0.1"}})",
        R"({"fees":{"Kraken":"1"}})", R"({"fees":{"Kraken":"-1e-99999"}})",
        R"({"fees":{"Kraken":"0","Kraken":"0.5"}})",
        R"({"fees":{"Kraken":"0"},"typo":true})",
        R"({"fees":{"Kraken":"0"},"transfers":{}})",
        R"({"fees":{"Kraken":"0"},"transfers":[{"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"BTC","fee":"0"}]})",
        R"({"fees":{"Kraken":"0","Coinbase":"0"},"transfers":[{"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"EU","fee":"0"}]})",
        R"({"fees":{"Kraken":"0","Coinbase":"0"},"transfers":[{"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"BTC","fee":"0","rate":"1"}]})"
    }) {
        EXPECT_THROW(config_from(text), std::exception) << text;
    }
    const auto duplicate = R"({"fees":{"Kraken":"0","Coinbase":"0"},"transfers":[
        {"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"BTC","fee":"0"},
        {"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"BTC","fee":"0.1"}]})";
    EXPECT_THROW(config_from(duplicate), std::invalid_argument);
}

TEST(LiveConfig, HandlesReadFailuresAndSizeLimit)
{
    EXPECT_THROW(load_live_config(std::string(TEST_DATA_DIR) + "/missing-live.json"), std::runtime_error);
    std::istringstream broken;
    broken.setstate(std::ios::badbit);
    EXPECT_THROW(read_live_config(broken), std::runtime_error);
    EXPECT_THROW(config_from(std::string(maximum_response_bytes + 1, ' ')), std::runtime_error);
    EXPECT_EQ(load_live_config(std::string(TEST_DATA_DIR) + "/live.json").exchanges.size(), 7U);
}

TEST(LiveQuotes, ParsesKrakenAliasesAndBidAsk)
{
    const auto quotes = parse_kraken_quotes(kraken_response);
    ASSERT_EQ(quotes.size(), 3U);
    EXPECT_EQ(quotes[0].base, "BTC");
    EXPECT_EQ(quotes[0].quote, "USD");
    EXPECT_EQ(quotes[0].bid, 100);
    EXPECT_EQ(quotes[0].ask, 101);
    EXPECT_EQ(quotes[2].base, "ETH");
    EXPECT_EQ(quotes[2].quote, "BTC");
}

TEST(LiveQuotes, RejectsKrakenErrorsMissingMarketsAndMalformedJson)
{
    for (const auto* response : {
        "not json", R"({"error":["EAPI:Rate limit exceeded"]})",
        R"({"error":"wrong type","result":{}})", R"({"error":[],"result":{}})",
        R"({"error":[],"result":{"XXBTZUSD":{"a":[],"b":["1"]}}})"
    }) {
        EXPECT_THROW(parse_kraken_quotes(response), std::exception) << response;
    }
}

TEST(LiveQuotes, CoinbaseUsesBidAndAskNotLastTradePrice)
{
    const auto quote = parse_coinbase_quote(R"({"bid":"104","ask":"105","price":"999999"})", "BTC", "USD");
    EXPECT_EQ(quote.bid, 104);
    EXPECT_EQ(quote.ask, 105);
    EXPECT_EQ(quote.exchange, "Coinbase");
}

TEST(LiveQuotes, RejectsInvalidAndCrossedPrices)
{
    for (const auto* response : {
        R"({"bid":"0","ask":"2"})", R"({"bid":"-1","ask":"2"})",
        R"({"bid":"3","ask":"2"})", R"({"bid":"1","ask":"nan"})",
        R"({"bid":"1","ask":"1e99999"})", R"({"bid":"1","ask":"1e-99999"})",
        R"({"bid":1,"ask":"2"})", R"({"bid":"1"})",
        R"({"message":"NotFound"})", R"({"bid":"1","bid":"2","ask":"3"})"
    }) {
        EXPECT_THROW(parse_coinbase_quote(response, "BTC", "USD"), std::exception) << response;
    }
    EXPECT_THROW(parse_coinbase_quote(R"({"bid":"1","ask":"2"})", "BA", "USD"), std::runtime_error);
    EXPECT_THROW(parse_coinbase_quote(std::string(maximum_response_bytes + 1, ' '), "BTC", "USD"), std::runtime_error);
    const auto deep = std::string(40, '[') + "0" + std::string(40, ']');
    EXPECT_THROW(parse_coinbase_quote(deep, "BTC", "USD"), std::runtime_error);
}

TEST(LiveSnapshot, BuildsRatesFromBidAskWithConfiguredFees)
{
    const auto config = config_from(R"({"fees":{"Kraken":"0.004","Coinbase":"0.006"}})");
    int calls = 0;
    const auto snapshot = fetch_live_snapshot(config, [&](const std::string& url) {
        ++calls;
        EXPECT_EQ(url.find("https://"), 0U);
        return fake_get(url);
    });
    EXPECT_EQ(calls, 6);
    EXPECT_EQ(snapshot.quotes.size(), 6U);
    ASSERT_EQ(snapshot.operations.size(), 12U);
    EXPECT_EQ(snapshot.operations[0].from.currency, "USD");
    EXPECT_EQ(snapshot.operations[0].to.currency, "BTC");
    EXPECT_NEAR(snapshot.operations[0].rate, 1.0L / 101, 1e-18L);
    EXPECT_EQ(snapshot.operations[1].rate, 100);
    EXPECT_EQ(snapshot.operations[0].fee, 0.004L);
    EXPECT_EQ(snapshot.operations[6].fee, 0.006L);
    EXPECT_GE(snapshot.completed_at, snapshot.started_at);
    const auto market = build_market_graph(snapshot.operations);
    EXPECT_EQ(market.graph.vertex_count, 6U);
    EXPECT_TRUE(find_negative_cycles(market.graph).empty());
}

TEST(LiveSnapshot, DetectsInterExchangeCycleOnlyWithExplicitTransfers)
{
    const auto config = config_from(R"({"fees":{"Kraken":"0.001","Coinbase":"0.001"},"transfers":[
        {"from_exchange":"Kraken","to_exchange":"Coinbase","currency":"BTC","fee":"0.001"},
        {"from_exchange":"Coinbase","to_exchange":"Kraken","currency":"USD","fee":"0.001"}]})");
    const auto snapshot = fetch_live_snapshot(config, fake_get);
    const auto market = build_market_graph(snapshot.operations);
    EXPECT_EQ(market.graph.edges.size(), 14U);
    const auto cycles = find_negative_cycles(market.graph);
    ASSERT_FALSE(cycles.empty());
    bool inter_exchange = false;
    for (const auto& cycle : cycles) {
        EXPECT_GT(evaluate_route(market, cycle, 1000).profit, 0);
        for (const auto id : cycle) {
            inter_exchange = inter_exchange || market.operations[id].kind == OperationKind::Transfer;
        }
    }
    EXPECT_TRUE(inter_exchange);
}

TEST(LiveSnapshot, SingleExchangeAndFailureWithoutPartialResults)
{
    const auto single = config_from(R"({"fees":{"Kraken":"0"}})");
    EXPECT_EQ(fetch_live_snapshot(single, fake_get).operations.size(), 6U);
    const auto both = config_from(R"({"fees":{"Kraken":"0","Coinbase":"0"}})");
    int calls = 0;
    EXPECT_THROW(fetch_live_snapshot(both, [&](const std::string& url) {
        if (++calls == 2) {
            throw std::runtime_error("HTTP 429");
        }
        return fake_get(url);
    }), std::runtime_error);
    EXPECT_EQ(calls, 2);
    EXPECT_THROW(fetch_live_snapshot(single, [](const std::string&) -> std::string {
        throw std::runtime_error("Connection timed out");
    }), std::runtime_error);
    EXPECT_THROW(fetch_live_snapshot({}, fake_get), std::invalid_argument);
}

TEST(LiveReport, ShowsQuotesCollectionTimeFeesAndTransferCount)
{
    const auto config = config_from(R"({"fees":{"Kraken":"0.004"}})");
    const auto snapshot = fetch_live_snapshot(config, fake_get);
    std::ostringstream output;
    print_live_snapshot(output, snapshot, config);
    for (const auto* text : {"Live bid/ask snapshot", "UTC", "Kraken fee: 0.4%", "BTC/USD",
                             "Configured transfer edges: 0", "executable volume are not verified"}) {
        EXPECT_NE(output.str().find(text), std::string::npos) << text;
    }
    std::ostream broken(nullptr);
    EXPECT_THROW(print_live_snapshot(broken, snapshot, config), std::runtime_error);
}

TEST(HttpClient, RejectsNonHttpsAndMalformedUrlsBeforeStartingProcess)
{
    for (const auto* url : {"http://example.com", "file:///etc/passwd", "https://example.com\n"}) {
        EXPECT_THROW(http_get(url), std::invalid_argument);
    }
    EXPECT_THROW(http_get(std::string("https://example.com\0suffix", 26)), std::invalid_argument);
}

class HttpProcessTest : public testing::Test {
protected:
    std::filesystem::path directory;
    std::string original_path;
    bool had_path = false;

    void SetUp() override
    {
        const auto* path = std::getenv("PATH");
        had_path = path != nullptr;
        original_path = path == nullptr ? "" : path;
        auto pattern = (std::filesystem::temp_directory_path() / "vega-http-XXXXXX").string();
        ASSERT_NE(mkdtemp(pattern.data()), nullptr);
        directory = pattern;
        ASSERT_EQ(setenv("PATH", directory.c_str(), 1), 0);
    }

    void TearDown() override
    {
        if (had_path) {
            setenv("PATH", original_path.c_str(), 1);
        } else {
            unsetenv("PATH");
        }
        if (!directory.empty()) {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
    }

    void install_script(const std::string& body)
    {
        const auto path = directory / "curl";
        std::ofstream script(path);
        script << "#!/bin/sh\n[ \"$1\" = \"--disable\" ] || exit 99\n" << body << '\n';
        script.close();
        ASSERT_TRUE(script);
        std::filesystem::permissions(path, std::filesystem::perms::owner_all);
    }
};

TEST_F(HttpProcessTest, CapturesBodyAndChecksStatusWithoutNetwork)
{
    install_script("printf '%s' '{\"bid\":\"1\",\"ask\":\"2\"}\n200'");
    EXPECT_EQ(http_get("https://example.test/ticker"), R"({"bid":"1","ask":"2"})");
    install_script("printf '%s' 'redirect\n302'");
    EXPECT_THROW(http_get("https://example.test/ticker"), std::runtime_error);
    install_script("printf '%s' 'missing status'");
    EXPECT_THROW(http_get("https://example.test/ticker"), std::runtime_error);
}

TEST_F(HttpProcessTest, ReportsHttpErrorsTimeoutAndMissingCurl)
{
    EXPECT_THROW(http_get("https://example.test/ticker"), std::runtime_error);
    install_script("printf '%s' 'HTTP 429'; exit 22");
    EXPECT_THROW(http_get("https://example.test/ticker"), std::runtime_error);
    install_script("printf '%s' 'Operation timed out'; exit 28");
    EXPECT_THROW(http_get("https://example.test/ticker"), std::runtime_error);
}

TEST_F(HttpProcessTest, StopsOversizedResponse)
{
    install_script("printf '%1048581s' ''");
    EXPECT_THROW(http_get("https://example.test/ticker"), std::runtime_error);
}
