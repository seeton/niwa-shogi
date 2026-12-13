// Bounded one-worker searches, independent of the wall-clock match results.
#include "eval.hpp"
#include "movegen.hpp"
#include "search.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(#test); } while (false)

static void check_line(Board board, const SearchInfo& info, const std::vector<Move>& excluded) {
    REQUIRE(!info.pv.empty());
    REQUIRE(std::find(excluded.begin(), excluded.end(), info.pv.front()) == excluded.end());
    for (Move m : info.pv) {
        REQUIRE(is_move_legal(board, m, board.in_check()));
        board.do_move(m);
    }
    if (info.score_is_mate) {
        REQUIRE(std::abs(info.score_mate) == int(info.pv.size()));
        REQUIRE(is_checkmate(board));
    }
}

static Move bounded(Board& board, const std::vector<Move>& excluded) {
    constexpr uint64_t limit = 12000;
    const auto hash = board.hash();
    const auto sfen = board.to_sfen();
    const auto ply = board.history_.size();
    SearchInfo last;
    const Move result = iterative_deepening_timed(board, {0, 0}, [&](const SearchInfo& info) {
        check_line(board, info, excluded);
        last = info;
    }, {}, 12, limit, excluded);
    const auto stats = last_search_stats();
    REQUIRE(stats.nodes + stats.qnodes <= limit);
    REQUIRE(last.pv.size() >= 2 && result == last.pv.front());
    REQUIRE(hash == board.hash() && sfen == board.to_sfen() && ply == board.history_.size());
    return result;
}

int main(int argc, char** argv) try {
    Zobrist::init();
    set_num_threads(1);
    set_tt_size_mb(16);
    REQUIRE(argc == 2 && niwa_load_eval(argv[1]));
    prepare_eval_threads(1);
    search_clear_game_state();
    Board board;
    board.set_startpos();
    std::vector<Move> seen;
    for (int i = 0; i < 3; ++i) seen.push_back(bounded(board, seen));
    // A subsequent unrestricted search may reuse the table but cannot
    // inherit a bound proven only after excluding the first two candidates.
    bounded(board, {});

    // A repeated board can be a draw or a perpetual-check loss. A warm TT
    // must not replace either adjudication with an ordinary search score.
    for (int i = 0; i < 3; ++i)
        for (const auto* u : {"5i5h", "5a5b", "5h5i", "5b5a"}) board.do_move(usi_to_move(u));
    REQUIRE(negamax(board, 3, -INF, INF, 0) == 0);
    REQUIRE(board.parse_sfen("4k4/9/5R3/9/9/9/9/9/4K4 b - 1"));
    for (int i = 0; i < 3; ++i)
        for (const auto* u : {"4c5c", "5a4a", "5c4c", "4a5a"}) board.do_move(usi_to_move(u));
    REQUIRE(negamax(board, 3, -INF, INF, 0) == -32000);
    board.do_move(usi_to_move("4c5c"));
    REQUIRE(negamax(board, 3, -INF, INF, 0) == 32000);
    // The only legal evasion 1a2a permits G*2b. Even a frontier search
    // must see this quiet mating drop, both cold and with a warm table.
    REQUIRE(board.parse_sfen("8k/9/7K1/9/8L/9/9/9/9 w G 1"));
    MoveList replies;
    generate_legal_moves(board, replies);
    REQUIRE(replies.size() == 1 && replies[0] == usi_to_move("1a2a"));
    for (int depth : {0, 1, 0, 2}) {
        REQUIRE(negamax(board, depth, -INF, INF, 0) == -MATE_VALUE + 2);
    }
    board.do_move(replies[0]);
    REQUIRE(is_move_legal(board, usi_to_move("G*2b"), false));
    board.do_move(usi_to_move("G*2b"));
    REQUIRE(is_checkmate(board));
    std::cout << "Bounded search, PV replay, exclusions and repetition passed\n";
} catch (const std::exception& e) {
    std::cerr << "niwa_search: " << e.what() << '\n';
    return 1;
}
