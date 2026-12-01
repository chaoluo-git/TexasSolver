//
// Created by Xuefeng Huang on 2020/1/30.
//

#include "include/nodes/TerminalNode.h"

TerminalNode::TerminalNode() {

}

TerminalNode::TerminalNode(vector<double> payoffs, int winner, GameTreeNode::GameRound round, double pot,
                           shared_ptr<GameTreeNode> parent):GameTreeNode(round,pot,parent){
    this->payoffs = payoffs;
    this->winner = winner;
}

GameTreeNode::GameTreeNodeType TerminalNode::getType() {
    return TERMINAL;
}
