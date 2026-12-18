#include <locale.h>

#include <algorithm>
#include <any>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "split/openfeature/client_side.hpp"
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <xlocale.h>
#endif

#include <nlohmann/json.hpp>

namespace split::client_side {
namespace {

using Json = nlohmann::json;

constexpr std::size_t kMaxWarningHistory = 32;
using WarningKey = std::pair<const void*, std::string>;

struct WarningHistory {
    std::mutex mutex;
    std::list<WarningKey> keys;
};

WarningHistory& Warnings() {
    static WarningHistory history;
    return history;
}

void Warn(const void* provider, const std::string& message) {
    auto& history = Warnings();
    std::lock_guard<std::mutex> lock(history.mutex);
    const auto warning = std::make_pair(provider, message);
    if (std::find(history.keys.begin(), history.keys.end(), warning) != history.keys.end()) return;
    if (history.keys.size() >= kMaxWarningHistory) history.keys.pop_front();
    history.keys.push_back(warning);
    std::cerr << "[split_openfeature_provider] " << message << '\n';
}

void ClearWarnings(const void* provider) {
    auto& history = Warnings();
    std::lock_guard<std::mutex> lock(history.mutex);
    for (auto it = history.keys.begin(); it != history.keys.end();) {
        if (it->first == provider) {
            it = history.keys.erase(it);
        } else {
            ++it;
        }
    }
}

bool IsSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

std::string Trim(const std::string& input) {
    std::size_t first = 0;
    while (first < input.size() && IsSpace(input[first])) ++first;
    std::size_t last = input.size();
    while (last > first && IsSpace(input[last - 1])) --last;
    return input.substr(first, last - first);
}

std::optional<int64_t> ParseInteger(const std::string& input) {
    const std::string value = Trim(input);
    std::size_t first = 0;
    const bool negative = !value.empty() && value[0] == '-';
    if (negative || (!value.empty() && value[0] == '+')) first = 1;
    const bool hex =
        value.size() - first > 2 && value[first] == '0' && (value[first + 1] == 'x' || value[first + 1] == 'X');
    if (hex) first += 2;
    if (first == value.size()) return std::nullopt;

    std::uint64_t magnitude = 0;
    const auto [end, error] =
        std::from_chars(value.data() + first, value.data() + value.size(), magnitude, hex ? 16 : 10);
    if (error != std::errc() || end != value.data() + value.size()) return std::nullopt;
    constexpr std::uint64_t kTwo63 = std::uint64_t{1} << 63;
    if (negative) {
        if (magnitude > kTwo63) return std::nullopt;
        if (magnitude == kTwo63) return std::numeric_limits<int64_t>::min();
        return -static_cast<int64_t>(magnitude);
    }
    if (!hex && magnitude >= kTwo63) return std::nullopt;
    if (magnitude < kTwo63) return static_cast<int64_t>(magnitude);
    return std::numeric_limits<int64_t>::min() + static_cast<int64_t>(magnitude - kTwo63);
}

double StrtodC(const char* input, char** end) {
#if defined(_WIN32)
    static const _locale_t locale = _create_locale(LC_NUMERIC, "C");
    return locale ? _strtod_l(input, end, locale) : std::strtod(input, end);
#else
    static const locale_t locale = newlocale(LC_NUMERIC_MASK, "C", static_cast<locale_t>(0));
    return locale ? strtod_l(input, end, locale) : std::strtod(input, end);
#endif
}

std::optional<double> ParseDouble(const std::string& input) {
    const std::string value = Trim(input);
    std::size_t position = 0;
    const bool negative = !value.empty() && value[0] == '-';
    if (negative || (!value.empty() && value[0] == '+')) position = 1;
    if (value.substr(position) == "Infinity") {
        return negative ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
    }

    bool digits = false;
    while (position < value.size() && value[position] >= '0' && value[position] <= '9') {
        digits = true;
        ++position;
    }
    if (position < value.size() && value[position] == '.') {
        ++position;
        while (position < value.size() && value[position] >= '0' && value[position] <= '9') {
            digits = true;
            ++position;
        }
    }
    if (!digits) return std::nullopt;
    if (position < value.size() && (value[position] == 'e' || value[position] == 'E')) {
        ++position;
        if (position < value.size() && (value[position] == '+' || value[position] == '-')) ++position;
        const std::size_t exponent = position;
        while (position < value.size() && value[position] >= '0' && value[position] <= '9') ++position;
        if (position == exponent) return std::nullopt;
    }
    if (position != value.size()) return std::nullopt;

    char* end = nullptr;
    const double parsed = StrtodC(value.c_str(), &end);
    if (end != value.c_str() + value.size() || std::isnan(parsed)) return std::nullopt;
    return parsed;
}

openfeature::Value ToOpenFeatureValue(const Json& value) {
    switch (value.type()) {
        case Json::value_t::boolean:
            return openfeature::Value(value.get<bool>());
        case Json::value_t::number_integer:
            return openfeature::Value(value.get<int64_t>());
        case Json::value_t::number_unsigned: {
            const auto number = value.get<std::uint64_t>();
            if (number <= static_cast<std::uint64_t>(INT64_MAX)) {
                return openfeature::Value(static_cast<int64_t>(number));
            }
            return openfeature::Value(static_cast<double>(number));
        }
        case Json::value_t::number_float:
            return openfeature::Value(value.get<double>());
        case Json::value_t::string:
            return openfeature::Value(value.get<std::string>());
        case Json::value_t::array: {
            std::vector<openfeature::Value> result;
            for (const auto& item : value) result.push_back(ToOpenFeatureValue(item));
            return openfeature::Value(result);
        }
        case Json::value_t::object: {
            std::map<std::string, openfeature::Value> result;
            for (const auto& [key, item] : value.items()) result.emplace(key, ToOpenFeatureValue(item));
            return openfeature::Value(result);
        }
        default:
            return openfeature::Value();
    }
}

std::optional<std::string> StringAttribute(const std::any& value) {
    if (const auto* text = std::any_cast<std::string>(&value)) return *text;
    if (const auto* text = std::any_cast<const char*>(&value)) return std::string(*text);
    if (const auto* text = std::any_cast<std::string_view>(&value)) return std::string(*text);
    if (const auto* wrapped = std::any_cast<openfeature::Value>(&value)) return wrapped->AsString();
    return std::nullopt;
}

std::optional<std::string> BucketingKey(const void* provider, const openfeature::EvaluationContext& context,
                                        bool has_targeting_key) {
    const auto& source = context.GetAttributes();
    const auto found = source.find("bucketingKey");
    if (found == source.end()) return std::nullopt;
    auto value = StringAttribute(found->second);
    if (!value) {
        Warn(provider, std::string("bucketingKey ignored because it is not a string") +
                           (has_targeting_key ? "; using the targeting key only." : "."));
        return std::nullopt;
    }
    *value = Trim(*value);
    if (value->empty()) {
        Warn(provider, std::string("bucketingKey ignored because it is blank") +
                           (has_targeting_key ? "; using the targeting key only." : "."));
        return std::nullopt;
    }
    if (!has_targeting_key) {
        Warn(provider, "bucketingKey ignored because the context has no targetingKey.");
        return std::nullopt;
    }
    if (value->size() > 250) {
        Warn(provider, "bucketingKey ignored because it exceeds 250 characters; using the targeting key only.");
        return std::nullopt;
    }
    return value;
}

template <typename T>
bool PutAttribute(const void* provider, Attributes& output, const std::string& key, const std::any& value) {
    if (const T* item = std::any_cast<T>(&value)) {
        if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, std::string> || std::is_same_v<T, double>) {
            output[key] = *item;
        } else if constexpr (std::is_same_v<T, float>) {
            output[key] = static_cast<double>(*item);
        } else if constexpr (std::is_same_v<T, const char*> || std::is_same_v<T, std::string_view>) {
            output[key] = std::string(*item);
        } else if constexpr (std::is_same_v<T, std::vector<std::string>>) {
            output[key] = *item;
        } else if constexpr (std::is_same_v<T, std::chrono::system_clock::time_point>) {
            output[key] = std::chrono::duration_cast<std::chrono::milliseconds>(item->time_since_epoch()).count();
        } else if constexpr (std::is_same_v<T, openfeature::Value>) {
            if (auto boolean = item->AsBool()) {
                output[key] = *boolean;
            } else if (auto text = item->AsString()) {
                output[key] = *text;
            } else if (auto number = item->AsDouble()) {
                constexpr double kTwo63 = 9223372036854775808.0;
                if (std::isfinite(*number) && *number == std::floor(*number) && *number >= -kTwo63 &&
                    *number < kTwo63) {
                    output[key] = *item->AsInt();
                } else {
                    output[key] = *number;
                }
            } else if (auto date = item->AsDateTime()) {
                output[key] = std::chrono::duration_cast<std::chrono::milliseconds>(date->time_since_epoch()).count();
            } else if (const auto* list = item->AsList()) {
                std::vector<std::string> strings;
                for (const auto& entry : *list) {
                    auto text = entry.AsString();
                    if (!text) {
                        Warn(provider, "attribute '" + key + "' ignored because lists must contain only strings.");
                        return true;
                    }
                    strings.push_back(std::move(*text));
                }
                output[key] = std::move(strings);
            }
        } else {
            if constexpr (std::is_unsigned_v<T> && sizeof(T) >= sizeof(int64_t)) {
                if (*item > static_cast<T>(std::numeric_limits<int64_t>::max())) {
                    Warn(provider,
                         "attribute '" + key + "' ignored because unsigned values above INT64_MAX are unsupported.");
                    return true;
                }
            }
            output[key] = static_cast<int64_t>(*item);
        }
        return true;
    }
    return false;
}

Attributes ConvertAttributes(const void* provider, const openfeature::EvaluationContext& context) {
    Attributes output;
    for (const auto& [key, value] : context.GetAttributes()) {
        if (key == "targetingKey" || key == "trafficType" || key == "bucketingKey") continue;
        (void)(PutAttribute<bool>(provider, output, key, value) ||
               PutAttribute<std::string>(provider, output, key, value) ||
               PutAttribute<const char*>(provider, output, key, value) ||
               PutAttribute<int>(provider, output, key, value) || PutAttribute<long>(provider, output, key, value) ||
               PutAttribute<long long>(provider, output, key, value) ||
               PutAttribute<short>(provider, output, key, value) ||
               PutAttribute<unsigned short>(provider, output, key, value) ||
               PutAttribute<unsigned>(provider, output, key, value) ||
               PutAttribute<unsigned long>(provider, output, key, value) ||
               PutAttribute<unsigned long long>(provider, output, key, value) ||
               PutAttribute<double>(provider, output, key, value) ||
               PutAttribute<float>(provider, output, key, value) ||
               PutAttribute<std::string_view>(provider, output, key, value) ||
               PutAttribute<std::vector<std::string>>(provider, output, key, value) ||
               PutAttribute<std::chrono::system_clock::time_point>(provider, output, key, value) ||
               PutAttribute<openfeature::Value>(provider, output, key, value));
    }
    return output;
}

}  // namespace

OpenFeatureProvider::~OpenFeatureProvider() { ClearWarnings(this); }

absl::Status OpenFeatureProvider::Init(const openfeature::EvaluationContext&) {
    const auto deadline = std::chrono::steady_clock::now() + ready_timeout_;
    const SplitClient client = factory_.client();
    while (true) {
        if (factory_.IsDestroyed()) return absl::FailedPreconditionError("the Split SDK has been destroyed");
        if (client.IsReady() || factory_.status().ready_from_cache) return absl::OkStatus();
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return absl::UnavailableError("Split SDK ready timed out");
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        std::this_thread::sleep_for(remaining < std::chrono::milliseconds(5) ? remaining
                                                                             : std::chrono::milliseconds(5));
    }
}

absl::Status OpenFeatureProvider::Shutdown() {
    factory_.Destroy();
    ClearWarnings(this);
    return absl::OkStatus();
}

OpenFeatureProvider::Evaluation OpenFeatureProvider::EvaluateTreatment(std::string_view flag,
                                                                       const openfeature::EvaluationContext& context) {
    if (factory_.IsDestroyed()) {
        return {{}, openfeature::ErrorCode::kProviderNotReady, "the Split SDK has been destroyed"};
    }

    Key key = default_key_;
    const auto targeting_key = context.GetTargetingKey();
    const bool has_targeting_key = targeting_key && !targeting_key->empty();
    if (has_targeting_key) {
        key = Key{std::string(*targeting_key)};
        key.bucketing_key = BucketingKey(this, context, true);
    } else {
        (void)BucketingKey(this, context, false);
    }
    const bool own_key =
        key.matching_key == default_key_.matching_key && key.bucketing_key == default_key_.bucketing_key;
    SplitClient client = own_key ? factory_.client() : factory_.client(key);
    const bool ready = client.IsReady() || (own_key && factory_.status().ready_from_cache);
    if (!ready) {
        if (factory_.IsDestroyed()) {
            return {{}, openfeature::ErrorCode::kProviderNotReady, "the Split SDK has been destroyed"};
        }
        return {{}, openfeature::ErrorCode::kProviderNotReady, "the Split SDK is not ready"};
    }

    const Attributes attributes = ConvertAttributes(this, context);
    TreatmentWithConfig result = client.GetTreatmentWithConfig(std::string(flag), attributes);
    if (result.treatment.empty() || result.treatment == "control") {
        return {{}, openfeature::ErrorCode::kFlagNotFound, "Received the 'control' value from Split."};
    }
    return {std::move(result), std::nullopt, {}};
}

absl::StatusOr<std::unique_ptr<openfeature::BoolResolutionDetails>> OpenFeatureProvider::GetBooleanEvaluation(
    std::string_view flag, bool default_value, const openfeature::EvaluationContext& context) {
    return Evaluate<bool>(flag, default_value, context, [](const std::string& treatment) -> std::optional<bool> {
        std::string value = treatment;
        for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (value == "on" || value == "true") return true;
        if (value == "off" || value == "false") return false;
        return std::nullopt;
    });
}

absl::StatusOr<std::unique_ptr<openfeature::StringResolutionDetails>> OpenFeatureProvider::GetStringEvaluation(
    std::string_view flag, std::string_view default_value, const openfeature::EvaluationContext& context) {
    return Evaluate<std::string>(flag, std::string(default_value), context,
                                 [](const std::string& treatment) -> std::optional<std::string> { return treatment; });
}

absl::StatusOr<std::unique_ptr<openfeature::IntResolutionDetails>> OpenFeatureProvider::GetIntegerEvaluation(
    std::string_view flag, int64_t default_value, const openfeature::EvaluationContext& context) {
    return Evaluate<int64_t>(flag, default_value, context, ParseInteger);
}

absl::StatusOr<std::unique_ptr<openfeature::DoubleResolutionDetails>> OpenFeatureProvider::GetDoubleEvaluation(
    std::string_view flag, double default_value, const openfeature::EvaluationContext& context) {
    return Evaluate<double>(flag, default_value, context, ParseDouble);
}

absl::StatusOr<std::unique_ptr<openfeature::ObjectResolutionDetails>> OpenFeatureProvider::GetObjectEvaluation(
    std::string_view flag, openfeature::Value default_value, const openfeature::EvaluationContext& context) {
    return Evaluate<openfeature::Value>(flag, std::move(default_value), context,
                                        [](const std::string& treatment) -> std::optional<openfeature::Value> {
                                            const Json parsed = Json::parse(treatment, nullptr, false);
                                            if (!parsed.is_object()) return std::nullopt;
                                            return ToOpenFeatureValue(parsed);
                                        });
}

}  // namespace split::client_side
