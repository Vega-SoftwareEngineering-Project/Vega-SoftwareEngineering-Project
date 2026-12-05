#include "bellman_ford.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace arbitrage {

long double cycle_weight(const Graph& graph, const Cycle& cycle)
{
    if (cycle.empty()) {
        throw std::invalid_argument("Cycle is empty");
    }
    long double sum = 0;
    long double correction = 0;
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        const auto& edge = graph.edges.at(cycle[i]);
        const auto& next = graph.edges.at(cycle[(i + 1) % cycle.size()]);
        if (edge.to != next.from) {
            throw std::invalid_argument("Cycle is not a closed directed route");
        }
        const auto adjusted = edge.weight - correction;
        const auto total = sum + adjusted;
        correction = (total - sum) - adjusted;
        sum = total;
    }
    if (!std::isfinite(sum)) {
        throw std::overflow_error("Cycle weight is outside the representable range");
    }
    return sum;
}

std::vector<Cycle> find_negative_cycles(const Graph& graph)
{
    for (const auto& edge : graph.edges) {
        if (edge.from >= graph.vertex_count || edge.to >= graph.vertex_count ||
            !std::isfinite(edge.weight)) {
            throw std::invalid_argument("Invalid graph edge");
        }
    }
    if (graph.edges.empty()) {
        return {};
    }
    const auto absent = std::numeric_limits<std::size_t>::max();
    std::vector<long double> distance(graph.vertex_count, 0);
    std::vector<std::size_t> predecessor(graph.vertex_count, absent);
    std::vector<bool> changed(graph.vertex_count, false);
    for (std::size_t pass = 0; pass < graph.vertex_count; ++pass) {
        bool any = false;
        for (std::size_t id = 0; id < graph.edges.size(); ++id) {
            const auto& edge = graph.edges[id];
            const auto candidate = distance[edge.from] + edge.weight;
            if (!std::isfinite(candidate)) {
                throw std::overflow_error("Distance is outside the representable range");
            }
            if (candidate < distance[edge.to] - numerical_epsilon) {
                distance[edge.to] = candidate;
                predecessor[edge.to] = id;
                if (pass + 1 == graph.vertex_count) {
                    changed[edge.to] = true;
                }
                any = true;
            }
        }
        if (!any) {
            return {};
        }
    }
    std::vector<Cycle> cycles;
    std::vector<bool> recovered(graph.vertex_count, false);
    for (std::size_t seed = 0; seed < graph.vertex_count; ++seed) {
        if (!changed[seed]) {
            continue;
        }
        auto vertex = seed;
        bool valid = true;
        for (std::size_t i = 0; i < graph.vertex_count; ++i) {
            if (predecessor[vertex] == absent) {
                valid = false;
                break;
            }
            vertex = graph.edges[predecessor[vertex]].from;
        }
        if (!valid || recovered[vertex]) {
            continue;
        }
        const auto start = vertex;
        Cycle cycle;
        do {
            recovered[vertex] = true;
            const auto id = predecessor[vertex];
            cycle.push_back(id);
            vertex = graph.edges[id].from;
        } while (vertex != start);
        std::reverse(cycle.begin(), cycle.end());
        std::rotate(cycle.begin(), std::min_element(cycle.begin(), cycle.end()), cycle.end());
        long double scale = 0;
        for (const auto id : cycle) {
            scale += std::max(1.0L, std::abs(graph.edges[id].weight));
        }
        if (cycle_weight(graph, cycle) < -numerical_epsilon * scale) {
            cycles.push_back(std::move(cycle));
        }
    }
    return cycles;
}

}
