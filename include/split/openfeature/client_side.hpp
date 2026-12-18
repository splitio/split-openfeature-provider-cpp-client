#ifndef SPLIT_OPENFEATURE_CPP_CLIENT_SIDE_HPP_
#define SPLIT_OPENFEATURE_CPP_CLIENT_SIDE_HPP_

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "openfeature/provider.h"
#include "split/client_side.hpp"

namespace split::client_side {

// OpenFeature provider backed by an injected Harness FME client-side factory.
// Explicit context keys are served through factory.client(key). Only the first
// evaluation of an unready full key waits, for at most 100 ms. The provider
// destroys the factory on Shutdown().
class OpenFeatureProvider final : public openfeature::FeatureProvider {
   public:
    explicit OpenFeatureProvider(const SplitFactory& factory,
                                 std::chrono::milliseconds ready_timeout = std::chrono::seconds(10))
        : factory_(factory), default_key_(factory.client().key()), ready_timeout_(ready_timeout) {}

    openfeature::Metadata GetMetadata() const override { return openfeature::Metadata{"split"}; }
    absl::Status Init(const openfeature::EvaluationContext& context) override;
    absl::Status Shutdown() override;

    absl::StatusOr<std::unique_ptr<openfeature::BoolResolutionDetails>> GetBooleanEvaluation(
        std::string_view flag, bool default_value, const openfeature::EvaluationContext& context) override;
    absl::StatusOr<std::unique_ptr<openfeature::StringResolutionDetails>> GetStringEvaluation(
        std::string_view flag, std::string_view default_value, const openfeature::EvaluationContext& context) override;
    absl::StatusOr<std::unique_ptr<openfeature::IntResolutionDetails>> GetIntegerEvaluation(
        std::string_view flag, int64_t default_value, const openfeature::EvaluationContext& context) override;
    absl::StatusOr<std::unique_ptr<openfeature::DoubleResolutionDetails>> GetDoubleEvaluation(
        std::string_view flag, double default_value, const openfeature::EvaluationContext& context) override;
    absl::StatusOr<std::unique_ptr<openfeature::ObjectResolutionDetails>> GetObjectEvaluation(
        std::string_view flag, openfeature::Value default_value,
        const openfeature::EvaluationContext& context) override;

   private:
    struct Evaluation {
        TreatmentWithConfig treatment;
        std::optional<openfeature::ErrorCode> error;
        std::string message;
    };

    Evaluation EvaluateTreatment(std::string_view flag, const openfeature::EvaluationContext& context);

    template <typename T, typename Parse>
    std::unique_ptr<openfeature::ResolutionDetails<T>> Evaluate(std::string_view flag, T default_value,
                                                                const openfeature::EvaluationContext& context,
                                                                Parse parse) {
        Evaluation evaluation = EvaluateTreatment(flag, context);
        if (evaluation.error) {
            return std::make_unique<openfeature::ResolutionDetails<T>>(
                std::move(default_value), openfeature::Reason::kError, std::nullopt, openfeature::FlagMetadata{},
                *evaluation.error, std::move(evaluation.message));
        }
        std::optional<T> value = parse(evaluation.treatment.treatment);
        if (!value) {
            return std::make_unique<openfeature::ResolutionDetails<T>>(
                std::move(default_value), openfeature::Reason::kError, evaluation.treatment.treatment,
                openfeature::FlagMetadata{}, openfeature::ErrorCode::kParseError,
                "error parsing treatment to requested type");
        }
        openfeature::FlagMetadata metadata;
        metadata.data.emplace("config", evaluation.treatment.config.value_or(""));
        return std::make_unique<openfeature::ResolutionDetails<T>>(
            std::move(*value), openfeature::Reason::kTargetingMatch, evaluation.treatment.treatment, metadata);
    }

    bool MarkKeyWaited(const Key& key) {
        std::lock_guard<std::mutex> lock(waited_keys_mutex_);
        return waited_keys_.emplace(key.matching_key, key.bucketing_key).second;
    }

    SplitFactory factory_;
    Key default_key_;
    std::chrono::milliseconds ready_timeout_;
    std::mutex waited_keys_mutex_;
    std::set<std::pair<std::string, std::optional<std::string>>> waited_keys_;
};

}  // namespace split::client_side

#endif
