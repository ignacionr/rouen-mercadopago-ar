# rouen-mercadopago-ar

A C++23 [Rouen Adaptive Process](https://github.com/ignacionr/rouen) that integrates with the **MercadoPago Argentina Payments API** (`MLA` / `AR`) to enumerate, filter, paginate, and inspect user operations directly inside a live Rouen Adaptive Card.

## Features

- **Native Rouen Adaptive Process (`stdio` JSON protocol)**: emits compact single-line Adaptive Card v1.5 JSON on `stdout` and processes interactive `Action.Execute` / `Action.Submit` events from `stdin`.
- **Rouen Mesh Registry integration**: resolves the MercadoPago access token at runtime from Rouen's local registry endpoint (`GET /api/mesh/registry?prefix=shared/mercadopago/ar/access_token`), with optional `MERCADOPAGO_ACCESS_TOKEN` environment variable override.
- **Interactive filtering & pagination**: filter operations by period (`7d`, `30d`, `90d`, `12m`, `all`), status (`approved`, `pending`, `in_process`, `rejected`, `cancelled`, `refunded`, `charged_back`), operation type (`regular_payment`, `money_transfer`, `pos_payment`, `recurring_payment`, `account_fund`), page size, and free-text search.
- **Operation inspection**: drill down into any operation (`GET /v1/payments/{id}`) to inspect gross amount, net received, refunds, installments, release status, channel, external reference, COELSA / E2E interbank trace IDs, CVU details, card/FX metadata, and full Argentine fee & tax/perception breakdowns (`fee_details` + `charges_details`).
- **Counterparty & direction resolution**: queries `/users/me` and caches `/users/{id}` counterparty lookups to distinguish `IN`, `OUT`, and `IN-SELF` (same-owner CVU deposits) and resolve generic `"Varios"` transfers into recipient handles and cities.
- **Standalone CLI modes**: `--once` (emit a single Adaptive Card JSON line) and `--json` (emit normalized operations JSON for scripting).
- **Zero embedded secrets**: credentials are never logged, printed to cards, or stored in source control.

## Building

### With Nix (recommended)

```bash
# Build release binary and run unit tests
nix build --max-jobs 2

# Or use an interactive development shell
nix develop --command cmake -G Ninja -B build -S .
nix develop --command cmake --build build -j2
nix develop --command ctest --test-dir build --output-on-failure
```

### Standard CMake (macOS / Linux)

Requires a C++23 compiler (Clang 18+ or GCC 14+), CMake 3.24+, Ninja, `libcurl`, `glaze` (fetched automatically via CMake `FetchContent` if not installed), and optionally `GTest`.

```bash
cmake -G Ninja -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
```

## Storing the MercadoPago Token in Rouen's Shared Registry

Publish your MercadoPago Argentina access token as a persistent shared key on your running Rouen instance (never paste tokens into shell history — pipe from clipboard or a secure secret manager):

```bash
pbpaste | python3 -c '
import sys, json, urllib.request
payload = json.dumps({
    "key": "shared/mercadopago/ar/access_token",
    "value": sys.stdin.read().strip(),
    "ephemeral": False
}).encode()
req = urllib.request.Request(
    "http://127.0.0.1:8081/api/mesh/registry",
    data=payload,
    headers={"Content-Type": "application/json"},
    method="POST"
)
print(urllib.request.urlopen(req).read().decode())
'
```

## Integrating with Rouen

### Option 1: Open directly via URI

In Rouen's command bar or REST API (`POST /api/cards`), open:

```
adaptive-process:/path/to/rouen-mercadopago-ar
```

For example, via Rouen's local REST API:

```bash
curl -X POST http://127.0.0.1:8081/api/cards \
  -H 'Content-Type: application/json' \
  -d '{"uri":"adaptive-process:/path/to/rouen-mercadopago-ar"}'
```

### Option 2: Register an Adaptive Process Profile

Add an entry to `~/.config/rouen/adaptive_process_profiles.json`:

```json
{
  "allowArbitraryCommands": true,
  "profiles": {
    "mercadopago-ar": {
      "title": "MercadoPago Argentina",
      "command": "/path/to/rouen-mercadopago-ar"
    }
  }
}
```

Then open `adaptive-process:mercadopago-ar` in Rouen.

## CLI Options

```
--rouen-url <url>       Rouen local API base URL (default: env ROUEN_API_URL or http://127.0.0.1:8081)
--registry-key <key>    Rouen mesh registry key (default: env ROUEN_REGISTRY_KEY or shared/mercadopago/ar/access_token)
--token-env <var>       Optional env var override for token (default: MERCADOPAGO_ACCESS_TOKEN)
--mp-base-url <url>     MercadoPago API base URL (default: https://api.mercadopago.com)
--period <preset>       Initial period: 7d, 30d, 90d, 365d, all (default: 30d)
--limit <n>             Operations per page, 1..100 (default: 15)
--refresh-ms <ms>       Optional auto-refresh hint in milliseconds (default: 0 = manual)
--once                  Emit one Adaptive Card JSON line and exit
--json                  Output normalized operations JSON and exit
--help                  Show help
```

## Security Notes

- Access tokens are resolved only at runtime from `MERCADOPAGO_ACCESS_TOKEN` or the configured Rouen registry key.
- Error messages and Adaptive Cards report only the credential *source* (never the token value).
- All unit tests run completely offline against mocked HTTP responses with synthetic fixtures.

## License

MIT — see [LICENSE](LICENSE).
