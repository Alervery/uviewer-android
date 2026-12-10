#pragma once

struct ANativeWindow;
namespace uu {
// Borrowed input. Passing nullptr releases the presentation target. The media
// worker keeps its own reference until the old decoder has stopped.
void androidSetVideoSurface(ANativeWindow *window);
}
