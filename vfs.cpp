#include "vfs.h"
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <vector>

Superblock& get_superblock();
uint8_t* get_inode_bitmap();
uint8_t* get_data_bitmap();
int32_t get_current_dir_inode();
void set_current_dir_inode(int32_t inum);
bool load_metadata();
bool read_inode(int32_t inum, Inode& out_inode);
bool write_inode(int32_t inum, const Inode& inode);
int alloc_inode_num();
bool free_inode_num(int32_t inum);
int alloc_data_block();
bool free_data_block(uint32_t abs_block_num);
void init_superblock_layout();
bool journal_write_block_atomic(uint32_t target_block, const void* new_block_data, bool force_crash_before_commit = false);
void journal_recover_on_mount();

namespace {
    int find_entry_in_dir(int32_t dir_inum, const std::string& name, DirEntry& out_entry, uint32_t& out_block, size_t& out_offset) {
        Inode dir{};
        if (!read_inode(dir_inum, dir) || dir.type != TYPE_DIR) return -1;

        for (int b = 0; b < DIRECT_BLOCKS; ++b) {
            if (dir.direct_blocks[b] < 0) continue;
            uint8_t buf[BLOCK_SIZE]{};
            uint32_t abs_b = static_cast<uint32_t>(dir.direct_blocks[b]);
            if (!disk_read_block(abs_b, buf)) continue;

            for (size_t off = 0; off + sizeof(DirEntry) <= BLOCK_SIZE; off += sizeof(DirEntry)) {
                DirEntry de{};
                std::memcpy(&de, buf + off, sizeof(DirEntry));
                if (de.is_valid && name == de.name) {
                    out_entry = de;
                    out_block = abs_b;
                    out_offset = off;
                    return de.inode_num;
                }
            }
        }
        return -1;
    }

    bool add_entry_to_dir(int32_t dir_inum, const std::string& name, int32_t target_inum) {
        if (name.size() >= MAX_NAME_LEN) {
            std::cerr << "[Error] Name too long.\n";
            return false;
        }
        Inode dir{};
        if (!read_inode(dir_inum, dir) || dir.type != TYPE_DIR) return false;

        DirEntry existing{};
        uint32_t unused_b = 0;
        size_t unused_off = 0;
        if (find_entry_in_dir(dir_inum, name, existing, unused_b, unused_off) >= 0) {
            std::cerr << "[Error] Entry already exists: " << name << "\n";
            return false;
        }

        for (int b = 0; b < DIRECT_BLOCKS; ++b) {
            if (dir.direct_blocks[b] < 0) {
                int new_blk = alloc_data_block();
                if (new_blk < 0) return false;
                dir.direct_blocks[b] = new_blk;
            }
            uint8_t buf[BLOCK_SIZE]{};
            uint32_t abs_b = static_cast<uint32_t>(dir.direct_blocks[b]);
            if (!disk_read_block(abs_b, buf)) return false;

            for (size_t off = 0; off + sizeof(DirEntry) <= BLOCK_SIZE; off += sizeof(DirEntry)) {
                DirEntry de{};
                std::memcpy(&de, buf + off, sizeof(DirEntry));
                if (!de.is_valid) {
                    de.is_valid = 1;
                    de.inode_num = target_inum;
                    std::memset(de.name, 0, MAX_NAME_LEN);
                    std::strncpy(de.name, name.c_str(), MAX_NAME_LEN - 1);
                    std::memcpy(buf + off, &de, sizeof(DirEntry));
                    disk_write_block(abs_b, buf);

                    dir.size += sizeof(DirEntry);
                    dir.modified_at = std::time(nullptr);
                    write_inode(dir_inum, dir);
                    return true;
                }
            }
        }
        std::cerr << "[Error] Directory is full.\n";
        return false;
    }
}

bool vfs_format(const std::string& disk_path) {
    if (!disk_create_and_open(disk_path)) return false;
    init_superblock_layout();
    std::cout << "[OK] Formatted VFS disk: " << disk_path << "\n";
    return true;
}

bool vfs_mount(const std::string& disk_path) {
    if (!disk_open_existing(disk_path)) return false;
    if (!load_metadata()) return false;
    journal_recover_on_mount();
    set_current_dir_inode(0);
    std::cout << "[OK] Mounted VFS disk: " << disk_path << "\n";
    return true;
}

bool vfs_mkdir(const std::string& name) {
    int new_inum = alloc_inode_num();
    int new_blk = alloc_data_block();
    if (new_inum < 0 || new_blk < 0) {
        std::cerr << "[Error] No space left for directory.\n";
        return false;
    }

    Inode dir{};
    dir.type = TYPE_DIR;
    dir.permissions = 0755;
    dir.is_encrypted = 0;
    dir.size = 2 * sizeof(DirEntry);
    dir.created_at = std::time(nullptr);
    dir.modified_at = dir.created_at;
    for (int i = 0; i < DIRECT_BLOCKS; ++i) dir.direct_blocks[i] = -1;
    dir.direct_blocks[0] = new_blk;
    write_inode(new_inum, dir);

    uint8_t buf[BLOCK_SIZE]{};
    DirEntry dot{};
    dot.is_valid = 1;
    dot.inode_num = new_inum;
    std::strncpy(dot.name, ".", MAX_NAME_LEN - 1);

    DirEntry dotdot{};
    dotdot.is_valid = 1;
    dotdot.inode_num = get_current_dir_inode();
    std::strncpy(dotdot.name, "..", MAX_NAME_LEN - 1);

    std::memcpy(buf, &dot, sizeof(DirEntry));
    std::memcpy(buf + sizeof(DirEntry), &dotdot, sizeof(DirEntry));
    disk_write_block(static_cast<uint32_t>(new_blk), buf);

    if (!add_entry_to_dir(get_current_dir_inode(), name, new_inum)) {
        free_inode_num(new_inum);
        free_data_block(static_cast<uint32_t>(new_blk));
        return false;
    }
    return true;
}

bool vfs_touch(const std::string& name, bool encrypted) {
    int new_inum = alloc_inode_num();
    if (new_inum < 0) {
        std::cerr << "[Error] No free inodes.\n";
        return false;
    }

    Inode file{};
    file.type = TYPE_FILE;
    file.permissions = 0644;
    file.is_encrypted = encrypted ? 1 : 0;
    file.size = 0;
    file.created_at = std::time(nullptr);
    file.modified_at = file.created_at;
    for (int i = 0; i < DIRECT_BLOCKS; ++i) file.direct_blocks[i] = -1;
    write_inode(new_inum, file);

    if (!add_entry_to_dir(get_current_dir_inode(), name, new_inum)) {
        free_inode_num(new_inum);
        return false;
    }
    return true;
}

bool vfs_write_file(const std::string& name, const std::string& content, const std::string& key) {
    DirEntry de{};
    uint32_t b = 0;
    size_t off = 0;
    int inum = find_entry_in_dir(get_current_dir_inode(), name, de, b, off);
    if (inum < 0) {
        std::cerr << "[Error] File not found: " << name << "\n";
        return false;
    }

    Inode file{};
    if (!read_inode(inum, file) || file.type != TYPE_FILE) {
        std::cerr << "[Error] Not a regular file.\n";
        return false;
    }
    if (!can_write_perm(file.permissions)) {
        std::cerr << "[Error] Permission denied (write).\n";
        return false;
    }

    std::string data_to_store = file.is_encrypted ? encrypt_decrypt_xor(content, key) : content;
    size_t max_capacity = static_cast<size_t>(DIRECT_BLOCKS) * BLOCK_SIZE;
    if (data_to_store.size() > max_capacity) {
        std::cerr << "[Error] Content exceeds max direct block size (" << max_capacity << " bytes).\n";
        return false;
    }

    size_t needed_blocks = (data_to_store.size() + BLOCK_SIZE - 1) / BLOCK_SIZE;
    for (size_t i = 0; i < DIRECT_BLOCKS; ++i) {
        if (i < needed_blocks) {
            if (file.direct_blocks[i] < 0) {
                int blk = alloc_data_block();
                if (blk < 0) return false;
                file.direct_blocks[i] = static_cast<int32_t>(blk);
            }
            uint8_t blk_buf[BLOCK_SIZE]{};
            size_t chunk_off = i * BLOCK_SIZE;
            size_t chunk_len = (std::min)(static_cast<size_t>(BLOCK_SIZE), data_to_store.size() - chunk_off);
            if (chunk_len > 0) {
                std::memcpy(blk_buf, data_to_store.data() + chunk_off, chunk_len);
            }
            if (!journal_write_block_atomic(static_cast<uint32_t>(file.direct_blocks[i]), blk_buf, false)) {
                return false;
            }
        } else if (file.direct_blocks[i] >= 0) {
            free_data_block(static_cast<uint32_t>(file.direct_blocks[i]));
            file.direct_blocks[i] = -1;
        }
    }

    file.size = static_cast<uint32_t>(data_to_store.size());
    file.modified_at = std::time(nullptr);
    if (!write_inode(inum, file)) {
        return false;
    }
    std::cout << "[OK] Wrote " << file.size << " bytes to " << name << ".\n";
    return true;
}

bool vfs_read_file(const std::string& name, std::string& out_content, const std::string& key) {
    DirEntry de{};
    uint32_t b = 0;
    size_t off = 0;
    int inum = find_entry_in_dir(get_current_dir_inode(), name, de, b, off);
    if (inum < 0) {
        std::cerr << "[Error] File not found: " << name << "\n";
        return false;
    }

    Inode file{};
    if (!read_inode(inum, file) || file.type != TYPE_FILE) {
        std::cerr << "[Error] Not a regular file.\n";
        return false;
    }
    if (!can_read_perm(file.permissions)) {
        std::cerr << "[Error] Permission denied (read).\n";
        return false;
    }

    std::string raw;
    raw.reserve(file.size);
    size_t remaining = file.size;

    for (size_t i = 0; i < DIRECT_BLOCKS && remaining > 0; ++i) {
        if (file.direct_blocks[i] < 0) break;
        uint8_t blk_buf[BLOCK_SIZE]{};
        if (!disk_read_block(static_cast<uint32_t>(file.direct_blocks[i]), blk_buf)) return false;
        size_t take = (std::min)(static_cast<size_t>(BLOCK_SIZE), remaining);
        raw.append(reinterpret_cast<const char*>(blk_buf), take);
        remaining -= take;
    }

    out_content = file.is_encrypted ? encrypt_decrypt_xor(raw, key) : raw;
    return true;
}

bool vfs_rm(const std::string& name) {
    if (name == "." || name == "..") return false;
    DirEntry de{};
    uint32_t dir_blk = 0;
    size_t dir_off = 0;
    int inum = find_entry_in_dir(get_current_dir_inode(), name, de, dir_blk, dir_off);
    if (inum < 0) {
        std::cerr << "[Error] Not found: " << name << "\n";
        return false;
    }

    Inode node{};
    if (!read_inode(inum, node)) return false;

    for (int i = 0; i < DIRECT_BLOCKS; ++i) {
        if (node.direct_blocks[i] >= 0) {
            free_data_block(static_cast<uint32_t>(node.direct_blocks[i]));
        }
    }
    free_inode_num(inum);

    uint8_t buf[BLOCK_SIZE]{};
    disk_read_block(dir_blk, buf);
    de.is_valid = 0;
    std::memcpy(buf + dir_off, &de, sizeof(DirEntry));
    disk_write_block(dir_blk, buf);
    return true;
}

bool vfs_chmod(const std::string& name, uint16_t perm) {
    DirEntry de{};
    uint32_t b = 0;
    size_t off = 0;
    int inum = find_entry_in_dir(get_current_dir_inode(), name, de, b, off);
    if (inum < 0) return false;

    Inode node{};
    if (!read_inode(inum, node)) return false;
    node.permissions = perm;
    node.modified_at = std::time(nullptr);
    return write_inode(inum, node);
}

void vfs_ls() {
    Inode dir{};
    if (!read_inode(get_current_dir_inode(), dir) || dir.type != TYPE_DIR) return;

    std::cout << std::left << std::setw(8) << "Inode"
              << std::setw(8) << "Type"
              << std::setw(8) << "Perm"
              << std::setw(8) << "Enc"
              << std::setw(10) << "Size"
              << "Name\n";

    for (int b = 0; b < DIRECT_BLOCKS; ++b) {
        if (dir.direct_blocks[b] < 0) continue;
        uint8_t buf[BLOCK_SIZE]{};
        if (!disk_read_block(static_cast<uint32_t>(dir.direct_blocks[b]), buf)) continue;

        for (size_t off = 0; off + sizeof(DirEntry) <= BLOCK_SIZE; off += sizeof(DirEntry)) {
            DirEntry de{};
            std::memcpy(&de, buf + off, sizeof(DirEntry));
            if (!de.is_valid) continue;

            Inode n{};
            read_inode(de.inode_num, n);
            std::string t = (n.type == TYPE_DIR) ? "DIR" : "FILE";
            std::cout << std::left << std::setw(8) << de.inode_num
                      << std::setw(8) << t
                      << std::setw(8) << std::oct << n.permissions << std::dec
                      << std::setw(8) << (n.is_encrypted ? "YES" : "NO")
                      << std::setw(10) << n.size
                      << de.name << "\n";
        }
    }
}

void vfs_stat(const std::string& name) {
    DirEntry de{};
    uint32_t b = 0;
    size_t off = 0;
    int inum = find_entry_in_dir(get_current_dir_inode(), name, de, b, off);
    if (inum < 0) {
        std::cerr << "[Error] Entry not found.\n";
        return;
    }
    Inode n{};
    read_inode(inum, n);
    std::cout << "Name: " << de.name << "\n"
              << "Inode: " << inum << "\n"
              << "Type: " << (n.type == TYPE_DIR ? "Directory" : "File") << "\n"
              << "Size: " << n.size << " bytes\n"
              << "Permissions: " << std::oct << n.permissions << std::dec << "\n"
              << "Encrypted: " << (n.is_encrypted ? "Yes" : "No") << "\n";
}

void vfs_df() {
    Superblock& sb = get_superblock();
    uint8_t* ibm = get_inode_bitmap();
    uint8_t* dbm = get_data_bitmap();

    uint32_t used_inodes = 0;
    for (uint32_t i = 0; i < sb.inode_count; ++i) {
        if (ibm[i / 8] & (1u << (i % 8))) used_inodes++;
    }

    uint32_t max_dblocks = TOTAL_BLOCKS - sb.data_start;
    uint32_t used_dblocks = 0;
    for (uint32_t i = 0; i < max_dblocks; ++i) {
        if (dbm[i / 8] & (1u << (i % 8))) used_dblocks++;
    }

    std::cout << "Disk Block Size: " << sb.block_size << " bytes | Total Blocks: " << sb.total_blocks << "\n"
              << "Inodes Used: " << used_inodes << " / " << sb.inode_count << "\n"
              << "Data Blocks Used: " << used_dblocks << " / " << max_dblocks << "\n";
}

void vfs_simulate_crash(const std::string& name, const std::string& content) {
    DirEntry de{};
    uint32_t b = 0;
    size_t off = 0;
    int inum = find_entry_in_dir(get_current_dir_inode(), name, de, b, off);
    if (inum < 0) {
        std::cerr << "[Error] Create file first using touch.\n";
        return;
    }
    Inode file{};
    read_inode(inum, file);
    if (file.direct_blocks[0] < 0) {
        int blk = alloc_data_block();
        if (blk < 0) return;
        file.direct_blocks[0] = blk;
        file.size = static_cast<uint32_t>(std::min<size_t>(content.size(), BLOCK_SIZE));
        write_inode(inum, file);
    }

    uint8_t buf[BLOCK_SIZE]{};
    std::memcpy(buf, content.data(), std::min<size_t>(content.size(), BLOCK_SIZE));
    journal_write_block_atomic(static_cast<uint32_t>(file.direct_blocks[0]), buf, true);
}