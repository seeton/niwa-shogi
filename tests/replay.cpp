// Replay archived measurements without an evaluation network or external tools.
#include "position_input.hpp"
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

static void require(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
}

static void play(Board& b, const std::string& usi) {
    const auto move = usi_to_move(usi);
    require(move && move_to_usi(move) == usi && is_move_legal(b, move, b.in_check()),
            "illegal move " + usi);
    b.do_move(move);
}

static void variations(const std::string& dir, const std::string& name) {
    std::ifstream inputs(dir + "/48.usi"), results(dir + "/results/" + name + ".txt");
    std::string line, row, usi;
    int count = 0;
    while (std::getline(inputs, line)) {
        std::istringstream position(line);
        Board b;
        require(read_usi_position(b, position), "invalid position");
        require(bool(std::getline(results, row)), "missing PV");
        std::istringstream result(row);
        std::array<long long, 11> stats{};
        for (auto& n : stats) require(bool(result >> n), "invalid metrics");
        int n = 0;
        while (result >> usi) {
            play(b, usi);
            ++n;
        }
        require(n && (!stats[5] || (std::abs(stats[5]) == n && is_checkmate(b))),
                "incomplete PV");
        ++count;
    }
    require(count == 48 && !std::getline(results, row), "wrong result count");
}

static void games(const std::string& dir, const std::string& file, int expected, bool frozen) {
    std::ifstream games(dir + "/results/" + file);
    std::ifstream openings(dir + "/openings-50.usi");
    std::string line, reason, usi, opening, sequence;
    std::set<std::string> starts;
    int count = 0, wins = 0, losses = 0;
    while (std::getline(games, line)) {
        std::istringstream row(line);
        char black, winner;
        int opening_length;
        require(bool(row >> black >> winner >> reason >> opening_length), "missing header");
        require(black == (count % 2 ? 'K' : 'Y'), "wrong colour");
        Board b;
        b.set_startpos();
        int ply = 0;
        std::string prefix;
        while (row >> usi) {
            require(b.repetition_result() == RepetitionResult::NONE, "move after repetition");
            play(b, usi);
            if (ply < opening_length) prefix += (ply ? " " : "") + usi;
            if (++ply == opening_length) {
                if (count % 2) require(sequence == prefix && opening == b.to_sfen(), "mismatched pair");
                else {
                    if (frozen) {
                        require(bool(std::getline(openings, sequence)) && prefix == sequence,
                                "unexpected opening");
                        require(!b.in_check(), "opening ends in check");
                    } else sequence = prefix;
                    opening = b.to_sfen();
                    require(starts.insert(opening.substr(0, opening.rfind(' '))).second,
                            "repeated opening");
                }
            }
        }
        require(opening_length > 0 && ply >= opening_length && ply <= opening_length + 200,
                "invalid game length");
        const char white = black == 'K' ? 'Y' : 'K';
        const char mover = ply % 2 ? white : black;
        const char opponent = ply % 2 ? black : white;
        if (reason == "resign" || reason == "mate") {
            if (reason == "mate") require(ply == opening_length + 200, "early limit mate");
            require(is_checkmate(b) && winner == opponent, "bad mate");
        } else if (reason == "win") {
            require(b.niwa_can_declare_win() && winner == mover, "bad declaration");
        } else if (reason == "perpetual-check") {
            auto result = b.repetition_result();
            require((result == RepetitionResult::SIDE_TO_MOVE_WINS && winner == mover) ||
                    (result == RepetitionResult::SIDE_TO_MOVE_LOSES && winner == opponent),
                    "bad perpetual check");
        } else if (reason == "repetition") {
            require(winner == '-' && b.repetition_result() == RepetitionResult::DRAW, "bad draw");
        } else {
            require(reason == "limit" && winner == '-' && ply == opening_length + 200 &&
                    b.repetition_result() == RepetitionResult::NONE && !has_no_moves(b),
                    "bad limit");
        }
        wins += winner == 'K';
        losses += winner == 'Y';
        ++count;
    }
    require(count == expected && (!frozen || !std::getline(openings, line)), "wrong game count");
    std::cout << count << " games, W " << wins << " L " << losses << " D " << count - wins - losses << '\n';
}

int main(int argc, char** argv) try {
    require(argc == 2, "supply the bench directory");
    Zobrist::init();
    variations(argv[1], "build-10");
    variations(argv[1], "build-11");
    games(argv[1], "games.usi", 32, false);
    games(argv[1], "games-100.usi", 100, true);
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
