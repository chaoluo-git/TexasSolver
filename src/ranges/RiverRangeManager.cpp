//
// Created by Xuefeng Huang on 2020/1/31.
//

#include "include/ranges/RiverRangeManager.h"

#include <atomic>
#include <utility>

// Open-addressing table with lock-free reads. Slots are only filled (never changed or removed)
// while holding insert_lock: the combos pointer is stored first and the board key is published
// last with release semantics, so a reader that sees the key also sees the complete entry.
struct RiverRangeManager::Cache {
    // A flop solve queries at most 1 + 49 + 1176 boards per player; the table keeps the load
    // factor below 0.3 so probes stay short. Further boards go to the locked overflow map.
    static const int kSlotBits = 12;
    static const size_t kSlots = size_t(1) << kSlotBits;

    struct Slot {
        std::atomic<uint64_t> board{0};
        std::atomic<const vector<RiverCombo>*> combos{nullptr};
    };

    Slot slots[2][kSlots];
    std::mutex insert_lock;
    vector<unique_ptr<vector<RiverCombo>>> storage;
    unordered_map<uint64_t, vector<RiverCombo>> overflow[2];

    static size_t slotOf(uint64_t board) {
        return size_t((board * 0x9E3779B97F4A7C15ULL) >> (64 - kSlotBits));
    }

    const vector<RiverCombo>* find(int player, uint64_t board) const {
        size_t slot = slotOf(board);
        for (size_t probe = 0; probe < kSlots; probe++, slot = (slot + 1) & (kSlots - 1)) {
            uint64_t key = slots[player][slot].board.load(std::memory_order_acquire);
            if (key == board) return slots[player][slot].combos.load(std::memory_order_relaxed);
            if (key == 0) return nullptr;
        }
        return nullptr;
    }

    // Caller holds insert_lock. Returns the cached entry, which may come from another thread.
    const vector<RiverCombo>& insert(int player, uint64_t board, vector<RiverCombo>&& combos) {
        size_t slot = slotOf(board);
        for (size_t probe = 0; probe < kSlots; probe++, slot = (slot + 1) & (kSlots - 1)) {
            Slot& one_slot = slots[player][slot];
            uint64_t key = one_slot.board.load(std::memory_order_relaxed);
            if (key == board) return *one_slot.combos.load(std::memory_order_relaxed);
            if (key == 0) {
                storage.emplace_back(new vector<RiverCombo>(std::move(combos)));
                one_slot.combos.store(storage.back().get(), std::memory_order_relaxed);
                one_slot.board.store(board, std::memory_order_release);
                return *storage.back();
            }
        }
        // unordered_map references stay valid on rehash and entries are never erased.
        return overflow[player].emplace(board, std::move(combos)).first->second;
    }
};

RiverRangeManager::RiverRangeManager() = default;

RiverRangeManager::RiverRangeManager(shared_ptr<Compairer> handEvaluator) {
    this->handEvaluator = std::move(handEvaluator);
    this->cache = std::make_shared<Cache>();
}

const vector<RiverCombo> &
RiverRangeManager::getRiverCombos(int player, const vector<PrivateCards> &riverCombos, const vector<int> &board) {
    uint64_t board_long = Card::boardInts2long(board);
    return this->getRiverCombos(player,riverCombos,board_long);
}

const vector<RiverCombo> &
RiverRangeManager::getRiverCombos(int player, const vector<PrivateCards> &preflopCombos, uint64_t board_long) {
    if (player != 0 && player != 1)
        throw runtime_error(tfm::format("player %s not found",player));

    const vector<RiverCombo>* cached = this->cache->find(player, board_long);
    if (cached != nullptr) return *cached;
    {
        std::lock_guard<std::mutex> guard(this->cache->insert_lock);
        auto it = this->cache->overflow[player].find(board_long);
        if (it != this->cache->overflow[player].end()) return it->second;
    }

    vector<RiverCombo> combos = this->evaluate(preflopCombos, board_long);
    std::lock_guard<std::mutex> guard(this->cache->insert_lock);
    return this->cache->insert(player, board_long, std::move(combos));
}

vector<RiverCombo> RiverRangeManager::evaluate(const vector<PrivateCards> &preflopCombos, uint64_t board_long) {
    // RiverCombo stores the hand index in 16 bits.
    if (preflopCombos.size() > 65536)
        throw runtime_error(tfm::format("range too large: %s hands",preflopCombos.size()));
    int count = 0;

    for (auto one_hand : preflopCombos) {
        if (!Card::boardsHasIntercept(
                one_hand.toBoardLong(), board_long
        ))
            count++;
    }

    int index = 0;
    vector<RiverCombs> riverCombos = vector<RiverCombs>(count);
    vector<int> board = Card::long2board(board_long);

    for (std::size_t hand = 0; hand < preflopCombos.size(); hand++)
    {
        PrivateCards preflopCombo = preflopCombos[hand];


        if (Card::boardsHasIntercept(
                preflopCombo.toBoardLong(), board_long
        )){
            continue;
        }

        int rank = this->handEvaluator->get_rank(preflopCombo.toBoardLong(),board_long);
        RiverCombs riverCombo = RiverCombs(board,preflopCombo,rank, hand);
        riverCombos[index++] = riverCombo;
    }

    // Sort the original RiverCombs objects so that hands of equal rank keep exactly the order
    // they always had (the summation order in the showdown evaluation depends on it).
    std::sort(riverCombos.begin(),riverCombos.end(),[ ]( const RiverCombs& lhs, const RiverCombs& rhs )
    {
        return lhs.rank > rhs.rank;
    });

    vector<RiverCombo> combos(riverCombos.size());
    for (std::size_t i = 0; i < riverCombos.size(); i++) {
        combos[i].rank = riverCombos[i].rank;
        combos[i].reach_prob_index = uint16_t(riverCombos[i].reach_prob_index);
        combos[i].card1 = uint8_t(riverCombos[i].private_cards.card1);
        combos[i].card2 = uint8_t(riverCombos[i].private_cards.card2);
    }
    return combos;
}
