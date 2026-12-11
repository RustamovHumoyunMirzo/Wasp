# Minimal host written in C: proves the C ABI is enough to drive the engine.
add_executable(HelloWasp main.c)
target_link_libraries(HelloWasp PRIVATE Wasp::CApi Wasp::CompileOptions)
set_target_properties(HelloWasp PROPERTIES FOLDER "Samples")
