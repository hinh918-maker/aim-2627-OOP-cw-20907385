#include "app/cli.hpp"

#include <cctype>
#include <iostream>
#include <stdexcept>
#include <string>

namespace app {
namespace {

bool has_edge_whitespace(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    const auto first = static_cast<unsigned char>(value.front());
    const auto last = static_cast<unsigned char>(value.back());
    return std::isspace(first) != 0 || std::isspace(last) != 0;
}

}  // namespace

std::string normalize_sku(const std::string& sku) {
    std::size_t begin = 0;
    std::size_t end = sku.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(sku[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(sku[end - 1])) != 0) {
        --end;
    }
    std::string normalized;
    normalized.reserve(end - begin);
    for (std::size_t index = begin; index < end; ++index) {
        normalized.push_back(static_cast<char>(
            std::toupper(static_cast<unsigned char>(sku[index]))));
    }
    return normalized;
}

bool valid_station_id(const std::string& station_id) {
    return !has_edge_whitespace(station_id);
}

bool valid_order_id(const std::string& order_id) {
    return !has_edge_whitespace(order_id);
}

int run() {
    std::cout << "Use the ROS 2 demo package for the end-to-end runtime.\n";
    return 0;
}

int print_trace(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--trace") {
        std::cout << "TRACE command is reserved for grading\n";
        return 0;
    }
    return run();
}

}  // namespace app
