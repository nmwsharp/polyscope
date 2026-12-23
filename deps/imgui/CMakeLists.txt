cmake_minimum_required(VERSION 3.5...3.22)

# Maybe stop from CMAKEing in the wrong place
if (CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR "Source and build directories cannot be the same. Go use the /build directory.")
endif()


# Append Wno-error to avoid compiling imgui with Werror; imgui seems to trigger lots of warnings
if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang" OR "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
  SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-error")

  # apparently, this stronger command is needed to accomplish the same in Clang
  if ("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")
    SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-everything")
  endif()
endif()
  
# imgui sources
list(APPEND SRCS 
        imgui/imgui.cpp 
        imgui/imgui_draw.cpp 
        imgui/imgui_tables.cpp 
        imgui/imgui_widgets.cpp 
        imgui/imgui_demo.cpp 
)

# implot sources
list(APPEND SRCS 
        implot/implot.cpp
        implot/implot_items.cpp
    )

# imguizmo sources
list(APPEND SRCS 
        ImGuizmo/src/ImGuizmo.cpp
    )

# ImGuiFileDialog sources
list(APPEND SRCS
        ImGuiFileDialog/ImGuiFileDialog.cpp
    )


# Add per-backend sources
if("${POLYSCOPE_BACKEND_OPENGL3_GLFW}")

  list(APPEND SRCS 
        imgui/backends/imgui_impl_opengl3.cpp
        imgui/backends/imgui_impl_glfw.cpp
      )
endif()
if("${POLYSCOPE_BACKEND_OPENGL3_EGL}")
  # this backend supports linux only

  list(APPEND SRCS 
          imgui/backends/imgui_impl_opengl3.cpp
      )
endif()
if("${POLYSCOPE_BACKEND_OPENGL_MOCK}")

  list(APPEND SRCS 
        imgui/backends/imgui_impl_null.cpp
      )
endif()


add_library(imgui ${SRCS})
target_compile_features(imgui PUBLIC cxx_std_11)
set_target_properties(imgui PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/config")
target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ImGuiFileDialog/")
target_link_libraries(imgui PUBLIC IconFontCppHeaders)
target_compile_definitions(imgui PUBLIC CUSTOM_IMGUIFILEDIALOG_CONFIG="polyscope_imgui_file_dialog_config.h")

# Per-backend settings
if("${POLYSCOPE_BACKEND_OPENGL3_GLFW}")

  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/imgui/")
  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/custom_backends/")
  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/implot/")
  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ImGuizmo/src/")
  target_include_directories(imgui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../glad/include/")
  target_link_libraries(imgui PRIVATE glfw)

  if(APPLE)
      # On macOS, get openGL & friends from Frameworks; do not use GLAD at all

      add_definitions(-DGLFW_INCLUDE_GLCOREARB)

      # NOTE: This code is essentially duplicated here and in polyscope/src/CMakeLists.txt

      # Apple is playing hardball and deprecating openGL... we'll cross that bridge when we come to it
      # Silence warnings about openGL deprecation
      add_definitions(-DGL_SILENCE_DEPRECATION)
      find_library(opengl_library OpenGL)
      target_link_libraries(imgui PRIVATE ${opengl_library})
  else()
      # On Windows/Linux, use the glad openGL loader

      add_definitions(-DIMGUI_IMPL_OPENGL_LOADER_GLAD)
      target_link_libraries(imgui PRIVATE glad)
  endif()
endif()

if("${POLYSCOPE_BACKEND_OPENGL3_EGL}")
  # this backend supports linux only

  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/imgui/")
  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/implot/")
  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ImGuizmo/src/")
  target_include_directories(imgui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../glad/include/")

  # linux only
  add_definitions(-DIMGUI_IMPL_OPENGL_LOADER_GLAD)
  target_link_libraries(imgui PRIVATE glad)
endif()

if("${POLYSCOPE_BACKEND_OPENGL_MOCK}")

  # Disable every platform-specific thing I can find in imgui
  # add_definitions(-DIMGUI_DISABLE_OSX_FUNCTIONS)
  # add_definitions(-DIMGUI_DISABLE_WIN32_FUNCTIONS)
  # add_definitions(-DIMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS)
  # add_definitions(-DIMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS)

  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/imgui/")
  target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/custom_backends/")

endif()
