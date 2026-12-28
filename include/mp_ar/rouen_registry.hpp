#pragma once

#include "mp_ar/http_client.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace mp_ar {

struct TokenConfig {
    std::string rouen_api_url{"http://127.0.0.1:8081"};
    std::string registry_key{"shared/mercadopago/ar/access_token"};
    std::string token_env_var{"MERCADOPAGO_ACCESS_TOKEN"};
};

struct ResolvedToken {
    std::string access_token;
    std::string source_description; // e.g. "env:MERCADOPAGO_ACCESS_TOKEN" or "rouen-registry:shared/..."
};

class RouenRegistryClient {
public:
    explicit RouenRegistryClient(const HttpClient& http);

    [[nodiscard]] std::expected<std::string, std::string> get_value(
        std::string_view rouen_api_url,
        std::string_view key) const;

    [[nodiscard]] std::expected<ResolvedToken, std::string> resolve_access_token(
        const TokenConfig& config) const;

private:
    const HttpClient& http_;
};

} // namespace mp_ar
