idf_component_register(SRCS "AudioFFT.cpp"
    INCLUDE_DIRS ".")

component_compile_options(-std=gnu++17 -Ofast)