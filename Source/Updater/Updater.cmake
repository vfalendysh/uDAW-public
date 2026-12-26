# Use the Windows .NET Framework compiler. Neither the SDK nor PowerShell
# is needed on listeners' machines. The test runner is never installed.
find_program(UDAW_CSC csc.exe PATHS "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319"
    NO_DEFAULT_PATH REQUIRED)
set(updateDir "${CMAKE_CURRENT_LIST_DIR}")
set(updateNames Manifest.cs Delivery.cs Installation.cs Program.cs)
set(updateSources ${updateNames})
list(TRANSFORM updateSources PREPEND "${updateDir}/")
set(updateFlags /nologo /optimize+ /platform:x64 /r:System.Web.Extensions.dll /r:System.IO.Compression.dll
    /r:System.IO.Compression.FileSystem.dll /r:System.Windows.Forms.dll)
set(updateHelper "${CMAKE_CURRENT_BINARY_DIR}/updater/uDAWUpdate.exe")
set(updateTests "${CMAKE_CURRENT_BINARY_DIR}/updater/uDAWUpdateTests.exe")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/updater")
# Framework csc expects Windows paths for its /out option.
file(TO_NATIVE_PATH "${updateHelper}" helperWindows)
file(TO_NATIVE_PATH "${updateTests}" testsWindows)
add_custom_command(OUTPUT "${updateHelper}"
    COMMAND "${UDAW_CSC}" ${updateFlags} /target:winexe "/out:${helperWindows}"
        /resource:ReleaseKey.xml,ReleaseKey.xml ${updateNames}
    WORKING_DIRECTORY "${updateDir}"
    DEPENDS ${updateSources} "${updateDir}/ReleaseKey.xml" "${updateDir}/Updater.cmake" VERBATIM)
add_custom_target(uDAWUpdate
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${updateHelper}" "$<TARGET_FILE_DIR:MyDaw>/uDAWUpdate.exe"
    DEPENDS "${updateHelper}" VERBATIM)
add_dependencies(MyDaw uDAWUpdate)
install(PROGRAMS "${updateHelper}" DESTINATION . COMPONENT uDAWPortable)
add_custom_command(OUTPUT "${updateTests}"
    COMMAND "${UDAW_CSC}" ${updateFlags} /target:exe /main:UDaw.Updates.Tests "/out:${testsWindows}"
        ${updateNames} Tests.cs
    WORKING_DIRECTORY "${updateDir}"
    DEPENDS ${updateSources} "${updateDir}/Tests.cs" "${updateDir}/Updater.cmake" VERBATIM)
add_custom_target(uDAWUpdateTests DEPENDS "${updateTests}")
add_dependencies(uDAWTests uDAWUpdateTests)
add_test(NAME MyDawSoftwareUpdates COMMAND "${updateTests}" "${CMAKE_CURRENT_SOURCE_DIR}/languages")
