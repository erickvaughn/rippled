#include <test/jtx/Env.h>

#include <xrpld/app/misc/ValidatorList.h>

#include <xrpl/beast/unit_test/suite.h>
#include <xrpl/config/Constants.h>
#include <xrpl/protocol/KeyType.h>
#include <xrpl/protocol/PublicKey.h>
#include <xrpl/protocol/SecretKey.h>
#include <xrpl/server/Manifest.h>

#include <cstddef>
#include <string>
#include <vector>

namespace xrpl::test {
class ValidatorRoster_test : public beast::unit_test::Suite
{
public:
    void
    run() override
    {
        jtx::Env env(*this);
        auto& app = env.app();
        std::vector<PublicKey> base;
        for (int i = 0; i < 4; ++i)
            base.push_back(randomKeyPair(KeyType::Secp256k1).first);
        auto const original = randomKeyPair(KeyType::Secp256k1).first;
        auto const replacement = randomKeyPair(KeyType::Dilithium).first;
        auto const falcon = randomKeyPair(KeyType::Falcon).first;

        // Directly configured masters, no manifest delegation or quorum override.
        auto const exercise = [&](bool rotated, bool startEnabled) {
            ManifestCache manifests;
            ValidatorList list(
                manifests,
                manifests,
                env.timeKeeper(),
                app.config().legacy(Sections::kDatabasePath),
                env.journal);
            std::vector<std::string> roster;
            for (auto const& pk : base)
                roster.push_back(toNodePublicText(pk));
            roster.push_back(toNodePublicText(rotated ? replacement : original));
            roster.push_back(toNodePublicText(falcon));
            if (!BEAST_EXPECT(list.load({}, roster, {})))
                return;

            auto const check =
                [&](bool quantum, bool falconOn, std::size_t count, std::size_t quorum) {
                    list.updateTrusted(
                        {},
                        env.timeKeeper().now(),
                        app.getOPs(),
                        app.getOverlay(),
                        app.getHashRouter(),
                        quantum,
                        false,
                        falconOn);
                    auto const keys = list.getQuorumKeys().second;
                    BEAST_EXPECT(keys.size() == count);
                    BEAST_EXPECT(list.quorum() == quorum);
                    for (auto const& key : base)
                        BEAST_EXPECT(keys.contains(key));
                    BEAST_EXPECT(keys.contains(original) == !rotated);
                    BEAST_EXPECT(keys.contains(replacement) == (rotated && quantum));
                    BEAST_EXPECT(keys.contains(falcon) == falconOn);
                    BEAST_EXPECT(list.trusted(replacement) == (rotated && quantum));
                    BEAST_EXPECT(list.trusted(falcon) == falconOn);
                };
            if (startEnabled)
                check(true, true, 6, 5);
            check(false, false, rotated ? 4 : 5, 4);
            check(false, true, rotated ? 5 : 6, rotated ? 4 : 5);
            check(true, true, 6, 5);
            check(true, false, 5, 4);
            check(false, false, rotated ? 4 : 5, 4);
            check(true, true, 6, 5);
            check(true, true, 6, 5);
        };
        testcase("Original configured master before activation");
        exercise(false, false);
        testcase("Replacement configured master before activation");
        exercise(true, false);
        testcase("Original configured master with active rules");
        exercise(false, true);
        testcase("Replacement configured master with active rules");
        exercise(true, true);
    }
};
BEAST_DEFINE_TESTSUITE(ValidatorRoster, app, xrpl);
}  // namespace xrpl::test
