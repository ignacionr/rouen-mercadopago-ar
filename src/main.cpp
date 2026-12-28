#include "mp_ar/adaptive_card.hpp"
#include "mp_ar/http_client.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

std::string env_or(const char* name, std::string_view fallback) {
    if (const char* val = std::getenv(name); val != nullptr && val[0] != '\0') {
        return std::string(val);
    }
    return std::string(fallback);
}

void print_usage(std::ostream& os, std::string_view prog) {
    os << "Usage: " << prog << " [options]\n"
       << "\n"
       << "Rouen Adaptive Process for enumerating MercadoPago Argentina operations.\n"
       << "By default, runs the Rouen adaptive-process stdio protocol (compact single-line\n"
       << "Adaptive Card JSON on stdout, action payloads on stdin).\n"
       << "\n"
       << "Options:\n"
       << "  --rouen-url <url>       Rouen local API base URL (default: env ROUEN_API_URL or http://127.0.0.1:8081)\n"
       << "  --registry-key <key>    Rouen mesh registry key (default: env ROUEN_REGISTRY_KEY or shared/mercadopago/ar/access_token)\n"
       << "  --token-env <var>       Optional env var override for token (default: MERCADOPAGO_ACCESS_TOKEN)\n"
       << "  --mp-base-url <url>     MercadoPago API base URL (default: https://api.mercadopago.com)\n"
       << "  --period <preset>       Initial period: 7d, 30d, 90d, 365d, all (default: 30d)\n"
       << "  --limit <n>             Operations per page, 1..100 (default: 15)\n"
       << "  --refresh-ms <ms>       Optional auto-refresh hint in milliseconds (default: 0 = manual)\n"
       << "  --once                  Emit one Adaptive Card JSON line and exit\n"
       << "  --json                  Output normalized operations JSON and exit (CLI mode)\n"
       << "  --help                  Show this help message\n";
}

} // namespace

int main(int argc, char** argv) {
    mp_ar::EngineConfig config{};
    config.token_config.rouen_api_url = env_or("ROUEN_API_URL", "http://127.0.0.1:8081");
    config.token_config.registry_key = env_or("ROUEN_REGISTRY_KEY", "shared/mercadopago/ar/access_token");
    config.token_config.token_env_var = "MERCADOPAGO_ACCESS_TOKEN";
    config.mp_base_url = env_or("MERCADOPAGO_API_URL", "https://api.mercadopago.com");

    bool once_mode = false;
    bool json_mode = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        auto next_arg = [&](std::string_view flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << flag << "\n";
                std::exit(2);
            }
            return std::string(argv[++i]);
        };

        if (arg == "--help" || arg == "-h") {
            print_usage(std::cout, argv[0]);
            return 0;
        } else if (arg == "--rouen-url") {
            config.token_config.rouen_api_url = next_arg(arg);
        } else if (arg == "--registry-key") {
            config.token_config.registry_key = next_arg(arg);
        } else if (arg == "--token-env") {
            config.token_config.token_env_var = next_arg(arg);
        } else if (arg == "--mp-base-url") {
            config.mp_base_url = next_arg(arg);
        } else if (arg == "--period") {
            config.default_date_preset = next_arg(arg);
        } else if (arg == "--limit") {
            try {
                config.default_page_size = std::stoll(next_arg(arg));
            } catch (...) {
                std::cerr << "Invalid --limit value\n";
                return 2;
            }
        } else if (arg == "--refresh-ms") {
            try {
                config.refresh_interval_ms = std::stoi(next_arg(arg));
            } catch (...) {
                std::cerr << "Invalid --refresh-ms value\n";
                return 2;
            }
        } else if (arg == "--once") {
            once_mode = true;
        } else if (arg == "--json") {
            json_mode = true;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(std::cerr, argv[0]);
            return 2;
        }
    }

    mp_ar::CurlHttpClient http_client{};
    mp_ar::AdaptiveProcessEngine engine(http_client, std::move(config));

    if (json_mode) {
        auto result = engine.fetch_operations_json(true);
        if (!result) {
            std::cerr << "Error: " << result.error() << "\n";
            return 1;
        }
        std::cout << *result << '\n' << std::flush;
        return 0;
    }

    // Rouen Adaptive Process protocol: emit first compact card JSON line immediately.
    std::cout << engine.initialize_and_render() << '\n' << std::flush;

    if (once_mode) {
        return 0;
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::cout << engine.handle_input_line(line) << '\n' << std::flush;
    }

    return 0;
}
