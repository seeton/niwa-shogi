// Build this file with src/{board,movegen}.cpp. No evaluation network is required.
#include "movegen.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
int errors = 0;
#define EXPECT(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++errors; } } while (false)
Board position(const std::string& sfen) {
    Board b;
    if (!b.parse_sfen(sfen)) { std::cerr << "Bad fixture: " << sfen << '\n'; std::exit(2); }
    return b;
}
bool has(const MoveList& list, Move m) {
    return std::find(list.begin(),list.end(),m) != list.end();
}
void expect_move(Board& b, const std::string& token, bool expected) {
    const Move m = usi_to_move(token);
    const auto hash = b.hash();
    const auto sfen = b.to_sfen();
    MoveList legal;
    generate_legal_moves(b,legal);
    EXPECT(has(legal,m) == expected);
    EXPECT(is_move_legal(b,m,b.in_check()) == expected);
    EXPECT(is_move_legal(b,m,!b.in_check()) == expected);
    EXPECT(hash == b.hash() && sfen == b.to_sfen());
}
void checks_and_drops() {
    Board b = position("4r3k/9/9/9/9/9/P8/9/4K4 b GP 1");
    EXPECT(b.in_check());
    expect_move(b,"9g9f",false);
    expect_move(b,"P*1e",false);
    expect_move(b,"G*5e",true);
    b = position("4r3k/9/9/9/9/9/9/4S4/4K4 b - 1");
    expect_move(b,"5h4g",false);
    expect_move(b,"5h5g",true);
    b = position("k8/9/9/9/9/9/9/r3K4/9 b - 1");
    expect_move(b,"5h4h",false); // departing king uncovers rook's attack
    b = position("4r3k/9/9/9/9/9/2b6/9/4K4 b G 1");
    expect_move(b,"G*5h",false); // double check
    b = position("7lk/7p1/8G/9/9/9/9/9/4K4 b P 1");
    expect_move(b,"P*1b",false); // dropping a pawn to mate
    b = position("7sk/7p1/8G/9/9/9/9/9/4K4 b P 1");
    expect_move(b,"P*1b",true); // silver can take the pawn
    b = position("7lk/7p1/9/9/9/9/9/9/4K4 b P 1");
    expect_move(b,"P*1b",true); // king can take the pawn
    b = position("7lk/7p1/7GP/9/9/9/9/9/4K4 b - 1");
    expect_move(b,"1c1b",true); // pushing a pawn to mate
    b.do_move(usi_to_move("1c1b"));
    EXPECT(is_checkmate(b));
    b = position("8k/4P4/9/9/9/9/9/8+P/4K4 b PNL 1");
    expect_move(b,"P*5d",false);
    expect_move(b,"P*1d",true);
    expect_move(b,"P*7a",false);
    expect_move(b,"L*7a",false);
    expect_move(b,"N*7b",false);
    expect_move(b,"N*7c",true);
    expect_move(b,"5b5a",false);
    expect_move(b,"5b5a+",true);
    b = position("4k4/9/9/9/9/9/9/4p4/8K w pln 1");
    expect_move(b,"5h5i",false);
    expect_move(b,"5h5i+",true);
    expect_move(b,"N*5h",false);
    expect_move(b,"L*7i",false);
    expect_move(b,"P*7i",false);
    // A king may never be captured, including when studying composed positions.
    b = position("4k4/9/9/9/4R4/9/9/9/4K4 b - 1");
    expect_move(b,"5e5a",false);
    expect_move(b,"5e5a+",false);
}
void mate_search() {
    Board b = position("8k/9/7S1/9/4r4/9/9/9/4K4 b G 1");
    Move m = MOVE_NONE;
    EXPECT(!find_mate_1ply(b,&m)); // G*1b would ignore the rook's check
    b = position("7lk/7p1/9/9/9/9/9/9/4K4 b R 1");
    EXPECT(find_mate_1ply(b,&m)); // R*1c mates, R*1b can be taken
    if (m != MOVE_NONE && is_move_legal(b,m,b.in_check())) {
        b.do_move(m);
        EXPECT(is_checkmate(b));
    }
    // Vacating 1c opens the rook's defence of the checking pawn on 1b.
    b = position("7lk/7p1/8P/8R/9/9/9/9/4K4 b - 1");
    m = MOVE_NONE;
    EXPECT(find_mate_1ply(b, &m));
    EXPECT(m == usi_to_move("1c1b") || m == usi_to_move("1c1b+"));
    if (m != MOVE_NONE && is_move_legal(b, m, b.in_check())) {
        b.do_move(m);
        EXPECT(is_checkmate(b));
    }
}
void invalid_input() {
    Board b; b.set_startpos();
    const auto before = b.to_sfen();
    for (const char* bad : {"", "0f0e", "7g7f?", "P*5e+", "K*5e", "7g7f++", "a*1e", "8j7i"}) {
        EXPECT(usi_to_move(bad) == MOVE_NONE);
    }
    EXPECT(!b.parse_sfen("9/9/9/9/9/9/9/9/8 b - 1"));
    EXPECT(!b.parse_sfen("9/9/9/9/9/9/9/9/9 x - 1"));
    EXPECT(!b.parse_sfen("9/9/9/9/9/9/9/9/9 b 21P 1"));
    EXPECT(!b.parse_sfen("9/9/9/9/9/9/9/9/9 b K 1"));
    EXPECT(!b.parse_sfen("9/9/9/9/9/9/9/9/9/2R6 b - 1"));
    EXPECT(!b.parse_sfen("9/9/9/9/9/9/9/9/9 b 999999999999P 1"));
    EXPECT(b.to_sfen() == before);
}
void declaration() {
    // Ten pieces in camp: two promoted majors and eight minor pieces = 18.
    EXPECT(position("+R+BSSGG3/LLLL5/4K4/9/9/9/9/9/4k4 b RB 1").niwa_can_declare_win());
    EXPECT(position("+R+BSSGG3/LLLL5/4K4/9/9/9/9/9/4k4 b R5P 1").niwa_can_declare_win());
    EXPECT(!position("+R+BSSGG3/LLLL5/4K4/9/9/9/9/9/4k4 b R4P 1").niwa_can_declare_win());
    EXPECT(position("4K4/9/9/9/9/9/4k4/llll5/+r+bssgg3 w r4p 1").niwa_can_declare_win());
    EXPECT(!position("4K4/9/9/9/9/9/4k4/llll5/+r+bssgg3 w r3p 1").niwa_can_declare_win());
    EXPECT(!position("+R+BSSGG3/LLL6/4K4/9/9/9/9/9/4k4 b RBP 1").niwa_can_declare_win());
    EXPECT(!position("+R+BSSGG3/LLLL5/4K4/4P4/9/9/9/9/4k4 b R4P 1").niwa_can_declare_win());
    EXPECT(!position("+R+BSSGG3/LLLL5/9/4K4/9/9/9/9/4k4 b RB 1").niwa_can_declare_win());
    EXPECT(!position("+R+BSSGG3/LLLL5/4Kg3/9/9/9/9/9/4k4 b RB 1").niwa_can_declare_win());
    EXPECT(!position("+R+BSSGG3/LLLL5/4K4/9/9/9/9/9/4k4 w RB 1").niwa_can_declare_win());
}
void exchanges() {
    // The cheapest recapture 5f5g+ opens a rook ray and pins the other
    // defender. 4f5g+ keeps the pawn on 5f and wins the promotion bonus.
    auto fork = position("9/9/9/9/4R4/3Rpsk2/4s4/4S4/K8 b - 1");
    const auto take = usi_to_move("5h5g");
    EXPECT(is_move_legal(fork, take, false));
    EXPECT(!see_ge(fork, take, 0));
    EXPECT(see_ge(fork, take, -45));
    EXPECT(!see_ge(fork, take, -44));
    fork.do_move(take);
    for (const auto* reply : {"5f5g+", "4f5g+"}) {
        const Move m = usi_to_move(reply);
        EXPECT(is_move_legal(fork, m, fork.in_check()));
        fork.do_move(m);
        EXPECT(is_move_legal(fork, usi_to_move("5e5g"), fork.in_check()) == (reply[0] == '5'));
        fork.undo_move(m);
    }
    fork.undo_move(take);

    // A silver may only recapture on 4d when it can leave its king's file.
    auto b = position("4k4/9/4s4/5p3/5G3/9/9/4R4/8K b - 1");
    const auto capture = usi_to_move("4e4d");
    const int pawn = capture_swing_value(PAWN);
    EXPECT(see_ge(b,capture,pawn));
    EXPECT(!see_ge(b,capture,pawn + 1));
    b = position("4k4/9/4s4/5p3/5G3/9/9/9/8K b - 1");
    EXPECT(!see_ge(b,capture,0));
    EXPECT(see_ge(b,capture,pawn - capture_swing_value(GOLD)));
    // Trading pawns on 5g lets the white silver promote on recapture.
    b = position("4k4/9/9/9/9/5s3/4p4/4P4/8K b - 1");
    EXPECT(!see_ge(b,usi_to_move("5h5g"),0));
    EXPECT(see_ge(b,usi_to_move("5h5g"),-promote_gain_value(SILVER)));
    EXPECT(!see_ge(b,usi_to_move("5h5g"),1-promote_gain_value(SILVER)));
    // The cheaper tokin only draws the exchange; the silver wins by promoting.
    b = position("4k4/9/9/9/9/3+p1s3/4p4/4P4/8K b - 1");
    EXPECT(!see_ge(b,usi_to_move("5h5g"),0));
    // A defended square is unavailable to the king even after it takes our gold.
    b = position("4k4/4p4/3SG4/9/9/9/9/9/8K b - 1");
    EXPECT(see_ge(b,usi_to_move("5c5b"),pawn));
    b = position("4k4/4p4/4G4/9/9/9/9/9/8K b - 1");
    EXPECT(!see_ge(b,usi_to_move("5c5b"),0));
    b = position("4k4/3pg4/2B6/2N6/9/9/9/9/K3R4 b - 1");
    EXPECT(see_ge(b,usi_to_move("7c6b+"),0)); // pinned gold, knight covers 6b
}
void repeated_positions() {
    Board b; b.set_startpos();
    auto repeat = [](Board& pos, const char* a, const char* b, const char* c, const char* d) {
        for (auto token : {a,b,c,d}) {
            Move m = usi_to_move(token);
            EXPECT(is_move_legal(pos,m,pos.in_check()));
            pos.do_move(m);
        }
    };
    bool sensitive = true;
    EXPECT(b.repetition_result(&sensitive) == RepetitionResult::NONE && !sensitive);
    for (int cycle=1; cycle<=3; ++cycle) {
        repeat(b,"5i5h","5a5b","5h5i","5b5a");
        EXPECT(b.repetition_count() == cycle+1);
        EXPECT(b.repetition_result(&sensitive) == (cycle==3 ? RepetitionResult::DRAW : RepetitionResult::NONE));
        EXPECT(sensitive);
    }
    Board copy(b);
    copy.undo_move(usi_to_move("5b5a"));
    EXPECT(copy.repetition_result() == RepetitionResult::NONE);
    copy.do_move(usi_to_move("5b5a"));
    EXPECT(copy.repetition_result() == RepetitionResult::DRAW);
    copy.do_null_move();
    copy.do_null_move();
    EXPECT(copy.repetition_result() == RepetitionResult::NONE);
    copy.undo_null_move();
    copy.undo_null_move();
    EXPECT(copy.repetition_result() == RepetitionResult::DRAW);
    b.set_startpos();
    EXPECT(b.repetition_result(&sensitive) == RepetitionResult::NONE && !sensitive);
    b = position("4k4/9/5R3/9/9/9/9/9/4K4 b - 1");
    for (int i=0;i<3;++i) repeat(b,"4c5c","5a4a","5c4c","4a5a");
    EXPECT(b.repetition_result() == RepetitionResult::SIDE_TO_MOVE_LOSES);
    b.do_move(usi_to_move("4c5c"));
    EXPECT(b.repetition_result() == RepetitionResult::SIDE_TO_MOVE_WINS);
}
// Compare the optimized one-move probe to full legal generation. Use
// independent reply generation for mate, including counter-checks and drops.
void compare_mate_probe() {
    uint32_t seed = 0x6e697761;
    int positions = 0, mates = 0, moves = 0;
    for (int game = 0; game < 24; ++game) {
        Board b;
        b.set_startpos();
        for (int turn = 0; turn < 160; ++turn) {
            MoveList candidates;
            generate_legal_moves(b, candidates);
            if (candidates.empty()) break;
            const auto key = b.hash();
            const auto size = b.history_.size();
            Move found = MOVE_NONE;
            const bool probe = find_mate_1ply(b, &found);
            EXPECT(key == b.hash() && size == b.history_.size());
            bool oracle = false, verified = false;
            for (Move m : candidates) {
                const bool check = move_gives_check(b, m);
                b.do_move(m);
                ++moves;
                EXPECT(check == b.in_check());
                if (b.in_check()) {
                    MoveList replies;
                    generate_legal_moves(b, replies);
                    if (replies.empty()) {
                        oracle = true;
                        verified |= (m == found);
                    }
                }
                b.undo_move(m);
            }
            EXPECT(probe == oracle && (!probe || verified));
            ++positions;
            mates += oracle;
            seed = seed * 1664525u + 1013904223u;
            b.do_move(candidates[seed % candidates.size()]);
            if (b.repetition_result() != RepetitionResult::NONE) break;
        }
    }
    EXPECT(positions > 2500 && mates > 0);
    std::cout << "Mate probes: " << positions << ", wins: " << mates
              << ", legal moves: " << moves << '\n';
}
int leaves(Board& b, int depth) {
    if (!depth) return 1;
    MoveList moves;
    generate_legal_moves(b,moves);
    const auto hash = b.hash();
    const auto us = b.side_to_move();
    int total = 0;
    for (Move m : moves) {
        EXPECT(is_move_legal(b,m,b.in_check()));
        b.do_move(m);
        EXPECT(hash != b.hash());
        EXPECT(!b.is_attacked(b.king_sq(us),~us));
        total += leaves(b,depth-1);
        b.undo_move(m);
        EXPECT(hash == b.hash());
    }
    return total;
}
}
int main(){
    Board b;
    b.set_startpos();
    EXPECT(leaves(b,3) == 25470);
    checks_and_drops();
    mate_search();
    compare_mate_probe();
    invalid_input();
    declaration();
    exchanges();
    repeated_positions();
    std::cout << "Failures: " << errors << '\n';
    return errors != 0;
}
