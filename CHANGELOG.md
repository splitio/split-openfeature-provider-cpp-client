# Changelog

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
