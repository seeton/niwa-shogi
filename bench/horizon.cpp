// Probe only the quiescence search. A choice here is not a played move.
// Independently confirm any reported refutation by enumerating legal replies.
#include "eval.hpp"
#include "movegen.hpp"
#include "search.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

static Move mating_reply(Board& b) {
    MoveList answers;
    generate_legal_moves(b, answers);
    for (Move m : answers) {
        if (!move_gives_check(b, m)) continue;
        b.do_move(m);
        const bool wins = is_checkmate(b);
        b.undo_move(m);
        if (wins) return m;
    }
    return MOVE_NONE;
}

int main(int argc, char** argv) try {
    if (argc != 3) throw std::runtime_error("usage: horizon EVAL_DIR GAMES.usi");
    Zobrist::init();
    set_num_threads(1);
    set_tt_size_mb(16);
    if (!niwa_load_eval(argv[1])) throw std::runtime_error("invalid model");
    prepare_eval_threads(1);
    std::ifstream file(argv[2]);
    int games = 0, positions = 0, captures = 0, exposed = 0, promotions = 0;
    std::string line, token;
    while (std::getline(file, line)) {
        ++games;
        std::istringstream row(line);
        for (int i = 0; i < 4; ++i)
            if (!(row >> token)) throw std::runtime_error("invalid game header");
        Board b;
        b.set_startpos();
        search_clear_game_state();
        int ply = 0;
        while (row >> token) {
            ++ply;
            const auto recorded = usi_to_move(token);
            if (!recorded || !is_move_legal(b, recorded, b.in_check()))
                throw std::runtime_error("invalid recorded move");
            if (!b.in_check()) {
                ++positions;
                Move choice = MOVE_NONE;
                const auto hash = b.hash();
                const int score = negamax(b, 0, -INF, INF, 0, &choice);
                if (b.hash() != hash || (choice && !is_move_legal(b, choice, false)))
                    throw std::runtime_error("invalid search result");
                if (choice) {
                    const bool took = b.piece_at(to_sq(choice)) != NO_PIECE;
                    captures += took;
                    b.do_move(choice);
                    const Move reply = mating_reply(b);
                    b.undo_move(choice);
                    if (reply) {
                        ++exposed;
                        promotions += !took && is_promote(choice);
                        std::cout << games << ' ' << ply << ' ' << move_to_usi(choice) << ' '
                                  << move_to_usi(reply) << ' ' << score << ' ' << b.to_sfen() << '\n';
                    }
                }
            }
            b.do_move(recorded);
        }
    }
    if (games == 0 || positions == 0 || !captures)
        throw std::runtime_error("no usable games");
    std::cerr << "games=" << games << " positions=" << positions
              << " captures=" << captures << " allow_mate=" << exposed
              << " of_which_noncapture_promotions=" << promotions << '\n';
    return exposed ? 1 : 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
