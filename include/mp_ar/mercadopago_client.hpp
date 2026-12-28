#pragma once

#include "mp_ar/http_client.hpp"
#include "mp_ar/models.hpp"

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace mp_ar {

class MercadoPagoClient {
public:
    explicit MercadoPagoClient(
        const HttpClient& http,
        std::string access_token,
        std::string base_url = "https://api.mercadopago.com");

    [[nodiscard]] std::expected<AccountInfo, std::string> get_account_info() const;

    [[nodiscard]] std::optional<PeerUserInfo> get_peer_user(std::string_view user_id) const;

    [[nodiscard]] std::expected<SearchResult, std::string> search_operations(
        const SearchQuery& query,
        std::string_view account_user_id = {}) const;

    [[nodiscard]] std::expected<Operation, std::string> get_operation(
        std::int64_t payment_id,
        std::string_view account_user_id = {}) const;

    [[nodiscard]] static std::string build_search_url(
        std::string_view base_url,
        const SearchQuery& query);

    [[nodiscard]] static std::expected<SearchResult, std::string> parse_search_response(
        std::string_view json_body,
        std::string_view account_user_id = {});

    [[nodiscard]] static std::expected<Operation, std::string> parse_operation_json(
        std::string_view json_body,
        std::string_view account_user_id = {});

private:
    void enrich_counterparty(Operation& op) const;
    [[nodiscard]] std::vector<HttpHeader> auth_headers() const;
    [[nodiscard]] static std::string format_api_error(long status_code, std::string_view body);

    const HttpClient& http_;
    std::string access_token_;
    std::string base_url_;
    mutable std::unordered_map<std::string, std::optional<PeerUserInfo>> peer_cache_;
};

} // namespace mp_ar
