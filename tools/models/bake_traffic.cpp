// Link against forza_game, then pass the asset root and output filename.
#include "traffic.hpp"
#include <iostream>
int main(int argc,char** argv){
    if(argc!=3){std::cerr<<"usage: bake_traffic ASSET_ROOT OUTPUT_FILE\n";return 2;}
    fz::TrafficFleet::bake(argv[1],argv[2]);
}
