// Local integration for the standalone shogiAI fork. No YaneuraOu headers or objects.
#include "NiwaEngine.h"
#include "board.hpp"
#include "eval.hpp"
#include "movegen.hpp"
#include "search.hpp"
#include "position_input.hpp"
#include <algorithm>
#include <chrono>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
std::mutex session;
std::string model, reply;
// A mate score may only be shown if the whole continuation survives replay.
bool replay(Board b, const SearchInfo& si, Move best, bool& mate) {
    mate = false;
    if (si.pv.empty() || si.pv.front() != best) return false;
    for (const auto move : si.pv) {
        if (!move || !is_move_legal(b, move, b.in_check())) return false;
        b.do_move(move);
    }
    mate = si.score_is_mate && int(si.pv.size()) == std::abs(si.score_mate) && is_checkmate(b);
    return true;
}

const char* analyze(const char* path, const char* text, int ms, int count) {
    if (!path || path[0] != '/' || !text || !text[0])
        return "info string error invalid request\n";
    if (model.empty()) {
        Zobrist::init();
        set_num_threads(1);
        set_tt_size_mb(16);
        if (!niwa_load_eval(path)) return "info string error invalid 11mini model\n";
        prepare_eval_threads(1);
        search_clear_game_state();
        model = path;
    }
    if (model != path) return "info string error unexpected 11mini directory\n";
    Board b;
    std::istringstream input(text);
    if (!read_usi_position(b, input)) return "info string error invalid position\n";
    // A terminal repetition has no PV. Do not score perpetual check as mate,
    // or turn a draw into resignation by returning an artificial best move.
    switch (b.repetition_result()) {
        case RepetitionResult::DRAW: return "bestmove repetition\n";
        case RepetitionResult::SIDE_TO_MOVE_WINS: return "bestmove repetition-win\n";
        case RepetitionResult::SIDE_TO_MOVE_LOSES: return "bestmove repetition-loss\n";
        case RepetitionResult::NONE: break;
    }
    if (b.niwa_can_declare_win()) return "bestmove win\n";
    if (has_no_moves(b)) return "info depth 0 multipv 1 score mate -0 pv resign\nbestmove resign\n";
    const auto end = Clock::now() + std::chrono::milliseconds(std::clamp(ms, 1, 60000));
    count = std::clamp(count, 1, 10);
    std::vector<Move> seen;
    std::ostringstream out;
    for (int i = 0; i < count; ++i) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
        if (left <= 0 && i > 0) break;
        const int share = std::max(1, int(left) / (count - i));
        SearchInfo latest;
        const auto best = iterative_deepening_timed(b, {share,share},
            [&](const SearchInfo& line) { latest = line; }, {}, MAX_DEPTH, 0, seen);
        if (!best) break;
        bool mated = false;
        if (!replay(b, latest, best, mated)) {
            if (i) break;
            return "info string error no complete legal line\n";
        }
        seen.push_back(best);
        out << "info depth " << latest.depth << " multipv " << i+1;
        if (mated) out << " score mate " << latest.score_mate;
        else out << " score cp " << std::clamp(latest.score_cp * 100 / 90, -29000, 29000);
        out << " time " << latest.time_ms << " nodes " << latest.nodes << " pv";
        for (auto m : latest.pv) out << ' ' << move_to_usi(m);
        out << '\n';
    }
    if (seen.empty()) return "info string error no legal continuation\n";
    out << "bestmove " << move_to_usi(seen.front()) << '\n';
    reply = out.str();
    return reply.c_str();
}
} // namespace

extern "C" const char* niwa_search(const char* evalDir, const char* position, int ms, int multiPV) {
    try {
        std::lock_guard<std::mutex> lock(session);
        return analyze(evalDir, position, ms, multiPV);
    } catch (...) {
        return "info string error search failed\n";
    }
}
