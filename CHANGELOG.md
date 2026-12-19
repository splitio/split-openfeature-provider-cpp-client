# Changelog

## 0.3.0 (unreleased)

- Requires `split-commons` and `split-client-side` 0.3.x (built from the `cpp-client` tags `split-commons-v0.3.0` and `split-client-side-v0.3.0`); 0.2.x is no longer accepted. The SDK's soname is now 0.3. The provider's own API is unchanged.
- The package image builds from the `cpp-client` 0.3.0 images, and CI defaults `cpp_client_tag` to `split-client-side-v0.3.0`.

## 0.2.0 - 2026-12-18

- Requires `split-commons` and `split-client-side` 0.2.x (built from the `cpp-client` tags `split-commons-v0.2.0` and `split-client-side-v0.2.0`); 0.1.x is no longer accepted. The provider's own API is unchanged.
- The package image builds from the `cpp-client` 0.2.0 images, and CI builds the SDK from the `cpp-client` release tag (`cpp_client_tag`, default `split-client-side-v0.2.0`) instead of a branch.
- Tests configure the SDK through the 0.2.0 `Config` setters.

## 0.1.1 - 2026-12-18

- Requires OpenFeature C++ 0.1.5 and covers its hook lifecycle in provider tests.
- Makes new-key evaluations non-blocking with late-ready recovery and no per-key readiness cache, preserving provider copy behavior.
- Adds warnings and targeting-key fallback for unusable bucketing keys, plus bounded deduplication of repeated provider and dropped-attribute warnings.
- Aligns control-treatment messages and post-shutdown `PROVIDER_NOT_READY` errors with the other client providers.
- Documents readiness, attribute, shutdown, and OpenFeature C++ SDK limitations.
- Adds PR-triggered AI code review through the shared `aicr` pipeline, PR and `main` CI triggers, and enforced 80% LCOV patch coverage.

## 0.1.0 - 2026-12-16

- Added the standalone client-side OpenFeature provider using only the public `cpp-client` API.
- Added typed evaluations, full-key client switching, targeting/bucketing context conversion, treatment metadata, readiness, and shutdown behavior.
- Added bounded Split, OpenFeature, and Abseil dependencies, provider tests, package-consumer validation, versioned archives, and scratch package images.
- Builds as C++20 as well as C++17: the provider keeps a caller's `CMAKE_CXX_STANDARD` and requires at least C++17. CI also builds and tests it with GCC 11 as C++20.
