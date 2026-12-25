#include "platform/PlatformIntegration.h"

namespace relay::platform {
namespace {

class FallbackPlatform final : public PlatformIntegration {
public:
    std::shared_ptr<relay::core::SecretStore> createSecretStore() override {
        return std::make_shared<relay::core::MemorySecretStore>();
    }

    void setPlaybackIdleInhibited(bool) override {}
};

}

std::unique_ptr<PlatformIntegration> createPlatformIntegration() {
    return std::make_unique<FallbackPlatform>();
}

}
