## Glad (needed for OpenGL3 backends: GLFW or EGL)
if(POLYSCOPE_BACKEND_OPENGL3_GLFW OR (POLYSCOPE_BACKEND_OPENGL3_EGL AND NOT APPLE))
  if(NOT TARGET glad)
    add_subdirectory(glad)
  endif()
endif()

if("${POLYSCOPE_BACKEND_OPENGL3_GLFW}")
  ## GLFW
  if(NOT TARGET glfw)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

    # Compile with GLFW Wayland support only if Wayland packages are system-installed
    if(UNIX AND NOT APPLE AND NOT DEFINED GLFW_BUILD_WAYLAND)
      find_program(_POLYSCOPE_WAYLAND_SCANNER NAMES wayland-scanner)
      find_package(PkgConfig QUIET)
      if(PkgConfig_FOUND)
        pkg_check_modules(_POLYSCOPE_WAYLAND QUIET
          wayland-client>=0.2.7
          wayland-cursor>=0.2.7
          wayland-egl>=0.2.7
          xkbcommon>=0.5.0)
      endif()
      if(NOT _POLYSCOPE_WAYLAND_SCANNER OR NOT _POLYSCOPE_WAYLAND_FOUND)
        message(STATUS "Polyscope: Wayland dev packages not found; disabling GLFW_BUILD_WAYLAND (using X11 only)")
        set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
      endif()
    endif()
    
    add_subdirectory(glfw)
  endif()
endif()

## glm
if(NOT TARGET glm::glm)
  add_subdirectory(glm)
  target_compile_definitions(glm INTERFACE GLM_ENABLE_EXPERIMENTAL)
  set_target_properties(glm PROPERTIES LINKER_LANGUAGE CXX)
endif()

## IconFontCppHeaders
if(NOT TARGET IconFontCppHeaders)
  add_subdirectory(IconFontCppHeaders)
endif()

## Imgui
if(NOT TARGET imgui)
  add_subdirectory(imgui)
endif()

## Json
if(NOT TARGET nlohmann_json::nlohmann_json)
  add_subdirectory(json)
endif()

## MarchingCube
if(NOT TARGET MarchingCube::MarchingCube)
  add_subdirectory(MarchingCubeCpp)
endif()

## stb
if(NOT TARGET stb)
  add_subdirectory(stb)
endif()
