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
    SelfTransfer,
    Account,
    Unknown,
};

[[nodiscard]] constexpr std::string_view to_string(OperationDirection dir) noexcept {
    switch (dir) {
        case OperationDirection::Incoming:     return "IN";
        case OperationDirection::Outgoing:     return "OUT";
        case OperationDirection::SelfTransfer: return "IN-SELF";
        case OperationDirection::Account:      return "ACCT";
        case OperationDirection::Unknown:      return "OTHER";
    }
    return "OTHER";
}

struct FeeDetail {
    std::string type;
    std::string fee_payer;
    double amount{0.0};
};

struct ChargeDetail {
    std::string id;
    std::string name;
    std::string type; // e.g. "tax", "fee", "shipping"
    double rate{0.0};
    double amount{0.0};
    std::string financial_entity;
    std::string mov_detail;
};

struct PeerUserInfo {
    std::string id;
    std::string nickname;
    std::string city;
    std::string state;
    std::string country_id;
    std::string user_type;
    std::string permalink;

    [[nodiscard]] std::string display_label() const {
        std::string label = nickname.empty() ? id : nickname;
        if (!city.empty() && !state.empty()) {
            label += " (" + city + ", " + state + ")";
        } else if (!city.empty()) {
            label += " (" + city + ")";
        }
        return label;
    }
};

struct BankPartyInfo {
    std::string account_holder_name;
    std::string bank_name;
    std::string account_alias;
    std::string account_id;
    std::string transfer_account_id;
    std::string identification;

    [[nodiscard]] bool empty() const noexcept {
        return account_holder_name.empty() &&
               bank_name.empty() &&
               account_alias.empty() &&
               account_id.empty() &&
               transfer_account_id.empty() &&
               identification.empty();
    }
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
    std::string statement_descriptor;

    // Point-of-interaction & transfer flow metadata
    std::string point_of_interaction_type;
    std::string point_of_interaction_sub_type;
    std::string business_unit;
    std::string business_sub_unit;
    std::string business_branch;

    // Interbank / CVU / COELSA trace metadata
    std::string forward_cvu;
    std::string e2e_id;
    std::string bank_transfer_id;
    std::string provider_transaction_id;
    std::string financial_institution;
    std::string origin_bank_id;
    BankPartyInfo bank_payer{};
    BankPartyInfo bank_collector{};

    // Merchant / commerce & card / FX metadata
    std::string commerce_name;
    std::string commerce_mcc;
    std::string commerce_code;
    std::string card_first_six;
    std::string card_last_four;
    std::string cardholder_name;
    std::string foreign_currency;
    double foreign_amount_usd{0.0};
    double fx_rate_usd{0.0};

    // Payer & collector identity metadata
    std::string collector_id;
    std::string collector_id_type;
    std::string collector_id_number;
    std::string payer_id;
    std::string payer_email;
    std::string payer_name;
    std::string payer_id_type;
    std::string payer_id_number;

    bool is_self_transfer{false};
    std::string counterparty_user_id;
    std::optional<PeerUserInfo> counterparty_user;
    OperationDirection direction{OperationDirection::Unknown};

    int installments{1};
    double transaction_amount{0.0};
    double transaction_amount_refunded{0.0};
    double taxes_amount{0.0};
    double net_received_amount{0.0};
    double total_paid_amount{0.0};
    bool live_mode{true};

    std::vector<FeeDetail> fee_details;
    std::vector<ChargeDetail> charges_details;

    [[nodiscard]] double total_fees() const noexcept {
        double sum = 0.0;
        for (const auto& fee : fee_details) {
            sum += fee.amount;
        }
        return sum;
    }

    [[nodiscard]] double total_charges() const noexcept {
        double sum = 0.0;
        for (const auto& ch : charges_details) {
            sum += ch.amount;
        }
        return sum;
    }

    [[nodiscard]] std::string counterparty_summary() const {
        if (!bank_collector.account_holder_name.empty()) {
            if (!bank_collector.bank_name.empty()) {
                return bank_collector.account_holder_name + " (" + bank_collector.bank_name + ")";
            }
            return bank_collector.account_holder_name;
        }
        if (!bank_payer.bank_name.empty() && direction == OperationDirection::Incoming) {
            return bank_payer.bank_name;
        }
        if (counterparty_user && !counterparty_user->nickname.empty()) {
            return "@" + counterparty_user->nickname;
        }
        if (!commerce_name.empty()) {
            return commerce_name;
        }
        if (is_self_transfer && (operation_type == "account_fund" || business_sub_unit == "money_inflows")) {
            return "Your MP CVU (Self-deposit)";
        }
        if (!counterparty_user_id.empty()) {
            return "MP User #" + counterparty_user_id;
        }
        return {};
    }

    [[nodiscard]] std::string display_title() const {
        const std::string party = counterparty_summary();
        const bool generic_desc =
            description.empty() ||
            description == "Varios" ||
            description == "varios" ||
            description == "Bank Transfer";

        if (!generic_desc) {
            if (!party.empty() && party != description && description.find(party) == std::string::npos &&
                (operation_type == "money_transfer" || point_of_interaction_type == "PSP_TRANSFER")) {
                return description + " -> " + party;
            }
            return description;
        }

        if (!commerce_name.empty()) {
            return commerce_name;
        }

        if (!party.empty()) {
            if (direction == OperationDirection::Outgoing) {
                return "Transfer to " + party;
            }
            if (direction == OperationDirection::Incoming || direction == OperationDirection::SelfTransfer) {
                return (description.empty() ? std::string("Deposit") : description) + " (" + party + ")";
            }
            return party;
        }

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

    [[nodiscard]] std::string flow_description() const {
        if (point_of_interaction_type == "PSP_TRANSFER") {
            const std::string rail = (point_of_interaction_sub_type == "INTER_PSP")
                ? "Interbank CVU/CBU"
                : (point_of_interaction_sub_type == "INTRA_PSP" ? "Intra-MercadoPago" : "PSP Transfer");
            if (business_sub_unit == "money_inflows") {
                return is_self_transfer
                    ? (rail + " Inbound Deposit (Self-transfer from your bank)")
                    : (rail + " Inbound Transfer (Received)");
            }
            if (business_sub_unit == "money_outflows") {
                return rail + " Outbound Transfer (Sent)";
            }
            return rail;
        }
        if (point_of_interaction_type == "MP_DEBIT_CARD") {
            return "MercadoPago Card Purchase";
        }
        if (point_of_interaction_type == "INSTORE") {
            return "In-Store / QR Payment";
        }
        if (point_of_interaction_type == "SUBSCRIPTIONS" || operation_type == "recurring_payment") {
            return "Recurring Subscription";
        }
        if (!point_of_interaction_type.empty()) {
            return point_of_interaction_type;
        }
        return operation_type.empty() ? "Operation" : operation_type;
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
    std::string local_filter;       // optional client-side substring filter on description/id/method/counterparty
    std::int64_t limit{15};
    std::int64_t offset{0};
};

struct SearchResult {
    PagingInfo paging{};
    std::vector<Operation> operations;
};

} // namespace mp_ar
