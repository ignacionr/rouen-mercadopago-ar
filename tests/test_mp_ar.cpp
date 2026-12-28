#include "mp_ar/adaptive_card.hpp"
#include "mp_ar/http_client.hpp"
#include "mp_ar/json_util.hpp"
#include "mp_ar/mercadopago_client.hpp"
#include "mp_ar/rouen_registry.hpp"

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

namespace {

class MockHttpClient final : public mp_ar::HttpClient {
public:
    using Handler = std::function<std::expected<mp_ar::HttpResponse, std::string>(
        std::string_view url, std::span<const mp_ar::HttpHeader> headers)>;

    mutable std::vector<std::string> requested_urls;
    mutable std::vector<std::vector<mp_ar::HttpHeader>> requested_headers;
    Handler handler;

    [[nodiscard]] std::expected<mp_ar::HttpResponse, std::string> get(
        std::string_view url,
        std::span<const mp_ar::HttpHeader> headers = {}) const override {
        requested_urls.emplace_back(url);
        requested_headers.emplace_back(headers.begin(), headers.end());
        if (handler) {
            return handler(url, headers);
        }
        return std::unexpected("No mock handler configured");
    }
};

constexpr std::string_view kFakeToken = "MOCK_TOKEN_DO_NOT_LEAK_987654321";

constexpr std::string_view kSampleMeJson = R"json({
  "id": 420001,
  "nickname": "DEMO_USER_AR",
  "site_id": "MLA",
  "country_id": "AR"
})json";

constexpr std::string_view kSamplePeerUserJson = R"json({
  "id": 888777,
  "nickname": "PANADERIA_SUR",
  "country_id": "AR",
  "site_id": "MLA",
  "user_type": "normal",
  "permalink": "http://perfil.mercadolibre.com.ar/PANADERIA_SUR",
  "address": {
    "city": "Buenos Aires",
    "state": "AR-C"
  }
})json";

constexpr std::string_view kSampleSearchJson = R"json({
  "paging": {
    "total": 25,
    "limit": 15,
    "offset": 0
  },
  "results": [
    {
      "id": 100000001,
      "date_created": "2026-06-10T14:35:00.000-03:00",
      "date_approved": "2026-06-10T14:35:02.000-03:00",
      "date_last_updated": "2026-06-10T14:35:02.000-03:00",
      "money_release_date": "2026-06-20T14:35:00.000-03:00",
      "money_release_status": "released",
      "operation_type": "regular_payment",
      "payment_method_id": "visa",
      "payment_type_id": "credit_card",
      "status": "approved",
      "status_detail": "accredited",
      "currency_id": "ARS",
      "description": "Online store order",
      "external_reference": "ORD-2026-001",
      "installments": 3,
      "transaction_amount": 15000.50,
      "transaction_amount_refunded": 0.0,
      "live_mode": true,
      "collector": { "id": 420001 },
      "payer_id": "999001",
      "transaction_details": {
        "net_received_amount": 14120.25,
        "total_paid_amount": 15000.50
      },
      "point_of_interaction": {
        "type": "CHECKOUT",
        "business_info": { "sub_unit": "checkout_pro" }
      },
      "fee_details": [
        { "type": "mercadopago_fee", "amount": 880.25, "fee_payer": "collector" }
      ],
      "charges_details": [
        {
          "id": "ch-1",
          "name": "Percepcion IIBB",
          "type": "tax",
          "rate": 2.0,
          "amounts": { "original": 300.01 },
          "metadata": { "mov_financial_entity": "afip" }
        }
      ]
    },
    {
      "id": 100000002,
      "date_created": "2026-06-09T09:12:00.000-03:00",
      "date_approved": "2026-06-09T09:12:01.000-03:00",
      "operation_type": "money_transfer",
      "payment_method_id": "account_money",
      "payment_type_id": "account_money",
      "status": "approved",
      "status_detail": "accredited",
      "currency_id": "ARS",
      "description": "Varios",
      "external_reference": null,
      "installments": 1,
      "transaction_amount": 3200,
      "live_mode": true,
      "collector": { "id": 888777 },
      "payer_id": "420001",
      "transaction_details": {
        "net_received_amount": 3200,
        "total_paid_amount": 3200
      },
      "point_of_interaction": {
        "type": "PSP_TRANSFER",
        "sub_type": "INTRA_PSP",
        "business_info": { "sub_unit": "money_outflows", "branch": "Intra MP" },
        "transaction_data": { "e2e_id": "E2E-TEST-0001" }
      },
      "fee_details": []
    },
    {
      "id": 100000003,
      "date_created": "2026-06-08T18:00:00.000-03:00",
      "operation_type": "account_fund",
      "payment_method_id": "cvu",
      "payment_type_id": "bank_transfer",
      "status": "approved",
      "status_detail": "accredited",
      "currency_id": "ARS",
      "description": "Bank Transfer",
      "installments": 1,
      "transaction_amount": 50000,
      "live_mode": true,
      "collector_id": 420001,
      "payer": {
        "id": "420001",
        "email": "demo@example.com",
        "identification": { "type": "CUIT", "number": "20000000001" }
      },
      "point_of_interaction": {
        "type": "PSP_TRANSFER",
        "sub_type": "INTER_PSP",
        "business_info": { "sub_unit": "money_inflows" },
        "forward_data": { "cvu": "0000003100000000000000" },
        "transaction_data": {
          "e2e_id": "COELSA1234567890",
          "bank_transfer_id": 7770001
        }
      },
      "transaction_details": {
        "net_received_amount": 50000,
        "total_paid_amount": 50000
      }
    }
  ]
})json";

} // namespace

TEST(RouenRegistryTest, ResolvesTokenFromRegistry) {
    MockHttpClient mock;
    mock.handler = [](std::string_view url, std::span<const mp_ar::HttpHeader>) {
        EXPECT_NE(url.find("/api/mesh/registry?prefix="), std::string_view::npos);
        const auto payload = mp_ar::json::make_object({
            {"shared/mercadopago/ar/access_token", mp_ar::json::make_object({
                {"key", "shared/mercadopago/ar/access_token"},
                {"value", std::string("  ") + std::string(kFakeToken) + "\n"},
                {"is_ephemeral", false},
            })},
        });
        return mp_ar::HttpResponse{.status_code = 200, .body = mp_ar::json::dump_compact(payload)};
    };

    mp_ar::RouenRegistryClient client(mock);
    mp_ar::TokenConfig cfg{};
    cfg.token_env_var = ""; // disable env override for deterministic test

    auto resolved = client.resolve_access_token(cfg);
    ASSERT_TRUE(resolved.has_value()) << resolved.error();
    EXPECT_EQ(resolved->access_token, kFakeToken);
    EXPECT_EQ(resolved->source_description, "rouen-registry:shared/mercadopago/ar/access_token");
    EXPECT_EQ(resolved->source_description.find(kFakeToken), std::string::npos);
}

TEST(RouenRegistryTest, ReportsMissingKeyGracefully) {
    MockHttpClient mock;
    mock.handler = [](std::string_view, std::span<const mp_ar::HttpHeader>) {
        return mp_ar::HttpResponse{.status_code = 200, .body = "{}"};
    };

    mp_ar::RouenRegistryClient client(mock);
    auto val = client.get_value("http://127.0.0.1:8081", "shared/mercadopago/ar/access_token");
    ASSERT_FALSE(val.has_value());
    EXPECT_NE(val.error().find("not found"), std::string::npos);
}

TEST(MercadoPagoClientTest, BuildsSearchUrlWithFiltersAndClamping) {
    mp_ar::SearchQuery q{};
    q.limit = 500;
    q.offset = -10;
    q.status = "approved";
    q.operation_type = "pos_payment";
    q.begin_date = "NOW-30DAYS";
    q.end_date = "NOW";
    q.external_reference = "INV 42";

    const std::string url = mp_ar::MercadoPagoClient::build_search_url("https://api.mercadopago.com/", q);
    EXPECT_NE(url.find("https://api.mercadopago.com/v1/payments/search?"), std::string::npos);
    EXPECT_NE(url.find("limit=100"), std::string::npos);
    EXPECT_NE(url.find("offset=0"), std::string::npos);
    EXPECT_NE(url.find("status=approved"), std::string::npos);
    EXPECT_NE(url.find("operation_type=pos_payment"), std::string::npos);
    EXPECT_NE(url.find("begin_date=NOW-30DAYS"), std::string::npos);
    EXPECT_NE(url.find("external_reference=INV%2042"), std::string::npos);
}

TEST(MercadoPagoClientTest, ParsesRealArgentinaPayloadAndInfersCounterpartyAndSelfTransfer) {
    auto parsed = mp_ar::MercadoPagoClient::parse_search_response(kSampleSearchJson, "420001");
    ASSERT_TRUE(parsed.has_value()) << parsed.error();
    EXPECT_EQ(parsed->paging.total, 25);
    ASSERT_EQ(parsed->operations.size(), 3u);

    const auto& op1 = parsed->operations[0];
    EXPECT_EQ(op1.id, 100000001);
    EXPECT_EQ(op1.direction, mp_ar::OperationDirection::Incoming);
    EXPECT_EQ(op1.counterparty_user_id, "999001");
    EXPECT_DOUBLE_EQ(op1.transaction_amount, 15000.50);
    EXPECT_DOUBLE_EQ(op1.net_received_amount, 14120.25);
    EXPECT_DOUBLE_EQ(op1.total_fees(), 880.25);
    EXPECT_DOUBLE_EQ(op1.total_charges(), 300.01);
    EXPECT_EQ(op1.installments, 3);
    EXPECT_EQ(op1.display_title(), "Online store order");

    const auto& op2 = parsed->operations[1];
    EXPECT_EQ(op2.id, 100000002);
    EXPECT_EQ(op2.direction, mp_ar::OperationDirection::Outgoing);
    EXPECT_EQ(op2.counterparty_user_id, "888777");
    EXPECT_EQ(op2.e2e_id, "E2E-TEST-0001");

    const auto& op3 = parsed->operations[2];
    EXPECT_EQ(op3.id, 100000003);
    EXPECT_TRUE(op3.is_self_transfer);
    EXPECT_EQ(op3.direction, mp_ar::OperationDirection::SelfTransfer);
    EXPECT_EQ(op3.forward_cvu, "0000003100000000000000");
    EXPECT_EQ(op3.e2e_id, "COELSA1234567890");
    EXPECT_EQ(op3.payer_id_type, "CUIT");
    EXPECT_EQ(op3.payer_id_number, "20000000001");
    EXPECT_NE(op3.display_title().find("Self-deposit"), std::string::npos);
}

TEST(AdaptiveEngineTest, ResolvesCounterpartyNicknamesAndEmitsValidSingleLineCard) {
    int peer_lookup_calls = 0;
    MockHttpClient mock;
    mock.handler = [&](std::string_view url, std::span<const mp_ar::HttpHeader> headers)
        -> std::expected<mp_ar::HttpResponse, std::string> {
        if (url.find("/api/mesh/registry") != std::string_view::npos) {
            const auto reg = mp_ar::json::make_object({
                {"shared/mercadopago/ar/access_token", mp_ar::json::make_object({
                    {"value", std::string(kFakeToken)},
                })},
            });
            return mp_ar::HttpResponse{.status_code = 200, .body = mp_ar::json::dump_compact(reg)};
        }
        bool has_bearer = false;
        for (const auto& h : headers) {
            if (h.name == "Authorization" && h.value == std::string("Bearer ") + std::string(kFakeToken)) {
                has_bearer = true;
            }
        }
        EXPECT_TRUE(has_bearer);

        if (url.find("/users/me") != std::string_view::npos) {
            return mp_ar::HttpResponse{.status_code = 200, .body = std::string(kSampleMeJson)};
        }
        if (url.find("/users/888777") != std::string_view::npos) {
            ++peer_lookup_calls;
            return mp_ar::HttpResponse{.status_code = 200, .body = std::string(kSamplePeerUserJson)};
        }
        if (url.find("/users/999001") != std::string_view::npos) {
            return mp_ar::HttpResponse{.status_code = 404, .body = R"({"message":"Not found"})"};
        }
        if (url.find("/v1/payments/search") != std::string_view::npos) {
            return mp_ar::HttpResponse{.status_code = 200, .body = std::string(kSampleSearchJson)};
        }
        if (url.find("/v1/payments/100000001") != std::string_view::npos) {
            mp_ar::json::Value search{};
            EXPECT_EQ(glz::read_json(search, kSampleSearchJson), glz::error_code::none);
            const auto* results = mp_ar::json::find_field(search, "results");
            EXPECT_NE(results, nullptr);
            return mp_ar::HttpResponse{
                .status_code = 200,
                .body = mp_ar::json::dump_compact(results->get_array()[0]),
            };
        }
        if (url.find("/v1/payments/100000002") != std::string_view::npos) {
            mp_ar::json::Value search{};
            EXPECT_EQ(glz::read_json(search, kSampleSearchJson), glz::error_code::none);
            const auto* results = mp_ar::json::find_field(search, "results");
            EXPECT_NE(results, nullptr);
            return mp_ar::HttpResponse{
                .status_code = 200,
                .body = mp_ar::json::dump_compact(results->get_array()[1]),
            };
        }
        return mp_ar::HttpResponse{.status_code = 404, .body = R"({"message":"Not found"})"};
    };

    mp_ar::EngineConfig cfg{};
    cfg.token_config.token_env_var = "";
    mp_ar::AdaptiveProcessEngine engine(mock, cfg);

    const std::string card_line = engine.initialize_and_render();
    EXPECT_EQ(card_line.find('\n'), std::string::npos);
    EXPECT_EQ(card_line.find('\r'), std::string::npos);
    EXPECT_EQ(card_line.find(kFakeToken), std::string::npos);
    EXPECT_EQ(card_line.find(R"("width":"auto")"), std::string::npos);
    EXPECT_EQ(card_line.find(R"("size":"small")"), std::string::npos);
    EXPECT_NE(card_line.find(R"("type":"Table")"), std::string::npos);
    // Generic "Varios" transfer now resolves recipient nickname directly in the table!
    EXPECT_NE(card_line.find("Transfer to @PANADERIA_SUR"), std::string::npos);
    EXPECT_EQ(peer_lookup_calls, 1);

    // Pagination reuses cached counterparty user without extra /users/888777 HTTP requests
    const std::string next_line = engine.handle_input_line(R"({"verb":"next_page","data":{}})");
    EXPECT_EQ(engine.current_query().offset, 15);
    EXPECT_EQ(peer_lookup_calls, 1);
    EXPECT_EQ(next_line.find(kFakeToken), std::string::npos);

    // Inspection of transfer shows resolved counterparty details & profile URL
    const std::string transfer_detail = engine.handle_input_line(
        R"({"verb":"inspect","data":{"payment_id":"100000002"}})");
    ASSERT_TRUE(engine.inspected_operation().has_value());
    EXPECT_NE(transfer_detail.find("PANADERIA_SUR"), std::string::npos);
    EXPECT_NE(transfer_detail.find("Buenos Aires"), std::string::npos);
    EXPECT_NE(transfer_detail.find("E2E-TEST-0001"), std::string::npos);

    // Inspection of payment #100000001 shows Fees & Tax Breakdown (including Percepcion IIBB)
    const std::string payment_detail = engine.handle_input_line(
        R"({"verb":"inspect","data":{"payment_id":"100000001"}})");
    EXPECT_NE(payment_detail.find("Fees & Tax Breakdown"), std::string::npos);
    EXPECT_NE(payment_detail.find("Percepcion IIBB"), std::string::npos);
    EXPECT_EQ(payment_detail.find(kFakeToken), std::string::npos);

    // Back returns to list
    const std::string back_line = engine.handle_input_line(R"({"verb":"back","data":{}})");
    EXPECT_FALSE(engine.inspected_operation().has_value());
    EXPECT_NE(back_line.find("Apply Filters"), std::string::npos);

    // Apply filters can search by counterparty nickname!
    const std::string filtered_line = engine.handle_input_line(
        R"({"verb":"apply_filters","data":{"status":"approved","date_preset":"7d","page_size":"10","search":"PANADERIA"}})");
    EXPECT_EQ(engine.current_query().local_filter, "PANADERIA");
    EXPECT_NE(filtered_line.find("PANADERIA_SUR"), std::string::npos);
}

TEST(AdaptiveEngineTest, RendersErrorCardWhenRegistryUnavailable) {
    MockHttpClient mock;
    mock.handler = [](std::string_view, std::span<const mp_ar::HttpHeader>)
        -> std::expected<mp_ar::HttpResponse, std::string> {
        return std::unexpected("Connection refused");
    };

    mp_ar::EngineConfig cfg{};
    cfg.token_config.token_env_var = "";
    mp_ar::AdaptiveProcessEngine engine(mock, cfg);

    const std::string card_line = engine.initialize_and_render();
    EXPECT_EQ(card_line.find('\n'), std::string::npos);
    mp_ar::json::Value parsed{};
    ASSERT_EQ(glz::read_json(parsed, card_line), glz::error_code::none);
    EXPECT_EQ(mp_ar::json::get_string_or(parsed, "type"), "AdaptiveCard");
    EXPECT_FALSE(engine.last_error().empty());
    EXPECT_NE(card_line.find("Retry Connection"), std::string::npos);
}

TEST(FormattingTest, FormatsArgentineAmountsAndTimestamps) {
    EXPECT_EQ(mp_ar::AdaptiveProcessEngine::format_amount(15000.5, "ARS"), "ARS 15,000.50");
    EXPECT_EQ(mp_ar::AdaptiveProcessEngine::format_amount(1234567.89, "ARS"), "ARS 1,234,567.89");
    EXPECT_EQ(mp_ar::AdaptiveProcessEngine::format_amount(-42.1, "USD"), "USD -42.10");
    EXPECT_EQ(mp_ar::AdaptiveProcessEngine::format_timestamp("2026-06-10T14:35:00.000-03:00"), "2026-06-10 14:35");
}
