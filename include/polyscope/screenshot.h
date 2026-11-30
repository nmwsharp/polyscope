// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/polyscope.h"

namespace polyscope {

struct ScreenshotOptions {
  bool transparentBackground = true;
  bool includeUI = false;
};

// Save a screenshot to a file
//
// NOTE: options.includeUI cannot be used while a frame is being drawn (e.g. from the userCallback), the after-frame
// variant below works instead
//
// NOTE: with options.includeUI=true, if you have a userCallback which has side effects (e.g. advancing a simulation),
// it will be executed one or more times internally while taking the screenshot, possibly leading to confusing behavior.
// Consider using frameTick() instead and avoiding side-effects in callbacks.
void screenshot(const ScreenshotOptions& options = {}); // automatic file names like `screenshot_000000.png`
void screenshot(std::string filename, const ScreenshotOptions& options = {});

// Like above, but returns the buffer instead of saving to a file
// the dimensions are view::bufferWidth and view::bufferHeight, with entries RGBA at 1 byte each
std::vector<unsigned char> screenshotToBuffer(const ScreenshotOptions& options = {});

// Save a screenshot to a file once the current frame is finished, showing the scene and UI as they are at that point.
// If no frame is being drawn, the screenshot is taken immediately.
// The main benefit of this variant is that it can capture the ImGUI UI via options.includeUI.
//
// NOTE: with options.includeUI=true, if you have a userCallback which has side effects (e.g. advancing a simulation),
// it will be executed one or more times internally while taking the screenshot, possibly leading to confusing behavior.
// Consider using frameTick() instead and avoiding side-effects in callbacks.
void screenshotAfterFrameFinishes(const ScreenshotOptions& options = {});
void screenshotAfterFrameFinishes(std::string filename, const ScreenshotOptions& options = {});

// various legacy versions of the functions, prefer the general forms above
void screenshot(bool transparentBG); // automatic file names like `screenshot_000000.png`
void screenshot(std::string filename, bool transparentBG = true);
void screenshot(const char* filename); // this is needed because annoyingly overload resolution prefers the bool version
std::vector<unsigned char> screenshotToBuffer(bool transparentBG);

// small helpers
void saveImage(std::string name, unsigned char* buffer, int w, int h, int channels);
void resetScreenshotIndex();

// Used internally by Polyscope
bool isUIFrameInProgress();     // is an ImGui frame currently being built
bool isDrawingScreenshot();     // is an extra frame being drawn to take a screenshot with the UI
void takePendingScreenshots();  // called after each frame
void clearPendingScreenshots(); // discard any requests which have not been taken yet
void buildScreenshotGui();      // the screenshot button and its options menu
void drawScreenshotFlash();     // feedback after pressing the button, called each frame while drawing the UI

namespace state {

// The current screenshot index for automatically numbered screenshots
extern size_t screenshotInd;

} // namespace state
} // namespace polyscope
