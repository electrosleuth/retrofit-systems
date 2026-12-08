
idf_component_register(SRCS "git/libspeexdsp/mdf.c"
                            "git/libspeexdsp/preprocess.c"
                            "git/libspeexdsp/filterbank.c"
                            "git/libspeexdsp/fftwrap.c"
                            "git/libspeexdsp/smallft.c"
                            "git/libspeexdsp/kiss_fft.c"
                            "git/libspeexdsp/kiss_fftr.c"
                    INCLUDE_DIRS "." "git/include"
                    REQUIRES esp-dsp)

# for better AEC performance, define -DFLOATING_POINT and -DUSE_SMALLFT replacing the first 2 defines below.
# Audio quality is degraded a bit by using fixed point, but saves ~25% CPU load running on an ESP32
component_compile_options(
                        -DFIXED_POINT
                        -DUSE_KISS_FFT
                        -DHAVE_CONFIG_H
                        -DOVERRIDE_SPEEX_ALLOC
                        -DOVERRIDE_SPEEX_ALLOC_SCRATCH
                        -DOVERRIDE_SPEEX_REALLOC
                        -Wno-error=maybe-uninitialized
                        )

component_compile_options(-Ofast)
