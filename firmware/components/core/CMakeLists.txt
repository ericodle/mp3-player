idf_component_register(
    SRC_DIRS "src"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "third_party"
    REQUIRES lvgl__lvgl
    PRIV_REQUIRES heap)
# minimp3 is hot code: always build it for speed.
set_source_files_properties(src/mp3file.c PROPERTIES COMPILE_OPTIONS "-O3")
