#include "remote.h"
#include <openssl/err.h>
#include <openssl/crypto.h>
namespace Backend {
/// OpenSSL 内存 BIO 同时支持 usbmuxd 的本地套接字和网络 TCP，握手阶段不读应用明文。
class Peer : public QObject {
    Socket socket;
    Bytes code, buffer;
    std::unique_ptr<SSL, decltype(&SSL_free)> ssl{nullptr, SSL_free};
    QTimer timeout;
    std::function<Json(Json)> handle;
    bool dead = false;
    static unsigned psk(SSL *ssl, unsigned char *out, unsigned size) {
        auto &key = static_cast<Peer *>(SSL_get_app_data(ssl))->code;
        if (key.size() != 32 || size < 32) return 0;
        memcpy(out, key.constData(), 32);
        return 32;
    }
    void closePeer() {
        if (dead) return;
        dead = true;
        socket->close();
        deleteLater();
    }
    void flush() {
        auto out = SSL_get_wbio(ssl.get());
        char bytes[16384];
        while (BIO_pending(out)) {
            int n = BIO_read(out, bytes, sizeof(bytes));
            require(n > 0 && socket->bytesToWrite() < 1048576 && socket->write(bytes, n) == n, "遥控链路写入失败");
        }
    }
    void reply(Json value) {
        auto payload = json(value);
        auto frame = be32(payload.size()) + payload;
        require(SSL_write(ssl.get(), frame.constData(), int(frame.size())) == frame.size(), "遥控响应失败");
        flush();
    }
    void consume() {
        while (buffer.size() >= 4) {
            auto size = qFromBigEndian<quint32>(buffer.constData());
            require(size && size <= 256 * 1024, "无效的遥控帧长度");
            if (buffer.size() < size + 4) return;
            auto r = QJsonDocument::fromJson(buffer.mid(4, size)).object();
            buffer.remove(0, 4 + size);
            require(!QUuid(r["id"].toString()).isNull(), "无效的请求标识");
            if (r["action"] != "status") {
                reply({{"id", r["id"]}, {"phase", "delivered"}, {"message", "主机已收到请求"}, {"targets", QJsonArray{}}});
                if (socket->bytesToWrite()) socket->waitForBytesWritten(500);
            }
            reply(handle(r));
        }
    }
    void pump() {
        if (dead) return;
        try {
            do {
                auto data = socket->read(65536);
                if (!data.isEmpty()) require(BIO_write(SSL_get_rbio(ssl.get()), data.constData(), int(data.size())) == data.size(),
                                             "遥控输入失败");
                for (;;) {
                    char chunk[16384];
                    ERR_clear_error();
                    int count = SSL_read(ssl.get(), chunk, sizeof(chunk));
                    int error = count <= 0 ? SSL_get_error(ssl.get(), count) : 0;
                    flush();
                    if (count <= 0) {
                        require(error == SSL_ERROR_WANT_READ, "遥控已断开");
                        break;
                    }
                    timeout.start(180000);
                    buffer.append(chunk, count);
                    consume();
                }
            } while (socket->bytesAvailable() > 0);
        } catch (const QString &) { closePeer(); }
    }
  public:
    ~Peer() override { socket->disconnect(this); }
    Peer(Socket channel, QString key, bool server, std::function<Json(Json)> request)
        : socket(std::move(channel)), code(key.toLatin1()), handle(std::move(request)) {
        std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx(SSL_CTX_new(TLS_method()), SSL_CTX_free);
        require(ctx && SSL_CTX_set_min_proto_version(ctx.get(), TLS1_2_VERSION) &&
                SSL_CTX_set_max_proto_version(ctx.get(), TLS1_2_VERSION) &&
                SSL_CTX_set_cipher_list(ctx.get(), "PSK-AES128-GCM-SHA256"), "缺少 TLS-PSK 支持");
        SSL_CTX_set_psk_server_callback(ctx.get(), [](SSL *s, const char *id, unsigned char *out, unsigned n) {
            return id && Bytes(id) == "VirtualLocation/1" ? psk(s, out, n) : 0u;
        });
        SSL_CTX_set_psk_client_callback(ctx.get(), [](SSL *s, const char *, char *id, unsigned len, unsigned char *out, unsigned n) {
            constexpr char label[] = "VirtualLocation/1";
            if (len < sizeof(label)) return 0u;
            memcpy(id, label, sizeof(label));
            return psk(s, out, n);
        });
        ssl.reset(SSL_new(ctx.get()));
        require(bool(ssl), "TLS 初始化失败");
        SSL_set_app_data(ssl.get(), this);
        SSL_set_bio(ssl.get(), BIO_new(BIO_s_mem()), BIO_new(BIO_s_mem()));
        if (server) SSL_set_accept_state(ssl.get());
        else SSL_set_connect_state(ssl.get());
        connect(socket.get(), &QIODevice::readyRead, this, &Peer::pump);
        connect(socket.get(), &QIODevice::readChannelFinished, this, &Peer::closePeer);
        connect(&timeout, &QTimer::timeout, this, &Peer::closePeer);
        timeout.start(10000);
        QTimer::singleShot(0, this, &Peer::pump);
    }
};
Remote::Remote(Software &driver) : software(driver) {
    connect(&server, &QTcpServer::newConnection, this, [this] {
        while (auto socket = server.nextPendingConnection()) {
            socket->setParent(nullptr);
            socket->setReadBufferSize(524288);
            try { attach(Socket(socket), {}); } catch (const QString &) {}
        }
    });
    connect(&retry, &QTimer::timeout, this, [this] {
        if (cable || usb.isEmpty()) return;
        try { attach(usbChannel(usb, 49371), usb); } catch (const QString &) {}
    });
}
Remote::~Remote() { stop(); }
void Remote::attach(Socket socket, QString id) {
    if (peers.size() >= 32) return;
    auto peer = new Peer(std::move(socket), code, id.isEmpty(), [this, id](Json r) { return request(r, id); });
    if (!id.isEmpty()) cable = peer;
    peers.insert(peer);
    connect(peer, &QObject::destroyed, this, [this, peer] { peers.remove(peer); });
}
void Remote::stop() {
    retry.stop();
    server.close();
    usb.clear();
    while (!peers.isEmpty()) delete *peers.begin();
    if (registration) {
        using Dispose = void (*)(void *);
        auto fn = reinterpret_cast<Dispose>(dns.resolve("DNSServiceRefDeallocate"));
        if (fn) fn(registration);
        registration = nullptr;
    }
    code.clear();
    secret.clear();
}
void Remote::credentials() {
    if (!code.isEmpty()) return;
    secret = credential("grant-secret");
    code = credential("remote-code");
}
Json Remote::state() const { return {{"network", server.isListening()}, {"usb", !usb.isEmpty()}}; }
QString Remote::grant(const QString &id) const {
    return QString::fromLatin1(QMessageAuthenticationCode::hash((code + "|" + key(id)).toUtf8(),
        Bytes::fromHex(secret.toLatin1()), QCryptographicHash::Sha256).toHex().left(32));
}
Json Remote::request(const Json &r, QString bound) {
    bool wired = !bound.isEmpty();
    if (!wired) {
        auto dev = r["grant"]["device"].toString();
        auto token = r["grant"]["token"].toString().toUtf8();
        if (!dev.isEmpty() && dev.size() <= 64 && token.size() == 32 &&
            !CRYPTO_memcmp(token.constData(), grant(dev).toLatin1().constData(), 32)) bound = dev;
    }
    auto respond = [&](QString phase, QString message) {
        Json result{{"id", r["id"]}, {"phase", phase}, {"message", message}, {"targets", software.targets(bound)}};
        if (!bound.isEmpty()) result["boundDevice"] = bound;
        if (wired) result["grant"] = Json{{"device", bound}, {"token", grant(bound)}};
        return result;
    };
    if (r["action"] == "status") return respond("status", "主机已连接");
    if (bound.isEmpty() || key(r["device"].toString()) != key(bound)) return respond("rejected", "请先通过 USB 绑定本机");
    const QUuid session(r["session"].toString());
    if (session.isNull()) return respond("rejected", "无效的会话标识");
    auto revision = session.toString(QUuid::WithoutBraces);
    Json op{{"op", r["action"]}, {"device", bound}, {"revision", revision},
            {"latitude", r["latitude"]}, {"longitude", r["longitude"]}};
    try {
        auto result = receipts.once(key(bound) + "/" + QUuid(r["id"].toString()).toString(), op, [&]() -> Json {
            try {
                auto remaining = (r["expires"].toDouble() + 978307200.) * 1000. - double(now());
                require(remaining >= 0 && remaining <= 60000, "请求已过期或有效期超过 60 秒");
                require(r["action"] == "apply" || r["action"] == "clear", "未知遥控操作");
                std::optional<Point> coords;
                if (r["action"] == "apply") coords = point(r["latitude"], r["longitude"]);
                software.run(op, coords, qint64((r["expires"].toDouble() + 978307200.) * 1000.));
                return {{"phase", "accepted"}, {"message", "命令已发送，请在手机诊断页核对新样本"}};
            } catch (const QString &e) {
                return {{"phase", e.contains("结果未知") ? "unknown" : "rejected"}, {"message", e}};
            }
        });
        return respond(result["phase"].toString(), result["message"].toString());
    } catch (const QString &e) { return respond("rejected", e); }
}
QJsonValue Remote::run(const Json &r) {
    auto op = r["op"].toString();
    if (op == "reveal") return code;
    if (op == "stop" || op == "revoke") {
        stop();
        if (op == "revoke") {
            receipts = {};
            credential("remote-code", true);
            credential("grant-secret", true);
        }
        return {};
    }
    if (op == "usb") {
        auto id = r["device"].toString();
        require(usb.isEmpty() && software.usb(id), "请先选择通过 USB 连接的手机");
        credentials();
        usb = id;
        retry.start(2000);
        return {};
    }
    auto port = r["port"].toInt();
    require(op == "network" && !server.isListening() && port > 0 && port <= 65535, "无法开启网络遥控");
    credentials();
    require(server.listen(QHostAddress::Any, quint16(port)), "无法监听遥控端口");
    if (r["bonjour"].toBool()) {
#ifdef Q_OS_MACOS
        dns.setFileName("/usr/lib/libdns_sd.dylib");
#elif defined(Q_OS_WIN)
        dns.setFileName("dnssd");
#else
        dns.setFileNameAndVersion("dns_sd", 1);
#endif
        using Register = int (*)(void **, quint32, quint32, const char *, const char *, const char *,
                                                const char *, quint16, quint16, const void *, void *, void *);
        auto fn = reinterpret_cast<Register>(dns.resolve("DNSServiceRegister"));
        if (!fn || fn(&registration, 0, 0, nullptr, "_vloc-remote._tcp", nullptr, nullptr,
                      qToBigEndian(quint16(port)), 0, nullptr, nullptr, nullptr)) {
            registration = nullptr;
            publish({{"notice", "Bonjour 广播不可用，可手动输入主机地址"}});
        }
    }
    return {};
}
} // namespace Backend
