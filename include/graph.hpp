#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace arbitrage {

struct Edge {
    std::size_t from;
    std::size_t to;
    long double weight;
};

struct Graph {
    std::size_t vertex_count = 0;
    std::vector<Edge> edges;
};

struct Vertex {
    std::string exchange;
    std::string currency;
};

enum class OperationKind { Exchange, Transfer };

struct Operation {
    OperationKind kind;
    Vertex from;
    Vertex to;
    long double rate;
    long double fee;
};

struct MarketGraph {
    Graph graph;
    std::vector<Vertex> vertices;
    std::vector<Operation> operations;
};

void validate_operation(const Operation& operation);
long double effective_rate(const Operation& operation);
MarketGraph build_market_graph(const std::vector<Operation>& operations);

}
