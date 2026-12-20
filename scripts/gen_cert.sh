#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
mkdir -p certs

host="${1:-127.0.0.1}"
if [[ "$host" =~ ^[0-9.]+$ ]]; then
    san="IP:${host},IP:127.0.0.1,DNS:localhost"
else
    san="DNS:${host},DNS:localhost,IP:127.0.0.1"
fi

openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
    -keyout certs/server.key -out certs/server.crt -days 365 \
    -subj "/CN=nir-server" -addext "subjectAltName=${san}"
chmod 600 certs/server.key

echo "готово: certs/server.crt и certs/server.key (${san})"
