// Relative pictures of a document, read from a folder the user gave access to (spec 35). Android only. The document is
// known by its private copy; MainActivity / FolderAccess.java find and read the files off the UI thread and answer
// through JNI. Everything here but those answers runs on the main thread.
#pragma once

#include <string>

#include "../datauri.h"
#include "../images.h"

namespace folder_pictures {

enum class State {
    Pending,     // asked, no answer yet
    Ready,       // `image` is set (or `over_budget`)
    Missing,     // the folder is readable and the picture is not there (or cannot be decoded)
    NeedAccess,  // no granted folder covers it: the prompt is offered
    Never,       // no folder could (shared text...)
};

struct Picture {
    State state = State::Pending;
    const LoadedImage* image = nullptr;
    bool over_budget = false;
    std::string key;  // for by_key (the zoomed view)
};

// Is `src` a relative file link? (Others are left to the normal picture path.)
bool is_relative(const std::string& src);

// The picture `src` of the document `doc`, from the cache; the first call queues a request (no I/O here but the one
// decode of a picture that has arrived).
Picture get(const std::string& doc, const std::string& src, datauri::ImageBudget& budget);
const LoadedImage* by_key(const std::string& key);

bool needs_access(const std::string& doc);    // some picture of it waits for a folder: show the prompt
void request_access(const std::string& doc);  // the system's folder picker

void flush();  // after a frame: send the queued requests to Java
bool apply();  // before a frame: take Java's answers and the queued forgets; true if documents must be measured again

void forget_doc(const std::string& doc);  // (Reload) read its pictures again
int folder_count();
void forget_all();  // forget the granted folders and release their permissions

}  // namespace folder_pictures
