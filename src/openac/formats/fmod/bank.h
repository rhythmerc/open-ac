#pragma once
// An FMOD Studio bank (a car's `sfx/<car>.bank`, the game's `content/sfx/common.bank`) as built by FMOD Studio 1.08:
// its RIFF tree, its samples (the FSB5 in its `SND ` chunk) and which of the project's audio files each sample is
// (`WAV ` chunks). docs/formats/fmod_bank.md.

#include "base/bytes.h"

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openac::fmod {

// A GUID as FMOD stores it (Windows' byte order: the first three fields little-endian) and as GUIDs.txt writes it.
struct Guid {
    std::array<gt3r::u8, 16> bytes{};
    static std::optional<Guid> parse(std::string_view text); // "{d1cd7211-834d-4f6c-8b03-5bca57d0e346}", braces optional
    static Guid at(gt3r::ByteSpan data, size_t offset);      // 16 bytes as stored
    std::string str() const;                                 // the text form, braces and lower case
    bool operator==(const Guid&) const = default;
};
struct GuidHash {
    size_t operator()(const Guid& g) const;
};

// One chunk: a plain chunk's payload, or a RIFF / LIST with its type and children.
struct Chunk {
    std::string id;   // "RIFF", "LIST" or the chunk's own four letters
    std::string type; // a RIFF's or LIST's four letters ("FEV ", "PROJ", "EVNT", ...); empty for a plain chunk
    size_t offset = 0, size = 0; // the payload (after the list type for a RIFF / LIST), in the bank's bytes
    std::vector<Chunk> children;
    // The first child that is this plain chunk or a list of this type; null when none.
    const Chunk* child(std::string_view id_or_type) const;
};

struct Sample {
    std::string name;      // the audio file's name without its folder or extension ("500ss_idle")
    int rate = 0;          // Hz (0: a rate code not read)
    int channels = 0;      // 1 or 2 (interleaved; 0: a channel code not read)
    gt3r::u32 frames = 0;  // per channel
    std::optional<std::array<gt3r::u32, 2>> loop; // its own loop region (first and last frame), when it has one
    size_t offset = 0, size = 0; // its PCM in the bank's bytes
};

struct Bank {
    gt3r::Bytes bytes;
    Chunk root;              // the RIFF "FEV "
    int codec = 0;           // the FSB5's: 2 is 16-bit PCM, the only one read
    std::vector<Sample> samples;
    // The project's audio files (their GUIDs) and the sample each is.
    std::vector<std::pair<Guid, gt3r::u32>> audio_files;

    // A sample's frames, interleaved; empty when the codec is not 16-bit PCM.
    std::vector<gt3r::s16> pcm(const Sample& s) const;
    const Sample* sample_of(const Guid& audio_file) const;
};

// None (and the reason in `error`) when the bytes are not such a bank.
std::optional<Bank> parse_bank(gt3r::Bytes bytes, std::string* error = nullptr);
std::optional<Bank> read_bank(const std::string& path, std::string* error = nullptr);

// GUIDs.txt: each line a GUID and a path ("event:/cars/abarth500/engine_int", "bank:/abarth500", "bus:/...").
std::vector<std::pair<Guid, std::string>> parse_guids(std::string_view text);

} // namespace openac::fmod
