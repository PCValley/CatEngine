#pragma once

#include <string>

namespace pv {

// Downloading small text files over HTTP or HTTPS, such as a list of versions. Only the PS4 can do it for now; on
// other systems webSupported() is false and webGet fails at once.
bool webSupported();

// Downloads `url` into `body`. Blocks until it is done, so call it on its own thread. On failure returns false and
// says why in `error`. Bodies over 1 MB are refused.
bool webGet(const std::string& url, std::string& body, std::string& error);

}  // namespace pv
