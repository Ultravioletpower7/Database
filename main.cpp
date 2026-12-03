#include <iostream>
#include <string>
#include "Database.hpp"

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    Database db("data.db");
    std::string line;

    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::string response = db.execute_command(line);
        if (response == "EXIT") {
            break;
        }
        if (!response.empty()) {
            std::cout << response << "\n";
        }
    }

    return 0;
}