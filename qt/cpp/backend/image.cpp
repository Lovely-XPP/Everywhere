#include "device.h"

namespace Backend {
namespace {
/// 下载仅在后台线程执行。禁止重定向签名请求，设备标识只提交到 Apple 的 HTTPS 服务。
Bytes fetch(QUrl url, Bytes body = {}) {
    Bytes data;
    QString error;
    std::unique_ptr<QThread> thread(QThread::create([&] {
        QNetworkAccessManager network;
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "text/xml");
        QEventLoop loop;
        auto reply = body.isEmpty() ? network.get(request) : network.post(request, body);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QIODevice::readyRead, &loop, [&] {
            if (reply->bytesAvailable() > 256 * 1024 * 1024) reply->abort();
        });
        QTimer::singleShot(65000, reply, &QNetworkReply::abort);
        if (!reply->isFinished()) loop.exec();
        if (reply->error() == QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200)
            data = reply->readAll();
        else error = reply->errorString();
    }));
    thread->start();
    thread->wait();
    require(!data.isEmpty(), "开发镜像服务不可用 · " + url.host() + " " + error);
    return data;
}
/// 仅缓存公共镜像文件。设备票据、随机数和配对材料均不写入缓存。
Bytes asset(QString path) {
    auto name = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/Everywhere/DDI/" + path;
    if (QFileInfo(name).size() > 0) return readFile(name);
    auto bytes = fetch(QUrl("https://raw.githubusercontent.com/doronz88/DeveloperDiskImage/main/" + path));
    QDir().mkpath(QFileInfo(name).absolutePath());
    QSaveFile out(name);
    if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size()) out.commit();
    return bytes;
}
Map buildIdentity(const Map &manifest, const Map &ids) {
    for (const auto &entry : manifest.value("BuildIdentities").toList()) {
        auto row = entry.toMap();
        if (row.contains("ApBoardID") && row.value("ApBoardID").toString().toUInt(nullptr, 0) == ids.value("BoardId").toUInt() &&
            row.value("ApChipID").toString().toUInt(nullptr, 0) == ids.value("ChipID").toUInt())
            return row.value("Manifest").toMap();
    }
    throw QString("此开发镜像不包含目标设备的板型，请使用匹配的开发工具准备镜像");
}
Bytes ticket(const Map &manifest, const Map &ids, QVariant ecid, const Bytes &nonce) {
    require(ecid.isValid() && !nonce.isEmpty(), "设备未提供开发镜像签名参数");
    Map request{{"@HostPlatformInfo", "mac"}, {"@VersionInfo", "libauthinstall-1104.0.9"}, {"@UUID", uuid().toUpper()},
                {"@ApImg4Ticket", true}, {"@BBTicket", true}, {"ApBoardID", ids.value("BoardId")},
                {"ApChipID", ids.value("ChipID")}, {"ApECID", ecid}, {"ApNonce", nonce},
                {"ApProductionMode", true}, {"ApSecurityDomain", 1}, {"ApSecurityMode", true},
                {"SepNonce", Bytes(20, 0)}, {"UID_MODE", false}};
    for (auto it = ids.begin(); it != ids.end(); ++it) if (it.key().startsWith("Ap,")) request.insert(it.key(), it.value());
    auto rules = manifest.value("LoadableTrustCache").toMap().value("Info").toMap().value("RestoreRequestRules").toList();
    const QStringList enabled{"ApRawProductionMode", "ApCurrentProductionMode", "ApRawSecurityMode", "ApRequiresImage4"};
    for (auto name : {"LoadableTrustCache", "PersonalizedDMG"}) {
        auto element = manifest.value(name).toMap();
        require(element.value("Trusted").toBool(), "开发镜像清单缺少受信任的组件");
        element.remove("Info");
        for (auto &rule : std::as_const(rules)) {
            auto conditions = rule.toMap().value("Conditions").toMap();
            bool matches = true;
            for (auto it = conditions.begin(); it != conditions.end(); ++it)
                matches &= enabled.contains(it.key()) && it.value().toBool();
            if (!matches) continue;
            auto actions = rule.toMap().value("Actions").toMap();
            for (auto it = actions.begin(); it != actions.end(); ++it)
                if (it.value().toInt() != 255) element.insert(it.key(), it.value());
        }
        request.insert(name, element);
    }
    auto result = fetch(QUrl("https://gs.apple.com/TSS/controller?action=2"), plist(request));
    auto i = result.indexOf("REQUEST_STRING=");
    require(i >= 0, "Apple 未签发该开发镜像的票据");
    return dictionary(result.mid(i + 15)).value("ApImg4Ticket").toByteArray();
}
} // namespace
/// 复用已挂载镜像。旧系统使用 Developer，17 起使用可用的 PersonalizedDMG。
void mountImage(Stream &stream, QVersionNumber version, QVariant ecid) {
    bool modern = version.majorVersion() >= 17;
    QString type = modern ? "Personalized" : "Developer";
    auto existing = stream.request({{"Command", "LookupImage"}, {"ImageType", type}});
    if (existing.value("ImagePresent").toBool() || !existing.value("ImageSignature").toList().isEmpty()) return;
    if (modern) {
        auto copy = stream.request({{"Command", "CopyDevices"}});
        for (auto entry : copy.value("EntryList").toList())
            if (entry.toMap().value("DiskImageType").toString() == type) return;
    }
    Bytes image, signature;
    Map mount{{"Command", "MountImage"}, {"ImageType", type}};
    if (modern) {
        auto ids = stream.request({{"Command", "QueryPersonalizationIdentifiers"}}).value("PersonalizationIdentifiers").toMap();
        require(ids.contains("BoardId") && ids.contains("ChipID"), "手机未报告镜像板型");
        QString path = "PersonalizedImages/Xcode_iOS_DDI_Personalized/";
        QString local = "/Library/Developer/DeveloperDiskImages/iOS_DDI/Restore/";
        bool xcode = QFile::exists(local + "BuildManifest.plist");
        auto raw = xcode ? readFile(local + "BuildManifest.plist") : asset(path + "BuildManifest.plist");
        auto manifest = buildIdentity(dictionary(raw), ids);
        auto component = [&](QString name, QString filename) {
            auto entry = manifest.value(name).toMap();
            auto file = entry.value("Info").toMap().value("Path").toString();
            require(!file.isEmpty() && !file.contains("..") && !QDir::isAbsolutePath(file), "镜像文件路径无效");
            auto bytes = xcode ? readFile(local + file) : asset(path + filename);
            require(QCryptographicHash::hash(bytes, QCryptographicHash::Sha384) == entry.value("Digest").toByteArray(),
                    "开发镜像与清单的 SHA-384 摘要不匹配");
            return bytes;
        };
        image = component("PersonalizedDMG", "Image.dmg");
        mount["ImageTrustCache"] = component("LoadableTrustCache", "Image.dmg.trustcache");
        auto nonce = stream.request({{"Command", "QueryNonce"}, {"PersonalizedImageType", "DeveloperDiskImage"}})
            .value("PersonalizationNonce").toByteArray();
        signature = ticket(manifest, ids, ecid, nonce);
    } else {
        auto path = "DeveloperDiskImages/" + QString::number(version.majorVersion()) + "." +
                    QString::number(version.minorVersion()) + "/DeveloperDiskImage.dmg";
        image = asset(path);
        signature = asset(path + ".signature");
    }
    require(!image.isEmpty() && !signature.isEmpty(), "缺少有效的开发镜像或签名");
    auto ready = stream.request({{"Command", "ReceiveBytes"}, {"ImageType", type},
                                 {"ImageSize", qint64(image.size())}, {"ImageSignature", signature}});
    require(ready.value("Status") == "ReceiveBytesAck", "手机拒绝接收开发镜像");
    QDeadlineTimer deadline(60000);
    for (qsizetype i = 0; i < image.size(); i += 65536) stream.write(image.mid(i, 65536), deadline);
    auto size = qFromBigEndian<quint32>(stream.read(4, deadline).constData());
    require(dictionary(stream.read(int(size), deadline)).value("Status") == "Complete", "开发镜像传输失败");
    mount["ImageSignature"] = signature;
    require(stream.request(mount).value("Status") == "Complete", "开发镜像挂载失败，请检查开发者模式");
}
} // namespace Backend
