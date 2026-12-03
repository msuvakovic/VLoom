#pragma once

// Per-instance GPU data uploaded to the instance VBO each draw group.
// Layout must match setupInstanceAttribs_() in RenderDevice.
//   attribs 3-6  : mat4  model          (64 bytes, offset   0)
//   attribs 7-9  : mat3  normalMat      (36 bytes, offset  64)
//   attrib  10   : float tileSize       ( 4 bytes, offset 100)
//   attrib  11   : vec3  diffuseColor   (12 bytes, offset 104)
//   attrib  12   : float useVertexColor ( 4 bytes, offset 116)
struct InstanceData {
    float model[16];
    float normalMat[9];
    float tileSize;
    float diffuseColor[3];
    float useVertexColor;   // 0.0 = sample texture, 1.0 = use flat diffuseColor
};
static_assert(sizeof(InstanceData) == 120, "InstanceData layout changed");
