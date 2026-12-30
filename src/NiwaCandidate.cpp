// Local integration for the standalone shogiAI fork. No YaneuraOu headers or objects.
#include "NiwaEngine.h"
#include "board.hpp"
#include "eval.hpp"
#include "movegen.hpp"
#include "search.hpp"
#include "position_input.hpp"
#include <algorithm>
#include <array>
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

// A normal search can stop at the first mate and miss a shorter sequence.
// Check short forced mates separately, with no pruning of legal evasions or
// underpromotions. Keep the original PV if we cannot finish within its budget.
struct MateReview {
    static constexpr int maxPlies = 12;
    static constexpr int maxNodes = 100000;
    struct Path {
        std::array<Move, maxPlies> moves{};
        int size = 0;
    };
    Clock::time_point deadline;
    const std::vector<Move>& excluded;
    int nodes = 0;
    bool stopped = false;
    std::vector<MoveList> lists = std::vector<MoveList>(maxPlies);

    bool prove(Board& b, int ply, int remaining, bool attacking, Path& best) {
        if (nodes >= maxNodes || Clock::now() >= deadline) {
            stopped = true;
            return false;
        }
        ++nodes;
        if (b.repetition_result() != RepetitionResult::NONE || b.niwa_can_declare_win())
            return false;
        if (!attacking && !b.in_check()) return false;
        if (!remaining) return !attacking && is_checkmate(b);

        auto& moves = lists[ply];
        moves.size_ = 0;
        generate_legal_moves(b, moves);
        if (moves.empty()) return !attacking;
        for (Move m : moves) {
            if (!ply && std::find(excluded.begin(), excluded.end(), m) != excluded.end()) continue;
            if (attacking && !move_gives_check(b, m)) continue;
            Path child;
            b.do_move(m);
            const bool forced = prove(b, ply + 1, remaining - 1, !attacking, child);
            b.undo_move(m);
            if (stopped || (!attacking && !forced)) return false;
            if (!forced || (!attacking && child.size + 1 <= best.size)) continue;

            best.moves[0] = m;
            std::copy_n(child.moves.begin(), child.size, best.moves.begin() + 1);
            best.size = child.size + 1;
            if (attacking) {
                // At the root all shorter depths have already been tried.
                if (ply == 0 || best.size == 1) return true;
                // A shorter win must be at least two plies shorter. Defenders
                // instead keep the longest of the proven replies.
                remaining = best.size - 2;
            }
        }
        return best.size != 0;
    }

    void refine(Board& b, SearchInfo& info, Move& best) {
        const bool attacking = info.score_mate > 0;
        const int limit = std::min(maxPlies, std::abs(info.score_mate));
        for (int depth = attacking ? 1 : 2; depth <= limit && !stopped; depth += 2) {
            Path line;
            if (!prove(b, 0, depth, attacking, line) || !line.size) continue;
            SearchInfo candidate = info;
            candidate.pv.assign(line.moves.begin(), line.moves.begin() + line.size);
            candidate.score_mate = attacking ? line.size : -line.size;
            candidate.score_cp = (attacking ? 1 : -1) * (MATE_VALUE - line.size);
            bool mate = false;
            if (replay(b, candidate, candidate.pv.front(), mate) && mate) {
                info = std::move(candidate);
                best = info.pv.front();
            }
            break;
        }
        info.nodes += nodes;
    }
};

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
        const auto start = Clock::now();
        auto best = iterative_deepening_timed(b, {share,share},
            [&](const SearchInfo& line) { latest = line; }, {}, MAX_DEPTH, 0, seen);
        if (!best) break;
        bool mated = false;
        if (!replay(b, latest, best, mated)) {
            if (i) break;
            return "info string error no complete legal line\n";
        }
        const auto deadline = std::min(end, start + std::chrono::milliseconds(share));
        if (mated && std::abs(latest.score_mate) > 2 && Clock::now() < deadline) {
            MateReview{deadline, seen}.refine(b, latest, best);
            latest.time_ms = std::max(1, int(std::chrono::duration_cast<std::chrono::milliseconds>(
                Clock::now() - start).count()));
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
