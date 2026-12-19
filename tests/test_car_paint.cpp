// The cars' paint (docs/LIGHTING.md "Car paint"): its levels as text, and which material mirrors how.

#include "test_framework.h"

#include "openac/light/look.h"

using namespace openac;

TEST(car_paint_levels_as_text) {
    light::CarPaint p;
    CHECK(p.coat == 0.04f && p.own_place); // (true to life as made)
    CHECK(light::read_car_paint("coat=0.08,sun=2,own_place=0", p) && p.coat == 0.08f && p.sun == 2 && !p.own_place && p.metal == 1);
    const light::CarPaint was = p;
    CHECK(!light::read_car_paint("coat=0.1,nothing=1", p) && p == was);
    CHECK(!light::read_car_paint("coat=x", p) && !light::read_car_paint("coat", p) && !light::read_car_paint("sun=-1", p) && p == was);
    light::CarPaint back;
    CHECK(light::read_car_paint(light::car_paint_text(p), back) && back == p);
    CHECK(light::read_car_paint("coat=9", p) && p.coat == 1); // (held to its most)
}
