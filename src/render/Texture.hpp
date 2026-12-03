#pragma once
#include <glad/glad.h>
#include <stb_image.h>
#include <iostream>

class Texture {
public:
    GLuint id = 0;

    enum class Wrap { Repeat, Clamp, Mirror };

    static Texture load(const char* path, Wrap wrap = Wrap::Repeat) {
        stbi_set_flip_vertically_on_load(true);
        int w, h, ch;
        // Always request 4 channels: grayscale (1/2-channel) images would otherwise
        // be read as RGB past the end of the buffer, and RGB rows whose byte width
        // isn't a multiple of 4 break GL's default GL_UNPACK_ALIGNMENT and skew.
        unsigned char* data = stbi_load(path, &w, &h, &ch, 4);
        if (!data) { std::cerr << "Failed to load texture: " << path << '\n'; return {}; }
        const GLenum fmt = GL_RGBA;
        GLint wrapGL = (wrap == Wrap::Clamp)  ? GL_CLAMP_TO_EDGE
                     : (wrap == Wrap::Mirror) ? GL_MIRRORED_REPEAT
                     :                          GL_REPEAT;
        Texture t;
        glGenTextures(1, &t.id);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, fmt, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,     wrapGL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,     wrapGL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        stbi_image_free(data);
        return t;
    }

    // 1×1 texture of one color — used as a fallback when an object's texture is
    // missing, so it doesn't render with whatever texture was bound last.
    static Texture solid(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255) {
        const unsigned char px[4] = { r, g, b, a };
        Texture t;
        glGenTextures(1, &t.id);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        return t;
    }

    ~Texture() { if (id) glDeleteTextures(1, &id); }

    Texture() = default;
    Texture(const Texture&)            = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& o) noexcept : id(o.id) { o.id = 0; }
    Texture& operator=(Texture&& o) noexcept { if (id) glDeleteTextures(1, &id); id = o.id; o.id = 0; return *this; }

    bool isValid() const { return id != 0; }
};
