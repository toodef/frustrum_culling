cmake_minimum_required(VERSION 3.20)
project(frustrum_culling_cpp CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W3)
else()
  add_compile_options(-Wall -Wextra -O2 -Wno-cast-function-type)
endif()

add_executable(frustrum_culling_cpp
  src/main.cpp
  src/app.cpp
  src/renderer.cpp
  src/scene.cpp
  src/text.cpp
  src/png.cpp
  src/gl_loader.cpp
  src/shaders.cpp
  src/selftest.cpp
)

# opengl32 gives wglGetProcAddress + the GL 1.1 entry points; everything newer
# is resolved at runtime by our own loader.
target_link_libraries(frustrum_culling_cpp opengl32 gdi32 user32)
