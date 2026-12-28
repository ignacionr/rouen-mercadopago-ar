#pragma once

#include "mp_ar/http_client.hpp"
#include "mp_ar/json_util.hpp"
#include "mp_ar/mercadopago_client.hpp"
#include "mp_ar/models.hpp"
#include "mp_ar/rouen_registry.hpp"

#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace mp_ar {

struct EngineConfig {
    TokenConfig token_config{};
    std::string mp_base_url{"https://api.mercadopago.com"};
    std::string default_date_preset{"30d"};
    std::int64_t default_page_size{15};
    int refresh_interval_ms{0}; // 0 = manual refresh (avoids unnecessary API polling)
};

class AdaptiveProcessEngine {
public:
    AdaptiveProcessEngine(const HttpClient& http, EngineConfig config = {});

    // Initializes token + account info + initial operations list and returns compact card JSON.
    [[nodiscard]] std::string initialize_and_render();

    // Processes one JSON line received on stdin from Rouen and returns the next compact card JSON.
    [[nodiscard]] std::string handle_input_line(std::string_view line);

    // Renders the current state as a compact single-line Adaptive Card JSON string.
    [[nodiscard]] std::string render_card_json() const;

    // Fetches current query directly and returns pretty-printed JSON (for --json CLI mode).
    [[nodiscard]] std::expected<std::string, std::string> fetch_operations_json(bool pretty = true);

    // Exposed for unit testing and formatting reuse.
    [[nodiscard]] static std::string format_amount(double amount, std::string_view currency_id);
    [[nodiscard]] static std::string format_timestamp(std::string_view iso_ts);
    [[nodiscard]] static std::string map_date_preset_to_begin_date(std::string_view preset);
    [[nodiscard]] static std::string_view status_color(std::string_view status) noexcept;
    [[nodiscard]] static std::string_view operation_type_label(std::string_view op_type) noexcept;

    [[nodiscard]] const SearchQuery& current_query() const noexcept { return query_; }
    [[nodiscard]] const std::optional<Operation>& inspected_operation() const noexcept { return inspected_op_; }
    [[nodiscard]] const std::string& last_error() const noexcept { return last_error_; }

private:
    bool ensure_client();
    void fetch_current_page();
    void inspect_payment(std::int64_t payment_id);
    void update_timestamp();

    [[nodiscard]] json::Value build_card_object() const;
    [[nodiscard]] json::Value build_header_container() const;
    [[nodiscard]] json::Value build_error_container() const;
    [[nodiscard]] json::Value build_filter_container() const;
    [[nodiscard]] json::Value build_summary_container() const;
    [[nodiscard]] json::Value build_operations_list() const;
    [[nodiscard]] json::Value build_detail_view(const Operation& op) const;

    const HttpClient& http_;
    EngineConfig config_;
    RouenRegistryClient registry_client_;

    std::optional<MercadoPagoClient> mp_client_;
    std::string token_source_;
    std::optional<AccountInfo> account_;
    SearchQuery query_{};
    std::string date_preset_{"30d"};
    std::optional<SearchResult> last_result_;
    std::optional<Operation> inspected_op_;
    std::string last_error_;
    std::string last_updated_;
};

} // namespace mp_ar
