#pragma once

#include "core/SecretStore.h"

#include <memory>

namespace relay::platform {

/// Narrow polymorphic OS seam for keyring access and playback idle/sleep inhibition.
class PlatformIntegration {
public:
    virtual ~PlatformIntegration() = default;

    /// Returns OS keyring if available, or MemorySecretStore fallback when no keyring daemon exists.
    virtual std::shared_ptr<relay::core::SecretStore> createSecretStore() = 0;

    /// Prevents display sleep / screen blanking during active video playback.
    virtual void setPlaybackIdleInhibited(bool inhibited) = 0;
};

std::unique_ptr<PlatformIntegration> createPlatformIntegration();

} // namespace relay::platform
