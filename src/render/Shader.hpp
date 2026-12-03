#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <sstream>
#include <string>
#include <iostream>

class Shader {
public:
    GLuint id = 0;

    // Construct from GLSL source strings.
    // On any compile/link failure the error is printed and id stays 0 (check isValid()).
    Shader(const char* vertSrc, const char* fragSrc) {
        GLuint vs = compile(GL_VERTEX_SHADER,   vertSrc);
        GLuint fs = compile(GL_FRAGMENT_SHADER, fragSrc);
        if (vs && fs) {
            id = glCreateProgram();
            glAttachShader(id, vs);
            glAttachShader(id, fs);
            glLinkProgram(id);
            GLint ok = 0;
            glGetProgramiv(id, GL_LINK_STATUS, &ok);
            if (!ok) {
                char log[1024];
                glGetProgramInfoLog(id, sizeof(log), nullptr, log);
                std::cerr << "Shader link error: " << log << '\n';
                glDeleteProgram(id);
                id = 0;
            }
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
    }

    // Construct from on-disk GLSL files.
    static Shader fromFiles(const char* vertPath, const char* fragPath) {
        std::string vs = readFile(vertPath);
        std::string fs = readFile(fragPath);
        if (vs.empty() || fs.empty()) return Shader();   // readFile already reported which
        return Shader(vs.c_str(), fs.c_str());
    }

    bool isValid() const { return id != 0; }

    ~Shader() { if (id) glDeleteProgram(id); }

    Shader(const Shader&)            = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& o) noexcept : id(o.id) { o.id = 0; }
    Shader& operator=(Shader&& o) noexcept {
        if (this != &o) { if (id) glDeleteProgram(id); id = o.id; o.id = 0; }
        return *this;
    }

private:
    Shader() = default;   // invalid shader (id 0), returned by fromFiles on missing files

    static std::string readFile(const char* path) {
        std::ifstream f(path);
        if (!f.is_open()) {
            std::cerr << "Shader: cannot open '" << path << "'\n";
            return "";
        }
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }

    static GLuint compile(GLenum type, const char* src) {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024];
            glGetShaderInfoLog(s, sizeof(log), nullptr, log);
            std::cerr << (type == GL_VERTEX_SHADER ? "Vertex" : "Fragment")
                      << " shader compile error: " << log << '\n';
            glDeleteShader(s);
            return 0;
        }
        return s;
    }
};
