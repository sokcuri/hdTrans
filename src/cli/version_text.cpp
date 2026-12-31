#include "version_text.h"

// A source of its own: every commit compiles it again.
const char* hdTrans::cli::VersionText() { return HDTRANS_VERSION_TEXT; }
