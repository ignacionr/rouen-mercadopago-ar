#include "mp_ar/rouen_registry.hpp"

#include "mp_ar/json_util.hpp"

#include <cctype>
#include <cstdlib>
#include <format>
#include <unordered_map>

namespace mp_ar {

namespace detail {

struct RegistryEntryDto {
    std::string key;
    std::string value;
    bool is_ephemeral{true};
};

} // namespace detail

namespace {

std::string trim_copy(std::string_view input) {
    std::size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
        ++start;
    }
    std::size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    return std::string(input.substr(start, end - start));
}

std::string strip_trailing_slash(std::string_view url) {
    while (!url.empty() && url.back() == '/') {
        url.remove_suffix(1);
    }
    return std::string(url);
}

} // namespace

RouenRegistryClient::RouenRegistryClient(const HttpClient& http) : http_(http) {}

std::expected<std::string, std::string> RouenRegistryClient::get_value(
    std::string_view rouen_api_url,
    std::string_view key) const {
    if (key.empty()) {
        return std::unexpected("Rouen registry key cannot be empty");
    }

    const std::string base = strip_trailing_slash(rouen_api_url);
    const std::string encoded_key = CurlHttpClient::url_encode(key);
    const std::string url = std::format("{}/api/mesh/registry?prefix={}", base, encoded_key);

    const std::vector<HttpHeader> headers{
        {"Accept", "application/json"},
    };

    auto resp = http_.get(url, headers);
    if (!resp) {
        return std::unexpected(std::format(
            "Unable to query Rouen registry at '{}': {}", base, resp.error()));
    }

    if (resp->status_code < 200 || resp->status_code >= 300) {
        return std::unexpected(std::format(
            "Rouen registry returned HTTP {} for key '{}'", resp->status_code, key));
    }

    std::unordered_map<std::string, detail::RegistryEntryDto> entries;
    const auto err = glz::read<glz::opts{.error_on_unknown_keys = false}>(entries, resp->body);
    if (err) {
        return std::unexpected(std::format(
            "Invalid JSON from Rouen registry: {}", glz::format_error(err, resp->body)));
    }

    auto it = entries.find(std::string(key));
    if (it == entries.end()) {
        return std::unexpected(std::format(
            "Registry key '{}' not found in Rouen mesh registry", key));
    }

    std::string token = trim_copy(it->second.value);
    if (token.empty()) {
        return std::unexpected(std::format(
            "Registry key '{}' is empty", key));
    }

    return token;
}

std::expected<ResolvedToken, std::string> RouenRegistryClient::resolve_access_token(
    const TokenConfig& config) const {
    if (!config.token_env_var.empty()) {
        if (const char* env_val = std::getenv(config.token_env_var.c_str()); env_val != nullptr) {
            std::string trimmed = trim_copy(env_val);
            if (!trimmed.empty()) {
                return ResolvedToken{
                    .access_token = std::move(trimmed),
                    .source_description = std::format("env:{}", config.token_env_var),
                };
            }
        }
    }

    auto reg_val = get_value(config.rouen_api_url, config.registry_key);
    if (!reg_val) {
        return std::unexpected(reg_val.error());
    }

    return ResolvedToken{
        .access_token = std::move(*reg_val),
        .source_description = std::format("rouen-registry:{}", config.registry_key),
    };
}

} // namespace mp_ar
