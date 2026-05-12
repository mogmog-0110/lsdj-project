// Single include surface for the C-only liblsdj headers we depend on.
// Keeps the `extern "C"` ritual in one place.

#pragma once

extern "C" {
#include "lsdj/chain.h"
#include "lsdj/channel.h"
#include "lsdj/error.h"
#include "lsdj/groove.h"
#include "lsdj/instrument.h"
#include "lsdj/panning.h"
#include "lsdj/phrase.h"
#include "lsdj/project.h"
#include "lsdj/sav.h"
#include "lsdj/song.h"
#include "lsdj/synth.h"
}
