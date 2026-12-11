#include "vfs.h"
#include <cstring>
#include <iostream>
#include <vector>

Superblock& get_superblock();
bool save_superblock();

namespace {
    // Store metadata in journal blocks and block payload in the block right after journal header
    // or use a safe slot structure that never overflows a 4096-byte buffer.
    struct CompactJournalSlot {
        uint32_t tx_id;
        uint32_t target_block;
        uint8_t  state;
        uint32_t data_block;
    };

    constexpr uint32_t MAX_SLOTS = 32;

    uint32_t get_slot_meta_block(uint32_t slot) {
        Superblock& sb = get_superblock();
        uint32_t slots_per_block = BLOCK_SIZE / sizeof(CompactJournalSlot);
        if (slots_per_block == 0) slots_per_block = 1;
        return sb.journal_start + (slot / slots_per_block);
    }

    size_t get_slot_meta_offset(uint32_t slot) {
        uint32_t slots_per_block = BLOCK_SIZE / sizeof(CompactJournalSlot);
        if (slots_per_block == 0) slots_per_block = 1;
        return (slot % slots_per_block) * sizeof(CompactJournalSlot);
    }

    uint32_t get_slot_data_block(uint32_t slot) {
        Superblock& sb = get_superblock();
        // Reserve first 2 blocks of journal for slot metadata, remaining blocks for slot data payloads
        uint32_t payload_start = sb.journal_start + 2;
        if (payload_start + slot < TOTAL_BLOCKS) {
            return payload_start + slot;
        }
        return sb.journal_start + 1;
    }

    bool read_slot_meta(uint32_t slot, CompactJournalSlot& out_slot) {
        if (slot >= MAX_SLOTS) return false;
        std::vector<uint8_t> buf(BLOCK_SIZE, 0);
        if (!disk_read_block(get_slot_meta_block(slot), buf.data())) return false;
        size_t off = get_slot_meta_offset(slot);
        if (off + sizeof(CompactJournalSlot) > buf.size()) return false;
        std::memcpy(&out_slot, buf.data() + off, sizeof(CompactJournalSlot));
        return true;
    }

    bool write_slot_meta(uint32_t slot, const CompactJournalSlot& in_slot) {
        if (slot >= MAX_SLOTS) return false;
        std::vector<uint8_t> buf(BLOCK_SIZE, 0);
        if (!disk_read_block(get_slot_meta_block(slot), buf.data())) return false;
        size_t off = get_slot_meta_offset(slot);
        if (off + sizeof(CompactJournalSlot) > buf.size()) return false;
        std::memcpy(buf.data() + off, &in_slot, sizeof(CompactJournalSlot));
        return disk_write_block(get_slot_meta_block(slot), buf.data(), true);
    }

    uint32_t find_next_slot() {
        for (uint32_t i = 0; i < MAX_SLOTS; ++i) {
            CompactJournalSlot s{};
            if (read_slot_meta(i, s) && s.state == J_FREE) {
                return i;
            }
        }
        return 0;
    }
}

bool journal_write_block_atomic(uint32_t target_block, const void* new_block_data, bool force_crash_before_commit) {
    if (!new_block_data || target_block >= TOTAL_BLOCKS) return false;

    Superblock& sb = get_superblock();
    uint32_t slot = find_next_slot();
    uint32_t data_blk = get_slot_data_block(slot);

    std::vector<uint8_t> payload(BLOCK_SIZE, 0);
    std::memcpy(payload.data(), new_block_data, BLOCK_SIZE);
    if (!disk_write_block(data_blk, payload.data(), true)) {
        return false;
    }

    CompactJournalSlot meta{};
    meta.tx_id = sb.next_tx_id++;
    meta.target_block = target_block;
    meta.state = J_PENDING;
    meta.data_block = data_blk;

    save_superblock();
    if (!write_slot_meta(slot, meta)) {
        return false;
    }

    if (force_crash_before_commit) {
        std::cout << "\n[CRASH SIMULATED] Process terminated mid-transaction (TX #"
                  << meta.tx_id << ", target block " << target_block << ") while state=PENDING!\n";
        std::exit(1);
    }

    if (!disk_write_block(target_block, payload.data(), true)) {
        return false;
    }

    meta.state = J_COMMITTED;
    return write_slot_meta(slot, meta);
}

void journal_recover_on_mount() {
    uint32_t recovered = 0;
    std::vector<uint8_t> payload(BLOCK_SIZE, 0);

    for (uint32_t i = 0; i < MAX_SLOTS; ++i) {
        CompactJournalSlot meta{};
        if (!read_slot_meta(i, meta)) continue;

        if (meta.state == J_PENDING) {
            if (meta.data_block < TOTAL_BLOCKS && meta.target_block < TOTAL_BLOCKS &&
                disk_read_block(meta.data_block, payload.data()) &&
                disk_write_block(meta.target_block, payload.data(), true)) {
                meta.state = J_COMMITTED;
                write_slot_meta(i, meta);
                recovered++;
                std::cout << "[Journal Recovery] Replayed PENDING TX #" << meta.tx_id
                          << " on block " << meta.target_block << "\n";
            }
        }
    }
    if (recovered > 0) {
        std::cout << "[Journal Recovery] Completed. Recovered " << recovered << " transaction(s).\n";
    }
}