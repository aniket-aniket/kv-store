#pragma once

#include <string>

#include "kv/resp.h"
#include "kv/store.h"

namespace kv {

// Runs one command against the store and returns the encoded reply. A command
// that is unknown or has the wrong number of arguments gets an error reply and
// leaves the store unchanged.
//
// `command` must not be empty; CommandReader never produces an empty one. It is
// taken by value so that SET can move a large value into the store. Several
// threads may call this with the same store.
std::string execute(Command command, Store& store);

}  // namespace kv
