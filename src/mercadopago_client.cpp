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

std::string clean_nullable_str(std::string val) {
    if (val == "null" || val == "None") {
        return {};
    }
    return val;
}

BankPartyInfo parse_bank_party(const json::Value* party) {
    BankPartyInfo info{};
    if (party == nullptr || !party->is_object()) {
        return info;
    }
    info.account_holder_name = clean_nullable_str(json::get_string_or(*party, "account_holder_name"));
    info.bank_name = clean_nullable_str(json::get_string_or(*party, "long_name"));
    info.account_alias = clean_nullable_str(json::get_string_or(*party, "account_alias"));
    info.account_id = clean_nullable_str(json::get_string_or(*party, "account_id"));
    info.transfer_account_id = clean_nullable_str(json::get_string_or(*party, "transfer_account_id"));
    if (const auto* ident = json::find_field(*party, "identification"); ident != nullptr) {
        if (ident->is_string()) {
            info.identification = clean_nullable_str(ident->get_string());
        } else if (ident->is_object()) {
            const std::string t = json::get_string_or(*ident, "type");
            const std::string n = json::get_string_or(*ident, "number");
            if (!t.empty() && !n.empty()) {
                info.identification = std::format("{} {}", t, n);
            } else {
                info.identification = n;
            }
        }
    }
    return info;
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
    op.statement_descriptor = json::get_string_or(item, "statement_descriptor");

    op.installments = static_cast<int>(json::get_int64_or(item, "installments", 1));
    op.transaction_amount = json::get_double_or(item, "transaction_amount", 0.0);
    op.transaction_amount_refunded = json::get_double_or(item, "transaction_amount_refunded", 0.0);
    op.taxes_amount = json::get_double_or(item, "taxes_amount", 0.0);
    op.live_mode = json::get_bool_or(item, "live_mode", true);

    if (const auto* td = json::find_field(item, "transaction_details"); td != nullptr && td->is_object()) {
        op.net_received_amount = json::get_double_or(*td, "net_received_amount", 0.0);
        op.total_paid_amount = json::get_double_or(*td, "total_paid_amount", op.transaction_amount);
        op.bank_transfer_id = clean_nullable_str(json::get_string_or(*td, "bank_transfer_id"));
        op.provider_transaction_id = clean_nullable_str(json::get_string_or(*td, "transaction_id"));
        op.financial_institution = clean_nullable_str(json::get_string_or(*td, "financial_institution"));
    } else {
        op.net_received_amount = json::get_double_or(item, "net_received_amount", 0.0);
        op.total_paid_amount = op.transaction_amount;
    }

    if (const auto* card = json::find_field(item, "card"); card != nullptr && card->is_object()) {
        op.card_first_six = json::get_string_or(*card, "first_six_digits");
        op.card_last_four = json::get_string_or(*card, "last_four_digits");
        if (const auto* ch = json::find_field(*card, "cardholder"); ch != nullptr && ch->is_object()) {
            op.cardholder_name = json::get_string_or(*ch, "name");
        }
    }

    if (const auto* poi = json::find_field(item, "point_of_interaction"); poi != nullptr && poi->is_object()) {
        op.point_of_interaction_type = clean_nullable_str(json::get_string_or(*poi, "type"));
        op.point_of_interaction_sub_type = clean_nullable_str(json::get_string_or(*poi, "sub_type"));

        if (const auto* biz = json::find_field(*poi, "business_info"); biz != nullptr && biz->is_object()) {
            op.business_unit = clean_nullable_str(json::get_string_or(*biz, "unit"));
            op.business_sub_unit = clean_nullable_str(json::get_string_or(*biz, "sub_unit"));
            op.business_branch = clean_nullable_str(json::get_string_or(*biz, "branch"));
        }

        if (const auto* fd = json::find_field(*poi, "forward_data"); fd != nullptr && fd->is_object()) {
            op.forward_cvu = clean_nullable_str(json::get_string_or(*fd, "cvu"));
        }

        if (const auto* ptd = json::find_field(*poi, "transaction_data"); ptd != nullptr && ptd->is_object()) {
            op.e2e_id = clean_nullable_str(json::get_string_or(*ptd, "e2e_id"));
            if (op.bank_transfer_id.empty()) {
                op.bank_transfer_id = clean_nullable_str(json::get_string_or(*ptd, "bank_transfer_id"));
            }
            if (op.provider_transaction_id.empty()) {
                op.provider_transaction_id = clean_nullable_str(json::get_string_or(*ptd, "transaction_id"));
            }
            if (op.financial_institution.empty()) {
                op.financial_institution = clean_nullable_str(json::get_string_or(*ptd, "financial_institution"));
            }
            op.foreign_currency = clean_nullable_str(json::get_string_or(*ptd, "transaction_currency"));
            op.foreign_amount_usd = json::get_double_or(*ptd, "transaction_amount_usd", 0.0);
            op.fx_rate_usd = json::get_double_or(*ptd, "transaction_rate_usd", 0.0);

            if (const auto* commerce = json::find_field(*ptd, "commerce"); commerce != nullptr && commerce->is_object()) {
                op.commerce_name = clean_nullable_str(json::get_string_or(*commerce, "name"));
                op.commerce_mcc = clean_nullable_str(json::get_string_or(*commerce, "mcc"));
                op.commerce_code = clean_nullable_str(json::get_string_or(*commerce, "code"));
            }

            if (const auto* bi = json::find_field(*ptd, "bank_info"); bi != nullptr && bi->is_object()) {
                op.origin_bank_id = clean_nullable_str(json::get_string_or(*bi, "origin_bank_id"));
                op.bank_payer = parse_bank_party(json::find_field(*bi, "payer"));
                op.bank_collector = parse_bank_party(json::find_field(*bi, "collector"));
            }
        }
    }

    if (const auto* collector = json::find_field(item, "collector"); collector != nullptr && collector->is_object()) {
        op.collector_id = json::get_string_or(*collector, "id");
        if (const auto* ident = json::find_field(*collector, "identification"); ident != nullptr && ident->is_object()) {
            op.collector_id_type = json::get_string_or(*ident, "type");
            op.collector_id_number = json::get_string_or(*ident, "number");
        }
    } else {
        op.collector_id = json::get_string_or(item, "collector_id");
    }

    op.payer_id = json::get_string_or(item, "payer_id");
    if (const auto* payer = json::find_field(item, "payer"); payer != nullptr && payer->is_object()) {
        if (op.payer_id.empty()) {
            op.payer_id = json::get_string_or(*payer, "id");
        }
        op.payer_email = clean_nullable_str(json::get_string_or(*payer, "email"));
        const std::string fn = clean_nullable_str(json::get_string_or(*payer, "first_name"));
        const std::string ln = clean_nullable_str(json::get_string_or(*payer, "last_name"));
        if (!fn.empty() && !ln.empty()) {
            op.payer_name = fn + " " + ln;
        } else {
            op.payer_name = fn.empty() ? ln : fn;
        }
        if (const auto* ident = json::find_field(*payer, "identification"); ident != nullptr && ident->is_object()) {
            op.payer_id_type = json::get_string_or(*ident, "type");
            op.payer_id_number = json::get_string_or(*ident, "number");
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

    if (const auto* charges = json::find_field(item, "charges_details"); charges != nullptr && charges->is_array()) {
        for (const auto& ch_item : charges->get_array()) {
            if (!ch_item.is_object()) {
                continue;
            }
            double amt = 0.0;
            if (const auto* amounts = json::find_field(ch_item, "amounts"); amounts != nullptr && amounts->is_object()) {
                amt = json::get_double_or(*amounts, "original", 0.0);
            }
            std::string fin_entity;
            std::string mov_det;
            if (const auto* meta = json::find_field(ch_item, "metadata"); meta != nullptr && meta->is_object()) {
                fin_entity = clean_nullable_str(json::get_string_or(*meta, "mov_financial_entity"));
                mov_det = clean_nullable_str(json::get_string_or(*meta, "mov_detail"));
            }
            if (amt > 0.0 || !fin_entity.empty()) {
                op.charges_details.push_back(ChargeDetail{
                    .id = json::get_string_or(ch_item, "id"),
                    .name = json::get_string_or(ch_item, "name"),
                    .type = json::get_string_or(ch_item, "type"),
                    .rate = json::get_double_or(ch_item, "rate", 0.0),
                    .amount = amt,
                    .financial_entity = std::move(fin_entity),
                    .mov_detail = std::move(mov_det),
                });
            }
        }
    }

    // Determine direction & counterparty user ID accurately
    if (!account_user_id.empty()) {
        const bool collector_is_me = (!op.collector_id.empty() && op.collector_id == account_user_id);
        const bool payer_is_me = (!op.payer_id.empty() && op.payer_id == account_user_id);
        op.is_self_transfer = (collector_is_me && payer_is_me);

        if (!op.collector_id.empty() && !collector_is_me) {
            op.counterparty_user_id = op.collector_id;
        } else if (!op.payer_id.empty() && !payer_is_me) {
            op.counterparty_user_id = op.payer_id;
        }

        if (op.operation_type == "card_validation") {
            op.direction = OperationDirection::Account;
        } else if (op.business_sub_unit == "money_inflows" || op.operation_type == "account_fund") {
            op.direction = op.is_self_transfer ? OperationDirection::SelfTransfer : OperationDirection::Incoming;
        } else if (op.business_sub_unit == "money_outflows") {
            op.direction = OperationDirection::Outgoing;
        } else if (collector_is_me && !payer_is_me) {
            op.direction = OperationDirection::Incoming;
        } else if (payer_is_me && !collector_is_me) {
            op.direction = OperationDirection::Outgoing;
        } else if (op.is_self_transfer) {
            op.direction = OperationDirection::SelfTransfer;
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

std::optional<PeerUserInfo> MercadoPagoClient::get_peer_user(std::string_view user_id) const {
    if (user_id.empty()) {
        return std::nullopt;
    }
    const std::string key(user_id);
    if (auto it = peer_cache_.find(key); it != peer_cache_.end()) {
        return it->second;
    }

    const std::string url = std::format("{}/users/{}", base_url_, CurlHttpClient::url_encode(user_id));
    auto resp = http_.get(url, auth_headers());
    if (!resp || resp->status_code < 200 || resp->status_code >= 300) {
        peer_cache_.emplace(key, std::nullopt);
        return std::nullopt;
    }

    json::Value parsed{};
    if (glz::read_json(parsed, resp->body) != glz::error_code::none || !parsed.is_object()) {
        peer_cache_.emplace(key, std::nullopt);
        return std::nullopt;
    }

    PeerUserInfo info{};
    info.id = json::get_string_or(parsed, "id", user_id);
    info.nickname = clean_nullable_str(json::get_string_or(parsed, "nickname"));
    info.country_id = clean_nullable_str(json::get_string_or(parsed, "country_id"));
    info.user_type = clean_nullable_str(json::get_string_or(parsed, "user_type"));
    info.permalink = clean_nullable_str(json::get_string_or(parsed, "permalink"));
    if (const auto* addr = json::find_field(parsed, "address"); addr != nullptr && addr->is_object()) {
        info.city = clean_nullable_str(json::get_string_or(*addr, "city"));
        info.state = clean_nullable_str(json::get_string_or(*addr, "state"));
    }

    std::optional<PeerUserInfo> result = std::move(info);
    peer_cache_.emplace(key, result);
    return result;
}

void MercadoPagoClient::enrich_counterparty(Operation& op) const {
    if (!op.counterparty_user_id.empty() && !op.counterparty_user.has_value()) {
        op.counterparty_user = get_peer_user(op.counterparty_user_id);
    }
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

    for (auto& op : parsed->operations) {
        enrich_counterparty(op);
    }

    if (!query.local_filter.empty()) {
        std::erase_if(parsed->operations, [&](const Operation& op) {
            const std::string id_str = std::to_string(op.id);
            const std::string title = op.display_title();
            const std::string party = op.counterparty_summary();
            return !icontains(title, query.local_filter) &&
                   !icontains(op.description, query.local_filter) &&
                   !icontains(party, query.local_filter) &&
                   !icontains(op.commerce_name, query.local_filter) &&
                   !icontains(op.external_reference, query.local_filter) &&
                   !icontains(op.e2e_id, query.local_filter) &&
                   !icontains(op.forward_cvu, query.local_filter) &&
                   !icontains(op.payer_id_number, query.local_filter) &&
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
    auto op = parse_operation_json(resp->body, account_user_id);
    if (op) {
        enrich_counterparty(*op);
    }
    return op;
}

} // namespace mp_ar
