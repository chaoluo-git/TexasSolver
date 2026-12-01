//
// Created by Xuefeng Huang on 2020/2/1.
//

#include "include/solver/BestResponse.h"
#include "include/tools/VectorPool.h"
#include <QtCore>
#include <QObject>
#include <QTranslator>
//#define DEBUG;

BestResponse::BestResponse(vector<vector<PrivateCards>> &private_combos, int player_number,
                           PrivateCardsManager &pcm, RiverRangeManager &rrm, Deck &deck, bool debug,int color_iso_offset[][4],GameTreeNode::GameRound split_round,int nthreads, int use_halffloats)
                           :rrm(rrm),pcm(pcm),private_combos(private_combos),deck(deck){
    this->player_number = player_number;
    this->debug = debug;

#ifdef DEBUG
    if(private_combos.size() != player_number)
        throw runtime_error(
                tfm::format("river combo length NE player nunber: %s -- %s",private_combos.size(),player_number)
        );
#endif
    player_hands = vector<int>(player_number);
    for(int i = 0;i < player_number;i ++) {
        player_hands[i] = private_combos[i].size();
    }
    this->nthreads = nthreads;
    this->use_halffloats = use_halffloats;
    for(int i = 0;i < 52 * 52 * 2;i ++){
        for(int j = 0;j < 4;j ++){
            this->color_iso_offset[i][j] = color_iso_offset[i][j];
        }
    }
    this->split_round = split_round;
    for(int player = 0;player < player_number;player ++) {
        const vector<PrivateCards>& player_range = this->pcm.getPreflopCards(player);
        this->hand_board_longs[player] = vector<uint64_t>(player_range.size());
        this->same_hand_index[player] = vector<int>(player_range.size());
        for(std::size_t i = 0;i < player_range.size();i ++) {
            this->hand_board_longs[player][i] = Card::boardInts2long(player_range[i].get_hands());
            this->same_hand_index[player][i] = this->pcm.indPlayer2Player(player,1 - player,i);
        }
        for(int suit1 = 0;suit1 < 4;suit1 ++) {
            for(int suit2 = 0;suit2 < 4;suit2 ++) {
                if(suit1 == suit2) continue;
                this->color_permutations[player][suit1][suit2] =
                        exchange_color_permutation(this->private_combos[player],suit1,suit2);
            }
        }
    }
    omp_set_num_threads(this->nthreads);
}

float BestResponse::printExploitability(shared_ptr<GameTreeNode> root, int iterationCount, float initial_pot,
                                        uint64_t initialBoard) {
    if(this->reach_probs.empty())
        this->reach_probs = vector<vector<float>> (this->player_number);

    qDebug().noquote() << QString::fromStdString(tfm::format(QObject::tr("Iter: %s").toStdString().c_str(),iterationCount));
    float exploitible = 0;
    // 构造双方初始reach probs(按照手牌weights)
    for (int player_id = 0; player_id < this->player_number; player_id++) {
        if(reach_probs[player_id].empty()) {
            reach_probs[player_id] = vector<float>(private_combos[player_id].size());
        }
        for (std::size_t hc = 0; hc < private_combos[player_id].size(); hc++)
            reach_probs[player_id][hc] = private_combos[player_id][hc].weight;
    }

    for (int player_id = 0; player_id < this->player_number; player_id++) {
        float player_exploitability = getBestReponseEv(root, player_id, reach_probs, initialBoard, 0);
        exploitible += player_exploitability;
        qDebug().noquote() << (QString::fromStdString(tfm::format(QObject::tr("player %s exploitability %s").toStdString().c_str(), player_id, player_exploitability)));
    }
    float total_exploitability = exploitible / this->player_number / initial_pot * 100;
    qDebug().noquote() << QString::fromStdString(tfm::format(QObject::tr("Total exploitability %s precent").toStdString().c_str(), total_exploitability));
    return total_exploitability;
}

float BestResponse::getBestReponseEv(shared_ptr<GameTreeNode> node, int player, vector<vector<float>> reach_probs,
                                     uint64_t initialBoard, int deal) {
    float ev = 0;
    //考虑（1）相对的手牌 proability,(2)被场面和对手ban掉的手牌
    const vector<float>& private_cards_evs = bestResponse(node.get(), player, reach_probs, initialBoard, deal);
    vector<PrivateCards>& player_combo = this->private_combos[player];
    vector<PrivateCards>& oppo_combo = this->private_combos[1 - player];

    for(std::size_t player_hand = 0;player_hand < player_combo.size();player_hand ++){
        float one_payoff = private_cards_evs[player_hand];
        PrivateCards& one_player_hand = (player_combo)[player_hand];
        uint64_t private_long = one_player_hand.toBoardLong();
        if(Card::boardsHasIntercept(private_long,initialBoard)){
            continue;
        }
        float oppo_sum = 0;

        for(std::size_t oppo_hand = 0;oppo_hand < oppo_combo.size();oppo_hand ++){
            PrivateCards& one_oppo_hand = (oppo_combo)[oppo_hand];
            uint64_t private_long_oppo = one_oppo_hand.toBoardLong();
            if(Card::boardsHasIntercept(private_long,private_long_oppo)
               || Card::boardsHasIntercept(private_long_oppo,initialBoard)){
                continue;
            }
            oppo_sum += one_oppo_hand.weight;
        }
        ev +=  one_payoff * one_player_hand.relative_prob / oppo_sum;

    }

    return ev;
}

vector<float> BestResponse::bestResponse(GameTreeNode* node, int player,const vector<vector<float>>& reach_probs,
                                         uint64_t board,int deal) {
    if (node->getType() == GameTreeNode::ACTION) {
        return actionBestResponse(static_cast<ActionNode*>(node), player, reach_probs, board, deal);
    } else if (node->getType() == GameTreeNode::SHOWDOWN) {
        return showdownBestResponse(static_cast<ShowdownNode*>(node), player, reach_probs, board, deal);
    } else if (node->getType() == GameTreeNode::TERMINAL) {
        return terminalBestReponse(static_cast<TerminalNode*>(node), player, reach_probs, board, deal);
    } else if (node->getType() == GameTreeNode::CHANCE) {
        return chanceBestReponse(static_cast<ChanceNode*>(node), player, reach_probs, board, deal);
    }else
        throw runtime_error("Node type not understood ");
}

vector<float>
BestResponse::chanceBestReponse(ChanceNode* node, int player,const vector<vector<float>>& reach_probs,
                                uint64_t current_board, int deal) {
    const vector<Card>& node_cards = node->getCards();

    int card_num = node_cards.size();
    // 可能的发牌情况,4代表双方各两张holecard (both players hold two cards each)
    int possible_deals = node_cards.size() - Card::long2board(current_board).size() - 4;

    vector<float> chance_utility = VectorPool::local().acquireZeroed(reach_probs[player].size());

    // 遍历每一种发牌的可能性
    vector<vector<float>> results(node_cards.size());
    GameTreeNode* one_child = node->getChildren().get();

    // Dynamic schedule for heterogeneous cores; each card writes only its own results slot.
    #pragma omp parallel for schedule(dynamic)
    for(std::size_t card = 0;card < node_cards.size();card ++) {
        Card& one_card = const_cast<Card &>(node_cards[card]);
        uint64_t card_long = Card::boardInt2long(one_card.getCardInt());

        // 不可能发出和board重复的牌，对吧
        if (Card::boardsHasIntercept(card_long, current_board)) continue;
        if(this->color_iso_offset[deal][one_card.getCardInt() % 4] < 0) continue;

#ifdef DEBUG
        if (reach_probs[player].size() != this->pcm.getPreflopCards(player).size())
            throw runtime_error("length mismatch");
        if (this->pcm.getPreflopCards(1 - player).size() != reach_probs[1 - player].size()) throw runtime_error("length not match2 ");
#endif

        VectorPool& pool = VectorPool::local();
        vector<vector<float>> new_reach_probs(2);
        for (int one_player = 0; one_player < 2; one_player++) {
            const vector<uint64_t>& one_player_hand_longs = this->hand_board_longs[one_player];
            int player_hand_len = one_player_hand_longs.size();
            new_reach_probs[one_player] = pool.acquire(player_hand_len);
            for (int player_hand = 0; player_hand < player_hand_len; player_hand++) {
                if (Card::boardsHasIntercept(card_long, one_player_hand_longs[player_hand])) {
                    new_reach_probs[one_player][player_hand] = 0;
                    continue;
                }
                new_reach_probs[one_player][player_hand] = reach_probs[one_player][player_hand] / possible_deals;
            }
        }

#ifdef DEBUG
        if (Card::boardsHasIntercept(current_board, card_long))
            throw runtime_error("board has intercept with dealt card");
#endif
        uint64_t new_board_long = current_board | card_long;

        int new_deal;
        if(deal == 0){
            new_deal = card + 1;
        } else if (deal > 0 && deal <= card_num){
            int origin_deal = deal - 1;
#ifdef DEBUG
            if(origin_deal == card) throw runtime_error("deal should not be equal");
#endif
            new_deal = card_num * origin_deal + card;
            new_deal += (1 + card_num);
        } else{
            throw runtime_error(tfm::format("deal out of range : %s ",deal));
        }
        results[one_card.getNumberInDeckInt()] = this->bestResponse(one_child, player, new_reach_probs, new_board_long,new_deal);
        for (vector<float>& one_reach_probs : new_reach_probs) pool.release(std::move(one_reach_probs));
    }

    for(std::size_t card = 0;card < node_cards.size();card ++) {
        Card *one_card = const_cast<Card *>(&(node_cards[card]));
        const vector<float>* child_utility;
        // exchanged[i] == child_utility[permutation[i]], see exchange_color
        const int* permutation = nullptr;
        int offset = this->color_iso_offset[deal][one_card->getCardInt() % 4];
        if(offset < 0) {
            int rank1 = one_card->getCardInt() % 4;
            int rank2 = rank1 + offset;
#ifdef DEBUG
            if(rank2 < 0) throw runtime_error("rank error");
#endif
            child_utility = &results[one_card->getNumberInDeckInt() + offset];
            permutation = this->color_permutations[player][rank1][rank2].data();
        }else{
            child_utility = &results[one_card->getNumberInDeckInt()];
        }

        if(child_utility->empty())
            continue;
#ifdef DEBUG
        if(child_utility->size() != chance_utility.size()) throw runtime_error("length not match3 ");
#endif
        const float* child = child_utility->data();
        if(permutation == nullptr) {
            for(std::size_t i = 0;i < child_utility->size();i ++)
                chance_utility[i] += child[i];
        }else{
            for(std::size_t i = 0;i < child_utility->size();i ++)
                chance_utility[i] += child[permutation[i]];
        }
    }
    VectorPool& pool = VectorPool::local();
    for(vector<float>& one_result : results) pool.release(std::move(one_result));

    return chance_utility;
}

vector<float>
BestResponse::actionBestResponse(ActionNode* node, int player, const vector<vector<float>>& reach_probs,
                                 uint64_t board, int deal) {
    if(player == node->getPlayer()){
        // 如果是自己在做决定，那么肯定选对自己的最有利的，反之对于对方来说，这个就是我方expliot了对方,
        // 这里可以当成"player"做决定的时候，action prob是0-1分布，因为需要使用最好的策略去expliot对方，最好的策略一定是ont-hot的
        VectorPool& pool = VectorPool::local();
        vector<float> my_exploitability;

        bool first_action_flag = true;
        for(const shared_ptr<GameTreeNode>& one_node:node->getChildrens()){
            vector<float> node_ev = this->bestResponse(one_node.get(),player,reach_probs,board,deal);
            if(first_action_flag){
                my_exploitability = std::move(node_ev);
                first_action_flag = false;
            }else {
                for (std::size_t i = 0;i < node_ev.size();i ++) {
                    my_exploitability[i] = max(my_exploitability[i],node_ev[i]);
                }
                pool.release(std::move(node_ev));
            }
        }
        if(first_action_flag){
            my_exploitability = pool.acquireZeroed(reach_probs[player].size());
        }
        if(this->debug) {
            cout << ("[action]") << endl;
            node->printHistory();
            //cout << (Arrays.toString(my_exploitability));
        }
        return my_exploitability;
    }else{
        // 如果是别人做决定，那么就按照别人的策略加权算出一个 ev
        VectorPool& pool = VectorPool::local();
        vector<float> total_payoffs = pool.acquireZeroed(player_hands[player]);
        Trainable* trainable = node->getTrainable(deal,true,this->use_halffloats).get();
#ifdef DEBUG
        if(trainable == nullptr){
            throw runtime_error("null trainable");
        }
#endif
        const vector<float>& node_strategy = trainable->getAverageStrategy();
#ifdef DEBUG
        if(node_strategy.size() != node->getChildrens().size() * reach_probs[node->getPlayer()].size()) {
            throw runtime_error(tfm::format("strategy size not match %s - %s",
                                                     node_strategy.size(), node->getChildrens().size() * reach_probs[node->getPlayer()].size()));
        }
#endif

        // 构造reach probs矩阵: only the acting player's reach probs depend on the action, and
        // the children are evaluated one after another, so one matrix serves all actions.
        const int node_player = node->getPlayer();
        vector<vector<float>> next_reach_probs(this->player_number);
        for(int i = 0;i < this->player_number;i ++){
            next_reach_probs[i] = pool.acquire(reach_probs[i].size());
            if(i != node_player) {
                std::copy(reach_probs[i].begin(),reach_probs[i].end(),next_reach_probs[i].begin());
            }
        }
        for(std::size_t action_ind = 0;action_ind < node->getChildrens().size();action_ind ++){
            int private_combo_numbers = reach_probs[node_player].size();
            for (int j = 0; j < private_combo_numbers; j++) {
                next_reach_probs[node_player][j] =
                        reach_probs[node_player][j] * node_strategy[action_ind * private_combo_numbers + j];
            }

            GameTreeNode* one_child = node->getChildrens()[action_ind].get();

#ifdef DEBUG
            if (one_child == nullptr)
                throw runtime_error("child node not found");
#endif
            vector<float> action_payoffs = this->bestResponse(one_child,player,next_reach_probs,board,deal);

#ifdef DEBUG
            if (action_payoffs.size() != total_payoffs.size())
                throw runtime_error(
                        tfm::format(
                                "length not match between action payoffs and total payoffs %s -- %s",
                                action_payoffs.size(),total_payoffs.size()
                        )
                );
#endif

            for(std::size_t i = 0 ;i < total_payoffs.size();i ++){
                total_payoffs[i] += action_payoffs[i];//  * node_strategy[i] 的动作实际上已经在递归的时候做过了，所以这里不需要乘
            }
            pool.release(std::move(action_payoffs));
        }
        for(vector<float>& one_reach_probs : next_reach_probs) pool.release(std::move(one_reach_probs));
        if(this->debug) {
            cout << ("[action]") << endl;
            node->printHistory();
            //System.out.println(Arrays.toString(total_payoffs));
        }
        return total_payoffs;
    }
}

vector<float>
BestResponse::terminalBestReponse(TerminalNode* node, int player, const vector<vector<float>>& reach_probs,
                                  uint64_t board, int deal) {
    uint64_t board_long = board;
    const vector<RiverCombo>& player_combs = this->rrm.getRiverCombos(player,this->pcm.getPreflopCards(player),board);  //this.river_combos[player];
    const vector<RiverCombo>& oppo_combs = this->rrm.getRiverCombos(1 - player,this->pcm.getPreflopCards(1 - player),board);  //this.river_combos[player];

    float player_payoff = node->get_payoffs()[player];

    vector<float> payoffs = VectorPool::local().acquireZeroed(this->player_hands[player]);


#ifdef DEBUG
    if(this->player_number != 2) throw runtime_error("player NE 2 not supported");
#endif
    // 对手的手牌可能需要和其reach prob一样长
    float oppo_card_sum[52] = {0};

    //用于记录对手总共的手牌绝对prob之和
    float oppo_prob_sum = 0;

    const vector<float>& oppo_reach_prob = reach_probs[1 - player];
    for(std::size_t oppo_hand = 0;oppo_hand < oppo_combs.size(); oppo_hand ++){
        const RiverCombo& one_hc = oppo_combs[oppo_hand];
        uint64_t one_hc_long  = (uint64_t(1) << one_hc.card1) | (uint64_t(1) << one_hc.card2);

        // 如果对手手牌和public card有重叠，那么这组牌不可能存在
        if(Card::boardsHasIntercept(one_hc_long,board_long)){
            continue;
        }

        oppo_prob_sum += oppo_reach_prob[one_hc.reach_prob_index];
        oppo_card_sum[one_hc.card1] += oppo_reach_prob[one_hc.reach_prob_index];
        oppo_card_sum[one_hc.card2] += oppo_reach_prob[one_hc.reach_prob_index];
    }


    const vector<int>& player_to_oppo = this->same_hand_index[player];
    for(std::size_t player_hand = 0;player_hand < player_combs.size();player_hand ++) {
        const RiverCombo& player_hc = player_combs[player_hand];
        uint64_t player_hc_long = (uint64_t(1) << player_hc.card1) | (uint64_t(1) << player_hc.card2);
        if(Card::boardsHasIntercept(player_hc_long,board_long)){
            payoffs[player_hand] = 0;
        }else{
            int oppo_hand = player_to_oppo[player_hc.reach_prob_index];
            float add_reach_prob;
            if(oppo_hand == -1){
                add_reach_prob = 0;
            }else{
                add_reach_prob = oppo_reach_prob[oppo_hand];
            }
            payoffs[player_hc.reach_prob_index] = (oppo_prob_sum
                                                   - oppo_card_sum[player_hc.card1]
                                                   - oppo_card_sum[player_hc.card2]
                                                   + add_reach_prob
                                                  ) * player_payoff;
        }
    }

    if(this->debug) {
        cout << ("[terminal]") << endl;
        node->printHistory();
        //System.out.println(Arrays.toString(payoffs));
    }
    return payoffs;
}

vector<float>
BestResponse::showdownBestResponse(ShowdownNode* node, int player,const vector<vector<float>>& reach_probs,
                                   uint64_t board, int deal) {
#ifdef DEBUG
    if(this->player_number != 2) throw runtime_error("player number is not 2");
#endif

    int oppo = 1 - player;
    const vector<RiverCombo>& player_combs = this->rrm.getRiverCombos(player,this->pcm.getPreflopCards(player),board);  //this.river_combos[player];
    const vector<RiverCombo>& oppo_combs = this->rrm.getRiverCombos(1 - player,this->pcm.getPreflopCards(1 - player),board);  //this.river_combos[player];

    float win_payoff = node->get_payoffs(ShowdownNode::ShowDownResult::NOTTIE,player)[player];
    float lose_payoff = node->get_payoffs(ShowdownNode::ShowDownResult::NOTTIE,1 - player)[player];

    vector<float> payoffs = VectorPool::local().acquireZeroed(player_hands[player]);

    // 计算胜利时的payoff
    float winsum = 0;
    float card_winsum[52] = {0};

    int j = 0;
    //if(player_combs.length != oppo_combs.length) throw new RuntimeException("");

    for(std::size_t i = 0;i < player_combs.size();i ++){
        const RiverCombo& one_player_comb = player_combs[i];
        while (j < oppo_combs.size() && one_player_comb.rank < oppo_combs[j].rank){
            const RiverCombo& one_oppo_comb = oppo_combs[j];
            winsum += reach_probs[oppo][one_oppo_comb.reach_prob_index];

            card_winsum[one_oppo_comb.card1] += reach_probs[oppo][one_oppo_comb.reach_prob_index];
            card_winsum[one_oppo_comb.card2] += reach_probs[oppo][one_oppo_comb.reach_prob_index];
            j ++;
        }
        payoffs[one_player_comb.reach_prob_index] = (winsum
                                                     - card_winsum[one_player_comb.card1]
                                                     - card_winsum[one_player_comb.card2]
                                                    ) * win_payoff;
    }

    // 计算失败时的payoff
    float losssum = 0;
    float card_losssum[52] = {0};

    j = oppo_combs.size() - 1;
    for(int i = player_combs.size() - 1;i >= 0;i --){
        const RiverCombo& one_player_comb = player_combs[i];
        while (j >= 0 && one_player_comb.rank > oppo_combs[j].rank){
            const RiverCombo& one_oppo_comb = oppo_combs[j];
            losssum += reach_probs[oppo][one_oppo_comb.reach_prob_index];

            card_losssum[one_oppo_comb.card1] += reach_probs[oppo][one_oppo_comb.reach_prob_index];
            card_losssum[one_oppo_comb.card2] += reach_probs[oppo][one_oppo_comb.reach_prob_index];
            j --;
        }
        payoffs[one_player_comb.reach_prob_index] += (losssum
                                                      - card_losssum[one_player_comb.card1]
                                                      - card_losssum[one_player_comb.card2]
                                                     ) * lose_payoff;
    }
    if(this->debug) {
        cout << ("[showdown]") << endl;
        node->printHistory();
        //System.out.println(Arrays.toString(payoffs));
    }
    return payoffs;
}
