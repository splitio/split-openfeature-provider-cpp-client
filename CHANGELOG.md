# Changelog

## 0.1.0 - 2026-12-16

- Added the standalone client-side OpenFeature provider using only the public `cpp-client` API.
- Added typed evaluations, full-key client switching, targeting/bucketing context conversion, treatment metadata, readiness, and shutdown behavior.
- Added bounded Split, OpenFeature, and Abseil dependencies, provider tests, package-consumer validation, versioned archives, and scratch package images.
- Builds as C++20 as well as C++17: the provider keeps a caller's `CMAKE_CXX_STANDARD` and requires at least C++17. CI also builds and tests it with GCC 11 as C++20.
