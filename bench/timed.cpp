// Batch timed search on independent positions, using the same fixed budget
// and model loading as the iOS app. Each input is one USI position.
#include "eval.hpp"
#include "position_input.hpp"
#include "search.hpp"
#include <chrono>
#include <iostream>
#include <sstream>
int main(int argc, char** argv) {
    if(argc!=3) return 1;
    const bool fixed_nodes = std::string(argv[2]) == "--120k";
    const int ms = fixed_nodes ? 1 : std::stoi(argv[2]);
    if(ms<1 || ms>5000) return 2;
    Zobrist::init();
    set_num_threads(1);
    set_tt_size_mb(16);
    if (!niwa_load_eval(argv[1])) return 3;
    prepare_eval_threads(1);
    std::string line;
    while(std::getline(std::cin,line)) {
        Board b;
        std::istringstream text(line);
        if(!read_usi_position(b,text)) return 4;
        search_clear_game_state();
        SearchInfo last;
        auto start = std::chrono::steady_clock::now();
        auto record = [&](const SearchInfo& info){last=info;};
        auto best = fixed_nodes ? iterative_deepening_timed(b, {0,0}, record, {}, MAX_DEPTH, 120000)
                                : iterative_deepening(b, ms, record);
        auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
        if(!best || last.pv.empty() || last.pv[0]!=best) return 5;
        auto stats=last_search_stats();
        std::cout<<elapsed<<' '<<last.time_ms<<' '<<last.depth<<' '<<last.seldepth<<' '<<last.score_cp<<' '<<last.score_mate
                 <<' '<<stats.nodes<<' '<<stats.qnodes<<' '<<stats.tt_hits<<' '<<stats.tt_cutoffs<<' '<<stats.singular_extensions;
        for(auto m:last.pv) std::cout<<' '<<move_to_usi(m);
        std::cout<<std::endl;
    }
}
