# Use the NAM libraries directly. Their upstream CMake projects build command-line tools.
FetchContent_Declare(NamCore
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG v0.6.2
    GIT_SHALLOW TRUE
    GIT_SUBMODULES ""
    SOURCE_SUBDIR sources-only)
FetchContent_Declare(NamAudioDSP
    GIT_REPOSITORY https://github.com/sdatkinson/AudioDSPTools.git
    GIT_TAG 95cd88d5fbb31e5470298659b10e6948c46ff001
    GIT_SUBMODULES ""
    SOURCE_SUBDIR sources-only)
FetchContent_Declare(NamEigen
    GIT_REPOSITORY https://gitlab.com/libeigen/eigen.git
    GIT_TAG 3.4.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR headers-only)
FetchContent_Declare(NamJson
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR license-only)
FetchContent_MakeAvailable(NamCore NamAudioDSP NamEigen NamJson)

# An object library keeps the model registrars even when their source files
# have no symbols referenced directly by the plug-in.
# Use a bounded cursor for the weight-loading constructors in the pinned core.
# Generate the adaptation outside the checkout to keep FetchContent sources intact.
set(udaw_nam_source "${CMAKE_CURRENT_BINARY_DIR}/nam-core")
file(GLOB_RECURSE nam_core_files CONFIGURE_DEPENDS RELATIVE "${namcore_SOURCE_DIR}/NAM"
    "${namcore_SOURCE_DIR}/NAM/*.cpp" "${namcore_SOURCE_DIR}/NAM/*.h")
set(NAM_CORE_SOURCES)
foreach(nam_file IN LISTS nam_core_files)
    set(upstream "${namcore_SOURCE_DIR}/NAM/${nam_file}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${upstream}")
    file(READ "${upstream}" nam_content)
    if(nam_content MATCHES "std::vector<float>::iterator")
        string(PREPEND nam_content "#include \"NamWeightCursor.h\"\n")
        string(REPLACE "std::vector<float>::iterator it = weights.begin();" "nam::WeightCursor it(weights);" nam_content "${nam_content}")
        string(REPLACE "std::vector<float>::iterator" "nam::WeightCursor" nam_content "${nam_content}")
        string(REPLACE "*(weights++)" "weights.next()" nam_content "${nam_content}")
        string(REPLACE "*(it++)" "it.next()" nam_content "${nam_content}")
        string(REPLACE "it != weights.end()" "!it.exhausted()" nam_content "${nam_content}")
        string(REPLACE "assert(it == weights.end());"
            "if (!it.exhausted()) throw std::runtime_error(\"Invalid LSTM weight count\");" nam_content "${nam_content}")
        string(REPLACE "if (weights[i] == *it)" "if (weights[i] == it.peek())" nam_content "${nam_content}")
    endif()
    # Syntactically valid JSON can still omit required keys. Use checked access
    # in the core parsers, including nested WaveNet configuration.
    string(REGEX REPLACE "(^|[^A-Za-z0-9_])(config|layer_config|layer1x1_config|head1x1_config|raw_config|model_json|lc|slim_cfg|hj|j)\\[(\"[A-Za-z_]+\")\\]"
        "\\1\\2.at(\\3)" nam_content "${nam_content}")
    file(CONFIGURE OUTPUT "${udaw_nam_source}/${nam_file}" CONTENT "${nam_content}" @ONLY)
    if(nam_file MATCHES "\\.cpp$")
        list(APPEND NAM_CORE_SOURCES "${udaw_nam_source}/${nam_file}")
    endif()
endforeach()
add_library(uDAWNamCore OBJECT ${NAM_CORE_SOURCES})
set_target_properties(uDAWNamCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(uDAWNamHeaders INTERFACE)
target_include_directories(uDAWNamHeaders SYSTEM INTERFACE "${udaw_nam_source}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/Inserts/NamLoader"
    "${namcore_SOURCE_DIR}/Dependencies/nlohmann" "${nameigen_SOURCE_DIR}" "${namaudiodsp_SOURCE_DIR}")
target_compile_definitions(uDAWNamHeaders INTERFACE NAM_SAMPLE_FLOAT EIGEN_MPL2_ONLY)
target_compile_features(uDAWNamHeaders INTERFACE cxx_std_20)
target_link_libraries(uDAWNamCore PRIVATE uDAWNamHeaders)
target_compile_definitions(uDAWNamCore PRIVATE NAM_ENABLE_A2_FAST)
if(WIN32)
    target_compile_definitions(uDAWNamCore PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
