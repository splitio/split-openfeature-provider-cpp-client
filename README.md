# Harness FME OpenFeature C++ Client Provider

Standalone OpenFeature 0.1.5+ provider for the `cpp-client` **client-side** SDK. It uses only the public SDK API and supports boolean, string, integer, double, and object evaluations.

## Dependencies

- C++17 or newer and CMake 3.24+ (CI builds it with GCC 13 as C++17 and with GCC 11 as C++20)
- `split-commons` and `split-client-side` 0.3.x, built from the `cpp-client` tags `split-commons-v0.3.0` and `split-client-side-v0.3.0`
- OpenFeature C++ SDK 0.1.5 or later in 0.1.x
- Abseil 20250814.x
- nlohmann_json 3.11+ (a pinned 3.12.0 fallback is available)

## Build

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_PREFIX_PATH="/path/to/split/prefix;/path/to/openfeature/prefix;/path/to/abseil/prefix" \
  -DOPENFEATURE_VERSION=0.1.5
cmake --build build
ctest --test-dir build --output-on-failure
```

Applications can also use `add_subdirectory` and link `split::openfeature_client`.

## Package archives and scratch images

Create a versioned provider-only tar archive and checksum from a built tree:

```sh
tools/package-release.sh build dist
```

Build the package-only Docker image (the final stage is `FROM scratch`):

```sh
docker build --platform linux/amd64 -t split-openfeature-cpp-client:package .
```

The image exposes the install prefix at `/opt/split-openfeature`; it does not bundle Split, OpenFeature, Abseil, a shell, or build tools. Override `COMMONS_IMAGE` and `PRODUCT_IMAGE` build arguments to use another published `cpp-client` package set. The Dockerfile builds and tests the provider before packaging it.

## Usage

```cpp
#include <split/openfeature/client_side.hpp>
#include "openfeature/openfeature_api.h"

split::client_side::SplitFactory factory("YOUR_CLIENT_SDK_KEY", "user-123");
auto& api = openfeature::OpenFeatureAPI::GetInstance();
api.SetProviderAndWait(std::make_shared<split::client_side::OpenFeatureProvider>(factory));
auto client = api.GetClient();
bool enabled = client->GetBooleanValue("new_checkout", false);
```

Without a targeting key, evaluation uses the factory's full default key. An explicit targeting key and optional trimmed `bucketingKey` select `factory.client(key)`. Evaluations never wait for client memberships: an unready client returns `PROVIDER_NOT_READY` immediately, and later evaluations recover after the client becomes ready. No per-key readiness cache is retained.

Blank and non-string `bucketingKey` values are ignored with a warning and use the targeting key alone. A `bucketingKey` without a targeting key is ignored with a warning and uses the factory's full default key. A bucketing key longer than 250 characters is rejected before calling the Split SDK, with a warning and fallback to the targeting key alone. `targetingKey`, `trafficType`, and `bucketingKey` are reserved and are not forwarded as Split attributes. Unsigned attribute values above `INT64_MAX` and mixed-type lists are dropped with a warning. Identical warnings are emitted only once per provider; the bounded warning history retains at most 32 distinct messages.

Treatments resolve with reason `TARGETING_MATCH`, variant equal to the treatment, and raw treatment configuration in flag metadata under `config` (an empty string when absent). `control` maps to `FLAG_NOT_FOUND`; malformed typed treatments map to `PARSE_ERROR`. Integer and double parsing follows the Dart providers and is locale-independent.

`Shutdown()` destroys the injected factory and is idempotent. Later provider evaluations return `PROVIDER_NOT_READY`.

## Known OpenFeature C++ SDK limitations

OpenFeature C++ 0.1.5 has no tracking or provider-event API. Consequently, tracking and configuration-change events are not exposed, and a provider whose initialization timed out remains in `ERROR` status after Split becomes ready, although evaluations recover. After `OpenFeatureAPI::Shutdown()`, the SDK returns plain defaults without an error code instead of an error from the provider. Fixing these behaviors requires changes in `open-feature/cpp-sdk`.

See [Provider behavior decisions](docs/provider-behavior.md) for the public-API, full-key switching, lifecycle, and error-mapping rationale.

## CI and conformance

The repo-backed Harness pipeline `split_openfeature_provider_cpp_client_package` runs on pull requests and pushes to `main`. It checks formatting, builds and tests as C++17 and C++20, enforces 80% LCOV patch coverage, verifies the archive and checksum, and builds a clean package consumer. Pull requests also run the project's shared `aicr` pipeline, which uses the native Harness AI Code Review agent and the existing `account.aicr_token_secret` service-account secret. AI review requires Harness AI to be enabled. No package is published by CI.

OpenFeature's upstream C++ Gherkin suite exercises the SDK's in-memory provider, not a vendor provider. The cross-language Provider TCK has no C++ suite, so there is currently no public C++ vendor-provider conformance suite to run; the local suite covers behavior and package consumption instead.
