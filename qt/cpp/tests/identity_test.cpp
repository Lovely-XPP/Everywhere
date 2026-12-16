#include "identity.h"
#include <QtTest>
#include <openssl/pem.h>

/// 使用一次性密钥验证与 Python 端兼容的 P-256 原始签名格式，不读取发布身份。
class IdentityTest final : public QObject {
    Q_OBJECT
  private slots:
    void sign() {
        std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
            EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "prime256v1"), EVP_PKEY_free);
        QVERIFY(key);
        std::unique_ptr<X509, decltype(&X509_free)> cert(X509_new(), X509_free);
        QVERIFY(X509_set_pubkey(cert.get(), key.get()));
        QVERIFY(X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0));
        QVERIFY(X509_gmtime_adj(X509_getm_notAfter(cert.get()), 600));
        QVERIFY(X509_sign(cert.get(), key.get(), EVP_sha256()) > 0);
        std::unique_ptr<PKCS7, decltype(&PKCS7_free)> bundle(PKCS7_new(), PKCS7_free);
        QVERIFY(PKCS7_set_type(bundle.get(), NID_pkcs7_signed));
        QVERIFY(PKCS7_content_new(bundle.get(), NID_pkcs7_data));
        QVERIFY(PKCS7_add_certificate(bundle.get(), cert.get()));
        QByteArray der(i2d_PKCS7(bundle.get(), nullptr), 0), secret(i2d_PrivateKey(key.get(), nullptr), 0);
        auto a = reinterpret_cast<unsigned char *>(der.data()),
             b = reinterpret_cast<unsigned char *>(secret.data());
        QVERIFY(i2d_PKCS7(bundle.get(), &a) > 0);
        QVERIFY(i2d_PrivateKey(key.get(), &b) > 0);
        Identity identity;
        QVERIFY(identity.load(der, secret));
        QVERIFY(identity.sign("wrong").isEmpty());
        QByteArray digest(32, 'X');
        auto raw = identity.sign(digest);
        QCOMPARE(raw.size(), 64);
        auto bytes = reinterpret_cast<const unsigned char *>(raw.constData());
        std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> sig(ECDSA_SIG_new(), ECDSA_SIG_free);
        QVERIFY(ECDSA_SIG_set0(sig.get(), BN_bin2bn(bytes, 32, nullptr), BN_bin2bn(bytes + 32, 32, nullptr)));
        unsigned char encoded[80];
        auto ptr = encoded;
        auto length = i2d_ECDSA_SIG(sig.get(), &ptr);
        std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(EVP_PKEY_CTX_new(key.get(), nullptr),
                                                                        EVP_PKEY_CTX_free);
        QVERIFY(EVP_PKEY_verify_init(ctx.get()) > 0);
        QVERIFY(EVP_PKEY_CTX_set_signature_md(ctx.get(), EVP_sha256()) > 0);
        QCOMPARE(EVP_PKEY_verify(ctx.get(), encoded, length,
                                 reinterpret_cast<const unsigned char *>(digest.constData()), 32),
                 1);
        QVERIFY(!identity.load("invalid", secret));
        QVERIFY(identity.sign(digest).isEmpty());
    }
};
QTEST_GUILESS_MAIN(IdentityTest)
#include "identity_test.moc"
