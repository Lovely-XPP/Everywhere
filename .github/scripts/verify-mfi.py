"""构建 APK 前检查发布材料，仅在 CI 工作区读取，不作为应用资源。"""
from pathlib import Path
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.serialization.pkcs7 import load_der_pkcs7_certificates


def verify(folder: Path) -> None:
    """要求 PKCS#7 包含与配件私钥匹配的 P-256 证书。"""
    key = serialization.load_der_private_key((folder / "identity.pk8").read_bytes(), None)
    certs = load_der_pkcs7_certificates((folder / "certificate.p7b").read_bytes())
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(key.curve, ec.SECP256R1):
        raise ValueError("需要 P-256 配件身份")
    if not any(cert.public_key() == key.public_key() for cert in certs):
        raise ValueError("配件证书与私钥不匹配")


if __name__ == "__main__":
    verify(Path("asset/mfi"))
