#version 330 core
in vec3  vNormal;
in vec3  vFragPos;
in vec3  vModelPos;
in vec2  vUV;
in float vTileSize;
in mat3  vNormalMat;
in vec3  vDiffuseColor;
in float vUseVertexColor;
noperspective in vec2 vUV_Affine;
out vec4 FragColor;
uniform sampler2D uTex;
uniform sampler2D uNormalMap;
#define MAX_LIGHTS 16
uniform int  u_LightCount;
uniform vec3 u_LightPos[MAX_LIGHTS];
uniform vec3 u_LightColor[MAX_LIGHTS];  // pre-multiplied color * intensity
uniform int  u_UseAffine;
uniform int  u_UseNormalMap;
void main() {
    // gl_FrontFacing flips vNormal on back faces so it always points outward,
    // regardless of winding order in the imported FBX assets.
    vec3 geomN = normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0);

    vec3 N;
    vec4 texColor;

    if (u_UseAffine != 0) {
        // Affine (PS1-style): linear UV interpolation, no perspective correction.
        texColor = texture(uTex, fract(vUV_Affine * vTileSize));
        N = geomN;
    } else {
        // Triplanar mapping: project texture from all 3 model-space axes, blend by normal.
        // Uses vModelPos so the texture is locked to the mesh.
        // Blend weights derived from model-space geometric normal (dFdx/dFdy of vModelPos)
        // so they match the model-space UV coords regardless of world orientation.
        vec3 mN = normalize(cross(dFdx(vModelPos), dFdy(vModelPos)));
        vec3 blend = abs(mN);
        blend = max(blend, 0.001);
        blend /= (blend.x + blend.y + blend.z);
        vec4 tX = texture(uTex, fract(vModelPos.yz * vTileSize));
        vec4 tY = texture(uTex, fract(vModelPos.xz * vTileSize));
        vec4 tZ = texture(uTex, fract(vModelPos.xy * vTileSize));
        texColor = tX * blend.x + tY * blend.y + tZ * blend.z;

        if (u_UseNormalMap != 0) {
            // Triplanar normal mapping — sample the normal map from each axis projection,
            // then remap the tangent-space result to model space using the analytical TBN
            // for that projection. No per-vertex tangents needed.
            //
            // Per-axis TBN (columns = T, B, N in model space):
            //   X-proj (UV=.yz): T=+Y, B=+Z, N=±X  →  model = (b*sign, r, g)
            //   Y-proj (UV=.xz): T=+X, B=+Z, N=±Y  →  model = (r, b*sign, g)
            //   Z-proj (UV=.xy): T=+X, B=+Y, N=±Z  →  model = (r, g, b*sign)
            vec3 tnX = texture(uNormalMap, fract(vModelPos.yz * vTileSize)).rgb * 2.0 - 1.0;
            vec3 tnY = texture(uNormalMap, fract(vModelPos.xz * vTileSize)).rgb * 2.0 - 1.0;
            vec3 tnZ = texture(uNormalMap, fract(vModelPos.xy * vTileSize)).rgb * 2.0 - 1.0;

            vec3 nX = vec3(tnX.z * sign(mN.x), tnX.x, tnX.y);
            vec3 nY = vec3(tnY.x, tnY.z * sign(mN.y), tnY.y);
            vec3 nZ = vec3(tnZ.x, tnZ.y, tnZ.z * sign(mN.z));

            vec3 blendedModelN = normalize(nX * blend.x + nY * blend.y + nZ * blend.z);
            N = normalize(vNormalMat * blendedModelN);
            // Ensure N faces the same outward direction as the (front-face-corrected) geomN.
            if (dot(N, geomN) < 0.0) N = -N;
        } else {
            N = geomN;
        }
    }

    vec3 baseColor = (vUseVertexColor > 0.5) ? vDiffuseColor : texColor.rgb;

    vec3 totalDiffuse = vec3(0.0);
    for (int i = 0; i < u_LightCount; i++) {
        vec3  L     = normalize(u_LightPos[i] - vFragPos);
        float dist  = length(u_LightPos[i] - vFragPos);
        float atten = 1.0 / (1.0 + 0.14 * dist + 0.07 * dist * dist);
        float diff  = max(dot(N, L), 0.0);
        totalDiffuse += baseColor * diff * atten * u_LightColor[i];
    }

    vec3 ambient = baseColor * 0.15;
    FragColor = vec4(clamp(ambient + totalDiffuse, 0.0, 1.0), 1.0);
}
