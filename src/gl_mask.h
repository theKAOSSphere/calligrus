// Textures that hold white ink and nothing else: a formula, an ink-only diagram, a page of rasterised glyphs. Their colour is the
// draw colour, so only the coverage (alpha) has to be stored. ImGui's shader multiplies the vertex colour by the sampled texel, so
// the texel must read (1, 1, 1, coverage) whatever the storage is:
//
//   - one byte a pixel (GL_R8) with the texture swizzle (ONE, ONE, ONE, RED): OpenGL 3.3, 3.0 with GL_ARB/EXT_texture_swizzle,
//     OpenGL ES 3;
//   - two bytes (GL_LUMINANCE_ALPHA with L = 255, A = coverage): OpenGL 2.1, 3.0 without the swizzle, OpenGL ES 2.0;
//   - four (RGBA with white colour): only if the driver refuses both (spec 36).
//
// The way is chosen once, when the first mask is uploaded (the context exists by then), and tried on a 2 x 2 texture before it is
// used. CALLIGRUS_MASK_FORMAT=r8|la|rgba forces one (tests). Colour content (pictures, colour glyphs, a diagram's colour layer)
// stays RGBA and does not come here. Every function acts on the texture bound to GL_TEXTURE_2D, sets GL_UNPACK_ALIGNMENT to 1 and
// leaves GL errors for the caller to read (glGetError), like a plain glTexImage2D.
#pragma once

namespace glmask {

// A texture level 0 of w x h pixels from the alpha channel of a straight-alpha RGBA8 bitmap (4 * w * h bytes).
void image_from_alpha(int w, int h, const unsigned char* rgba);
// The same, empty (no coverage anywhere).
void blank(int w, int h);
// Replace a rectangle of such a texture with the alpha channel of an RGBA8 bitmap.
void sub_image_from_alpha(int x, int y, int w, int h, const unsigned char* rgba);

// Bytes a pixel of a mask texture takes now (1, 2 or 4), for memory estimates and the trace.
int bytes_per_pixel();

}  // namespace glmask
