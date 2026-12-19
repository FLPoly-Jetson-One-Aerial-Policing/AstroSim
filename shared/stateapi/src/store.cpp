#include "astrosim/stateapi/store.hpp"

#include <utility>

namespace astrosim::stateapi {

Store::Store(std::string epoch) : epoch_(std::move(epoch)) {}

Snapshot Store::snapshot_locked() const {
  Snapshot snapshot;
  snapshot.protocol = std::string(kProtocol);
  snapshot.schema_hash = std::string(kSchemaHash);
  snapshot.epoch = epoch_;
  snapshot.revision = revision_;
  snapshot.settings = settings_;
  return snapshot;
}

Snapshot Store::snapshot() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return snapshot_locked();
}

ReloadEvent Store::reload() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return ReloadEvent{snapshot_locked()};
}

Result<ChangeEvent> Store::apply(const ChangeRequest& request) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (request.base_revision.has_value() && *request.base_revision != revision_) {
    return Error{ErrorCode::Conflict, "base revision is stale; the current revision is " + std::to_string(revision_),
                 revision_};
  }
  if (const auto errors = validate(request.change); !errors.empty()) {
    std::string detail;
    for (const auto& message : errors) {
      detail += detail.empty() ? message : "; " + message;
    }
    return Error{ErrorCode::InvalidPayload, detail};
  }
  stateapi::apply(settings_, request.change);
  if (bumps_revision(request.change)) {
    ++revision_;
  }
  return ChangeEvent{revision_, request.source, request.change};
}

}  // namespace astrosim::stateapi
