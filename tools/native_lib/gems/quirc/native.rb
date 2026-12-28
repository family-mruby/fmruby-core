# What tools/native_lib/build_gem.rb makes the gem from
{
  name: "quirc",
  version: "0.1.0",
  license: "ISC",
  source: "https://github.com/dlbeer/quirc",
  # The library's own files: fetched, checked, never in this repository
  fetch: {
    url: "https://raw.githubusercontent.com/dlbeer/quirc/92ebeb5430247769c13c7836e6855fd75b75c850/",
    files: {
      "LICENSE" => "a70ef3ea032998eead2e2c7573a170a809eae08e3ca134611f707eda5932c8a9",
      "lib/decode.c" => "d4468c55ecd0d2f905a6813513708005e6d609ef0a3d32a17673313c7552a7c1",
      "lib/identify.c" => "adf6675f19dccbab1b247af8c873ca5c4a9ad6fcd6e7085a1f1f41f5509c5822",
      "lib/quirc.c" => "08bc9d3ff87c1a031b85b2f52f0847e54e92df3dd53f7bc19a2c515116a8ce7b",
      "lib/quirc.h" => "49660ea710add2d6f304a1323f53190f5a2bf34db4dd160d633db0c3f22bfba5",
      "lib/quirc_internal.h" => "75bfd30b544fc94f63fbc36ac968db528b861586dac9dc6d0250886935082272",
      "lib/version_db.c" => "ee2655eb87c698b61c70111a7d69150abb4c607907d5cbc9602ca918ead03df8"
    }
  },
  sources: %w[quirc_gem.c fetched/lib/decode.c fetched/lib/identify.c fetched/lib/quirc.c fetched/lib/version_db.c],
  # The boards have an FPU for float only
  defines: %w[QUIRC_FLOAT_TYPE=float QUIRC_USE_TGMATH],
  license_file: "fetched/LICENSE"
}
