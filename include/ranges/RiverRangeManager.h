//
// Created by Xuefeng Huang on 2020/1/31.
//

#ifndef TEXASSOLVER_RIVERRANGEMANAGER_H
#define TEXASSOLVER_RIVERRANGEMANAGER_H

#include "RiverCombs.h"
#include <unordered_map>
#include <include/compairer/Compairer.h>
#include <include/compairer/Dic5Compairer.h>
#include <mutex>
#include <memory>

// Caches, per player and board, the player's hands that do not touch the board, sorted by
// decreasing hand rank value (weakest hand first). Safe for concurrent use: lookups of cached
// boards are lock-free, a board is evaluated outside the lock and the first insert wins.
class RiverRangeManager {
public:
    RiverRangeManager();
    RiverRangeManager(shared_ptr<Compairer> handEvaluator);
    const vector<RiverCombo>& getRiverCombos(int player, const vector<PrivateCards>& riverCombos, const vector<int>& board);
    const vector<RiverCombo>& getRiverCombos(int player, const vector<PrivateCards>& riverCombos, uint64_t board_long);
private:
    struct Cache;
    vector<RiverCombo> evaluate(const vector<PrivateCards>& preflopCombos, uint64_t board_long);
    shared_ptr<Compairer> handEvaluator;
    shared_ptr<Cache> cache;
};


#endif //TEXASSOLVER_RIVERRANGEMANAGER_H
