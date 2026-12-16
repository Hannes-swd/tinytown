#pragma once

// miniaudio nur als Dekoder (MP3/WAV/FLAC); die Ausgabe macht SDL3.
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#include "miniaudio.h"
