#include "warehouse/domain.hpp"

#include <cctype>
#include <stdexcept>

namespace warehouse {
namespace {

bool has_edge_whitespace(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    const auto first = static_cast<unsigned char>(value.front());
    const auto last = static_cast<unsigned char>(value.back());
    return std::isspace(first) != 0 || std::isspace(last) != 0;
}

bool valid_identifier(const std::string& value) {
    return !has_edge_whitespace(value);
}

}  // namespace

void Inventory::add_station(const std::string& station_id, int stock) {
    if (!valid_identifier(station_id)) {
        throw std::invalid_argument(
            "station id must be non-empty without edge whitespace");
    }
    if (stock < 0) {
        throw std::invalid_argument("station stock must be non-negative");
    }
    if (stations_.count(station_id) != 0) {
        throw std::invalid_argument("station already registered: " +
                                    station_id);
    }
    stations_.emplace(
        station_id,
        PickStation{station_id, stock, RobotState::idle, std::string()});
}

std::optional<PickStation> Inventory::station(
    const std::string& station_id) const {
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<PickStation> Inventory::stations() const {
    std::vector<PickStation> result;
    result.reserve(stations_.size());
    for (const auto& entry : stations_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<PickStation> Inventory::available_for(const Order& order) const {
    std::vector<PickStation> candidates;
    if (order.quantity <= 0) {
        return candidates;
    }
    for (const auto& entry : stations_) {
        const PickStation& candidate = entry.second;
        if (candidate.robot_state == RobotState::idle &&
            candidate.stock >= order.quantity) {
            candidates.push_back(candidate);
        }
    }
    return candidates;
}

bool Inventory::reserve(const Order& order, const std::string& station_id) {
    if (order.quantity <= 0) {
        return false;
    }
    if (!valid_identifier(order.id) || !valid_identifier(order.sku) ||
        !valid_identifier(station_id)) {
        return false;
    }
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return false;
    }
    PickStation& target = found->second;
    if (target.robot_state != RobotState::idle) {
        return false;
    }
    if (target.stock < order.quantity) {
        return false;
    }
    target.stock -= order.quantity;
    target.robot_state = RobotState::busy;
    target.current_order_id = order.id;
    return true;
}

bool Inventory::finish(const std::string& station_id,
                       const std::string& order_id) {
    if (!valid_identifier(station_id) || !valid_identifier(order_id)) {
        return false;
    }
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return false;
    }
    PickStation& target = found->second;
    if (target.robot_state != RobotState::busy) {
        return false;
    }
    if (target.current_order_id != order_id) {
        return false;
    }
    target.robot_state = RobotState::idle;
    target.current_order_id.clear();
    return true;
}

}  // namespace warehouse
