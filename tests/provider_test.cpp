#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "mock_server.hpp"
#include "openfeature/hook.h"
#include "openfeature/openfeature_api.h"
#include "split/openfeature/client_side.hpp"

namespace {

using Json = nlohmann::json;
using openfeature::ErrorCode;
using openfeature::EvaluationContext;
using openfeature::Reason;
using split::client_side::OpenFeatureProvider;
using split::client_side::test::MockServer;
using split::client_side::test::Request;
using split::client_side::test::Response;

static_assert(std::is_copy_constructible_v<OpenFeatureProvider>);
static_assert(std::is_copy_assignable_v<OpenFeatureProvider>);

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #condition "\n"; \
            return false;                                                                   \
        }                                                                                   \
    } while (false)

constexpr const char* kDevice = "device-1";

Json Flag(const std::string& name, const std::string& treatment, bool with_config = false) {
    Json configurations = Json::object();
    if (with_config) configurations[treatment] = "{\"size\":3}";
    return Json{
        {"name", name},
        {"seed", 7},
        {"killed", false},
        {"defaultTreatment", "off"},
        {"trafficTypeName", "user"},
        {"status", "ACTIVE"},
        {"changeNumber", 1},
        {"algo", 2},
        {"configurations", configurations},
        {"conditions",
         Json::array({Json{
             {"conditionType", "ROLLOUT"},
             {"label", "rule"},
             {"matcherGroup",
              {{"combiner", "AND"}, {"matchers", Json::array({Json{{"matcherType", "ALL_KEYS"}, {"negate", false}}})}}},
             {"partitions", Json::array({Json{{"treatment", treatment}, {"size", 100}}})}}})}};
}

Response Backend(const Request& request) {
    if (request.target.rfind("/api/splitChanges", 0) == 0) {
        const bool initial = request.target.find("since=-1") != std::string::npos;
        const Json definitions =
            initial ? Json::array({Flag("b", "on", true), Flag("upper", "TRUE"), Flag("bad", "maybe"),
                                   Flag("s", "blue"), Flag("i", "42"), Flag("hex", "0x10"), Flag("d", "3.5"),
                                   Flag("overflow", "1e400"), Flag("nan", "NaN"), Flag("o", "{\"a\":[1,true,\"x\"]}")})
                    : Json::array();
        return {200, Json{{"ff", {{"d", definitions}, {"s", initial ? -1 : 1}, {"t", 1}}},
                          {"rbs", {{"d", Json::array()}, {"s", -1}, {"t", -1}}}}
                         .dump()};
    }
    if (request.target.rfind("/api/memberships/", 0) == 0) {
        Response response{200, Json{{"ms", {{"k", Json::array()}}}, {"ls", {{"k", Json::array()}}}}.dump()};
        if (request.target.find("/slow") != std::string::npos) response.delay = std::chrono::milliseconds(200);
        return response;
    }
    return {200, "{}"};
}

struct Impressions {
    std::mutex mutex;
    std::vector<split::ImpressionData> values;
};

class CaptureWarnings {
   public:
    explicit CaptureWarnings(std::ostringstream& output) : previous_(std::cerr.rdbuf(output.rdbuf())) {}
    ~CaptureWarnings() { std::cerr.rdbuf(previous_); }

   private:
    std::streambuf* previous_;
};

class RecordingHook final : public openfeature::BoolHook {
   public:
    RecordingHook(std::string label, std::vector<std::string>& events) : label_(std::move(label)), events_(events) {}

    std::optional<EvaluationContext> Before(const openfeature::BoolHookContext& context,
                                            const openfeature::HookHints&) override {
        Record("before", context);
        return std::nullopt;
    }

    void After(const openfeature::BoolHookContext& context, const openfeature::FlagEvaluationDetails<bool>&,
               const openfeature::HookHints&) override {
        Record("after", context);
    }

    void Finally(const openfeature::BoolHookContext& context, const openfeature::FlagEvaluationDetails<bool>&,
                 const openfeature::HookHints&) override {
        Record("finally", context);
    }

   private:
    void Record(const std::string& phase, const openfeature::BoolHookContext& context) {
        events_.push_back(phase + ":" + label_ + ":" + context.GetProviderMetadata().name);
    }

    std::string label_;
    std::vector<std::string>& events_;
};

split::client_side::SplitFactory Factory(MockServer& server, Impressions& impressions,
                                         const split::Key& key = split::Key(kDevice)) {
    split::client_side::Config config;
    config.set_split_proxy(server.Url())
        .set_streaming_enabled(false)
        .set_flush_timeout(std::chrono::milliseconds(50))
        .set_logger([](split::LogLevel, const std::string&) {})
        .set_impression_listener([&](const split::ImpressionData& impression) {
            std::lock_guard<std::mutex> lock(impressions.mutex);
            impressions.values.push_back(impression);
        });
    return split::client_side::SplitFactory("test-client-sdk-key", key, config);
}

EvaluationContext User(const std::string& key) { return EvaluationContext::Builder().WithTargetingKey(key).Build(); }

bool TypedEvaluationsAndErrors() {
    MockServer server(Backend);
    Impressions impressions;
    auto factory = Factory(server, impressions);
    OpenFeatureProvider provider(factory);
    CHECK(provider.Init(User(kDevice)).ok());
    CHECK(provider.GetMetadata().name == "split");
    const EvaluationContext context = EvaluationContext::Builder().Build();

    const auto boolean = *provider.GetBooleanEvaluation("b", false, context);
    CHECK(boolean->GetValue() && boolean->GetReason() == Reason::kTargetingMatch);
    CHECK(boolean->GetVariant() == std::optional<std::string>("on"));
    CHECK(std::get<std::string>(boolean->GetFlagMetadata().data.at("config")) == "{\"size\":3}");
    const auto upper = *provider.GetBooleanEvaluation("upper", false, context);
    CHECK(upper->GetValue() && std::get<std::string>(upper->GetFlagMetadata().data.at("config")).empty());
    CHECK((*provider.GetStringEvaluation("s", "red", context))->GetValue() == "blue");
    CHECK((*provider.GetIntegerEvaluation("i", 0, context))->GetValue() == 42);
    CHECK((*provider.GetIntegerEvaluation("hex", 0, context))->GetValue() == 16);
    CHECK((*provider.GetDoubleEvaluation("d", 0.0, context))->GetValue() == 3.5);
    const auto overflow = *provider.GetDoubleEvaluation("overflow", 0.0, context);
    CHECK(!overflow->GetErrorCode() && std::isinf(overflow->GetValue()) && overflow->GetValue() > 0);
    const auto nan = *provider.GetDoubleEvaluation("nan", 7.0, context);
    CHECK(nan->GetValue() == 7.0 && nan->GetErrorCode() == ErrorCode::kParseError);
    CHECK((*provider.GetBooleanEvaluation("bad", true, context))->GetErrorCode() == ErrorCode::kParseError);

    const auto object = (*provider.GetObjectEvaluation("o", openfeature::Value(), context))->GetValue();
    const auto* structure = object.AsStructure();
    CHECK(structure != nullptr && structure->count("a") == 1);
    const auto* list = structure->at("a").AsList();
    CHECK(list && list->size() == 3 && (*list)[0].AsInt() == std::optional<int64_t>(1) &&
          (*list)[1].AsBool() == std::optional<bool>(true) && (*list)[2].AsString() == std::optional<std::string>("x"));
    CHECK((*provider.GetObjectEvaluation("i", openfeature::Value(), context))->GetErrorCode() ==
          ErrorCode::kParseError);
    const auto missing = *provider.GetStringEvaluation("missing", "fallback", context);
    CHECK(missing->GetErrorCode() == ErrorCode::kFlagNotFound);
    CHECK(missing->GetErrorMessage() == std::optional<std::string>("Received the 'control' value from Split."));

    CHECK(provider.Shutdown().ok());
    CHECK(provider.Shutdown().ok());
    CHECK((*provider.GetBooleanEvaluation("b", false, context))->GetErrorCode() == ErrorCode::kProviderNotReady);
    CHECK(!provider.Init(context).ok());
    return true;
}

bool KeySwitchingBucketingAndAttributes() {
    MockServer server(Backend);
    Impressions impressions;
    auto factory = Factory(server, impressions, split::Key(kDevice, "default-bucket"));
    OpenFeatureProvider provider(factory);
    CHECK(provider.Init(User(kDevice)).ok());

    const auto own = EvaluationContext::Builder().WithAttribute("bucketingKey", "ignored").Build();
    CHECK((*provider.GetBooleanEvaluation("b", false, own))->GetValue());
    const auto other = EvaluationContext::Builder()
                           .WithTargetingKey("someone-else")
                           .WithAttribute("bucketingKey", " other-bucket ")
                           .WithAttribute("trafficType", "user")
                           .WithAttribute("plan", "pro")
                           .WithAttribute("tooBig", std::numeric_limits<std::uint64_t>::max())
                           .WithAttribute("mixed", openfeature::Value(std::vector<openfeature::Value>{
                                                       openfeature::Value("x"), openfeature::Value(int64_t{1})}))
                           .Build();
    const auto other_client = factory.client(split::Key("someone-else", "other-bucket"));
    bool other_ready = false;
    for (int attempt = 0; attempt < 400 && !other_ready; ++attempt) {
        other_ready = other_client.IsReady();
        if (!other_ready) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(other_ready);
    std::ostringstream warnings;
    {
        CaptureWarnings capture(warnings);
        CHECK((*provider.GetBooleanEvaluation("b", false, other))->GetValue());
    }
    CHECK(warnings.str().find("attribute 'tooBig' ignored because unsigned values above INT64_MAX are unsupported.") !=
          std::string::npos);
    CHECK(warnings.str().find("attribute 'mixed' ignored because lists must contain only strings.") !=
          std::string::npos);
    factory.Destroy();

    std::lock_guard<std::mutex> lock(impressions.mutex);
    CHECK(impressions.values.size() == 2);
    CHECK(impressions.values[0].impression.key_name == kDevice);
    CHECK(impressions.values[0].impression.bucketing_key == std::optional<std::string>("default-bucket"));
    CHECK(impressions.values[1].impression.key_name == "someone-else");
    CHECK(impressions.values[1].impression.bucketing_key == std::optional<std::string>("other-bucket"));
    CHECK(impressions.values[1].attributes && impressions.values[1].attributes->size() == 1);
    CHECK(std::get<std::string>(impressions.values[1].attributes->at("plan")) == "pro");
    bool requested_other = false;
    for (const auto& request : server.Requests()) {
        requested_other = requested_other || request.target.rfind("/api/memberships/someone-else", 0) == 0;
    }
    CHECK(requested_other);
    return true;
}

bool BucketingKeyWarningsAndFallback() {
    MockServer server(Backend);
    Impressions impressions;
    auto factory = Factory(server, impressions);
    OpenFeatureProvider provider(factory);
    CHECK(provider.Init(User(kDevice)).ok());

    const auto no_target = EvaluationContext::Builder().WithAttribute("bucketingKey", "ignored").Build();
    const auto blank =
        EvaluationContext::Builder().WithTargetingKey("someone-else").WithAttribute("bucketingKey", "   ").Build();
    const auto non_string =
        EvaluationContext::Builder().WithTargetingKey("someone-else").WithAttribute("bucketingKey", 42).Build();
    const auto overlong = EvaluationContext::Builder()
                              .WithTargetingKey(kDevice)
                              .WithAttribute("bucketingKey", std::string(251, 'x'))
                              .Build();
    const auto other_client = factory.client("someone-else");
    bool other_ready = false;
    for (int attempt = 0; attempt < 400 && !other_ready; ++attempt) {
        other_ready = other_client.IsReady();
        if (!other_ready) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(other_ready);
    std::ostringstream warnings;
    {
        CaptureWarnings capture(warnings);
        CHECK((*provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
        CHECK((*provider.GetBooleanEvaluation("b", false, blank))->GetValue());
        CHECK((*provider.GetBooleanEvaluation("b", false, non_string))->GetValue());
        CHECK((*provider.GetBooleanEvaluation("b", false, overlong))->GetValue());
    }
    CHECK(warnings.str().find("bucketingKey ignored because the context has no targetingKey.") != std::string::npos);
    CHECK(warnings.str().find("bucketingKey ignored because it is blank; using the targeting key only.") !=
          std::string::npos);
    CHECK(warnings.str().find("bucketingKey ignored because it is not a string; using the targeting key only.") !=
          std::string::npos);
    CHECK(
        warnings.str().find("bucketingKey ignored because it exceeds 250 characters; using the targeting key only.") !=
        std::string::npos);
    warnings.str("");
    warnings.clear();
    {
        CaptureWarnings capture(warnings);
        CHECK((*provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
    }
    CHECK(warnings.str().empty());
    CHECK(provider.Shutdown().ok());

    std::lock_guard<std::mutex> lock(impressions.mutex);
    CHECK(impressions.values.size() == 5);
    for (const auto& impression : impressions.values) {
        CHECK(!impression.impression.bucketing_key);
    }
    return true;
}

bool WarningHistoriesAreIndependent() {
    MockServer first_server(Backend);
    MockServer second_server(Backend);
    Impressions first_impressions;
    Impressions second_impressions;
    auto first_factory = Factory(first_server, first_impressions);
    auto second_factory = Factory(second_server, second_impressions);
    OpenFeatureProvider first_provider(first_factory);
    OpenFeatureProvider second_provider(second_factory);
    CHECK(first_provider.Init(User(kDevice)).ok());
    CHECK(second_provider.Init(User(kDevice)).ok());

    const auto no_target = EvaluationContext::Builder().WithAttribute("bucketingKey", "ignored").Build();
    const std::string warning = "bucketingKey ignored because the context has no targetingKey.";
    std::ostringstream first_warnings;
    {
        CaptureWarnings capture(first_warnings);
        CHECK((*first_provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
        CHECK((*first_provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
    }
    const auto first_occurrence = first_warnings.str().find(warning);
    CHECK(first_occurrence != std::string::npos);
    CHECK(first_warnings.str().find(warning, first_occurrence + warning.size()) == std::string::npos);

    std::ostringstream second_warnings;
    {
        CaptureWarnings capture(second_warnings);
        for (int index = 0; index < 32; ++index) {
            const auto context = EvaluationContext::Builder()
                                     .WithAttribute("mixed" + std::to_string(index),
                                                    openfeature::Value(std::vector<openfeature::Value>{
                                                        openfeature::Value("x"), openfeature::Value(int64_t{1})}))
                                     .Build();
            CHECK((*second_provider.GetBooleanEvaluation("b", false, context))->GetValue());
        }
    }
    std::ostringstream first_warnings_after_second_fills_history;
    {
        CaptureWarnings capture(first_warnings_after_second_fills_history);
        CHECK((*first_provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
    }
    CHECK(first_warnings_after_second_fills_history.str().empty());

    {
        CaptureWarnings capture(second_warnings);
        CHECK((*second_provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
        CHECK((*second_provider.GetBooleanEvaluation("b", false, no_target))->GetValue());
    }
    const auto second_occurrence = second_warnings.str().find(warning);
    CHECK(second_occurrence != std::string::npos);
    CHECK(second_warnings.str().find(warning, second_occurrence + warning.size()) == std::string::npos);
    CHECK(first_provider.Shutdown().ok());
    CHECK(second_provider.Shutdown().ok());
    return true;
}

bool PublicOpenFeatureApi() {
    MockServer server(Backend);
    Impressions impressions;
    auto factory = Factory(server, impressions);
    auto& api = openfeature::OpenFeatureAPI::GetInstance();
    api.SetProviderAndWait("standalone-cpp-client", std::make_shared<OpenFeatureProvider>(factory));
    const auto client = api.GetClient("standalone-cpp-client");
    CHECK(client->GetProviderStatus() == openfeature::ProviderStatus::kReady);

    std::vector<std::string> events;
    api.AddHook(std::make_shared<RecordingHook>("api", events));
    client->AddHook(std::make_shared<RecordingHook>("client", events));
    openfeature::EvaluationOptions options;
    options.hooks.push_back(std::make_shared<RecordingHook>("invocation", events));
    const auto result = client->GetBooleanDetails("b", false, EvaluationContext::Builder().Build(), options);
    CHECK(result.GetValue() && !result.GetErrorCode());
    const std::vector<std::string> expected{
        "before:api:split",         "before:client:split",  "before:invocation:split",
        "after:invocation:split",   "after:client:split",   "after:api:split",
        "finally:invocation:split", "finally:client:split", "finally:api:split"};
    CHECK(events == expected);
    CHECK(client->GetIntegerValue("i", 0) == 42);
    factory.Destroy();
    return true;
}

bool NewKeyEvaluationsDoNotBlock() {
    MockServer server(Backend);
    Impressions impressions;
    auto factory = Factory(server, impressions);
    OpenFeatureProvider provider(factory);
    CHECK(provider.Init(User(kDevice)).ok());
    for (int call = 0; call < 2; ++call) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = *provider.GetBooleanEvaluation("b", false, User("slow"));
        const auto elapsed = std::chrono::steady_clock::now() - start;
        CHECK(!result->GetValue() && result->GetErrorCode() == ErrorCode::kProviderNotReady);
        CHECK(elapsed < std::chrono::milliseconds(100));
    }

    bool ready = false;
    for (int attempt = 0; attempt < 400 && !ready; ++attempt) {
        ready = factory.client("slow").IsReady();
        if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(ready);
    CHECK((*provider.GetBooleanEvaluation("b", false, User("slow")))->GetValue());
    CHECK(provider.Shutdown().ok());
    return true;
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<bool()>>> tests = {
        {"typed evaluations and errors", TypedEvaluationsAndErrors},
        {"key switching, bucketing and attributes", KeySwitchingBucketingAndAttributes},
        {"bucketing key warnings and fallback", BucketingKeyWarningsAndFallback},
        {"warning histories are independent", WarningHistoriesAreIndependent},
        {"public OpenFeature API", PublicOpenFeatureApi},
        {"new key evaluations do not block", NewKeyEvaluationsDoNotBlock},
    };
    int failures = 0;
    for (const auto& [name, test] : tests) {
        if (test()) {
            std::cout << "PASS " << name << "\n";
        } else {
            std::cerr << "FAIL " << name << "\n";
            ++failures;
        }
    }
    std::cout << tests.size() << " tests, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
