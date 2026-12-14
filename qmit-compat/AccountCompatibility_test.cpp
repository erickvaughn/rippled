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
    limits(KeyType type, std::string const& name, UInt256 const& amendment)
    {
        using namespace jtx;
        testcase << name << " disabled signature";
        Account const sender{name, type};
        Account const recipient{"limitRecipient"};
        {
            Env env{*this, testableAmendments() - amendment};
            env.fund(XRP(1000), noripple(sender), recipient);
            env.close();
            auto const seq = env.seq(sender);
            env(pay(sender, recipient, XRP(1)),
                Rpc("invalidTransaction", "fails local checks: Invalid signature."));
            env.close();
            BEAST_EXPECT(env.seq(sender) == seq);
            BEAST_EXPECT(env.balance(recipient) == XRP(1000));
        }
        testcase << name << " size fee and reserve boundary";
        Env env{*this, testableAmendments()};
        auto const fee = env.current()->fees().base;
        auto const reserve = env.current()->fees().accountReserve(0, 1);
        env.fund(XRP(1000), recipient);
        env.fund(drops(reserve + XRPAmount{1000}), noripple(sender));
        env.close();
        auto const seq = env.seq(sender);
        auto const start = env.balance(sender);
        env(pay(sender, recipient, drops(1)), Fee(fee - 1), Ter(telINSUF_FEE_P));
        env.close();
        BEAST_EXPECT(env.seq(sender) == seq);
        BEAST_EXPECT(env.balance(sender) == start);
        env(pay(sender, recipient, drops(1001)), Fee(fee), Ter(tecUNFUNDED_PAYMENT));
        env.close();
        BEAST_EXPECT(env.seq(sender) == seq + 1);
        BEAST_EXPECT(env.balance(recipient) == XRP(1000));
        auto const spend = XRPAmount{1000} - fee;
        auto const jt = env.jt(pay(sender, recipient, drops(spend)), Fee(fee));
        if (!BEAST_EXPECT(jt.stx))
            return;
        auto const n = jt.stx->getSerializer().getDataLength();
        BEAST_EXPECT(n > 0 && static_cast<std::size_t>(n) <= kTxMaxSizeBytes);
        env(jt);
        env.close();
        BEAST_EXPECT(env.seq(sender) == seq + 2);
        BEAST_EXPECT(env.balance(sender) == drops(reserve - fee));
    }

    void
    unknown()
    {
        using namespace jtx;
        testcase("Unregistered type and subsequent payment");
        auto const type = static_cast<TxType>(60000);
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

    void
    measure(KeyType type, std::string const& name)
    {
        using namespace jtx;
        using Clock = std::chrono::steady_clock;
        using Ns = std::chrono::nanoseconds;
        testcase << "Standalone measurement " << name;
        Env env{*this, testableAmendments()};
        Account const a{name, type};
        Account const b{"benchmarkDestination"};
        env.fund(XRP(1000), noripple(a), b);
        env.close();
        Blob full;
        if (type == KeyType::UOV)
        {
            auto const key =
                pq::publicKeyFromSeed(pq::KeyType::UovIp, Slice(a.sk().data(), a.sk().size()));
            if (!BEAST_EXPECT(key.has_value()))
                return;
            full.assign(key->begin(), key->end());
            json::Value jv;
            jv[jss::TransactionType] = jss::PQKeySet;
            jv[jss::Account] = a.human();
            jv[sfPQPublicKey.jsonName] = strHex(full);
            env(jv,
                Fee(env.current()->fees().base +
                    XRPAmount{static_cast<std::int64_t>(full.size())}));
            env.close();
        }
        std::array<std::uint8_t, 128> raw{};
        Slice const msg(raw.data(), raw.size());
        for (int i = -1; i < 20; ++i)
        {
            raw.front() = static_cast<std::uint8_t>(i + 1);
            auto const t0 = Clock::now();
            auto const sig = xrpl::sign(a.pk(), a.sk(), msg);
            auto const t1 = Clock::now();
            Slice const bytes(sig.data(), sig.size());
            bool const valid = type == KeyType::UOV ? pq::verify(makeSlice(full), msg, bytes)
                                                    : xrpl::verify(a.pk(), msg, bytes);
            auto const t2 = Clock::now();
            if (!BEAST_EXPECT(valid))
                return;
            if (i >= 0)
                std::cout << "QTIME " << name << " " << i << " "
                          << std::chrono::duration_cast<Ns>(t1 - t0).count() << " "
                          << std::chrono::duration_cast<Ns>(t2 - t1).count() << "\n";
        }
        for (int i = 0; i < 3; ++i)
        {
            auto const jt = env.jt(pay(a, b, XRP(1)), Fee(env.current()->fees().base));
            if (!BEAST_EXPECT(jt.stx))
                return;
            auto const tx = jt.stx->getSerializer();
            env(jt);
            auto const meta = env.meta();
            if (!BEAST_EXPECT(meta))
                return;
            auto const md = meta->getSerializer();
            Serializer leaf;
            leaf.addVL(tx.peekData());
            leaf.addVL(md.peekData());
            std::cout << "QSIZE " << name << " " << i << " " << tx.getDataLength() << " "
                      << md.getDataLength() << " " << leaf.getDataLength() << "\n";
        }
        BEAST_EXPECT(env.balance(b) == XRP(1003));
    }

public:
    void
    run() override
    {
        unknown();
        limits(KeyType::Falcon, "Falcon", featureQuantumFalcon);
        limits(KeyType::MLDSA65, "MLDSA65", featureQuantumMLDSA65);
        limits(KeyType::Sphincs, "SLHDSA", featureQuantumSphincs);
        measure(KeyType::Secp256k1, "secp256k1");
        measure(KeyType::Ed25519, "ed25519");
        measure(KeyType::Falcon, "Falcon");
        measure(KeyType::MLDSA65, "MLDSA65");
        measure(KeyType::Sphincs, "SLHDSA");
        measure(KeyType::Dilithium, "Dilithium");
        measure(KeyType::UOV, "UOV");
    }
};
BEAST_DEFINE_TESTSUITE(AccountCompatibility, app, xrpl);
}  // namespace xrpl::test
