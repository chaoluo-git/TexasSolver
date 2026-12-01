//
// Created by Xuefeng Huang on 2020/2/6.
//

#include "include/runtime/PokerSolver.h"

PokerSolver::PokerSolver() {

}

PokerSolver::PokerSolver(string ranks, string suits, string compairer_file,int compairer_file_lines, string compairer_file_bin) {
    vector<string> ranks_vector = string_split(ranks,',');
    vector<string> suits_vector = string_split(suits,',');
    this->deck = Deck(ranks_vector,suits_vector);
    this->compairer = make_shared<Dic5Compairer>(compairer_file,compairer_file_lines,compairer_file_bin);
}

void PokerSolver::load_game_tree(string game_tree_file) {
    shared_ptr<GameTree> game_tree = make_shared<GameTree>(game_tree_file,this->deck);
    this->game_tree = game_tree;
}

void PokerSolver::build_game_tree(
        float oop_commit,
        float ip_commit,
        int current_round,
        int raise_limit,
        float small_blind,
        float big_blind,
        float stack,
        GameTreeBuildingSettings buildingSettings,
        float allin_threshold
){
    // The previous solver belongs to the previous tree: free both before building the new one.
    this->release_game();
    shared_ptr<GameTree> game_tree = make_shared<GameTree>(
            this->deck,
            oop_commit,
            ip_commit,
            current_round,
            raise_limit,
            small_blind,
            big_blind,
            stack,
            buildingSettings,
            allin_threshold
    );
    this->game_tree = game_tree;
}

vector<PrivateCards> noDuplicateRange(const vector<PrivateCards> &private_range, uint64_t board_long) {
    vector<PrivateCards> range_array;
    unordered_map<int,bool> rangekv;
    for(PrivateCards one_range:private_range){
        if(rangekv.find(one_range.hashCode()) != rangekv.end())
            throw runtime_error(tfm::format("duplicated key %s",one_range.toString()));
        rangekv[one_range.hashCode()] = true;
        uint64_t hand_long = Card::boardInts2long(one_range.get_hands());
        if(!Card::boardsHasIntercept(hand_long,board_long)){
            range_array.push_back(one_range);
        }
    }
    return range_array;
}

void PokerSolver::stop(){
    shared_ptr<Solver> current_solver = std::atomic_load(&this->solver);
    if(current_solver != nullptr){
        current_solver->stop();
    }
}

void PokerSolver::release_game(){
    std::atomic_store(&this->solver, shared_ptr<Solver>());
    this->game_tree = nullptr;
    this->player1Range.clear();
    this->player2Range.clear();
}

long long PokerSolver::estimate_tree_memory(QString range1,QString range2,QString board){
    if(this->game_tree == nullptr){
        qDebug().noquote() << QObject::tr("Please buld tree first.");
        return 0;
    }
    else{
        string player1RangeStr = range1.toStdString();
        string player2RangeStr = range2.toStdString();

        vector<string> board_str_arr = string_split(board.toStdString(),',');
        vector<int> initialBoard;
        for(string one_board_str:board_str_arr){
            initialBoard.push_back(Card::strCard2int(one_board_str));
        }

        vector<PrivateCards> range1 = PrivateRangeConverter::rangeStr2Cards(player1RangeStr,initialBoard);
        vector<PrivateCards> range2 = PrivateRangeConverter::rangeStr2Cards(player2RangeStr,initialBoard);
        return this->game_tree->estimate_tree_memory(this->deck.getCards().size() - initialBoard.size(),range1.size(),range2.size());
    }
}

void PokerSolver::train(string p1_range, string p2_range, string boards, string log_file, int iteration_number,
                        int print_interval, string algorithm,int warmup,float accuracy,bool use_isomorphism, int use_halffloats, int threads) {
    // Free the previous solver (and its caches) before creating the new one. Until the
    // new solver is published below, readers such as the result window see no solver.
    std::atomic_store(&this->solver, shared_ptr<Solver>());
    if(this->game_tree == nullptr){
        throw runtime_error(QObject::tr("Please build tree first.").toStdString());
    }
    string player1RangeStr = p1_range;
    string player2RangeStr = p2_range;

    vector<string> board_str_arr = string_split(boards,',');
    vector<int> initialBoard;
    for(string one_board_str:board_str_arr){
        initialBoard.push_back(Card::strCard2int(one_board_str));
    }

    vector<PrivateCards> range1 = PrivateRangeConverter::rangeStr2Cards(player1RangeStr,initialBoard);
    vector<PrivateCards> range2 = PrivateRangeConverter::rangeStr2Cards(player2RangeStr,initialBoard);
    uint64_t initial_board_long = Card::boardInts2long(initialBoard);

    this->player1Range = noDuplicateRange(range1,initial_board_long);
    this->player2Range = noDuplicateRange(range2,initial_board_long);

    string logfile_name = log_file;
    shared_ptr<Solver> new_solver = make_shared<PCfrSolver>(
            game_tree
            , range1
            , range2
            , initialBoard
            , compairer
            , deck
            , iteration_number
            , false
            , print_interval
            , logfile_name
            , algorithm
            , Solver::MonteCarolAlg::NONE
            , warmup
            , accuracy
            , use_isomorphism
            , use_halffloats
            , threads
    );
    std::atomic_store(&this->solver, new_solver);
    new_solver->train();
}

void PokerSolver::dump_strategy(QString dump_file,int dump_rounds) {
    shared_ptr<Solver> current_solver = std::atomic_load(&this->solver);
    if(current_solver == nullptr){
        throw runtime_error(QObject::tr("Nothing to save yet. Please solve first.").toStdString());
    }
    //locale &loc=locale::global(locale(locale(),"",LC_CTYPE));
    setlocale(LC_ALL,"");

    json dump_json = current_solver->dumps(false,dump_rounds);
    //QFile ofile( QString::fromStdString(dump_file));
    ofstream fileWriter;
    fileWriter.open(dump_file.toLocal8Bit());
    if(!fileWriter.fail()){
        fileWriter << dump_json;
        fileWriter.flush();
        fileWriter.close();
        qDebug().noquote() << QObject::tr("save success");
    }else{
        qDebug().noquote() << QObject::tr("save failed, file cannot be open");
    }
    setlocale(LC_CTYPE, "C");
}

const shared_ptr<GameTree> &PokerSolver::getGameTree() const {
    return game_tree;
}
