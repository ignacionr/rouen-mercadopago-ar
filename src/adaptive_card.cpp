#include "mp_ar/adaptive_card.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <format>
#include <map>

namespace mp_ar {

namespace {

using json::Array;
using json::Object;
using json::Value;
using json::make_array;
using json::make_object;

std::string format_with_thousands(double value) {
    const bool negative = value < 0.0;
    const double abs_val = std::abs(value);
    const std::string raw = std::format("{:.2f}", abs_val);
    const auto dot_pos = raw.find('.');
    const std::string int_part = (dot_pos == std::string::npos) ? raw : raw.substr(0, dot_pos);
    const std::string frac_part = (dot_pos == std::string::npos) ? "00" : raw.substr(dot_pos + 1);

    std::string grouped;
    grouped.reserve(int_part.size() + int_part.size() / 3 + 4);
    const std::size_t n = int_part.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0 && (n - i) % 3 == 0) {
            grouped.push_back(',');
        }
        grouped.push_back(int_part[i]);
    }

    return std::format("{}{}.{}", negative ? "-" : "", grouped, frac_part);
}

std::string truncate_text(std::string_view text, std::size_t max_len) {
    if (text.size() <= max_len) {
        return std::string(text);
    }
    if (max_len <= 3) {
        return std::string(text.substr(0, max_len));
    }
    return std::format("{}...", text.substr(0, max_len - 3));
}

Value make_fact(std::string title, std::string value) {
    return make_object({
        {"title", std::move(title)},
        {"value", std::move(value)},
    });
}

Value make_choice(std::string title, std::string value) {
    return make_object({
        {"title", std::move(title)},
        {"value", std::move(value)},
    });
}

Value make_execute_action(std::string title, std::string verb, Value data = make_object()) {
    return make_object({
        {"type", "Action.Execute"},
        {"title", std::move(title)},
        {"verb", std::move(verb)},
        {"data", std::move(data)},
    });
}

Value operation_to_json(const Operation& op) {
    Array fees;
    fees.reserve(op.fee_details.size());
    for (const auto& f : op.fee_details) {
        fees.push_back(make_object({
            {"type", f.type},
            {"fee_payer", f.fee_payer},
            {"amount", f.amount},
        }));
    }
    Array charges;
    charges.reserve(op.charges_details.size());
    for (const auto& c : op.charges_details) {
        charges.push_back(make_object({
            {"name", c.name},
            {"type", c.type},
            {"rate", c.rate},
            {"amount", c.amount},
            {"financial_entity", c.financial_entity},
        }));
    }
    Object obj{
        {"id", static_cast<double>(op.id)},
        {"date_created", op.date_created},
        {"date_approved", op.date_approved},
        {"status", op.status},
        {"status_detail", op.status_detail},
        {"operation_type", op.operation_type},
        {"direction", std::string(to_string(op.direction))},
        {"flow", op.flow_description()},
        {"is_self_transfer", op.is_self_transfer},
        {"counterparty", op.counterparty_summary()},
        {"payment_method_id", op.payment_method_id},
        {"payment_type_id", op.payment_type_id},
        {"currency_id", op.currency_id},
        {"description", op.display_title()},
        {"raw_description", op.description},
        {"commerce_name", op.commerce_name},
        {"external_reference", op.external_reference},
        {"e2e_id", op.e2e_id},
        {"bank_transfer_id", op.bank_transfer_id},
        {"forward_cvu", op.forward_cvu},
        {"installments", static_cast<double>(op.installments)},
        {"transaction_amount", op.transaction_amount},
        {"transaction_amount_refunded", op.transaction_amount_refunded},
        {"net_received_amount", op.net_received_amount},
        {"total_paid_amount", op.total_paid_amount},
        {"total_fees", op.total_fees()},
        {"total_charges", op.total_charges()},
        {"money_release_status", op.money_release_status},
        {"money_release_date", op.money_release_date},
        {"point_of_interaction_type", op.point_of_interaction_type},
        {"point_of_interaction_sub_type", op.point_of_interaction_sub_type},
        {"live_mode", op.live_mode},
        {"fee_details", Value(std::move(fees))},
        {"charges_details", Value(std::move(charges))},
    };
    if (op.counterparty_user) {
        obj["counterparty_user"] = make_object({
            {"id", op.counterparty_user->id},
            {"nickname", op.counterparty_user->nickname},
            {"city", op.counterparty_user->city},
            {"state", op.counterparty_user->state},
            {"permalink", op.counterparty_user->permalink},
        });
    }
    return Value(std::move(obj));
}

} // namespace

AdaptiveProcessEngine::AdaptiveProcessEngine(const HttpClient& http, EngineConfig config)
    : http_(http),
      config_(std::move(config)),
      registry_client_(http),
      date_preset_(config_.default_date_preset) {
    query_.limit = std::clamp<std::int64_t>(config_.default_page_size, 1, 100);
    query_.offset = 0;
    query_.begin_date = map_date_preset_to_begin_date(date_preset_);
    query_.end_date = query_.begin_date.empty() ? "" : "NOW";
}

std::string AdaptiveProcessEngine::format_amount(double amount, std::string_view currency_id) {
    const std::string_view cur = currency_id.empty() ? "ARS" : currency_id;
    return std::format("{} {}", cur, format_with_thousands(amount));
}

std::string AdaptiveProcessEngine::format_timestamp(std::string_view iso_ts) {
    if (iso_ts.size() >= 16 && iso_ts[10] == 'T') {
        return std::format("{} {}", iso_ts.substr(0, 10), iso_ts.substr(11, 5));
    }
    return iso_ts.empty() ? "-" : std::string(iso_ts);
}

std::string AdaptiveProcessEngine::map_date_preset_to_begin_date(std::string_view preset) {
    if (preset == "7d") {
        return "NOW-7DAYS";
    }
    if (preset == "30d") {
        return "NOW-30DAYS";
    }
    if (preset == "90d") {
        return "NOW-90DAYS";
    }
    if (preset == "365d") {
        return "NOW-12MONTHS";
    }
    return {};
}

std::string_view AdaptiveProcessEngine::status_color(std::string_view status) noexcept {
    if (status == "approved") {
        return "good";
    }
    if (status == "pending" || status == "in_process" || status == "authorized" || status == "in_mediation") {
        return "warning";
    }
    if (status == "rejected" || status == "cancelled" || status == "charged_back") {
        return "attention";
    }
    if (status == "refunded") {
        return "accent";
    }
    return "default";
}

std::string_view AdaptiveProcessEngine::operation_type_label(std::string_view op_type) noexcept {
    if (op_type == "regular_payment") {
        return "Payment";
    }
    if (op_type == "pos_payment") {
        return "POS / QR";
    }
    if (op_type == "money_transfer") {
        return "Transfer";
    }
    if (op_type == "recurring_payment") {
        return "Recurring";
    }
    if (op_type == "account_fund") {
        return "Account Fund";
    }
    if (op_type == "card_validation") {
        return "Card Check";
    }
    return op_type.empty() ? "Operation" : op_type;
}

void AdaptiveProcessEngine::update_timestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
#if defined(_WIN32)
    gmtime_s(&tm_utc, &t);
#else
    gmtime_r(&t, &tm_utc);
#endif
    last_updated_ = std::format(
        "{:04d}-{:02d}-{:02d} {:02d}:{:02d}:{:02d} UTC",
        tm_utc.tm_year + 1900,
        tm_utc.tm_mon + 1,
        tm_utc.tm_mday,
        tm_utc.tm_hour,
        tm_utc.tm_min,
        tm_utc.tm_sec);
}

bool AdaptiveProcessEngine::ensure_client() {
    if (mp_client_.has_value()) {
        return true;
    }

    auto resolved = registry_client_.resolve_access_token(config_.token_config);
    if (!resolved) {
        last_error_ = resolved.error();
        return false;
    }

    token_source_ = resolved->source_description;
    mp_client_.emplace(http_, std::move(resolved->access_token), config_.mp_base_url);

    // Fetch /users/me once to identify account site/country and direction (incoming vs outgoing).
    auto acct = mp_client_->get_account_info();
    if (acct) {
        account_ = std::move(*acct);
    }

    return true;
}

void AdaptiveProcessEngine::fetch_current_page() {
    last_error_.clear();
    if (!ensure_client()) {
        update_timestamp();
        return;
    }

    const std::string_view user_id = account_ ? std::string_view(account_->id) : std::string_view{};
    auto res = mp_client_->search_operations(query_, user_id);
    if (!res) {
        last_error_ = res.error();
    } else {
        last_result_ = std::move(*res);
    }
    update_timestamp();
}

void AdaptiveProcessEngine::inspect_payment(std::int64_t payment_id) {
    last_error_.clear();
    if (!ensure_client()) {
        update_timestamp();
        return;
    }

    const std::string_view user_id = account_ ? std::string_view(account_->id) : std::string_view{};
    auto op = mp_client_->get_operation(payment_id, user_id);
    if (op) {
        inspected_op_ = std::move(*op);
        update_timestamp();
        return;
    }

    // Fall back to cached entry from the current page if single-payment GET failed.
    if (last_result_) {
        auto it = std::ranges::find_if(last_result_->operations, [payment_id](const Operation& candidate) {
            return candidate.id == payment_id;
        });
        if (it != last_result_->operations.end()) {
            inspected_op_ = *it;
            update_timestamp();
            return;
        }
    }

    last_error_ = op.error();
    update_timestamp();
}

std::string AdaptiveProcessEngine::initialize_and_render() {
    fetch_current_page();
    return render_card_json();
}

std::expected<std::string, std::string> AdaptiveProcessEngine::fetch_operations_json(bool pretty) {
    if (!ensure_client()) {
        return std::unexpected(last_error_);
    }
    const std::string_view user_id = account_ ? std::string_view(account_->id) : std::string_view{};
    auto res = mp_client_->search_operations(query_, user_id);
    if (!res) {
        return std::unexpected(res.error());
    }

    Array ops;
    ops.reserve(res->operations.size());
    for (const auto& op : res->operations) {
        ops.push_back(operation_to_json(op));
    }

    Object out;
    out["token_source"] = token_source_;
    out["paging"] = make_object({
        {"total", static_cast<double>(res->paging.total)},
        {"limit", static_cast<double>(res->paging.limit)},
        {"offset", static_cast<double>(res->paging.offset)},
    });
    out["count"] = static_cast<double>(ops.size());
    out["operations"] = Value(std::move(ops));
    if (account_) {
        out["account"] = make_object({
            {"site_id", account_->site_id},
            {"country_id", account_->country_id},
        });
    }

    Value root(std::move(out));
    return pretty ? json::dump_pretty(root) : json::dump_compact(root);
}

std::string AdaptiveProcessEngine::handle_input_line(std::string_view line) {
    if (line.empty()) {
        return render_card_json();
    }

    Value payload{};
    if (glz::read_json(payload, line) != glz::error_code::none || !payload.is_object()) {
        return render_card_json();
    }

    std::string verb = json::get_string_or(payload, "verb");
    const Value* data_ptr = json::find_field(payload, "data");
    const Value& data = (data_ptr != nullptr && data_ptr->is_object()) ? *data_ptr : payload;

    if (verb.empty()) {
        verb = json::get_string_or(data, "action");
    }

    if (verb == "tick") {
        if (!inspected_op_) {
            fetch_current_page();
        }
        return render_card_json();
    }

    if (verb == "back") {
        inspected_op_.reset();
        last_error_.clear();
        return render_card_json();
    }

    if (verb == "inspect") {
        const std::string id_str = json::get_string_or(data, "payment_id");
        if (!id_str.empty()) {
            try {
                const std::int64_t payment_id = std::stoll(id_str);
                inspect_payment(payment_id);
            } catch (...) {
                last_error_ = "Invalid payment ID for inspection";
            }
        }
        return render_card_json();
    }

    if (verb == "reset_filters") {
        inspected_op_.reset();
        date_preset_ = config_.default_date_preset;
        query_ = SearchQuery{};
        query_.limit = std::clamp<std::int64_t>(config_.default_page_size, 1, 100);
        query_.begin_date = map_date_preset_to_begin_date(date_preset_);
        query_.end_date = query_.begin_date.empty() ? "" : "NOW";
        fetch_current_page();
        return render_card_json();
    }

    if (verb == "apply_filters" || verb.empty()) {
        inspected_op_.reset();
        if (json::find_field(data, "status") != nullptr) {
            std::string st = json::get_string_or(data, "status");
            query_.status = (st == "all") ? "" : std::move(st);
        }
        if (json::find_field(data, "operation_type") != nullptr) {
            std::string ot = json::get_string_or(data, "operation_type");
            query_.operation_type = (ot == "all") ? "" : std::move(ot);
        }
        if (json::find_field(data, "date_preset") != nullptr) {
            std::string dp = json::get_string_or(data, "date_preset");
            if (!dp.empty()) {
                date_preset_ = std::move(dp);
                query_.begin_date = map_date_preset_to_begin_date(date_preset_);
                query_.end_date = query_.begin_date.empty() ? "" : "NOW";
            }
        }
        if (json::find_field(data, "page_size") != nullptr) {
            const std::string ps = json::get_string_or(data, "page_size");
            if (!ps.empty()) {
                try {
                    query_.limit = std::clamp<std::int64_t>(std::stoll(ps), 1, 100);
                } catch (...) {
                    // keep previous limit
                }
            }
        }
        if (json::find_field(data, "search") != nullptr) {
            query_.local_filter = json::get_string_or(data, "search");
        }
        query_.offset = 0;
        fetch_current_page();
        return render_card_json();
    }

    if (verb == "next_page") {
        inspected_op_.reset();
        const std::int64_t total = last_result_ ? last_result_->paging.total : 0;
        if (query_.offset + query_.limit < total) {
            query_.offset += query_.limit;
        }
        fetch_current_page();
        return render_card_json();
    }

    if (verb == "prev_page") {
        inspected_op_.reset();
        query_.offset = std::max<std::int64_t>(0, query_.offset - query_.limit);
        fetch_current_page();
        return render_card_json();
    }

    if (verb == "refresh" || verb == "retry") {
        if (verb == "retry") {
            mp_client_.reset();
            account_.reset();
        }
        if (inspected_op_) {
            inspect_payment(inspected_op_->id);
        } else {
            fetch_current_page();
        }
        return render_card_json();
    }

    return render_card_json();
}

Value AdaptiveProcessEngine::build_header_container() const {
    const std::string subtitle = account_
        ? std::format("Site {} ({}) | Updated {}",
                      account_->site_id.empty() ? "MLA" : account_->site_id,
                      account_->country_id.empty() ? "AR" : account_->country_id,
                      last_updated_.empty() ? "-" : last_updated_)
        : std::format("Argentina (MLA) | Updated {}",
                      last_updated_.empty() ? "-" : last_updated_);

    const std::string badge_text = last_error_.empty() ? "CONNECTED" : "ERROR";
    const std::string badge_sev = last_error_.empty() ? "normal" : "critical";

    // Use explicit proportional widths (never "auto") so Dear ImGui tables do not
    // shift column widths across multi-frame auto-fit passes.
    return make_object({
        {"type", "Container"},
        {"style", "emphasis"},
        {"items", make_array({
            make_object({
                {"type", "ColumnSet"},
                {"columns", make_array({
                    make_object({
                        {"type", "Column"},
                        {"width", "4"},
                        {"items", make_array({
                            make_object({
                                {"type", "TextBlock"},
                                {"text", "MercadoPago Argentina - Operations"},
                                {"size", "medium"},
                                {"weight", "bolder"},
                            }),
                            make_object({
                                {"type", "TextBlock"},
                                {"text", subtitle},
                                {"color", "accent"},
                            }),
                        })},
                    }),
                    make_object({
                        {"type", "Column"},
                        {"width", "1"},
                        {"items", make_array({
                            make_object({
                                {"type", "Rouen.StatusBadge"},
                                {"text", badge_text},
                                {"severity", badge_sev},
                            }),
                        })},
                    }),
                })},
            }),
        })},
    });
}

Value AdaptiveProcessEngine::build_error_container() const {
    return make_object({
        {"type", "Container"},
        {"style", "attention"},
        {"separator", true},
        {"items", make_array({
            make_object({
                {"type", "TextBlock"},
                {"text", "Unable to load MercadoPago operations"},
                {"weight", "bolder"},
                {"color", "attention"},
            }),
            make_object({
                {"type", "TextBlock"},
                {"text", last_error_},
            }),
            make_object({
                {"type", "TextBlock"},
                {"text", std::format("Token lookup: env '{}' or Rouen registry key '{}'",
                                     config_.token_config.token_env_var,
                                     config_.token_config.registry_key)},
                {"color", "light"},
            }),
        })},
    });
}

Value AdaptiveProcessEngine::build_filter_container() const {
    const std::string limit_str = std::to_string(query_.limit);
    Array page_choices;
    bool has_current_limit = false;
    for (const std::int64_t preset : {5LL, 10LL, 15LL, 25LL, 50LL}) {
        if (preset == query_.limit) {
            has_current_limit = true;
        }
        const std::string s = std::to_string(preset);
        page_choices.push_back(make_choice(s, s));
    }
    if (!has_current_limit) {
        page_choices.push_back(make_choice(limit_str, limit_str));
    }

    return make_object({
        {"type", "Container"},
        {"separator", true},
        {"items", make_array({
            make_object({
                {"type", "ColumnSet"},
                {"columns", make_array({
                    make_object({
                        {"type", "Column"},
                        {"width", "1"},
                        {"items", make_array({
                            make_object({
                                {"type", "Input.ChoiceSet"},
                                {"id", "date_preset"},
                                {"label", "Period"},
                                {"value", date_preset_},
                                {"choices", make_array({
                                    make_choice("Last 7 days", "7d"),
                                    make_choice("Last 30 days", "30d"),
                                    make_choice("Last 90 days", "90d"),
                                    make_choice("Last 12 months", "365d"),
                                    make_choice("All (API default)", "all"),
                                })},
                            }),
                        })},
                    }),
                    make_object({
                        {"type", "Column"},
                        {"width", "1"},
                        {"items", make_array({
                            make_object({
                                {"type", "Input.ChoiceSet"},
                                {"id", "status"},
                                {"label", "Status"},
                                {"value", query_.status.empty() ? std::string("all") : query_.status},
                                {"choices", make_array({
                                    make_choice("All statuses", "all"),
                                    make_choice("Approved", "approved"),
                                    make_choice("Pending", "pending"),
                                    make_choice("In Process", "in_process"),
                                    make_choice("Rejected", "rejected"),
                                    make_choice("Cancelled", "cancelled"),
                                    make_choice("Refunded", "refunded"),
                                    make_choice("Charged Back", "charged_back"),
                                })},
                            }),
                        })},
                    }),
                })},
            }),
            make_object({
                {"type", "ColumnSet"},
                {"columns", make_array({
                    make_object({
                        {"type", "Column"},
                        {"width", "2"},
                        {"items", make_array({
                            make_object({
                                {"type", "Input.ChoiceSet"},
                                {"id", "operation_type"},
                                {"label", "Type"},
                                {"value", query_.operation_type.empty() ? std::string("all") : query_.operation_type},
                                {"choices", make_array({
                                    make_choice("All types", "all"),
                                    make_choice("Regular Payment", "regular_payment"),
                                    make_choice("Money Transfer", "money_transfer"),
                                    make_choice("POS / QR Payment", "pos_payment"),
                                    make_choice("Recurring Payment", "recurring_payment"),
                                    make_choice("Account Fund", "account_fund"),
                                })},
                            }),
                        })},
                    }),
                    make_object({
                        {"type", "Column"},
                        {"width", "1"},
                        {"items", make_array({
                            make_object({
                                {"type", "Input.ChoiceSet"},
                                {"id", "page_size"},
                                {"label", "Page size"},
                                {"value", limit_str},
                                {"choices", Value(std::move(page_choices))},
                            }),
                        })},
                    }),
                })},
            }),
            make_object({
                {"type", "Input.Text"},
                {"id", "search"},
                {"label", "Search"},
                {"placeholder", "Filter by description, ID, method, or reference..."},
                {"value", query_.local_filter},
            }),
        })},
    });
}

Value AdaptiveProcessEngine::build_summary_container() const {
    if (!last_result_) {
        return make_object({
            {"type", "Container"},
            {"items", make_array()},
        });
    }

    const auto& res = *last_result_;
    const std::int64_t total = res.paging.total;
    const std::int64_t shown = static_cast<std::int64_t>(res.operations.size());
    const std::int64_t start_idx = total > 0 ? (query_.offset + 1) : 0;
    const std::int64_t end_idx = std::min<std::int64_t>(total, query_.offset + query_.limit);

    int approved_count = 0;
    int pending_count = 0;
    int rejected_count = 0;
    std::map<std::string, double> currency_totals;

    for (const auto& op : res.operations) {
        if (op.status == "approved") {
            ++approved_count;
            currency_totals[op.currency_id.empty() ? "ARS" : op.currency_id] += op.transaction_amount;
        } else if (op.status == "pending" || op.status == "in_process" || op.status == "authorized") {
            ++pending_count;
        } else if (op.status == "rejected" || op.status == "cancelled") {
            ++rejected_count;
        }
    }

    std::string totals_text = "No approved operations on page";
    if (!currency_totals.empty()) {
        totals_text.clear();
        bool first = true;
        for (const auto& [cur, amt] : currency_totals) {
            if (!first) {
                totals_text += " | ";
            }
            first = false;
            totals_text += format_amount(amt, cur);
        }
    }

    Array facts;
    facts.push_back(make_fact(
        "Total matched",
        std::format("{} (showing {}-{}, {} listed)", total, start_idx, end_idx, shown)));
    facts.push_back(make_fact(
        "Page status",
        std::format("{} approved / {} pending / {} rejected", approved_count, pending_count, rejected_count)));
    facts.push_back(make_fact("Approved volume (page)", totals_text));
    if (!token_source_.empty()) {
        facts.push_back(make_fact("Credential source", token_source_));
    }

    return make_object({
        {"type", "Container"},
        {"separator", true},
        {"items", make_array({
            make_object({
                {"type", "FactSet"},
                {"facts", Value(std::move(facts))},
            }),
        })},
    });
}

Value AdaptiveProcessEngine::build_operations_list() const {
    if (!last_result_ || last_result_->operations.empty()) {
        return make_object({
            {"type", "Container"},
            {"separator", true},
            {"items", make_array({
                make_object({
                    {"type", "TextBlock"},
                    {"text", "No operations match the active filters."},
                    {"color", "light"},
                }),
            })},
        });
    }

    auto make_cell = [](Array cell_items) -> Value {
        return make_object({
            {"type", "TableCell"},
            {"items", Value(std::move(cell_items))},
        });
    };

    auto make_header_cell = [&](std::string text) -> Value {
        Array cell_items;
        cell_items.push_back(make_object({
            {"type", "TextBlock"},
            {"text", std::move(text)},
            {"weight", "bolder"},
            {"color", "accent"},
        }));
        return make_cell(std::move(cell_items));
    };

    Array rows;
    rows.reserve(last_result_->operations.size() + 1);

    // Header row
    rows.push_back(make_object({
        {"type", "TableRow"},
        {"cells", make_array({
            make_header_cell("Date / Channel"),
            make_header_cell("Operation"),
            make_header_cell("Amount / Status"),
            make_header_cell("Action"),
        })},
    }));

    for (const auto& op : last_result_->operations) {
        const std::string title_line = std::format(
            "[{}] {}",
            to_string(op.direction),
            truncate_text(op.display_title(), 54));

        std::string sub_meta = std::format("#{}", op.id);
        if (op.counterparty_user && !op.counterparty_user->city.empty()) {
            sub_meta += std::format(" | {}", op.counterparty_user->city);
        } else if (!op.e2e_id.empty()) {
            sub_meta += std::format(" | COELSA: {}", truncate_text(op.e2e_id, 14));
        } else if (!op.external_reference.empty()) {
            sub_meta += std::format(" | Ref: {}", truncate_text(op.external_reference, 22));
        }
        const std::string id_ref_line = std::move(sub_meta);

        const std::string method_label = op.payment_method_id.empty() ? op.payment_type_id : op.payment_method_id;
        const std::string channel_line = method_label.empty()
            ? std::string(operation_type_label(op.operation_type))
            : std::format("{} ({})", operation_type_label(op.operation_type), method_label);

        const std::string amount_line = format_amount(op.transaction_amount, op.currency_id);
        const std::string status_line = op.installments > 1
            ? std::format("{} ({}x)", op.status, op.installments)
            : op.status;

        Array col_date;
        col_date.push_back(make_object({
            {"type", "TextBlock"},
            {"text", format_timestamp(op.date_created)},
        }));
        col_date.push_back(make_object({
            {"type", "TextBlock"},
            {"text", channel_line},
            {"color", "light"},
        }));

        Array col_desc;
        col_desc.push_back(make_object({
            {"type", "TextBlock"},
            {"text", title_line},
            {"weight", "bolder"},
        }));
        col_desc.push_back(make_object({
            {"type", "TextBlock"},
            {"text", id_ref_line},
            {"color", "light"},
        }));

        Array col_amount;
        col_amount.push_back(make_object({
            {"type", "TextBlock"},
            {"text", amount_line},
            {"weight", "bolder"},
        }));
        col_amount.push_back(make_object({
            {"type", "TextBlock"},
            {"text", status_line},
            {"color", std::string(status_color(op.status))},
        }));

        Array col_action;
        col_action.push_back(make_object({
            {"type", "ActionSet"},
            {"actions", make_array({
                make_execute_action(
                    "Details",
                    "inspect",
                    make_object({{"payment_id", std::to_string(op.id)}})),
            })},
        }));

        rows.push_back(make_object({
            {"type", "TableRow"},
            {"cells", make_array({
                make_cell(std::move(col_date)),
                make_cell(std::move(col_desc)),
                make_cell(std::move(col_amount)),
                make_cell(std::move(col_action)),
            })},
        }));
    }

    // Proportional column weights prevent ImGui auto-fit column jumping across frames
    // and scale cleanly from narrow 460px side-by-side cards up to full-width windows.
    return make_object({
        {"type", "Container"},
        {"separator", true},
        {"items", make_array({
            make_object({
                {"type", "Table"},
                {"columns", make_array({
                    make_object({{"width", "1.35"}}),
                    make_object({{"width", "2.35"}}),
                    make_object({{"width", "1.55"}}),
                    make_object({{"width", "0.75"}}),
                })},
                {"rows", Value(std::move(rows))},
            }),
        })},
    });
}

Value AdaptiveProcessEngine::build_detail_view(const Operation& op) const {
    const std::string_view my_id = account_ ? std::string_view(account_->id) : std::string_view{};

    auto format_account_role = [&](const std::string& uid,
                                   const std::string& name,
                                   const std::string& email,
                                   const std::string& id_type,
                                   const std::string& id_num) -> std::string {
        std::string out;
        if (!uid.empty()) {
            if (!my_id.empty() && uid == my_id) {
                out = account_ && !account_->nickname.empty()
                    ? std::format("Your Account (@{}, #{})", account_->nickname, uid)
                    : std::format("Your Account (#{})", uid);
            } else if (op.counterparty_user && op.counterparty_user->id == uid) {
                out = std::format("@{} (#{})", op.counterparty_user->display_label(), uid);
            } else {
                out = std::format("MP User #{}", uid);
            }
        }
        if (!name.empty()) {
            out += out.empty() ? name : std::format(" | {}", name);
        }
        if (!id_num.empty()) {
            const std::string ident = id_type.empty() ? id_num : std::format("{} {}", id_type, id_num);
            out += out.empty() ? ident : std::format(" | {}", ident);
        }
        if (!email.empty()) {
            out += out.empty() ? email : std::format(" | {}", email);
        }
        return out.empty() ? "-" : out;
    };

    // 1. Summary & Flow
    Array summary_facts;
    summary_facts.push_back(make_fact("Operation ID", std::to_string(op.id)));
    summary_facts.push_back(make_fact("Flow", op.flow_description()));
    summary_facts.push_back(make_fact("Direction", std::string(to_string(op.direction))));
    summary_facts.push_back(make_fact("Description", op.display_title()));
    if (!op.description.empty() && op.description != op.display_title()) {
        summary_facts.push_back(make_fact("Raw Description", op.description));
    }
    summary_facts.push_back(make_fact(
        "Status",
        op.status_detail.empty() ? op.status : std::format("{} ({})", op.status, op.status_detail)));
    summary_facts.push_back(make_fact(
        "Payment Method",
        std::format("{} / {}",
                    op.payment_method_id.empty() ? "-" : op.payment_method_id,
                    op.payment_type_id.empty() ? "-" : op.payment_type_id)));
    summary_facts.push_back(make_fact("Created", format_timestamp(op.date_created)));
    summary_facts.push_back(make_fact("Approved", format_timestamp(op.date_approved)));
    summary_facts.push_back(make_fact(
        "Money Release",
        op.money_release_status.empty()
            ? format_timestamp(op.money_release_date)
            : std::format("{} ({})", op.money_release_status, format_timestamp(op.money_release_date))));
    if (!op.external_reference.empty()) {
        summary_facts.push_back(make_fact("External Ref", op.external_reference));
    }
    summary_facts.push_back(make_fact("Mode", op.live_mode ? "Production" : "Sandbox"));

    // 2. Parties & Counterparty
    Array party_facts;
    if (op.is_self_transfer) {
        party_facts.push_back(make_fact(
            "Counterparty",
            "Same owner (both payer & collector match your MercadoPago account / CUIT)"));
    } else if (op.counterparty_user) {
        std::string cp = "@" + op.counterparty_user->display_label();
        if (!op.counterparty_user->user_type.empty() && op.counterparty_user->user_type != "normal") {
            cp += " [" + op.counterparty_user->user_type + "]";
        }
        cp += " (User #" + op.counterparty_user->id + ")";
        party_facts.push_back(make_fact("Counterparty", std::move(cp)));
    } else if (!op.counterparty_summary().empty()) {
        party_facts.push_back(make_fact("Counterparty", op.counterparty_summary()));
    }

    if (!op.commerce_name.empty() || !op.statement_descriptor.empty()) {
        std::string merch = op.commerce_name.empty() ? op.statement_descriptor : op.commerce_name;
        if (!op.commerce_mcc.empty()) {
            merch += " (MCC " + op.commerce_mcc + ")";
        }
        if (!op.statement_descriptor.empty() && op.statement_descriptor != op.commerce_name) {
            merch += " | Descriptor: " + op.statement_descriptor;
        }
        party_facts.push_back(make_fact("Merchant / Commerce", std::move(merch)));
    }

    party_facts.push_back(make_fact(
        "Payer (Sender)",
        format_account_role(op.payer_id, op.payer_name, op.payer_email, op.payer_id_type, op.payer_id_number)));
    party_facts.push_back(make_fact(
        "Collector (Recipient)",
        format_account_role(op.collector_id, {}, {}, op.collector_id_type, op.collector_id_number)));

    if (!op.bank_payer.empty()) {
        if (!op.bank_payer.bank_name.empty()) {
            party_facts.push_back(make_fact("Sender Bank", op.bank_payer.bank_name));
        }
        if (!op.bank_payer.account_holder_name.empty()) {
            party_facts.push_back(make_fact("Sender Account Holder", op.bank_payer.account_holder_name));
        }
        if (!op.bank_payer.account_alias.empty()) {
            party_facts.push_back(make_fact("Sender Alias", op.bank_payer.account_alias));
        }
        if (!op.bank_payer.account_id.empty()) {
            party_facts.push_back(make_fact("Sender CBU/CVU", op.bank_payer.account_id));
        }
    }

    if (!op.bank_collector.empty()) {
        if (!op.bank_collector.bank_name.empty()) {
            party_facts.push_back(make_fact("Recipient Bank", op.bank_collector.bank_name));
        }
        if (!op.bank_collector.account_holder_name.empty()) {
            party_facts.push_back(make_fact("Recipient Holder", op.bank_collector.account_holder_name));
        }
        if (!op.bank_collector.account_alias.empty()) {
            party_facts.push_back(make_fact("Recipient Alias", op.bank_collector.account_alias));
        }
        const std::string rec_acct = !op.bank_collector.account_id.empty()
            ? op.bank_collector.account_id
            : op.bank_collector.transfer_account_id;
        if (!rec_acct.empty()) {
            party_facts.push_back(make_fact("Recipient CBU/CVU", rec_acct));
        }
    }

    // 3. Amounts, Card & Foreign Exchange
    Array amount_facts;
    amount_facts.push_back(make_fact("Transaction Amount", format_amount(op.transaction_amount, op.currency_id)));
    amount_facts.push_back(make_fact("Total Paid", format_amount(op.total_paid_amount, op.currency_id)));
    amount_facts.push_back(make_fact("Net Received", format_amount(op.net_received_amount, op.currency_id)));
    if (op.transaction_amount_refunded > 0.0) {
        amount_facts.push_back(make_fact("Refunded", format_amount(op.transaction_amount_refunded, op.currency_id)));
    }
    if (op.installments > 1) {
        amount_facts.push_back(make_fact("Installments", std::to_string(op.installments)));
    }
    if (op.total_fees() > 0.0) {
        amount_facts.push_back(make_fact("MercadoPago Fees", format_amount(op.total_fees(), op.currency_id)));
    }
    if (op.total_charges() > 0.0 || op.taxes_amount > 0.0) {
        const double charges_val = op.total_charges() > 0.0 ? op.total_charges() : op.taxes_amount;
        amount_facts.push_back(make_fact("Taxes & Charges", format_amount(charges_val, op.currency_id)));
    }
    if (op.foreign_amount_usd > 0.0) {
        const std::string fx = op.fx_rate_usd > 0.0
            ? std::format("USD {:.2f} (Rate: ARS {:.2f}/USD, orig currency: {})",
                          op.foreign_amount_usd,
                          op.fx_rate_usd,
                          op.foreign_currency.empty() ? "USD" : op.foreign_currency)
            : std::format("USD {:.2f}", op.foreign_amount_usd);
        amount_facts.push_back(make_fact("Foreign Currency", fx));
    }
    if (!op.card_last_four.empty()) {
        std::string card_str = op.card_first_six.empty()
            ? std::format("**** {}", op.card_last_four)
            : std::format("{}******{}", op.card_first_six, op.card_last_four);
        if (!op.cardholder_name.empty()) {
            card_str += " (" + op.cardholder_name + ")";
        }
        amount_facts.push_back(make_fact("Card", std::move(card_str)));
    }

    Array items;
    items.push_back(make_object({
        {"type", "TextBlock"},
        {"text", std::format("Operation #{} - {}", op.id, op.display_title())},
        {"size", "medium"},
        {"weight", "bolder"},
        {"color", std::string(status_color(op.status))},
    }));
    items.push_back(make_object({
        {"type", "FactSet"},
        {"facts", Value(std::move(summary_facts))},
    }));

    items.push_back(make_object({
        {"type", "TextBlock"},
        {"text", "Counterparty & Accounts"},
        {"weight", "bolder"},
        {"color", "accent"},
        {"separator", true},
    }));
    items.push_back(make_object({
        {"type", "FactSet"},
        {"facts", Value(std::move(party_facts))},
    }));
    if (op.counterparty_user && !op.counterparty_user->permalink.empty()) {
        items.push_back(make_object({
            {"type", "ActionSet"},
            {"actions", make_array({
                make_object({
                    {"type", "Action.OpenUrl"},
                    {"title", std::format("Open @{} Profile", op.counterparty_user->nickname)},
                    {"url", op.counterparty_user->permalink},
                }),
            })},
        }));
    }

    items.push_back(make_object({
        {"type", "TextBlock"},
        {"text", "Amounts, Card & FX"},
        {"weight", "bolder"},
        {"color", "accent"},
        {"separator", true},
    }));
    items.push_back(make_object({
        {"type", "FactSet"},
        {"facts", Value(std::move(amount_facts))},
    }));

    // 4. Interbank / CVU / COELSA Trace (when present)
    if (!op.forward_cvu.empty() || !op.e2e_id.empty() || !op.bank_transfer_id.empty() || !op.provider_transaction_id.empty()) {
        Array trace_facts;
        if (!op.point_of_interaction_sub_type.empty() || !op.business_branch.empty()) {
            const std::string rail = op.business_branch.empty()
                ? op.point_of_interaction_sub_type
                : std::format("{} ({})", op.point_of_interaction_sub_type, op.business_branch);
            trace_facts.push_back(make_fact("Transfer Rail", rail));
        }
        if (!op.forward_cvu.empty()) {
            trace_facts.push_back(make_fact("Destination CVU", op.forward_cvu));
        }
        if (!op.e2e_id.empty()) {
            trace_facts.push_back(make_fact("COELSA / E2E ID", op.e2e_id));
        }
        if (!op.bank_transfer_id.empty()) {
            trace_facts.push_back(make_fact("Bank Transfer ID", op.bank_transfer_id));
        }
        if (!op.provider_transaction_id.empty() && op.provider_transaction_id != op.e2e_id) {
            trace_facts.push_back(make_fact("Provider Tx ID", op.provider_transaction_id));
        }
        if (!op.financial_institution.empty()) {
            trace_facts.push_back(make_fact("Financial Institution ID", op.financial_institution));
        }
        items.push_back(make_object({
            {"type", "TextBlock"},
            {"text", "Bank / Interbank Trace"},
            {"weight", "bolder"},
            {"color", "accent"},
            {"separator", true},
        }));
        items.push_back(make_object({
            {"type", "FactSet"},
            {"facts", Value(std::move(trace_facts))},
        }));
    }

    // 5. Fees & Argentine Tax/Perception Breakdown
    if (!op.fee_details.empty() || !op.charges_details.empty()) {
        Array fee_facts;
        for (const auto& fee : op.fee_details) {
            fee_facts.push_back(make_fact(
                std::format("{} ({})", fee.type, fee.fee_payer),
                format_amount(fee.amount, op.currency_id)));
        }
        for (const auto& ch : op.charges_details) {
            std::string label = ch.name.empty() ? ch.type : ch.name;
            if (ch.rate > 0.0) {
                label += std::format(" ({:.1f}%)", ch.rate);
            }
            if (!ch.financial_entity.empty()) {
                label += " [" + ch.financial_entity + "]";
            }
            fee_facts.push_back(make_fact(std::move(label), format_amount(ch.amount, op.currency_id)));
        }
        items.push_back(make_object({
            {"type", "TextBlock"},
            {"text", "Fees & Tax Breakdown"},
            {"weight", "bolder"},
            {"color", "accent"},
            {"separator", true},
        }));
        items.push_back(make_object({
            {"type", "FactSet"},
            {"facts", Value(std::move(fee_facts))},
        }));
    }

    return make_object({
        {"type", "Container"},
        {"separator", true},
        {"items", Value(std::move(items))},
    });
}

Value AdaptiveProcessEngine::build_card_object() const {
    Array body;
    body.push_back(build_header_container());

    if (!last_error_.empty()) {
        body.push_back(build_error_container());
    }

    Array actions;

    if (inspected_op_) {
        body.push_back(build_detail_view(*inspected_op_));
        actions.push_back(make_execute_action("Back to List", "back"));
        actions.push_back(make_execute_action("Refresh", "refresh"));
    } else {
        body.push_back(build_filter_container());
        if (last_result_) {
            body.push_back(build_summary_container());
            body.push_back(build_operations_list());
        }

        actions.push_back(make_execute_action("Apply Filters", "apply_filters"));
        actions.push_back(make_execute_action("Refresh", "refresh"));

        if (query_.offset > 0) {
            actions.push_back(make_execute_action("Prev Page", "prev_page"));
        }
        if (last_result_ && (query_.offset + query_.limit < last_result_->paging.total)) {
            actions.push_back(make_execute_action("Next Page", "next_page"));
        }
        if (!last_error_.empty()) {
            actions.push_back(make_execute_action("Retry Connection", "retry"));
        } else {
            actions.push_back(make_execute_action("Reset Filters", "reset_filters"));
        }
    }

    Object card;
    card["type"] = "AdaptiveCard";
    card["version"] = "1.5";
    card["body"] = Value(std::move(body));
    card["actions"] = Value(std::move(actions));
    if (config_.refresh_interval_ms > 0) {
        card["refreshIntervalMs"] = static_cast<double>(config_.refresh_interval_ms);
    }
    return Value(std::move(card));
}

std::string AdaptiveProcessEngine::render_card_json() const {
    // Compact single-line JSON (no indentation, no literal newlines) required by Rouen's adaptive-process protocol.
    return json::dump_compact(build_card_object());
}

} // namespace mp_ar
