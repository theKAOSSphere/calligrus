// See gl_mask.h.
#include "gl_mask.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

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

#include "trace.h"

// Names the GL 1.1 header of Windows and Linux lacks (the values are the registry's; GLES3 has them all already).
#ifndef GL_R8
#define GL_R8 0x8229
#endif
#ifndef GL_RED
#define GL_RED 0x1903
#endif
#ifndef GL_LUMINANCE_ALPHA
#define GL_LUMINANCE_ALPHA 0x190A
#endif
#ifndef GL_LUMINANCE8_ALPHA8
#define GL_LUMINANCE8_ALPHA8 0x8045
#endif
#ifndef GL_TEXTURE_SWIZZLE_R
#define GL_TEXTURE_SWIZZLE_R 0x8E42
#define GL_TEXTURE_SWIZZLE_G 0x8E43
#define GL_TEXTURE_SWIZZLE_B 0x8E44
#define GL_TEXTURE_SWIZZLE_A 0x8E45
#endif
#ifndef GL_TEXTURE_BINDING_2D
#define GL_TEXTURE_BINDING_2D 0x8069
#endif
#ifndef GL_EXTENSIONS
#define GL_EXTENSIONS 0x1F03
#endif

namespace glmask {
namespace {

// In the order they are tried: each is a step down from the one before.
enum class Way { R8, LumAlpha, Rgba };

Way g_way = Way::Rgba;
bool g_chosen = false;

bool has_extension(const char* name) {
    const char* all = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    if (!all) return false;  // (a core profile has no such string: the version decides there)
    const size_t n = std::strlen(name);
    for (const char* p = all; (p = std::strstr(p, name)) != nullptr; p += n)
        if ((p == all || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0)) return true;
    return false;
}

// Internal format and format of `way` for glTexImage2D.
struct Format {
    GLint internal;
    GLenum format;
};
Format format_of(Way w) {
    switch (w) {
        case Way::R8: return {GL_R8, GL_RED};
#ifdef CALLIGRUS_ANDROID_APP
        case Way::LumAlpha: return {GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA};  // (ES: the internal format is the format)
#else
        case Way::LumAlpha: return {GL_LUMINANCE8_ALPHA8, GL_LUMINANCE_ALPHA};
#endif
        case Way::Rgba: break;
    }
    return {GL_RGBA, GL_RGBA};
}

// One channel: the texel reads (1, 1, 1, red). The per-channel names are used (ES 3 and GL 3.3 both know them; the combined
// GL_TEXTURE_SWIZZLE_RGBA is desktop only).
void set_swizzle() {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_ONE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_ONE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_ONE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_RED);
}

// The pixels of a w x h bitmap in `way`, from the alpha of a straight-alpha RGBA bitmap (or all clear).
void convert(Way way, int w, int h, const unsigned char* rgba, bool empty, std::vector<unsigned char>& out) {
    const size_t n = size_t(w) * size_t(h);
    switch (way) {
        case Way::R8:
            out.resize(n);
            for (size_t i = 0; i < n; i++) out[i] = empty ? 0 : rgba[i * 4 + 3];
            break;
        case Way::LumAlpha:
            out.resize(n * 2);
            for (size_t i = 0; i < n; i++) out[i * 2] = 255, out[i * 2 + 1] = empty ? 0 : rgba[i * 4 + 3];
            break;
        case Way::Rgba:
            out.resize(n * 4);
            for (size_t i = 0; i < n; i++) {
                out[i * 4] = out[i * 4 + 1] = out[i * 4 + 2] = 255;
                out[i * 4 + 3] = empty ? 0 : rgba[i * 4 + 3];
            }
            break;
    }
}

void upload(Way way, int w, int h, const unsigned char* rgba, bool empty) {
    std::vector<unsigned char> px;
    convert(way, w, h, rgba, empty, px);
    const Format f = format_of(way);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, f.internal, w, h, 0, f.format, GL_UNSIGNED_BYTE, px.data());
    if (way == Way::R8) set_swizzle();
}

// Does the driver take `way` (a 2 x 2 texture, no error)? The texture binding is put back.
bool works(Way way) {
    GLint bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    while (glGetError() != GL_NO_ERROR) {}
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    const unsigned char px[16] = {255, 255, 255, 128, 255, 255, 255, 0, 255, 255, 255, 255, 255, 255, 255, 64};
    upload(way, 2, 2, px, false);
    const bool ok = glGetError() == GL_NO_ERROR;
    glBindTexture(GL_TEXTURE_2D, GLuint(bound));
    glDeleteTextures(1, &id);
    while (glGetError() != GL_NO_ERROR) {}
    return ok;
}

// The best way the context offers (see gl_mask.h), tried before it is trusted.
void choose() {
    g_chosen = true;
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const std::string v = version ? version : "";
    const bool es = v.rfind("OpenGL ES", 0) == 0;
    int major = 0, minor = 0;
    if (const size_t digit = v.find_first_of("0123456789"); digit != std::string::npos) {  // ("3.3.0 ...", "OpenGL ES 2.0 ...")
        char* end = nullptr;
        major = int(std::strtol(v.c_str() + digit, &end, 10));
        if (end && *end == '.') minor = int(std::strtol(end + 1, nullptr, 10));
    }
    bool swizzle = false;  // is the texture swizzle (and so one channel) there?
    if (es) swizzle = major >= 3;
    else if (major > 3 || (major == 3 && minor >= 3)) swizzle = true;
    else if (major == 3) swizzle = has_extension("GL_ARB_texture_swizzle") || has_extension("GL_EXT_texture_swizzle");  // (GL 3.0 has R8 itself)
    Way want = swizzle ? Way::R8 : Way::LumAlpha;
#pragma warning(suppress : 4996)  // MSVC: getenv is fine (read once)
    if (const char* forced = std::getenv("CALLIGRUS_MASK_FORMAT"); forced && *forced) {
        const std::string f = forced;
        want = f == "r8" ? Way::R8 : f == "la" ? Way::LumAlpha : Way::Rgba;
    }
    for (Way w : {Way::R8, Way::LumAlpha, Way::Rgba}) {
        if (w < want) continue;  // (a way the driver refuses hands over to the next one down)
        if (w == Way::Rgba || works(w)) {
            g_way = w;
            break;
        }
    }
    trace::log("mask textures: %s (GL_VERSION \"%s\")",
               g_way == Way::R8 ? "one channel (GL_R8 + swizzle)" : g_way == Way::LumAlpha ? "two channels (luminance + alpha)" : "RGBA", v.c_str());
}

Way way() {
    if (!g_chosen) choose();
    return g_way;
}

}  // namespace

void image_from_alpha(int w, int h, const unsigned char* rgba) { upload(way(), w, h, rgba, false); }

void blank(int w, int h) { upload(way(), w, h, nullptr, true); }

void sub_image_from_alpha(int x, int y, int w, int h, const unsigned char* rgba) {
    const Way wy = way();
    std::vector<unsigned char> px;
    convert(wy, w, h, rgba, false, px);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, format_of(wy).format, GL_UNSIGNED_BYTE, px.data());
}

int bytes_per_pixel() { return way() == Way::R8 ? 1 : way() == Way::LumAlpha ? 2 : 4; }

}  // namespace glmask
