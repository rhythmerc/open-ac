#include "small_car.h"
#include "openac/sim/car_sim.h"
#include <iostream>
#include <cmath>
#include <cassert>
using namespace openac::sim;
int main() {
    const auto spec=read_car_spec(small_car_files(),"test");
    FlatGround ground;
    double previous = 1e9;
    for(int level:{0,30,60,100}) {
        CarSim car(spec,ground);
        Aids a; a.stability=level; a.abs=Aid::On; a.traction_control=Aid::Off;
        car.set_aids(a); car.place({0,0,0},{0,0,1},3);
        Controls c; c.auto_shift=false; c.select_gear=3;
        for(int i=0;i<500;i++) car.step(c);
        auto state=car.state(); state.velocity={-3.5,0,22}; state.angular_velocity={0,0.8,0};
        for(auto &w:state.wheels) w.omega=22/0.3;
        car.set_state(state); c.steer=-0.15;
        double max_beta=0, integral=0;
        for(int i=0;i<500;i++) {
            car.step(c);
            const auto& st=car.state();
            const auto r=st.rotation.matrix();
            const double beta=std::atan2(dot(st.velocity,r.column(0)),dot(st.velocity,r.column(2)));
            max_beta=std::max(max_beta,std::abs(beta));
            integral+=std::abs(beta)*CarSim::kStep;
        }
        assert(integral < previous); previous=integral;
        const auto &st=car.state();
        std::cout<<level<<"% yaw="<<st.angular_velocity.y<<" speed="<<car.speed()<<" maxBeta="<<max_beta<<" integralBeta="<<integral<<"\n";
    }
}
