// stb_vorbis's implementation (engine/revisited-engine/third_party/stb, Sean Barrett's, public domain or MIT): the
// engine's music files (audio/music_file.cpp) declare it and leave it to the program. open-ac decodes the wipers'
// recordings with it (sound/wiper_sound.h). Built as music_file.cpp declares it: no stdio, no push-data API.
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "stb_vorbis.c"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif
