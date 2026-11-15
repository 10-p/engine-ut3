# Writes the file that tells a page's engine when it was linked (Source/Launch/CMakeLists.txt runs this before
# every link of the page's module; the engine logs "Engine built <time>").
string(TIMESTAMP _NOW "%Y-%m-%d %H:%M:%S UTC" UTC)
file(WRITE "${OUT}" "Module['ut3BuildStamp']='${_NOW}';\n")
