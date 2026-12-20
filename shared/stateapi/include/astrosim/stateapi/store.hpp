#pragma once
/**
 * @file store.hpp
 * @brief The authoritative settings store. Thread-safe; broadcasting is the server's job.
 */
#include <mutex>
#include <string>

#include "astrosim/stateapi/wire.hpp"

namespace astrosim::stateapi {

/// @brief Holds the settings and their revision behind one mutex.
class Store {
 public:
  /// @param epoch Identifies this run of the state API.
  explicit Store(std::string epoch);

  /// @brief A copy of the current state.
  /// @return The snapshot.
  Snapshot snapshot() const;

  /// @brief Validate and apply a change.
  /// @param request The change to apply.
  /// @return The accepted change; `Conflict` (`Error::revision`: the current revision) when `base_revision` is stale;
  ///         `InvalidPayload` when the change fails validation. The store is untouched on error. The revision
  ///         grows only for kinds that bump it.
  Result<ChangeEvent> apply(const ChangeRequest& request);

  /// @brief The current state as a reload event; changes nothing.
  /// @return The event.
  ReloadEvent reload() const;

 private:
  Snapshot snapshot_locked() const;

  mutable std::mutex mutex_;
  std::string epoch_;
  std::uint64_t revision_ = 0;
  Settings settings_;
};

}  // namespace astrosim::stateapi
