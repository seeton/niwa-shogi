#include "NiwaEngine.h"
#include <iostream>
#include <string>
#include <set>
#include <sstream>
#include <stdexcept>
#define EXPECT(e) do { if (!(e)) throw std::runtime_error(#e); } while (false)
int main(int argc,char** argv) {
    if (argc != 2) return 2;
    const char* start = "sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1";
    auto analyze = [&](const std::string& s,int n=1) { return std::string(niwa_search(argv[1],s.c_str(),150,n)); };
    EXPECT(std::string(niwa_search("/invalid", start, 10, 1)).find("error")!=std::string::npos);
    EXPECT(analyze("sfen bad").find("error")!=std::string::npos);
    EXPECT(analyze(std::string(start)+" moves 7g7e").find("error")!=std::string::npos);
    const std::string cycle = " 5i6h 5a6b 6h5i 6b5a";
    EXPECT(analyze(std::string(start)+" moves"+cycle+cycle+cycle)=="bestmove repetition\n");
    EXPECT(analyze("sfen +R+BSSGG3/LLLL5/4K4/9/9/9/9/9/4k4 b RB 1")=="bestmove win\n");
    for(int k=0;k<2;k++) {
        std::string reply=analyze(start);
        std::istringstream line(reply.substr(reply.find(" pv ")+4));
        std::string a,b,c;line>>a>>b>>c;
        EXPECT(!c.empty() && b!="bestmove" && c!="bestmove");
        std::cout<<reply;
    }
    auto alt=analyze(std::string(start)+" moves 7g7f 3c3d",3);
    std::set<std::string> options;
    std::istringstream lines(alt);std::string row;
    while (std::getline(lines,row)) {
        auto i=row.find(" pv ");
        if (i!=std::string::npos) options.insert(row.substr(i+4,row.find(" ",i+4)-i-4));
    }
    EXPECT(options.size()==3);
    EXPECT(analyze("sfen 3lkl3/3p1p3/4S4/9/9/9/9/9/4K4 b G 1").find("score mate 1 ")!=std::string::npos);
    const char* mate3="sfen 4k3+B/R1p1g1g2/2n1p3p/2N6/2K3Pp1/1P7/+l4P2P/L2pP4/1NG4NL b RBG4SL8P 1";
    for(int k=0;k<2;k++){
        const auto pv=analyze(mate3);
        std::cout<<pv;
        EXPECT(pv.find("score mate 3 ")!=std::string::npos);
        auto pos=pv.find(" pv ");
        EXPECT(pos!=std::string::npos);
        auto moves=pv.substr(pos+4,pv.find('\n',pos)-pos-4);
        EXPECT(analyze(std::string(mate3)+" moves "+moves).find("bestmove resign")!=std::string::npos);
    }
    // Multiple blocking pieces all delay mate by six plies. Refinement must
    // respect the excluded first moves and return a complete PV in each row.
    const std::string checked = "sfen l8/2R1k4/5p3/p1pG3p1/1p2p+B3/P4PP2/1PGPPS3/3K1G1+n1/L4L2+r w GPb3s3nl5p 1";
    std::istringstream mates(niwa_search(argv[1],checked.c_str(),600,2));
    options.clear();
    std::string first;
    while (std::getline(mates,row)) {
        auto pos = row.find(" pv ");
        if (pos == std::string::npos) break;
        EXPECT(row.find("score mate -6 ") != std::string::npos);
        auto moves = row.substr(pos+4);
        auto block = moves.substr(0,moves.find(' '));
        if (options.empty()) first = block;
        EXPECT(options.insert(block).second);
        EXPECT(analyze(checked+" moves "+moves).find("bestmove resign") != std::string::npos);
    }
    EXPECT(options.size()==2 && row=="bestmove "+first);
    EXPECT(analyze(checked+" moves P*6b").find("score mate 5 ")!=std::string::npos);
    std::cout<<"Niwa bridge OK\n";
}
