// Keep search preferences separate from legal kifu input and game adjudication.
#include "eval.hpp"
#include "movegen.hpp"
#include "search.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(\
    std::to_string(__LINE__) + ": " #test); } while (false)

constexpr auto bishopPosition =
    "ln1+L4+R/1ks2p3/1pp1pg1p1/p1s3p1p/7P1/P1PpP3P/1P1b1KB2/1S5R1/LN5NL w 2GSNPg2p 80";
constexpr auto pawnPosition =
    "ln1+L4+R/1ks2p3/1pp1pg1p1/p1s3p1p/7P1/P1P1P3P/1P1K2B2/1S5R1/LN5NL w 2GSNbg4p 72";
constexpr auto pawnCycle = "P*6f 6g5h 6f6g+ 5h6g";

Board position(const char* sfen) {
    Board b;
    REQUIRE(b.parse_sfen(sfen));
    return b;
}

void play(Board& b, const char* sequence) {
    std::istringstream in(sequence);
    for (std::string token; in >> token; ) {
        const Move m = usi_to_move(token);
        if (!m || !is_move_legal(b, m, b.in_check()))
            throw std::runtime_error("Illegal " + token + " in " + b.to_sfen());
        b.do_move(m);
    }
}

void check_history() {
    Board b = position(pawnPosition);
    const auto start = b.hash();
    play(b, pawnCycle);
    REQUIRE(b.hand(WHITE, PAWN) == 3 && b.hand(BLACK, PAWN) == 1);
    REQUIRE(b.hand_dominance(4) == -1);
    REQUIRE(b.hand_dominance(3) == 0 && b.hand_dominance(0) == 0);
    REQUIRE(b.hash() != start && b.repetition_count() == 1);
    REQUIRE(b.repetition_result() == RepetitionResult::NONE);
    Board copy = b;
    play(copy, "P*6f");
    REQUIRE(copy.hand_dominance(4) == 1); // Black gained a pawn since the prior check.
    copy.undo_move(usi_to_move("P*6f"));
    REQUIRE(copy.hand_dominance(4) == -1 && copy.hash() == b.hash());
    while (!b.history_.empty()) b.undo_move(b.history_.back().move);
    REQUIRE(b.hash() == start && b.to_sfen() == pawnPosition);
    play(b, "P*6f 6g5h 6f6g+ 5h4i");
    REQUIRE(b.hand_dominance(4) == 0); // King did not return.

    // Trading a pawn for a gold changes hands in both directions.
    b = position("4k4/9/9/9/9/9/9/9/4K4 b Pg 1");
    play(b, "P*4b G*4h 5i4h 5a4b 4h5i 4b5a");
    REQUIRE(b.hand(BLACK, GOLD) == 1 && b.hand(WHITE, PAWN) == 1);
    REQUIRE(b.hand_dominance(6) == 0);

    // Silver -> pawn -> gold and silver. Only the older comparison is strict.
    b = position("4k4/9/9/9/9/9/9/9/4K4 b Sgp 1");
    play(b, "S*4a P*4h 5i4h 5a4a 4h5i 4a5a P*4b G*4h 5i4h 5a4b "
            "4h5h S*4i 5h4i 4b5b 4i5i 5b5a");
    REQUIRE(b.hand_dominance(10) == 0 && b.hand_dominance(16) == 1);

    // A null move during the transfer must break the comparison.
    b = position("4k4/9/9/9/9/9/9/9/4K4 w p 1");
    play(b, "P*4h 5i4h");
    b.do_null_move();
    play(b, "4h5i");
    REQUIRE(b.hand_dominance(4) == 0);
    b.undo_move(usi_to_move("4h5i"));
    b.undo_null_move();
    play(b, "5a4a 4h4i 4a5a 4i5i");
    REQUIRE(b.hand_dominance(6) == -1);

    // Walk the kings back to the starting squares, just inside/outside the
    // 32-ply lookback. Only the starting position had the pawn in Black's hand.
    for (int distance : {32, 34}) {
        b = position("k8/9/9/9/9/9/9/9/K8 b P 1");
        play(b, "P*8b 9a8b 9i8i 8b7b 8i7i 7b6b 7i6i 6b5b "
                "6i5i 5b4b 5i4i 4b3b 4i3i 3b2b 3i2i 2b1b");
        play(b, distance == 32 ? "2i2h 1b2b" : "2i1h 1b1a 1h2h 1a2b");
        play(b, "2h3i 2b3b 3i4i 3b4b 4i5i 4b5b 5i6i 5b6b "
                "6i7i 6b7b 7i8i 7b8b 8i9i 8b9a");
        REQUIRE(int(b.history_.size()) == distance);
        REQUIRE(b.hand_dominance(distance) == (distance == 32 ? -1 : 0));
    }
}

void check_repetition() {
    Board b;
    b.set_startpos();
    for (int i = 1; i <= 3; ++i) {
        play(b, "5i5h 5a5b 5h5i 5b5a");
        REQUIRE(b.hand_dominance(i * 4) == 0);
        REQUIRE(b.repetition_result() == (i == 3 ? RepetitionResult::DRAW : RepetitionResult::NONE));
    }
    REQUIRE(negamax(b, 2, -INF, INF, 0) == 0);
    b = position("4k4/9/5R3/9/9/9/9/9/4K4 b - 1");
    for (int i = 0; i < 3; ++i) play(b, "4c5c 5a4a 5c4c 4a5a");
    REQUIRE(b.hand_dominance(12) == 0);
    REQUIRE(b.repetition_result() == RepetitionResult::SIDE_TO_MOVE_LOSES);
    REQUIRE(negamax(b, 2, -INF, INF, 0) < 0);
    play(b, "4c5c");
    REQUIRE(b.repetition_result() == RepetitionResult::SIDE_TO_MOVE_WINS);
    REQUIRE(negamax(b, 2, -INF, INF, 0) > 0);
}

// A rule loss may be adjudicated on our check or on one of several replies.
// In a forced loss even a legal move allowing mate must outrank the foul.
void check_perpetual_choice(Board b, const char* check, const char* reply,
                            const char* alternative, const char* mate) {
    const Move bad = usi_to_move(check), good = usi_to_move(alternative);
    REQUIRE(b.repetition_count() == 3 && b.repetition_result() == RepetitionResult::NONE);
    Board line = b;
    play(line, check);
    REQUIRE(line.in_check());
    if (reply) {
        REQUIRE(line.repetition_count() == 3 && line.repetition_result() == RepetitionResult::NONE);
        MoveList evasions;
        generate_legal_moves(line, evasions);
        REQUIRE(evasions.size() > 1);
        play(line, reply);
    }
    REQUIRE(line.repetition_count() == 4);
    REQUIRE(line.repetition_result() == (reply ? RepetitionResult::SIDE_TO_MOVE_LOSES
                                                : RepetitionResult::SIDE_TO_MOVE_WINS));
    line = b;
    play(line, alternative);
    REQUIRE(line.repetition_result() == RepetitionResult::NONE);
    play(line, mate);
    REQUIRE(is_checkmate(line));

    MoveList legal;
    generate_legal_moves(b, legal);
    std::vector<Move> excluded;
    for (Move m : legal) if (m != bad && m != good) excluded.push_back(m);
    REQUIRE(legal.size() == int(excluded.size()) + 2);
    const auto hash = b.hash();
    search_clear_game_state();
    for (int pass = 0; pass < 2; ++pass) {
        SearchInfo last;
        const Move best = iterative_deepening_timed(b, {0,0}, [&](const SearchInfo& info) {
            last = info;
        }, {}, 4, 20000, excluded);
        REQUIRE(best == good);
        REQUIRE(last.score_is_mate && last.score_mate == -2);
        REQUIRE(last.pv.size() == 2 && last.pv.front() == good);
        line = b;
        for (Move m : last.pv) {
            REQUIRE(is_move_legal(line, m, line.in_check()));
            line.do_move(m);
        }
        REQUIRE(is_checkmate(line));
        REQUIRE(b.hash() == hash && b.repetition_count() == 3);
    }
}

void check_perpetual_choices() {
    Board b = position("l5k1l/1r3P3/3g1p+B2/p3p1p1p/PNP2S1P1/rSG3P1P/N1p+pP4/K1s3G2/L3s3L w BG2N3Pp 116");
    play(b, "7h8i 9h8g 8i7h 8g9h 7h8i 9h8g 8i7h 8g9h 7h8i 9h8g");
    check_perpetual_choice(b, "8i7h", "8g9h", "7g7h", "G*3b");
    b = position("1n5kl/7r1/2pgp1n2/6+B1p/l2NLp1p1/1SP1P3P/1P1g1PS2/6pR1/3K1b1NL b 2S2g7p 89");
    play(b, "3d4c 2a1b 4c3d 1b2a 3d4c 2a1b 4c3d 1b2a 3d4c 2a1b");
    check_perpetual_choice(b, "4c3d", "1b2a", "7f7e", "G*6h");
    // Start the same cycle one ply later. Our check itself now ends the game.
    b = position("1n5kl/7r1/2pgp+Bn2/8p/l2NLp1p1/1SP1P3P/1P1g1PS2/6pR1/3K1b1NL w 2S2g7p 90");
    play(b, "2a1b 4c3d 1b2a 3d4c 2a1b 4c3d 1b2a 3d4c 2a1b 4c3d 1b2a");
    check_perpetual_choice(b, "3d4c", nullptr, "7f7e", "G*6h");
}

void check_options(Board b, const std::string& move) {
    MoveList legal;
    generate_legal_moves(b, legal);
    for (const auto& token : {move, move + "+"}) {
        const Move m = usi_to_move(token);
        REQUIRE(std::find(legal.begin(), legal.end(), m) != legal.end());
        REQUIRE(is_move_legal(b, m, b.in_check()));
        const auto hash = b.hash();
        b.do_move(m);
        REQUIRE(is_promoted(type_of(b.piece_at(to_sq(m)))) == is_promote(m));
        b.undo_move(m);
        REQUIRE(b.hash() == hash);
    }

    // If the promoted move has already been taken by another PV, the
    // unpromoted one must remain playable as a last alternative.
    const Move plain = usi_to_move(move);
    const Move promoted = usi_to_move(move + "+");
    std::vector<Move> excluded;
    for (Move m : legal) if (m != plain && m != promoted) excluded.push_back(m);
    REQUIRE(iterative_deepening_timed(b, {0,0}, {}, {}, 3, 30000, excluded) == promoted);
    excluded.push_back(promoted);
    REQUIRE(iterative_deepening_timed(b, {0,0}, {}, {}, 3, 30000, excluded) == plain);
}

void check_bishop_mate() {
    // A checking underpromotion can be necessary to avoid pawn-drop mate.
    // Position from YaneuraOu issue 257. The promoted bishop covers 2b,
    // making P*1b illegal after the king retreats to 1a.
    Board b = position("5B1n1/8k/6Rpp/9/9/9/1+p7/9/K8 b rb4g4s3n4l15p 1");
    Board horse = b, bishop = b;
    play(horse, "4a2c+ 1b1a");
    REQUIRE(!is_move_legal(horse, usi_to_move("P*1b"), horse.in_check()));
    play(bishop, "4a2c 1b1a P*1b 1a2b 3c3b+");
    REQUIRE(is_checkmate(bishop));
    search_clear_game_state();
    SearchInfo last;
    Move best = iterative_deepening_timed(b, {0,0}, [&](const SearchInfo& info) {
        last = info;
    }, {}, 6, 100000);
    REQUIRE(best == usi_to_move("4a2c") && last.score_is_mate && last.score_mate == 5);
    REQUIRE(last.pv.size() == 5 && last.pv.front() == best);
    for (Move m : last.pv) {
        REQUIRE(is_move_legal(b, m, b.in_check()));
        b.do_move(m);
    }
    REQUIRE(is_checkmate(b));
}

// At depth zero a capture or promotion can look profitable only because the
// opponent's quiet mating reply is missing from the list of tactical moves.
void check_exchange(const char* sfen, const char* unsafe, const char* reply) {
    Board b = position(sfen);
    const auto hash = b.hash();
    const Move bad = usi_to_move(unsafe), mate = usi_to_move(reply);
    REQUIRE(!b.in_check() && is_move_legal(b, bad, false));
    b.do_move(bad);
    REQUIRE(!b.in_check() && is_move_legal(b, mate, false));
    b.do_move(mate);
    REQUIRE(is_checkmate(b));
    b.undo_move(mate);

    // A stand-pat cutoff here used to hide the mate on the first visit.
    search_clear_game_state();
    const int stand = evaluate(b);
    Move winning = MOVE_NONE;
    REQUIRE(negamax(b, 0, stand - 1, stand, 0, &winning) == MATE_VALUE - 1);
    REQUIRE(winning != MOVE_NONE && is_move_legal(b, winning, false));
    b.do_move(winning);
    REQUIRE(is_checkmate(b));
    b.undo_move(winning);
    b.undo_move(bad);

    // Revisit that child from a new search with a null window. An old
    // generation hit cannot supply a cutoff or replace the mate test.
    const int a = evaluate(b);
    Move narrow = bad;
    negamax(b, 0, a, a + 1, 0, &narrow);
    REQUIRE(narrow != bad);

    search_clear_game_state();
    for (int pass = 0; pass < 2; ++pass) {
        Move selected = bad;
        negamax(b, 0, -INF, INF, 0, &selected);
        REQUIRE(selected != bad);
        REQUIRE(selected == MOVE_NONE || is_move_legal(b, selected, false));
        REQUIRE(b.hash() == hash && b.to_sfen() == sfen);
    }
}

// Inspect every published depth. The original failures came and went as the
// search deepened, so checking only the final best move would miss them.
void check_search(Board& root) {
    constexpr uint64_t limit = 500000;
    const auto hash = root.hash();
    const auto sfen = root.to_sfen();
    const auto size = root.history_.size();
    SearchInfo last;
    const Move best = iterative_deepening_timed(root, {0, 0}, [&](const SearchInfo& info) {
        REQUIRE(!info.pv.empty());
        Board b = root;
        int ply = 0;
        for (Move m : info.pv) {
            REQUIRE(is_move_legal(b, m, b.in_check()));
            // Check the actual failure, not a blanket ban on underpromotion.
            if (b.to_sfen() == bishopPosition) REQUIRE(m != usi_to_move("6g8i"));
            b.do_move(m);
            REQUIRE(b.hand_dominance(++ply) >= 0);
        }
        if (info.score_is_mate) {
            REQUIRE(std::abs(info.score_mate) == ply);
            REQUIRE(is_checkmate(b));
        }
        last = info;
    }, {}, 10, limit);
    REQUIRE(last.depth >= 9 && last.pv.front() == best);
    const auto stats = last_search_stats();
    REQUIRE(stats.nodes + stats.qnodes <= limit);
    REQUIRE(root.hash() == hash && root.to_sfen() == sfen && root.history_.size() == size);
    std::cout << "depth " << last.depth << " nodes " << last.nodes << " pv";
    for (Move m : last.pv) std::cout << " " << move_to_usi(m);
    std::cout << '\n';
}
} // namespace

int main(int argc, char** argv) try {
    Zobrist::init();
    set_num_threads(1);
    set_tt_size_mb(16);
    REQUIRE(argc == 2 && niwa_load_eval(argv[1]));
    prepare_eval_threads(1);
    search_clear_game_state();
    check_history();
    check_repetition();
    check_perpetual_choices();
    check_options(position(bishopPosition), "6g8i");
    check_options(position("4k4/9/1n7/9/1R7/9/9/9/K8 b - 1"), "8e8c");
    // Both captures mate immediately. The promoted version comes first.
    check_options(position("7nk/7p1/8G/5B3/9/9/9/9/4K4 b - 1"), "4d2b");
    check_bishop_mate();
    // Both a fresh search and a second visit with a populated table.
    check_exchange("4+Rnk2/5gg1+S/5p2p/5lg2/3P2P2/2P2P3/2S1+n2+BP/2+rL3K1/5+p1bL w G2SNL8Pn2p 172",
                   "7h7g", "G*2a");
    check_exchange("kns2R2l/8n/+B2pg2pp/2p1p1p2/3P2sP1/1SP1P1n2/1K2S1N1P/1b2G1R2/1+l6L w 2G2Pl5p 138",
                   "8h7i+", "G*9b");
    for (auto sfen : {bishopPosition, pawnPosition}) {
        Board b = position(sfen);
        search_clear_game_state();
        check_search(b);
        check_search(b); // Reuse the table as in an interactive review.
    }
    Board b = position(pawnPosition);
    play(b, pawnCycle);
    check_search(b); // Already played moves are outside the new search.
    REQUIRE(b.hand_dominance(4) == -1);
    std::cout << "Variation checks passed\n";
} catch (const std::exception& e) {
    std::cerr << "VariationTests: " << e.what() << '\n';
    return 1;
}
