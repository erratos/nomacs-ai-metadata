# nomacs for Windows comes without the import library (.lib) that MSVC needs to link with its DLL:
# it is made from the list of the functions the DLL exports.

function(write_def exports def_file)
    # "        12    B 00012340 ?name@@...", sometimes followed by " = ..."
    string(REGEX MATCHALL "\n +[0-9]+ +[0-9A-F]+ +[0-9A-F]+ +[^ \r\n]+" lines "${exports}")
    list(LENGTH lines count)
    if(count EQUAL 0)
        message(FATAL_ERROR "No exported function found")
    endif()
    list(TRANSFORM lines REPLACE "^.* " "    ")
    list(JOIN lines "\n" names)
    file(WRITE "${def_file}" "LIBRARY nomacsCore\nEXPORTS\n${names}\n")
    message(STATUS "Exported by nomacsCore.dll: ${count} functions")
endfunction()

function(make_import_library dll lib)
    get_filename_component(tools "${CMAKE_LINKER}" DIRECTORY)
    find_program(DUMPBIN dumpbin HINTS "${tools}" REQUIRED)
    find_program(LIB_TOOL lib HINTS "${tools}" REQUIRED)
    execute_process(COMMAND "${DUMPBIN}" /nologo /exports "${dll}" OUTPUT_VARIABLE exports COMMAND_ERROR_IS_FATAL ANY)
    write_def("${exports}" "${lib}.def")
    execute_process(
        COMMAND "${LIB_TOOL}" /nologo "/def:${lib}.def" /machine:x64 "/out:${lib}"
        OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY
    )
endfunction()
