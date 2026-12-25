#pragma once

#include "core/SecretStore.h"

#include <memory>

class QWindow;

namespace relay::platform {

/// Narrow polymorphic OS seam for keyring access and playback idle/sleep inhibition.
class PlatformIntegration {
public:
    virtual ~PlatformIntegration() = default;

    virtual std::shared_ptr<relay::core::SecretStore> createSecretStore() = 0;

    virtual void setPlaybackIdleInhibited(bool inhibited) = 0;

    virtual void configureWindow(QWindow *window) { Q_UNUSED(window); }
};

std::unique_ptr<PlatformIntegration> createPlatformIntegration();

}
