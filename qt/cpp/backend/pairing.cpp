#include "device.h"
#include <openssl/pem.h>
#include <openssl/x509v3.h>

namespace Backend {
namespace {
using Bio = std::unique_ptr<BIO, decltype(&BIO_free)>;
using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
Bytes serialized(BIO *bio) {
    char *data = nullptr;
    auto length = BIO_get_mem_data(bio, &data);
    require(length > 0, "无法序列化配对材料");
    return Bytes(data, length);
}
Bytes privatePem(EVP_PKEY *key) {
    Bio bio(BIO_new(BIO_s_mem()), BIO_free);
    require(bio && PEM_write_bio_PrivateKey(bio.get(), key, nullptr, nullptr, 0, nullptr, nullptr),
            "配对密钥编码失败");
    return serialized(bio.get());
}
Bytes certificate(EVP_PKEY *issuer, EVP_PKEY *subject, bool device = false) {
    std::unique_ptr<X509, decltype(&X509_free)> cert(X509_new(), X509_free);
    auto x = cert.get();
    require(x && X509_set_version(x, 2) && ASN1_INTEGER_set(X509_get_serialNumber(x), 1) &&
            X509_set_pubkey(x, subject) && X509_gmtime_adj(X509_getm_notBefore(x), -60) &&
            X509_gmtime_adj(X509_getm_notAfter(x), 315360000L), "创建配对证书失败");
    X509V3_CTX context{};
    X509V3_set_ctx(&context, nullptr, x, nullptr, nullptr, 0);
    auto extension = [&](int nid, const char *value) {
        std::unique_ptr<X509_EXTENSION, decltype(&X509_EXTENSION_free)> ext(
            X509V3_EXT_conf_nid(nullptr, &context, nid, value), X509_EXTENSION_free);
        require(ext && X509_add_ext(x, ext.get(), -1), "配对证书扩展无效");
    };
    extension(NID_basic_constraints, issuer == subject ? "critical,CA:TRUE" : "critical,CA:FALSE");
    if (issuer != subject) extension(NID_key_usage, "critical,digitalSignature,keyEncipherment");
    if (device) extension(NID_subject_key_identifier, "hash");
    Bio bio(BIO_new(BIO_s_mem()), BIO_free);
    require(X509_sign(x, issuer, EVP_sha256()) > 0 && bio && PEM_write_bio_X509(bio.get(), x),
            "配对证书签名失败");
    return serialized(bio.get());
}
} // namespace
/// 仅供用户选中的 USB 设备首次配对。私钥保留在主机，信任通过后交由 usbmuxd 保管。
Map pairUsb(Stream &channel, const QString &buid, const QString &wifi) {
    auto pem = channel.request({{"Request", "GetValue"}, {"Key", "DevicePublicKey"}}).value("Value").toByteArray();
    Bio input(BIO_new_mem_buf(pem.constData(), int(pem.size())), BIO_free);
    require(input && !pem.isEmpty() && !buid.isEmpty(), "缺少 USB 配对信息");
    Key device(PEM_read_bio_PUBKEY(input.get(), nullptr, nullptr, nullptr), EVP_PKEY_free);
    require(device && EVP_PKEY_is_a(device.get(), "RSA"), "无效的设备配对公钥");
    Key root(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", size_t(2048)), EVP_PKEY_free);
    Key host(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", size_t(2048)), EVP_PKEY_free);
    require(root && host, "主机配对密钥生成失败");
    Map record{{"SystemBUID", buid}, {"HostID", uuid().toUpper()},
               {"RootCertificate", certificate(root.get(), root.get())},
               {"DeviceCertificate", certificate(root.get(), device.get(), true)},
               {"HostCertificate", certificate(root.get(), host.get())}};
    Map req{{"Request", "Pair"}, {"HostName", QSysInfo::machineHostName()}, {"PairRecord", record},
            {"PairingOptions", Map{{"ExtendedPairingErrors", true}}}};
    QDeadlineTimer deadline(45000);
    for (;;) {
        try {
            auto reply = channel.request(req);
            require(reply.value("Request").toString() == "Pair", "配对回执无效");
            if (reply.contains("EscrowBag")) record["EscrowBag"] = reply.value("EscrowBag");
            break;
        } catch (const QString &error) {
            if (!error.contains("PairingDialogResponsePending")) throw;
            require(!deadline.hasExpired(), "等待手机信任确认超时");
            QThread::msleep(500);
        }
    }
    record["HostPrivateKey"] = privatePem(host.get());
    record["RootPrivateKey"] = privatePem(root.get());
    if (!wifi.isEmpty()) record["WiFiMACAddress"] = wifi;
    return record;
}
} // namespace Backend
