// The procedural fields' library on the GPU - render/Fields.cpp's, line for line: improved gradient noise with Perlin's own
// permutation, its fractal sums, cellular noise, and the helpers author fields see (vec constructors are GLSL's own). Included
// by the shader a field is compiled into; translated to WGSL for the web by naga, as the other shaders are.
const int FIELDS_P[256] = int[256](151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225, 140, 36, 103, 30, 69, 142, 8, 99, 37, 240,
    21, 10, 23, 190, 6, 148, 247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32, 57, 177, 33, 88, 237, 149, 56, 87, 174, 20, 125,
    136, 171, 168, 68, 175, 74, 165, 71, 134, 139, 48, 27, 166, 77, 146, 158, 231, 83, 111, 229, 122, 60, 211, 133, 230, 220, 105, 92, 41, 55, 46, 245,
    40, 244, 102, 143, 54, 65, 25, 63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18, 169, 200, 196, 135, 130, 116, 188, 159, 86, 164, 100, 109,
    198, 173, 186, 3, 64, 52, 217, 226, 250, 124, 123, 5, 202, 38, 147, 118, 126, 255, 82, 85, 212, 207, 206, 59, 227, 47, 16, 58, 17, 182, 189, 28,
    42, 223, 183, 170, 213, 119, 248, 152, 2, 44, 154, 163, 70, 221, 153, 101, 155, 167, 43, 172, 9, 129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224,
    232, 178, 185, 112, 104, 218, 246, 97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241, 81, 51, 145, 235, 249, 14, 239, 107, 49, 192,
    214, 31, 181, 199, 106, 157, 184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93, 222, 114, 67, 29, 24, 72, 243, 141, 128, 195,
    78, 66, 215, 61, 156, 180);
int fields_p(int i) { return FIELDS_P[i & 255]; }   // (P[i + 256] = P[i])
float fields_fade(float t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }
float fields_grad(int hash, float x, float y, float z)
{
    const int h = hash & 15; const float u = h < 8 ? x : y, v = h < 4 ? y : (h == 12 || h == 14) ? x : z;
    return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
}
float noise(float x, float y, float z)
{
    const float fx = floor(x), fy = floor(y), fz = floor(z);
    const int X = int(fx) & 255, Y = int(fy) & 255, Z = int(fz) & 255;
    x -= fx; y -= fy; z -= fz;
    const float u = fields_fade(x), v = fields_fade(y), w = fields_fade(z);
    const int A = fields_p(X) + Y, AA = fields_p(A) + Z, AB = fields_p(A + 1) + Z, B = fields_p(X + 1) + Y, BA = fields_p(B) + Z, BB = fields_p(B + 1) + Z;
    return mix(mix(mix(fields_grad(fields_p(AA), x, y, z), fields_grad(fields_p(BA), x - 1.0, y, z), u),
                   mix(fields_grad(fields_p(AB), x, y - 1.0, z), fields_grad(fields_p(BB), x - 1.0, y - 1.0, z), u), v),
               mix(mix(fields_grad(fields_p(AA + 1), x, y, z - 1.0), fields_grad(fields_p(BA + 1), x - 1.0, y, z - 1.0), u),
                   mix(fields_grad(fields_p(AB + 1), x, y - 1.0, z - 1.0), fields_grad(fields_p(BB + 1), x - 1.0, y - 1.0, z - 1.0), u), v), w);
}
float fbm(float x, float y, float z, int octaves, float lacunarity, float gain)
{
    float s = 0.0, a = 1.0, f = 1.0;
    for (int o = 0; o < 16; ++o) { if (o >= octaves) break; s += a * noise(x * f, y * f, z * f); a *= gain; f *= lacunarity; }
    return s;
}
float turbulence(float x, float y, float z, int octaves, float lacunarity, float gain)
{
    float s = 0.0, a = 1.0, f = 1.0;
    for (int o = 0; o < 16; ++o) { if (o >= octaves) break; s += a * abs(noise(x * f, y * f, z * f)); a *= gain; f *= lacunarity; }
    return s;
}
// (r: 0 F1, 1 F2, 2 F2 - F1)
float cellular(float x, float y, float z, int r)
{
    const float fx = floor(x), fy = floor(y), fz = floor(z); float d1 = 1e30, d2 = 1e30;
    for (int k = -1; k <= 1; ++k) for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
        const float cx = fx + float(i), cy = fy + float(j), cz = fz + float(k);
        const int X = int(cx) & 255, Y = int(cy) & 255, Z = int(cz) & 255, h = fields_p(fields_p(fields_p(X) + Y) + Z);
        const vec3 q = vec3(cx + float(fields_p(h)) / 256.0, cy + float(fields_p(h + 1)) / 256.0, cz + float(fields_p(h + 2)) / 256.0);
        const float d = length(q - vec3(x, y, z));
        if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
    }
    return r == 0 ? d1 : r == 1 ? d2 : d2 - d1;
}
