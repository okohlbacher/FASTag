# Writes the lines of SRC as C string literals, one per line, to DST (1.21:
# data/cli/removed-options.tsv compiled into FASTag; src/RemovedOptions.cpp).
# Run at build time: cmake -DSRC=<file> -DDST=<file> -P embed-lines.cmake.
# One short literal per line keeps MSVC's string-literal limits out of reach.
# The file is read whole (file(STRINGS) would split lines at ';').
file(READ "${SRC}" _text)
string(REPLACE "\r" "" _text "${_text}")
string(REPLACE "\\" "\\\\" _text "${_text}")
string(REPLACE "\"" "\\\"" _text "${_text}")
string(REPLACE "\t" "\\t" _text "${_text}")
string(REGEX REPLACE "\n$" "" _text "${_text}")
string(REPLACE "\n" "\",\n\"" _text "${_text}")
file(WRITE "${DST}.tmp" "// Generated from ${SRC} by cmake/embed-lines.cmake. Do not edit.\n\"${_text}\",\n")
file(COPY_FILE "${DST}.tmp" "${DST}" ONLY_IF_DIFFERENT)
file(REMOVE "${DST}.tmp")
