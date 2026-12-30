#ifndef KYTYLINK_APP_SYSTEM_PROGRAMINMEMORY_H_
#define KYTYLINK_APP_SYSTEM_PROGRAMINMEMORY_H_

#include <cstddef>
#include <functional>
#include <string>

namespace KytyLink {

// A program is read from its file bit by bit, as it is needed, and is ended by the system (SIGBUS) when that cannot be done any more. An AppImage's files are
// given out by a process beside the program. Whoever ends all processes of an app, as a session's end does, ends that one as well, and the program breaks at the first
// piece that it has not needed before: on its way out.
//
// So this takes the rest of the program, and of those of its libraries that `from` names, into memory at once, in the same places. Only while the program has no
// second thread. `from` gets the path of each file. Returns the bytes; `why`, if it is not empty: what could not be taken and stays as it was.
size_t TakeIntoMemory(const std::function<bool(const char* file)>& from, std::string& why);

// All that comes from a file system that another process gives out (FUSE). What is to be said of it in the report; empty: there is nothing of the kind.
std::string TakeIntoMemory();

} // namespace KytyLink

#endif // KYTYLINK_APP_SYSTEM_PROGRAMINMEMORY_H_
