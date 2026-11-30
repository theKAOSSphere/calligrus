// Picture loading: decode an image file and upload it as a GL texture (cached).
//
// PNG / JPEG / GIF (first frame) / BMP are decoded with stb_image, WebP with
// libwebp: the same formats the Rust version supports.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "imagefilter.h"

struct LoadedImage {
    ImTextureID tex = 0;
    float w = 0, h = 0;  // natural size in pixels
};

// Load (once) and return the picture at `path`, or nullptr if it can't be read
// or decoded (failures are remembered so we don't retry every frame). With Marp's `filters`
// applied to its pixels (spec 26; cached separately).
const LoadedImage* image_get(const std::filesystem::path& path, const std::vector<imagefilter::Filter>& filters = {});

// A picture given inside the text as a `data:` URI (datauri.h): decoded (once, by a hash of the whole URI: the URI itself is not
// kept) and uploaded like a file's. nullptr when the URI is malformed, the bytes are no picture we can decode (or more than
// 64 Mpixel), or the GPU refused it. `key`, if given, receives the short name the picture is cached under (datauri::key):
// image_get_key finds it again later (the zoom view).
const LoadedImage* image_get_data(std::string_view uri, std::string* key = nullptr);
const LoadedImage* image_get_key(const std::string& key);  // only what image_get_data loaded already

// Forget the pictures whose files changed (or appeared) since they were read, so they are
// loaded again. True if any did (the document must then be measured again).
bool image_refresh();
