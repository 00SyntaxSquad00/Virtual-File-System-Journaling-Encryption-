#ifndef VFS_H
#define VFS_H

#include <cstdint>
#include <ctime>
#include <string>

#pragma pack(push, 1)

constexpr uint32_t VFS_MAGIC       = 0x56465331; // "VFS1"
constexpr uint32_t BLOCK_SIZE      = 4096;       // 4 KB
constexpr uint32_t TOTAL_BLOCKS    = 4096;       // 16 MB
constexpr uint32_t MAX_INODES      = 128;
constexpr uint32_t DIRECT_BLOCKS   = 12;
constexpr uint32_t MAX_NAME_LEN    = 56;
constexpr uint32_t JOURNAL_ENTRIES = 64;

enum EntryType : uint8_t {
    TYPE_FREE = 0,
    TYPE_FILE = 1,
    TYPE_DIR  = 2
};

enum JournalState : uint8_t {
    J_FREE      = 0,
    J_PENDING   = 1,
    J_COMMITTED = 2
};

struct Superblock {
    uint32_t magic;
    uint32_t block_size;
    uint32_t total_blocks;
    uint32_t inode_count;
    uint32_t inode_bitmap_block;
    uint32_t data_bitmap_block;
    uint32_t inode_table_start;
    uint32_t inode_table_blocks;
    uint32_t journal_start;
    uint32_t journal_blocks;
    uint32_t data_start;
    uint32_t next_tx_id;
};

struct Inode {
    uint8_t  type;
    uint16_t permissions; // e.g., 0644, 0600, 0400
    uint8_t  is_encrypted;
    uint32_t size;
    std::time_t created_at;
    std::time_t modified_at;
    int32_t  direct_blocks[DIRECT_BLOCKS];
};

struct DirEntry {
    uint8_t  is_valid;
    int32_t  inode_num;
    char     name[MAX_NAME_LEN];
};

struct JournalEntry {
    uint32_t tx_id;
    uint32_t target_block;
    uint8_t  state;
    uint8_t  data[BLOCK_SIZE];
};

#pragma pack(pop)

// Disk layer functions
bool disk_create_and_open(const std::string& path);
bool disk_open_existing(const std::string& path);
void disk_close();
bool disk_is_open();
bool disk_read_block(uint32_t block_num, void* buffer);
bool disk_write_block(uint32_t block_num, const void* buffer, bool sync_now = true);

// Crypto & permissions functions
std::string encrypt_decrypt_xor(const std::string& input, const std::string& key);
bool can_read_perm(uint16_t perm);
bool can_write_perm(uint16_t perm);

// Journal & VFS operations
bool vfs_format(const std::string& disk_path);
bool vfs_mount(const std::string& disk_path);
bool vfs_mkdir(const std::string& name);
bool vfs_touch(const std::string& name, bool encrypted = false);
bool vfs_write_file(const std::string& name, const std::string& content, const std::string& key = "");
bool vfs_read_file(const std::string& name, std::string& out_content, const std::string& key = "");
bool vfs_rm(const std::string& name);
bool vfs_chmod(const std::string& name, uint16_t perm);
void vfs_ls();
void vfs_stat(const std::string& name);
void vfs_df();
void vfs_simulate_crash(const std::string& name, const std::string& content);

#endif // VFS_H