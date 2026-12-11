#include "vfs.h"
#include <fstream>
#include <iostream>
#include <vector>

namespace {
    std::fstream g_disk_stream;
    std::string g_disk_path;
}

bool disk_create_and_open(const std::string& path) {
    disk_close();
    g_disk_path = path;

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        std::cerr << "[Error] Cannot create disk image: " << path << "\n";
        return false;
    }

    std::vector<char> zeros(BLOCK_SIZE, 0);
    for (uint32_t i = 0; i < TOTAL_BLOCKS; ++i) {
        out.write(zeros.data(), BLOCK_SIZE);
        if (!out) {
            std::cerr << "[Error] Failed writing zeros to block " << i << "\n";
            return false;
        }
    }
    out.flush();
    out.close();

    return disk_open_existing(path);
}

bool disk_open_existing(const std::string& path) {
    disk_close();
    g_disk_path = path;

    g_disk_stream.open(path, std::ios::binary | std::ios::in | std::ios::out);
    if (!g_disk_stream.is_open()) {
        std::cerr << "[Error] Cannot open disk image: " << path << "\n";
        return false;
    }

    g_disk_stream.clear();
    g_disk_stream.seekg(0, std::ios::end);
    std::streamoff actual_size = g_disk_stream.tellg();
    std::streamoff expected_size = static_cast<std::streamoff>(BLOCK_SIZE) * TOTAL_BLOCKS;
    if (!g_disk_stream.good() || actual_size != expected_size) {
        std::cerr << "[Error] Disk size mismatch. Expected " << expected_size
                  << ", got " << actual_size << "\n";
        disk_close();
        return false;
    }
    g_disk_stream.clear();
    return true;
}

void disk_close() {
    if (g_disk_stream.is_open()) {
        g_disk_stream.clear();
        g_disk_stream.flush();
        g_disk_stream.close();
    }
    g_disk_stream.clear();
}

bool disk_is_open() {
    return g_disk_stream.is_open();
}

bool disk_read_block(uint32_t block_num, void* buffer) {
    if (!disk_is_open() || block_num >= TOTAL_BLOCKS || !buffer) {
        return false;
    }
    g_disk_stream.clear();
    std::streamoff offset = static_cast<std::streamoff>(block_num) * BLOCK_SIZE;
    g_disk_stream.seekg(offset, std::ios::beg);
    if (!g_disk_stream.good()) return false;

    g_disk_stream.read(static_cast<char*>(buffer), BLOCK_SIZE);
    bool ok = (g_disk_stream.gcount() == static_cast<std::streamsize>(BLOCK_SIZE));
    if (!ok) g_disk_stream.clear();
    return ok;
}

bool disk_write_block(uint32_t block_num, const void* buffer, bool sync_now) {
    if (!disk_is_open() || block_num >= TOTAL_BLOCKS || !buffer) {
        return false;
    }
    g_disk_stream.clear();
    std::streamoff offset = static_cast<std::streamoff>(block_num) * BLOCK_SIZE;
    g_disk_stream.seekp(offset, std::ios::beg);
    if (!g_disk_stream.good()) return false;

    g_disk_stream.write(static_cast<const char*>(buffer), BLOCK_SIZE);
    if (!g_disk_stream.good()) {
        g_disk_stream.clear();
        return false;
    }

    if (sync_now) {
        g_disk_stream.flush();
        if (!g_disk_stream.good()) {
            g_disk_stream.clear();
            return false;
        }
    }
    return true;
}