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
    return make_object({
        {"id", static_cast<double>(op.id)},
        {"date_created", op.date_created},
        {"date_approved", op.date_approved},
        {"status", op.status},
        {"status_detail", op.status_detail},
        {"operation_type", op.operation_type},
        {"direction", std::string(to_string(op.direction))},
        {"payment_method_id", op.payment_method_id},
        {"payment_type_id", op.payment_type_id},
        {"currency_id", op.currency_id},
        {"description", op.display_title()},
        {"external_reference", op.external_reference},
        {"installments", static_cast<double>(op.installments)},
        {"transaction_amount", op.transaction_amount},
        {"transaction_amount_refunded", op.transaction_amount_refunded},
        {"net_received_amount", op.net_received_amount},
        {"total_paid_amount", op.total_paid_amount},
        {"total_fees", op.total_fees()},
        {"money_release_status", op.money_release_status},
        {"money_release_date", op.money_release_date},
        {"point_of_interaction_type", op.point_of_interaction_type},
        {"live_mode", op.live_mode},
        {"fee_details", Value(std::move(fees))},
    });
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

    return make_object({
        {"type", "Container"},
        {"style", "emphasis"},
        {"items", make_array({
            make_object({
                {"type", "ColumnSet"},
                {"columns", make_array({
                    make_object({
                        {"type", "Column"},
                        {"width", "stretch"},
                        {"items", make_array({
                            make_object({
                                {"type", "TextBlock"},
                                {"text", "MercadoPago Argentina - Operations"},
                                {"size", "large"},
                                {"weight", "bolder"},
                            }),
                            make_object({
                                {"type", "TextBlock"},
                                {"text", subtitle},
                                {"size", "small"},
                                {"color", "accent"},
                            }),
                        })},
                    }),
                    make_object({
                        {"type", "Column"},
                        {"width", "auto"},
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
                {"size", "small"},
            }),
            make_object({
                {"type", "TextBlock"},
                {"text", std::format("Token lookup: env '{}' or Rouen registry key '{}'",
                                     config_.token_config.token_env_var,
                                     config_.token_config.registry_key)},
                {"size", "small"},
                {"color", "light"},
            }),
        })},
    });
}

Value AdaptiveProcessEngine::build_filter_container() const {
    return make_object({
        {"type", "Container"},
        {"separator", true},
        {"items", make_array({
            make_object({
                {"type", "ColumnSet"},
                {"columns", make_array({
                    make_object({
                        {"type", "Column"},
                        {"width", "stretch"},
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
                        {"width", "stretch"},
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
                        {"width", "stretch"},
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
                        {"width", "auto"},
                        {"items", make_array({
                            make_object({
                                {"type", "Input.ChoiceSet"},
                                {"id", "page_size"},
                                {"label", "Page size"},
                                {"value", std::to_string(query_.limit)},
                                {"choices", make_array({
                                    make_choice("10", "10"),
                                    make_choice("15", "15"),
                                    make_choice("25", "25"),
                                    make_choice("50", "50"),
                                })},
                            }),
                        })},
                    }),
                })},
            }),
            make_object({
                {"type", "Input.Text"},
                {"id", "search"},
                {"label", "Filter (description, ID, method, ref)"},
                {"placeholder", "Type to filter current page..."},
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
    Array items;

    if (!last_result_ || last_result_->operations.empty()) {
        items.push_back(make_object({
            {"type", "TextBlock"},
            {"text", "No operations match the active filters."},
            {"color", "light"},
        }));
        return make_object({
            {"type", "Container"},
            {"separator", true},
            {"items", Value(std::move(items))},
        });
    }

    items.reserve(last_result_->operations.size());
    for (const auto& op : last_result_->operations) {
        const std::string title_line = std::format(
            "[{}] {}",
            to_string(op.direction),
            truncate_text(op.display_title(), 48));

        const std::string meta_line = std::format(
            "{} | {} | {} | #{}",
            format_timestamp(op.date_created),
            operation_type_label(op.operation_type),
            op.payment_method_id.empty() ? op.payment_type_id : op.payment_method_id,
            op.id);

        const std::string amount_line = format_amount(op.transaction_amount, op.currency_id);
        const std::string status_line = op.installments > 1
            ? std::format("{} ({}x)", op.status, op.installments)
            : op.status;

        items.push_back(make_object({
            {"type", "Container"},
            {"separator", true},
            {"items", make_array({
                make_object({
                    {"type", "ColumnSet"},
                    {"columns", make_array({
                        make_object({
                            {"type", "Column"},
                            {"width", "stretch"},
                            {"items", make_array({
                                make_object({
                                    {"type", "TextBlock"},
                                    {"text", title_line},
                                    {"weight", "bolder"},
                                }),
                                make_object({
                                    {"type", "TextBlock"},
                                    {"text", meta_line},
                                    {"size", "small"},
                                    {"color", "light"},
                                }),
                            })},
                        }),
                        make_object({
                            {"type", "Column"},
                            {"width", "auto"},
                            {"items", make_array({
                                make_object({
                                    {"type", "TextBlock"},
                                    {"text", amount_line},
                                    {"weight", "bolder"},
                                    {"horizontalAlignment", "right"},
                                }),
                                make_object({
                                    {"type", "TextBlock"},
                                    {"text", status_line},
                                    {"size", "small"},
                                    {"color", std::string(status_color(op.status))},
                                    {"horizontalAlignment", "right"},
                                }),
                            })},
                        }),
                    })},
                }),
                make_object({
                    {"type", "ActionSet"},
                    {"actions", make_array({
                        make_execute_action(
                            std::format("Details #{}", op.id),
                            "inspect",
                            make_object({{"payment_id", std::to_string(op.id)}})),
                    })},
                }),
            })},
        }));
    }

    return make_object({
        {"type", "Container"},
        {"separator", true},
        {"items", Value(std::move(items))},
    });
}

Value AdaptiveProcessEngine::build_detail_view(const Operation& op) const {
    Array facts;
    facts.push_back(make_fact("Operation ID", std::to_string(op.id)));
    facts.push_back(make_fact("Direction", std::string(to_string(op.direction))));
    facts.push_back(make_fact("Description", op.display_title()));
    facts.push_back(make_fact(
        "Status",
        op.status_detail.empty() ? op.status : std::format("{} ({})", op.status, op.status_detail)));
    facts.push_back(make_fact("Operation Type", op.operation_type.empty() ? "-" : op.operation_type));
    facts.push_back(make_fact(
        "Payment Method",
        std::format("{} / {}",
                    op.payment_method_id.empty() ? "-" : op.payment_method_id,
                    op.payment_type_id.empty() ? "-" : op.payment_type_id)));
    facts.push_back(make_fact("Installments", std::to_string(op.installments)));
    facts.push_back(make_fact("Transaction Amount", format_amount(op.transaction_amount, op.currency_id)));
    facts.push_back(make_fact("Total Paid", format_amount(op.total_paid_amount, op.currency_id)));
    facts.push_back(make_fact("Net Received", format_amount(op.net_received_amount, op.currency_id)));
    facts.push_back(make_fact("Refunded", format_amount(op.transaction_amount_refunded, op.currency_id)));
    facts.push_back(make_fact("Total Fees", format_amount(op.total_fees(), op.currency_id)));
    facts.push_back(make_fact("Created", format_timestamp(op.date_created)));
    facts.push_back(make_fact("Approved", format_timestamp(op.date_approved)));
    facts.push_back(make_fact(
        "Money Release",
        op.money_release_status.empty()
            ? format_timestamp(op.money_release_date)
            : std::format("{} ({})", op.money_release_status, format_timestamp(op.money_release_date))));
    facts.push_back(make_fact("External Ref", op.external_reference.empty() ? "-" : op.external_reference));
    facts.push_back(make_fact("Channel", op.point_of_interaction_type.empty() ? "-" : op.point_of_interaction_type));
    facts.push_back(make_fact("Mode", op.live_mode ? "Production" : "Sandbox"));

    Array items;
    items.push_back(make_object({
        {"type", "TextBlock"},
        {"text", std::format("Operation #{}", op.id)},
        {"size", "medium"},
        {"weight", "bolder"},
        {"color", std::string(status_color(op.status))},
    }));
    items.push_back(make_object({
        {"type", "FactSet"},
        {"facts", Value(std::move(facts))},
    }));

    if (!op.fee_details.empty()) {
        Array fee_facts;
        for (const auto& fee : op.fee_details) {
            fee_facts.push_back(make_fact(
                std::format("{} ({})", fee.type, fee.fee_payer),
                format_amount(fee.amount, op.currency_id)));
        }
        items.push_back(make_object({
            {"type", "TextBlock"},
            {"text", "Fee Breakdown"},
            {"weight", "bolder"},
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
