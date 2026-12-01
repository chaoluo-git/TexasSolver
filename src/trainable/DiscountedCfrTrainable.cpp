//
// Created by Xuefeng Huang on 2020/1/31.
//

#include "include/trainable/DiscountedCfrTrainable.h"
//#define DEBUG;

DiscountedCfrTrainable::DiscountedCfrTrainable(vector<PrivateCards> *privateCards,
                                               ActionNode &actionNode) : action_node(actionNode) {
    this->privateCards = privateCards;
    this->action_number = action_node.getChildrens().size();
    this->card_number = privateCards->size();

    this->evs = vector<float>(this->action_number * this->card_number,0.0);
    this->r_plus = vector<float>(this->action_number * this->card_number,0.0);
    this->r_plus_sum = vector<float>(this->card_number,0.0);

    this->cum_r_plus = vector<float>(this->action_number * this->card_number,0.0);
    //this->cum_r_plus_sum = vector<float>(this->card_number);
}

bool DiscountedCfrTrainable::isAllZeros(const vector<float>& input_array) {
    for(float i:input_array){
        if (i != 0)return false;
    }
    return true;
}

const vector<float> DiscountedCfrTrainable::getAverageStrategy() {
    vector<float> average_strategy;
    average_strategy = vector<float>(this->action_number * this->card_number);
    // Hands are the inner loop so that the loops vectorize; every hand still sums its actions
    // in action order and the normalization is the same division as before.
    vector<float> r_plus_sum(this->card_number,0);
    for (int action_id = 0; action_id < action_number; action_id++) {
        const float* action_cum_r_plus = this->cum_r_plus.data() + action_id * this->card_number;
        for (int private_id = 0; private_id < this->card_number; private_id++) {
            r_plus_sum[private_id] += action_cum_r_plus[private_id];
        }
    }

    const float uniform = 1.0 / this->action_number;
    for (int action_id = 0; action_id < action_number; action_id++) {
        const float* action_cum_r_plus = this->cum_r_plus.data() + action_id * this->card_number;
        float* action_average_strategy = average_strategy.data() + action_id * this->card_number;
        for (int private_id = 0; private_id < this->card_number; private_id++) {
            float average = action_cum_r_plus[private_id] / r_plus_sum[private_id];
            action_average_strategy[private_id] = r_plus_sum[private_id] != 0 ? average : uniform;
        }
    }
    return average_strategy;
}

const vector<float> DiscountedCfrTrainable::getcurrentStrategy() {
    return this->getcurrentStrategyNoCache();
}

void DiscountedCfrTrainable::copyStrategy(shared_ptr<Trainable> other_trainable){
    shared_ptr<DiscountedCfrTrainable> trainable = dynamic_pointer_cast<DiscountedCfrTrainable>(other_trainable);
    this->r_plus.assign(trainable->r_plus.begin(),trainable->r_plus.end());
    this->cum_r_plus.assign(trainable->cum_r_plus.begin(),trainable->cum_r_plus.end());
}

const vector<float> DiscountedCfrTrainable::getcurrentStrategyNoCache() {
    vector<float> current_strategy;
    current_strategy = vector<float>(this->action_number * this->card_number);
    this->computeCurrentStrategy(current_strategy.data());
    return current_strategy;
}

void DiscountedCfrTrainable::computeCurrentStrategy(float* current_strategy) {
    if(this->r_plus_sum.empty()){
        fill(current_strategy,current_strategy + this->action_number * this->card_number,1.0 / this->action_number);
    }else {
        const float uniform = 1.0 / (this->action_number);
        const float* r_plus_sum = this->r_plus_sum.data();
        for (int action_id = 0; action_id < action_number; action_id++) {
            const float* action_r_plus = this->r_plus.data() + action_id * this->card_number;
            float* action_strategy = current_strategy + action_id * this->card_number;
            for (int private_id = 0; private_id < this->card_number; private_id++) {
                action_strategy[private_id] = strategyOf(action_r_plus[private_id], r_plus_sum[private_id], uniform);
            }
        }
    }
}

void DiscountedCfrTrainable::setEv(const vector<float>& evs){
    if(evs.size() != this->evs.size()) throw runtime_error("size mismatch in discountcfrtrainable setEV");
    for(std::size_t i = 0;i < evs.size();i ++) if(evs[i] == evs[i])this->evs[i] = evs[i];
}

void DiscountedCfrTrainable::updateRegrets(const vector<float>& regrets, int iteration_number, const vector<float>& reach_probs) {

#ifdef DEBUG
    if(regrets.size() != this->action_number * this->card_number) throw runtime_error("length not match");
#endif

    auto alpha_coef = pow(iteration_number, this->alpha);
    alpha_coef = alpha_coef / (1 + alpha_coef);

    //Arrays.fill(this.r_plus_sum,0);
    fill(r_plus_sum.begin(),r_plus_sum.end(),0);
    //fill(cum_r_plus_sum.begin(),cum_r_plus_sum.end(),0);
    float* r_plus_sum = this->r_plus_sum.data();
    for (int action_id = 0;action_id < action_number;action_id ++) {
        const float* action_regrets = regrets.data() + action_id * this->card_number;
        float* action_r_plus = this->r_plus.data() + action_id * this->card_number;
        for(int private_id = 0;private_id < this->card_number;private_id ++){
            float one_reg = action_regrets[private_id];

            // 更新 R+
            float one_r_plus = one_reg + action_r_plus[private_id];
            if(one_r_plus > 0){
                one_r_plus *= alpha_coef;
            }else{
                one_r_plus *= beta;
            }
            action_r_plus[private_id] = one_r_plus;

            r_plus_sum[private_id] += max(float(0.0),one_r_plus);

            // 更新累计策略
            // this.cum_r_plus[index] += this.r_plus[index] * iteration_number;
            // this.cum_r_plus_sum[private_id] += this.cum_r_plus[index];
        }
    }
    // The new current strategy is computed on the fly (same values as getcurrentStrategyNoCache()).
    const float uniform = 1.0 / (this->action_number);
    float strategy_coef = pow(((float)iteration_number / (iteration_number + 1)),gamma);
    for (int action_id = 0;action_id < action_number;action_id ++) {
        const float* action_r_plus = this->r_plus.data() + action_id * this->card_number;
        float* action_cum_r_plus = this->cum_r_plus.data() + action_id * this->card_number;
        for(int private_id = 0;private_id < this->card_number;private_id ++) {
            float current_strategy = strategyOf(action_r_plus[private_id], r_plus_sum[private_id], uniform);
            action_cum_r_plus[private_id] *= this->theta;
            action_cum_r_plus[private_id] += current_strategy * strategy_coef;// * reach_probs[private_id];
            //this->cum_r_plus_sum[private_id] += this->cum_r_plus[index] ;
        }
    }
}

json DiscountedCfrTrainable::dump_strategy(bool with_state) {
    if(with_state) throw runtime_error("state storage not implemented");

    json strategy;
    const vector<float>& average_strategy = this->getAverageStrategy();
    vector<GameActions>& game_actions = action_node.getActions();
    vector<string> actions_str;
    for(GameActions& one_action:game_actions) {
        actions_str.push_back(
                one_action.toString()
        );
    }

    for(std::size_t i = 0;i < this->privateCards->size();i ++){
        PrivateCards& one_private_card = (*this->privateCards)[i];
        vector<float> one_strategy(this->action_number);

        for(int j = 0;j < this->action_number;j ++){
            std::size_t strategy_index = j * this->privateCards->size() + i;
            one_strategy[j] = average_strategy[strategy_index];
        }
        strategy[tfm::format("%s",one_private_card.toString())] = one_strategy;
    }

    json retjson;
    retjson["actions"] = std::move(actions_str);
    retjson["strategy"] = std::move(strategy);
    return std::move(retjson);
}

json DiscountedCfrTrainable::dump_evs() {
    json evs;
    const vector<float>& average_evs = this->evs;
    vector<GameActions>& game_actions = action_node.getActions();
    vector<string> actions_str;
    for(GameActions& one_action:game_actions) {
        actions_str.push_back(
                one_action.toString()
        );
    }

    for(std::size_t i = 0;i < this->privateCards->size();i ++){
        PrivateCards& one_private_card = (*this->privateCards)[i];
        vector<float> one_evs(this->action_number);

        for(int j = 0;j < this->action_number;j ++){
            std::size_t evs_index = j * this->privateCards->size() + i;
            one_evs[j] = average_evs[evs_index];
        }
        evs[tfm::format("%s",one_private_card.toString())] = one_evs;
    }

    json retjson;
    retjson["actions"] = std::move(actions_str);
    retjson["evs"] = std::move(evs);
    return std::move(retjson);
}

Trainable::TrainableType DiscountedCfrTrainable::get_type() {
    return DISCOUNTED_CFR_TRAINABLE;
}
