#pragma once
#include <QtCore>
#include <openssl/evp.h>
#include <memory>

/// 只接受与 PKCS#7 证书匹配的 P-256 密钥。输入为已经计算好的 32 字节摘要。
class Identity {
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key{nullptr, EVP_PKEY_free};

  public:
    bool load(const QByteArray &container, const QByteArray &privateKey);
    QByteArray sign(const QByteArray &digest) const;
};
