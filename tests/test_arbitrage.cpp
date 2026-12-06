#include "data_loader.hpp"
#include "report.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <random>
#include <sstream>
#include <stdexcept>

using namespace arbitrage;

namespace {

const std::string header = "kind,from_exchange,from_currency,to_exchange,to_currency,rate,fee\n";

Operation exchange(long double rate = 0.9L, long double fee = 0)
{
    return {OperationKind::Exchange, {"Alpha", "USD"}, {"Alpha", "EUR"}, rate, fee};
}

std::vector<Operation> parse(const std::string& rows)
{
    std::istringstream input(header + rows);
    return read_csv(input);
}

MarketGraph sample_market()
{
    return build_market_graph(load_csv(std::string(TEST_DATA_DIR) + "/arbitrage.csv"));
}

}

TEST(BellmanFord, EmptyAndIsolatedVertices)
{
    EXPECT_TRUE(find_negative_cycles({}).empty());
    EXPECT_TRUE(find_negative_cycles({10, {}}).empty());
}

TEST(BellmanFord, NegativeEdgesWithoutCycle)
{
    EXPECT_TRUE(find_negative_cycles({4, {{2, 3, -1}, {1, 2, -1}, {0, 1, -1}}}).empty());
}

TEST(BellmanFord, PositiveZeroAndNearlyZeroCycles)
{
    for (const auto last : {2.0L, 1.0L, 1.0L - 1e-16L}) {
        EXPECT_TRUE(find_negative_cycles({2, {{0, 1, -1}, {1, 0, last}}}).empty());
    }
}

TEST(BellmanFord, RecoversDirectedCycleAndExcludesDownstreamTail)
{
    const Graph graph{6, {{0, 1, -2}, {1, 2, 0.5L}, {2, 0, 0.5L},
                          {2, 3, -4}, {3, 4, -4}, {4, 5, -4}}};
    const auto cycles = find_negative_cycles(graph);
    ASSERT_EQ(cycles.size(), 1U);
    EXPECT_EQ(cycles.front(), (Cycle{0, 1, 2}));
    EXPECT_EQ(cycle_weight(graph, cycles.front()), -1);
}

TEST(BellmanFord, FindsCycleInDisconnectedComponent)
{
    const Graph graph{5, {{0, 1, 1}, {3, 4, -2}, {4, 3, 1}}};
    const auto cycles = find_negative_cycles(graph);
    ASSERT_EQ(cycles.size(), 1U);
    EXPECT_EQ(cycles.front(), (Cycle{1, 2}));
}

TEST(BellmanFord, MultipleDisconnectedCyclesAreNotDuplicated)
{
    const Graph graph{4, {{0, 1, -2}, {1, 0, 1}, {2, 3, -3}, {3, 2, 1}}};
    const auto cycles = find_negative_cycles(graph);
    ASSERT_EQ(cycles.size(), 2U);
    EXPECT_EQ(cycles[0], (Cycle{0, 1}));
    EXPECT_EQ(cycles[1], (Cycle{2, 3}));
}

TEST(BellmanFord, DetectsAmongOverlappingNegativeCycles)
{
    const Graph graph{3, {{0, 1, -2}, {1, 0, 1}, {1, 2, -3}, {2, 1, 1}}};
    const auto cycles = find_negative_cycles(graph);
    ASSERT_FALSE(cycles.empty());
    for (const auto& cycle : cycles) {
        EXPECT_LT(cycle_weight(graph, cycle), 0);
    }
}

TEST(BellmanFord, SelfLoopAndParallelEdgesKeepEdgeIdentity)
{
    EXPECT_EQ(find_negative_cycles({1, {{0, 0, -1}}}), (std::vector<Cycle>{{0}}));
    const auto cycles = find_negative_cycles({2, {{0, 1, 5}, {0, 1, -2}, {1, 0, 1}}});
    ASSERT_EQ(cycles.size(), 1U);
    EXPECT_EQ(cycles.front(), (Cycle{1, 2}));
}

TEST(BellmanFord, RejectsInvalidGraphAndNonClosedRoutes)
{
    EXPECT_THROW(find_negative_cycles({1, {{0, 1, 0}}}), std::invalid_argument);
    EXPECT_THROW(find_negative_cycles({1, {{0, 0, std::numeric_limits<long double>::infinity()}}}),
                 std::invalid_argument);
    EXPECT_THROW(cycle_weight({2, {{0, 1, 1}}}, {0}), std::invalid_argument);
    EXPECT_THROW(cycle_weight({}, {}), std::invalid_argument);
    EXPECT_THROW(cycle_weight({}, {1}), std::out_of_range);
}

TEST(BellmanFord, DetectsDistanceOverflow)
{
    const auto huge = std::numeric_limits<long double>::max();
    EXPECT_THROW(find_negative_cycles({2, {{0, 1, -huge}, {1, 0, -huge}}}), std::overflow_error);
}

TEST(BellmanFord, MatchesIndependentFloydWarshallOnSeededIntegerGraphs)
{
    std::mt19937 generator(2026);
    constexpr std::size_t n = 6;
    for (int sample = 0; sample < 200; ++sample) {
        Graph graph{n, {}};
        std::vector<std::vector<long double>> distance(n, std::vector<long double>(n, 1e9L));
        for (std::size_t i = 0; i < n; ++i) {
            distance[i][i] = 0;
            for (std::size_t j = 0; j < n; ++j) {
                if (i != j && generator() % 3 == 0) {
                    const auto weight = static_cast<long double>(static_cast<int>(generator() % 9) - 4);
                    graph.edges.push_back({i, j, weight});
                    distance[i][j] = weight;
                }
            }
        }
        for (std::size_t k = 0; k < n; ++k) {
            for (std::size_t i = 0; i < n; ++i) {
                for (std::size_t j = 0; j < n; ++j) {
                    if (distance[i][k] != 1e9L && distance[k][j] != 1e9L) {
                        distance[i][j] = std::min(distance[i][j], distance[i][k] + distance[k][j]);
                    }
                }
            }
        }
        bool expected = false;
        for (std::size_t i = 0; i < n; ++i) {
            expected = expected || distance[i][i] < 0;
        }
        const auto cycles = find_negative_cycles(graph);
        EXPECT_EQ(!cycles.empty(), expected) << "sample=" << sample;
        for (const auto& cycle : cycles) {
            EXPECT_LT(cycle_weight(graph, cycle), 0);
        }
    }
}

TEST(MarketGraph, ConvertsRatesWithProportionalFee)
{
    const auto graph = build_market_graph({exchange(2, 0.1L)});
    ASSERT_EQ(graph.graph.edges.size(), 1U);
    EXPECT_NEAR(graph.graph.edges[0].weight, -std::log(1.8L), 1e-15L);
    EXPECT_EQ(graph.graph.vertex_count, 2U);
}

TEST(MarketGraph, DoesNotInventReverseEdgesOrTransfers)
{
    auto other = exchange(1.2L);
    other.from = {"Beta", "EUR"};
    other.to = {"Beta", "USD"};
    const auto market = build_market_graph({exchange(), other});
    EXPECT_EQ(market.graph.vertex_count, 4U);
    EXPECT_EQ(market.graph.edges.size(), 2U);
    EXPECT_TRUE(find_negative_cycles(market.graph).empty());
}

TEST(MarketGraph, FeesDestroyProfit)
{
    auto forward = exchange(0.9L);
    auto backward = exchange(1.12L);
    std::swap(backward.from, backward.to);
    EXPECT_FALSE(find_negative_cycles(build_market_graph({forward, backward}).graph).empty());
    forward.fee = backward.fee = 0.01L;
    EXPECT_TRUE(find_negative_cycles(build_market_graph({forward, backward}).graph).empty());
}

TEST(MarketGraph, RejectsInvalidRatesAndFees)
{
    const auto infinity = std::numeric_limits<long double>::infinity();
    const auto nan = std::numeric_limits<long double>::quiet_NaN();
    for (const auto rate : {0.0L, -1.0L, infinity, nan}) {
        EXPECT_THROW(build_market_graph({exchange(rate)}), std::invalid_argument);
    }
    for (const auto fee : {-0.1L, 1.0L, 2.0L, infinity, nan}) {
        EXPECT_THROW(build_market_graph({exchange(1, fee)}), std::invalid_argument);
    }
}

TEST(MarketGraph, RejectsDuplicateAndContradictoryQuotes)
{
    EXPECT_THROW(build_market_graph({exchange(), exchange()}), std::invalid_argument);
    EXPECT_THROW(build_market_graph({exchange(), exchange(1.2L)}), std::invalid_argument);
}

TEST(MarketGraph, RejectsSubnormalRatesFeesAndEffectiveRates)
{
    const auto smallest = std::numeric_limits<long double>::denorm_min();
    if (smallest > 0) {
        EXPECT_THROW(build_market_graph({exchange(smallest)}), std::invalid_argument);
        EXPECT_THROW(build_market_graph({exchange(1, smallest)}), std::invalid_argument);
    }
    EXPECT_THROW(build_market_graph({exchange(std::numeric_limits<long double>::min(), 0.5L)}),
                 std::invalid_argument);
}

TEST(Csv, ReadsSpacesCrLfScientificNotationAndFinalLineWithoutNewline)
{
    const auto operations = parse("\r\nexchange, Alpha, USD, Alpha, EUR, 9e-1, 0.001\r\n"
                                  "transfer,Alpha,EUR,Beta,EUR,1,0");
    ASSERT_EQ(operations.size(), 2U);
    EXPECT_EQ(operations[0].rate, 0.9L);
    EXPECT_EQ(operations[1].kind, OperationKind::Transfer);
}

TEST(Csv, RejectsMalformedData)
{
    const std::vector<std::string> rows = {
        "exchange,Alpha,USD,Alpha,EUR,0,0",
        "exchange,Alpha,USD,Alpha,EUR,-1,0",
        "exchange,Alpha,USD,Alpha,EUR,nan,0",
        "exchange,Alpha,USD,Alpha,EUR,inf,0",
        "exchange,Alpha,USD,Alpha,EUR,1e99999,0",
        "exchange,Alpha,USD,Alpha,EUR,1e-99999,0",
        "exchange,Alpha,USD,Alpha,EUR,1oops,0",
        "exchange,Alpha,USD,Alpha,EUR,1,1",
        "exchange,Alpha,USD,Alpha,EUR,1,-0.01",
        "exchange,Alpha,USD,Alpha,EUR,1,nan",
        "exchange,Alpha,USD,Alpha,EUR,1,-1e-99999",
        "exchange,Alpha,USD,Alpha,EUR,1,1e-99999",
        "exchange,Alpha,usd,Alpha,EUR,1,0",
        "exchange,Alpha,US,Alpha,EUR,1,0",
        "exchange,Alpha,1USD,Alpha,EUR,1,0",
        "exchange,,USD,Alpha,EUR,1,0",
        "exchange,Bad Venue,USD,Bad Venue,EUR,1,0",
        "exchange,Alpha,USD,Beta,EUR,1,0",
        "exchange,Alpha,USD,Alpha,USD,1,0",
        "transfer,Alpha,USD,Alpha,USD,1,0",
        "transfer,Alpha,USD,Beta,EUR,1,0",
        "transfer,Alpha,USD,Beta,USD,1.1,0",
        "unknown,Alpha,USD,Alpha,EUR,1,0",
        "exchange,Alpha,USD,Alpha,EUR,1",
        "exchange,Alpha,USD,Alpha,EUR,1,0,",
        "exchange,Alpha,USD,Alpha,EUR,,0",
        "exchange,Alpha,\"USD\",Alpha,EUR,1,0",
        "exchange,Alpha,USD,Alpha,EUR,1,0\nexchange,Alpha,USD,Alpha,EUR,2,0"
    };
    for (const auto& row : rows) {
        EXPECT_THROW(parse(row), std::runtime_error) << row;
    }
}

TEST(Csv, ReportsLineNumber)
{
    try {
        parse("\nexchange,Alpha,USD,Alpha,EUR,1,bad");
        FAIL() << "Invalid fee was accepted";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("line 3"), std::string::npos);
    }
}

TEST(Csv, RejectsMissingFileEmptyFileHeaderAndReadError)
{
    EXPECT_THROW(load_csv(std::string(TEST_DATA_DIR) + "/missing_file.csv"), std::runtime_error);
    std::istringstream empty;
    EXPECT_THROW(read_csv(empty), std::runtime_error);
    std::istringstream wrong("exchange,rate\n");
    EXPECT_THROW(read_csv(wrong), std::runtime_error);
    EXPECT_THROW(parse(""), std::runtime_error);
    std::istringstream broken(header);
    broken.setstate(std::ios::badbit);
    EXPECT_THROW(read_csv(broken), std::runtime_error);
}

TEST(Numbers, RequiresCompleteFiniteLocaleIndependentNumber)
{
    EXPECT_EQ(parse_number("1.25e2"), 125);
    for (const auto* input : {"", " 1", "1 ", "1,2", "1abc", "nan", "inf", "1e99999"}) {
        EXPECT_THROW(parse_number(input), std::invalid_argument) << input;
    }
}

TEST(Numbers, RejectsUnderflowWithoutRejectingExactZero)
{
    for (const auto* input : {"1e-99999", "-1e-99999", "0.01e-99999", "-0.01e-99999"}) {
        EXPECT_THROW(parse_number(input), std::invalid_argument) << input;
    }
    for (const auto* input : {"0", "-0", "+0.0", "0e123", "0e-99999"}) {
        EXPECT_EQ(parse_number(input), 0) << input;
    }
}

TEST(Numbers, ChecksPlatformSpecificNormalRange)
{
    const auto as_text = [](long double number) {
        std::ostringstream output;
        output.imbue(std::locale::classic());
        output << std::scientific << std::setprecision(std::numeric_limits<long double>::max_digits10)
               << number;
        return output.str();
    };
    const auto minimum = std::numeric_limits<long double>::min();
    EXPECT_EQ(parse_number(as_text(minimum)), minimum);
    const auto maximum = std::numeric_limits<long double>::max();
    EXPECT_EQ(parse_number(as_text(maximum)), maximum);
    const auto subnormal = std::numeric_limits<long double>::denorm_min();
    if (subnormal > 0) {
        EXPECT_THROW(parse_number(as_text(subnormal)), std::invalid_argument);
    }
}

TEST(Profit, DemoCycleHasExpectedAmountsAndLogarithmicIdentity)
{
    const auto market = sample_market();
    const auto cycles = find_negative_cycles(market.graph);
    ASSERT_EQ(cycles.size(), 1U);
    EXPECT_EQ(cycles.front(), (Cycle{0, 1, 2, 3}));
    const auto result = evaluate_route(market, cycles.front(), 1000);
    const auto expected_factor = 0.9L * 1.15L * std::pow(0.999L, 4);
    EXPECT_NEAR(result.factor, expected_factor, 1e-15L);
    EXPECT_NEAR(result.final_amount, 1030.866205861035L, 1e-10L);
    EXPECT_NEAR(result.profit, 30.866205861035L, 1e-10L);
    EXPECT_NEAR(result.profit_percent, 3.0866205861035L, 1e-12L);
    ASSERT_EQ(result.amounts.size(), 5U);
    EXPECT_NEAR(result.amounts[1], 899.1L, 1e-12L);
    EXPECT_NEAR(result.amounts.back(), result.final_amount, 1e-10L);
    EXPECT_NEAR(std::log(result.factor), -cycle_weight(market.graph, cycles.front()), 1e-15L);
    EXPECT_GT(result.factor, 1);
    EXPECT_LT(cycle_weight(market.graph, cycles.front()), 0);
    const auto scaled = evaluate_route(market, cycles.front(), 2000);
    EXPECT_NEAR(scaled.profit, 2 * result.profit, 1e-10L);
}

TEST(Profit, RejectsInvalidAmountsAndOverflow)
{
    const auto market = sample_market();
    const Cycle cycle{0, 1, 2, 3};
    for (const auto amount : {0.0L, -1.0L, std::numeric_limits<long double>::infinity(),
                              std::numeric_limits<long double>::quiet_NaN()}) {
        EXPECT_THROW(evaluate_route(market, cycle, amount), std::invalid_argument);
    }
    EXPECT_THROW(evaluate_route(market, cycle, std::numeric_limits<long double>::max()),
                 std::overflow_error);
}

TEST(Profit, RejectsSubnormalInputAndIntermediateAmounts)
{
    const auto market = sample_market();
    const Cycle cycle{0, 1, 2, 3};
    const auto subnormal = std::numeric_limits<long double>::denorm_min();
    if (subnormal > 0) {
        EXPECT_THROW(evaluate_route(market, cycle, subnormal), std::invalid_argument);
    }
    EXPECT_THROW(evaluate_route(market, cycle, std::numeric_limits<long double>::min()),
                 std::underflow_error);
}

TEST(Profit, RejectsProfitUnderflowButAllowsExactZeroProfit)
{
    auto forward = exchange(2);
    auto backward = exchange(0.5005L);
    std::swap(backward.from, backward.to);
    const auto minimum = std::numeric_limits<long double>::min();
    const auto profitable = build_market_graph({forward, backward});
    EXPECT_THROW(evaluate_route(profitable, {0, 1}, minimum), std::underflow_error);
    backward.rate = 0.5L;
    const auto neutral = build_market_graph({forward, backward});
    const auto result = evaluate_route(neutral, {0, 1}, minimum);
    EXPECT_EQ(result.profit, 0);
    EXPECT_EQ(result.final_amount, minimum);
}

TEST(Integration, NoArbitrageDemo)
{
    const auto market = build_market_graph(load_csv(std::string(TEST_DATA_DIR) + "/no_arbitrage.csv"));
    EXPECT_TRUE(find_negative_cycles(market.graph).empty());
}

TEST(Report, ShowsRouteVenuesAmountsAndAbsenceMessage)
{
    const auto market = sample_market();
    const auto result = evaluate_route(market, {0, 1, 2, 3}, 1000);
    std::ostringstream output;
    print_report(output, market, {result}, 0.01L);
    for (const auto* expected : {"USD@Alpha -> EUR@Alpha -> EUR@Beta -> USD@Beta -> USD@Alpha",
                                 "transfer", "Initial: 1000 USD", "Profit: 30.866", "factor: 1.030866"}) {
        EXPECT_NE(output.str().find(expected), std::string::npos) << expected;
    }
    std::ostringstream empty;
    print_report(empty, market, {}, 10);
    EXPECT_NE(empty.str().find("No qualifying arbitrage routes"), std::string::npos);
}

TEST(Report, RejectsWriteFailuresWithAndWithoutRoutes)
{
    const auto market = sample_market();
    const auto result = evaluate_route(market, {0, 1, 2, 3}, 1000);
    struct WriteFailureBuffer : std::streambuf {} buffer;
    std::ostream output(&buffer);
    EXPECT_THROW(print_report(output, market, {result}, 0.01L), std::runtime_error);
    output.clear();
    EXPECT_THROW(print_report(output, market, {}, 0.01L), std::runtime_error);
}

TEST(Report, RejectsFlushFailure)
{
    class FlushFailureBuffer : public std::stringbuf {
        int sync() override { return -1; }
    } buffer;
    std::ostream output(&buffer);
    EXPECT_THROW(print_report(output, sample_market(), {}, 0.01L), std::runtime_error);
}
