#include <test/jtx/Account.h>
#include <test/jtx/Env.h>
#include <test/jtx/JTx.h>
#include <test/jtx/amount.h>
#include <test/jtx/fee.h>
#include <test/jtx/pay.h>
#include <test/jtx/rpc.h>
#include <test/jtx/ter.h>

#include <xrpl/basics/Blob.h>
#include <xrpl/basics/Slice.h>
#include <xrpl/basics/strHex.h>
#include <xrpl/beast/unit_test/suite.h>
#include <xrpl/json/json_value.h>
#include <xrpl/protocol/Feature.h>
#include <xrpl/protocol/KeyType.h>
#include <xrpl/protocol/PQPublicKey.h>
#include <xrpl/protocol/Protocol.h>
#include <xrpl/protocol/PublicKey.h>
#include <xrpl/protocol/SField.h>
#include <xrpl/protocol/STTx.h>
#include <xrpl/protocol/SecretKey.h>
#include <xrpl/protocol/Serializer.h>
#include <xrpl/protocol/TER.h>
#include <xrpl/protocol/TxFormats.h>
#include <xrpl/protocol/XRPAmount.h>
#include <xrpl/protocol/jss.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

namespace xrpl::test {
class AccountCompatibility_test : public beast::unit_test::Suite
{
    void
    unknown()
    {
        using namespace jtx;
        testcase("Unregistered type 201 and subsequent payment");
        auto const type = static_cast<TxType>(201);
        if (!BEAST_EXPECT(TxFormats::getInstance().findByType(type) == nullptr))
            return;
        try
        {
            STTx const tx(type, [](STObject&) {});
            (void)tx;
            fail("Unregistered type accepted");
        }
        catch (std::runtime_error const& e)
        {
            BEAST_EXPECT(
                std::string(e.what()).find("Invalid transaction type") != std::string::npos);
        }
        testcase("Transaction length limit");
        Blob const over(kTxMaxSizeBytes + 1, 0);
        try
        {
            SerialIter sit{makeSlice(over)};
            STTx const tx(sit);
            (void)tx;
            fail("Oversized transaction accepted");
        }
        catch (std::runtime_error const& e)
        {
            BEAST_EXPECT(std::string(e.what()) == "Transaction length invalid");
        }
        Env env{*this, testableAmendments()};
        Account const alice{"validSender"};
        Account const bob{"validReceiver"};
        env.fund(XRP(1000), alice, bob);
        env.close();
        env(pay(alice, bob, XRP(1)));
        env.close();
        BEAST_EXPECT(env.balance(bob) == XRP(1001));
    }

public:
    void
    run() override
    {
        unknown();
    }
};

BEAST_DEFINE_TESTSUITE(AccountCompatibility, app, xrpl);
}  // namespace xrpl::test
