# Custom Virtual File System (Journaling + Encryption)

A custom Virtual File System (VFS) implemented in C++17 on a 16 MB disk image (`virtual_disk.img`, 4096 blocks of 4 KB each), featuring block allocation bitmaps, inode management, write-ahead/block journaling with crash recovery, XOR encryption, octal permissions, a CLI interface, and an optional Python Tkinter GUI wrapper.

## Project Structure

- `vfs.h` — Constants, disk layout structures (`Superblock`, `Inode`, `DirEntry`, `JournalEntry`), and function declarations.
- `disc.cpp` — Low-level disk image creation, opening, reading, writing, and flushing.
- `allocator.cpp` — Superblock initialization/loading, inode and data block bitmaps, and inode read/write helpers.
- `journal.cpp` — Atomic journal slot logging (`J_PENDING` / `J_COMMITTED`) and crash recovery replay on mount.
- `vfs.cpp` — Core VFS commands (`format`, `mount`, `ls`, `mkdir`, `touch`, `write`, `read`, `chmod`, `rm`, `stat`, `df`, and `crash` simulation).
- `crypto.cpp` — XOR encryption/decryption and owner read/write permission checks.
- `main.cpp` — Interactive CLI loop.
- `gui.py` — Optional Tkinter GUI front-end communicating with `vfs_app.exe`.

## Build Instructions (Developer Command Prompt for VS 2022)

```bat
cl /EHsc /std:c++17 disc.cpp crypto.cpp allocator.cpp journal.cpp vfs.cpp main.cpp /Fe:vfs_app.exe