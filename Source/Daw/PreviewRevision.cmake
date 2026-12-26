execute_process(COMMAND "${GIT}" -C "${ROOT}" rev-parse HEAD
    OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GIT}" -C "${ROOT}" status --porcelain --untracked-files=no
    OUTPUT_VARIABLE changes OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
string(SUBSTRING "${revision}" 0 8 short)
if(changes)
    string(APPEND short "+")
    string(APPEND revision " (working changes)")
endif()
get_filename_component(folder "${STAMP}" DIRECTORY)
file(MAKE_DIRECTORY "${folder}")
file(CONFIGURE OUTPUT "${STAMP}" CONTENT "#define UDAW_PREVIEW_REVISION \"@short@\"\n" @ONLY)
file(CONFIGURE OUTPUT "${STAMP}.txt" CONTENT "uDAW Preview\n@revision@\n" @ONLY)
