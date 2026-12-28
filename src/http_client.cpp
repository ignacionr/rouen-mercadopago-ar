#include "mp_ar/http_client.hpp"

#include <curl/curl.h>

#include <format>
#include <memory>
#include <mutex>

namespace mp_ar {

namespace {

std::once_flag g_curl_init_flag;

void ensure_curl_global_init() {
    std::call_once(g_curl_init_flag, []() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    });
}

std::size_t write_callback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
    const auto total = size * nmemb;
    auto* output = static_cast<std::string*>(userdata);
    output->append(ptr, total);
    return total;
}

struct CurlDeleter {
    void operator()(CURL* handle) const noexcept {
        if (handle != nullptr) {
            curl_easy_cleanup(handle);
        }
    }
};

struct SlistDeleter {
    void operator()(curl_slist* list) const noexcept {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
    }
};

} // namespace

CurlHttpClient::CurlHttpClient(long timeout_seconds)
    : timeout_seconds_(timeout_seconds) {
    ensure_curl_global_init();
}

CurlHttpClient::~CurlHttpClient() = default;

std::expected<HttpResponse, std::string> CurlHttpClient::get(
    std::string_view url,
    std::span<const HttpHeader> headers) const {
    std::unique_ptr<CURL, CurlDeleter> handle(curl_easy_init());
    if (!handle) {
        return std::unexpected("Failed to initialize libcurl handle");
    }

    std::string url_str(url);
    std::string response_body;

    curl_easy_setopt(handle.get(), CURLOPT_URL, url_str.c_str());
    curl_easy_setopt(handle.get(), CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(handle.get(), CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle.get(), CURLOPT_TIMEOUT, timeout_seconds_);
    curl_easy_setopt(handle.get(), CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(handle.get(), CURLOPT_USERAGENT, "rouen-mercadopago-ar/0.1.0");
    curl_easy_setopt(handle.get(), CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(handle.get(), CURLOPT_WRITEDATA, &response_body);

    std::unique_ptr<curl_slist, SlistDeleter> header_list;
    for (const auto& h : headers) {
        const std::string line = std::format("{}: {}", h.name, h.value);
        auto* next = curl_slist_append(header_list.get(), line.c_str());
        if (next == nullptr) {
            return std::unexpected("Failed to allocate HTTP header list");
        }
        if (!header_list) {
            header_list.reset(next);
        } else {
            (void)header_list.release();
            header_list.reset(next);
        }
    }
    if (header_list) {
        curl_easy_setopt(handle.get(), CURLOPT_HTTPHEADER, header_list.get());
    }

    const CURLcode rc = curl_easy_perform(handle.get());
    if (rc != CURLE_OK) {
        return std::unexpected(std::format("HTTP request failed: {}", curl_easy_strerror(rc)));
    }

    long status_code = 0;
    curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &status_code);

    return HttpResponse{
        .status_code = status_code,
        .body = std::move(response_body),
    };
}

std::string CurlHttpClient::url_encode(std::string_view value) {
    ensure_curl_global_init();
    std::unique_ptr<CURL, CurlDeleter> handle(curl_easy_init());
    if (!handle) {
        return std::string(value);
    }
    char* escaped = curl_easy_escape(handle.get(), value.data(), static_cast<int>(value.size()));
    if (escaped == nullptr) {
        return std::string(value);
    }
    std::string out(escaped);
    curl_free(escaped);
    return out;
}

} // namespace mp_ar
