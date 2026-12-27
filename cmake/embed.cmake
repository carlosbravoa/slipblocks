# Writes the level pack as C++: cmake -DIN=levels.txt -DOUT=pack.cpp -P embed.cmake
file(READ "${IN}" text)
string(REPLACE "\nend\n" "\nend\n)~\",\n    R\"~(" text "${text}") # one literal per level
file(WRITE "${OUT}" "#include \"pack.hpp\"\nstatic const char* const kParts[] = {\n    R\"~(${text})~\"};\nstd::string packText() { std::string s; for (auto p : kParts) s += p; return s; }\n")
