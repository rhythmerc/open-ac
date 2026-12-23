#pragma once
// The headset drive's shaders built ahead of it, while the launcher is up (docs/LAUNCHER.md "Building shaders"): the GPU's
// driver takes some seconds over each set of them, and keeps nothing between runs. Built on a thread and a device of their
// own into the file the drive's device reads its pipelines from (GpuOptions::pipeline_cache). Once: again only after an
// update that changes the shaders, or the GPU's driver.

#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace openac::app {

// The file on the Quest, in the app's own storage; empty elsewhere (a PC's drivers keep their own).
std::string shader_cache_file();

class ShaderBuilder {
public:
    ShaderBuilder();
    ~ShaderBuilder(); // (stopped: at the pipeline being made)
    void start(const std::string& file, int msaa, bool filmic); // the player's samples a pixel and Tonemapping
    bool building() const; // (false while it finds that nothing is to be built, once done, and where it cannot)
    bool busy() const;     // its device still open: a drive started now would write the same file
    float share() const;   // 0..1

private:
    struct State;
    std::unique_ptr<State> s_;
    std::thread thread_;
};

} // namespace openac::app
