// From shogiAI:
// clang++ -std=c++17 -O3 -Isrc src/{board,movegen,eval}.cpp tests/niwa_eval.cpp -o /tmp/niwa_eval
// /tmp/niwa_eval ../../../engine/eval
#include "eval.hpp"
#include "movegen.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
#define REQUIRE(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

struct TempDir {
    fs::path path = fs::temp_directory_path() /
        ("niwa-eval-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TempDir() { REQUIRE(fs::create_directory(path)); }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};

static void toggle_byte(const fs::path& path) {
    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    file.seekg(1024);
    char byte;
    REQUIRE(file.get(byte));
    file.seekp(1024);
    REQUIRE(file.put(static_cast<char>(byte ^ 1)));
}

static void test_loader(const fs::path& dir) {
    TempDir temp;
    const auto nn = temp.path / "nn.bin";
    const auto progress = temp.path / "progress.bin";
    set_eval_dir(dir.string()); // An otherwise-valid discovery path must not rescue bad requests.
    REQUIRE(get_eval_family() == EvalFamily::SFNN_NNUE);
    prepare_eval_threads(1);
    Board start;
    start.set_startpos();
    REQUIRE(evaluate(start) == 39);
    auto reject = [](const std::string& path) {
        REQUIRE(!niwa_load_eval(path));
        REQUIRE(get_eval_family() == EvalFamily::MATERIAL_FALLBACK);
    };
    reject("");
    reject(dir.string() + std::string(1, '\0') + "/other");
    reject(temp.path.string());
    REQUIRE(evaluate(start) == 0); // previously prepared NNUE fast path is invalidated
    fs::copy_file(dir / "nn.bin", nn);
    reject(temp.path.string());
    set_eval_dir(temp.path.string());
    REQUIRE(get_eval_family() == EvalFamily::SFNN_NNUE); // original USI permits heuristic progress
    REQUIRE(eval_status_message().find("heuristic-fallback") != std::string::npos);
    // Without progress.bin the selected layer also depends on the move
    // number. The Zobrist hash by itself cannot identify a cached score.
    Board late;
    REQUIRE(late.parse_sfen("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 121"));
    REQUIRE(start.hash() == late.hash());
    REQUIRE(evaluate_progress_bucket(start) != evaluate_progress_bucket(late));
    REQUIRE(evaluate(start) != evaluate_full_reference(late));
    REQUIRE(evaluate(late) == evaluate_full_reference(late));
    REQUIRE(evaluate(start) == evaluate_full_reference(start));
    std::ofstream(progress, std::ios::binary).close();
    reject(temp.path.string());
    fs::copy_file(dir / "progress.bin", progress, fs::copy_options::overwrite_existing);
    toggle_byte(progress);
    reject(temp.path.string());
    toggle_byte(progress);
    toggle_byte(nn);
    reject(temp.path.string());
    toggle_byte(nn);
    REQUIRE(niwa_load_eval(temp.path.string()));
    fs::resize_file(nn, 0);
    reject(temp.path.string());
    set_fv_scale(48);
    const auto before = get_eval_config_epoch();
    REQUIRE(niwa_load_eval(dir.string() + "/"));
    REQUIRE(get_eval_config_epoch() != before);
    REQUIRE(get_fv_scale() == 24);
    REQUIRE(get_eval_family() == EvalFamily::SFNN_NNUE);
}

static void test_scores() {
    // Static scores in 11mini's native units, not the USI conversion to cp.
    // Includes promotion, capture, moving both kings and a bishop drop.
    prepare_eval_threads(1);
    Board b;
    b.set_startpos();
    REQUIRE(evaluate(b) == 39);
    std::istringstream moves(
        "2g2f 8c8d 7g7f 8d8e 8h7g 4a3b 6i7h 3c3d 7i8h 2b7g+ 8h7g 3a2b "
        "3i3h 2b3c 3g3f 7a7b 4g4f 6c6d 2f2e 7c7d 3h4g 7b6c 2i3g 6a5b "
        "4i4h 8a7c 9g9f 5a4b 5i6h 9c9d 1g1f 8b8a 1f1e 5c5d 4h5h 4c4d "
        "6g6f 4b5c B*2f 3b4c 4f4e 5c6b");
    for (std::string move; moves >> move;) {
        b.do_move(usi_to_move(move));
        REQUIRE(evaluate(b) == evaluate_full_reference(b));
    }
    REQUIRE(evaluate(b) == 61);
    REQUIRE(evaluate_progress_bucket(b) == 1);
    REQUIRE(b.parse_sfen("lr6l/3ksg3/2n2g1+R+P/p1ppp1p2/1pP6/PP1PS1P2/2S1P1b2/2G1G4/LNK2b2L b SN5Pn 71"));
    REQUIRE(evaluate_progress_bucket(b) == 2);
    REQUIRE(evaluate(b) == 190);
    REQUIRE(b.parse_sfen("+P7l/4g4/+N4g2+P/pn1Sp1p2/1G2ns3/P1SPN4/K1B1P4/3G1+pP2/L+r3+rk1L w BL6Ps2p 134"));
    REQUIRE(evaluate_progress_bucket(b) == 6);
    REQUIRE(evaluate(b) == 1450);
    REQUIRE(evaluate(b) == evaluate_full_reference(b));
}

static void test_skipped_plies() {
    clear_eval_caches();
    prepare_eval_threads(1);
    Board b;
    b.set_startpos();
    REQUIRE(evaluate(b) == 39);
    b.do_null_move();
    REQUIRE(evaluate(b) == evaluate_full_reference(b));
    b.do_move(usi_to_move("3c3d"));
    b.do_null_move();
    b.do_move(usi_to_move("5a4b"));
    // Replay across null moves and a king shift, with no intermediate
    // evaluations (as happens with TT hits or checks).
    REQUIRE(evaluate(b) == evaluate_full_reference(b));
    b.undo_move(usi_to_move("5a4b"));
    b.undo_null_move();
    REQUIRE(evaluate(b) == evaluate_full_reference(b));
    b.undo_move(usi_to_move("3c3d"));
    b.undo_null_move();
    b.do_move(usi_to_move("7g7f"));
    REQUIRE(evaluate(b) == evaluate_full_reference(b));

    // Check incremental sibling updates on a position with promotions,
    // captures, drops and king moves, alternating with the null-move path.
    REQUIRE(b.parse_sfen("lr6l/3ksg3/2n2g1+R+P/p1ppp1p2/1pP6/PP1PS1P2/2S1P1b2/2G1G4/LNK2b2L b SN5Pn 71"));
    REQUIRE(evaluate(b) == 190);
    MoveList moves;
    generate_legal_moves(b, moves);
    REQUIRE(!moves.empty());
    for (Move m : moves) {
        b.do_move(m);
        REQUIRE(evaluate(b) == evaluate_full_reference(b));
        if (!b.in_check()) {
            b.do_null_move();
            REQUIRE(evaluate(b) == evaluate_full_reference(b));
            b.undo_null_move();
        }
        b.undo_move(m);
    }
    REQUIRE(evaluate(b) == 190);
}

int main(int argc, char** argv) try {
    test_loader(fs::absolute(argc == 2 ? argv[1] : "../../../engine/eval"));
    test_scores();
    test_skipped_plies();
    std::cout << "11mini loader, static scores and incremental evaluation passed\n";
} catch (const std::exception& e) {
    std::cerr << "niwa_eval: " << e.what() << '\n';
    return 1;
}
