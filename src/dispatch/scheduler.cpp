#include "dispatch/scheduler.hpp"

#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

namespace dispatch {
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

Scheduler::Scheduler(warehouse::Inventory& inventory,
                     std::unique_ptr<DispatchPolicy> policy,
                     audit::Trace& trace)
    : inventory_(inventory), policy_(std::move(policy)), trace_(trace) {
    if (!policy_) {
        throw std::invalid_argument("dispatch policy cannot be null");
    }
}

DispatchDecision Scheduler::submit(const warehouse::Order& order) {
    DispatchDecision decision{false, order.id, "", ""};
    if (!valid_identifier(order.id)) {
        decision.reason = "invalid order id";
        return decision;
    }
    if (!valid_identifier(order.sku)) {
        decision.reason = "invalid sku";
        return decision;
    }
    if (order.quantity <= 0) {
        decision.reason = "invalid quantity";
        return decision;
    }
    const auto candidates = inventory_.available_for(order);
    if (candidates.empty()) {
        decision.reason = "no available station";
        return decision;
    }
    const auto selected = policy_->select(order, candidates);
    if (!selected.has_value()) {
        decision.reason = "no station selected";
        return decision;
    }
    if (!inventory_.reserve(order, *selected)) {
        decision.reason = "reservation rejected";
        return decision;
    }
    trace_.append("DISPATCH " + order.id + " " + *selected);
    decision.accepted = true;
    decision.station_id = *selected;
    decision.reason = "accepted";
    return decision;
}

std::vector<DispatchDecision> Scheduler::submit_all(
    const std::vector<warehouse::Order>& orders) {
    std::vector<DispatchDecision> decisions;
    decisions.reserve(orders.size());
    for (const auto& order : orders) {
        decisions.push_back(submit(order));
    }
    return decisions;
}

bool Scheduler::complete(const std::string& station_id,
                         const std::string& order_id,
                         std::string& failure_reason) {
    if (!valid_identifier(station_id)) {
        failure_reason = "invalid station id";
        return false;
    }
    if (!valid_identifier(order_id)) {
        failure_reason = "invalid order id";
        return false;
    }
    if (!inventory_.finish(station_id, order_id)) {
        failure_reason = "order not held by station";
        return false;
    }
    trace_.append("COMPLETE " + order_id + " " + station_id);
    failure_reason.clear();
    return true;
}

const warehouse::Inventory& Scheduler::inventory() const {
    return inventory_;
}

const audit::Trace& Scheduler::trace() const { return trace_; }

}  // namespace dispatch
