#pragma once
// The headset drive's shaders built ahead of it, while the launcher is up (docs/LAUNCHER.md "Building shaders"): the GPU's
// driver takes some seconds over each set of them, and keeps nothing between runs. Built on a thread and a device of their
// own, as one of the launcher's Jobs, into the file the drive's device reads its pipelines from (GpuOptions::pipeline_cache). Once: again only after an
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
    // Whether they are to be built: not when the file holds them already, or there is none.
    static bool wanted(const std::string& file, int msaa, bool filmic);
    void start(const std::string& file, int msaa, bool filmic); // the player's samples a pixel and Tonemapping
    bool busy() const;     // its device still open: a drive started now would write the same file
    bool built() const;    // (once not busy) all of them; false: it could not, or was stopped
    float share() const;   // 0..1

private:
    struct State;
    std::unique_ptr<State> s_;
    std::thread thread_;
};

} // namespace openac::app
