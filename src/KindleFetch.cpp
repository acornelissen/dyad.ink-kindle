// Kindle: the reason the last fetch failed, for the catalogue's error screen
// (CatalogActivity::fail, patched in tools/build.py). Words only, never the
// URL or host.
#include "SimHttpFetch.h"

// Returns the reason once (nullptr = none known) and clears it.
const char* kindleTakeFetchFailure() { return sim_http_fetch::failureText(sim_http_fetch::lastFailure().exchange(0)); }
