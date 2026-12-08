#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成开发用的自签名 TLS 证书（请勿用于生产）。

依赖：pip install cryptography
默认输出：<AppData>/MyChat/ChatServer/certs/server.crt|key
"""
import argparse
import datetime
import ipaddress
import os
import sys

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID


def default_cert_dir() -> str:
    if os.name == "nt":
        base = os.environ.get("APPDATA") or os.path.expanduser("~")
        return os.path.join(base, "MyChat", "ChatServer", "certs")
    if sys.platform == "darwin":
        return os.path.expanduser("~/Library/Application Support/MyChat/ChatServer/certs")
    base = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    return os.path.join(base, "MyChat", "ChatServer", "certs")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=default_cert_dir(), help="证书输出目录")
    parser.add_argument("--days", type=int, default=3650, help="有效期天数")
    parser.add_argument("--force", action="store_true", help="覆盖已有文件")
    args = parser.parse_args()

    os.makedirs(args.out, exist_ok=True)
    cert_path = os.path.join(args.out, "server.crt")
    key_path = os.path.join(args.out, "server.key")

    if not args.force and (os.path.exists(cert_path) or os.path.exists(key_path)):
        print("证书已存在；如需覆盖请加 --force", file=sys.stderr)
        return 2

    now = datetime.datetime.now(datetime.timezone.utc)
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)

    subject = issuer = x509.Name([
        x509.NameAttribute(NameOID.COMMON_NAME, "localhost"),
        x509.NameAttribute(NameOID.ORGANIZATION_NAME, "MyChat Dev"),
    ])

    cert = (
        x509.CertificateBuilder()
        .subject_name(subject)
        .issuer_name(issuer)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - datetime.timedelta(days=1))
        .not_valid_after(now + datetime.timedelta(days=max(1, args.days)))
        .add_extension(
            x509.SubjectAlternativeName([
                x509.DNSName("localhost"),
                x509.IPAddress(ipaddress.ip_address("127.0.0.1")),
            ]),
            critical=False,
        )
        # 自签名开发证书同时作为客户端的信任锚
        .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
        .add_extension(
            x509.KeyUsage(
                digital_signature=True,
                content_commitment=False,
                key_encipherment=True,
                data_encipherment=False,
                key_agreement=False,
                key_cert_sign=True,
                crl_sign=False,
                encipher_only=False,
                decipher_only=False,
            ),
            critical=True,
        )
        .add_extension(
            x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]),
            critical=False,
        )
        .sign(key, hashes.SHA256())
    )

    key_bytes = key.private_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PrivateFormat.PKCS8,
        encryption_algorithm=serialization.NoEncryption(),
    )
    cert_bytes = cert.public_bytes(serialization.Encoding.PEM)

    with open(key_path, "wb") as f:
        f.write(key_bytes)
    with open(cert_path, "wb") as f:
        f.write(cert_bytes)

    if os.name != "nt":
        os.chmod(key_path, 0o600)

    print("cert:", cert_path)
    print("key :", key_path)
    print()
    print("服务端默认会读取数据目录下的 certs/server.crt|key；")
    print("如果自定义了目录，请设置：")
    print("  MYCHAT_TLS_CERT=" + cert_path)
    print("  MYCHAT_TLS_KEY=" + key_path)
    print("客户端同机运行时通常可自动找到；否则设置：")
    print("  MYCHAT_TLS_CA=" + cert_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
