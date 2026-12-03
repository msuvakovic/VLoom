#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include "render/Shader.hpp"
#include "render/Texture.hpp"
#include "render/Mesh.hpp"
#include "render/InstanceData.hpp"

// Thin abstraction over raw OpenGL calls.
// Tracks currently bound shader and textures to skip redundant driver calls.
// Owns the instance VBO and manages lazy VAO augmentation for instanced draws.
class RenderDevice {
public:
    RenderDevice()  { glGenBuffers(1, &instanceVBO_); }
    ~RenderDevice() { if (instanceVBO_) glDeleteBuffers(1, &instanceVBO_); }

    RenderDevice(const RenderDevice&)            = delete;
    RenderDevice& operator=(const RenderDevice&) = delete;

    void clear(float r, float g, float b, float a = 1.0f) {
        glClearColor(r, g, b, a);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    void setViewport(int x, int y, int w, int h) { glViewport(x, y, w, h); }

    void setDepthTest(bool enable) {
        if (enable) glEnable(GL_DEPTH_TEST);
        else        glDisable(GL_DEPTH_TEST);
    }

    void setPolygonMode(GLenum face, GLenum mode) { glPolygonMode(face, mode); }

    // State-cached — skips glUseProgram if this shader is already active.
    void bindShader(const Shader& shader) {
        if (shader.id == boundShaderID_) return;
        glUseProgram(shader.id);
        boundShaderID_ = shader.id;
        locCache_.clear();
    }

    // State-cached per texture unit — skips the driver call if already bound.
    void bindTexture(const Texture& tex, GLenum unit = GL_TEXTURE0) {
        const int slot = static_cast<int>(unit - GL_TEXTURE0);
        if (tex.id == boundTextureIDs_[slot]) return;
        glActiveTexture(unit);
        glBindTexture(GL_TEXTURE_2D, tex.id);
        boundTextureIDs_[slot] = tex.id;
    }

    // Uniform setters — forward to the currently bound shader.
    void setInt      (const char* name, int v)                          { glUniform1i (loc(name), v); }
    void setFloat    (const char* name, float v)                        { glUniform1f (loc(name), v); }
    void setVec3     (const char* name, const glm::vec3& v)             { glUniform3fv(loc(name), 1,     glm::value_ptr(v)); }
    void setVec3Array(const char* name, const glm::vec3* v, int count)  { glUniform3fv(loc(name), count, glm::value_ptr(v[0])); }
    void setMat3     (const char* name, const glm::mat3& m)             { glUniformMatrix3fv(loc(name), 1, GL_FALSE, glm::value_ptr(m)); }
    void setMat4     (const char* name, const glm::mat4& m)             { glUniformMatrix4fv(loc(name), 1, GL_FALSE, glm::value_ptr(m)); }

    void drawMesh(const Mesh& mesh) { mesh.draw(); }

    // Upload instances to the shared VBO and fire one instanced draw call.
    // Lazily augments the mesh VAO with per-instance attrib pointers on first use.
    void drawInstanced(const Mesh& mesh, const std::vector<InstanceData>& instances) {
        if (instances.empty()) return;
        if (instancedVAOs_.find(mesh.vao) == instancedVAOs_.end()) {
            setupInstanceAttribs_(mesh.vao);
            instancedVAOs_.insert(mesh.vao);
        }
        glBindBuffer(GL_ARRAY_BUFFER, instanceVBO_);
        glBufferData(GL_ARRAY_BUFFER,
                     (GLsizeiptr)(instances.size() * sizeof(InstanceData)),
                     instances.data(), GL_DYNAMIC_DRAW);
        glBindVertexArray(mesh.vao);
        glDrawElementsInstanced(GL_TRIANGLES, mesh.indexCount,
                                GL_UNSIGNED_INT, 0, (GLsizei)instances.size());
    }

private:
    GLuint boundShaderID_      = 0;
    GLuint boundTextureIDs_[8] = {};
    GLuint instanceVBO_        = 0;
    std::unordered_set<GLuint>             instancedVAOs_;
    std::unordered_map<std::string, GLint> locCache_;

    GLint loc(const char* name) {
        auto it = locCache_.find(name);
        if (it != locCache_.end()) return it->second;
        GLint l = glGetUniformLocation(boundShaderID_, name);
        locCache_.emplace(name, l);
        return l;
    }

    // Augments a mesh VAO with divisor=1 instance attribs pointing at instanceVBO_.
    // Called once per VAO on first instanced draw.
    void setupInstanceAttribs_(GLuint vao) {
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, instanceVBO_);
        constexpr GLsizei S = sizeof(InstanceData);
        for (int i = 0; i < 4; ++i) {                       // mat4 i_Model (attribs 3-6)
            glVertexAttribPointer(3+i, 4, GL_FLOAT, GL_FALSE, S, (void*)(uintptr_t)(i * 16));
            glEnableVertexAttribArray(3+i);
            glVertexAttribDivisor(3+i, 1);
        }
        for (int i = 0; i < 3; ++i) {                       // mat3 i_NormalMat (attribs 7-9)
            glVertexAttribPointer(7+i, 3, GL_FLOAT, GL_FALSE, S, (void*)(uintptr_t)(64 + i * 12));
            glEnableVertexAttribArray(7+i);
            glVertexAttribDivisor(7+i, 1);
        }
        glVertexAttribPointer(10, 1, GL_FLOAT, GL_FALSE, S, (void*)(uintptr_t)100); // float i_TileSize
        glEnableVertexAttribArray(10);
        glVertexAttribDivisor(10, 1);
        glVertexAttribPointer(11, 3, GL_FLOAT, GL_FALSE, S, (void*)(uintptr_t)104); // vec3  i_DiffuseColor
        glEnableVertexAttribArray(11);
        glVertexAttribDivisor(11, 1);
        glVertexAttribPointer(12, 1, GL_FLOAT, GL_FALSE, S, (void*)(uintptr_t)116); // float i_UseVertexColor
        glEnableVertexAttribArray(12);
        glVertexAttribDivisor(12, 1);
        glBindVertexArray(0);
    }
};
