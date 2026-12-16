#include "identity.h"
#include <openssl/ecdsa.h>
#include <openssl/pkcs7.h>
#include <openssl/x509.h>

bool Identity::load(const QByteArray &container, const QByteArray &privateKey) {
    key.reset();
    auto p = reinterpret_cast<const unsigned char *>(privateKey.constData());
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> candidate(
        d2i_AutoPrivateKey(nullptr, &p, privateKey.size()), EVP_PKEY_free);
    char curve[80] = {};
    if (!candidate || !EVP_PKEY_is_a(candidate.get(), "EC") ||
        !EVP_PKEY_get_group_name(candidate.get(), curve, sizeof(curve), nullptr) ||
        OBJ_txt2nid(curve) != NID_X9_62_prime256v1) {
        return false;
    }
    p = reinterpret_cast<const unsigned char *>(container.constData());
    std::unique_ptr<PKCS7, decltype(&PKCS7_free)> bundle(d2i_PKCS7(nullptr, &p, container.size()),
                                                         PKCS7_free);
    if (!bundle || !PKCS7_type_is_signed(bundle.get()) || !bundle->d.sign) {
        return false;
    }
    auto certs = bundle->d.sign->cert;
    for (int i = 0; i < sk_X509_num(certs); ++i) {
        if (X509_check_private_key(sk_X509_value(certs, i), candidate.get()) == 1) {
            key = std::move(candidate);
            return true;
        }
    }
    return false;
}
QByteArray Identity::sign(const QByteArray &digest) const {
    if (!key || digest.size() != 32) {
        return {};
    }
    std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(EVP_PKEY_CTX_new(key.get(), nullptr),
                                                                    EVP_PKEY_CTX_free);
    unsigned char der[80];
    size_t size = sizeof(der);
    if (!ctx || EVP_PKEY_sign_init(ctx.get()) <= 0 ||
        EVP_PKEY_CTX_set_signature_md(ctx.get(), EVP_sha256()) <= 0 ||
        EVP_PKEY_sign(ctx.get(), der, &size, reinterpret_cast<const unsigned char *>(digest.constData()),
                      32) <= 0) {
        return {};
    }
    const unsigned char *p = der;
    std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> signature(d2i_ECDSA_SIG(nullptr, &p, size),
                                                                    ECDSA_SIG_free);
    if (!signature) {
        return {};
    }
    unsigned char raw[64];
    if (BN_bn2binpad(ECDSA_SIG_get0_r(signature.get()), raw, 32) != 32 ||
        BN_bn2binpad(ECDSA_SIG_get0_s(signature.get()), raw + 32, 32) != 32) {
        return {};
    }
    return QByteArray(reinterpret_cast<const char *>(raw), 64);
}
