#include <iostream>
#include <cassert>

#include "mini-lsm/mini_lsm.hpp"

#define ASSERT_TRUE(expr) (assert(expr))

void put() {
    auto db = casual::mini_lsm::open(".", casual::lsm_storage_options{
        .block_size = 4096,
        .target_sst_size = 2 << 20,
        .num_memtable_limit = 2,
        .compaction_options = casual::lsm_compaction_options{
            .strategy = casual::lsm_compaction_strategy::NONE, 
            .data = std::any()
        },
        .enable_wal = false,
    });
    if (db == nullptr) {
        return;
    }

    {
        auto res = db->put("google", "google.com");
        ASSERT_TRUE(res);
        res = db->put("baidu", "baidu.com");
        ASSERT_TRUE(res);
        res = db->put("bing", "bing.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
    }

    {
        auto res = db->put("github", "github.com");
        ASSERT_TRUE(res);
        res = db->put("duckduckgo", "duckduckgo.com");
        ASSERT_TRUE(res);
    }

    {
        auto res = db->get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = db->get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
        res = db->force_full_compaction();
        ASSERT_TRUE(res);
    }

    {
        auto res = db->get("duckduckgo");
        ASSERT_TRUE(res.has_value() && res.value().payload == "duckduckgo.com");
        res = db->get("bing");
        ASSERT_TRUE(res.has_value() && res.value().payload == "bing.com");
    }

    {
        auto res = db->force_flush();
        ASSERT_TRUE(res);
    }
    db->close();
}

void get() {
    auto db = casual::mini_lsm::open(".", casual::lsm_storage_options{
        .block_size = 4096,
        .target_sst_size = 2 << 20,
        .num_memtable_limit = 2,
        .compaction_options = casual::lsm_compaction_options{
            .strategy = casual::lsm_compaction_strategy::NONE, 
            .data = std::any()
        },
        .enable_wal = false,
    });
    if (db == nullptr) {
        return;
    }
    for (auto iter = db->cbegin(); iter.is_valid(); ++iter) {
        std::cout << (*iter).first << ":" << (*iter).second.payload << std::endl;
    }
    db->close();
}

int main() {
    put();
    get();
    std::cout << "exec success!" << std::endl;
    return 0;
}