#pragma once

#include <cstdio>
#include <string_view>

// CTest runs one case per process. During development the same entry point
// accepts a list of independent cases, each with a fresh local fixture.
template<class Scenario>
int atomic_main(int argc,char** argv,Scenario run) {
    if (argc==2) return run(argv[1]) ? 0 : 1;
    if (argc<3 || std::string_view{argv[1]}!="--batch") return 2;
    for (int i=2;i<argc;++i) {
        std::fprintf(stderr,"running %s\n",argv[i]);
        if (!run(argv[i])) return 1;
    }
    std::printf("passed %d\n",argc-2);
    return 0;
}
