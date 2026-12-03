#ifndef DATABASE_HPP
#define DATABASE_HPP

#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <chrono>

enum class DataType {
    STRING,
    HASH,
    LIST
};

struct Entry {
    std::string key;
    DataType type;
    std::string str_value;
    
    std::vector<std::pair<std::string, std::string>> hash_fields;
    std::vector<std::string> list_elements;
    int64_t expire_at = 0;
};

struct HashNode {
    Entry entry;
    bool occupied = false;
    bool deleted = false;
};

class Database {
private:
    size_t capacity;
    size_t size;
    std::vector<HashNode> table;

    std::string db_filename;
    std::ofstream log_file;

    bool in_transaction = false;
    std::vector<std::string> tx_buffer;

    size_t hash_func(const std::string& key) const;
    void rehash();
    HashNode* find_node(const std::string& key);
    const HashNode* find_node(const std::string& key) const;
    
    int64_t current_timestamp() const;
    void append_log(const std::string& command_line);

public:
    Database(const std::string& filename = "data.db", size_t initial_capacity = 1024);
    ~Database();

    std::string set(const std::string& key, const std::string& value);
    std::string get(const std::string& key);
    std::string del(const std::string& key);
    std::string exists(const std::string& key);

    std::string mset(const std::vector<std::string>& args);
    std::string mget(const std::vector<std::string>& args);

    std::string expire(const std::string& key, int64_t seconds);
    std::string ttl(const std::string& key);

    std::string range(const std::string& start, const std::string& end);

    std::string begin();
    std::string commit();
    std::string abort();

    std::string hset(const std::string& hash_name, const std::string& field, const std::string& value);
    std::string hget(const std::string& hash_name, const std::string& field);
    std::string hgetall(const std::string& hash_name);

    std::string lpush(const std::string& key, const std::string& value);
    std::string rpush(const std::string& key, const std::string& value);

    std::string lrange(const std::string& key, int start, int stop);

    std::string incr(const std::string& key);
    std::string decr(const std::string& key);

    std::string flushdb();

    void load_from_disk();
    std::string execute_command(const std::string& line);
};

#endif 