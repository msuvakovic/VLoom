#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
// Per-instance data (divisor = 1): slots 3-6 = mat4, 7-9 = mat3, 10-12 = floats
layout(location = 3)  in mat4  i_Model;
layout(location = 7)  in mat3  i_NormalMat;
layout(location = 10) in float i_TileSize;
layout(location = 11) in vec3  i_DiffuseColor;
layout(location = 12) in float i_UseVertexColor;
out vec3  vNormal;
out vec3  vFragPos;
out vec3  vModelPos;
out vec2  vUV;
out float vTileSize;
out mat3  vNormalMat;
out vec3  vDiffuseColor;
out float vUseVertexColor;
noperspective out vec2 vUV_Affine;
uniform mat4 u_Projection;
uniform mat4 u_View;
void main() {
    gl_Position = u_Projection * u_View * i_Model * vec4(aPos, 1.0);
    vFragPos    = vec3(i_Model * vec4(aPos, 1.0));
    vNormal     = i_NormalMat * aNormal;
    vModelPos   = aPos;
    vUV         = aUV;
    vUV_Affine  = vec2(vFragPos.x, vFragPos.z);
    vTileSize        = i_TileSize;
    vNormalMat       = i_NormalMat;
    vDiffuseColor    = i_DiffuseColor;
    vUseVertexColor  = i_UseVertexColor;
}
