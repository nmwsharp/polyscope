// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/screenshot.h"

#include "polyscope/polyscope.h"

#include "stb_image_write.h"

#include "ImGuizmo.h"
#include "imgui.h"
#include "implot.h"

#include <algorithm>
#include <chrono>
#include <string>

namespace polyscope {

namespace state {

// Storage for the screenshot index
size_t screenshotInd = 0;

} // namespace state

// Helper functions
namespace {

// A brief flash over the window, as feedback that the screenshot button saved an image
// TODO show some popup text with the name of the saved file, via some messages interface or something
std::chrono::steady_clock::time_point screenshotFlashStart; // the default value is far in the past

bool hasExtension(std::string str, std::string ext) {

  std::transform(str.begin(), str.end(), str.begin(), ::tolower);
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

  if (str.length() >= ext.length()) {
    return (0 == str.compare(str.length() - ext.length(), ext.length(), ext));
  } else {
    return false;
  }
}

// Helper to actually do the render pass and return the result in a buffer
std::vector<unsigned char> getRenderInBuffer(const ScreenshotOptions& options = {}) {
  checkInitialized();

  if (options.includeUI && internal::contextStackSize > 1) {
    error("Screenshot with includeUI=true is not supported within show(). See docs for details and workarounds.");
    return std::vector<unsigned char>();
  }

  render::engine->setUseAltDisplayBuffer(true);

  // == Make sure we render first
  processLazyProperties();

  // save the redraw requested bit and restore it below
  bool requestedAlready = redrawRequested();
  requestRedraw();

  // There's a ton of junk needed here to handle the includeUI case...
  // Create a new context and push it on to the stack
  // FIXME this solution doesn't really work, it forgets UI state like which nodes were open, scrolled setting, etc.
  // I'm not sure if it's possible to do this like we want in ImGui. The alternate solution would be to save the render
  // from the previous render pass, but I think that comes with other problems on the Polyscope side. I'm not sure what
  // the answer is.


  ImGuiContext* oldContext;
  ImGuiContext* newContext;
  ImPlotContext* oldPlotContext;
  ImPlotContext* newPlotContext;
  ImGuiIO* oldIO;
  ImGuiIO* newIO;
  if (options.includeUI) {

    // NOTE: error check above ensure internal::contextStackSize == 1 (cannot be called during show())

    // Create a new context and push it on to the stack
    oldIO = &ImGui::GetIO(); // used to GLFW + OpenGL data to the new IO object
    oldContext = ImGui::GetCurrentContext();
    oldPlotContext = ImPlot::GetCurrentContext();
#ifdef IMGUI_HAS_DOCK
    // WARNING this code may not currently work, recent versions of imgui have changed this functionality,
    // and we do not regularly test with the docking branch.
    ImGuiPlatformIO& oldPlatformIO = ImGui::GetPlatformIO();
#endif
    render::engine->createNewImGuiContext();
    newContext = ImGui::GetCurrentContext();
    newIO = &ImGui::GetIO();
    newPlotContext = ImPlot::GetCurrentContext();
    render::engine->updateImGuiContext(oldContext, oldIO, newContext, newIO);
#ifdef IMGUI_HAS_DOCK
    // see warning above
    ImGui::GetMainViewport()->PlatformHandle = oldPlatformIO.Viewports[0]->PlatformHandle;
#endif
    ImGuizmo::PushContext();

    // render a few times, to let imgui shake itself out
    for (int i = 0; i < 3; i++) {
      draw(options.includeUI, false);
    }
  }

  draw(options.includeUI, false);

  if (options.includeUI) {
    ImGui::SetCurrentContext(oldContext);
    ImPlot::SetCurrentContext(oldPlotContext);
    render::engine->updateImGuiContext(newContext, newIO, oldContext, oldIO);
    ImGuizmo::PopContext();

    // WARNING: code duplicated here and in screenshot.cpp
    // Workaround overzealous ImGui assertion before destroying any inner context
    // https://github.com/ocornut/imgui/pull/7175
    newIO->BackendPlatformUserData = nullptr;
    newIO->BackendRendererUserData = nullptr;
    ImPlot::DestroyContext(newPlotContext);
    ImGui::DestroyContext(newContext);
  }


  if (requestedAlready) {
    requestRedraw();
  }

  // these _should_ always be accurate
  int w = view::bufferWidth;
  int h = view::bufferHeight;
  std::vector<unsigned char> buff = render::engine->readAltDisplayBuffer();

  // Set alpha to 1
  if (!options.transparentBackground) {
    for (int j = 0; j < h; j++) {
      for (int i = 0; i < w; i++) {
        int ind = i + j * w;
        buff[4 * ind + 3] = std::numeric_limits<unsigned char>::max();
      }
    }
  }

  render::engine->setUseAltDisplayBuffer(false);

  return buff;
}


} // namespace


void saveImage(std::string name, unsigned char* buffer, int w, int h, int channels) {
  checkInitialized();

  // our buffers are from openGL, so they are flipped
  stbi_flip_vertically_on_write(1);
  // lower levels would likely be better (much faster, slightly larger files), but stb clamps anything below 5 to 5
  stbi_write_png_compression_level = 5;
  stbi_write_force_png_filter = 0; // no row filtering, faster and smaller for typical renders

  // Auto-detect filename
  if (hasExtension(name, ".png")) {
    stbi_write_png(name.c_str(), w, h, channels, buffer, channels * w);
  } else if (hasExtension(name, ".jpg") || hasExtension(name, "jpeg")) {
    stbi_write_jpg(name.c_str(), w, h, channels, buffer, 100);

    // TGA seems to display different on different machines: our fault or theirs?
    // Both BMP and TGA need alpha channel stripped? bmp doesn't seem to work even with this
    /*
    } else if (hasExtension(name, ".tga")) {
     stbi_write_tga(name.c_str(), w, h, channels, buffer);
    } else if (hasExtension(name, ".bmp")) {
     stbi_write_bmp(name.c_str(), w, h, channels, buffer);
    */

  } else {
    error("unrecognized file extension, should be one of '.png', '.jpg', '.jpeg'. Got filename: " + name);
  }
}

void screenshot(std::string filename, const ScreenshotOptions& options) {
  checkInitialized();
  ScreenshotOptions thisOptions = options; // we may modify it below

  // only pngs can be written with transparency
  if (!hasExtension(filename, ".png")) {
    thisOptions.transparentBackground = false;
  }

  std::vector<unsigned char> buff = getRenderInBuffer(thisOptions);
  int w = view::bufferWidth;
  int h = view::bufferHeight;

  // Save to file
  saveImage(filename, &(buff.front()), w, h, 4);
}

void screenshot(std::string filename, bool transparentBG) {
  ScreenshotOptions options;
  options.transparentBackground = transparentBG;
  screenshot(filename, options);
}

void screenshot(const ScreenshotOptions& options) {

  // construct the filename for the output
  char buff[50];
  snprintf(buff, 50, "screenshot_%06zu%s", state::screenshotInd, options::screenshotExtension.c_str());
  std::string defaultName(buff);

  screenshot(defaultName, options);

  state::screenshotInd++;
}

void screenshot(bool transparentBG) {
  ScreenshotOptions options;
  options.transparentBackground = transparentBG;
  screenshot(options);
}

void screenshot(const char* filename) { screenshot(std::string(filename), true); }

void resetScreenshotIndex() { state::screenshotInd = 0; }


std::vector<unsigned char> screenshotToBuffer(const ScreenshotOptions& options) { return getRenderInBuffer(options); }

std::vector<unsigned char> screenshotToBuffer(bool transparentBG) {
  ScreenshotOptions options;
  options.transparentBackground = transparentBG;
  return screenshotToBuffer(options);
}

// === UI

void buildScreenshotGui() {
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(1.0f, 0.0f));
  ImGui::Button("Screenshot");
  if (ImGui::IsItemActivated()) { // act on mouse down, so the button doesn't light up before the flash
    ScreenshotOptions options;
    options.transparentBackground = options::screenshotTransparency;
    options.includeUI = options::screenshotWithImGuiUI;
    screenshot(options);
    screenshotFlashStart = std::chrono::steady_clock::now();
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##Option", ImGuiDir_Down)) {
    ImGui::OpenPopup("ScreenshotOptionsPopup");
  }
  ImGui::PopStyleVar();
  if (ImGui::BeginPopup("ScreenshotOptionsPopup")) {

    ImGui::Checkbox("with transparency", &options::screenshotTransparency);
    // ImGui::Checkbox("with UI", &options::screenshotWithImGuiUI); // temporarily disabled while broken

    if (ImGui::BeginMenu("file format")) {
      if (ImGui::MenuItem(".png", NULL, options::screenshotExtension == ".png")) options::screenshotExtension = ".png";
      if (ImGui::MenuItem(".jpg", NULL, options::screenshotExtension == ".jpg")) options::screenshotExtension = ".jpg";
      ImGui::EndMenu();
    }

    ImGui::EndPopup();
  }
}

void drawScreenshotFlash() {
  const float duration = 0.25; // seconds
  const float maxAlpha = 0.45;

  float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - screenshotFlashStart).count();
  if (elapsed >= duration) return;

  float alpha = maxAlpha * (1.f - elapsed / duration); // fade out

  ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.f, 0.f), ImGui::GetIO().DisplaySize,
                                                ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, alpha)));
}

} // namespace polyscope
