#include "mp_ar/mercadopago_client.hpp"

#include "mp_ar/json_util.hpp"

#include <algorithm>
#include <cctype>
#include <format>

namespace mp_ar {

namespace {

std::string strip_trailing_slash(std::string_view url) {
    while (!url.empty() && url.back() == '/') {
        url.remove_suffix(1);
    }
    return std::string(url);
}

Operation parse_operation_object(const json::Value& item, std::string_view account_user_id) {
    Operation op{};
    op.id = json::get_int64_or(item, "id", 0);
    op.date_created = json::get_string_or(item, "date_created");
    op.date_approved = json::get_string_or(item, "date_approved");
    op.date_last_updated = json::get_string_or(item, "date_last_updated");
    op.money_release_date = json::get_string_or(item, "money_release_date");
    op.money_release_status = json::get_string_or(item, "money_release_status");

    op.status = json::get_string_or(item, "status");
    op.status_detail = json::get_string_or(item, "status_detail");
    op.operation_type = json::get_string_or(item, "operation_type");
    op.payment_method_id = json::get_string_or(item, "payment_method_id");
    op.payment_type_id = json::get_string_or(item, "payment_type_id");
    op.currency_id = json::get_string_or(item, "currency_id", "ARS");
    op.description = json::get_string_or(item, "description");
    op.external_reference = json::get_string_or(item, "external_reference");

    op.installments = static_cast<int>(json::get_int64_or(item, "installments", 1));
    op.transaction_amount = json::get_double_or(item, "transaction_amount", 0.0);
    op.transaction_amount_refunded = json::get_double_or(item, "transaction_amount_refunded", 0.0);
    op.live_mode = json::get_bool_or(item, "live_mode", true);

    if (const auto* td = json::find_field(item, "transaction_details"); td != nullptr && td->is_object()) {
        op.net_received_amount = json::get_double_or(*td, "net_received_amount", 0.0);
        op.total_paid_amount = json::get_double_or(*td, "total_paid_amount", op.transaction_amount);
    } else {
        op.net_received_amount = json::get_double_or(item, "net_received_amount", 0.0);
        op.total_paid_amount = op.transaction_amount;
    }

    if (const auto* poi = json::find_field(item, "point_of_interaction"); poi != nullptr && poi->is_object()) {
        op.point_of_interaction_type = json::get_string_or(*poi, "type");
        if (const auto* biz = json::find_field(*poi, "business_info"); biz != nullptr && biz->is_object()) {
            op.business_sub_unit = json::get_string_or(*biz, "sub_unit");
        }
    }

    if (const auto* collector = json::find_field(item, "collector"); collector != nullptr && collector->is_object()) {
        op.collector_id = json::get_string_or(*collector, "id");
    } else {
        op.collector_id = json::get_string_or(item, "collector_id");
    }

    op.payer_id = json::get_string_or(item, "payer_id");
    if (op.payer_id.empty()) {
        if (const auto* payer = json::find_field(item, "payer"); payer != nullptr && payer->is_object()) {
            op.payer_id = json::get_string_or(*payer, "id");
        }
    }

    if (const auto* fees = json::find_field(item, "fee_details"); fees != nullptr && fees->is_array()) {
        for (const auto& fee_item : fees->get_array()) {
            if (!fee_item.is_object()) {
                continue;
            }
            op.fee_details.push_back(FeeDetail{
                .type = json::get_string_or(fee_item, "type"),
                .fee_payer = json::get_string_or(fee_item, "fee_payer"),
                .amount = json::get_double_or(fee_item, "amount", 0.0),
            });
        }
    }

    if (op.operation_type == "account_fund" || op.operation_type == "card_validation") {
        op.direction = OperationDirection::Account;
    } else if (!account_user_id.empty()) {
        if (!op.collector_id.empty() && op.collector_id == account_user_id) {
            op.direction = OperationDirection::Incoming;
        } else if (!op.payer_id.empty() && op.payer_id == account_user_id) {
            op.direction = OperationDirection::Outgoing;
        } else {
            op.direction = OperationDirection::Account;
        }
    } else {
        op.direction = OperationDirection::Unknown;
    }

    return op;
}

bool icontains(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle.begin(), needle.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        });
    return it != haystack.end();
}

} // namespace

MercadoPagoClient::MercadoPagoClient(
    const HttpClient& http,
    std::string access_token,
    std::string base_url)
    : http_(http),
      access_token_(std::move(access_token)),
      base_url_(strip_trailing_slash(base_url)) {}

std::vector<HttpHeader> MercadoPagoClient::auth_headers() const {
    return {
        {"Authorization", std::format("Bearer {}", access_token_)},
        {"Accept", "application/json"},
    };
}

std::string MercadoPagoClient::format_api_error(long status_code, std::string_view body) {
    json::Value parsed{};
    if (!glz::read_json(parsed, body) && parsed.is_object()) {
        const std::string msg = json::get_string_or(parsed, "message");
        const std::string err = json::get_string_or(parsed, "error");
        if (!msg.empty() && !err.empty()) {
            return std::format("MercadoPago API HTTP {} ({}): {}", status_code, err, msg);
        }
        if (!msg.empty()) {
            return std::format("MercadoPago API HTTP {}: {}", status_code, msg);
        }
    }
    return std::format("MercadoPago API returned HTTP {}", status_code);
}

std::expected<AccountInfo, std::string> MercadoPagoClient::get_account_info() const {
    const std::string url = std::format("{}/users/me", base_url_);
    auto resp = http_.get(url, auth_headers());
    if (!resp) {
        return std::unexpected(resp.error());
    }
    if (resp->status_code < 200 || resp->status_code >= 300) {
        return std::unexpected(format_api_error(resp->status_code, resp->body));
    }

    json::Value parsed{};
    if (const auto err = glz::read_json(parsed, resp->body); err) {
        return std::unexpected(std::format("Failed to parse /users/me JSON: {}", glz::format_error(err, resp->body)));
    }
    if (!parsed.is_object()) {
        return std::unexpected("Unexpected /users/me JSON shape");
    }

    return AccountInfo{
        .id = json::get_string_or(parsed, "id"),
        .nickname = json::get_string_or(parsed, "nickname"),
        .site_id = json::get_string_or(parsed, "site_id"),
        .country_id = json::get_string_or(parsed, "country_id"),
    };
}

std::string MercadoPagoClient::build_search_url(
    std::string_view base_url,
    const SearchQuery& query) {
    std::string url = std::format("{}/v1/payments/search", strip_trailing_slash(base_url));
    bool first = true;
    auto append_param = [&](std::string_view name, std::string_view val) {
        if (val.empty()) {
            return;
        }
        url += (first ? '?' : '&');
        first = false;
        url += name;
        url += '=';
        url += CurlHttpClient::url_encode(val);
    };

    const std::int64_t clamped_limit = std::clamp<std::int64_t>(query.limit, 1, 100);
    const std::int64_t clamped_offset = std::max<std::int64_t>(query.offset, 0);

    append_param("sort", query.sort.empty() ? "date_created" : query.sort);
    append_param("criteria", query.criteria.empty() ? "desc" : query.criteria);
    append_param("limit", std::to_string(clamped_limit));
    append_param("offset", std::to_string(clamped_offset));

    if (!query.begin_date.empty() || !query.end_date.empty()) {
        append_param("range", query.range.empty() ? "date_created" : query.range);
        append_param("begin_date", query.begin_date);
        append_param("end_date", query.end_date.empty() ? "NOW" : query.end_date);
    }

    append_param("status", query.status);
    append_param("operation_type", query.operation_type);
    append_param("external_reference", query.external_reference);

    return url;
}

std::expected<SearchResult, std::string> MercadoPagoClient::parse_search_response(
    std::string_view json_body,
    std::string_view account_user_id) {
    json::Value parsed{};
    if (const auto err = glz::read_json(parsed, json_body); err) {
        return std::unexpected(std::format(
            "Failed to parse payments search JSON: {}", glz::format_error(err, json_body)));
    }
    if (!parsed.is_object()) {
        return std::unexpected("Unexpected /v1/payments/search response (expected JSON object)");
    }

    SearchResult result{};
    if (const auto* paging = json::find_field(parsed, "paging"); paging != nullptr && paging->is_object()) {
        result.paging.total = json::get_int64_or(*paging, "total", 0);
        result.paging.limit = json::get_int64_or(*paging, "limit", 20);
        result.paging.offset = json::get_int64_or(*paging, "offset", 0);
    }

    if (const auto* results = json::find_field(parsed, "results"); results != nullptr && results->is_array()) {
        const auto& arr = results->get_array();
        result.operations.reserve(arr.size());
        for (const auto& item : arr) {
            if (item.is_object()) {
                result.operations.push_back(parse_operation_object(item, account_user_id));
            }
        }
    }

    return result;
}

std::expected<Operation, std::string> MercadoPagoClient::parse_operation_json(
    std::string_view json_body,
    std::string_view account_user_id) {
    json::Value parsed{};
    if (const auto err = glz::read_json(parsed, json_body); err) {
        return std::unexpected(std::format(
            "Failed to parse payment JSON: {}", glz::format_error(err, json_body)));
    }
    if (!parsed.is_object()) {
        return std::unexpected("Unexpected payment JSON (expected JSON object)");
    }
    return parse_operation_object(parsed, account_user_id);
}

std::expected<SearchResult, std::string> MercadoPagoClient::search_operations(
    const SearchQuery& query,
    std::string_view account_user_id) const {
    const std::string url = build_search_url(base_url_, query);
    auto resp = http_.get(url, auth_headers());
    if (!resp) {
        return std::unexpected(resp.error());
    }
    if (resp->status_code < 200 || resp->status_code >= 300) {
        return std::unexpected(format_api_error(resp->status_code, resp->body));
    }

    auto parsed = parse_search_response(resp->body, account_user_id);
    if (!parsed) {
        return parsed;
    }

    if (!query.local_filter.empty()) {
        std::erase_if(parsed->operations, [&](const Operation& op) {
            const std::string id_str = std::to_string(op.id);
            return !icontains(op.description, query.local_filter) &&
                   !icontains(op.external_reference, query.local_filter) &&
                   !icontains(op.payment_method_id, query.local_filter) &&
                   !icontains(op.operation_type, query.local_filter) &&
                   !icontains(op.status, query.local_filter) &&
                   !icontains(id_str, query.local_filter);
        });
    }

    return parsed;
}

std::expected<Operation, std::string> MercadoPagoClient::get_operation(
    std::int64_t payment_id,
    std::string_view account_user_id) const {
    const std::string url = std::format("{}/v1/payments/{}", base_url_, payment_id);
    auto resp = http_.get(url, auth_headers());
    if (!resp) {
        return std::unexpected(resp.error());
    }
    if (resp->status_code < 200 || resp->status_code >= 300) {
        return std::unexpected(format_api_error(resp->status_code, resp->body));
    }
    return parse_operation_json(resp->body, account_user_id);
}

} // namespace mp_ar
