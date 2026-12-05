#include "openac/feel/measure.h"

#include "openac/feel/test_signal.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace openac::feel {

namespace {

constexpr double kGap = 0.7; // s between steps of a kind

std::vector<float> rendered(const TestSignal& s, double rate) {
    std::vector<float> out(static_cast<size_t>(std::max<long long>(length(s, rate), 0)));
    if (!out.empty()) render(s, rate, 0, out.data(), int(out.size()));
    return out;
}

} // namespace

std::vector<MeasureStep> measure_sequence(double rate, const std::vector<float>& fitted) {
    std::vector<MeasureStep> steps;
    double at = 0.5;
    const auto add = [&](MeasureStep s, double after) {
        s.at = at;
        steps.push_back(std::move(s));
        at += after;
    };
    MeasureStep sweep;
    {
        TestSignal s;
        s.kind = TestSignal::Kind::Sweep, s.hz = 30, s.to_hz = 900, s.amplitude = 0.5f, s.seconds = 1;
        sweep.samples = rendered(s, rate), sweep.what = "sweep 30-900 Hz 1 s at 0.5";
    }
    add(sweep, 2.0);
    for (int i = 0; i < 3; ++i) {
        MeasureStep impulse;
        impulse.samples.assign(static_cast<size_t>(std::max(1.0, rate * 0.05)), 0.0f);
        impulse.samples[0] = 1;
        impulse.what = "impulse at 1";
        add(impulse, kGap);
    }
    at += 0.4;
    const auto click = [&](float amplitude, float sharpness) {
        MeasureStep c;
        c.kind = MeasureStep::Kind::Click, c.amplitude = amplitude, c.sharpness = sharpness;
        char name[64];
        std::snprintf(name, sizeof name, "parametric click sharpness %.1f at %.1f", double(sharpness), double(amplitude));
        c.what = name;
        add(c, kGap);
    };
    for (float sharpness : {0.0f, 0.5f, 1.0f})
        for (int i = 0; i < 3; ++i) click(1, sharpness);
    for (int i = 0; i < 3; ++i) click(0.5f, 0.5f);
    for (bool struck : {true, false})
        for (int i = 0; i < 3; ++i) {
            TestSignal s;
            s.kind = TestSignal::Kind::Clicks, s.hz = 80, s.click_cycles = 1, s.amplitude = 1, s.click_struck = struck;
            s.seconds = 1.0f / 80;
            MeasureStep w;
            w.samples = rendered(s, rate), w.what = struck ? "waveform click struck 80 Hz 1 cycle at 1" : "waveform click swelling 80 Hz 1 cycle at 1";
            add(w, kGap);
        }
    for (float amplitude : {0.5f, 1.0f}) {
        TestSignal s;
        s.hz = 80, s.amplitude = amplitude, s.seconds = 0.5f;
        MeasureStep w;
        w.samples = rendered(s, rate);
        char name[64];
        std::snprintf(name, sizeof name, "waveform tone 80 Hz 0.5 s at %.1f", double(amplitude));
        w.what = name;
        add(w, 0.8);
        MeasureStep p;
        p.kind = MeasureStep::Kind::Tone, p.hz = 80, p.amplitude = amplitude, p.seconds = 0.5f;
        std::snprintf(name, sizeof name, "parametric tone 80 Hz 0.5 s at %.1f", double(amplitude));
        p.what = name;
        add(p, 0.8);
    }
    if (!fitted.empty())
        for (int i = 0; i < 3; ++i) {
            MeasureStep f;
            f.samples = fitted, f.what = "fitted click";
            add(f, kGap);
        }
    return steps;
}

std::vector<MeasureStep> mix_sequence(double rate) {
    std::vector<MeasureStep> steps;
    double at = 0.5;
    const auto add = [&](MeasureStep s, double after) {
        s.at = at;
        steps.push_back(std::move(s));
        at += after;
    };
    for (int i = 0; i < 3; ++i) {
        MeasureStep c;
        c.kind = MeasureStep::Kind::Click, c.amplitude = 1, c.sharpness = 0.5f;
        c.what = "parametric click sharpness 0.5 at 1.0";
        add(c, kGap);
    }
    at += 0.4;
    TestSignal tone;
    tone.hz = 250, tone.amplitude = 0.3f, tone.seconds = 1.5f;
    MeasureStep alone;
    alone.samples = rendered(tone, rate), alone.seconds = tone.seconds, alone.what = "waveform tone 250 Hz 1.5 s at 0.3";
    add(alone, 2.3);
    for (bool second : {false, true})
        for (bool streamed : {false, true})
            for (int i = 0; i < 2; ++i) {
                MeasureStep m;
                m.kind = MeasureStep::Kind::Mixed, m.samples = alone.samples, m.seconds = tone.seconds;
                m.amplitude = 1, m.sharpness = 0.5f, m.clicks = {0.5, 1.0};
                m.streamed = streamed, m.second = second;
                m.what = std::string("mixed: tone ") + (streamed ? "streamed" : "at once") + ", clicks on " +
                         (second ? "a second output" : "the same output");
                add(m, 2.3);
            }
    return steps;
}

double measure_length(const std::vector<MeasureStep>& steps) {
    double end = 0;
    for (const MeasureStep& s : steps) end = std::max(end, s.at + std::max(0.6, double(s.seconds)));
    return end;
}

std::vector<float> read_waveform(const std::string& text, double& rate) {
    std::vector<double> values;
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c == '#') {
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        char* end = nullptr;
        const double v = std::strtod(text.c_str() + i, &end);
        if (end == text.c_str() + i || !std::isfinite(v)) return {};
        values.push_back(v);
        i = size_t(end - text.c_str());
    }
    if (values.size() < 2 || values[0] <= 0) return {};
    rate = values[0];
    std::vector<float> out;
    for (size_t i = 1; i < values.size(); ++i) out.push_back(float(std::clamp(values[i], -1.0, 1.0)));
    return out;
}

} // namespace openac::feel
