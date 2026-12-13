#pragma once
// What tracks would cost a drive held whole from their models, from their headers (docs/STREAMING.md "Which tracks want
// a pack"):
//
//   open-ac --track-cost <track folder | install | content folder> [--max-picture <texels>]
//                                       a line a layout, every track's for a folder of them; pictures counted halved
//                                       until they fit, as a drive's --max-picture has them
//
// Not a drive: no window, nothing written.

namespace openac::app {

int track_cost_cli(int argc, char** argv);

} // namespace openac::app
