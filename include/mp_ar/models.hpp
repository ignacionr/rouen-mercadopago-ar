#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mp_ar {

enum class OperationDirection {
    Incoming,
    Outgoing,
    Account,
    Unknown,
};

[[nodiscard]] constexpr std::string_view to_string(OperationDirection dir) noexcept {
    switch (dir) {
        case OperationDirection::Incoming: return "IN";
        case OperationDirection::Outgoing: return "OUT";
        case OperationDirection::Account:  return "ACCT";
        case OperationDirection::Unknown:  return "OTHER";
    }
    return "OTHER";
}

struct FeeDetail {
    std::string type;
    std::string fee_payer;
    double amount{0.0};
};

struct AccountInfo {
    std::string id;
    std::string nickname;
    std::string site_id;
    std::string country_id;
};

struct Operation {
    std::int64_t id{0};
    std::string date_created;
    std::string date_approved;
    std::string date_last_updated;
    std::string money_release_date;
    std::string money_release_status;

    std::string status;
    std::string status_detail;
    std::string operation_type;
    std::string payment_method_id;
    std::string payment_type_id;
    std::string currency_id;
    std::string description;
    std::string external_reference;
    std::string point_of_interaction_type;
    std::string business_sub_unit;

    std::string collector_id;
    std::string payer_id;
    OperationDirection direction{OperationDirection::Unknown};

    int installments{1};
    double transaction_amount{0.0};
    double transaction_amount_refunded{0.0};
    double net_received_amount{0.0};
    double total_paid_amount{0.0};
    bool live_mode{true};

    std::vector<FeeDetail> fee_details;

    [[nodiscard]] double total_fees() const noexcept {
        double sum = 0.0;
        for (const auto& fee : fee_details) {
            sum += fee.amount;
        }
        return sum;
    }

    [[nodiscard]] std::string display_title() const {
        if (!description.empty()) {
            return description;
        }
        if (!business_sub_unit.empty()) {
            return business_sub_unit;
        }
        if (!operation_type.empty()) {
            return operation_type;
        }
        return "MercadoPago operation";
    }
};

struct PagingInfo {
    std::int64_t total{0};
    std::int64_t limit{20};
    std::int64_t offset{0};
};

struct SearchQuery {
    std::string sort{"date_created"};
    std::string criteria{"desc"};
    std::string range{"date_created"};
    std::string begin_date;         // e.g. "NOW-30DAYS" or ISO-8601; empty = no bound
    std::string end_date;           // e.g. "NOW" or ISO-8601
    std::string status;             // e.g. "approved", "pending", "rejected", "" = all
    std::string operation_type;     // e.g. "regular_payment", "money_transfer", "" = all
    std::string external_reference; // exact match on external_reference if provided
    std::string local_filter;       // optional client-side substring filter on description/id/method
    std::int64_t limit{15};
    std::int64_t offset{0};
};

struct SearchResult {
    PagingInfo paging{};
    std::vector<Operation> operations;
};

} // namespace mp_ar
