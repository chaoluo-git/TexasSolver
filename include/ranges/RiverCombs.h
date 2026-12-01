//
// Created by Xuefeng Huang on 2020/1/31.
//

#ifndef TEXASSOLVER_RIVERCOMBS_H
#define TEXASSOLVER_RIVERCOMBS_H


#include <cstdint>
#include <include/ranges/PrivateCards.h>

class RiverCombs {
public:
    int rank;
    PrivateCards private_cards;
    int reach_prob_index;
    RiverCombs();
    RiverCombs(vector<int> board,PrivateCards private_cards , int rank, int reach_prob_index);
private:
    vector<int> board;
};

// Compact form of RiverCombs kept in the RiverRangeManager cache and read on the solver hot paths.
struct RiverCombo {
    int rank;
    uint16_t reach_prob_index;
    uint8_t card1;
    uint8_t card2;
};


#endif //TEXASSOLVER_RIVERCOMBS_H
