#include "vfs.h"
#include <cstring>
#include <ctime>
#include <iostream>

int alloc_inode_num();
int alloc_data_block();
bool write_inode(int32_t inum, const Inode& inode);

namespace {
    Superblock g_sb{};
    uint8_t g_inode_bitmap[BLOCK_SIZE]{};
    uint8_t g_data_bitmap[BLOCK_SIZE]{};
    int32_t g_current_dir = 0;

    bool set_bitmap_bit(uint8_t* bm, uint32_t bit_idx, bool used) {
        if (!bm) return false;
        uint32_t byte_idx = bit_idx / 8;
        if (byte_idx >= BLOCK_SIZE) return false;
        uint8_t mask = static_cast<uint8_t>(1u << (bit_idx % 8));
        if (used) {
            bm[byte_idx] |= mask;
        } else {
            bm[byte_idx] &= static_cast<uint8_t>(~mask);
        }
        return true;
    }

    bool test_bitmap_bit(const uint8_t* bm, uint32_t bit_idx) {
        if (!bm) return false;
        uint32_t byte_idx = bit_idx / 8;
        if (byte_idx >= BLOCK_SIZE) return false;
        return (bm[byte_idx] & (1u << (bit_idx % 8))) != 0;
    }
}

Superblock& get_superblock() {
    return g_sb;
}

uint8_t* get_inode_bitmap() {
    return g_inode_bitmap;
}

uint8_t* get_data_bitmap() {
    return g_data_bitmap;
}

int32_t get_current_dir_inode() {
    return g_current_dir;
}

void set_current_dir_inode(int32_t inum) {
    g_current_dir = inum;
}

bool save_superblock() {
    uint8_t buf[BLOCK_SIZE]{};
    std::memcpy(buf, &g_sb, sizeof(Superblock));
    return disk_write_block(0, buf, true);
}

bool save_bitmaps() {
    uint8_t buf[BLOCK_SIZE]{};
    std::memcpy(buf, g_inode_bitmap, BLOCK_SIZE);
    if (!disk_write_block(g_sb.inode_bitmap_block, buf, true)) return false;

    std::memset(buf, 0, BLOCK_SIZE);
    std::memcpy(buf, g_data_bitmap, BLOCK_SIZE);
    return disk_write_block(g_sb.data_bitmap_block, buf, true);
}

void init_superblock_layout() {
    std::memset(&g_sb, 0, sizeof(Superblock));
    std::memset(g_inode_bitmap, 0, BLOCK_SIZE);
    std::memset(g_data_bitmap, 0, BLOCK_SIZE);

    uint32_t inodes_per_block = BLOCK_SIZE / sizeof(Inode);
    if (inodes_per_block == 0) inodes_per_block = 1;
    uint32_t inode_tbl_blocks = (MAX_INODES + inodes_per_block - 1) / inodes_per_block;

    uint32_t journal_entries_per_block = BLOCK_SIZE / sizeof(JournalEntry);
    if (journal_entries_per_block == 0) journal_entries_per_block = 1;
    uint32_t journal_blks = (JOURNAL_ENTRIES + journal_entries_per_block - 1) / journal_entries_per_block;

    g_sb.magic = VFS_MAGIC;
    g_sb.block_size = BLOCK_SIZE;
    g_sb.total_blocks = TOTAL_BLOCKS;
    g_sb.inode_count = MAX_INODES;
    g_sb.inode_bitmap_block = 1;
    g_sb.data_bitmap_block = 2;
    g_sb.inode_table_start = 3;
    g_sb.inode_table_blocks = inode_tbl_blocks;
    g_sb.journal_start = g_sb.inode_table_start + g_sb.inode_table_blocks;
    g_sb.journal_blocks = journal_blks;
    g_sb.data_start = g_sb.journal_start + g_sb.journal_blocks;
    g_sb.next_tx_id = 1;

    save_superblock();
    save_bitmaps();

    int root_inum = alloc_inode_num();
    int root_blk = alloc_data_block();
    if (root_inum == 0 && root_blk >= 0) {
        Inode root{};
        root.type = TYPE_DIR;
        root.permissions = 0755;
        root.is_encrypted = 0;
        root.size = 2 * sizeof(DirEntry);
        root.created_at = std::time(nullptr);
        root.modified_at = root.created_at;
        for (uint32_t i = 0; i < DIRECT_BLOCKS; ++i) root.direct_blocks[i] = -1;
        root.direct_blocks[0] = root_blk;
        write_inode(0, root);

        uint8_t buf[BLOCK_SIZE]{};
        DirEntry dot{};
        dot.is_valid = 1;
        dot.inode_num = 0;
        std::strncpy(dot.name, ".", MAX_NAME_LEN - 1);

        DirEntry dotdot{};
        dotdot.is_valid = 1;
        dotdot.inode_num = 0;
        std::strncpy(dotdot.name, "..", MAX_NAME_LEN - 1);

        std::memcpy(buf, &dot, sizeof(DirEntry));
        std::memcpy(buf + sizeof(DirEntry), &dotdot, sizeof(DirEntry));
        disk_write_block(static_cast<uint32_t>(root_blk), buf, true);
    }
    g_current_dir = 0;
}

bool load_metadata() {
    uint8_t buf[BLOCK_SIZE]{};
    if (!disk_read_block(0, buf)) return false;
    std::memcpy(&g_sb, buf, sizeof(Superblock));

    if (g_sb.magic != VFS_MAGIC || g_sb.block_size != BLOCK_SIZE || g_sb.total_blocks != TOTAL_BLOCKS) {
        std::cerr << "[Error] Invalid or unformatted VFS superblock.\n";
        return false;
    }

    if (!disk_read_block(g_sb.inode_bitmap_block, g_inode_bitmap)) return false;
    if (!disk_read_block(g_sb.data_bitmap_block, g_data_bitmap)) return false;
    return true;
}

bool read_inode(int32_t inum, Inode& out_inode) {
    if (inum < 0 || static_cast<uint32_t>(inum) >= g_sb.inode_count) return false;
    uint32_t inodes_per_block = BLOCK_SIZE / sizeof(Inode);
    if (inodes_per_block == 0) inodes_per_block = 1;

    uint32_t u_inum = static_cast<uint32_t>(inum);
    uint32_t blk = g_sb.inode_table_start + (u_inum / inodes_per_block);
    size_t off = (u_inum % inodes_per_block) * sizeof(Inode);
    if (blk >= g_sb.journal_start || off + sizeof(Inode) > BLOCK_SIZE) return false;

    uint8_t buf[BLOCK_SIZE]{};
    if (!disk_read_block(blk, buf)) return false;
    std::memcpy(&out_inode, buf + off, sizeof(Inode));
    return true;
}

bool write_inode(int32_t inum, const Inode& inode) {
    if (inum < 0 || static_cast<uint32_t>(inum) >= g_sb.inode_count) return false;
    uint32_t inodes_per_block = BLOCK_SIZE / sizeof(Inode);
    if (inodes_per_block == 0) inodes_per_block = 1;

    uint32_t u_inum = static_cast<uint32_t>(inum);
    uint32_t blk = g_sb.inode_table_start + (u_inum / inodes_per_block);
    size_t off = (u_inum % inodes_per_block) * sizeof(Inode);
    if (blk >= g_sb.journal_start || off + sizeof(Inode) > BLOCK_SIZE) return false;

    uint8_t buf[BLOCK_SIZE]{};
    if (!disk_read_block(blk, buf)) return false;
    std::memcpy(buf + off, &inode, sizeof(Inode));
    return disk_write_block(blk, buf, true);
}

int alloc_inode_num() {
    for (uint32_t i = 0; i < g_sb.inode_count; ++i) {
        if (!test_bitmap_bit(g_inode_bitmap, i)) {
            if (!set_bitmap_bit(g_inode_bitmap, i, true)) return -1;
            save_bitmaps();
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool free_inode_num(int32_t inum) {
    if (inum < 0 || static_cast<uint32_t>(inum) >= g_sb.inode_count) return false;
    if (!set_bitmap_bit(g_inode_bitmap, static_cast<uint32_t>(inum), false)) return false;
    return save_bitmaps();
}

int alloc_data_block() {
    if (g_sb.data_start >= TOTAL_BLOCKS) return -1;
    uint32_t max_dblocks = TOTAL_BLOCKS - g_sb.data_start;
    for (uint32_t i = 0; i < max_dblocks; ++i) {
        if (!test_bitmap_bit(g_data_bitmap, i)) {
            if (!set_bitmap_bit(g_data_bitmap, i, true)) return -1;
            save_bitmaps();
            return static_cast<int>(g_sb.data_start + i);
        }
    }
    return -1;
}

bool free_data_block(uint32_t abs_block_num) {
    if (abs_block_num < g_sb.data_start || abs_block_num >= TOTAL_BLOCKS) return false;
    uint32_t rel_idx = abs_block_num - g_sb.data_start;
    if (!set_bitmap_bit(g_data_bitmap, rel_idx, false)) return false;
    return save_bitmaps();
}