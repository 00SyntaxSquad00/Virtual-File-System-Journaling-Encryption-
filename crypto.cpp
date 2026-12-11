#include "vfs.h"

std::string encrypt_decrypt_xor(const std::string& input, const std::string& key) {
    if (key.empty() || input.empty()) {
        return input;
    }
    std::string output = input;
    for (size_t i = 0; i < input.size(); ++i) {
        unsigned char k = static_cast<unsigned char>(key[i % key.size()]);
        output[i] = static_cast<char>(static_cast<unsigned char>(input[i]) ^ k ^ static_cast<unsigned char>((i * 31) & 0xFF));
    }
    return output;
}

bool can_read_perm(uint16_t perm) {
    // Owner read bit in octal (e.g., 0400, 0600, 0644)
    return (perm & 0400) != 0;
}

bool can_write_perm(uint16_t perm) {
    // Owner write bit in octal (e.g., 0200, 0600, 0644)
    return (perm & 0200) != 0;
}