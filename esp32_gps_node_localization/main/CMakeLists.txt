# GPS reader + 1-Wire slave, TinyGPSPlus is vendored in ../lib
idf_component_register(
    SRCS "main.cpp" "../lib/TinyGPSPlus/TinyGPS++.cpp"
    INCLUDE_DIRS "." "../lib/TinyGPSPlus" "../../common"
    REQUIRES esp_driver_uart esp_driver_gpio esp_timer esp_hw_support esp_rom)

# the vendored lib falls through a switch on purpose
set_source_files_properties("../lib/TinyGPSPlus/TinyGPS++.cpp" PROPERTIES COMPILE_OPTIONS "-Wno-implicit-fallthrough")
