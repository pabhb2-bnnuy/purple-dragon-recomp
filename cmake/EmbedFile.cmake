# Writes a header with the bytes of a file: cmake -D source=... -D header=... -D name=... -P this
file(READ ${source} bytes HEX)
string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
file(WRITE ${header} "#pragma once\n\ninline constexpr unsigned char ${name}[] = {${bytes}};\n")
