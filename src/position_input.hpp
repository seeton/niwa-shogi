#pragma once
#include "movegen.hpp"
#include <istream>
#include <utility>

// Share validation between the command-line tester and the embedded entry point.
// Commit only after every move in a submitted line has been verified.
inline bool read_usi_position(Board& result, std::istream& in) {
    Board b;
    std::string token, sfen;
    if (!(in >> token)) return false;
    if (token == "startpos") {
        b.set_startpos();
    } else if (token == "sfen") {
        for (int i = 0; i < 4; ++i) {
            if (!(in >> token)) return false;
            if (i) sfen += ' ';
            sfen += token;
        }
        if (!b.parse_sfen(sfen) || b.king_sq(BLACK) == SQ_NONE || b.king_sq(WHITE) == SQ_NONE)
            return false;
    } else return false;
    if (in >> token) {
        if (token != "moves") return false;
        if (!(in >> token)) return false;
        do {
            const Move m = usi_to_move(token);
            if (!m || move_to_usi(m) != token || !is_move_legal(b, m, b.in_check())) return false;
            b.do_move(m);
        } while (in >> token);
    }
    result = std::move(b);
    return true;
}
