#include "bellman_ford.hpp"

#include <benchmark/benchmark.h>
#include <cstdint>

namespace {

arbitrage::Graph make_graph(std::size_t n, std::size_t degree, int mode)
{
    arbitrage::Graph graph{n, {}};
    const auto connected = mode == 3 ? n - 2 : n;
    graph.edges.reserve(connected * degree + 2);
    for (std::size_t from = 0; from < connected; ++from) {
        for (std::size_t offset = 1; offset <= degree; ++offset) {
            graph.edges.push_back({from, (from + offset) % connected, 1});
        }
    }
    if (mode == 1 || mode == 2) {
        const std::size_t from = mode == 1 ? 0 : n - 2;
        graph.edges[from * degree].weight = -2;
        graph.edges.push_back({from + 1, from, 1});
    } else if (mode == 3) {
        graph.edges.push_back({n - 2, n - 1, -2});
        graph.edges.push_back({n - 1, n - 2, 1});
    }
    return graph;
}

void BM_BellmanFord(benchmark::State& state)
{
    const auto n = static_cast<std::size_t>(state.range(0));
    const auto degree = static_cast<std::size_t>(state.range(1));
    const auto mode = static_cast<int>(state.range(2));
    const auto graph = make_graph(n, degree, mode);
    if (arbitrage::find_negative_cycles(graph).empty() != (mode == 0)) {
        state.SkipWithError("Generated graph does not match the requested cycle scenario");
        return;
    }
    for (auto _ : state) {
        auto cycles = arbitrage::find_negative_cycles(graph);
        benchmark::DoNotOptimize(cycles);
    }
    state.counters["V"] = static_cast<double>(n);
    state.counters["E"] = static_cast<double>(graph.edges.size());
    state.counters["density"] = static_cast<double>(graph.edges.size()) / static_cast<double>(n * (n - 1));
}

void cases(benchmark::internal::Benchmark* benchmark)
{
    for (const std::int64_t n : {32, 128, 512}) {
        for (const std::int64_t degree : {4, 16}) {
            for (const std::int64_t mode : {0, 1, 2, 3}) {
                benchmark->Args({n, degree, mode});
            }
        }
    }
}

BENCHMARK(BM_BellmanFord)->Apply(cases)->ArgNames({"V", "degree", "mode"})
    ->Unit(benchmark::kMicrosecond)->Repetitions(7)->ReportAggregatesOnly(true);

}

BENCHMARK_MAIN();
