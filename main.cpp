#include "vfs.h"
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

int main() {
    const std::string default_disk = "virtual_disk.img";
    std::cout << "=== Custom VFS (Journaling + Encryption) ===\n"
              << "Commands:\n"
              << "  format\n"
              << "  mount\n"
              << "  ls\n"
              << "  mkdir <name>\n"
              << "  touch <name> [enc]\n"
              << "  write <name> <text> [key]\n"
              << "  read <name> [key]\n"
              << "  chmod <octal_perm> <name>   (e.g. chmod 0400 secret.txt)\n"
              << "  rm <name>\n"
              << "  stat <name>\n"
              << "  df\n"
              << "  crash <name> <text>\n"
              << "  exit\n\n";

    std::string line;
    while (true) {
        std::cout << "vfs> ";
        if (!std::getline(std::cin, line)) break;
        if (line.empty()) continue;

        std::istringstream iss(line);
        std::vector<std::string> args;
        std::string tok;
        while (iss >> tok) args.push_back(tok);
        if (args.empty()) continue;

        const std::string& cmd = args[0];
        if (cmd == "exit") {
            disk_close();
            break;
        } else if (cmd == "format") {
            vfs_format(default_disk);
        } else if (cmd == "mount") {
            vfs_mount(default_disk);
        } else if (!disk_is_open()) {
            std::cout << "[Info] Please run 'format' or 'mount' first.\n";
        } else if (cmd == "ls") {
            vfs_ls();
        } else if (cmd == "mkdir" && args.size() >= 2) {
            vfs_mkdir(args[1]);
        } else if (cmd == "touch" && args.size() >= 2) {
            bool enc = (args.size() >= 3 && args[2] == "enc");
            vfs_touch(args[1], enc);
        } else if (cmd == "write" && args.size() >= 3) {
            std::string key = (args.size() >= 4) ? args.back() : "secret";
            std::string text;
            size_t end_idx = (args.size() >= 4) ? args.size() - 1 : args.size();
            for (size_t i = 2; i < end_idx; ++i) {
                if (i > 2) text += " ";
                text += args[i];
            }
            vfs_write_file(args[1], text, key);
        } else if (cmd == "read" && args.size() >= 2) {
            std::string key = (args.size() >= 3) ? args[2] : "secret";
            std::string out;
            if (vfs_read_file(args[1], out, key)) {
                std::cout << out << "\n";
            }
        } else if (cmd == "chmod" && args.size() >= 3) {
            uint16_t perm = static_cast<uint16_t>(std::stoi(args[1], nullptr, 8));
            vfs_chmod(args[2], perm);
        } else if (cmd == "rm" && args.size() >= 2) {
            vfs_rm(args[1]);
        } else if (cmd == "stat" && args.size() >= 2) {
            vfs_stat(args[1]);
        } else if (cmd == "df") {
            vfs_df();
        } else if (cmd == "crash" && args.size() >= 3) {
            std::string text;
            for (size_t i = 2; i < args.size(); ++i) {
                if (i > 2) text += " ";
                text += args[i];
            }
            vfs_simulate_crash(args[1], text);
        } else {
            std::cout << "[Error] Unknown command or missing arguments.\n";
        }
    }

    return 0;
}