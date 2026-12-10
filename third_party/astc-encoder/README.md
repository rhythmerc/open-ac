# astc-encoder

Arm's ASTC encoder and decoder, the library only (`Source/astcenc_*`, without its command-line tool), from
https://github.com/ARM-software/astc-encoder at tag 5.3.0, unchanged. Apache License 2.0 (LICENSE.txt).

open-ac uses it to store a track pack's pictures as ASTC for the Quest (docs/STREAMING.md), and to read them back where
the GPU cannot sample ASTC.
