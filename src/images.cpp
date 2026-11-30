#include "images.h"

#include "datauri.h"
#include "gl_caps.h"
#include "trace.h"

#include <map>
#include <optional>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#include <stb_image.h>
#include <webp/decode.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#ifdef CALLIGRUS_ANDROID_APP
#include <GLES3/gl3.h>
#else
#include "gl_funcs.h"  // (GL 1.1 calls: opengl32 on Windows, function pointers on Linux)
#endif

#include "platform.h"

namespace {

struct Pixels {
    int w = 0, h = 0;
    std::vector<unsigned char> rgba;  // straight (not premultiplied) alpha
};

// `max_pixels` > 0: a picture whose header says it has more pixels is refused before anything is allocated (pictures that come
// from text, `data:` URIs, are not trusted to be sane).
std::optional<Pixels> decode(const std::string& bytes, size_t max_pixels = 0) {
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
    const int size = static_cast<int>(bytes.size());
    Pixels p;
    // WebP files start with "RIFF....WEBP".
    if (bytes.size() > 12 && bytes.compare(0, 4, "RIFF") == 0 && bytes.compare(8, 4, "WEBP") == 0) {
        if (max_pixels > 0) {
            int w = 0, h = 0;
            if (!WebPGetInfo(data, bytes.size(), &w, &h) || size_t(w) * size_t(h) > max_pixels) return std::nullopt;
        }
        unsigned char* out = WebPDecodeRGBA(data, bytes.size(), &p.w, &p.h);
        if (!out) return std::nullopt;
        p.rgba.assign(out, out + size_t(p.w) * p.h * 4);
        WebPFree(out);
        return p;
    }
    int channels = 0;
    if (max_pixels > 0) {
        int w = 0, h = 0;
        if (!stbi_info_from_memory(data, size, &w, &h, &channels) || size_t(w) * size_t(h) > max_pixels) return std::nullopt;
    }
    unsigned char* out = stbi_load_from_memory(data, size, &p.w, &p.h, &channels, 4);
    if (!out) return std::nullopt;
    p.rgba.assign(out, out + size_t(p.w) * p.h * 4);
    stbi_image_free(out);
    return p;
}

// Very large pictures are shrunk (box filter, integer factor) to keep GPU memory
// sane, like the Rust version's 4096px limit.
void shrink_to_fit(Pixels& p, int limit = 4096) {
    int factor = 1;
    while (p.w / factor > limit || p.h / factor > limit) factor++;
    if (factor == 1) return;
    int w = p.w / factor, h = p.h / factor;
    std::vector<unsigned char> out(size_t(w) * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            for (int c = 0; c < 4; c++) {
                unsigned sum = 0;
                for (int dy = 0; dy < factor; dy++)
                    for (int dx = 0; dx < factor; dx++)
                        sum += p.rgba[(size_t(y * factor + dy) * p.w + (x * factor + dx)) * 4 + c];
                out[(size_t(y) * w + x) * 4 + c] = static_cast<unsigned char>(sum / (factor * factor));
            }
    p = Pixels{w, h, std::move(out)};
}

// When a file was last changed (nullopt = it can't be read).
std::optional<std::filesystem::file_time_type> modified(const std::filesystem::path& path) {
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(path, ec);
    return ec ? std::nullopt : std::optional(t);
}

struct Entry {
    std::optional<LoadedImage> image;  // nullopt = could not be loaded
    std::optional<std::filesystem::file_time_type> when;  // the file's change time when read
};

// By path and filters (imagefilter::key, "" for none).
std::map<std::pair<std::filesystem::path, std::string>, Entry> cache;

}  // namespace

bool image_refresh() {
    bool changed = false;
    for (auto it = cache.begin(); it != cache.end();) {
        if (modified(it->first.first) == it->second.when) {
            ++it;
            continue;
        }
        if (it->second.image) {
            GLuint id = static_cast<GLuint>(it->second.image->tex);
            glDeleteTextures(1, &id);
        }
        it = cache.erase(it);
        changed = true;
    }
    return changed;
}

namespace {

// Shrink, filter and upload decoded pixels as a texture (nullopt: the GPU refused it).
std::optional<LoadedImage> upload(Pixels& px, const std::vector<imagefilter::Filter>& filters) {
    shrink_to_fit(px);
    imagefilter::apply(px.rgba, px.w, px.h, filters);
    // The layout size stays the picture's own; only the texture is cut down to what the GPU takes (spec 36).
    const float lay_w = float(px.w), lay_h = float(px.h);
    const double fit = glcaps::fit_factor(px.w, px.h);
    if (fit < 1.0) {
        const int nw = std::max(1, int(std::lround(px.w * fit))), nh = std::max(1, int(std::lround(px.h * fit)));
        trace::log("picture %dx%d is over the texture limit %d: uploaded as %dx%d", px.w, px.h, glcaps::max_texture(), nw, nh);
        px.rgba = glcaps::resample_rgba(px.rgba.data(), px.w, px.h, nw, nh);
        px.w = nw, px.h = nh;
    }
    while (glGetError() != GL_NO_ERROR) {}
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);  // CLAMP_TO_EDGE (GLES 2 wants it for non-power-of-two textures)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, px.w, px.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.rgba.data());
    if (const GLenum err = glGetError(); err != GL_NO_ERROR) {
        glcaps::upload_failed("picture", unsigned(err), px.w, px.h);
        glDeleteTextures(1, &id);
        return std::nullopt;
    }
    return LoadedImage{static_cast<ImTextureID>(id), lay_w, lay_h};
}

// Pictures that came inside the text (`data:` URIs), by datauri::key. They never change, so they are not refreshed;
// nullopt = could not be decoded (remembered, so a bad one is not decoded again every frame).
std::map<std::string, std::optional<LoadedImage>> data_cache;

// Pictures from text are not trusted: more pixels than this are refused (a 16384 x 16384 header would ask for 1 GB).
constexpr size_t kMaxDataPixels = 64u * 1024 * 1024;

}  // namespace

const LoadedImage* image_get(const std::filesystem::path& path, const std::vector<imagefilter::Filter>& filters) {
    const auto k = std::make_pair(path, imagefilter::key(filters));
    if (auto it = cache.find(k); it != cache.end()) return it->second.image ? &*it->second.image : nullptr;
    const auto when = modified(path);

    std::optional<LoadedImage> result;
    if (auto bytes = platform::read_file(path)) {
        if (auto px = decode(*bytes)) result = upload(*px, filters);
    }
    auto& slot = cache[k] = Entry{result, when};
    return slot.image ? &*slot.image : nullptr;
}

const LoadedImage* image_get_data(std::string_view uri, std::string* key) {
    const std::string k = datauri::key(uri);
    if (key) *key = k;
    if (auto it = data_cache.find(k); it != data_cache.end()) return it->second ? &*it->second : nullptr;
    std::optional<LoadedImage> result;
    if (const auto data = datauri::parse(uri)) {
        if (auto px = decode(data->bytes, kMaxDataPixels)) result = upload(*px, {});
        else trace::log("data: picture (%s, %zu bytes) could not be decoded", data->mime.c_str(), data->bytes.size());
    } else {
        trace::log("data: picture is not a well formed data URI (%zu characters)", uri.size());
    }
    auto& slot = data_cache[k] = result;
    return slot ? &*slot : nullptr;
}

const LoadedImage* image_get_key(const std::string& key) {
    const auto it = data_cache.find(key);
    return it != data_cache.end() && it->second ? &*it->second : nullptr;
}
