# Client provider behavior

## Product boundary and public API

**Decision: use a dedicated client-side provider.** Client-side OpenFeature evaluation uses a static/default identity with explicit context changes, unlike the server-side dynamic-context provider. The two products therefore have independent repositories and provider classes, matching the JavaScript and Dart provider families.

`split::client_side::OpenFeatureProvider` accepts an injected `split::client_side::SplitFactory` and calls only public factory/client APIs, including `GetTreatmentWithConfig`. It does not use `EvaluationTarget`, SDK private headers, or provider-specific SDK hooks.

## Context change and evaluation

**Decision: select `factory.client(key)` for each explicit full key.** A missing or empty targeting key uses the factory's own full key and ignores any context bucketing key. An explicit targeting key and optional trimmed `bucketingKey` select the corresponding client; the factory's own client is used only when both key components match.

The first evaluation of a new key waits up to the provider ready timeout for that key's memberships, then returns `PROVIDER_NOT_READY` on timeout. Later evaluations can succeed once the key is ready. The factory retains served clients until destruction, so its 100-key limit bounds long-lived context switching; applications serving more identities need separate factory/provider lifetimes.

`targetingKey`, `trafficType`, and `bucketingKey` are reserved and are never forwarded as evaluation attributes. Blank and non-string bucketing keys are ignored. Other supported attributes are passed to Split.

Successful evaluations use reason `TARGETING_MATCH`, variant equal to the treatment, and flag metadata `config` containing raw configuration JSON or `""`. `control` maps to `FLAG_NOT_FOUND`. Boolean, integer, double, string, and JSON-object conversion follows the Dart providers; invalid typed values return `PARSE_ERROR` with the caller default.

## Readiness and shutdown

Initialization waits for the factory's own client or its persisted-cache readiness. Cached treatments can be served before network readiness. New-key waits use the selected client's readiness, not the factory's default-key readiness.

**Decision: `Shutdown()` destroys the injected factory.** It is idempotent, transfers factory ownership to the provider, and causes later evaluations to return `PROVIDER_FATAL`. If shutdown races a new-key readiness wait, the waiting evaluation also returns `PROVIDER_FATAL`.

OpenFeature C++ 0.1.x has no tracking or provider-event API, so tracking and configuration-change events are not exposed.
