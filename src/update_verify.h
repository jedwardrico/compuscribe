// ECDSA P-256 / SHA-256 signature check with mbedTLS (built into the ESP32 core;
// the same code is tested on a PC against signatures made by OpenSSL).
#pragma once

#include <string>

// pubKeyPem: PEM public key. sigHex: DER-encoded signature as hex. True only if the
// signature is valid for message under that key.
bool verifyUpdateSignature(const std::string &pubKeyPem, const std::string &message, const std::string &sigHex);
