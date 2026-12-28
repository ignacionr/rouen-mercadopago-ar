#pragma once

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mp_ar {

struct HttpHeader {
    std::string name;
    std::string value;
};

struct HttpResponse {
    long status_code{0};
    std::string body;
};

class HttpClient {
public:
    virtual ~HttpClient() = default;

    [[nodiscard]] virtual std::expected<HttpResponse, std::string> get(
        std::string_view url,
        std::span<const HttpHeader> headers = {}) const = 0;
};

class CurlHttpClient final : public HttpClient {
public:
    explicit CurlHttpClient(long timeout_seconds = 15);
    ~CurlHttpClient() override;

    CurlHttpClient(const CurlHttpClient&) = delete;
    CurlHttpClient& operator=(const CurlHttpClient&) = delete;

    [[nodiscard]] std::expected<HttpResponse, std::string> get(
        std::string_view url,
        std::span<const HttpHeader> headers = {}) const override;

    [[nodiscard]] static std::string url_encode(std::string_view value);

private:
    long timeout_seconds_{15};
};

} // namespace mp_ar
