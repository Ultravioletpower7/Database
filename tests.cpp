#include <iostream>
#include <cassert>
#include <cstdio>
#include "Database.hpp"

void run_tests() {
    std::remove("test_data.db");
    Database db("test_data.db");

    assert(db.execute_command("SET foo bar") == "OK");
    assert(db.execute_command("GET foo") == "bar");
    assert(db.execute_command("GET nonesuch") == "(nil)");

    assert(db.execute_command("EXISTS foo") == "1");
    assert(db.execute_command("DEL foo") == "1");
    assert(db.execute_command("EXISTS foo") == "0");

    assert(db.execute_command("INCR counter") == "1");
    assert(db.execute_command("INCR counter") == "2");
    assert(db.execute_command("DECR counter") == "1");

    assert(db.execute_command("HSET user:1 name Alice") == "1");
    assert(db.execute_command("HGET user:1 name") == "Alice");

    assert(db.execute_command("RPUSH mylist item1") == "1");
    assert(db.execute_command("RPUSH mylist item2") == "2");
    assert(db.execute_command("LRANGE mylist 0 1") == "item1 item2");

    assert(db.execute_command("BEGIN") == "OK");
    assert(db.execute_command("SET txkey txval") == "OK");
    assert(db.execute_command("COMMIT") == "OK");
    assert(db.execute_command("GET txkey") == "txval");

    assert(db.execute_command("FLUSHDB") == "OK");
    assert(db.execute_command("GET txkey") == "(nil)");

    std::remove("test_data.db");
    std::cout << "All internal unit tests passed successfully!\n";
}

int main() {
    run_tests();
    return 0;
}