#include "Database.hpp"
#include <iostream>
#include <algorithm>
#include <cmath>

Database::Database(const std::string& filename, size_t initial_capacity)
    : capacity(initial_capacity), size(0), db_filename(filename) {
    table.resize(capacity);
    load_from_disk();
    log_file.open(db_filename, std::ios::out | std::ios::app);
}

Database::~Database() {
    if (log_file.is_open()) {
        log_file.close();
    }
}

int64_t Database::current_timestamp() const {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
}

size_t Database::hash_func(const std::string& key) const {
    size_t hash = 14695981039346656037ULL;
    for (char c : key) {
        hash ^= static_cast<size_t>(c);
        hash *= 1099511628211ULL;
    }
    return hash;
}

void Database::rehash() {
    size_t old_capacity = capacity;
    capacity *= 2;
    std::vector<HashNode> old_table = std::move(table);
    
    table.clear();
    table.resize(capacity);
    size = 0;

    for (const auto& node : old_table) {
        if (node.occupied && !node.deleted) {
            if (node.entry.expire_at > 0 && node.entry.expire_at <= current_timestamp()) {
                continue;
            }
            size_t idx = hash_func(node.entry.key) % capacity;
            while (table[idx].occupied) {
                idx = (idx + 1) % capacity;
            }
            table[idx] = node;
            table[idx].deleted = false;
            size++;
        }
    }
}

HashNode* Database::find_node(const std::string& key) {
    if (capacity == 0) return nullptr;
    size_t idx = hash_func(key) % capacity;
    size_t original_idx = idx;

    while (table[idx].occupied || table[idx].deleted) {
        if (table[idx].occupied && !table[idx].deleted && table[idx].entry.key == key) {
            if (table[idx].entry.expire_at > 0 && table[idx].entry.expire_at <= current_timestamp()) {
                table[idx].occupied = false;
                table[idx].deleted = true;
                size--;
                return nullptr;
            }
            return &table[idx];
        }
        idx = (idx + 1) % capacity;
        if (idx == original_idx) break;
    }
    return nullptr;
}

const HashNode* Database::find_node(const std::string& key) const {
    if (capacity == 0) return nullptr;
    size_t idx = hash_func(key) % capacity;
    size_t original_idx = idx;

    while (table[idx].occupied || table[idx].deleted) {
        if (table[idx].occupied && !table[idx].deleted && table[idx].entry.key == key) {
            if (table[idx].entry.expire_at > 0 && table[idx].entry.expire_at <= current_timestamp()) {
                return nullptr;
            }
            return &table[idx];
        }
        idx = (idx + 1) % capacity;
        if (idx == original_idx) break;
    }
    return nullptr;
}

void Database::append_log(const std::string& command_line) {
    if (in_transaction) {
        tx_buffer.push_back(command_line);
    } else {
        if (log_file.is_open()) {
            log_file << command_line << "\n";
            log_file.flush();
        }
    }
}

void Database::load_from_disk() {
    std::ifstream infile(db_filename);
    if (!infile.is_open()) return;

    std::string line;
    while (std::getline(infile, line)) {
        if (line.empty()) continue;
        bool old_tx = in_transaction;
        in_transaction = false;
        execute_command(line);
        in_transaction = old_tx;
    }
    infile.close();
}

std::string Database::set(const std::string& key, const std::string& value) {
    if ((size + 1) * 10 >= capacity * 7) {
        rehash();
    }

    size_t idx = hash_func(key) % capacity;
    size_t original_idx = idx;
    int first_deleted = -1;

    while (table[idx].occupied || table[idx].deleted) {
        if (table[idx].deleted && first_deleted == -1) {
            first_deleted = static_cast<int>(idx);
        }
        if (table[idx].occupied && !table[idx].deleted && table[idx].entry.key == key) {
            table[idx].entry.type = DataType::STRING;
            table[idx].entry.str_value = value;
            table[idx].entry.hash_fields.clear();
            table[idx].entry.list_elements.clear();
            table[idx].entry.expire_at = 0; // Overwriting resets TTL
            append_log("SET " + key + " " + value);
            return "OK";
        }
        idx = (idx + 1) % capacity;
        if (idx == original_idx) break;
    }

    size_t insert_idx = (first_deleted != -1) ? static_cast<size_t>(first_deleted) : idx;
    if (!table[insert_idx].occupied) {
        size++;
    }

    table[insert_idx].occupied = true;
    table[insert_idx].deleted = false;
    table[insert_idx].entry = Entry{key, DataType::STRING, value, {}, {}, 0};

    append_log("SET " + key + " " + value);
    return "OK";
}

std::string Database::get(const std::string& key) {
    HashNode* node = find_node(key);
    if (!node || node->entry.type != DataType::STRING) {
        return "(nil)";
    }
    return node->entry.str_value;
}

std::string Database::del(const std::string& key) {
    HashNode* node = find_node(key);
    if (!node) {
        return "0";
    }
    node->occupied = false;
    node->deleted = true;
    size--;
    append_log("DEL " + key);
    return "1";
}

std::string Database::exists(const std::string& key) {
    HashNode* node = find_node(key);
    return node ? "1" : "0";
}

std::string Database::mset(const std::vector<std::string>& args) {
    if (args.size() % 2 != 0 || args.empty()) {
        return "(error) ERR wrong number of arguments for MSET";
    }
    for (size_t i = 0; i < args.size(); i += 2) {
        set(args[i], args[i+1]);
    }
    return "OK";
}

std::string Database::mget(const std::vector<std::string>& args) {
    if (args.empty()) return "";
    std::string result = "";
    for (size_t i = 0; i < args.size(); ++i) {
        std::string val = get(args[i]);
        result += val;
        if (i + 1 < args.size()) result += " ";
    }
    return result;
}

std::string Database::expire(const std::string& key, int64_t seconds) {
    HashNode* node = find_node(key);
    if (!node) {
        return "0";
    }
    node->entry.expire_at = current_timestamp() + seconds;
    append_log("EXPIRE " + key + " " + std::to_string(seconds));
    return "1";
}

std::string Database::ttl(const std::string& key) {
    HashNode* node = find_node(key);
    if (!node) {
        return "-2"; // Key does not exist
    }
    if (node->entry.expire_at == 0) {
        return "-1"; // Key has no expire
    }
    int64_t remaining = node->entry.expire_at - current_timestamp();
    return (remaining > 0) ? std::to_string(remaining) : "-2";
}

std::string Database::range(const std::string& start, const std::string& end) {
    std::vector<std::string> keys;
    for (const auto& node : table) {
        if (node.occupied && !node.deleted) {
            if (node.entry.expire_at == 0 || node.entry.expire_at > current_timestamp()) {
                if (node.entry.key >= start && node.entry.key <= end) {
                    keys.push_back(node.entry.key);
                }
            }
        }
    }
    std::sort(keys.begin(), keys.end());
    std::string out = "";
    for (size_t i = 0; i < keys.size(); ++i) {
        out += keys[i];
        if (i + 1 < keys.size()) out += " ";
    }
    return out;
}

std::string Database::begin() {
    if (in_transaction) {
        return "(error) ERR Transaction already started";
    }
    in_transaction = true;
    tx_buffer.clear();
    return "OK";
}

std::string Database::commit() {
    if (!in_transaction) {
        return "(error) ERR No active transaction";
    }
    // Write buffered logs to disk
    if (log_file.is_open()) {
        for (const auto& cmd : tx_buffer) {
            log_file << cmd << "\n";
        }
        log_file.flush();
    }
    in_transaction = false;
    tx_buffer.clear();
    return "OK";
}

std::string Database::abort() {
    if (!in_transaction) {
        return "(error) ERR No active transaction";
    }

    table.clear();
    table.resize(capacity);
    size = 0;
    if (log_file.is_open()) {
        log_file.close();
    }
    load_from_disk();
    log_file.open(db_filename, std::ios::out | std::ios::app);

    in_transaction = false;
    tx_buffer.clear();
    return "OK";
}

std::string Database::hset(const std::string& hash_name, const std::string& field, const std::string& value) {
    if ((size + 1) * 10 >= capacity * 7) {
        rehash();
    }
    HashNode* node = find_node(hash_name);
    if (!node) {
        size_t idx = hash_func(hash_name) % capacity;
        size_t original_idx = idx;
        int first_deleted = -1;

        while (table[idx].occupied || table[idx].deleted) {
            if (table[idx].deleted && first_deleted == -1) first_deleted = static_cast<int>(idx);
            idx = (idx + 1) % capacity;
            if (idx == original_idx) break;
        }
        size_t insert_idx = (first_deleted != -1) ? static_cast<size_t>(first_deleted) : idx;
        if (!table[insert_idx].occupied) size++;

        table[insert_idx].occupied = true;
        table[insert_idx].deleted = false;
        table[insert_idx].entry = Entry{hash_name, DataType::HASH, "", {{field, value}}, {}, 0};
        append_log("HSET " + hash_name + " " + field + " " + value);
        return "1";
    }

    if (node->entry.type != DataType::HASH) {
        return "(error) ERR Operation against a key holding the wrong kind of value";
    }

    for (auto& f : node->entry.hash_fields) {
        if (f.first == field) {
            f.second = value;
            append_log("HSET " + hash_name + " " + field + " " + value);
            return "0";
        }
    }
    node->entry.hash_fields.push_back({field, value});
    append_log("HSET " + hash_name + " " + field + " " + value);
    return "1";
}

std::string Database::hget(const std::string& hash_name, const std::string& field) {
    HashNode* node = find_node(hash_name);
    if (!node || node->entry.type != DataType::HASH) {
        return "(nil)";
    }
    for (const auto& f : node->entry.hash_fields) {
        if (f.first == field) {
            return f.second;
        }
    }
    return "(nil)";
}

std::string Database::hgetall(const std::string& hash_name) {
    HashNode* node = find_node(hash_name);
    if (!node || node->entry.type != DataType::HASH) {
        return "";
    }
    std::string out = "";
    for (size_t i = 0; i < node->entry.hash_fields.size(); ++i) {
        out += node->entry.hash_fields[i].first + " " + node->entry.hash_fields[i].second;
        if (i + 1 < node->entry.hash_fields.size()) out += " ";
    }
    return out;
}

std::string Database::lpush(const std::string& key, const std::string& value) {
    if ((size + 1) * 10 >= capacity * 7) {
        rehash();
    }
    HashNode* node = find_node(key);
    if (!node) {
        set(key, ""); // placeholder or init
        node = find_node(key);
    }
    if (node->entry.type != DataType::LIST && node->entry.type != DataType::STRING) {
        return "(error) ERR wrong kind of value";
    }
    node->entry.type = DataType::LIST;
    node->entry.list_elements.insert(node->entry.list_elements.begin(), value);
    append_log("LPUSH " + key + " " + value);
    return std::to_string(node->entry.list_elements.size());
}

std::string Database::rpush(const std::string& key, const std::string& value) {
    if ((size + 1) * 10 >= capacity * 7) {
        rehash();
    }
    HashNode* node = find_node(key);
    if (!node) {
        set(key, "");
        node = find_node(key);
    }
    if (node->entry.type != DataType::LIST && node->entry.type != DataType::STRING) {
        return "(error) ERR wrong kind of value";
    }
    node->entry.type = DataType::LIST;
    node->entry.list_elements.push_back(value);
    append_log("RPUSH " + key + " " + value);
    return std::to_string(node->entry.list_elements.size());
}

std::string Database::lrange(const std::string& key, int start, int stop) {
    HashNode* node = find_node(key);
    if (!node || node->entry.type != DataType::LIST) {
        return "";
    }
    int len = static_cast<int>(node->entry.list_elements.size());
    if (start < 0) start = std::max(0, len + start);
    if (stop < 0) stop = std::max(0, len + stop);
    if (start >= len || start > stop) return "";

    stop = std::min(stop, len - 1);
    std::string out = "";
    for (int i = start; i <= stop; ++i) {
        out += node->entry.list_elements[i];
        if (i < stop) out += " ";
    }
    return out;
}

std::string Database::incr(const std::string& key) {
    HashNode* node = find_node(key);
    int64_t val = 0;
    if (node && node->entry.type == DataType::STRING) {
        try {
            val = std::stoll(node->entry.str_value);
        } catch (...) {
            return "(error) ERR value is not an integer or out of range";
        }
    }
    val++;
    set(key, std::to_string(val));
    return std::to_string(val);
}

std::string Database::decr(const std::string& key) {
    HashNode* node = find_node(key);
    int64_t val = 0;
    if (node && node->entry.type == DataType::STRING) {
        try {
            val = std::stoll(node->entry.str_value);
        } catch (...) {
            return "(error) ERR value is not an integer or out of range";
        }
    }
    val--;
    set(key, std::to_string(val));
    return std::to_string(val);
}

std::string Database::flushdb() {
    table.clear();
    table.resize(capacity);
    size = 0;
    if (log_file.is_open()) {
        log_file.close();
    }
    // Truncate file
    std::ofstream ofs(db_filename, std::ofstream::trunc);
    ofs.close();
    log_file.open(db_filename, std::ios::out | std::ios::app);
    return "OK";
}

std::string Database::execute_command(const std::string& line) {
    std::stringstream ss(line);
    std::string cmd;
    ss >> cmd;
    if (cmd.empty()) return "";

    // Convert command to uppercase
    for (auto& c : cmd) c = static_cast<char>(std::toupper(c));

    if (cmd == "SET") {
        std::string k, v;
        if (ss >> k && ss >> v) {
            return set(k, v);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "GET") {
        std::string k;
        if (ss >> k) {
            return get(k);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "DEL") {
        std::string k;
        if (ss >> k) {
            return del(k);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "EXISTS") {
        std::string k;
        if (ss >> k) {
            return exists(k);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "MSET") {
        std::vector<std::string> args;
        std::string arg;
        while (ss >> arg) args.push_back(arg);
        return mset(args);
    } else if (cmd == "MGET") {
        std::vector<std::string> args;
        std::string arg;
        while (ss >> arg) args.push_back(arg);
        return mget(args);
    } else if (cmd == "EXPIRE") {
        std::string k;
        int64_t s;
        if (ss >> k && ss >> s) {
            return expire(k, s);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "TTL") {
        std::string k;
        if (ss >> k) {
            return ttl(k);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "RANGE") {
        std::string start, end;
        if (ss >> start && ss >> end) {
            return range(start, end);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "BEGIN") {
        return begin();
    } else if (cmd == "COMMIT") {
        return commit();
    } else if (cmd == "ABORT") {
        return abort();
    } else if (cmd == "HSET") {
        std::string h, f, v;
        if (ss >> h && ss >> f && ss >> v) {
            return hset(h, f, v);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "HGET") {
        std::string h, f;
        if (ss >> h && ss >> f) {
            return hget(h, f);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "HGETALL") {
        std::string h;
        if (ss >> h) {
            return hgetall(h);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "LPUSH") {
        std::string k, v;
        if (ss >> k && ss >> v) {
            return lpush(k, v);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "RPUSH") {
        std::string k, v;
        if (ss >> k && ss >> v) {
            return rpush(k, v);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "LRANGE") {
        std::string k;
        int start, stop;
        if (ss >> k && ss >> start && ss >> stop) {
            return lrange(k, start, stop);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "INCR") {
        std::string k;
        if (ss >> k) {
            return incr(k);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "DECR") {
        std::string k;
        if (ss >> k) {
            return decr(k);
        }
        return "(error) ERR syntax error";
    } else if (cmd == "FLUSHDB") {
        return flushdb();
    } else if (cmd == "EXIT") {
        return "EXIT";
    }

    return "(error) unknown command '" + cmd + "'";
}