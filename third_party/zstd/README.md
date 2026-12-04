zstd 1.5.7 (https://github.com/facebook/zstd), decoder only. Used by `src/core/unpack.cpp`.

`zstddeclib.c` is what `build/single_file_libs/create_single_file_decoder.sh` makes from the release tarball
(`zstd-1.5.7.tar.gz`, SHA-256 `eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3`). `zstd.h` and `zstd_errors.h`
are copied from its `lib` folder. Nothing is changed by hand.

Licensed under BSD (`LICENSE`) or GPLv2 (`COPYING`), your choice.
