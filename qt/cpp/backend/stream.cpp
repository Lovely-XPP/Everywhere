#include "device.h"
#include <openssl/pem.h>
#include <openssl/err.h>

namespace Backend {
static void sendBytes(QIODevice &socket, const Bytes &data, QDeadlineTimer deadline) {
    require(socket.write(data) == data.size(), "无法发送设备请求");
    while (socket.bytesToWrite() > 0) {
        require(!deadline.hasExpired() && socket.waitForBytesWritten(int(deadline.remainingTime())),
                "设备写入超时或已断开");
    }
}
static Bytes receive(QIODevice &socket, int max, QDeadlineTimer deadline) {
    require(socket.bytesAvailable() || (!deadline.hasExpired() && socket.waitForReadyRead(int(deadline.remainingTime()))),
            "设备回执超时或连接已断开");
    Bytes data = socket.read(max);
    require(!data.isEmpty(), "设备连接已关闭");
    return data;
}
void Stream::flush(QDeadlineTimer deadline) {
    auto out = SSL_get_wbio(tls.get());
    char data[16384];
    while (BIO_pending(out)) {
        int n = BIO_read(out, data, sizeof(data));
        require(n > 0, "设备 TLS 输出失败");
        sendBytes(*socket, Bytes(data, n), deadline);
    }
}
void Stream::refill(QDeadlineTimer deadline) {
    flush(deadline);
    auto chunk = receive(*socket, 16384, deadline);
    require(BIO_write(SSL_get_rbio(tls.get()), chunk.constData(), int(chunk.size())) == chunk.size(),
            "设备 TLS 输入失败");
}
void Stream::secure(const Map &pair) {
    auto cert = [](const Bytes &pem) {
        require(!pem.isEmpty(), "配对记录缺少证书");
        std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(pem.data(), int(pem.size())), BIO_free);
        require(bool(bio), "无法读取配对证书");
        return std::unique_ptr<X509, decltype(&X509_free)>(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), X509_free);
    };
    auto host = cert(pair.value("HostCertificate").toByteArray());
    auto peer = cert(pair.value("DeviceCertificate").toByteArray());
    auto pem = pair.value("HostPrivateKey").toByteArray();
    std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(pem.data(), int(pem.size())), BIO_free);
    require(bio && !pem.isEmpty(), "配对记录缺少主机密钥");
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> privateKey(
        PEM_read_bio_PrivateKey(bio.get(), nullptr, nullptr, nullptr), EVP_PKEY_free);
    std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx(SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
    require(ctx && host && peer && privateKey, "缺少有效的 USB 配对记录");
    // 部分 Apple 本地配对证书使用旧摘要。仅在本通道放宽摘要策略，握手后固定核验设备公钥。
    SSL_CTX_set_security_level(ctx.get(), 0);
    require(SSL_CTX_set_min_proto_version(ctx.get(), TLS1_2_VERSION) == 1, "配对需要 TLS 1.2 或更高版本");
    require(SSL_CTX_use_certificate(ctx.get(), host.get()) == 1 &&
            SSL_CTX_use_PrivateKey(ctx.get(), privateKey.get()) == 1, "配对签名身份无效");
    tls.reset(SSL_new(ctx.get()));
    require(bool(tls), "无法创建 TLS 连接");
    SSL_set_bio(tls.get(), BIO_new(BIO_s_mem()), BIO_new(BIO_s_mem()));
    QDeadlineTimer deadline(6500);
    for (;;) {
        ERR_clear_error();
        int n = SSL_connect(tls.get());
        if (n == 1) break;
        require(SSL_get_error(tls.get(), n) == SSL_ERROR_WANT_READ, "设备 TLS 握手失败，请重新配对");
        refill(deadline);
    }
    flush(deadline);
    auto actual = SSL_get0_peer_certificate(tls.get());
    require(actual && EVP_PKEY_eq(X509_get0_pubkey(actual), X509_get0_pubkey(peer.get())) == 1,
            "设备公钥与配对记录不符");
}
void Stream::write(const Bytes &data, QDeadlineTimer deadline) {
    if (!tls) return sendBytes(*socket, data, deadline);
    require(SSL_write(tls.get(), data.constData(), int(data.size())) == data.size(), "设备 TLS 写入失败");
    flush(deadline);
}
Bytes Stream::read(int size, QDeadlineTimer deadline) {
    require(size >= 0 && size <= 8 * 1024 * 1024, "设备消息长度无效");
    Bytes result;
    while (result.size() < size) {
        int missing = size - int(result.size());
        if (!tls) {
            result += receive(*socket, missing, deadline);
        } else {
            char chunk[16384];
            ERR_clear_error();
            int count = SSL_read(tls.get(), chunk, qMin(missing, 16384));
            if (count > 0) result.append(chunk, count);
            else {
                require(SSL_get_error(tls.get(), count) == SSL_ERROR_WANT_READ, "设备 TLS 连接已断开");
                refill(deadline);
            }
        }
    }
    return result;
}
bool Stream::connected() const {
    if (auto tcp = qobject_cast<QTcpSocket *>(socket.get())) return tcp->state() == QAbstractSocket::ConnectedState;
    if (auto local = qobject_cast<QLocalSocket *>(socket.get())) return local->state() == QLocalSocket::ConnectedState;
    return socket->isOpen();
}
Map Stream::request(Map data) {
    if (data.contains("Request")) {
        data.insert("Label", "Everywhere");
        data.insert("ProtocolVersion", "2");
    }
    auto raw = plist(data);
    write(be32(raw.size()) + raw);
    auto header = read(4);
    auto response = dictionary(read(int(qFromBigEndian<quint32>(header.constData()))));
    require(!response.contains("Error"), "设备拒绝请求 · " + response.value("Error").toString());
    return response;
}
} // namespace Backend
