#include "data_loader.hpp"

#include <cmath>
#include <fstream>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace arbitrage {
namespace {

std::string trim(const std::string& value)
{
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> fields;
    std::size_t begin = 0;
    while (true) {
        const auto end = line.find(',', begin);
        fields.push_back(trim(line.substr(begin, end - begin)));
        if (end == std::string::npos) {
            return fields;
        }
        begin = end + 1;
    }
}

}

long double parse_number(const std::string& value)
{
    std::istringstream input(value);
    input.imbue(std::locale::classic());
    long double number = 0;
    input >> std::noskipws >> number;
    if (!input || input.peek() != std::char_traits<char>::eof() || !std::isfinite(number)) {
        throw std::invalid_argument("Invalid finite number: " + value);
    }
    const auto significand = value.substr(0, value.find_first_of("eE"));
    const bool nonzero = significand.find_first_of("123456789") != std::string::npos;
    if ((number == 0 && nonzero) || (number != 0 && !std::isnormal(number))) {
        throw std::invalid_argument("Number is outside the supported range: " + value);
    }
    return number;
}

std::vector<Operation> read_csv(std::istream& input)
{
    const std::vector<std::string> header = {
        "kind", "from_exchange", "from_currency", "to_exchange", "to_currency", "rate", "fee"
    };
    std::string line;
    if (!std::getline(input, line) || split(line) != header) {
        throw std::runtime_error("CSV line 1: expected kind,from_exchange,from_currency,to_exchange,to_currency,rate,fee");
    }
    std::vector<Operation> operations;
    std::set<std::tuple<std::string, std::string, std::string, std::string>> directions;
    std::size_t line_number = 1;
    while (std::getline(input, line)) {
        ++line_number;
        if (trim(line).empty()) {
            continue;
        }
        try {
            const auto fields = split(line);
            if (fields.size() != header.size()) {
                throw std::invalid_argument("Expected exactly 7 fields");
            }
            if (fields[0] != "exchange" && fields[0] != "transfer") {
                throw std::invalid_argument("Kind must be exchange or transfer");
            }
            Operation operation{
                fields[0] == "exchange" ? OperationKind::Exchange : OperationKind::Transfer,
                {fields[1], fields[2]}, {fields[3], fields[4]},
                parse_number(fields[5]), parse_number(fields[6])
            };
            validate_operation(operation);
            if (!directions.emplace(fields[1], fields[2], fields[3], fields[4]).second) {
                throw std::invalid_argument("Duplicate or contradictory directed operation");
            }
            operations.push_back(operation);
        } catch (const std::invalid_argument& error) {
            throw std::runtime_error("CSV line " + std::to_string(line_number) + ": " + error.what());
        }
    }
    if (input.bad() || !input.eof()) {
        throw std::runtime_error("CSV read error after line " + std::to_string(line_number));
    }
    if (operations.empty()) {
        throw std::runtime_error("CSV contains no operations");
    }
    return operations;
}

std::vector<Operation> load_csv(const std::string& path)
{
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Cannot open input file: " + path);
    }
    return read_csv(input);
}

}
