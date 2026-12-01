//
// Created by bytedance on 20.4.21.
//

#ifndef BINDSOLVER_UTILS_H
#define BINDSOLVER_UTILS_H
#include <include/ranges/PrivateCards.h>
#include <include/compairer/Compairer.h>
#include <include/Deck.h>
#include <include/ranges/RiverRangeManager.h>
#include <include/ranges/PrivateCardsManager.h>
#include <include/trainable/CfrPlusTrainable.h>
#include <include/trainable/DiscountedCfrTrainable.h>
#include <include/nodes/ChanceNode.h>
#include <include/nodes/TerminalNode.h>
#include <include/nodes/ShowdownNode.h>
#include <utility>

// Swaps that exchange_color() performs on a value vector of `range` when suits rank1 and rank2
// are exchanged. They depend only on the hole cards, so callers on hot paths compute them once
// and replay them with apply_color_swaps(); the result is identical to exchange_color().
inline vector<pair<int,int>> exchange_color_swaps(const vector<PrivateCards>& range,int rank1,int rank2){
    vector<pair<int,int>> swaps;
    vector<int> self_ind = vector<int>(range.size());
    vector<int> privateint2ind(52 * 52 * 2,0);
    for(std::size_t i = 0;i < range.size();i ++){
        const PrivateCards& pc = range[i];
        int card1 = pc.card1;
        int card2 = pc.card2;
        if(card1 > card2){
            int tmp = card1;
            card1 = card2;
            card2 = tmp;
        }
        self_ind[i] = card1 * 52 + card2;

        if(card1 % 4 == rank1) card1 = card1 - rank1 + rank2;
        else if(card1 % 4 == rank2) card1 = card1 - rank2 + rank1;

        if(card2 % 4 == rank1) card2 = card2 - rank1 + rank2;
        else if(card2 % 4 == rank2) card2 = card2 - rank2 + rank1;

        if(card1 > card2){
            int tmp = card1;
            card1 = card2;
            card2 = tmp;
        }
        privateint2ind[card1 * 52 + card2] = i;
    }

    for(std::size_t i = 0;i < range.size();i ++) {
        if(self_ind[i] == -1) continue;
        std::size_t ind = privateint2ind[self_ind[i]];
        if(ind != i){
            self_ind[ind] = -1;
            swaps.emplace_back(i,ind);
        }
    }
    return swaps;
}

template <typename T>
void apply_color_swaps(vector<T>& value,const vector<pair<int,int>>& swaps){
    if(value.empty())return;
    for(const pair<int,int>& one_swap:swaps){
        std::swap(value[one_swap.first],value[one_swap.second]);
    }
}

// Index form of exchange_color(): exchanged[i] == value[permutation[i]].
inline vector<int> exchange_color_permutation(const vector<PrivateCards>& range,int rank1,int rank2){
    vector<int> permutation(range.size());
    for(std::size_t i = 0;i < permutation.size();i ++) permutation[i] = i;
    apply_color_swaps(permutation,exchange_color_swaps(range,rank1,rank2));
    return permutation;
}

template <typename T>
void exchange_color(vector<T>& value,const vector<PrivateCards>& range,int rank1,int rank2){
#ifdef DEBUG
    if(value.size() != range.size()) throw runtime_error("size problem");
    if(rank1 >= rank2) throw runtime_error("rank value problem");
#endif
    if(value.empty())return;
    apply_color_swaps(value,exchange_color_swaps(range,rank1,rank2));
}

#endif //BINDSOLVER_UTILS_H
