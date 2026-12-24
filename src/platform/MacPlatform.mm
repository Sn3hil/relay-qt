#include "platform/PlatformIntegration.h"
#include "core/Log.h"

#import <Foundation/Foundation.h>
#import <IOKit/pwr_mgt/IOPMLib.h>
#import <Security/Security.h>

namespace relay::platform {
namespace {

constexpr auto kKeychainService = "dev.relay.client";

class MacKeychainStore final : public relay::core::SecretStore {
public:
    QString backendName() const override { return QStringLiteral("macOS Keychain"); }
    bool isPersistent() const override { return true; }

    std::optional<QString> readSecret(const QString &key, QString *errorOut) override {
        @autoreleasepool {
            NSString *nsKey = [NSString stringWithUTF8String:key.toUtf8().constData()];
            NSString *nsService = [NSString stringWithUTF8String:kKeychainService];
            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
                (__bridge id)kSecReturnData: @YES,
                (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
            };

            CFTypeRef result = nullptr;
            const OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &result);
            if (status == errSecItemNotFound) {
                return std::nullopt;
            }
            if (status != errSecSuccess || !result) {
                if (errorOut) *errorOut = QStringLiteral("Keychain read error: %1").arg(status);
                if (result) CFRelease(result);
                return std::nullopt;
            }

            if (CFGetTypeID(result) != CFDataGetTypeID()) {
                if (errorOut) *errorOut = QStringLiteral("Keychain read error: unexpected item type");
                CFRelease(result);
                return std::nullopt;
            }
            auto *cfData = static_cast<CFDataRef>(result);
            QString secret = QString::fromUtf8(
                reinterpret_cast<const char *>(CFDataGetBytePtr(cfData)),
                static_cast<int>(CFDataGetLength(cfData)));
            CFRelease(result);
            return secret;
        }
    }

    bool writeSecret(const QString &key, const QString &value, QString *errorOut) override {
        @autoreleasepool {
            NSString *nsKey = [NSString stringWithUTF8String:key.toUtf8().constData()];
            NSString *nsService = [NSString stringWithUTF8String:kKeychainService];
            const QByteArray utf8 = value.toUtf8();
            NSData *nsData = [NSData dataWithBytes:utf8.constData() length:static_cast<NSUInteger>(utf8.size())];

            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
            };
            SecItemDelete((__bridge CFDictionaryRef)query);

            NSDictionary *item = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
                (__bridge id)kSecValueData: nsData,
            };
            const OSStatus status = SecItemAdd((__bridge CFDictionaryRef)item, nullptr);
            if (status != errSecSuccess) {
                if (errorOut) *errorOut = QStringLiteral("Keychain write error: %1").arg(status);
                return false;
            }
            return true;
        }
    }

    bool deleteSecret(const QString &key, QString *errorOut) override {
        @autoreleasepool {
            NSString *nsKey = [NSString stringWithUTF8String:key.toUtf8().constData()];
            NSString *nsService = [NSString stringWithUTF8String:kKeychainService];
            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
            };
            const OSStatus status = SecItemDelete((__bridge CFDictionaryRef)query);
            if (status != errSecSuccess && status != errSecItemNotFound) {
                if (errorOut) *errorOut = QStringLiteral("Keychain delete error: %1").arg(status);
                return false;
            }
            return true;
        }
    }
};

class MacPlatform final : public PlatformIntegration {
public:
    ~MacPlatform() override { setPlaybackIdleInhibited(false); }

    std::shared_ptr<relay::core::SecretStore> createSecretStore() override {
        return std::make_shared<MacKeychainStore>();
    }

    void setPlaybackIdleInhibited(bool inhibited) override {
        if (inhibited && !hasAssertion_) {
            const IOReturn rc = IOPMAssertionCreateWithName(
                kIOPMAssertionTypePreventUserIdleDisplaySleep,
                kIOPMAssertionLevelOn,
                CFSTR("relay-qt video playback"),
                &assertionId_);
            hasAssertion_ = (rc == kIOReturnSuccess);
        } else if (!inhibited && hasAssertion_) {
            IOPMAssertionRelease(assertionId_);
            hasAssertion_ = false;
            assertionId_ = 0;
        }
    }

private:
    IOPMAssertionID assertionId_ = 0;
    bool hasAssertion_ = false;
};

} // namespace

std::unique_ptr<PlatformIntegration> createPlatformIntegration() {
    return std::make_unique<MacPlatform>();
}

} // namespace relay::platform
