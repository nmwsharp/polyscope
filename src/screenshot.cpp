// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/screenshot.h"

#include "polyscope/polyscope.h"

#include "stb_image_write.h"

#include "imgui.h"
#include "imgui_internal.h"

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
bool flashAfterPendingScreenshots = false;

// Requests from screenshotAfterFrameFinishes(), waiting for the current frame to finish
std::vector<std::pair<std::string, ScreenshotOptions>> pendingScreenshots;

bool drawingScreenshot = false;       // true while drawing any screenshot (offscreen, so not visible to the user)
bool drawingScreenshotWithUI = false; // true while drawing a screenshot which includes the UI

bool hasExtension(std::string str, std::string ext) {

  std::transform(str.begin(), str.end(), str.begin(), ::tolower);
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

  if (str.length() >= ext.length()) {
    return (0 == str.compare(str.length() - ext.length(), ext.length(), ext));
  } else {
    return false;
  }
}

// Call func once for each viewport, with that viewport active
void forEachViewport(const std::function<void(size_t)>& func) {
  int savedActiveViewport = view::getActiveViewportIndex();
  for (int viewportInd = 0; viewportInd < view::getNumViewports(); viewportInd++) {
    view::activateViewport(viewportInd);
    func(viewportInd);
  }
  view::activateViewport(savedActiveViewport);
}

// Helper to actually do the render pass and return the result in a buffer
// settleFrames: extra frames to draw first when including the UI, so that ImGui can settle its window layout
std::vector<unsigned char> getRenderInBuffer(const ScreenshotOptions& options, int settleFrames = 3) {
  checkInitialized();

  if (drawingScreenshotWithUI) {
    exception("Cannot take a screenshot while another screenshot with the UI is being drawn, such as from inside the "
              "userCallback which runs as part of it. If really needed, take it after the frame finishes instead.");
  }

  if (options.includeUI && isUIFrameInProgress()) {
    exception("Cannot take a screenshot with includeUI=true while the UI is being drawn, such as from inside the "
              "userCallback. Either set includeUI=false, or call screenshotAfterFrameFinishes() instead.");
  }

  render::engine->setUseAltDisplayBuffer(true);
  drawingScreenshot = true;
  drawingScreenshotWithUI = options.includeUI;

  // == Make sure we render first
  processLazyProperties();

  // save the redraw requested bit and restore it below
  bool requestedAlready = redrawRequested();
  requestRedraw();

  // Due to nonlinear tonemapping, screenshots with transparency cannot possibly always look right, when the user
  // later composites them over some other background color. Our compromise is to at least make them look correct over
  // white, which also requires temporarily forcing the background to be white during the screenshot render.
  std::vector<std::array<float, 4>> savedBackgroundColors;
  if (options.transparentBackground) {
    forEachViewport([&](size_t) {
      savedBackgroundColors.push_back(view::bgColor);
      if (view::bgColor[3] < 1.f) { // don't do it for opaque backgrounds
        view::bgColor = {{1.f, 1.f, 1.f, view::bgColor[3]}};
      }
    });
  }

  if (options.includeUI) {
    for (int i = 0; i < settleFrames; i++) {
      draw(true, false);
    }
  }

  draw(options.includeUI, false);

  // Undo any temporary changes to the background colors
  forEachViewport([&](size_t i) {
    if (i < savedBackgroundColors.size()) view::bgColor = savedBackgroundColors[i];
  });
  if (requestedAlready || options.transparentBackground) { // (the scene must be redrawn with the user's background)
    requestRedraw();
  }

  // these _should_ always be accurate
  int w = view::bufferWidth;
  int h = view::bufferHeight;
  std::vector<unsigned char> buff = render::engine->readAltDisplayBuffer();

  render::engine->setUseAltDisplayBuffer(false);
  drawingScreenshot = false;
  drawingScreenshotWithUI = false;

  size_t nPixels = static_cast<size_t>(w) * h;
  if (nPixels * 4 != buff.size()) exception("Unexpected buffer size from render pass");

  if (options.transparentBackground) {
    // Some "clever trick" to mostly preserve colors in transparent screenshots, which should be exact for the common
    // case of white backgrounds. The color was composited over white, but whatever displays the image will composite it
    // over the background again. Solve for the color which gives the rendered value after that: rendered = alpha*c +
    // (1-alpha)*white
    for (size_t ind = 0; ind < nPixels; ind++) {
      unsigned char* pixel = &buff[4 * ind];
      int alpha = pixel[3];
      if (alpha == 0) continue; // fully transparent, the color does not matter

      for (int k = 0; k < 3; k++) {
        int c = 255 - ((255 - pixel[k]) * 255 + alpha / 2) / alpha;
        pixel[k] = static_cast<unsigned char>(std::min(std::max(c, 0), 255));
      }
    }
  } else {
    // Set alpha to 1
    for (size_t ind = 0; ind < nPixels; ind++) {
      buff[4 * ind + 3] = std::numeric_limits<unsigned char>::max();
    }
  }

  return buff;
}

void saveScreenshot(const std::string& filename, ScreenshotOptions options, int settleFrames) {
  checkInitialized();

  // only pngs can be written with transparency
  if (!hasExtension(filename, ".png")) {
    options.transparentBackground = false;
  }

  std::vector<unsigned char> buff = getRenderInBuffer(options, settleFrames);
  int w = view::bufferWidth;
  int h = view::bufferHeight;

  // Save to file
  saveImage(filename, &(buff.front()), w, h, 4);
}

std::string nextScreenshotName() {
  char buff[50];
  snprintf(buff, 50, "screenshot_%06zu%s", state::screenshotInd, options::screenshotExtension.c_str());
  return std::string(buff);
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

void screenshot(std::string filename, const ScreenshotOptions& options) { saveScreenshot(filename, options, 3); }

void screenshot(std::string filename, bool transparentBG) {
  ScreenshotOptions options;
  options.transparentBackground = transparentBG;
  screenshot(filename, options);
}

void screenshot(const ScreenshotOptions& options) {
  screenshot(nextScreenshotName(), options);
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

// === Screenshots taken after the frame finishes

void screenshotAfterFrameFinishes(std::string filename, const ScreenshotOptions& options) {
  checkInitialized();

  // drawing a screenshot runs the userCallback again, which must not repeat its request
  if (drawingScreenshotWithUI) return;

  if (isUIFrameInProgress()) {
    pendingScreenshots.emplace_back(filename, options);
  } else {
    screenshot(filename, options);
  }
}

void screenshotAfterFrameFinishes(const ScreenshotOptions& options) {
  if (drawingScreenshotWithUI) return; // (as above, and don't advance the numbering)
  screenshotAfterFrameFinishes(nextScreenshotName(), options);
  state::screenshotInd++;
}

void takePendingScreenshots() {
  std::vector<std::pair<std::string, ScreenshotOptions>> requests;
  requests.swap(pendingScreenshots);
  for (const auto& request : requests) {
    // no need to draw extra frames to settle the UI layout, we are following right after a frame
    saveScreenshot(request.first, request.second, 0);
  }

  if (flashAfterPendingScreenshots) { // started only now, so that saving doesn't cut into the fade
    screenshotFlashStart = std::chrono::steady_clock::now();
    flashAfterPendingScreenshots = false;
  }
}

void clearPendingScreenshots() {
  pendingScreenshots.clear();
  flashAfterPendingScreenshots = false;
}

bool isUIFrameInProgress() {
  ImGuiContext* context = ImGui::GetCurrentContext();
  return context != nullptr && context->WithinFrameScope;
}

bool isDrawingScreenshot() { return drawingScreenshot; }

// === UI

void buildScreenshotGui() {
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(1.0f, 0.0f));
  // with the UI, the flash only comes after the frame is finished, so don't light up the button before then
  ImGuiCol pressedColor = options::screenshotWithImGuiUI ? ImGuiCol_ButtonHovered : ImGuiCol_ButtonActive;
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(pressedColor));
  ImGui::Button("Screenshot");
  ImGui::PopStyleColor();
  if (ImGui::IsItemActivated()) { // act on mouse down, so the button doesn't light up before the flash
    ScreenshotOptions options;
    options.transparentBackground = options::screenshotTransparency;
    options.includeUI = options::screenshotWithImGuiUI;
    if (options.includeUI) {
      screenshotAfterFrameFinishes(options); // the UI can only be captured once this frame is finished
      flashAfterPendingScreenshots = true;
    } else {
      screenshot(options);
      screenshotFlashStart = std::chrono::steady_clock::now();
    }
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##Option", ImGuiDir_Down)) {
    ImGui::OpenPopup("ScreenshotOptionsPopup");
  }
  ImGui::PopStyleVar();
  if (ImGui::BeginPopup("ScreenshotOptionsPopup")) {

    ImGui::Checkbox("with transparency", &options::screenshotTransparency);
    ImGui::Checkbox("with UI", &options::screenshotWithImGuiUI);

    if (ImGui::BeginMenu("file format")) {
      if (ImGui::MenuItem(".png", NULL, options::screenshotExtension == ".png")) options::screenshotExtension = ".png";
      if (ImGui::MenuItem(".jpg", NULL, options::screenshotExtension == ".jpg")) options::screenshotExtension = ".jpg";
      ImGui::EndMenu();
    }

    ImGui::EndPopup();
  }
}

void drawScreenshotFlash() {
  if (drawingScreenshotWithUI) return; // keep the flash out of screenshots which include the UI

  const float duration = 0.25; // seconds
  const float maxAlpha = 0.45;

  float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - screenshotFlashStart).count();
  if (elapsed >= duration) return;

  float alpha = maxAlpha * (1.f - elapsed / duration); // fade out

  ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.f, 0.f), ImGui::GetIO().DisplaySize,
                                                ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, alpha)));
}

} // namespace polyscope
