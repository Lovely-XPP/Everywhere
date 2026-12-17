#include "common.h"
#include <openssl/rand.h>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#endif
namespace Backend {
/// 密钥只交给系统凭据库。不可用时停止开启遥控，不回退到明文文件。
QString credential(QString account, bool remove) {
    unsigned char bytes[16];
    require(RAND_bytes(bytes, sizeof(bytes)) == 1, "无法生成配对码");
    auto generated = Bytes(reinterpret_cast<const char *>(bytes), 16).toHex();
    Bytes saved;
#ifdef Q_OS_WIN
    auto name = ("Everywhere/" + account).toStdWString();
    PCREDENTIALW entry = nullptr;
    if (CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &entry)) {
        saved = Bytes(reinterpret_cast<const char *>(entry->CredentialBlob), entry->CredentialBlobSize);
        CredFree(entry);
        if (remove) require(CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0), "无法撤销 Windows 凭据");
    } else {
        require(GetLastError() == ERROR_NOT_FOUND, "Windows 凭据服务不可用");
        if (!remove) {
            CREDENTIALW row{};
            row.Type = CRED_TYPE_GENERIC;
            row.TargetName = name.data();
            row.CredentialBlob = reinterpret_cast<LPBYTE>(generated.data());
            row.CredentialBlobSize = DWORD(generated.size());
            row.Persist = CRED_PERSIST_LOCAL_MACHINE;
            require(CredWriteW(&row, 0), "无法保存 Windows 凭据");
            saved = generated;
        }
    }
#elif defined(Q_OS_MACOS)
    auto user = account.toUtf8();
    SecKeychainItemRef item = nullptr;
    UInt32 size = 0;
    void *data = nullptr;
    auto result = SecKeychainFindGenericPassword(nullptr, 10, "Everywhere", UInt32(user.size()), user.constData(),
                                                 &size, &data, &item);
    if (result == errSecSuccess) {
        saved = Bytes(static_cast<const char *>(data), size);
        SecKeychainItemFreeContent(nullptr, data);
        if (remove) result = SecKeychainItemDelete(item);
        CFRelease(item);
        require(result == errSecSuccess, "无法撤销钥匙串凭据");
    } else {
        require(result == errSecItemNotFound, "无法读取钥匙串");
        if (!remove) {
            result = SecKeychainAddGenericPassword(nullptr, 10, "Everywhere", UInt32(user.size()), user.constData(),
                                                    UInt32(generated.size()), generated.constData(), nullptr);
            require(result == errSecSuccess, "无法写入钥匙串");
            saved = generated;
        }
    }
#else
    auto execute = [&](QStringList action, Bytes input = {}) {
        QProcess process;
        process.start("secret-tool", action + QStringList{"service", "Everywhere", "username", account});
        require(process.waitForStarted(), "请安装 libsecret-tools 并启用 Secret Service");
        if (!input.isEmpty()) process.write(input);
        process.closeWriteChannel();
        require(process.waitForFinished(15000) && process.exitStatus() == QProcess::NormalExit, "凭据服务超时");
        require(!process.exitCode() || (action.first() == "lookup" && process.readAllStandardError().isEmpty()),
                "无法访问 Secret Service");
        return process.readAllStandardOutput().trimmed();
    };
    saved = execute({"lookup"});
    if (remove && !saved.isEmpty()) execute({"clear"});
    if (!remove && saved.isEmpty()) {
        execute({"store", "--label=Everywhere"}, generated);
        saved = execute({"lookup"});
        require(saved == generated, "凭据保存失败");
    }
#endif
    if (remove) return {};
    require(saved.size() == 32 && Bytes::fromHex(saved).toHex() == saved, "遥控凭据无效，请先撤销配对");
    return QString::fromLatin1(saved);
}
} // namespace Backend
