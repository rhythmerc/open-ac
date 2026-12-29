#include "openac/sim/stability.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace openac::sim;
int main() {
    auto left_spin = [](int level) {return stability_brakes(level, 22, -3.5, 0.8, 0.1, 2.5, 1.25, 0.05,0.25,true,0);};
    auto right_spin = stability_brakes(100,22,3.5,-0.8,-0.1,2.5,1.25,-0.05,-0.25,true,0);
    assert((left_spin(0)==std::array<double,4>{}));
    assert(left_spin(100)[1]>0 && left_spin(100)[0]==0 && left_spin(100)[2]==0 && left_spin(100)[3]==0);
    assert(right_spin[0]>0 && right_spin[1]==0 && right_spin[2]==0 && right_spin[3]==0);
    assert(left_spin(50)[1] < left_spin(100)[1]);
    auto under = stability_brakes(100,20,0,0.1,0.10,2.5,1.1,0.20,0.03,true,0);
    assert(under[2]>0 && under[0]==0 && under[1]==0 && under[3]==0);
    assert((stability_brakes(100,22,0,0,0,2.5,1.25,0,0,true,0)==std::array<double,4>{}));
    assert((stability_brakes(100,22,3.5,-0.8,-0.1,2.5,1.25,0.05,0.25,false,0)==std::array<double,4>{}));
    assert((stability_brakes(100,22,3.5,-0.8,-0.1,2.5,1.25,0.05,0.25,true,1)==std::array<double,4>{}));
    std::vector<float> lut{0.05f,0.0625f,0.075f,0.09f,0.11f,0.135f,0.16f};
    assert(tc_threshold(0.075,lut,0)==0.075);
    assert(std::abs(tc_threshold(0.075,lut,1)-0.16)<1e-6);
    assert(std::abs(tc_threshold(0.075,lut,7)-0.05)<1e-6);
    for(int i=1;i<7;++i) assert(tc_threshold(0.075,lut,i)>tc_threshold(0.075,lut,i+1));
    std::cout<<"11 stability/TC checks passed\n";
}
